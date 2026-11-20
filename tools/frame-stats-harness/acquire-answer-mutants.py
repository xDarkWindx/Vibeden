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
    "notes-evicted-as-none": ("            return {QueuedKind::Evicted, 0, cell.position, {}};", "            return {};"),
    "notes-evicted-as-ours": ("        if (cell.key != key) {\n            return {QueuedKind::Evicted",
                              "        if (false) {\n            return {QueuedKind::Evicted"),
    "notes-unaligned-known": ("            NoteWord(word, 0, false, position, translation, producer);\n            NoteWord(word + 4, 0, false, position, translation, producer);",
                              "            NoteWord(word, payload, known, position, translation, producer);\n            NoteWord(word + 4, 0, false, position, translation, producer);"),
    "notes-release-timestamp-known": ("                Note(device_address + offset, 0, false, position, translation, producer);",
                                      "                Note(device_address + offset, 0, true, position, translation, producer);"),
    "notes-release-high-word-skipped": ("            Note(device_address + 4, 0, true, position, translation, producer);\n", ""),
    "notes-reset-keeps": ("        cells.fill(Cell{});", "        (void)cells;"),
    # The decision.
    "decide-mask-answered": ("    if (!OpSupported(in.op)) {\n        return Reason::UnsupportedOp;",
                             "    if (in.op == 0x2) {\n        return Reason::UnsupportedOp;"),
    "decide-equal-unsupported": ("    return op == OpAcquireGequal || op == OpAcquireEqual;", "    return op == OpAcquireGequal;"),
    "meets-equal-as-gequal": ("op == OpAcquireEqual ? observed == target : observed >= target", "(void)op, observed >= target"),
    "meets-gequal-as-equal": ("op == OpAcquireEqual ? observed == target : observed >= target", "(void)op, observed == target"),
    "decide-queued-ignores-op": ("if (Meets(in.op, in.queued.payload, in.value)) {", "if (in.queued.payload >= in.value) {"),
    "decide-equal-published-met": ("        if (in.op == OpAcquireEqual) {\n            Decision not_met{",
                                   "        if (in.op == OpAcquireEqual && in.published.value != in.value) {\n            Decision not_met{"),
    "decide-equal-published-drains": ("        if (in.op == OpAcquireEqual) {\n            Decision not_met{",
                                      "        if (in.op == OpAcquireEqual) {\n            return drain(Reason::NoQueuedRelease);\n            Decision not_met{"),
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
    # C3-E2: the add notes.
    "add-note-chain-dropped": ("                    cell.payload += delta;\n                    cell.position = position;\n                    return;",
                               "                    cell.position = position;\n                    return;"),
    "add-note-position-kept": ("                    cell.payload += delta;\n                    cell.position = position;\n                    return;",
                               "                    cell.payload += delta;\n                    return;"),
    "add-note-overflow-wraps": ("cell.payload <= Max - delta) {", "true) {"),
    "add-note-base-overflow-wraps": ("published.found && published.value <= Max - delta) {", "published.found) {"),
    "add-note-translation-ignored": ("                    cell.translation.generation == translation.generation &&\n", ""),
    "add-note-space-ignored": ("cell.translation.space == translation.space &&", "true &&"),
    "add-note-key-ignored": ("                if (cell.key == key && cell.translation.space", "                if (cell.translation.space"),
    "add-note-queued-base-published": ("            if (queued) {\n                if (cell.key == key", "            if (false && queued) {\n                if (cell.key == key"),
    "add-note-unpublished-known": ("            } else if (published.found && published.value <= Max - delta) {", "            } else if (published.value <= Max - delta) {"),
    "add-note-sum-without-delta": ("published.value + delta, QueuedKind::KnownAdd,", "published.value, QueuedKind::KnownAdd,"),
    "add-note-unaligned-aligned": ("        if ((device_address & 3) == 0) {\n            const std::uint64_t key", "        if (true) {\n            const std::uint64_t key"),
    "add-note-consumed-ignored": ("const bool queued = cell.kind != QueuedKind::None && cell.position > consumed;", "(void)consumed; const bool queued = cell.kind != QueuedKind::None;"),
    "decide-addnote-equal-answered": ("        if (in.op != OpAcquireGequal) {\n            return drain(Reason::QueuedUnknown);\n        }\n        if (in.queued.payload >= in.value) {\n            return {Answer::MetByQueued, Reason::None, in.queued.position, Producer::QmdAdd,",
                                      "        if (in.queued.payload >= in.value) {\n            return {Answer::MetByQueued, Reason::None, in.queued.position, Producer::QmdAdd,"),
    "decide-addnote-strict": ("        if (in.queued.payload >= in.value) {\n            return {Answer::MetByQueued, Reason::None, in.queued.position, Producer::QmdAdd,",
                              "        if (in.queued.payload > in.value) {\n            return {Answer::MetByQueued, Reason::None, in.queued.position, Producer::QmdAdd,"),
    "decide-addnote-translation-ignored": ("    if (in.queued.kind == QueuedKind::Known || in.queued.kind == QueuedKind::KnownAdd ||\n        in.queued.kind == QueuedKind::Unknown) {",
                                           "    if (in.queued.kind == QueuedKind::Known || in.queued.kind == QueuedKind::Unknown) {"),
    "decide-addnote-short-drains": ("        return {Answer::NotMet, Reason::None, 0, Producer::QmdAdd, in.queued.payload};", "        return drain(Reason::QueuedUnknown);"),
    # PD2-E5-D1: the producer of a drained acquire.
    "drainprod-none-always": ("    const std::uint8_t last = in.published.found ? static_cast<std::uint8_t>(in.published.producer)\n                                                 : static_cast<std::uint8_t>(ProducerCount);",
                              "    const std::uint8_t last = static_cast<std::uint8_t>(ProducerCount);"),
    "drainprod-other-always": ("    const std::uint8_t last = in.published.found ? static_cast<std::uint8_t>(in.published.producer)\n                                                 : static_cast<std::uint8_t>(ProducerCount);",
                               "    const std::uint8_t last = static_cast<std::uint8_t>(Producer::Other);"),
    "drainprod-not-counted": ("        Add(site.drained_producer[decision.last_producer <= ProducerCount ? decision.last_producer : ProducerCount]);", ""),
    "drainprod-take-dropped": ("            out.drained_producer[producer] = take(site.drained_producer[producer]);", "            out.drained_producer[producer] = 0;"),
    "drainprod-line-fresh-as-poll": ("by_producer(t.fresh) +\n            \"; polls \" + by_producer(t.poll)", "by_producer(t.poll) +\n            \"; polls \" + by_producer(t.poll)"),
    # Lote1-B1: a poll of an equal acquire never waits.
    "poll-equal-waits": ("    if (op == OpAcquireEqual) {\n        return {PollStep::Drain, DrainCause::Reason};\n    }\n", "    (void)op;\n"),
    "poll-equal-only-notmet": ("    if (op == OpAcquireEqual) {\n        return {PollStep::Drain, DrainCause::Reason};",
                               "    if (op == OpAcquireEqual && decision.answer != Answer::NotMet) {\n        return {PollStep::Drain, DrainCause::Reason};"),
    "poll-equal-drain-waits": ("    if (op == OpAcquireEqual) {\n        return {PollStep::Drain, DrainCause::Reason};",
                               "    if (op == OpAcquireEqual && decision.answer != Answer::Drain) {\n        return {PollStep::Drain, DrainCause::Reason};"),
    "poll-equal-as-gequal-op": ("    if (op == OpAcquireEqual) {\n        return {PollStep::Drain, DrainCause::Reason};", "    if (op == 0x8) {\n        return {PollStep::Drain, DrainCause::Reason};"),
    "poll-equal-met-drains": ("    if (decision.answer == Answer::MetByQueued || decision.answer == Answer::MetByPublished) {\n        return {PollStep::Resume, DrainCause::None};\n    }\n    if (op",
                              "    if (decision.answer == Answer::MetByQueued) {\n        return {PollStep::Resume, DrainCause::None};\n    }\n    if (op"),
    # C3-E3: the 3D report notes and the counters of 32.29.
    "report-release-unknown": ("        return {report == 0 ? ReportNoteKind::KnownRelease : ReportNoteKind::UnknownWrite, bytes};", "        (void)report;\n        return {ReportNoteKind::UnknownWrite, bytes};"),
    "report-other-known": ("        return {report == 0 ? ReportNoteKind::KnownRelease : ReportNoteKind::UnknownWrite, bytes};", "        (void)report;\n        return {ReportNoteKind::KnownRelease, bytes};"),
    "report-short-bit": ("const std::uint32_t bytes = ((raw >> 28) & 1) != 0 ? 4 : 16;", "const std::uint32_t bytes = ((raw >> 28) & 1) != 0 ? 16 : 4;"),
    "report-only-none": ("    if (operation == 2) {\n        return {ReportNoteKind::UnknownWrite, bytes};\n    }", "    if (operation == 2) {\n        return {};\n    }"),
    "report-acquire-written": ("    return {};\n}\n\n/// The releases the front sent", "    return {ReportNoteKind::UnknownWrite, bytes};\n}\n\n/// The releases the front sent"),
    "unknown-note-first-word-only": ("        for (std::uint64_t offset = 0; offset < bytes; offset += 4) {\n            Note(device_address + offset, 0, false, position, translation, producer);",
                                     "        (void)bytes;\n        for (std::uint64_t offset = 0; offset < 4; offset += 4) {\n            Note(device_address + offset, 0, false, position, translation, producer);"),
    "unknown-note-known": ("            Note(device_address + offset, 0, false, position, translation, producer);\n        }\n    }\n    /// A puller semaphore",
                           "            Note(device_address + offset, 0, true, position, translation, producer);\n        }\n    }\n    /// A puller semaphore"),
    "note-producer-dropped": ("return {cell.kind, cell.payload, cell.position, cell.translation, cell.producer};", "return {cell.kind, cell.payload, cell.position, cell.translation};"),
    "queued-producer-puller": ("in.queued.position, QueuedProducer(in.queued), in.queued.payload};", "in.queued.position, Producer::Puller, in.queued.payload};"),
    "notmet-producer-not-counted": ("        Add(site.not_met_producer[static_cast<std::size_t>(decision.producer) < ProducerCount\n                                      ? static_cast<std::size_t>(decision.producer)\n                                      : ProducerCount - 1]);", ""),
    "notmet-equal-published-not-counted": ("        if (decision.published_equals_target) {\n            Add(site.not_met_equal_published);\n        }", ""),
    "notmet-equal-flag-always": ("not_met.published_equals_target = in.published.value == in.value;", "not_met.published_equals_target = true;"),
    "decide-queued-strict": ("if (Meets(in.op, in.queued.payload, in.value)) {", "if (in.queued.payload > in.value) {"),
    "decide-short-drains": ('        return {Answer::NotMet, Reason::None, 0, QueuedProducer(in.queued), in.queued.payload};\n    case QueuedKind::KnownAdd:', '        break;\n    case QueuedKind::KnownAdd:'),
    "decide-unknown-as-none": ("    case QueuedKind::Unknown:\n        return drain(Reason::QueuedUnknown);", "    case QueuedKind::Unknown:\n        break;"),
    "decide-evicted-as-none": ("        return drain(Reason::NoteEvicted);", "        break;"),
    "decide-position-dropped": ('return {Answer::MetByQueued, Reason::None, in.queued.position, QueuedProducer(in.queued), in.queued.payload};', 'return {Answer::MetByQueued, Reason::None, 0, QueuedProducer(in.queued), in.queued.payload};'),
    # C3-B1: nothing queued drains; only a met queued release passes, only with noted.
    "decide-none-passes": ("    return drain(Reason::NoQueuedRelease);", "    return {Answer::MetByQueued, Reason::None, 0};"),
    "passes-in-verify": ('return mode == Mode::Noted && Met(decision);', 'return mode != Mode::Drain && Met(decision);'),
    "passes-any-answer": ('return mode == Mode::Noted && Met(decision);', 'return mode == Mode::Noted && decision.answer != Answer::Drain;'),
    # C3-B2: a note holds only in the release's translation.
    "notes-translation-dropped": ("return {cell.kind, cell.payload, cell.position, cell.translation, cell.producer};",
                                  "return {cell.kind, cell.payload, cell.position, {}, cell.producer};"),
    "decide-space-ignored": ("        if (in.queued.translation.space != in.translation.space) {",
                             "        if (false && in.queued.translation.space != in.translation.space) {"),
    "decide-generation-ignored": ("        if (in.queued.translation.generation != in.translation.generation) {",
                                  "        if (false) {"),
    # C3-B3: the acquire's own translation must hold from before the lookup to after it.
    "decide-unstable-accepted": ("    if (!VideoCommon::MapGeneration::Stable(in.translation.generation) ||\n        in.translation_after",
                                 "    if (false ||\n        in.translation_after"),
    "decide-after-ignored": ("        in.translation_after != in.translation.generation) {",
                             "        false) {"),
    "decide-stability-only-for-notes": ("    if (!VideoCommon::MapGeneration::Stable(in.translation.generation) ||\n        in.translation_after != in.translation.generation) {",
                                        "    if (in.queued.kind != QueuedKind::None && (!VideoCommon::MapGeneration::Stable(in.translation.generation) ||\n        in.translation_after != in.translation.generation)) {"),
    "line-compute-as-waits": ("\"; no queued release while compute was queued \" + rate(t.unnoted_compute_queued)",
                              "\"; no queued release while compute was queued \" + rate(t.poll_waits)"),
    # C3-B2 (30.3): a noted release publishes at its bound device address.
    "publish-ignores-binding": ("    if (target.bound && at_device(target.device)) {", "    if (false && target.bound && at_device(target.device)) {"),
    "publish-bound-and-gpu": ("    if (target.bound && at_device(target.device)) {\n        return;\n    }",
                              "    if (target.bound && at_device(target.device)) {\n        at_gpu();\n        return;\n    }"),
    "publish-unbound-at-device": ("    if (target.bound && at_device(target.device)) {", "    if (at_device(target.device)) {"),
    # The QMD feed: what the back published.
    "published-ignored": ("    if (in.published.found) {\n", "    if (false && in.published.found) {\n"),
    "published-strict": ("        if (in.published.value >= in.value) {", "        if (in.published.value > in.value) {"),
    "published-short-drains": ("\n        return {Answer::NotMet, Reason::None, 0, in.published.producer, in.published.value};",
                               "\n        return drain(Reason::NoQueuedRelease);"),
    "published-before-notes": ("    switch (in.queued.kind) {\n    case QueuedKind::Known:",
                               "    if (in.published.found && in.published.value >= in.value) {\n        return {Answer::MetByPublished, Reason::None, in.published.position, in.published.producer, in.published.value};\n    }\n    switch (in.queued.kind) {\n    case QueuedKind::Known:"),
    "published-position-dropped": ("            return {Answer::MetByPublished, Reason::None, in.published.position, in.published.producer,",
                                   "            return {Answer::MetByPublished, Reason::None, 0, in.published.producer,"),
    "met-ignores-published": ("return decision.answer == Answer::MetByQueued || decision.answer == Answer::MetByPublished;",
                              "return decision.answer == Answer::MetByQueued;"),
    "poll-no-release-drains": ("decision.answer == Answer::Drain && decision.reason != Reason::NoQueuedRelease) {", "decision.answer == Answer::Drain) {"),
    "table-key-unchecked": ("        if (key == 0 || (packed >> 32) != key) {", "        if (key == 0 || packed == 0) {"),
    "table-forget-any": ("        if ((cell.packed.load(std::memory_order_relaxed) >> 32) == key) {", "        if (true) {"),
    "table-forget-noop": ("            cell.packed.store(0, std::memory_order_release);\n        }\n    }", "            (void)cell;\n        }\n    }"),
    "table-unaligned-kept": ("        if ((device_address & 3) != 0 || key == 0 || key > 0xffffffffULL) {", "        if (key == 0 || key > 0xffffffffULL) {"),
    "table-producer-lost": ("                producer < ProducerCount ? static_cast<Producer>(producer) : Producer::Other};",
                            "                producer < ProducerCount ? Producer::Other : Producer::Other};"),
    "table-reset-keeps": ("            cell.packed.store(0, std::memory_order_relaxed);\n            cell.meta.store(0, std::memory_order_relaxed);",
                          "            (void)cell;"),
    "scope-off-back": ("        if (on_back_thread && publishing_enabled.load(std::memory_order_relaxed)) {",
                       "        if (publishing_enabled.load(std::memory_order_relaxed)) {"),
    "scope-ignores-enabled": ("        if (on_back_thread && publishing_enabled.load(std::memory_order_relaxed)) {",
                              "        if (on_back_thread) {"),
    "scope-position-start": ("            publishing = {true, producer, back_entry_position + 1};",
                             "            publishing = {true, producer, back_entry_position};"),
    "scope-not-restored": ("    ~PublishScope() {\n        publishing = saved;", "    ~PublishScope() {\n        (void)saved;"),
    "compare-wrong-missed": ("            return Disagreement::Wrong;", "            return Disagreement::None;"),
    "compare-decreased-missed": ("return drained_word < decision.value ? Disagreement::Decreased", "return drained_word < 0u + (decision.value & 0) ? Disagreement::Decreased"),
    "count-published-as-queued": ("        Add(site.by_published[static_cast<std::size_t>(decision.producer)]);", "        Add(site.by_queued);"),
    "line-published-producer": ("\"met by a published release: puller \" + p(Producer::Puller) + \", QMD \" + p(Producer::Qmd) +",
                                "\"met by a published release: puller \" + p(Producer::Puller) + \", QMD \" + p(Producer::QmdAdd) +"),
    "report-long-high-skipped": ("        table.Publish(device_address + 4, static_cast<std::uint32_t>(value >> 32), publishing.position,",
                                 "        table.Publish(device_address + 4, static_cast<std::uint32_t>(value), publishing.position,"),
    "report-timestamp-kept": ("        table.Forget(device_address + 8);\n", ""),
    "report-short-as-long": ("    if (long_report) {\n        table.Publish(device_address + 4", "    if (long_report || true) {\n        table.Publish(device_address + 4"),
    "report-without-scope": ("    if (!publishing.active) [[likely]] {\n        return;\n    }\n    PublishedWords& table",
                             "    if (false) {\n        return;\n    }\n    PublishedWords& table"),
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
    # The counters and the line.
    "count-queued-as-not-met": ("    case Answer::MetByQueued:\n        Add(site.by_queued);", "    case Answer::MetByQueued:\n        Add(site.not_met);"),
    "count-drain-reason-lost": ("        Add(site.drained[static_cast<std::size_t>(decision.reason)]);", "        Add(site.drained[0]);"),
    "take-keeps": ("const auto take = [](std::atomic<std::uint64_t>& counter) { return counter.exchange(0, std::memory_order_relaxed); };",
                   "const auto take = [](std::atomic<std::uint64_t>& counter) { return counter.load(std::memory_order_relaxed); };"),
    "count-equal-waits-dropped": ("    totals.poll_equal_waits = take(counters.poll_equal_waits);", "    totals.poll_equal_waits = 0;"),
    "line-equal-valve-as-waits": ("rate(t.poll_equal_valve)", "rate(t.poll_equal_waits)"),
    "line-waits-as-valve": ("\" (waits without a drain \" + rate(t.poll_waits)", "\" (waits without a drain \" + rate(t.poll_valve)"),
    "line-unlanded-as-late": ("\", unlanded (an error) \" +\n            std::to_string(d(Disagreement::Unlanded))",
                              "\", unlanded (an error) \" +\n            std::to_string(d(Disagreement::Late))"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/engines/acquire_answer.h", TEST, "[acquire-answer]",
                                 MUTATIONS, OUT, "acquire-answer mutants", sys.argv[1:]))
