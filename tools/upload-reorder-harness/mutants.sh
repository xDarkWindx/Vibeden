#!/bin/sh -e

# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later

# The mutations of docs/t4-coherence-fix-plan.md 10.5.9, made on COPIES of the real headers in a scratch directory (nothing of the
# mutation lives in the shipped headers). Each mutation is a sed; a sed that changes nothing stops the script (a mutation that did not apply
# proves nothing). For each mutation that compiled, every case is run ALONE and the ones that fail are printed, so a global failure
# caused by an unrelated [!shouldfail] that passed cannot be mistaken for a target case.
#
# Usage: tools/upload-reorder-harness/mutants.sh [name ...]      (default: all)

set -e

here=$(cd "$(dirname "$0")" && pwd)
root="$here/../.."
out=${UPLOAD_REORDER_OUT:-"${TMPDIR:-/tmp}/upload-reorder-mutants"}
mkdir -p "$out"
CXX=${CXX:-g++}
flow=video_core/buffer_cache/upload_reorder_flow.h
trk=video_core/buffer_cache/usage_tracker.h
src="$root/src/tests/video_core/upload_reorder.cpp"

# name|file|sed expression
mutations='
permission-always-true|FLOW|s/if (disable_buffer_reorder) {/if (false) {/;s/if (buffer.IsRegionUsed(copy.dst_offset, copy.size)) {/if (false) {/
permission-always-false|FLOW|s/^    return true;$/    return false;/
permission-ignores-disable|FLOW|s/if (disable_buffer_reorder) {/if (false) {/
track-no-effect|TRK|s/^        if (size == 0) {$/        if (true) {/
tick-not-refreshed|FLOW|s/    last_usage_tick = current_tick;/    (void)current_tick;/
reset-without-isfree|FLOW|s/if (is_free(it->LastUsageTick())) {/if ((void)is_free, true) {/
reorder-outside-stream|FLOW|s/return source_is_stream \&\& can_reorder_upload;/return can_reorder_upload;/
remove-barrier-A|FLOW|s/^        sink.BarrierA();$/        (void)sink;/
remove-barrier-B-call|FLOW|s/^        sink.BarrierB();$/        (void)sink;/
remove-upload-end-barrier|FLOW|s/^    sink.UploadEndBarrier();$/    (void)sink;/
swap-submit-order|FLOW|s/return {upload, main};/return {main, upload};/
outside-render-pass-on-reordered|FLOW|s/^        rec.RecordReordered();$/        rec.RequestOutsideRenderPass(); rec.RecordReordered();/
barrier-ignored-in-order|FLOW|s/^    if (barrier) {$/    if (true) {/
model-B-dst-includes-transfer|FLOW|s/Stage::GraphicsCompute,$/Stage::GraphicsCompute | Stage::Transfer,/
mapped-offset-not-applied|FLOW|s/^        copy.src_offset += upload_staging.offset;$/        (void)upload_staging;/
inline-diagnostic-last|FLOW|s/^    env.BlkcmpFirst(dest_address, copy_size, inlined_buffer);$//
mark-nothing|FLOW|/^ *MarkWrittenCopies(env, buffer, copies);$/d
mark-before-permission|FLOW|/^ *MarkWrittenCopies(env, buffer, copies);$/d;s/^\( *\)const bool can_reorder = env.CanReorder(buffer, copies);$/\1MarkWrittenCopies(env, buffer, copies);\n&/
mark-first-copy-only|FLOW|s/^        env.MarkWritten(buffer, copy.dst_offset, copy.size);$/&\n        break;/
mark-src-offset|FLOW|s/env.MarkWritten(buffer, copy.dst_offset, copy.size);/env.MarkWritten(buffer, copy.src_offset, copy.size);/
mark-only-in-order|FLOW|s/^\( *\)MarkWrittenCopies(env, buffer, copies);$/\1if (!can_reorder) { MarkWrittenCopies(env, buffer, copies); }/
mark-only-reordered|FLOW|s/^\( *\)MarkWrittenCopies(env, buffer, copies);$/\1if (can_reorder) { MarkWrittenCopies(env, buffer, copies); }/
remove-upload-begin-barrier|FLOW|s/^        sink.UploadBeginBarrier();$/        (void)sink;/
begin-barrier-on-every-reordered-copy|FLOW|s/^        if (claimed) {$/        if (false) {/
begin-barrier-after-copy|FLOW|/EmitReorderedCopy(Sink& sink)/,/^}/{s/^    sink.Copy();$/    (void)sink;/;s/^    if (sink.ClaimUploadBegin()) {$/    sink.Copy();\n    if (sink.ClaimUploadBegin()) {/}
gate-not-rearmed-in-gate|FLOW|s/^        claimed = false;$/        (void)claimed;/
begin-barrier-weak-source-access|FLOW|s/kBarrierUploadBegin{Stage::Transfer, Access::TransferWrite, Stage::Transfer,/kBarrierUploadBegin{Stage::Transfer, Access::TransferRead, Stage::Transfer,/
begin-barrier-destination-read-only|FLOW|/kBarrierUploadBegin{/{n;s/Access::TransferRead | Access::TransferWrite/Access::TransferRead/}
begin-barrier-source-stage-compute|FLOW|s/kBarrierUploadBegin{Stage::Transfer, /kBarrierUploadBegin{Stage::ComputeShader, /
begin-barrier-destination-stage-compute|FLOW|s/Access::TransferWrite, Stage::Transfer,$/Access::TransferWrite, Stage::ComputeShader,/
model-gate-rearmed-by-the-producer|TEST|s/^        \/\/ PRODUCER-POINT:.*$/        gate.Rearm();/
model-gate-rearmed-every-chunk|TEST|s/^            \/\/ CHUNK-END-POINT$/            gate.Rearm();/
model-gate-not-rearmed-on-allocation|TEST|s/^        gate.Rearm();$/        (void)gate;/
model-begin-barrier-eager-on-allocation|TEST|s/^        \/\/ ALLOC-EXTRA-POINT$/        { Cmd c; c.kind = Kind::Barrier; c.b = UF::kBarrierUploadBegin; q.subs[worker_sub].cb[kUpload].push_back(c); }/
model-barrier-between-reordered-copies|TEST|s/^\( \{32\}\)\(w.q.subs\[w.worker_sub\].cb\[kUpload\].push_back(c);\)$/\1\2 { Cmd bar; bar.kind = Kind::Barrier; bar.b = UF::kBarrierUploadEnd; w.q.subs[w.worker_sub].cb[kUpload].push_back(bar); }/
detector-memory-scope-widened|TEST|s/AccessScopeStages(bs.b.src_stage)/ExpandSrc(bs.b.src_stage)/;s/AccessScopeStages(be.b.dst_stage)/ExpandDst(be.b.dst_stage)/
detector-single-barrier-range|TEST|s/const bool mem = UnionCovers(covered, lo, hi);/bool mem = false; for (const auto\& cv : covered) { if (cv.first <= lo \&\& hi <= cv.second) { mem = true; } }/
model-sync-clipped-to-request|TEST|s/const u64 lo = std::max<u64>(b.cpu_addr, pg << 12);/const u64 lo = std::max<u64>(req_lo, pg << 12);/;s/const u64 hi = std::min<u64>(b_end, (pg + 1) << 12);/const u64 hi = std::min<u64>(req_hi, (pg + 1) << 12);/
model-gpu-not-subtracted|TEST|s/const auto is_gpu = \[\&\](u64 a) { return w.gpu_mod\[a\]; };/const auto is_gpu = [\&](u64 a) { (void)a; return false; };/
summary-reset-keeps-full|TRK|/std::fill(full.begin() + (dirty_begin >> 6)/d
summary-single-word-skips-full|TRK|s/return IsFull(first) || (pages\[first\] & first_mask & last_mask) != 0;/return (pages[first] \& first_mask \& last_mask) != 0;/
summary-several-words-skip-full|TRK|s/if (IsFull(first) || (pages\[first\] & first_mask) != 0) {/if ((pages[first] \& first_mask) != 0) {/
summary-whole-includes-last|TRK|s/SetFull(first + 1, last);/SetFull(first + 1, last + 1);/
summary-whole-includes-first|TRK|s/SetFull(first + 1, last);/SetFull(first, last);/
'

only="$*"
status=0

# The control of the loop itself: the unmutated binary, each case alone, must fail NOTHING (a spec that matches no case would look like a kill).
mkdir -p "$out/baseline"
$CXX -std=c++20 -Wall -Wextra -pthread -O1 -I "$root/src" "$src" -lCatch2Main -lCatch2 -o "$out/baseline/urh"
"$out/baseline/urh" --list-tests --verbosity quiet | grep 'upload reorder\|detector' > "$out/baseline/cases.txt"
base_failed=0
while IFS= read -r c; do
    spec=$(printf '%s' "$c" | sed 's/,/\\,/g')
    if ! UPLOAD_REORDER_ITERS=60 "$out/baseline/urh" "$spec" > "$out/baseline/one.log" 2>&1; then
        printf '   BASELINE FAIL  %s\n' "$c"
        base_failed=$((base_failed + 1))
    fi
done < "$out/baseline/cases.txt"
echo "== baseline (no mutation): $base_failed of $(wc -l < "$out/baseline/cases.txt") cases fail alone"
[ "$base_failed" -eq 0 ] || exit 1
list=$(printf '%s\n' "$mutations" | grep '|')
printf '%s\n' "$list" | while IFS='|' read -r name which expr; do
    [ -n "$name" ] || continue
    if [ -n "$only" ] && ! echo " $only " | grep -q " $name "; then
        continue
    fi
    dir="$out/$name"
    rm -rf "$dir"
    mkdir -p "$dir/video_core/buffer_cache"
    cp "$root/src/$flow" "$dir/$flow"
    cp "$root/src/$trk" "$dir/$trk"
    msrc="$src"
    case "$which" in
    FLOW) f="$dir/$flow" ;;
    TRK) f="$dir/$trk" ;;
    TEST)
        # a mutation of the MODEL (the test file's sink), not of the production flow
        cp "$src" "$dir/upload_reorder.cpp"
        f="$dir/upload_reorder.cpp"
        msrc="$f"
        ;;
    esac
    cp "$f" "$f.orig"
    sed -i "$expr" "$f"
    if cmp -s "$f" "$f.orig"; then
        echo "== $name: the sed changed nothing" >&2
        exit 1
    fi
    rm -f "$f.orig"
    # the mutated copies come first on the include path; the rest of src/ is the real tree
    if ! $CXX -std=c++20 -Wall -Wextra -pthread -O1 -I "$dir" -I "$root/src" "$msrc" -lCatch2Main -lCatch2 -o "$dir/urh" 2> "$dir/build.log"; then
        echo "== $name: DID NOT COMPILE (does not count)"
        continue
    fi
    echo "== $name: compiled; cases that fail, each run alone:"
    "$dir/urh" --list-tests --verbosity quiet | grep -v '^$' | grep 'upload reorder\|detector' > "$dir/cases.txt"
    failed=0
    while IFS= read -r c; do
        # Catch2 reads a comma in a test spec as a separator: escape it
        spec=$(printf '%s' "$c" | sed 's/,/\\,/g')
        if ! UPLOAD_REORDER_ITERS=60 "$dir/urh" "$spec" > "$dir/one.log" 2>&1; then
            printf '   FAIL  %s\n' "$c"
            failed=$((failed + 1))
        fi
    done < "$dir/cases.txt"
    echo "   ($failed of $(wc -l < "$dir/cases.txt") cases fail)"
done
