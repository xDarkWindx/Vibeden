#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Tests of proof.sh (native-shader-gaps.md S16.48, S16-B1): the real script is driven with a substitute CXX that, instead
# of compiling hash.cpp, installs a scripted `hash` (it prints a fixed list of modes for --modes, and for a dump prints
# a fixed text and exits with a fixed status). What is under test is the wrapper: a failing producer, a partial or empty
# output, a program with a missing, repeated or unknown mode, and a bad or different baseline must never be reported as
# a proof. Exit status 0/1/2 and the digest file are checked for each case.
# S16.51 (S16-B2) adds the cases in which the digest file and the baseline are the same file (by identical path, by a
# path with ./ and .., by a symbolic link, by a hard link): refused with exit 2 and the baseline intact byte for byte;
# and a case with separate files that checks the baseline stays untouched while the digest file is published.
# S16.58 adds the cases in which the digest file is a directory or a link to one (refused, exit 2, nothing written).
# S16.54 adds the cases in which the baseline sits under an old fixed name of the tool's artifacts in the work directory
# (and no run directory is left behind).
#
# Usage: sh tools/native-lowering-diff/proof_tests.sh [<proof.sh to test, default the one beside this file>]
# The second form is how the mutations of the S16.48 run are applied: a mutated copy of proof.sh is passed here. It must
# sit next to hash.cpp (the script finds its sources by its own path), so the copy goes in this folder and is deleted.
#   PROOF_TESTS_OUT (default ${TMPDIR:-/tmp}/native-proof-tests): work directory.
# Exit 0 when every case passes; exit 1 and the names of the failing cases otherwise.
set -u
here=$(cd "$(dirname "$0")" && pwd)
proof=${1:-"$here/proof.sh"}
work=${PROOF_TESTS_OUT:-"${TMPDIR:-/tmp}/native-proof-tests"}
rm -rf "$work"
mkdir -p "$work"

# The substitute CXX: copies the scripted hash to the -o target.
cat > "$work/cxx" <<EOF
#!/bin/sh
while [ \$# -gt 0 ]; do
    if [ "\$1" = -o ]; then shift; target=\$1; fi
    shift
done
cp "$work/scripted_hash" "\$target" && chmod +x "\$target"
EOF
chmod +x "$work/cxx"

failed=""
cases=0

# line <program> <mode>: one digest line as hash prints it.
line() { printf '%s %s 00000000000000000000000000000000 OK 0 \n' "$1" "$2"; }
# program <program> <modes...>: all lines of one program.
program() { p=$1; shift; for m in "$@"; do line "$p" "$m"; done; }
# full: two programs with the three modes of the scripted hash (A, B, C).
full() { program p1 A B C; program p2 A B C; }

# script_hash <status> <stdout file>: installs the scripted hash (--modes lists A, B, C).
script_hash() {
    cat > "$work/scripted_hash" <<EOF
#!/bin/sh
if [ "\$1" = --modes ]; then printf 'A\nB\nC\n'; exit 0; fi
cat "$2"
exit $1
EOF
}

# run_case <name> <expected status> <expected digest file: present|absent|old> [baseline file]: runs proof.sh.
run_case() {
    name=$1 want=$2 file=$3 base=${4:-}
    cases=$((cases + 1))
    rm -f "$work/digests"
    [ "$file" = old ] && echo "previous digests" > "$work/digests"
    if [ -n "$base" ]; then
        CXX="$work/cxx" LOWERING_PROOF_OUT="$work/proof_out" sh "$proof" "$work/dump" "$work/digests" "$base" > "$work/stdout" 2> "$work/stderr"
    else
        CXX="$work/cxx" LOWERING_PROOF_OUT="$work/proof_out" sh "$proof" "$work/dump" "$work/digests" > "$work/stdout" 2> "$work/stderr"
    fi
    got=$?
    ok=1
    [ "$got" = "$want" ] || ok=0
    case $file in
        absent) [ ! -e "$work/digests" ] || ok=0 ;;
        present) [ -s "$work/digests" ] || ok=0 ;;
        old) [ "$(cat "$work/digests" 2> /dev/null)" = "previous digests" ] || ok=0 ;;
    esac
    # A refusal must say so: nothing may announce a proof on a refused run.
    if [ "$want" = 2 ] && grep -q 'EQUAL\|DIFFERENT\|^programs:' "$work/stdout"; then ok=0; fi
    if [ "$ok" = 1 ]; then
        echo "ok   $name (exit $got)"
    else
        echo "FAIL $name: exit $got (wanted $want), digest file wanted $file"
        sed 's/^/       stdout: /' "$work/stdout"
        sed 's/^/       stderr: /' "$work/stderr"
        failed="$failed $name"
    fi
}

