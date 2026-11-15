#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The Switch 2 hardware audio codec behind hwopus command 100 (ported from zortos293/lichii e30c43d): builds the wire
# checks and batch state (src/core/hle/service/audio/hardware_audio_codec_protocol.cpp) and the batch Opus decoder
# (src/audio_core/opus/batch_decoder.cpp, with the real ADSP decode objects and the host libopus) with their Catch2
# files of src/tests/core, -O2 and ASan+UBSan. The cases that need Core::System (src/tests/core/hardware_audio_codec.cpp)
# run only in tests.exe. Needs g++, Catch2 3, libopus-dev and the fmt 10 headers of the IR suite
# (tools/native-shader-harness/ir_suite.sh fetches them to ${TMPDIR:-/tmp}/native-ir/fmtinc).
# Usage: sh tools/hwacod-harness/run.sh   Env: HWACOD_OUT (default ${TMPDIR:-/tmp}/hwacod-harness), HWACOD_BUILDS (o2 asan)
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
out=${HWACOD_OUT:-"${TMPDIR:-/tmp}/hwacod-harness"}
fmt=${HWACOD_FMT:-"${TMPDIR:-/tmp}/native-ir/fmtinc"}
[ -d "$fmt" ] || { echo "hwacod-harness: no fmt headers in $fmt (run tools/native-shader-harness/ir_suite.sh once)"; exit 2; }
mkdir -p "$out"
sources="src/core/hle/service/audio/hardware_audio_codec_protocol.cpp src/audio_core/opus/batch_decoder.cpp
src/audio_core/adsp/apps/opus/opus_decode_object.cpp src/audio_core/adsp/apps/opus/opus_multistream_decode_object.cpp
src/tests/core/hardware_audio_codec_protocol.cpp src/tests/core/batch_decoder.cpp tools/hwacod-harness/stubs.cpp"
for build in ${HWACOD_BUILDS:-o2 asan}; do
    case "$build" in
        o2) flags="-O2";;
        asan) flags="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all";;
    esac
    files=""
    for f in $sources; do files="$files $root/$f"; done
    rm -f "$out/$build"
    ${CXX:-g++} -std=c++20 -w $flags -DFMT_HEADER_ONLY -I "$fmt" -I "$root/src" -I /usr/include/opus $files \
        -lCatch2Main -lCatch2 -lopus -o "$out/$build"
    echo "== $build"
    "$out/$build" '[hwacod]'
done
echo "hwacod-harness: all runs passed"
