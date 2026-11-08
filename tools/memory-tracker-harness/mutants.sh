#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Mutation check of the MemoryTracker cases: see mutants.py. Needs Catch2 3 and Python 3.
# Usage: sh tools/memory-tracker-harness/mutants.sh [--controls | mutation-name...]
set -eu
here=$(cd "$(dirname "$0")" && pwd)
exec python3 "$here/mutants.py" "$@"
