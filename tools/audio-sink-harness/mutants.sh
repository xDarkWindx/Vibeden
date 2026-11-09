#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# G1.1 mutation: circular_buffer_sink_info.cpp with the pre-fix CleanUp (state read as DeviceState). Expect the run to FAIL.
# Control: the unmodified copy must pass.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
out=${AUDIO_SINK_OUT:-/tmp/audio-sink-harness}
mkdir -p "$out"
src=$root/src/audio_core/renderer/sink/circular_buffer_sink_info.cpp
python3 - "$src" "$out/mutant.cpp" "$out/control.cpp" <<'PY'
import sys
s = open(sys.argv[1]).read()
a = s.index("void CircularBufferSinkInfo::CleanUp() {")
b = s.index("    parameter.fill(0);", a)
old = '''    auto state_{reinterpret_cast<DeviceState*>(state.data())};

    if (state_->upsampler_info) {
        state_->upsampler_info->manager->Free(state_->upsampler_info);
        state_->upsampler_info = nullptr;
    }

'''
m = s[:a] + "void CircularBufferSinkInfo::CleanUp() {\n" + old + s[b:]
m = m.replace('#include "audio_core/renderer/sink/circular_buffer_sink_info.h"\n',
              '#include "audio_core/renderer/sink/circular_buffer_sink_info.h"\n#include "audio_core/renderer/upsampler/upsampler_manager.h"\n')
open(sys.argv[2], "w").write(m)
open(sys.argv[3], "w").write(s)
PY
status=0
echo "== control (no mutation)"
SINK_SRC_OVERRIDE=$out/control.cpp sh "$root/tools/audio-sink-harness/run.sh" >"$out/control.log" 2>&1 || status=1
tail -2 "$out/control.log"
[ $status = 0 ] || { echo "control FAILED"; exit 1; }
echo "== mutant: DeviceState read in the circular CleanUp"
if SINK_SRC_OVERRIDE=$out/mutant.cpp sh "$root/tools/audio-sink-harness/run.sh" >"$out/mutant.log" 2>&1; then
    echo "mutant SURVIVED"; exit 1
fi
grep -E "FAILED|ERROR|runtime error|test cases:|SEGV" "$out/mutant.log" | head -8
echo "audio-sink-harness mutants: killed"
