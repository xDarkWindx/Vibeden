# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Sourced by tools/native-shader-harness/ir_suite.sh and tools/native-mesh-harness/run.sh (one function for both
# builders, docs/architecture-plan.md 12.8, R1-B2). The make files of the two builders name an object by the path of its
# source relative to the tree, so a second tree (or another compiler, other flags, another Sirit) that builds into the
# same object directory would be handed the first one's objects: make only compares modification times, and the
# sources of a tree opened earlier are older than objects built from another.
#
# build_identity_sync <object dir> <candidate file>
#   <candidate file> holds the identity the caller is about to build with: the resolved tree root, the whole compile
#   command and the source list (Sirit's folder is in the compile command of the backend). This function adds the
#   compiler's own version line, compares the result with the identity stored in <object dir>/build-identity.txt and,
#   when the directory already has objects and the stored identity differs or is missing, deletes the objects and their
#   .d files and says why on stdout. A new directory or an equal identity changes nothing (the build stays incremental).
#   The candidate is then stored as the identity of the directory and removed.
# A content change in the same tree under the same identity stays with make (mtime and .d); no content hash is taken.
build_identity_sync() {
    bi_dir=$1
    bi_new="$bi_dir/build-identity.new"
    bi_stored="$bi_dir/build-identity.txt"
    { echo "compiler: $(g++ --version | head -n 1)"; cat "$2"; } > "$bi_new"
    rm -f "$2"
    bi_have=0
    for bi_f in "$bi_dir"/*.o "$bi_dir"/*.d; do
        [ -e "$bi_f" ] && { bi_have=1; break; }
    done
    if [ "$bi_have" = 1 ]; then
        bi_why=""
        if [ ! -f "$bi_stored" ]; then
            bi_why="no build identity is stored there"
        elif ! cmp -s "$bi_new" "$bi_stored"; then
            bi_why="the stored build identity differs (tree root, compiler, flags or sources)"
        fi
        if [ -n "$bi_why" ]; then
            echo "build identity: $bi_why; deleting the objects of $bi_dir before building"
            rm -f "$bi_dir"/*.o "$bi_dir"/*.d
        fi
    fi
    mv "$bi_new" "$bi_stored"
}
