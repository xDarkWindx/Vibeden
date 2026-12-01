#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Assertion-only mutations of video_core/back_thread_stats.cpp (docs/back-thread-split-plan.md 3.25, Stats-B1) and of the
levels of the report (3.29, 3.30), in back_thread_stats.cpp and video_core/back_stats_selection.h. Each must be killed by an
assertion in its named case; the unmutated control must fail none. Uses tools/common/catch2_executor.py.

Usage: python3 mutants.py [mutation-name...] (no name: every mutation)."""
import os
from pathlib import Path
import subprocess
import sys
sys.dont_write_bytecode = True

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/common'))
from catch2_executor import case_spec, list_cases, run_case, run_controls

BASE = Path(os.environ.get('BACK_STATS_OUT', '/tmp/back-stats-harness'))
# The mutations named on the command line, or all of them; a name that matches none is an error at the end.
ONLY = set(sys.argv[1:])
RAN = set()


def chosen(mutations):
    picked = [m for m in mutations if not ONLY or m[0] in ONLY]
    RAN.update(m[0] for m in picked)
    return picked
OUT = BASE / 'mutants'
OUT.mkdir(parents=True, exist_ok=True)
ENV = os.environ.copy()
PROTOCOL = run_controls(OUT / 'controls', ENV)
CXX = ENV.get('CXX', 'g++')
SOURCE = ROOT / 'src/video_core/back_thread_stats.cpp'
SELECTION = ROOT / 'src/video_core/back_stats_selection.h'
TEST = ROOT / 'tools/back-stats-harness/cases.cpp'
FMT = BASE / 'fmtinc'
if not (FMT / 'fmt/format.h').exists():
    raise RuntimeError('run tools/back-stats-harness/run.sh once first (it fetches the fmt headers)')


def build(name, text, relative='video_core/back_thread_stats.cpp'):
    folder = OUT / name
    target = folder / relative
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(text)
    binary = folder / 'bsh'
    binary.unlink(missing_ok=True)
    with (folder / 'build.log').open('w') as log:
        # The mutated copy comes first on the include path, so the test includes it instead of the real file (both files
        # are included as "video_core/...", which no directory of an including file resolves first).
        subprocess.run([CXX, '-std=c++20', '-w', '-O2', '-pthread', '-DFMT_HEADER_ONLY', f'-DBACK_STATS_ROOT="{ROOT}"',
                        '-I', str(folder), '-I', str(FMT),
                        '-I', str(ROOT / 'src'), str(TEST), '-lCatch2Main', '-lCatch2', '-o', str(binary)], check=True,
                       stdout=log, stderr=subprocess.STDOUT)
    return binary


original = SOURCE.read_text()
selection_original = SELECTION.read_text()
HEADER_FILE = ROOT / 'src/video_core/back_thread_stats.h'
header_original = HEADER_FILE.read_text()
control = build('control', original)
cases = list_cases(control, '[back-stats]', ENV)
for i, case in enumerate(cases):
    if run_case(control, case_spec(case), ENV, OUT / f'control-{i}.xml', PROTOCOL) != 'pass':
        raise RuntimeError(f'unmutated control failed: {case}')
print(f'control: 0/{len(cases)} cases failed', flush=True)

FIRST = 'BackStats session: the first report of a session prints nothing and opens the window'
QUIET = 'BackStats session: the first window of the second game has none of the residue of the first'
EXACT = 'BackStats session: the first window of the second game says exactly its own activity'
TOTALS = 'BackStats session: a process total read by difference crosses the sessions unzeroed'
SHAPE = 'BackStats session: a normal report keeps its lines, their order and the function that logs them'
PARSER = 'BackStats levels: the parser reads levels, groups and verify in any order'
PER_LEVEL = 'BackStats levels: each level prints the lines of the table, in the order of the full report'
ALARMS = 'BackStats levels: each of the eight alarms prints its line at the basic level'
MESH = 'BackStats levels: the per-pipeline Mesh program line follows the group mesh'
RESIDUE = 'BackStats levels: a line out of the level is not formatted and leaves its counters; the drain takes them'
CHANGES = 'BackStats levels: the line after the header says what the statistics change in the run, only when they do'
SHORT = "BackStats cost: an alarm below its line's level prints the alarm's field only, never zeros for the rest"
SPANS = 'BackStats cost: the spans field of the basic line is n/a unless the spans are measured'
CENSUS = 'BackStats cost: the census of the images is asked only while its line prints'
GATES = 'BackStats cost: the probes of the header gates answer as the lines they feed'
POLICY = 'BackStats cost: the policy lines print only with their policy'
SPAN_GATE = "BackStats cost: the draw spans and the end of a prepared draw follow the spans' lines"
PER_THREAD = "BackStats spans: R's half of a posted draw has spans of its own, apart from E's wait"
SPIN = 'BackStats cost: a game with the statistics on asks the thread budget for the spin edges'
SPLIT_FRONT = "BackStats cost: the split front's drain waits print on the basic Split handoffs line, not on Cache locks"
HEADER = 'BackStats levels: every windowed report opens with its header and the drain writes nothing'
ANNOUNCE = 'BackStats levels: BeginSession announces the selection and logs an error for a part not recognised'
E2E = 'BackStats levels: a basic report written as a log gives tools/perf-report its figures'
COST = 'BackStats levels: the basic GPU-written list line says the cost path counters and takes them (15.48, 15.51)'
AUTO = ("BackStats levels: the auto fragment of the GPU-written list line says the decider's gauges in the report's "
        "microseconds and takes its counters (15.65)")
LOCKS = ('BackStats levels: the cache lock waits by guest core count by bucket and core, and only with their line '
         '(draw-path-plan 11.1)')
LOCK_LINE = ('BackStats levels: the lock waits by guest core line prints per second figures in the order of the cores '
             '(draw-path-plan 11.1)')
ANSWERS = ('BackStats levels: the held write answers line prints the mirror hits and the verify counts, only with its '
           'group or level (draw-path-plan 11.3)')
GW_LINE = ('BackStats levels: the GPU waits by origin line follows the back thread waits, only with its group or level '
           '(draw-path-plan 13)')
GW_TIMER = ('BackStats waits: the origin timer counts by the scope, off the draw thread, only while its line prints '
            '(draw-path-plan 13)')
GW_SYNC = ('BackStats waits: a wait for a sync operation counts by the guest core the thread noted and by the caller, only '
           'while its line prints (draw-path-plan 13)')
READS = ('BackStats levels: the macro memory read simulation line follows the front macro writes, only with its group or '
         'level (draw-path-plan 14.1)')
MD_LINE = ('BackStats levels: the macro memory reads line of the MD mechanism prints only while a mechanism runs, only with '
           'its group or level (draw-path-plan 14.3)')
GCB_LINE = ('BackStats levels: the guest callbacks line prints per second figures by core, at the medium level, and takes its '
            'counters (draw-path-plan 19.1)')
GCB_SCOPE = ('BackStats levels: the guest callback notes count by core, mark the thread inside a slow read, and do nothing with '
             'statistics off (draw-path-plan 19.1)')
SUPERSEDED = 'BackStats levels: the P8 line says the superseded target sweep and takes its counters (7.10.37)'
MOB_LINE = ('BackStats levels: the macro_on_back line prints while a front state runs the policy, right after the macro '
            'memory read lines; escapes, demotions and verify differences are its alarm')
BCM_LINE = ('BackStats levels: the buffer commands line (PD-2 E1) prints at every level while the runtime stages (not direct); '
            'taken every window')
RTH_LINE = ('BackStats levels: the render thread line (PD-2 E2) prints at every level while render_thread is not off, right '
            'after the buffer commands line; taken every window, its owner checks kept')
AAN_LINE = ('BackStats levels: the acquire answer line (C-3 relaxed) prints at every level while acquire_answer is not '
            'drain; taken every window')
RPU_LINE = ('BackStats levels: the split handoffs line says the front\'s publishes by cause (front_publish); taken every '
            'window')
VIDEO_MEMORY = 'BackStats levels: the basic video memory line says the device, the cache and the images of the window'
IDLE_AS_QUIET = ('BackStats levels: the split drains line says the acquires where native_acquire_fences=idle was in effect as '
                 'quiet (32.202) and takes them')
FENCE_POST = 'BackStats cost: the policy lines print only with their policy'
MUTATIONS = [
    # handle_table_read (docs/critical-path-study.md 10.144 HT2): the line printed with the policy at lend, in a level the
    # default selection does not print, its window not taken, its disagreements lost, or the game's total kept or taken.
    ('ht2-line-when-lend', 'if (Core::Policy::Session().handle_table_read == Core::Policy::HandleTableRead::Verify) {\n            STATS_LINE(Perf, Basic, false,',
     'if (true) {\n            STATS_LINE(Perf, Basic, false,', [FENCE_POST]),
    ('ht2-line-full', 'STATS_LINE(Perf, Basic, false,\n                       "Handle table read (', 'STATS_LINE(Perf, Full, false,\n                       "Handle table read (', [FENCE_POST]),
    ('ht2-disagree-not-taken', 'const u64 disagree = Take(verify[1]);', 'const u64 disagree = verify[1].load(std::memory_order_relaxed);', [FENCE_POST]),
    ('ht2-disagree-not-printed', 'per_s(compared), per_s(compared_bytes), per_s(disagree),', 'per_s(compared), per_s(compared_bytes), per_s(disagree / 2),', [FENCE_POST]),
    ('ht2-total-not-printed', 'shared.gpu_lists.ht_disagree_total.load(std::memory_order_relaxed), per_s(partial),', '0, per_s(partial),', [FENCE_POST]),
    ('ht2-total-taken-by-window', 'shared.gpu_lists.ht_disagree_total.load(std::memory_order_relaxed), per_s(partial),', 'shared.gpu_lists.ht_disagree_total.exchange(0, std::memory_order_relaxed), per_s(partial),', [FENCE_POST]),
    ('ht2-total-kept-by-session', 'shared.gpu_lists.ht_disagree_total.store(0, std::memory_order_relaxed); // HT2: the new game\'s cache is new', '(void)shared;', [FENCE_POST]),
    ('ht2-reasons-misordered', 'per_s(unregistered), per_s(no_copy), per_s(stale), per_s(unreadable));', 'per_s(unregistered), per_s(no_copy), per_s(unreadable), per_s(stale));', [FENCE_POST]),
    # posted_fence (docs/critical-path-study.md 10.147 FN1): the line printed with the policy off, in a level the default
    # selection does not print, its window not taken or not per second.
    ('pf-line-when-off', 'Core::Policy::Session().posted_fence != Core::Policy::PostedFence::Off) {\n        STATS_LINE(Perf, Basic, false, "{}",\n                   RenderView::FormatFencePost(fence_post, static_cast<RenderView::PostedFenceMode>(Core::Policy::Session().posted_fence),',
     'true) {\n        STATS_LINE(Perf, Basic, false, "{}",\n                   RenderView::FormatFencePost(fence_post, RenderView::PostedFenceMode::On,', [FENCE_POST]),
    ('pf-line-full', 'STATS_LINE(Perf, Basic, false, "{}",\n                   RenderView::FormatFencePost(', 'STATS_LINE(Perf, Full, false, "{}",\n                   RenderView::FormatFencePost(', [FENCE_POST]),
    ('pf-not-taken', 'const RenderView::FencePostCounters::Snapshot fence_post = RenderView::fence_post_counters.Take();',
     'const RenderView::FencePostCounters::Snapshot fence_post = [] { auto t = RenderView::fence_post_counters.Take(); '
     'RenderView::fence_post_counters.skipped.store(t.skipped); return t; }();', [FENCE_POST]),
    ('pf-not-per-window', 'static_cast<RenderView::PostedFenceMode>(Core::Policy::Session().posted_fence),\n                                               seconds));',
     'static_cast<RenderView::PostedFenceMode>(Core::Policy::Session().posted_fence),\n                                               1.0));', [FENCE_POST]),
    # docs/draw-path-plan.md 32.202: the acquires where idle was in effect as quiet, on the split drains line.
    ('naq-not-taken', 'const u64 acquire_idle_as_quiet = Take(shared.acquire_idle_as_quiet);',
     'const u64 acquire_idle_as_quiet = shared.acquire_idle_as_quiet.load();', [IDLE_AS_QUIET]),
    ('naq-not-printed', 'us_per_s(acquire_idle_force_ticks), per_s(acquire_idle_as_quiet));',
     'us_per_s(acquire_idle_force_ticks), per_s(0));', [IDLE_AS_QUIET]),
    # front_publish (video_core/ring_publish.h): the publishes by cause on the split handoffs line.
    ('rpu-not-taken', 'const u64 publishes_idle = Take(shared.ring_publish.back_idle);',
     'const u64 publishes_idle = shared.ring_publish.back_idle.load();', [RPU_LINE]),
    ('rpu-idle-as-batch', 'per_s(publishes_batch), per_s(publishes_idle), per_s(publishes_explicit), per_s(drains),',
     'per_s(publishes_batch), per_s(publishes_batch), per_s(publishes_explicit), per_s(drains),', [RPU_LINE]),
    ('rpu-words-per-publish', 'static_cast<double>(publish_words) /', 'static_cast<double>(publish_words) / 2.0 /', [RPU_LINE]),
    # acquire_answer (video_core/engines/acquire_answer.h): the line printed under drain, at a level the default selection
    # does not print, or its window not taken.
    ('aan-line-when-drain', 'answer_mode != AA::Mode::Drain) {', 'true) {', [AAN_LINE]),
    ('aan-line-full', 'STATS_LINE(Split, Basic, false, "{}", AA::Format(totals, seconds, answer_mode));',
     'STATS_LINE(Split, Full, false, "{}", AA::Format(totals, seconds, answer_mode));', [AAN_LINE]),
    ('aan-not-taken', 'const AA::Totals totals = AA::Take(shared.acquire_answer);',
     'const AA::Totals totals = [] { auto t = AA::Take(shared.acquire_answer); '
     'shared.acquire_answer.fresh.seen.store(t.fresh.seen); return t; }();', [AAN_LINE]),
    # render_thread (video_core/render_thread.h): the line printed under off, silent when refused, its window not taken, in
    # a level the default selection does not print, or its ring capacity wrong.
    ('rth-line-when-off', 'render.mode != RenderThread::Mode::Off) {', 'true) {', [RTH_LINE]),
    ('rth-not-taken', 'const RenderThread::Counters::Snapshot render = RenderThread::stats.Take();',
     'const RenderThread::Counters::Snapshot render = [] { auto s = RenderThread::stats.Take(); '
     'RenderThread::stats.lent.store(s.lent); return s; }();', [RTH_LINE]),
    ('rth-line-full', 'STATS_LINE(Perf, Basic, render.OwnerProblems() != 0 || view_alarm || seal_alarm, "{}{}{}{}{}{}",',
     'STATS_LINE(Perf, Full, render.OwnerProblems() != 0 || view_alarm || seal_alarm, "{}{}{}{}{}{}",', [RTH_LINE]),
    # rth-view-not-taken left with render_thread=verify (E1-B): the view's checks only count under verify, which is gone.
    # buffer_commands (video_core/buffer_commands.h): the line printed under direct, silent when refused, its window not
    # taken, or in a level the default selection does not print.
    ('bcm-line-when-direct', 'commands.mode != BufferCommands::Mode::Direct) {', 'true) {', [BCM_LINE]),
    ('bcm-not-taken', 'const BufferCommands::Stats commands = BufferCommands::stats.Take();',
     'const BufferCommands::Stats commands = BufferCommands::stats;', [BCM_LINE]),
    ('bcm-line-full', 'STATS_LINE(Perf, Basic, false, "{}", BufferCommands::FormatLine(commands, seconds));',
     'STATS_LINE(Perf, Full, false, "{}", BufferCommands::FormatLine(commands, seconds));', [BCM_LINE]),
    # macro_on_back (video_core/macro_on_back.h): the line printed with the policy off, its alarm lost, its window not
    # taken, in the wrong level, or its times not converted.
    ('mob-line-when-off', 'on_back.mode != MacroOnBack::Mode::Off', 'true', [MOB_LINE]),
    ('mob-alarm-never', 'const bool faults_rose = faults > on_back_faults_reported;', 'const bool faults_rose = false;', [MOB_LINE]),
    ('mob-alarm-always', 'const bool faults_rose = faults > on_back_faults_reported;', 'const bool faults_rose = true;', [MOB_LINE]),
    ('mob-not-taken', 'MacroOnBack::TakeCounters(shared.macro_on_back)',
     '[&] { auto t = MacroOnBack::TakeCounters(shared.macro_on_back); shared.macro_on_back.calls.store(t.calls); return t; }()',
     [MOB_LINE]),
    ('mob-line-basic', 'full_form(BackStatsSelection::Group::Engine, BackStatsSelection::Level::Full)) {',
     'full_form(BackStatsSelection::Group::Perf, BackStatsSelection::Level::Basic)) {', [SHORT]),
    ('mob-ticks-not-converted', 'MacroOnBack::FormatMacroOnBack(on_back, ticks_per_us, seconds)',
     'MacroOnBack::FormatMacroOnBack(on_back, 1.0, seconds)', [MOB_LINE]),
    ('sst-deletions-are-another-path', 'per_s(deleted_by[8]), mib_per_s(superseded_bytes), per_s(Take(shared.superseded_kept[1])),',
     'per_s(deleted_by[7]), mib_per_s(superseded_bytes), per_s(Take(shared.superseded_kept[1])),', [SUPERSEDED]),
    ('sst-bytes-not-taken', 'const u64 superseded_bytes = Take(shared.superseded_deleted_bytes);',
     'const u64 superseded_bytes = shared.superseded_deleted_bytes.load();', [SUPERSEDED, VIDEO_MEMORY]),
    ('sst-kept-reasons-shifted', 'per_s(Take(shared.superseded_kept[1])),\n                 per_s(Take(shared.superseded_kept[2]))',
     'per_s(Take(shared.superseded_kept[2])),\n                 per_s(Take(shared.superseded_kept[1]))', [SUPERSEDED]),
    ('sst-refusals-not-taken', 'per_s(Take(shared.superseded_kept[0])), shared.superseded_alive',
     'per_s(shared.superseded_kept[0].load()), shared.superseded_alive', [SUPERSEDED]),
    ('sst-gauge-bytes-not-mib', 'shared.superseded_alive_bytes.load(std::memory_order_relaxed) >> 20);',
     'shared.superseded_alive_bytes.load(std::memory_order_relaxed) >> 10);', [SUPERSEDED]),
    ('sst-video-memory-misses-sweep', 'per_s(deleted_by[1] + deleted_by[2] + deleted_by[3]), per_s(deleted_by[8]),',
     'per_s(deleted_by[1] + deleted_by[2] + deleted_by[3]), per_s(0),', [VIDEO_MEMORY]),
    ('sst-mib-per-s-is-kib', 'return static_cast<double>(bytes) / 1024.0 / 1024.0 / seconds;',
     'return static_cast<double>(bytes) / 1024.0 / seconds;', [SUPERSEDED, VIDEO_MEMORY]),
    # draw-path-plan 19.1: the guest callbacks line is in the wrong level or group, not taken, not per second.
    ('gcb-line-basic', 'STATS_LINE(Perf, Medium, false, "{}", GuestCallbacks::Format',
     'STATS_LINE(Perf, Basic, false, "{}", GuestCallbacks::Format', [PER_LEVEL, GCB_LINE]),
    ('gcb-line-held-full', 'STATS_LINE(Perf, Medium, false, "{}", GuestCallbacks::Format',
     'STATS_LINE(Held, Full, false, "{}", GuestCallbacks::Format', [PER_LEVEL, GCB_LINE]),
    ('gcb-not-taken', 'GuestCallbacks::Take(shared.guest_callbacks), seconds)',
     '[&] { auto t = GuestCallbacks::Take(shared.guest_callbacks); shared.guest_callbacks.rows[4].cell[1].store(t.rows[4][1]); '
     'return t; }(), seconds)', [GCB_LINE]),
    ('gcb-not-per-window', 'GuestCallbacks::Take(shared.guest_callbacks), seconds)',
     'GuestCallbacks::Take(shared.guest_callbacks), 1.0)', [GCB_LINE]),
    # draw-path-plan 14.3: the line of the MD mechanism is in the wrong level or group, printed with no mechanism, or its
    # window is not taken or not per second.
    ('md-line-basic', 'STATS_LINE(Engine, Full, false, "{}", MacroReadMd::FormatMacroMd(md, seconds));',
     'STATS_LINE(Perf, Basic, false, "{}", MacroReadMd::FormatMacroMd(md, seconds));', [MD_LINE]),
    ('md-line-held-group', 'STATS_LINE(Engine, Full, false, "{}", MacroReadMd::FormatMacroMd(md, seconds));',
     'STATS_LINE(Held, Full, false, "{}", MacroReadMd::FormatMacroMd(md, seconds));', [MD_LINE]),
    ('md-line-at-drain', 'md.mode != MacroReadMd::Mode::Drain', 'true', [MD_LINE]),
    ('md-not-taken', 'MacroReadMd::TakeCounters(shared.macro_md)',
     '[&] { auto t = MacroReadMd::TakeCounters(shared.macro_md); shared.macro_md.reads.store(t.reads); return t; }()', [MD_LINE]),
    ('md-not-per-window', 'FormatMacroMd(md, seconds)', 'FormatMacroMd(md, 1.0)', [MD_LINE]),
    # 14.3, the what-if (statistics only): its line is missing, or not per second.
    ('md-what-if-missing', '            STATS_LINE(Engine, Full, false, "{}", MacroReadMd::FormatMacroMdWhatIf(md, seconds));\n', '', [MD_LINE]),
    ('md-what-if-not-per-window', 'FormatMacroMdWhatIf(md, seconds)', 'FormatMacroMdWhatIf(md, 1.0)', [MD_LINE]),
    # 14.3, the reads by macro (FrontRunOnBack what-if, statistics only): its line is missing, not per second, or not
    # right after the what-if.
    ('md-by-macro-missing', '            STATS_LINE(Engine, Full, false, "{}", MacroReadMd::FormatMacroMdByMacro(md, ticks_per_us, seconds));\n', '', [MD_LINE]),
    ('md-by-macro-not-per-window', 'FormatMacroMdByMacro(md, ticks_per_us, seconds)', 'FormatMacroMdByMacro(md, ticks_per_us, 1.0)', [MD_LINE]),
    ('md-by-macro-before-what-if', 'MacroReadMd::FormatMacroMdWhatIf(md, seconds));\n            // The reads by the class of the macro that made them: could it run whole on the back (FrontRunOnBack what-if)?\n            STATS_LINE(Engine, Full, false, "{}", MacroReadMd::FormatMacroMdByMacro(md, ticks_per_us, seconds));',
     'MacroReadMd::FormatMacroMdByMacro(md, ticks_per_us, seconds));\n            STATS_LINE(Engine, Full, false, "{}", MacroReadMd::FormatMacroMdWhatIf(md, seconds));', [MD_LINE]),
    # draw-path-plan 13: the line is in the wrong level or the wrong group.
    ('gw-line-basic', 'STATS_LINE(Held, Full, false, "{}",\n               GpuWaitOrigins::FormatGpuWaits',
     'STATS_LINE(Perf, Basic, false, "{}",\n               GpuWaitOrigins::FormatGpuWaits', [PER_LEVEL, GW_LINE]),
    ('gw-line-engine-group', 'STATS_LINE(Held, Full, false, "{}",\n               GpuWaitOrigins::FormatGpuWaits',
     'STATS_LINE(Engine, Full, false, "{}",\n               GpuWaitOrigins::FormatGpuWaits', [PER_LEVEL, GW_LINE]),
    # 13: the window's counters are read and put back (the next window repeats them).
    ('gw-not-taken', 'GpuWaitOrigins::Take(shared.gpu_waits)',
     '[&] { auto t = GpuWaitOrigins::Take(shared.gpu_waits); shared.gpu_waits.scheduler[1].count.store(t.scheduler[1].count); return t; }()',
     [GW_LINE]),
    # 13: rates over the clock of one second, not over the window.
    ('gw-not-per-window', 'Take(shared.gpu_waits), seconds, ticks_per_us));', 'Take(shared.gpu_waits), 1.0, ticks_per_us));', [GW_LINE]),
    # draw-path-plan 14.1: the line is in the wrong level (it would print at the basic level) or the wrong group.
    ('reads-line-basic', 'STATS_LINE(Engine, Full, false, "{}",\n                   MacroReadSim::FormatMacroReads',
     'STATS_LINE(Perf, Basic, false, "{}",\n                   MacroReadSim::FormatMacroReads', [PER_LEVEL, READS]),
    ('reads-line-held-group', 'STATS_LINE(Engine, Full, false, "{}",\n                   MacroReadSim::FormatMacroReads',
     'STATS_LINE(Held, Full, false, "{}",\n                   MacroReadSim::FormatMacroReads', [PER_LEVEL, READS]),
    # 14.1: the window's counters are read and put back (the next window repeats them).
    ('reads-not-taken', 'MacroReadSim::TakeCounters(shared.macro_reads)',
     '[&] { auto t = MacroReadSim::TakeCounters(shared.macro_reads); shared.macro_reads.reads.store(t.reads); return t; }()',
     [READS]),
    # 14.1: rates over one second, not over the window.
    ('reads-not-per-window', 'TakeCounters(shared.macro_reads), seconds));', 'TakeCounters(shared.macro_reads), 1.0));', [READS]),
    # draw-path-plan 11.3: the line is in the wrong group and level (it would print at the basic level).
    ('answers-line-basic', 'STATS_LINE(Held, Full, false,\n               "Held write answers',
     'STATS_LINE(Perf, Basic, false,\n               "Held write answers', [PER_LEVEL, ANSWERS]),
    # 11.3: hits printed as a count, not per second.
    ('answers-hits-not-per-second', 'per_s(mirror_hits), per_s(verify_checks)',
     'static_cast<double>(mirror_hits), per_s(verify_checks)', [ANSWERS]),
    # 11.3: the counters of a window are read and not taken (the next window, out of the level too, repeats them).
    ('answers-hits-not-taken', 'Take(shared.held_mirror_hits)', 'shared.held_mirror_hits.load()', [ANSWERS]),
    ('answers-disagree-not-taken', 'Take(shared.held_verify_disagree)', 'shared.held_verify_disagree.load()', [ANSWERS]),
    # 11.3: the process total is the window's count.
    ('answers-total-is-window', 'verify_disagree,\n               shared.held_verify_disagree_total.load(std::memory_order_relaxed));',
     'verify_disagree,\n               verify_disagree);', [ANSWERS]),
    # draw-path-plan 11.1: the line is in the wrong group and level (it would print at the basic level).
    ('locks-line-basic', 'STATS_LINE(Held, Full, false, "Lock waits by guest core',
     'STATS_LINE(Perf, Basic, false, "Lock waits by guest core', [PER_LEVEL]),
    # 11.1: counts printed as they are, not per second.
    ('locks-count-not-per-second', 'per_s(write_count), us_per_s(write_ticks), per_s(other_count)',
     'static_cast<double>(write_count), us_per_s(write_ticks), per_s(other_count)', [LOCK_LINE]),
    # 11.1: microseconds not divided by the ticks of a microsecond and the seconds.
    ('locks-ticks-not-us-per-second', 'us_per_s(write_ticks), per_s(other_count), us_per_s(other_ticks)',
     'static_cast<double>(write_ticks), per_s(other_count), us_per_s(other_ticks)', [LOCK_LINE]),
    # 11.1: the OnCPUWrite and the other cell change places.
    ('locks-cells-swapped', 'per_s(write_count), us_per_s(write_ticks), per_s(other_count), us_per_s(other_ticks)',
     'per_s(other_count), us_per_s(other_ticks), per_s(write_count), us_per_s(write_ticks)', [LOCK_LINE]),
    # 11.1: the last row is named as a core.
    ('locks-last-row-is-a-core', 'core < Core::Hardware::NUM_CPU_CORES ? fmt::format("core {}", core)',
     'core <= Core::Hardware::NUM_CPU_CORES ? fmt::format("core {}", core)', [LOCK_LINE]),
    # 11.1: the counters of a window are read and not taken, so the next window repeats them (out of the level too).
    ('locks-not-taken', 'Take(shared.core_locks[core][0].count)', 'shared.core_locks[core][0].count.load()',
     [LOCK_LINE]),
    # The item itself: the first report of a session no longer empties the counters of the game before.
    ('no-drain', '        Report(true, now_time, now_stamp, nullptr, nullptr);\n', '', [QUIET, EXACT, TOTALS]),
    # The drain runs but its log lines do not evaluate their arguments, so no Take runs.
    ('drain-skips-takes', 'DiscardLogLine(__VA_ARGS__); /* the drain */', '(void)0; /* the drain */', [QUIET, EXACT, TOTALS]),
    # The drain prints.
    ('drain-emits', '    const bool emit = !drain;', '    const bool emit = true;', [FIRST]),
    # The drain leaves the interval id of the upload records where it was: the "most resent" record of the game before
    # is still valid in the first window of the next.
    ('drain-keeps-interval',
     'const u64 interval = shared.image_upload_interval.fetch_add(1, std::memory_order_relaxed);',
     'const u64 interval = drain ? shared.image_upload_interval.load(std::memory_order_relaxed)\n'
     '                                     : shared.image_upload_interval.fetch_add(1, std::memory_order_relaxed);',
     [EXACT]),
    # The normal report loses its function name (the log line prefix).
    ('wrong-function-name', 'static void Report(bool drain,', 'static void ReportWindow(bool drain,', [SHAPE]),
    # 3.38: a line out of the level evaluates its arguments again (formats, and takes what it does not print).
    ('outside-evaluates', '        }                                                                                                              \\\n    } while (false)\n// 3.38: a line with an alarm',
     '        } else {                                                                                                       \\\n            DiscardLogLine(__VA_ARGS__);                                                                               \\\n        }                                                                                                              \\\n    } while (false)\n// 3.38: a line with an alarm', [RESIDUE]),
    # 3.39: the split front's drain waits leave the basic line again (they were on the medium Cache locks line).
    ('split-front-not-on-handoffs', '"explicit {:.0f}/s. Split front: {:.0f} drains/s waiting {:.0f} us/s, ring space {:.0f} us/s",',
     '"explicit {:.0f}/s",', [SPLIT_FRONT, E2E]),
    # 3.38: the Threads line is gone from the report.
    ('threads-line-missing', 'STATS_LINE(Perf, Basic, false, "{}",\n               Common::ThreadBudgetView::ReportLine',
     'DiscardLogLine("{}",\n               Common::ThreadBudgetView::ReportLine', [PER_LEVEL]),
    # 3.38: the spans field says a number though the spans were not measured.
    ('spans-always-measured', 'const bool spans_measured = SpanProbes();', 'const bool spans_measured = true;', [SPANS]),
    # 3.38: the census is asked at every level again.
    ('census-always-asked', 'if (BackStatsSelection::Prints(selection, BackStatsSelection::Group::Textures, BackStatsSelection::Level::Medium,\n                                       false)) {',
     'if (true) {', [CENSUS]),
    # 3.38: the GPU-written list line prints whatever the policy.
    ('gpu-lists-line-always', 'if (!emit || Core::Policy::Session().gpu_written_lists_cut) {', 'if (true) {', [POLICY]),
    # draw-path-plan 32.215: the read back line prints with fence too.
    ('read-back-line-always', '            read_back != Core::Policy::NativeReadBack::Fence) {\n            STATS_LINE(Storage, Medium, false,\n                       "Read back (native_read_back',
     '            true) {\n            STATS_LINE(Storage, Medium, false,\n                       "Read back (native_read_back', [POLICY]),
    # 3.38: the short form of an alarm prints without the alarm.
    ('alarm-only-ignores-alarm', '        if (emit && (alarm)) {', '        if (emit) {', [ALARMS]),
    # 3.38: the draw ends line keeps its full form below its level (zeros for what was not counted).
    ('draw-ends-full-below-level', 'if (full_form(BackStatsSelection::Group::Work, BackStatsSelection::Level::Medium)) {',
     'if (true) {', [SHORT]),
    # 3.38: the line of what the statistics change is gone.
    ('changes-line-missing', 'STATS_LINE(Ungrouped, Basic, false, "Statistics change the run at this level: {}", changes);',
     '(void)changes;', [CHANGES]),
    # 3.38: a game with the statistics on does not ask for the spin edges.
    ('spin-not-asked', '    Common::ThreadBudget::SetReportWanted(selection.on);\n', '', [SPIN]),
    # Levels: the alarm is ignored.
    ('alarm-ignored', 'BackStatsSelection::Level::level, (alarm))) {', 'BackStatsSelection::Level::level, false)) {',
     [ALARMS]),
    # Levels: a perf line goes to the medium level.
    ('perf-line-to-medium', 'STATS_LINE(Perf, Basic, false,\n             "Vulkan worker:',
     'STATS_LINE(Perf, Medium, false,\n             "Vulkan worker:', [PER_LEVEL, E2E]),
    # Levels: the report loses its header.
    ('no-header', 'STATS_LINE(Ungrouped, Basic, false, "Statistics report #{}', 'DiscardLogLine("Statistics report #{}',
     [HEADER, E2E]),
    # Levels: a part not recognised is not said at the start of the game.
    ('no-error-line', '        if (!selection.unknown.empty()) {', '        if (false) {', [ANNOUNCE]),
    # Levels: the line outside the report prints whatever the selection.
    ('mesh-line-always', '    return BackStatsSelection::Prints(selection, group, level, false);', '    return true;', [MESH]),
    # docs/gpu-produced-data-plan.md 15.48 item 1 and 15.51: the 3D macro and compute inline counters change places.
    ('cost-macro-inline-swapped', 'per_s(Take(lists.in_macro)),\n                   per_s(Take(lists.in_inline)),',
     'per_s(Take(lists.in_inline)),\n                   per_s(Take(lists.in_macro)),', [COST]),
    # 15.51 (b): the drain time printed as a count, not in us/s.
    ('cost-drain-as-count', 'us_per_s(Take(lists.drain_ticks))', 'per_s(Take(lists.drain_ticks))', [COST]),
    # The entries inside a method's data are read, not taken: the next window repeats them.
    ('cost-not-taken', 'per_s(Take(lists.in_method))', 'per_s(lists.in_method.load())', [COST]),
    # docs/gpu-produced-data-plan.md 15.65: S printed in ticks, not with the report's conversion.
    ('auto-snapshot-in-ticks', 'gauge(lists.auto_snapshot_ticks) / ticks_per_us', 'gauge(lists.auto_snapshot_ticks)',
     [AUTO]),
    # The log's conversion is not the report's (TicksPerMicrosecond stays 0).
    ('auto-calibration-not-kept', '        last_ticks_per_us.store(ticks_per_us, std::memory_order_relaxed);\n', '',
     [AUTO]),
    # An epoch counter read, not taken: the next window repeats it.
    ('auto-counter-not-taken', 'per_s(Take(lists.auto_rented_only))', 'per_s(lists.auto_rented_only.load())', [AUTO]),
    # The old game's gauges reach the new one.
    ('auto-gauges-kept-across-games', '    StoreAutoGauges(0.0, 0.0, 0.0, 0.0, 0.0);\n', '', [AUTO]),
]
SELECTION_MUTATIONS = [
    # The parser accepts a part it does not know, silently.
    ('parser-accepts-unknown', '                selection.unknown.emplace_back(part);', '                (void)part;',
     [PARSER, ANNOUNCE]),
    # "2" turns the verification on again, as before the levels.
    ('two-is-verify', '        } else if (part == "2" || part == "medium") {\n            take_level(Level::Medium);',
     '        } else if (part == "2" || part == "medium") {\n            take_level(Level::Medium);\n'
     '            selection.verify = selection.verify || part == "2";', [PARSER]),
]
HEADER_MUTATIONS = [
    # draw-path-plan 19.1: the notes run with statistics off, the scope is not restored or marks outside, the cached and the
    # modified reads count where they should not or in each other's cell, a thread that is not a core lands on a core.
    ('gcb-note-not-gated', 'if (GuestCallbackProbes()) {\n        shared.guest_callbacks.Add(core, kind, n);',
     'if (true) {\n        shared.guest_callbacks.Add(core, kind, n);', [GCB_SCOPE]),
    ('gcb-scope-not-gated', 'GuestReadScope(size_t core, u64 reads) : active{GuestCallbackProbes()}',
     'GuestReadScope(size_t core, u64 reads) : active{true}', [GCB_SCOPE]),
    ('gcb-scope-not-restored', 'guest_read_core = previous;', 'guest_read_core = no_guest_read;', [GCB_SCOPE]),
    ('gcb-scope-core-unclamped-to-last', 'guest_read_core = static_cast<u32>((std::min)(core, size_t{Core::Hardware::NUM_CPU_CORES}));',
     'guest_read_core = static_cast<u32>((std::min)(core, size_t{Core::Hardware::NUM_CPU_CORES - 1}));', [GCB_SCOPE]),
    ('gcb-cached-outside-scope',
     'if (guest_read_core != no_guest_read) {\n        shared.guest_callbacks.Add(guest_read_core, GuestCallbacks::Kind::CachedRead);',
     'if (true) {\n        shared.guest_callbacks.Add(guest_read_core, GuestCallbacks::Kind::CachedRead);', [GCB_SCOPE]),
    ('gcb-modified-counted-as-cached',
     'shared.guest_callbacks.Add(guest_read_core, GuestCallbacks::Kind::GpuModified);',
     'shared.guest_callbacks.Add(guest_read_core, GuestCallbacks::Kind::CachedRead);', [GCB_SCOPE]),
    ('gcb-scope-reads-not-counted', 'shared.guest_callbacks.Add(core, GuestCallbacks::Kind::SlowRead, reads);',
     'shared.guest_callbacks.Add(core, GuestCallbacks::Kind::SlowRead, 1);', [GCB_SCOPE]),
    # draw-path-plan 13: the origin timer runs without its line, counts the draw thread, or the scope sets without it.
    ('gw-timer-not-gated', 'start{!is_draw_thread && WaitOriginProbes() ? Stamp() : 0}', 'start{!is_draw_thread ? Stamp() : 0}', [GW_TIMER]),
    ('gw-timer-counts-draw-thread', 'start{!is_draw_thread && WaitOriginProbes() ? Stamp() : 0}', 'start{WaitOriginProbes() ? Stamp() : 0}', [GW_TIMER]),
    ('gw-scope-not-gated', 'explicit WaitOriginScope(GpuWaitOrigins::Origin origin) : active{WaitOriginProbes()}',
     'explicit WaitOriginScope(GpuWaitOrigins::Origin origin) : active{true}', [GW_TIMER]),
    ('gw-scope-not-restored', '            wait_origin = previous;\n', '            (void)previous;\n', [GW_TIMER]),
    ('gw-scope-origin-unused', '            wait_origin = origin;\n', '            (void)origin;\n', [GW_TIMER]),
    # 13: the sync operation wait.
    ('gw-sync-timer-not-gated', 'SyncWaitTimer() : start{WaitOriginProbes() ? Stamp() : 0}', 'SyncWaitTimer() : start{Stamp()}', [GW_SYNC]),
    ('gw-sync-callers-swapped', 'read ? GpuWaitOrigins::SyncCaller::Read : GpuWaitOrigins::SyncCaller::Other',
     'read ? GpuWaitOrigins::SyncCaller::Other : GpuWaitOrigins::SyncCaller::Read', [GW_SYNC]),
    ('gw-sync-core-fixed', 'core{guest_core}', 'core{0}', [GW_SYNC]),
    ('gw-sync-scope-not-restored', '            sync_wait_is_read = false;\n', '            (void)0;\n', [GW_SYNC]),
    ('gw-sync-scope-not-gated', 'SyncReadScope() : active{WaitOriginProbes()}', 'SyncReadScope() : active{true}', [GW_SYNC]),
    # 11.1: the two buckets change places in the table.
    ('locks-buckets-swapped',
     'by_core = &shared.core_locks[guest_core][0];\n            } else if (&counters_ == &shared.other_locks) {\n'
     '                by_core = &shared.core_locks[guest_core][1];',
     'by_core = &shared.core_locks[guest_core][1];\n            } else if (&counters_ == &shared.other_locks) {\n'
     '                by_core = &shared.core_locks[guest_core][0];', [LOCKS]),
    # 11.1: every wait is attributed to core 0.
    ('locks-always-core-0', 'by_core = &shared.core_locks[guest_core][0];', 'by_core = &shared.core_locks[0][0];',
     [LOCKS]),
    # 11.1: the timer also counts the bucket of the cached writes.
    ('locks-all-buckets', '} else if (&counters_ == &shared.other_locks) {',
     '} else if (&counters_ == &shared.other_locks || &counters_ == &shared.cached_writes) {', [LOCKS]),
    # 11.1: the accounting is not gated by the line (it runs at level 1).
    ('locks-timer-not-gated',
     'if (start != 0 && !is_draw_thread &&\n            Probes(BackStatsSelection::Group::Held, BackStatsSelection::Level::Full)) {',
     'if (start != 0 && !is_draw_thread) {', [LOCKS]),
    # 11.1: the note of the core is not gated by the line either.
    ('locks-note-not-gated',
     '    if (Probes(BackStatsSelection::Group::Held, BackStatsSelection::Level::Full)) {\n        guest_core =',
     '    if (true) {\n        guest_core =', [LOCKS]),
    # 11.1: the draw thread is counted in the rows too.
    ('locks-draw-thread-counted', 'if (start != 0 && !is_draw_thread &&', 'if (start != 0 &&', [LOCKS]),
    # 11.1: a thread that is not a guest core lands on the last guest core.
    ('locks-other-thread-is-last-core', 'size_t{Core::Hardware::NUM_CPU_CORES}));\n    }\n}',
     'size_t{Core::Hardware::NUM_CPU_CORES - 1}));\n    }\n}', [LOCKS]),
    # 11.1: the ticks of the row are not the ones of the bucket.
    ('locks-row-ticks-halved', 'Add(by_core->ticks, ticks);', 'Add(by_core->ticks, ticks / 2);', [LOCKS]),
    # 3.38: the spans also run for the full texture split only; the lock timers for the line by core only.
    ('span-probes-perf-only', 'return Probes(BackStatsSelection::Group::Perf, BackStatsSelection::Level::Medium) ||\n           Probes(BackStatsSelection::Group::Textures, BackStatsSelection::Level::Full);',
     'return Probes(BackStatsSelection::Group::Perf, BackStatsSelection::Level::Medium);', [SPANS, GATES]),
    ('lock-probes-perf-only', 'return Probes(BackStatsSelection::Group::Perf, BackStatsSelection::Level::Medium) ||\n           Probes(BackStatsSelection::Group::Held, BackStatsSelection::Level::Full);',
     'return Probes(BackStatsSelection::Group::Perf, BackStatsSelection::Level::Medium);', [GATES, LOCKS]),
    # 3.38: the "Cache locks" bucket counts at every level the timer runs.
    ('lock-bucket-not-gated', '            if (Probes(BackStatsSelection::Group::Perf, BackStatsSelection::Level::Medium)) {\n                Add(counters.count, 1);',
     '            if (true) {\n                Add(counters.count, 1);', [LOCKS]),
    # 3.38: Mark stamps whenever the statistics are on, or never moves the clock of the spans.
    ('mark-not-gated', 'if (SpanProbes()) {\n        SpanCollector& spans', 'if (true) {\n        SpanCollector& spans', [SPAN_GATE]),
    ('prepare-end-is-last-span', 'return SpanProbes() ? span_collector->last : Stamp();', 'return span_collector->last;', [SPAN_GATE]),
    # docs/critical-path-study.md 10.95: R's half of a posted draw writes into E's collector (the defect it fixes).
    ('r-writes-e-collector', 'previous = std::exchange(span_collector, &spans);', 'previous = span_collector;', [PER_THREAD]),
    # 3.38: the guest callbacks count at the basic level.
    ('gcb-probes-basic', 'return Probes(BackStatsSelection::Group::Perf, BackStatsSelection::Level::Medium);\n}\n/// Counts one JIT',
     'return probe_lines != 0;\n}\n/// Counts one JIT', [GATES, GCB_SCOPE]),
    # 11.1: the default of a thread that never noted a core is core 0.
    ('locks-default-core-0', 'inline thread_local u32 guest_core{Core::Hardware::NUM_CPU_CORES};',
     'inline thread_local u32 guest_core{0};', [LOCKS]),
]
for name, old, new, targets in chosen(HEADER_MUTATIONS):
    if header_original.count(old) != 1:
        raise RuntimeError(f'{name}: mutation target absent or not unique')
    binary = build(name, header_original.replace(old, new, 1), 'video_core/back_thread_stats.h')
    for case in targets:
        if run_case(binary, case_spec(case), ENV, OUT / f'{name}.xml', PROTOCOL) != 'kill':
            raise RuntimeError(f'{name} survived in {case}')
        print(f'{name}: assertion kill: {case}', flush=True)
GCB_FILE = ROOT / 'src/video_core/guest_callback_stats.h'
gcb_original = GCB_FILE.read_text()
GCB_MUTATIONS = [
    ('gcb-last-row-is-a-core', '(core < Cores ? "core " + std::to_string(core) : "other threads")',
     '(core <= Cores ? "core " + std::to_string(core) : "other threads")', [GCB_LINE]),
    ('gcb-write-cell-is-read', 'rate(Kind::SlowWrite) + "/s, SVCs "', 'rate(Kind::SlowRead) + "/s, SVCs "', [GCB_LINE]),
    ('gcb-cached-cell-is-slow', 'rate(Kind::CachedRead) + "/s, of them', 'rate(Kind::SlowRead) + "/s, of them', [GCB_LINE]),
    ('gcb-row-not-clamped', 'rows[(std::min)(core, Cores)]', 'rows[(std::min)(core, Cores - 1)]', [GCB_LINE]),
    ('gcb-take-not-zeroing', 'DrawPathStats::Detail::Take(counters.rows[core].cell[kind])',
     'counters.rows[core].cell[kind].load()', [GCB_LINE]),
]
for name, old, new, targets in chosen(GCB_MUTATIONS):
    if gcb_original.count(old) != 1:
        raise RuntimeError(f'{name}: mutation target absent or not unique')
    binary = build(name, gcb_original.replace(old, new, 1), 'video_core/guest_callback_stats.h')
    for case in targets:
        if run_case(binary, case_spec(case), ENV, OUT / f'{name}.xml', PROTOCOL) != 'kill':
            raise RuntimeError(f'{name} survived in {case}')
        print(f'{name}: assertion kill: {case}', flush=True)
for name, old, new, targets in chosen(SELECTION_MUTATIONS):
    if selection_original.count(old) != 1:
        raise RuntimeError(f'{name}: mutation target absent or not unique')
    binary = build(name, selection_original.replace(old, new, 1), 'video_core/back_stats_selection.h')
    for case in targets:
        if run_case(binary, case_spec(case), ENV, OUT / f'{name}.xml', PROTOCOL) != 'kill':
            raise RuntimeError(f'{name} survived in {case}')
        print(f'{name}: assertion kill: {case}', flush=True)
for name, old, new, targets in chosen(MUTATIONS):
    if original.count(old) != 1:
        raise RuntimeError(f'{name}: mutation target absent or not unique')
    text = original.replace(old, new, 1)
    if name == 'wrong-function-name':
        text = text.replace('        Report(true, now_time, now_stamp, nullptr, nullptr);', '        ReportWindow(true, now_time, now_stamp, nullptr, nullptr);')
        text = text.replace('    Report(false, now_time, now_stamp, query, context);', '    ReportWindow(false, now_time, now_stamp, query, context);')
    binary = build(name, text)
    for case in targets:
        if run_case(binary, case_spec(case), ENV, OUT / f'{name}.xml', PROTOCOL) != 'kill':
            raise RuntimeError(f'{name} survived in {case}')
        print(f'{name}: assertion kill: {case}', flush=True)
if ONLY - RAN:
    raise RuntimeError(f'unknown mutation: {sorted(ONLY - RAN)}')
print(f'{len(RAN)} mutations killed by normal assertions', flush=True)
