#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The proof of a pure move in the native lowering (native-shader-gaps.md S16.7, S16-D1): builds hash.cpp against this
# tree and writes, sorted, one line per native program of the dump and lowering mode (12 modes; hash.cpp says which)
# with a digest of the complete LoweredProgram. Equal files before and after a change mean every member of every result
# is equal in every mode, over this corpus only (forms the corpus lacks need their test cases).
#
# Usage: [LOWERING_FORM_BITS=refuse|warn] [LOWERING_REPORT=1] sh tools/native-lowering-diff/proof.sh <dump dir> <digest file> [<baseline digest file>]
#   LOWERING_FORM_BITS: the form-bits mode of every lowering (default refuse; native-shader-gaps.md S16.14). The lines
#   digest the members before the form-bits report either way, so both modes compare against an older baseline.
#   LOWERING_REPORT=1: each line also carries the mode and the report members (hash.cpp says the columns).
#   <dump dir>: python3 -I tools/dumps/shader_zip.py extract <dir> (docs/dumps/README.md), outside the repository.
#   With a baseline, compares the two files (cmp) and lists the first differing lines; exit 1 when they differ.
# Exit 2 (nothing is published, S16.48): a build failure, hash exiting with a status other than 0, a dump with no native
# program, a digest file in which any program lacks a mode or has one twice or has a mode hash does not list, and a
# baseline that is unreadable, empty or fails the same check. The digest file is written only after every check passed,
# so a failed run never leaves a partial file and never replaces the previous one.
# Exit 2 also when the digest file and the baseline are the same file (same path, a normalized path, a symbolic link or
# a hard link; S16.51): it is refused before anything runs. The comparison with the baseline is made on the new digests
# while they are still in the work directory and the digest file is published only afterwards, so publishing can never
# replace the reference that is being compared.
# Exit 2 also when the digest file is a directory, or a symbolic link to one (S16.58, S16-B2): mv would publish inside it
# under the name of the temporary, and the -ef guard compares the directory, not the file that would be published. It is
# refused before anything is built or written.
# Work artifacts (the hash binary, modes.txt, the raw and new digests) live in a directory this run creates inside the
# work directory and removes on every exit path (S16.54), so a baseline kept under any of their names is never written,
# replaced or removed: the baseline is checked before anything that could be a baseline is written.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root="$here/../.."
[ $# -ge 2 ] || { echo "usage: $0 <dump dir> <digest file> [<baseline>]" >&2; exit 2; }
dump=$1
digests=$2
# A directory is not a place to publish to (S16.58): mv would put the digests inside it under the name of the temporary file.
# [ -d ] follows symbolic links, so a link to a directory is refused too. Refused before the build, the mkdir and any write.
if [ -d "$digests" ]; then
    echo "the digest file $digests is a directory; give the path of the file to write" >&2
    exit 2
fi
# Identity of the file, not of the path text (-ef compares device and inode and follows symbolic links). Checked before
# anything is built or written. A digest file that does not exist yet cannot be the baseline.
if [ $# -ge 3 ] && [ -e "$digests" ] && [ "$digests" -ef "$3" ]; then
    echo "the digest file $digests and the baseline $3 are the same file; refusing to run" >&2
    exit 2
fi
out=${LOWERING_PROOF_OUT:-"${TMPDIR:-/tmp}/native-lowering-proof"}
mkdir -p "$out"
# Every work artifact of the run (hash, modes.txt, digests.raw, digests.new, anything added later) lives in a directory
# this run creates (S16.54): a file that already exists, which is what a baseline has to be, cannot be inside a
# directory that did not exist. Nothing in $out outside it is written or removed. Removed on every exit path.
wd=$(mktemp -d "$out/run.XXXXXX") || { echo "cannot create a work directory in $out" >&2; exit 2; }
[ -n "$wd" ] && [ -d "$wd" ] || { echo "cannot create a work directory in $out" >&2; exit 2; }
trap 'rm -rf "$wd"' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
trap 'exit 129' HUP
${CXX:-g++} -std=c++20 -O1 -w -I "$root/src" "$here/hash.cpp" -o "$wd/hash" || { echo "build failed" >&2; exit 2; }
report=""
[ "${LOWERING_REPORT:-0}" = 1 ] && report=report

# The set of modes is whatever hash.cpp produces (one list there); every program must have each of them once.
status=0
"$wd/hash" --modes > "$wd/modes.txt" || status=$?
[ "$status" -eq 0 ] || { echo "hash --modes failed with status $status" >&2; exit 2; }
[ -s "$wd/modes.txt" ] || { echo "hash --modes listed no mode" >&2; exit 2; }

# check_complete <file> <what>: prints "programs modes lines" and returns 0 when every program of the file has every
# mode of $wd/modes.txt exactly once; otherwise says why on stderr (the first program that is incomplete) and returns 2.
check_complete() {
    LC_ALL=C awk -v modes="$wd/modes.txt" -v what="$2" '
        BEGIN {
            while ((getline m < modes) > 0) { if (m != "" && !(m in want)) { want[m] = 1; n++ } }
            fail = ""
        }
        fail == "" {
            if (NF < 2) { fail = what ": line " NR " is malformed"; next }
            if (!($2 in want)) { fail = what ": program " $1 " has a mode this hash does not list: " $2; next }
            if (($1 SUBSEP $2) in seen) { fail = what ": program " $1 " has mode " $2 " more than once"; next }
            seen[$1 SUBSEP $2] = 1
            if (!($1 in count)) { programs[++np] = $1 }
            count[$1]++
            lines++
        }
        END {
            if (fail == "" && np == 0) fail = what ": no program"
            for (i = 1; fail == "" && i <= np; ++i)
                if (count[programs[i]] != n) fail = what ": program " programs[i] " has " count[programs[i]] " of " n " modes"
            if (fail != "") { print fail > "/dev/stderr"; exit 2 }
            print np, n, lines
        }' "$1"
}

# A baseline is checked first, so a bad one costs no run.
if [ $# -ge 3 ]; then
    [ -r "$3" ] || { echo "baseline $3 is not readable" >&2; exit 2; }
    check_complete "$3" "baseline $3" > /dev/null || exit 2
fi

# hash writes to a file of its own, so its status is seen (a pipe to sort would report sort's).
status=0
"$wd/hash" "$dump" "${LOWERING_FORM_BITS:-refuse}" $report > "$wd/digests.raw" || status=$?
[ "$status" -eq 0 ] || { echo "hash failed with status $status; no digest file written" >&2; exit 2; }
[ -s "$wd/digests.raw" ] || { echo "no native programs in $dump" >&2; exit 2; }
LC_ALL=C sort "$wd/digests.raw" > "$wd/digests.new"
counts=$(check_complete "$wd/digests.new" "digests") || exit 2
# Compare while the new digests are still in the work directory: publishing first would replace a baseline that is the
# same file (S16.51). The file is published in both outcomes (equal and different).
verdict=""
difftext=""
if [ $# -ge 3 ]; then
    if cmp -s "$3" "$wd/digests.new"; then
        verdict=equal
    else
        verdict=different
        difftext=$(diff "$3" "$wd/digests.new" | head -20) || true
    fi
fi
mv "$wd/digests.new" "$digests"
programs=${counts%% *}
rest=${counts#* }
modes=${rest%% *}
lines=${rest#* }
echo "programs: $programs, modes: $modes, lines: $lines, accepted lines: $(grep -c ' OK ' "$digests" || true)"
echo "sha256: $(sha256sum "$digests" | cut -d' ' -f1)  $digests"
if [ "$verdict" = equal ]; then
    echo "EQUAL to the baseline $3"
elif [ "$verdict" = different ]; then
    echo "DIFFERENT from the baseline $3:"
    printf '%s\n' "$difftext"
    exit 1
fi
