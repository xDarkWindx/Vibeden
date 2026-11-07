#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root="$here/../.."
out=${POLICY_OUT:-"${TMPDIR:-/tmp}/policy-harness"}
mkdir -p "$out"
CXX=${CXX:-g++}
common="-std=c++20 -Wall -Wextra -Werror -pthread -I $root/tools/list-diag-harness/stub -I $root/src"
src="$root/src/tests/common/policy.cpp $root/src/tests/common/policy_session_peer.cpp"
rm -f "$out/ph" "$out/ph-asan"
printf '== build: -O2\n'
$CXX $common -O2 $src -lCatch2Main -lCatch2 -o "$out/ph"
printf '== build: ASan+UBSan\n'
$CXX $common -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all $src -lCatch2Main -lCatch2 -o "$out/ph-asan"
python3 "$here/scenarios.py" "$out/ph" "$out/ph-asan"
