#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Mutation check for inventory 7.8 step 1: see composite-owner-mutants.py. Needs Catch2 3 and Python 3.
# Usage: sh tools/frame-stats-harness/composite-owner-mutants.sh [--controls | mutation-name...]
set -eu
here=$(cd "$(dirname "$0")" && pwd)
exec python3 "$here/composite-owner-mutants.py" "$@"