mkdir -p "$work/dump"
full > "$work/full.txt"
full > "$work/baseline_equal.txt"
# The digests of the scripted hash are sorted by proof.sh; the baselines are written in sorted order.
LC_ALL=C sort "$work/baseline_equal.txt" -o "$work/baseline_equal.txt"
{ program p1 A B C; program p2 A B C | sed 's/00000000000000000000000000000000/11111111111111111111111111111111/'; } | LC_ALL=C sort > "$work/baseline_diff.txt"
program p1 A B C > "$work/p1_only.txt"
program p1 A B > "$work/p1_short.txt"
: > "$work/empty.txt"

script_hash 0 "$work/full.txt"
run_case "complete output, no baseline" 0 present
run_case "complete output, equal baseline" 0 present "$work/baseline_equal.txt"
run_case "complete output, different baseline" 1 present "$work/baseline_diff.txt"

# The producer fails after printing part of the output (what the reviewer's probe did: one line, exit 42).
printf '%s\n' "$(line p1 A)" > "$work/partial.txt"
script_hash 42 "$work/partial.txt"
run_case "failure after partial output" 2 absent
run_case "failure after partial output keeps the previous file" 2 old
# The producer fails after printing everything: still not a proof.
script_hash 3 "$work/full.txt"
run_case "failure after complete output" 2 absent

script_hash 0 "$work/empty.txt"
run_case "empty output with status 0" 2 absent

{ program p1 A B C; program p2 A C; } > "$work/missing_mode.txt"
script_hash 0 "$work/missing_mode.txt"
run_case "a program without one of the modes" 2 absent

{ program p1 A B C; program p2 A B C; line p2 B; } > "$work/repeated_mode.txt"
script_hash 0 "$work/repeated_mode.txt"
run_case "a mode twice in one program" 2 absent

{ program p1 A B C; program p2 A B C D; } > "$work/unknown_mode.txt"
script_hash 0 "$work/unknown_mode.txt"
run_case "a mode the hash does not list" 2 absent

# Same count of lines as a complete output, but one program has a mode twice and lacks another.
{ program p1 A B C; program p2 A A C; } > "$work/swapped_mode.txt"
script_hash 0 "$work/swapped_mode.txt"
run_case "right line count, wrong modes" 2 absent

script_hash 0 "$work/full.txt"
run_case "partial baseline against a complete run" 2 absent "$work/p1_short.txt"
# A complete baseline with fewer programs is a valid, different baseline (not a partial one).
run_case "complete baseline of fewer programs" 1 present "$work/p1_only.txt"
run_case "empty baseline" 2 absent "$work/empty.txt"
run_case "missing baseline" 2 absent "$work/no_such_baseline.txt"

