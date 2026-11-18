#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
# Usage: sh tools/frame-stats-harness/buffer-commands-mutants.sh [mutation-name...]
# Env:   BUFFER_COMMANDS_MUTANTS_OUT  scratch directory (default ${TMPDIR:-/tmp}/buffer-commands-mutants)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
exec python3 "$here/buffer-commands-mutants.py" "$@"
