#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Tests of the build identity of the two object builders (docs/architecture-plan.md 12.8, R1-B2): the REAL ir_suite.sh
# (NATIVE_IR_BUILD_ONLY=1) and the REAL native-mesh-harness/run.sh (NATIVE_MESH_BUILD_ONLY=1) are copied into minimal
# fixture trees (A and B) that are prepared, with old modification times, before any build. A fixture has no real
# translator: each source is an empty translation unit except one, whose function returns 1 in tree A and 2 in tree B.
# The test links that object with a main that prints the value, so it sees which tree's object a build left behind.
# The backend builder runs without the real Sirit: a fixture Sirit folder holds empty sources, and the SPIRV-Headers
# clone it would make is pre-created. Nothing is fetched and the real compiler and make are used.
#
# Usage: sh tools/native-shader-harness/build_identity_tests.sh [<ir_suite.sh dir>]
#   The optional argument is a folder with a mutated copy of ir_suite.sh / build_identity.sh to test instead of this
#   folder's (how the mutation of the 12.9 run was applied). BUILD_IDENTITY_TESTS_OUT: work directory
#   (default ${TMPDIR:-/tmp}/native-build-identity-tests). Exit 0 when every case passes; 1 and the failing cases otherwise.
set -u
here=$(cd "$(dirname "$0")" && pwd)
srcdir=${1:-"$here"}
mesh_run="$here/../native-mesh-harness/run.sh"
work=${BUILD_IDENTITY_TESTS_OUT:-"${TMPDIR:-/tmp}/native-build-identity-tests"}
rm -rf "$work"
mkdir -p "$work"
failed=""
cases=0

# mktree <name> <value>: a fixture tree with the scripts under test and one object-defining source.
mktree() {
    t="$work/$1"
    mkdir -p "$t/tools/native-shader-harness" "$t/tools/native-mesh-harness" "$t/src/shader_recompiler/frontend" \
        "$t/src/shader_recompiler/ir_opt" "$t/src/shader_recompiler/backend/spirv" "$t/src/common"
    cp "$srcdir/ir_suite.sh" "$srcdir/build_identity.sh" "$t/tools/native-shader-harness/"
    cp "$mesh_run" "$t/tools/native-mesh-harness/run.sh"
    : > "$t/tools/native-shader-harness/log_stub.cpp"
    for f in assert cityhash settings settings_common; do : > "$t/src/common/$f.cpp"; done
    printf 'int tree_value() { return %s; }\n' "$2" > "$t/src/shader_recompiler/frontend/probe.cpp"
    printf 'int backend_value() { return %s; }\n' "$2" > "$t/src/shader_recompiler/backend/spirv/probe_be.cpp"
    # Older than any object a later build makes, as two trees opened before the run are.
    find "$t" -type f -exec touch -d '2 days ago' {} +
}
# mkout <dir>: an output directory that already has the headers the builders would fetch.
mkout() {
    mkdir -p "$1/fmtinc/fmt" "$1/spvinc/spirv/unified1"
    : > "$1/fmtinc/fmt/format.h"
    : > "$1/spvinc/spirv/unified1/spirv.hpp11"
}
# mksirit <dir>: a Sirit folder of empty sources; its headers dir is pre-created for run.sh.
mksirit() {
    mkdir -p "$1/src/instructions" "$1/include"
    : > "$1/src/sirit.cpp"; : > "$1/src/instructions/x.cpp"
}
cat > "$work/main_ir.cpp" <<'XX'
#include <cstdio>
int tree_value();
int main() { std::printf("%d\n", tree_value()); }
XX
cat > "$work/main_be.cpp" <<'XX'
#include <cstdio>
int backend_value();
int main() { std::printf("%d\n", backend_value()); }
XX

