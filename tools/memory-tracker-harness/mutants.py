# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check of the MemoryTracker cases against word_manager.h on the shared executor
(tools/common/header_mutants.py): only a normal CHECK/REQUIRE failure kills a mutant; anything else is exit 2."""
import os
from pathlib import Path
import subprocess
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
sys.path.insert(0, str(HERE))
import extract  # noqa: E402
import header_mutants  # noqa: E402

TMP = Path(os.environ.get("TMPDIR", "/tmp"))
OUT = Path(os.environ.get("MEMORY_TRACKER_MUTANTS_OUT", TMP / "memory-tracker-mutants"))
GEN = Path(os.environ.get("MEMORY_TRACKER_MUTANTS_GEN", TMP / "memory-tracker-mutants-gen"))
HEADER_REL = "video_core/buffer_cache/word_manager.h"

# Each pattern must occur exactly once in the header. A wrong sign is not here: it makes the fake rasterizer throw
# "negative page" out of a noexcept function (std::terminate), which the executor rightly refuses as not an assertion.
MUTATIONS = {
    # Contiguous ranges are no longer merged before the batch call.
    "no-coalesce": ("if (cur_addr + cur_size == ranges[i].first) {", "if (false) {"),
    # The collected ranges never reach the tracker.
    "drop-batch": ("        tracker->UpdatePagesCachedBatch(coalesced, delta);", "        (void)coalesced;"),
    # E1-A (docs/gpu-contract-inventory.md, 7.9.11), the hint of a manager with nothing dirty. "Exit without looking at
    # clear" is not here: it is an equivalent mutant (with no CPU bit there is no range to emit).
    "hint-not-raised-cpu": ("if (enable && type == Type::CPU) {", "if (false) {"),
    # BC-G1 (docs/draw-path-plan.md 32.30 item 2): the dirty generation.
    "gen-not-raised-cpu": ("            cpu_hint = true;\n            RaiseDirtyGeneration();\n        }\n        if (enable && type == Type::CachedCPU) {",
                           "            cpu_hint = true;\n        }\n        if (enable && type == Type::CachedCPU) {"),
    "gen-not-raised-cached": ("        if (enable && type == Type::CachedCPU) {\n            cpu_hint = true;\n            RaiseDirtyGeneration();",
                              "        if (enable && type == Type::CachedCPU) {\n            cpu_hint = true;"),
    "gen-not-raised-flush": ("        cpu_hint = true; // the cached bits move into the CPU and Untracked words below\n        RaiseDirtyGeneration();",
                             "        cpu_hint = true; // the cached bits move into the CPU and Untracked words below"),
    "gen-raise-keeps": ("        dirty_gen = next_dirty_generation.fetch_add(1, std::memory_order_relaxed);", "        (void)next_dirty_generation;"),
    "hint-not-raised-cached": ("if (enable && type == Type::CachedCPU) {", "if (false) {"),
    "hint-not-raised-flush": ("        cpu_hint = true; // the cached bits move", "        // the cached bits move"),
    "hint-lowered-without-untracked": ("                any |= untracked_words[index];", ""),
    "hint-lowered-on-queried-words": (
        "for (size_t index = 0; index < num_words; ++index) {",
        "for (size_t index = (std::min)(GetWordPage(offset).first, num_words); "
        "index < (std::min)(GetWordPage(offset + size_t(size) + BYTES_PER_WORD - 1).first, num_words); ++index) {"),
    "exit-ignores-type": ("if (clear && type == Type::CPU && !cpu_hint) {", "if (clear && !cpu_hint) {"),
    # docs/draw-path-plan.md 18.2 item 5: the quiet CPU write query.
    # "Ignores the CPU word" and "ignores the Untracked word" are not here: every enable and disable moves the CPU and Untracked bits together, so each is an
    # equivalent mutant; so is dropping the early exit of the walk.
    "quiet-ignores-cached": ("                (cached_words[index] & mask) != 0) {\n                quiet = false;",
                             "                false) {\n                quiet = false;"),
    "quiet-whole-word": ("(cpu_words[index] & mask) != mask || (untracked_words[index] & mask) != mask ||",
                         "cpu_words[index] != ~u64{0} || (untracked_words[index] & mask) != mask ||"),
    # docs/draw-path-plan.md 11 (E2a): the places where the held-write mirror follows the tracker's GPU-modified answer.
    "mirror-not-cleared-on-download": ("if (mirror && type == Type::GPU) {", "if (false && mirror && type == Type::GPU) {"),
    "mirror-not-set-on-gpu-mark": ("                        MirrorGpuModified(index, mask & ~untracked_words[index]);", ""),
    "mirror-set-ignores-untracked": ("MirrorGpuModified(index, mask & ~untracked_words[index]);", "MirrorGpuModified(index, mask);"),
    "mirror-not-cleared-on-gpu-unmark": ("                    } else {\n                        MirrorNotGpuModified(index, mask);\n                    }",
                                         "                    }"),
    "mirror-not-cleared-on-cpu-enable": ("} else if (enable && (type == Type::CPU || type == Type::CachedCPU)) {", "} else if (false) {"),
    "mirror-not-cleared-on-cached-flush": ("                MirrorNotGpuModified(word_index, cached_bits);", ""),
    "mirror-word-shifted": ("return size_t(cpu_addr / BYTES_PER_WORD) + index;", "return size_t(cpu_addr / BYTES_PER_WORD) + index + 1;"),
    "mirror-set-on-any-type": ("                if (type == Type::GPU) {\n                    // The GPU word is read", "                if (type != Type::Preflushable) {\n                    // The GPU word is read"),
}
# docs/draw-path-plan.md 20.1: the places where the tracker clears the quiet bits. Run on the two [quiet-pages-tracker] cases only.
# "Arms on a GPU clear" is not here: the GPU walk masks out Untracked pages, which every quiet page is, so it is an equivalent mutant.
QUIET_MUTATIONS = {
    "arm-not-in-change-region": ("            ArmQuiet(arming, index, mask);\n            if (type == Type::CPU || type == Type::CachedCPU) {\n                CollectChangedRanges(!enable",
                                 "            if (type == Type::CPU || type == Type::CachedCPU) {\n                CollectChangedRanges(!enable"),
    "arm-not-in-for-each": ("            ArmQuiet(arming, index, mask);\n            const u64 word = state_words[index] & mask;", "            const u64 word = state_words[index] & mask;"),
    "arm-word-unshifted": ("arming.Word(MirrorWord(index), mask & cpu_words[index]", "arming.Word(index, mask & cpu_words[index]"),
    "arm-on-cpu-enable": ("QuietPages::Arming arming{(type == Type::CPU && !enable) || type == Type::CachedCPU ?", "QuietPages::Arming arming{type == Type::CPU || type == Type::CachedCPU ?"),
    "arm-not-on-cached-write": ("QuietPages::Arming arming{(type == Type::CPU && !enable) || type == Type::CachedCPU ?", "QuietPages::Arming arming{(type == Type::CPU && !enable) ?"),
    "arm-after-callbacks": ("            ArmQuiet(arming, index, mask);\n            const u64 word = state_words[index] & mask;",
                            "            const u64 word = state_words[index] & mask;\n            if (index == 1000) ArmQuiet(arming, index, mask);"),
    "arm-ignores-cpu-state": ("mask & cpu_words[index] & untracked_words[index] & ~cached_words[index]);", "mask & 0);"),
}
MIRROR_REL = "video_core/buffer_cache/held_write_mirror.h"
MIRROR_MUTATIONS = {
    "unregister-keeps-bits": ("        allowed.Unmark(address, size);\n        held.Unmark(address, size);", "        allowed.Unmark(address, size);"),
    "unregister-keeps-allowed": ("        allowed.Unmark(address, size);\n        held.Unmark(address, size);", "        held.Unmark(address, size);"),
    "list-pages-keep-bits": ("        listed.Mark(address, size, std::memory_order_acq_rel);\n        held.Unmark(address, size);", "        listed.Mark(address, size, std::memory_order_acq_rel);"),
    "list-pages-never-listed": ("        listed.Mark(address, size, std::memory_order_acq_rel);\n", ""),
    "set-on-list-page": ("mask & allowed.Word(word) & ~listed.Word(word)", "mask & allowed.Word(word)"),
    "set-outside-registered": ("mask & allowed.Word(word) & ~listed.Word(word)", "mask & ~listed.Word(word)"),
    "reader-needs-first-page-only": ("return held.All(address, size);", "return held.Test(address);"),
    "reader-needs-any-page": ("return held.All(address, size);", "return held.Any(address, size);"),
    "registered-sets-the-bit": ("            allowed.Mark(first, end - first);", "            allowed.Mark(first, end - first);\n            held.Mark(first, end - first);"),
    "note-not-gpu-modified-noop": ("        held.UnmarkWord(word, mask);", ""),
}

# docs/critical-path-study.md 10.143 (BW1): the write states, their holder and the lock's hooks, on the [buffer-write-states]
# cases only. The five of 10.143's list are "classify-clean-with-gpu", "no-revoke-before-sync", "fold-keeps-count",
# "put-inside-take" and "fold-before-transition".
STATES_REL = "video_core/buffer_cache/buffer_write_states.h"
STATES_MUTATIONS = {
    "claim-drain-swallows-later-publication": ("        folded_epoch = target;", "        folded_epoch = states->ClaimedEpoch();"),
    "classify-clean-with-gpu": ("if (!facts.cpu && !facts.gpu && !facts.cached && !facts.untracked) {",
                                "if (!facts.cpu && !facts.cached && !facts.untracked) {"),
    "classify-clean-with-untracked": ("if (!facts.cpu && !facts.gpu && !facts.cached && !facts.untracked) {",
                                      "if (!facts.cpu && !facts.gpu && !facts.cached) {"),
    "classify-quiet-with-keep": ("const bool keep_free = facts.keep_answered && !facts.keep_may_hold;",
                                 "const bool keep_free = facts.keep_answered;"),
    "classify-quiet-unanswered": ("const bool keep_free = facts.keep_answered && !facts.keep_may_hold;",
                                  "const bool keep_free = !facts.keep_may_hold;"),
    "classify-list-page": ("if (facts.listed || facts.has_pending_download) {",
                           "if (facts.has_pending_download) {"),
    "bw3-classify-ignores-pending-download": ("if (facts.listed || facts.has_pending_download) {",
                                              "if (facts.listed) {"),
    "classify-quiet-with-cached": ("if (facts.cpu && facts.untracked && !facts.cached && keep_free) {",
                                   "if (facts.cpu && facts.untracked && keep_free) {"),
    "fold-before-transition": (
        "                const std::uint64_t old = word.fetch_and(~mask, std::memory_order_seq_cst) & mask;\n"
        "                for (std::uint64_t at = page; at <= word_end; ++at) {\n"
        "                    const State state = Extract(old, at);\n"
        "                    if (state != State::Ask) {\n"
        "                        ++revoked;\n"
        "                        visit(at, state);\n"
        "                    }\n"
        "                }\n",
        "                const std::uint64_t old = word.load(std::memory_order_seq_cst) & mask;\n"
        "                for (std::uint64_t at = page; at <= word_end; ++at) {\n"
        "                    const State state = Extract(old, at);\n"
        "                    if (state != State::Ask) {\n"
        "                        ++revoked;\n"
        "                        visit(at, state);\n"
        "                    }\n"
        "                }\n"
        "                word.fetch_and(~mask, std::memory_order_seq_cst);\n"),
    "revoke-keeps-state": ("const std::uint64_t old = word.fetch_and(~mask, std::memory_order_seq_cst) & mask;",
                           "const std::uint64_t old = word.load(std::memory_order_seq_cst) & mask;"),
    "revoke-skips-fold": ("            if (old == State::Claimed) {\n                ++counters.folded;",
                          "            if (false) {\n                ++counters.folded;"),
    "revoke-not-candidate": ("        counters.revoked += states->RevokePages(first, last, [this, &folded](std::uint64_t page, State old) {\n            AddCandidate(page, page);",
                             "        counters.revoked += states->RevokePages(first, last, [this, &folded](std::uint64_t page, State old) {"),
    "bw3-revoke-returns-zero": ("        });\n        return folded;\n    }\n",
                                "        });\n        return 0;\n    }\n"),
    "put-over-any-state": ("        return Exchange(page, State::Ask, state);", "        return Exchange(page, Get(page), state);"),
    "claim-from-any": ("        return Exchange(page, State::Clean, State::Claimed);", "        return Exchange(page, Get(page), State::Claimed);"),
    "release-keeps-candidates": ("        candidates.clear();\n        counters.release_ns", "        counters.release_ns"),
    # BW2: the comparison of verify.
    "compare-take-with-ask": ("    result.would = any_ask ? WriteComparison::Would::Ask\n", "    result.would = false ? WriteComparison::Would::Ask\n"),
    "compare-skip-with-clean": (": (any_clean ? WriteComparison::Would::Take : WriteComparison::Would::Skip);",
                                ": WriteComparison::Would::Skip;"),
    "compare-never-disagrees": ("        if (classify_now(page << BufferWriteStates::PageBits) != state) {",
                                "        if (false) {"),
    "compare-claimed-takes": ("        if (state == State::Ask || state == State::Claimed) {", "        if (state == State::Ask) {"),
    "compare-first-is-last": ("            if (result.disagree++ == 0) {", "            if (++result.disagree != 0) {"),
    "candidate-run-loses-pages": ("                back.first = (std::min)(back.first, first);\n                back.last = (std::max)(back.last, last);",
                                  "                back.first = (std::min)(back.first, first);"),
}
MUTEX_REL = "video_core/buffer_cache/buffer_cache_mutex.h"
MUTEX_MUTATIONS = {
    "put-inside-take": ("        if (depth == 1) {\n            keeper->OnOutermostRelease();", "        if (depth >= 1) {\n            keeper->OnOutermostRelease();"),
    "try-lock-no-hook": ("        if (!inner.try_lock()) {\n            return false;\n        }\n        if (keeper != nullptr) [[unlikely]] {\n            Enter();\n        }",
                         "        if (!inner.try_lock()) {\n            return false;\n        }"),
    "take-counted-inside": ("        if (depth++ == 0) {", "        if (++depth != 0) {"),
}
# "No revocation in FlushCachedWrites" is not here: the flush changes only pages with a CachedCPU bit, which never hold a
# state (ClassifyBufferPage asks for them and a core claims only clean), so it is an equivalent mutant; the site stays, as
# 10.143 lists it.
STATES_SITE_MUTATIONS = {
    "no-revoke-before-sync": ("                if (write_states != nullptr) {\n                    const u64 untracked",
                              "                if (false && write_states != nullptr) {\n                    const u64 untracked"),
    "revoke-clean-before-hint": ("            write_states->FoldPendingClaims();",
                                 "            write_states->FoldPendingClaims();\n            RevokeWriteStates(query_cpu_range, u64(size));"),
    "revoke-after-hint-exit": (
        "        if (clear && write_states != nullptr) {\n            write_states->FoldPendingClaims();\n"
        "            if (size > 0) {\n"
        "                write_states->FoldClaimsInRange(static_cast<u64>(query_cpu_range), static_cast<u64>(size));\n"
        "            }\n        }\n"
        "        if (clear && type == Type::CPU && !cpu_hint) {\n            return;\n        }",
        "        if (clear && type == Type::CPU && !cpu_hint) {\n            return;\n        }\n"
        "        if (clear && write_states != nullptr) {\n            write_states->FoldPendingClaims();\n"
        "            if (size > 0) {\n"
        "                write_states->FoldClaimsInRange(static_cast<u64>(query_cpu_range), static_cast<u64>(size));\n"
        "            }\n        }"),
    "bw3-for-each-skips-range-claim-fold": (
        "            if (size > 0) {\n"
        "                write_states->FoldClaimsInRange(static_cast<u64>(query_cpu_range), static_cast<u64>(size));\n"
        "            }",
        "            if (false && size > 0) {\n"
        "                write_states->FoldClaimsInRange(static_cast<u64>(query_cpu_range), static_cast<u64>(size));\n"
        "            }"),
    "no-revoke-in-change-region": ("        RevokeWriteStates(dirty_addr, size); // BW1: before any word of the pages changes\n", ""),
    "count-change-not-candidate": ("                write_states->NoteChanged(changed_addr, changed_size);", "                (void)changed_addr;"),
    "fold-keeps-count": ("        t_deferred_page_caching = &dropped;", "        t_deferred_page_caching = saved;"),
    "page-bits-gpu-ignored": ("        facts.gpu = (Span(Type::GPU)[index] & bit) != 0;", "        facts.gpu = false;"),
}

TRACKER_REL = "video_core/buffer_cache/memory_tracker_base.h"
# BC-G1: the sum of the dirty generations of a range (memory_tracker_base.h).
TRACKER_MUTATIONS = {
    "sum-missing-ignored": ("            if (page_index >= top_tier.size() || top_tier[page_index] == nullptr) {\n                missing = true;\n                break;\n            }",
                            "            if (page_index >= top_tier.size() || top_tier[page_index] == nullptr) {\n                continue;\n            }"),
    "sum-first-manager-only": ("        for (; page_index <= last_index; ++page_index) {", "        for (; page_index <= last_index; page_index = last_index + 1) {"),
    "sum-size-unbounded": ("if (query_size == 0 || query_size > (u64{64} << 20)) {", "if (query_size == 0) {"),
    "sum-zero-size-accepted": ("if (query_size == 0 || query_size > (u64{64} << 20)) {", "if (query_size > (u64{64} << 20)) {"),
}

FMT_FILES = ("args.h", "chrono.h", "color.h", "compile.h", "core.h", "format-inl.h", "format.h", "os.h", "ostream.h",
             "printf.h", "ranges.h", "std.h", "xchar.h")


def fetch_fmt(directory):
    """common/logging.h needs fmt 10 (run.sh fetches the same headers)."""
    target = directory / "fmt"
    target.mkdir(parents=True, exist_ok=True)
    if not (target / "format.h").exists():
        for name in FMT_FILES:
            subprocess.run(["curl", "-sS", "-f", "-m", "60", "-o", str(target / name),
                            f"https://raw.githubusercontent.com/fmtlib/fmt/10.2.1/include/fmt/{name}"], check=True)
    return directory


if __name__ == "__main__":
    GEN.mkdir(parents=True, exist_ok=True)
    test = GEN / "tracker_cases.cpp"
    extract.build(test)
    fmt = fetch_fmt(GEN / "fmtinc")
    requested = sys.argv[1:]
    status = 0
    for header_rel, mutations, label, tag in ((HEADER_REL, MUTATIONS, "memory-tracker mutants", "*"),
                                              (MIRROR_REL, MIRROR_MUTATIONS, "memory-tracker mutants (held-write mirror)", "*"),
                                              (HEADER_REL, QUIET_MUTATIONS, "memory-tracker mutants (quiet pages)",
                                               "[quiet-pages-tracker]"),
                                              (TRACKER_REL, TRACKER_MUTATIONS, "memory-tracker mutants (dirty generation sum)",
                                               "*"),
                                              (STATES_REL, STATES_MUTATIONS, "memory-tracker mutants (write states)",
                                               "[buffer-write-states]"),
                                              (MUTEX_REL, MUTEX_MUTATIONS, "memory-tracker mutants (lock hooks)",
                                               "[buffer-write-states]"),
                                              (HEADER_REL, STATES_SITE_MUTATIONS, "memory-tracker mutants (write state sites)",
                                               "[buffer-write-states]")):
        mine = [name for name in requested if name in mutations]
        if requested and not mine and requested != ["--controls"]:
            continue
        status = max(status, header_mutants.main(ROOT, ROOT / "src" / header_rel, header_rel, test, tag, mutations,
                                                 OUT / (Path(header_rel).stem + {"[quiet-pages-tracker]": "-quiet",
                                                                                 "[buffer-write-states]": "-bw"}.get(tag, "")),
                                                 label,
                                                 requested if requested == ["--controls"] else mine,
                                                 warnings=["-Wall"], extra_includes=[HERE / "stub"],
                                                 compile_args=["-O1", "-DFMT_HEADER_ONLY", "-isystem", str(fmt)],
                                                 link_args=[str(HERE / "log_stub.cpp")]))
    sys.exit(status)