# S16.51: the digest file and the baseline are the same file (a valid baseline that differs from the new output).
# same_case <name> <how: path|dotted|symlink|hardlink>: the baseline is a copy of baseline_diff.txt; the digest file
# argument designates it in the given way. Wanted: exit 2, no verdict on stdout, the baseline intact byte for byte.
same_case() {
    name=$1 how=$2
    cases=$((cases + 1))
    rm -rf "$work/same"
    mkdir -p "$work/same/sub"
    cp "$work/baseline_diff.txt" "$work/same/base.txt"
    cp "$work/baseline_diff.txt" "$work/same/orig.txt"
    case $how in
        path) target="$work/same/base.txt" ;;
        dotted) target="$work/same/sub/../base.txt" ;;
        symlink) ln -s base.txt "$work/same/link.txt"; target="$work/same/link.txt" ;;
        hardlink) ln "$work/same/base.txt" "$work/same/hard.txt"; target="$work/same/hard.txt" ;;
    esac
    CXX="$work/cxx" LOWERING_PROOF_OUT="$work/proof_out" sh "$proof" "$work/dump" "$target" "$work/same/base.txt" > "$work/stdout" 2> "$work/stderr"
    got=$?
    ok=1
    [ "$got" = 2 ] || ok=0
    cmp -s "$work/same/orig.txt" "$work/same/base.txt" || ok=0
    [ ! -L "$target" ] || [ -L "$work/same/link.txt" ] || ok=0
    if grep -q 'EQUAL\|DIFFERENT\|^programs:' "$work/stdout"; then ok=0; fi
    if [ "$ok" = 1 ]; then
        echo "ok   $name (exit $got)"
    else
        echo "FAIL $name: exit $got (wanted 2), baseline intact: $(cmp -s "$work/same/orig.txt" "$work/same/base.txt" && echo yes || echo NO)"
        sed 's/^/       stdout: /' "$work/stdout"
        sed 's/^/       stderr: /' "$work/stderr"
        failed="$failed $name"
    fi
}
script_hash 0 "$work/full.txt"
same_case "digest file is the baseline (same path)" path
same_case "digest file is the baseline (path with ./ and ..)" dotted
same_case "digest file is the baseline (symbolic link)" symlink
same_case "digest file is the baseline (hard link)" hardlink

# Separate files, different digests: the baseline is untouched and the digest file is published with the new output.
cases=$((cases + 1))
cp "$work/baseline_diff.txt" "$work/base_sep.txt"
rm -f "$work/digests"
CXX="$work/cxx" LOWERING_PROOF_OUT="$work/proof_out" sh "$proof" "$work/dump" "$work/digests" "$work/base_sep.txt" > "$work/stdout" 2> "$work/stderr"
got=$?
if [ "$got" = 1 ] && cmp -s "$work/baseline_diff.txt" "$work/base_sep.txt" && cmp -s "$work/digests" "$work/baseline_equal.txt" && grep -q '^DIFFERENT' "$work/stdout"; then
    echo "ok   separate files: baseline untouched, digest file published (exit $got)"
else
    echo "FAIL separate files: baseline untouched, digest file published: exit $got"
    failed="$failed separate-files"
fi

# S16.54: the baseline is a file kept in the work directory under a name the tool once used for its own artifacts
# (hash, modes.txt, digests.raw, digests.new), or reached through a symbolic link or a normalized path to one of them.
# The producer is complete and its digests differ: the answer is that of any baseline (exit 1, DIFFERENT) and the
# baseline is intact byte for byte. The tool's artifacts now live in a directory the run creates and removes.
# artifact_case <name> <how: plain:<file>|symlink|dotted>
artifact_case() {
    name=$1 how=$2
    cases=$((cases + 1))
    rm -rf "$work/proof_out"
    mkdir -p "$work/proof_out/sub"
    case $how in
        plain:*) base="$work/proof_out/${how#plain:}" ;;
        symlink) base="$work/proof_out/link.txt" ;;
        dotted) base="$work/proof_out/sub/../digests.new" ;;
    esac
    case $how in
        symlink) cp "$work/baseline_diff.txt" "$work/proof_out/digests.raw"; ln -s digests.raw "$base" ;;
        dotted) cp "$work/baseline_diff.txt" "$work/proof_out/digests.new" ;;
        *) cp "$work/baseline_diff.txt" "$base" ;;
    esac
    rm -f "$work/digests"
    CXX="$work/cxx" LOWERING_PROOF_OUT="$work/proof_out" sh "$proof" "$work/dump" "$work/digests" "$base" > "$work/stdout" 2> "$work/stderr"
    got=$?
    ok=1
    [ "$got" = 1 ] || ok=0
    grep -q '^DIFFERENT' "$work/stdout" || ok=0
    case $how in
        symlink) [ -L "$base" ] && cmp -s "$work/baseline_diff.txt" "$work/proof_out/digests.raw" || ok=0 ;;
        dotted) cmp -s "$work/baseline_diff.txt" "$work/proof_out/digests.new" || ok=0 ;;
        *) cmp -s "$work/baseline_diff.txt" "$base" || ok=0 ;;
    esac
    if [ "$ok" = 1 ]; then
        echo "ok   $name (exit $got)"
    else
        echo "FAIL $name: exit $got (wanted 1, DIFFERENT, baseline intact)"
        sed 's/^/       stdout: /' "$work/stdout"
        sed 's/^/       stderr: /' "$work/stderr"
        failed="$failed $name"
    fi
}
script_hash 0 "$work/full.txt"
artifact_case "baseline kept as the old hash name" plain:hash
artifact_case "baseline kept as the old modes.txt name" plain:modes.txt
artifact_case "baseline kept as the old digests.raw name" plain:digests.raw
artifact_case "baseline kept as the old digests.new name" plain:digests.new
artifact_case "baseline reached by a symbolic link to digests.raw" symlink
artifact_case "baseline reached by a normalized path to digests.new" dotted

