#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Mutation check of the T1/G2 native-shader cases: see ir_mutants.py (run ir_suite.sh first).
# Usage: sh tools/native-shader-harness/ir_mutants.sh [--controls | mutation-name...]
set -eu
here=$(cd "$(dirname "$0")" && pwd)
exec python3 "$here/ir_mutants.py" "$@"