# ir_build <tree> <out>: runs the tree's ir_suite.sh; the output goes to $work/last.log. Value of the object left: ir_value.
# R1-B3: a build that a case expects to succeed and that does not fails the suite at once (build_failed), with the tail of
# the log of that very build; the case that reads the object afterwards cannot then count a missing object as a rebuild.
ir_build() {
    NATIVE_IR_BUILD_ONLY=1 NATIVE_IR_OUT="$2" sh "$1/tools/native-shader-harness/ir_suite.sh" > "$work/last.log" 2>&1
    rc=$?
    [ "$rc" = 0 ] || build_failed "ir_build $1 -> $2" "$rc"
    return 0
}
ir_value() { # <out>
    g++ -w "$work/main_ir.cpp" "$1"/obj/*.o -o "$work/ir_probe" > /dev/null 2>&1 && "$work/ir_probe"
}
# be_build <tree> <ir out> <mesh out> <sirit>
be_build() {
    NATIVE_MESH_BUILD_ONLY=1 NATIVE_IR_OUT="$2" NATIVE_MESH_OUT="$3" NATIVE_MESH_SIRIT="$4" \
        sh "$1/tools/native-mesh-harness/run.sh" > "$work/last.log" 2>&1
    rc=$?
    [ "$rc" = 0 ] || build_failed "be_build $1 -> $3" "$rc"
    return 0
}
be_value() { # <mesh out>
    g++ -w "$work/main_be.cpp" "$1"/obj/*.o -o "$work/be_probe" > /dev/null 2>&1 && "$work/be_probe"
}
objstamp() { stat -c '%y' "$1"/obj/src_shader_recompiler_frontend_probe.cpp.o 2> /dev/null; }

# build_failed <what> <status>: counts as a failed case (the builds are not cases of their own, so a passing run keeps its
# case count).
build_failed() {
    cases=$((cases + 1))
    echo "FAIL build failed with status $2: $1"; sed 's/^/       log: /' "$work/last.log" 2> /dev/null | tail -8
    failed="$failed|build failed: $1"
}

# check <name> <condition ok: 1|0> [detail]
check() {
    cases=$((cases + 1))
    if [ "$2" = 1 ]; then echo "ok   $1"; else
        echo "FAIL $1 ${3:-}"; sed 's/^/       log: /' "$work/last.log" 2> /dev/null | tail -8; failed="$failed|$1"; fi
}

mktree A 1; mktree B 2
mktree C 1   # a third tree, identical to A in content, for the compiler/flags cases
mkout "$work/out_shared"; mkout "$work/out_a"; mkout "$work/out_b"; mkout "$work/out_flags"; mkout "$work/out_cc"; mkout "$work/out_noid"; mkout "$work/out_link"
mkout "$work/out_ab"; mkout "$work/out_aba"

# 1. A then B into the same output: the second build must hand out B's object (the reviewer's probe, 4.3).
ir_build "$work/A" "$work/out_shared"; v1=$(ir_value "$work/out_shared")
ir_build "$work/B" "$work/out_shared"; v2=$(ir_value "$work/out_shared")
check "A then B in the same output gives 1 then 2" "$([ "$v1,$v2" = 1,2 ] && echo 1 || echo 0)" "(got $v1,$v2)"
grep -q '^build identity:' "$work/last.log"; check "the invalidation says why" "$([ $? = 0 ] && echo 1 || echo 0)"

# 2. A, B, A.
ir_build "$work/A" "$work/out_aba"; w1=$(ir_value "$work/out_aba")
ir_build "$work/B" "$work/out_aba"; w2=$(ir_value "$work/out_aba")
ir_build "$work/A" "$work/out_aba"; w3=$(ir_value "$work/out_aba")
check "A, B, A in the same output gives 1, 2, 1" "$([ "$w1,$w2,$w3" = 1,2,1 ] && echo 1 || echo 0)" "(got $w1,$w2,$w3)"

# 3. The same tree twice: nothing is rebuilt (same object stamp) and nothing is announced.
ir_build "$work/A" "$work/out_a"; s1=$(objstamp "$work/out_a")
sleep 1
ir_build "$work/A" "$work/out_a"; s2=$(objstamp "$work/out_a")
check "the same tree twice does not rebuild" "$([ -n "$s1" ] && [ "$s1" = "$s2" ] && ! grep -q '^build identity:' "$work/last.log" && echo 1 || echo 0)" "($s1 / $s2)"

# 4. Controls: separate outputs, no invalidation involved.
ir_build "$work/B" "$work/out_b"; b=$(ir_value "$work/out_b"); a=$(ir_value "$work/out_a")
check "separate outputs give 1 and 2" "$([ "$a,$b" = 1,2 ] && echo 1 || echo 0)" "(got $a,$b)"

# 5. The same tree reached through a symbolic link is the same tree (the root is resolved).
ln -s "$work/A" "$work/A_link"
s1=$(objstamp "$work/out_a"); sleep 1
ir_build "$work/A_link" "$work/out_a"; s2=$(objstamp "$work/out_a")
check "the same tree through a symbolic link does not rebuild" "$([ -n "$s1" ] && [ "$s1" = "$s2" ] && ! grep -q '^build identity:' "$work/last.log" && echo 1 || echo 0)" "($s1 / $s2)"

# 6. A different compile command on the same tree: the flags edited in a copy of the script (the only way to vary them),
#    and a compiler that reports another version (a g++ in front of PATH).
ir_build "$work/C" "$work/out_flags"; f1=$(objstamp "$work/out_flags"); sleep 1
sed -i 's/^flags="-std=c++20/flags="-DBUILD_IDENTITY_EXTRA=1 -std=c++20/' "$work/C/tools/native-shader-harness/ir_suite.sh"
ir_build "$work/C" "$work/out_flags"; f2=$(objstamp "$work/out_flags")
check "other flags on the same tree rebuild" "$([ -n "$f1" ] && [ -n "$f2" ] && [ "$f1" != "$f2" ] && grep -q '^build identity:' "$work/last.log" && echo 1 || echo 0)" "($f1 / $f2)"
mkdir -p "$work/fakecc"
cat > "$work/fakecc/g++" <<EOF
#!/bin/sh
if [ "\$1" = --version ]; then echo "g++ (fixture compiler 99)"; exit 0; fi
exec $(command -v g++) "\$@"
EOF
chmod +x "$work/fakecc/g++"
ir_build "$work/A" "$work/out_cc"; c1=$(objstamp "$work/out_cc"); sleep 1
PATH="$work/fakecc:$PATH" ir_build "$work/A" "$work/out_cc"; c2=$(objstamp "$work/out_cc")
check "another compiler version on the same tree rebuilds" "$([ -n "$c1" ] && [ -n "$c2" ] && [ "$c1" != "$c2" ] && grep -q '^build identity:' "$work/last.log" && echo 1 || echo 0)" "($c1 / $c2)"

# 7. Objects with no stored identity (built before this existed) are not trusted.
ir_build "$work/A" "$work/out_noid"; rm -f "$work/out_noid/obj/build-identity.txt"; n1=$(objstamp "$work/out_noid"); sleep 1
ir_build "$work/A" "$work/out_noid"; n2=$(objstamp "$work/out_noid")
check "objects without a stored identity are rebuilt" "$([ -n "$n1" ] && [ -n "$n2" ] && [ "$n1" != "$n2" ] && grep -q 'no build identity' "$work/last.log" && echo 1 || echo 0)" "($n1 / $n2)"

# 8. The backend builder (run.sh), with a fixture Sirit: A then B in the same output, and another Sirit folder.
mksirit "$work/sirit1"; mksirit "$work/sirit2"
for o in be_shared be_ctl_a be_ctl_b be_sirit; do
    mkout "$work/ir_$o"
    mkdir -p "$work/mesh_$o/SPIRV-Headers/include/spirv/unified1"
    : > "$work/mesh_$o/SPIRV-Headers/include/spirv/unified1/spirv.hpp"
done
be_build "$work/A" "$work/ir_be_shared" "$work/mesh_be_shared" "$work/sirit1"; x1=$(be_value "$work/mesh_be_shared")
be_build "$work/B" "$work/ir_be_shared" "$work/mesh_be_shared" "$work/sirit1"; x2=$(be_value "$work/mesh_be_shared")
check "backend: A then B in the same output gives 1 then 2" "$([ "$x1,$x2" = 1,2 ] && echo 1 || echo 0)" "(got $x1,$x2)"
be_build "$work/A" "$work/ir_be_ctl_a" "$work/mesh_be_ctl_a" "$work/sirit1"; ya=$(be_value "$work/mesh_be_ctl_a")
be_build "$work/B" "$work/ir_be_ctl_b" "$work/mesh_be_ctl_b" "$work/sirit1"; yb=$(be_value "$work/mesh_be_ctl_b")
check "backend: separate outputs give 1 and 2" "$([ "$ya,$yb" = 1,2 ] && echo 1 || echo 0)" "(got $ya,$yb)"
be_build "$work/A" "$work/ir_be_sirit" "$work/mesh_be_sirit" "$work/sirit1"; z1=$(stat -c '%y' "$work/mesh_be_sirit/obj/0.o"); sleep 1
be_build "$work/A" "$work/ir_be_sirit" "$work/mesh_be_sirit" "$work/sirit1"; z2=$(stat -c '%y' "$work/mesh_be_sirit/obj/0.o")
check "backend: the same tree and Sirit twice does not rebuild" "$([ -n "$z1" ] && [ "$z1" = "$z2" ] && echo 1 || echo 0)" "($z1 / $z2)"
be_build "$work/A" "$work/ir_be_sirit" "$work/mesh_be_sirit" "$work/sirit2"; z3=$(stat -c '%y' "$work/mesh_be_sirit/obj/0.o")
check "backend: another Sirit folder on the same tree rebuilds" "$([ -n "$z1" ] && [ -n "$z3" ] && [ "$z1" != "$z3" ] && grep -q '^build identity:' "$work/last.log" && echo 1 || echo 0)" "($z1 / $z3)"

# 9. R1-B3, directed: the suite itself is run from inside under a g++ that fails (status 42) only when it receives the
#    marked flag that case 6 adds, and delegates everything else (--version included) to the real g++. The suite must
#    REFUSE: exit 1 and say that a build failed. Without the status check the flags case used to count the missing object
#    as a rebuild and the suite announced success. BUILD_IDENTITY_INNER stops the inner run from recursing.
if [ -z "${BUILD_IDENTITY_INNER:-}" ]; then
    realcxx=$(command -v g++)
    mkdir -p "$work/failcc"
    cat > "$work/failcc/g++" <<EOF
#!/bin/sh
for a in "\$@"; do
    if [ "\$a" = -DBUILD_IDENTITY_EXTRA=1 ]; then echo "fixture g++: failing on the marked flag" >&2; exit 42; fi
done
exec $realcxx "\$@"
EOF
    chmod +x "$work/failcc/g++"
    BUILD_IDENTITY_INNER=1 BUILD_IDENTITY_TESTS_OUT="$work/directed" PATH="$work/failcc:$PATH" \
        sh "$0" "$srcdir" > "$work/directed.log" 2>&1
    drc=$?
    cases=$((cases + 1))
    if [ "$drc" != 0 ] && grep -q '^FAIL build failed with status' "$work/directed.log" && ! grep -q 'all cases passed' "$work/directed.log"; then
        echo "ok   a failing build is refused by the suite (inner exit $drc)"
    else
        echo "FAIL a failing build is refused by the suite: inner exit $drc"
        sed 's/^/       inner: /' "$work/directed.log" | tail -12
        failed="$failed|a failing build is refused"
    fi
fi

echo "cases: $cases"
if [ -n "$failed" ]; then echo "FAILED:$failed"; exit 1; fi
echo "all cases passed"
