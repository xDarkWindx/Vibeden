#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
import os
import subprocess
from pathlib import Path
import sys
sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/common'))
from header_mutants import main
HEADER = 'core/hle/kernel/address_arbiter_contract.h'
MUTATIONS = {
    'compare-low32': ('return current == value;', 'return Low32(current) == Low32(value);'),
    'align-four': ('WaitIfEqual64 ? 8 : 4', 'WaitIfEqual64 ? 4 : 4'),
    'legacy-equal64': ('return current == Low32(value);', 'return current == value;'),
    'legacy-less64': ('return current < Low32(value);', 'return current < value;'),
    'read-invalid': ('if (!valid(address, sizeof(s64)))', 'if (false && !valid(address, sizeof(s64)))'),
}
if __name__ == '__main__':
    args = sys.argv[1:]
    if args == ['wrappers']:
        extracted = Path('/tmp/k1-wrapper-source')
        extracted.mkdir(exist_ok=True)
        header = extracted / 'k1_wrappers.h'
        subprocess.run([sys.executable, '-I', str(ROOT / 'tools/address-arbiter-harness/extract.py'), str(header)], check=True)
        mutations = {
            'truncate-X2': ('int64_t value = Convert<int64_t>(GetArg64(args, 2));', 'int32_t value = Convert<int32_t>(GetArg64(args, 2));'),
            'truncate-r3': ('value_gather[1] = GetArg32(args, 3);', 'value_gather[1] = 0;'),
        }
        sys.exit(main(ROOT, header, 'k1_wrappers.h', ROOT / 'src/tests/core/address_arbiter_wrappers.cpp',
                      '[k1-wrapper]', mutations, Path(os.environ.get('K1_MUTANTS_OUT', '/tmp/k1-wrapper-mutants')),
                      'K1 wrapper mutations', [], compile_args=['-O2', '-DK1_WRAPPER_EXTRACT', '-Wno-unused-parameter']))
    if args == ['range']:
        HEADER = 'core/virtual_address_range.h'
        MUTATIONS = {'accept-wrap': ('if (size > std::numeric_limits<u64>::max() - base)', 'if (false && size > std::numeric_limits<u64>::max() - base)')}
        args = []
    sys.exit(main(ROOT, ROOT / 'src' / HEADER, HEADER,
                  ROOT / 'src/tests/core/address_arbiter_contract.cpp', '[k1]', MUTATIONS,
                  Path(os.environ.get('K1_MUTANTS_OUT', '/tmp/k1-mutants')), 'K1 mutations', args))
