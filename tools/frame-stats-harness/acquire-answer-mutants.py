# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/draw-path-plan.md 27 (C-3 relaxed, policy acquire_answer): the pure decision of
src/video_core/engines/acquire_answer.h (the release notes, the decision, the poll and its 1 ms valve, verify's
comparison, the counters and the line).

Mutates a COPY of the header (the copy precedes src/ on the include path; the source is never touched), builds
src/tests/video_core/acquire_answer.cpp against it and runs every [acquire-answer] case alone through the shared Catch2
executor via tools/common/header_mutants.py. Only a normal CHECK/REQUIRE failure kills a mutant.

Left out on purpose: the slot fold (any fold is sound by the eviction argument; only the hit rate changes)."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("ACQUIRE_ANSWER_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "acquire-answer-mutants"))
HEADER = ROOT / "src/video_core/engines/acquire_answer.h"
TEST = ROOT / "src/tests/video_core/acquire_answer.cpp"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    # The notes.
    "notes-ran-strict": ("if (cell.kind == QueuedKind::None || cell.position <= consumed) {",
                         "if (cell.kind == QueuedKind::None || cell.position < consumed) {"),
    "notes-evicted-as-none": ("            return {QueuedKind::Evicted, 0, cell.position};", "            return {};"),
    "notes-evicted-as-ours": ("        if (cell.key != key) {\n            return {QueuedKind::Evicted",
                              "        if (false) {\n            return {QueuedKind::Evicted"),
    "notes-unaligned-known": ("            NoteWord(word, 0, false, position);\n            NoteWord(word + 4, 0, false, position);",
                              "            NoteWord(word, payload, known, position);\n            NoteWord(word + 4, 0, false, position);"),
    "notes-release-timestamp-known": ("                Note(device_address + offset, 0, false, position);",
                                      "                Note(device_address + offset, 0, true, position);"),
    "notes-release-high-word-skipped": ("            Note(device_address + 4, 0, true, position);\n", ""),
    "notes-reset-keeps": ("        cells.fill(Cell{});", "        (void)cells;"),
    # The decision.
    "decide-equal-answered": ("    if (in.op != OpAcquireGequal) {\n        return Reason::NotGequal;",
                              "    if (in.op == 0x2) {\n        return Reason::NotGequal;"),
    "decide-macros-ignored": ("    if (!in.front_macros) {\n        return Reason::NoFrontMacros;",
                              "    if (false) {\n        return Reason::NoFrontMacros;"),
    "decide-late-releases-ignored": ("    if (!in.releases_land_at_once) {\n        return Reason::ReleasesLate;",
                                     "    if (false) {\n        return Reason::ReleasesLate;"),
    "decide-lists-ignored": ("    if (!in.lists_fed) {\n        return Reason::ListsUnfed;",
                             "    if (false) {\n        return Reason::ListsUnfed;"),
    "decide-untranslated-ignored": ("    if (!in.translated) {\n        return Reason::Untranslated;",
                                    "    if (false) {\n        return Reason::Untranslated;"),
    "decide-shim-ignored": ("    if (in.syncpoint_shim) {\n        return Reason::SyncpointShim;",
                            "    if (false) {\n        return Reason::SyncpointShim;"),
    "decide-page-ignored": ("    if (in.page_gpu_written) {\n        return Reason::PageGpuWritten;",
                            "    if (false) {\n        return Reason::PageGpuWritten;"),
    "decide-queued-strict": ("if (in.queued.payload >= in.value) {", "if (in.queued.payload > in.value) {"),
    "decide-short-reads-memory": ("        return {Answer::NotMet, Reason::None, 0, std::nullopt};\n    case QueuedKind::Unknown:",
                                  "        break;\n    case QueuedKind::Unknown:"),
    "decide-unknown-reads-memory": ("        return drain(Reason::QueuedUnknown);", "        break;"),
    "decide-evicted-reads-memory": ("        return drain(Reason::NoteEvicted);", "        break;"),
    "decide-memory-strict": ("return {*word >= in.value ? Answer::Met", "return {*word > in.value ? Answer::Met"),
    "decide-unread-met": ("    if (!word) {\n        return drain(Reason::Untranslated);\n    }",
                          "    if (!word) {\n        return {Answer::Met, Reason::None, 0, word};\n    }"),
    "decide-position-dropped": ("return {Answer::MetByQueued, Reason::None, in.queued.position, std::nullopt};",
                                "return {Answer::MetByQueued, Reason::None, 0, std::nullopt};"),
    # The poll and the valve.
    "poll-idle-waits": ("    if (idle) {\n        return {PollStep::Drain, DrainCause::Idle};",
                        "    if (idle && false) {\n        return {PollStep::Drain, DrainCause::Idle};"),
    "poll-valve-ignored": ("    if (valve_open) {\n        return {PollStep::Drain, DrainCause::Valve};",
                           "    if (valve_open && false) {\n        return {PollStep::Drain, DrainCause::Valve};"),
    "poll-not-met-always-drains": ("    return {PollStep::Wait, DrainCause::None};", "    return {PollStep::Drain, DrainCause::Valve};"),
    "valve-strict": ("now_ns - last >= ValveNanoseconds", "now_ns - last > ValveNanoseconds"),
    "valve-never-armed": ("        last = now_ns;\n        armed = true;", "        last = now_ns;\n        armed = false;"),
    # Verify.
    "compare-late-missed": ("return drained_ready ? Disagreement::Late : Disagreement::None;", "return Disagreement::None;"),
    "compare-unlanded-missed": ("return drained_ready ? Disagreement::None : Disagreement::Unlanded;", "return Disagreement::None;"),
    "compare-wrong-missed": ("            return Disagreement::Wrong;", "            return Disagreement::None;"),
    "compare-decreased-missed": ("drained_word < *decision.word ? Disagreement::Decreased", "drained_word < *decision.word && drained_word == 0xffffffffu ? Disagreement::Decreased"),
    # The counters and the line.
    "count-queued-as-met": ("    case Answer::MetByQueued:\n        Add(site.by_queued);", "    case Answer::MetByQueued:\n        Add(site.met);"),
    "count-drain-reason-lost": ("        Add(site.drained[static_cast<std::size_t>(decision.reason)]);", "        Add(site.drained[0]);"),
    "take-keeps": ("const auto take = [](std::atomic<std::uint64_t>& counter) { return counter.exchange(0, std::memory_order_relaxed); };",
                   "const auto take = [](std::atomic<std::uint64_t>& counter) { return counter.load(std::memory_order_relaxed); };"),
    "line-waits-as-valve": ("\" (waits without a drain \" +\n            rate(t.poll_waits)", "\" (waits without a drain \" +\n            rate(t.poll_valve)"),
    "line-wrong-as-late": ("\", wrong (an error) \" + std::to_string(d(Disagreement::Wrong))",
                           "\", wrong (an error) \" + std::to_string(d(Disagreement::Late))"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/engines/acquire_answer.h", TEST, "[acquire-answer]",
                                 MUTATIONS, OUT, "acquire-answer mutants", sys.argv[1:]))