# The run directory does not remain after success, difference or error: the work directory is left as it was found.
# leftover_case <name> <expected status> <baseline or empty>
leftover_case() {
    name=$1 want=$2 base=${3:-}
    cases=$((cases + 1))
    rm -rf "$work/proof_out"
    mkdir -p "$work/proof_out"
    rm -f "$work/digests"
    if [ -n "$base" ]; then
        CXX="$work/cxx" LOWERING_PROOF_OUT="$work/proof_out" sh "$proof" "$work/dump" "$work/digests" "$base" > "$work/stdout" 2> "$work/stderr"
    else
        CXX="$work/cxx" LOWERING_PROOF_OUT="$work/proof_out" sh "$proof" "$work/dump" "$work/digests" > "$work/stdout" 2> "$work/stderr"
    fi
    got=$?
    left=$(ls -A "$work/proof_out")
    if [ "$got" = "$want" ] && [ -z "$left" ]; then
        echo "ok   $name (exit $got, nothing left)"
    else
        echo "FAIL $name: exit $got (wanted $want), left in the work directory: $left"
        failed="$failed $name"
    fi
}
script_hash 0 "$work/full.txt"
leftover_case "no run directory left after success" 0
leftover_case "no run directory left after a difference" 1 "$work/baseline_diff.txt"
script_hash 42 "$work/partial.txt"
leftover_case "no run directory left after an error" 2

# S16.58 (S16-B2): the digest file argument is a directory, or a symbolic link to one, holding a file named digests.new
# (the reference, as the reviewer's probe had it). Wanted: exit 2, the reference intact byte for byte, nothing new in the
# directory, no run directory left, no verdict on stdout.
# dir_case <name> <how: dir|symlink>
dir_case() {
    name=$1 how=$2
    cases=$((cases + 1))
    rm -rf "$work/proof_out" "$work/dirout"
    mkdir -p "$work/proof_out" "$work/dirout/real"
    cp "$work/baseline_diff.txt" "$work/dirout/real/digests.new"
    case $how in
        dir) target="$work/dirout/real" ;;
        symlink) ln -s real "$work/dirout/link"; target="$work/dirout/link" ;;
    esac
    CXX="$work/cxx" LOWERING_PROOF_OUT="$work/proof_out" sh "$proof" "$work/dump" "$target" "$work/dirout/real/digests.new" > "$work/stdout" 2> "$work/stderr"
    got=$?
    ok=1
    [ "$got" = 2 ] || ok=0
    cmp -s "$work/baseline_diff.txt" "$work/dirout/real/digests.new" || ok=0
    [ "$(ls -A "$work/dirout/real")" = "digests.new" ] || ok=0
    [ -z "$(ls -A "$work/proof_out")" ] || ok=0
    if grep -q 'EQUAL\|DIFFERENT\|^programs:' "$work/stdout"; then ok=0; fi
    if [ "$ok" = 1 ]; then
        echo "ok   $name (exit $got)"
    else
        echo "FAIL $name: exit $got (wanted 2); directory holds: $(ls -A "$work/dirout/real" | tr '\n' ' ')"
        sed 's/^/       stdout: /' "$work/stdout"
        sed 's/^/       stderr: /' "$work/stderr"
        failed="$failed $name"
    fi
}
script_hash 0 "$work/full.txt"
dir_case "digest file is a directory" dir
dir_case "digest file is a symbolic link to a directory" symlink

echo "cases: $cases"
if [ -n "$failed" ]; then
    echo "FAILED:$failed"
    exit 1
fi
echo "all cases passed"
