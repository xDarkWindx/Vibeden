#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The translation fingerprint of the dump archive (docs/architecture-plan.md 12.6, R1): the hidden case
# [.native-shader-captured] of src/tests/video_core/native_shader_captured.cpp over the whole archive
# (docs/dumps/shaders.zip, extracted afresh), with the host and profile of the user's RTX machine
# (docs/reference/host-rtx5060ti-610.88/host-facts.txt) and the compute storage buffer limit the Vulkan cache passes
# (the case's default, 128), emitting every program with the real SPIR-V backend; fingerprint.py digests per program
# the module and the info report line and writes or checks docs/dumps/translation.fingerprint (the IR is not kept: its
# dumps of the whole archive take more than 1 GB).
#
# Usage: NATIVE_MESH_SIRIT=/path/to/sirit-v1.0.5 sh tools/native-shader-harness/fingerprint.sh check|check-modules|write [file]
#   check  fails (1) when the output changed while TRANSLATION_REVISION and the Vulkan cache version did not, naming the
#          programs; says STALE (2) when the archive or the facts changed; see fingerprint.py for every outcome
#   check-modules  the same, comparing the modules only (not the info report lines): for a change that adds report
#          fields, before the file is regenerated with it
#   write  regenerates the file (default docs/dumps/translation.fingerprint); commit it with the change that moved it
# Env: NATIVE_FP_OUT   work directory (default ${TMPDIR:-/tmp}/native-fp); the IR objects go to $NATIVE_FP_OUT/ir, the
#                      backend objects to $NATIVE_FP_OUT/mesh, the run (archive, modules, report; ~300 MB) to $NATIVE_FP_OUT/run
#      NATIVE_FP_FACTS another facts file (for example the AMD one); write the result to a file of your own then, the
#                      committed fingerprint is the RTX one and check says STALE against another
# The case runs with a clean environment (no EDEN_POLICY nor other EDEN_* of the caller), so the policies are their
# defaults. Its own failures (14 compute programs of the archive, docs/gpu-contract-inventory.md 7.9.47) are part of
# the fingerprint, not an error of this script; a case that does not finish is. About 90 s for the run, plus the build
# the first time (about 5 minutes on 4 cores). Needs what ir_suite.sh and native-mesh-harness/run.sh need.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
mode=${1:?usage: fingerprint.sh check|check-modules|write [file]}
case "$mode" in check|check-modules|write) ;; *) echo "fingerprint.sh: unknown mode $mode" >&2; exit 64 ;; esac
file=${2:-"$root/docs/dumps/translation.fingerprint"}
out=${NATIVE_FP_OUT:-"${TMPDIR:-/tmp}/native-fp"}
facts=${NATIVE_FP_FACTS:-"$root/docs/reference/host-rtx5060ti-610.88/host-facts.txt"}
facts=$(cd "$(dirname "$facts")" && pwd)/$(basename "$facts")
: "${NATIVE_MESH_SIRIT:?set NATIVE_MESH_SIRIT to the Sirit v1.0.5 source}"

# The IR objects (ir_suite.sh) and the backend objects, rebuilt from this tree when a source or header changed.
NATIVE_IR_OUT="$out/ir" NATIVE_MESH_OUT="$out/mesh" NATIVE_MESH_BUILD_ONLY=1 sh "$root/tools/native-mesh-harness/run.sh"

run="$out/run"
rm -rf "$run"
mkdir -p "$run"
python3 -I "$root/tools/dumps/shader_zip.py" extract "$run/dump" > /dev/null
echo "$facts" > "$run/facts.txt"
start=$(date +%s)
status=0
env -i PATH="$PATH" HOME="${HOME:-/tmp}" TMPDIR="${TMPDIR:-/tmp}" \
    NATIVE_IR_OUT="$out/ir" NATIVE_IR_TEST=native_shader_captured.cpp NATIVE_IR_BACKEND_OBJ="$out/mesh/obj" \
    EDEN_NATIVE_SHADER_FIXTURES="$run/dump" EDEN_NATIVE_HOST_FACTS="$facts" EDEN_NATIVE_SPIRV_CHECK=1 \
    EDEN_NATIVE_SPIRV_OUT="$run/spv" EDEN_NATIVE_INFO_REPORT="$run/report.txt" \
    sh "$here/ir_suite.sh" '[.native-shader-captured]' > "$run/case.log" 2>&1 || status=$?
echo "fingerprint: case ran in $(( $(date +%s) - start )) s (exit $status; its log: $run/case.log)"
# The case's totals: "test cases: ... / assertions: ..." on two lines, or "All tests passed (...)".
{ grep -E '^(test cases|assertions):' "$run/case.log" | tr '\n' ';' | sed 's/;$//; s/;/; /'
  grep -E '^All tests passed' "$run/case.log" || true; } > "$run/totals.txt"
python3 -I "$here/fingerprint.py" "$mode" "$run" "$file"
