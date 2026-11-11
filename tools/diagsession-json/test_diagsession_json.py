#!/usr/bin/env python3
"""Tests for diagsession_json.py against a synthetic ETL built here, event by event.

Run: python3 tools/diagsession-json/test_diagsession_json.py
"""
import io, json, os, struct, sys, tempfile, unittest, uuid, zipfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import diagsession_json as dj

BS = 0x1000
FREQ = 2_500_000        # not the parser's default, so a header that is not read shows
GUID_EXE = '11111111-2222-3333-4444-555555555555'
EXE, DLL, KRN = 0x7FF700000000, 0x7FFD00000000, 0xFFFFF80000000000
JIT = 0x20000000000
PID, OTHER = 100, 200
T_CPU, T_GPU, T_OTHER = 11, 12, 21

def pad(b): return b + b'\0'*(-len(b) % 8)
def perfinfo(hook, ts, payload): return pad(struct.pack('<HBBHHq', 2, 17, 0xc0, 16+len(payload), hook, ts) + payload)
def system(hook, ts, payload): return pad(struct.pack('<HBBHHIIqII', 2, 2, 0xc0, 32+len(payload), hook, 0, 0, ts, 0, 0) + payload)
def classic(guid, typ, payload):
    return pad(struct.pack('<HBBBBHIIq', 48+len(payload), 20, 0xc0, typ, 0, 2, 0, 0, 0) + uuid.UUID(guid).bytes_le + bytes(8) + payload)
def w(s): return s.encode('utf-16-le') + b'\0\0'

def ev_header():
    p = bytearray(280); struct.pack_into('<I', p, 12, 8); struct.pack_into('<q', p, 256, FREQ)
    return system(0x0000, 0, bytes(p))
def ev_interval(): return system(0x0f49, 0, struct.pack('<III', 0, 10000, 10000))
def ev_process(pid, name, cmd=''):
    sid = bytes(16) + bytes([1, 1]) + bytes(6) + bytes(4)
    return system(0x0303, 0, struct.pack('<QIIIiQI', 0, pid, 0, 0, 0, 0, 0) + sid + name.encode() + b'\0' + w(cmd))
def ev_thread(pid, tid, name, start=0):
    return system(0x0503, 0, struct.pack('<II7QI4B', pid, tid, 0, 0, 0, 0, 0, start, 0, 0, 0, 0, 0, 0) + w(name))
def ev_image(pid, base, size, path):
    return system(0x1403, 0, struct.pack('<QQIIIBBHQ4I', base, size, pid, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0) + w(path))
def ev_dbgid(pid, base, guid, age, pdb):
    return classic(str(dj.DBGID_GUID), 36, struct.pack('<QI', base, pid) + uuid.UUID(guid).bytes_le + struct.pack('<I', age) + pdb.encode() + b'\0')
def ev_sample(ts, tid, ip): return perfinfo(0x0f2e, ts, struct.pack('<QIHH', ip, tid, 1, 0))
def ev_stack(ts, pid, tid, addrs): return perfinfo(0x1820, ts+1, struct.pack('<QII', ts, pid, tid) + struct.pack('<%dQ' % len(addrs), *addrs))

def etl(events, cpu=0):
    out = bytearray(); cur = bytearray()
    def flush():
        h = bytearray(0x48); struct.pack_into('<I', h, 0, BS); struct.pack_into('<I', h, 0x30, 0x48+len(cur)); h[0x28] = cpu
        out.extend(h + cur + b'\xff'*(BS-0x48-len(cur))); cur.clear()
    for e in events:
        if 0x48 + len(cur) + len(e) > BS: flush()
        cur.extend(e)
    flush()
    return bytes(out)

