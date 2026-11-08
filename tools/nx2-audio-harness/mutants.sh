#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Shared Catch2 executor: normal assertions kill; build, selection, crash and protocol failures stop the round.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
exec python3 "$here/mutants.py" "$@"