def at(sec, k=0): return int(sec*FREQ) + k*(FREQ//1000)      # k-th millisecond of that second

def base_events():
    return [ev_header(), ev_interval(),
            ev_process(PID, 'vibeden.exe', '"E:\\x\\vibeden.exe" '), ev_process(OTHER, 'other.exe'),
            ev_thread(PID, T_CPU, 'CPUCore_0', EXE+0x500), ev_thread(PID, T_GPU, 'GPUBack', EXE+0x600),
            ev_thread(OTHER, T_OTHER, 'x'),
            ev_image(PID, EXE, 0x10000, '\\Device\\HarddiskVolume4\\x\\vibeden.exe'),
            ev_image(PID, DLL, 0x1000, '\\Device\\HarddiskVolume1\\Windows\\ntdll.dll'),
            ev_image(0, KRN, 0x100000, '\\SystemRoot\\system32\\ntoskrnl.exe'),
            ev_dbgid(PID, EXE, GUID_EXE, 7, 'E:\\x\\vibeden.pdb')]

def scenario():
    """8 samples in vibeden.exe (5 GPUBack, 3 CPUCore_0) and 2 in another process."""
    ev = base_events(); k = 0
    def s(tid, ip, user=None, kernel=None, pid=PID):
        nonlocal k
        ts = at(0, k); k += 1
        ev.append(ev_sample(ts, tid, ip))
        if kernel: ev.append(ev_stack(ts, pid, tid, kernel))     # the kernel half is logged first
        if user: ev.append(ev_stack(ts, pid, tid, user))
    root = DLL+0x10
    for _ in range(3): s(T_GPU, EXE+0x1000, [EXE+0x1000, EXE+0x2000, root])                  # leaf <- A <- root
    s(T_GPU, EXE+0x1000, [EXE+0x1000, EXE+0x3000, root])                                    # leaf <- B <- root
    s(T_GPU, KRN+0x40, [EXE+0x2000, root], kernel=[KRN+0x40, KRN+0x80])                     # kernel + user halves
    s(T_CPU, JIT+0x10, [JIT+0x10, JIT+0x500, JIT+0x900])                                    # JIT run, no caller
    s(T_CPU, EXE+0x4000, [EXE+0x4000, EXE+0x4000, EXE+0x4000, root])                        # direct recursion
    s(T_CPU, EXE+0x10000)                                                                   # no stack, IP one past the image
    s(T_OTHER, EXE+0x1000, [EXE+0x1000], pid=OTHER); s(T_OTHER, EXE+0x1000, pid=OTHER)
    ev.append(ev_sample(at(1), T_OTHER, 0))                 # stretches the capture to 1 s
    return ev

def run(events, **kw):
    tr = dj.Trace(); tr.parse(etl(events))
    args = dict(target='vibeden', top=40, min_pct=0.0, max_depth=48, grain=1, per_thread=True, tol=15.0)
    args.update(kw)
    return dj.build(tr, **args), tr

def by_f(lst): return {e['f']: e for e in lst}

class FakeSymbolizer:
    status = 'fake'
    def load(self, tr, pid): return {EXE: 'ok: fake'}
    def name(self, pid, base, rva):
        return {0x1000: 'Leaf', 0x2000: 'A', 0x3000: 'B', 0x4000: 'Rec'}.get(rva & ~0xfff) if base == EXE else None

class Parse(unittest.TestCase):
    def test_tables(self):
        out, tr = run(scenario())
        m = out['meta']
        self.assertEqual((m['process'], m['pid'], m['cpus'], m['sample_interval_ms']), ('vibeden.exe', PID, 8, 1.0))
        self.assertEqual(m['cmd'], '"E:\\x\\vibeden.exe" ')
        self.assertEqual((m['samples_all_processes'], m['samples_process'], m['samples_without_stack']), (11, 8, 1))
        self.assertEqual(m['duration_s'], 1.0)
        self.assertEqual(out['other_processes'], [{'name': 'other.exe', 'pid': OTHER, 'samples': 3}])
        self.assertEqual(out['modules']['info']['vibeden.exe']['pdb'], {'guid': GUID_EXE, 'age': 7, 'name': 'E:\\x\\vibeden.pdb'})
        self.assertEqual(tr.counts.get('bad_buffer', 0), 0)

    def test_threads(self):
        out, _ = run(scenario())
        t = {x['name']: x for x in out['threads']}
        self.assertEqual((t['GPUBack']['samples'], t['GPUBack']['pct_of_process'], t['GPUBack']['start']), (5, 62.5, 'vibeden.exe+0x600'))
        self.assertEqual((t['CPUCore_0']['samples'], t['CPUCore_0']['no_stack'], t['CPUCore_0']['cpu_ms']), (3, 1, 3.0))
        self.assertEqual(t['GPUBack']['core_util_pct'], 0.5)       # 5 ms of CPU in a 1 s capture
        self.assertEqual(t['GPUBack']['tree'][0]['f'], 'ntdll.dll+0x10')

    def test_not_etl_and_missing_process(self):
        with self.assertRaises(SystemExit): dj.Trace().parse(b'PK\x03\x04' + bytes(4096))
        with self.assertRaises(SystemExit): run(scenario(), target='nope')
        with self.assertRaises(SystemExit): run(base_events())                       # no samples at all

    def test_corrupt_buffer_is_counted(self):
        d = bytearray(etl(scenario())); d[0x48+2] = 99                               # unknown header type
        tr = dj.Trace(); tr.parse(bytes(d))
        self.assertEqual(tr.counts['bad_buffer'], 1)

class Stacks(unittest.TestCase):
    def test_self_and_inclusive(self):
        out, _ = run(scenario())
        s, i = by_f(out['top_self']), by_f(out['top_inclusive'])
        self.assertEqual(s['vibeden.exe+0x1000']['samples'], 4)
        self.assertEqual(i['vibeden.exe+0x2000']['samples'], 4)      # 3 as caller of the leaf, 1 under the kernel
        self.assertEqual(i['ntdll.dll+0x10']['samples'], 6)
        self.assertEqual(i['vibeden.exe+0x4000']['samples'], 1)      # recursion counts once per sample
        self.assertEqual(by_f(out['modules']['self'])['vibeden.exe']['samples'], 5)
        self.assertEqual(by_f(out['modules']['inclusive'])['vibeden.exe']['samples'], 6)

    def test_kernel_and_user_halves_join(self):
        out, _ = run(scenario())
        root = by_f(out['call_tree'])['ntdll.dll+0x10']
        a = by_f(root['children'])['vibeden.exe+0x2000']
        k = by_f(a['children'])['ntoskrnl.exe+0x80']
        self.assertEqual(k['children'][0]['f'], 'ntoskrnl.exe+0x40')
        self.assertEqual(k['children'][0]['self_pct'], 12.5)

    def test_callers_and_callees(self):
        out, _ = run(scenario())
        h = by_f(out['hot_functions'])
        self.assertEqual({c['f']: c['samples'] for c in h['vibeden.exe+0x1000']['callers']},
                         {'vibeden.exe+0x2000': 3, 'vibeden.exe+0x3000': 1})
        self.assertEqual(h['vibeden.exe+0x1000']['callees'], [])

    def test_image_bounds_and_jit(self):
        out, _ = run(scenario())
        s = by_f(out['top_self'])
        self.assertEqual(s[dj.NO_MODULE]['samples'], 2)              # the JIT leaf and the IP one past the image
        jit = by_f(out['call_tree'])[dj.NO_MODULE]
        self.assertNotIn('children', jit)                            # three JIT addresses are one frame
        self.assertEqual(jit['self_pct'], 25.0)

    def test_recursion_is_kept_for_real_functions(self):
        out, _ = run(scenario())
        rec = by_f(by_f(out['call_tree'])['ntdll.dll+0x10']['children'])['vibeden.exe+0x4000']
        self.assertEqual(rec['children'][0]['children'][0]['f'], 'vibeden.exe+0x4000')

    def test_stack_of_another_thread_is_not_used(self):
        ev = base_events() + [ev_sample(at(0), T_GPU, EXE+0x1000), ev_stack(at(0), PID, T_CPU, [EXE+0x1000, EXE+0x2000]),
                              ev_sample(at(1), T_OTHER, 0)]
        out, _ = run(ev)
        self.assertEqual(out['meta']['samples_without_stack'], 1)
        self.assertNotIn('vibeden.exe+0x2000', by_f(out['top_inclusive']))

    def test_grain_and_prune(self):
        out, _ = run(scenario(), grain=0x4000)
        self.assertEqual(by_f(out['top_self'])['vibeden.exe+0x0']['samples'], 4)
        out, _ = run(scenario(), min_pct=20.0)
        self.assertEqual([c['f'] for c in out['call_tree']], ['ntdll.dll+0x10', dj.NO_MODULE])

class Symbols(unittest.TestCase):
    def test_names_replace_rvas_only_where_resolved(self):
        out, _ = run(scenario(), symbolizer=FakeSymbolizer())
        s = by_f(out['top_self'])
        self.assertEqual(s['vibeden.exe!Leaf']['samples'], 4)
        self.assertIn('ntoskrnl.exe+0x40', s)
        self.assertEqual(by_f(out['modules']['self'])['vibeden.exe']['samples'], 5)
        self.assertEqual(out['modules']['info']['vibeden.exe']['symbols'], 'ok: fake')
        self.assertEqual(out['modules']['info']['ntdll.dll']['symbols'], 'not attempted')
        self.assertEqual(out['meta']['symbols'], 'fake')

    def test_frame_module(self):
        self.assertEqual(dj.frame_module('a.exe!std::vector<int>::f+0x10'), 'a.exe')
        self.assertEqual(dj.frame_module('a.exe+0x10'), 'a.exe')
        self.assertEqual(dj.frame_module(dj.NO_MODULE), dj.NO_MODULE)

    def _dbghelp(self, guids):
        """guids: one PDB GUID per candidate file, in search order; None means dbghelp cannot open it."""
        class Fake(dj.DbgHelpSymbolizer):
            def __init__(s): s.dirs = []; s.loaded = {}; s.closed = []; s.status = ''
            def candidates(s, name): return ['pdb%d' % i for i in range(len(guids))] if name.endswith('vibeden.pdb') else []
            def _open(s, pdb, base, size):
                g = guids[int(pdb[3:])]
                if g is None: raise OSError('error 2')
                return g
            def _close(s, base): s.closed.append(base)
            def _lookup(s, addr): return 'Fn'
        return Fake()

    def test_pdb_guid_must_match_the_trace(self):
        tr = dj.Trace(); tr.parse(etl(scenario()))
        ok = self._dbghelp([GUID_EXE]); rep = ok.load(tr, PID)
        self.assertEqual(rep[EXE], 'ok: pdb0')
        self.assertEqual((ok.name(PID, EXE, 0x10), ok.name(PID, DLL, 0x10)), ('Fn', None))
        self.assertEqual(rep[DLL], 'no debug record in the trace')
        stale = '99999999-2222-3333-4444-555555555555'
        bad = self._dbghelp([stale]); rep = bad.load(tr, PID)
        self.assertIn('no pdb matches the trace', rep[EXE]); self.assertIn('pdb0: guid ' + stale, rep[EXE])
        self.assertEqual((bad.name(PID, EXE, 0x10), bad.closed), (None, [EXE]))
        self.assertEqual(self._dbghelp([]).load(tr, PID)[EXE], 'pdb not found: E:\\x\\vibeden.pdb')

    def test_stale_copy_is_skipped_for_the_matching_one(self):
        tr = dj.Trace(); tr.parse(etl(scenario()))
        sym = self._dbghelp(['99999999-2222-3333-4444-555555555555', None, GUID_EXE, GUID_EXE])
        rep = sym.load(tr, PID)
        self.assertEqual((rep[EXE], sym.closed, sym.name(PID, EXE, 0x10)), ('ok: pdb2', [EXE], 'Fn'))

    def test_symbol_folders(self):
        with tempfile.TemporaryDirectory() as d:
            for sub in ('symbols/Main', 'symbols/Pai', 'user'): os.makedirs(os.path.join(d, sub))
            for f in ('vibeden.pdb', 'symbols/Pai/vibeden.pdb'): open(os.path.join(d, f), 'w').close()
            dirs = dj.symbol_dirs(['X'], d, ['B'])
            self.assertEqual(dirs, ['X', d, os.path.join(d, 'symbols', 'Main'), os.path.join(d, 'symbols', 'Pai'), 'B'])
            sym = dj.DbgHelpSymbolizer.__new__(dj.DbgHelpSymbolizer); sym.dirs = dirs
            self.assertEqual(sym.candidates('E:\\gone\\vibeden.pdb'),
                             [os.path.join(d, 'vibeden.pdb'), os.path.join(d, 'symbols', 'Pai', 'vibeden.pdb')])
        self.assertEqual(dj.symbol_dirs([], None), [])

    def test_symbolizer_modes(self):
        self.assertEqual(dj.make_symbolizer('off', [])[0], None)
        if os.name != 'nt':
            sym, note = dj.make_symbolizer('auto', [])
            self.assertIsNone(sym); self.assertIn('not on Windows', note)
            with self.assertRaises(SystemExit): dj.make_symbolizer('on', [])

class Load(unittest.TestCase):
    def events(self):
        ev = base_events()
        for sec in range(10):
            n_gpu = 30 if sec in (4, 5) else 10               # GPUBack triples for two seconds
            for k in range(10): ev.append(ev_sample(at(sec, k), T_CPU, EXE+0x1000))
            for k in range(n_gpu): ev.append(ev_sample(at(sec, 100+k), T_GPU, EXE+0x2000))
        ev.append(ev_sample(at(10), T_OTHER, 0))
        return ev

    def test_only_deviations_are_kept(self):
        out, _ = run(self.events())
        l = out['load_over_time']
        self.assertEqual((l['steady_cores_busy'], l['max_cores_busy']), (0.02, 0.04))
        self.assertEqual(len(l['deviations']), 1)
        d = l['deviations'][0]
        self.assertEqual((d['from_s'], d['to_s'], d['vs_steady_pct']), (4, 6, 100.0))
        self.assertEqual(d['threads'], [{'tid': T_GPU, 'name': 'GPUBack', 'delta_cores': 0.02}])
        self.assertNotIn('timeline_samples_per_s', out)

    def test_window(self):
        out, _ = run(self.events(), window=(4.0, 6.0))
        m = out['meta']
        self.assertEqual((m['window_s'], m['samples_process'], m['avg_cores_busy']), ([4.0, 6.0], 80, 0.04))
        self.assertEqual(by_f(out['top_self'])['vibeden.exe+0x2000']['pct'], 75.0)
        self.assertEqual(len(out['load_over_time']['deviations']), 1)          # still the whole capture
        with self.assertRaises(SystemExit): run(self.events(), window=(6.0, 4.0))

class Cli(unittest.TestCase):
    def test_package_in_json_out(self):
        with tempfile.TemporaryDirectory() as d:
            pkg = os.path.join(d, 'r.diagsession')
            with zipfile.ZipFile(pkg, 'w') as z:
                z.writestr('metadata.xml', '<Package/>'); z.writestr('abc/sc.user_aux.etl', etl(scenario()))
            err = io.StringIO(); old = sys.stderr; sys.stderr = err
            try: dj.main([pkg, '--no-symbols'])
            finally: sys.stderr = old
            with open(os.path.join(d, 'r.json'), encoding='utf-8') as f: out = json.load(f)
            self.assertEqual(out['meta']['samples_process'], 8)
            self.assertIn('--no-symbols', out['meta']['symbols'])
            self.assertEqual(out['meta']['parse']['events'], {'classic': 1})
            self.assertIn('8 samples', err.getvalue())
            with zipfile.ZipFile(pkg, 'w') as z: z.writestr('metadata.xml', '<Package/>')
            with self.assertRaises(SystemExit): dj.main([pkg])

if __name__ == '__main__':
    unittest.main(verbosity=1)
