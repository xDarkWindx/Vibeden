# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/draw-path-plan.md 14.3 (MD, video_core/macro_read_md.h and the Tracker in macro_read_sim.h).

Mutates a COPY of one header at a time (the copy precedes src/ on the include path; the source is never touched), builds
src/tests/video_core/macro_read_md.cpp against it and runs every [macro-read-md] case alone through the shared Catch2
executor via tools/common/header_mutants.py. Only a normal CHECK/REQUIRE failure kills a mutant; anything else is exit 2. The mutants build without -Werror (a mutant may leave a parameter unused); the unmutated
control builds the same way, and the real build of the test stays -Werror in run.sh."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("MACRO_READ_MD_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "macro-read-md-mutants"))
TEST = ROOT / "src/tests/video_core/macro_read_md.cpp"
MD = ("video_core/macro_read_md.h", ROOT / "src/video_core/macro_read_md.h")
SIM = ("video_core/macro_read_sim.h", ROOT / "src/video_core/macro_read_sim.h")
CEC = ("video_core/compute_entry_class.h", ROOT / "src/video_core/compute_entry_class.h")
CEC_TEST = ROOT / "src/tests/video_core/compute_entry_class.cpp"

# Each pattern must occur exactly once in its header.
MD_MUTATIONS = {
    # The mode acts on the decision.
    "drain-mode-creates-a-mechanism": ("    return mode != Mode::Drain;\n", "    return true;\n"),
    "drain-mode-touches-the-engine": ("    if (mechanism == nullptr) {\n        return drained_read();",
                                       "    if (mechanism == nullptr) {\n        (void)env.Generation();\n        return drained_read();"),
    "verify-candidate-after-the-drain": ("    if (decision.action == Action::Hit) {\n        env.ReadUnsafe(address, std::span<std::uint32_t>{m.read_candidate});\n    } else {\n        m.read_candidate = m.read_forward;\n    }\n    if (!drained_read()) {\n        return false;\n    }",
                                          "    if (!drained_read()) {\n        return false;\n    }\n    if (decision.action == Action::Hit) {\n        env.ReadUnsafe(address, std::span<std::uint32_t>{m.read_candidate});\n    } else {\n        m.read_candidate = m.read_forward;\n    }"),
    "verify-returns-the-candidate": ("    ++m.totals.checks;\n    for (std::size_t index = 0; index < words.size(); ++index) {\n        if (m.read_candidate[index] != words[index]) {",
                                      "    ++m.totals.checks;\n    for (std::size_t index = 0; index < words.size(); ++index) {\n        words[index] = m.read_candidate[index];\n        if (m.read_candidate[index] != words[index]) {"),
    "verify-hit-refreshes-the-snapshot": ("    // verify: the candidate is taken before the drain; the macro gets the drained words, and the snapshot stays.\n",
                                           "    m.Store(m.read_segments, env.Position(), space);\n"),
    "verify-does-not-drain": ("    if (!drained_read()) {\n        return false;\n    }\n    ++m.totals.checks;", "    if (!env.ReadSafe(address, words)) {\n        return false;\n    }\n    ++m.totals.checks;"),
    "verify-difference-uncounted": ("            ++m.totals.differences;\n            ++m.totals.differences_total;", "            ++m.totals.differences_total;"),
    "verify-difference-not-reported": ("            env.OnDifference(address, index, m.read_candidate[index], words[index]);\n", ""),
    "verify-difference-wrong-index": ("env.OnDifference(address, index, m.read_candidate[index], words[index]);", "env.OnDifference(address, index + 1, m.read_candidate[index], words[index]);"),
    "snapshot-hit-drains-too": ("    if (m.GetMode() == Mode::Snapshot) {\n        if (decision.action == Action::Hit) {\n            env.ReadUnsafe(address, words);",
                                 "    if (m.GetMode() == Mode::Snapshot) {\n        if (decision.action == Action::Hit) {\n            env.Drain();\n            env.ReadUnsafe(address, words);"),
    "snapshot-forward-reads-memory": ("            std::copy(m.read_forward.begin(), m.read_forward.end(), words.begin());", "            env.ReadUnsafe(address, words);"),
    "miss-no-snapshot": ("        m.Store(m.read_segments, env.Position(), space);\n        return true;\n    }\n    if (decision.action == Action::Hit)", "        return true;\n    }\n    if (decision.action == Action::Hit)"),
    "miss-snapshot-before-the-drain": ("        env.Drain();\n        env.FlushPages(", "        m.Store(m.read_segments, env.Position(), space);\n        env.Drain();\n        env.FlushPages("),
    "miss-snapshot-after-a-failed-read": ("        if (!env.ReadSafe(address, words)) {\n            return false;\n        }\n        if (stale_source",
                                           "        const bool read_ok = env.ReadSafe(address, words);\n        (void)read_ok;\n        if (stale_source"),
    "miss-flush-only-the-words": ("        env.FlushPages(address & ~std::uint64_t{0xfff}, ((address + words.size() * 4 + 0xfff) & ~std::uint64_t{0xfff}) -\n                                                             (address & ~std::uint64_t{0xfff}));",
                                   "        env.FlushPages(address, words.size() * 4);"),
    "miss-no-flush": ("        env.FlushPages(address & ~std::uint64_t{0xfff}, ((address + words.size() * 4 + 0xfff) & ~std::uint64_t{0xfff}) -\n                                                             (address & ~std::uint64_t{0xfff}));\n", ""),
    "miss-not-counted": ("        ++m.totals.misses[static_cast<std::size_t>(decision.reason)];\n", ""),
    "untranslated-takes-the-snapshot": ("        ++m.totals.untranslated;\n        return drained_read();", "        ++m.totals.untranslated;\n        const bool ok = drained_read();\n        if (ok) {\n            m.Store(m.read_segments, env.Position(), space);\n        }\n        return ok;"),
    "readable-not-asked": ("    if (words.empty() || !env.Readable(address, words.size()) ||\n        !m.Translate", "    if (words.empty() ||\n        !m.Translate"),
    "forward-buffer-not-sized": ("    m.read_forward.resize(words.size());\n", ""),
    # Translation and the memo.
    "translate-generation-not-read": ("        segments.clear();\n        const std::uint64_t generation = env.Generation();\n        space = env.AddressSpace();\n        if ((address & 3) != 0) {\n            return false;\n        }",
                                              "        segments.clear();\n        const std::uint64_t generation = 0;\n        space = env.AddressSpace();\n        if ((address & 3) != 0) {\n            return false;\n        }"),
    # 14.4: the snapshots are keyed by the address space; the old behaviour (the full generation) must be caught.
    "snapshot-compares-the-full-generation": ("        space = env.AddressSpace();\n", "        space = generation;\n"),
    "snapshot-key-reads-the-generation-env": ("        space = env.AddressSpace();\n", "        space = env.Generation();\n"),
    "memo-ignores-the-generation": ("cell.valid && cell.gpu_page == page && cell.generation == generation", "cell.valid && cell.gpu_page == page"),
    "memo-ignores-the-page": ("cell.valid && cell.gpu_page == page && cell.generation == generation", "cell.valid && cell.generation == generation"),
    "memo-keeps-unaligned-pages": ("if (!device || (*device & kPageMask) != 0) {", "if (!device) {"),
    "segment-offset-lost": ("segments.push_back({*device + (from & kPageMask), (to - from + 1) / 4});", "segments.push_back({*device, (to - from + 1) / 4});"),
    "segment-one-word-short": ("(to - from + 1) / 4});", "(to - from) / 4});"),
    "unaligned-read-translates": ("        if ((address & 3) != 0) {\n            return false;\n        }\n        const std::uint64_t last = address + words * 4 - 1;",
                                   "        const std::uint64_t last = address + words * 4 - 1;"),
    # The notes.
    "upload-unaligned-noted": ("        if ((address & 3) != 0 || !device) {", "        if (!device) {"),
    "upload-untranslated-noted": ("        if ((address & 3) != 0 || !device) {\n            NoteUnranged(position, Source::Untranslatable);\n            return;\n        }\n        tracker.NoteUpload(*device, value, position);",
                                   "        if ((address & 3) != 0 || !device) {\n            return;\n        }\n        tracker.NoteUpload(*device, value, position);"),
    "write-untranslated-noted": ("            if (!device) {\n                NoteUnranged(position, Source::Untranslatable);\n                return;\n            }\n            const std::uint64_t from",
                                  "            if (!device) {\n                return;\n            }\n            const std::uint64_t from"),
    "semaphore-not-noted": ("    mechanism.NoteWrite(env, address, bytes, position);\n}\n\n/// Statistics only, for a miss", "    (void)env; (void)address; (void)bytes; (void)position; (void)mechanism;\n}\n\n/// Statistics only, for a miss"),
    "semaphore-one-word": ("    mechanism.NoteWrite(env, address, bytes, position);\n}\n\n/// Statistics only, for a miss", "    mechanism.NoteWrite(env, address, 4, position);\n}\n\n/// Statistics only, for a miss"),
    "write-not-noted": ("            tracker.NoteWrite(*device + (from & kPageMask), to - from + 1, position);\n", ""),
    "write-first-page-only": ("page <= last >> kPageBits; ++page) {\n            const auto device = Device(env, page << kPageBits);", "page <= (address >> kPageBits); ++page) {\n            const auto device = Device(env, page << kPageBits);"),
    "write-whole-page": ("tracker.NoteWrite(*device + (from & kPageMask), to - from + 1, position);", "tracker.NoteWrite(*device, 4096, position);"),
    "unranged-not-noted": ("        tracker.NoteUnranged(position);\n        ++totals.unranged;", "        ++totals.unranged;"),
    "host-wait-not-noted": ("        tracker.NoteHostWait();\n", ""),
    "dispatch-not-noted": ("        tracker.NoteDispatch(position);\n    }\n\n    // ---- Reads", "    }\n\n    // ---- Reads"),
    "compute-entry-is-unranged": ("    if (engine == DrawPathStats::EngineClass::Compute) {\n        mechanism.NoteDispatch(position);", "    if (engine == DrawPathStats::EngineClass::Compute) {\n        mechanism.NoteUnranged(position);"),
    "other-engine-is-a-dispatch": ("    } else {\n        mechanism.NoteUnranged(position, engine ==", "    } else {\n        mechanism.NoteDispatch(position);\n        (void)(engine =="),
    "3d-entry-is-unranged": ("    if (engine == DrawPathStats::EngineClass::Maxwell3D) {\n        return;\n    }", "    if (engine == DrawPathStats::EngineClass::Maxwell3D) {\n        mechanism.NoteUnranged(position);\n        return;\n    }"),
    "unknown-engine-ignored": ("    } else {\n        mechanism.NoteUnranged(position, engine ==", "    } else if (engine != DrawPathStats::EngineClass::Unknown) {\n        mechanism.NoteUnranged(position, engine =="),
    # Window, reset, line.
    "take-keeps-the-process-total-out": ("        const std::uint64_t kept = totals.differences_total;\n        totals = Totals{};\n        totals.differences_total = kept;\n        totals.mode = mode;\n        return window;",
                                          "        totals = Totals{};\n        totals.mode = mode;\n        return window;"),
    "reset-forgets-the-process-total": ("        const std::uint64_t kept = totals.differences_total;\n        totals = Totals{};\n        totals.differences_total = kept;\n        totals.mode = mode;\n    }",
                                         "        totals = Totals{};\n        totals.mode = mode;\n    }"),
    "reset-keeps-the-snapshots": ("        tracker.Reset();\n        for (MemoCell& cell : memo) {", "        for (MemoCell& cell : memo) {"),
    "reset-keeps-the-memo": ("        for (MemoCell& cell : memo) {\n            cell = MemoCell{};\n        }\n", ""),
    "take-pages-gauge-missing": ("        totals.pages = tracker.Used();\n", ""),
    "publish-forgets-the-differences": ("    Add(counters.differences, t.differences);\n", ""),
    "publish-forgets-the-mode": ("    counters.mode.store(static_cast<std::uint8_t>(t.mode), std::memory_order_relaxed);\n", ""),
    "publish-forgets-forwards": ("    Add(counters.forwards, t.forwards);\n", ""),
    "line-verify-part-always": ("    if (t.mode == Mode::Verify) {", "    if (true) {"),
    "line-mode-name-swapped": ("return mode == Mode::Drain ? \"drain\" : mode == Mode::Verify ? \"verify\" : \"snapshot\";", "return mode == Mode::Drain ? \"drain\" : mode == Mode::Verify ? \"snapshot\" : \"verify\";"),
    "line-misses-sum-missing": ("        misses += value;\n", ""),
    "line-collision-as-written": ("    line += \", table collision \" + miss(Reason::Collision);", "    line += \", table collision \" + miss(Reason::Written);"),
}

SIM_MUTATIONS = {
    "space-ignored": ("                if (cell->space != space) {\n                    return Reason::Generation;\n                }\n", ""),
    "snapshot-without-space": ("cell = {page, position, space, host_epoch, true};", "cell = {page, position, 0, host_epoch, true};"),
    "host-wait-ignored": ("        ++host_epoch;\n    }\n    /// Statistics only: the source", "    }\n    /// Statistics only: the source"),
    "host-wait-epoch-not-kept": ("cell = {page, position, space, host_epoch, true};", "cell = {page, position, space, 0, true};"),
    "host-wait-after-the-order": ("                if (!stale && cell->host_epoch != host_epoch) {\n                    return Reason::Unranged;\n                }\n", ""),
    "unranged-ignored": ("    void NoteUnranged(std::uint64_t position) {\n        last_unranged = position;\n    }\n    /// A host-level wait",
                         "    void NoteUnranged(std::uint64_t position) {\n        (void)position;\n    }\n    /// A host-level wait"),
    "dispatch-ignored": ("    void NoteDispatch(std::uint64_t position) {\n        last_dispatch = position;\n    }\n    void NoteUnranged(std::uint64_t position) {\n        last_unranged = position;\n    }\n    /// A host-level wait",
                         "    void NoteDispatch(std::uint64_t position) {\n        (void)position;\n    }\n    void NoteUnranged(std::uint64_t position) {\n        last_unranged = position;\n    }\n    /// A host-level wait"),
    "forward-older-upload": ("        writes[key & write_mask] = {key, position, value, kind};",
                             "        WriteCell& cell = writes[key & write_mask];\n        if (cell.kind == WriteKind::Upload && cell.key == key && kind == WriteKind::Upload) {\n            cell.position = position;\n            return;\n        }\n        cell = {key, position, value, kind};"),
    "forward-value-lost": ("                        forward[word] = cell.value;", "                        forward[word] = 0;"),
    "forward-value-of-the-next-word": ("                        forward[word] = cell.value;", "                        forward[word] = writes[(key + 1) & write_mask].value;"),
    "forward-index-per-segment": ("        std::uint64_t word = 0;\n        for (const Segment& segment : segments) {\n            if ((segment.address & 3) != 0) {", "        std::uint64_t word = 0;\n        for (const Segment& segment : segments) {\n            word = 0;\n            if ((segment.address & 3) != 0) {"),
    "forward-with-a-word-uncovered": ("        if (reported || (uploaded != 0 && uploaded != total)) {\n            return Reason::Written;\n        }\n        return uploaded == total ? Reason::Forwardable : Reason::Hit;",
                                      "        if (reported) {\n            return Reason::Written;\n        }\n        return uploaded != 0 ? Reason::Forwardable : Reason::Hit;"),
    "report-overwrites-nothing": ("        for (std::uint64_t key = address >> 2; key <= (address + bytes - 1) >> 2; ++key) {\n            Note(key, WriteKind::Report, position, 0);",
                                  "        for (std::uint64_t key = address >> 2; key <= (address + bytes - 1) >> 2; ++key) {\n            if (writes[key & write_mask].kind != WriteKind::Upload) Note(key, WriteKind::Report, position, 0);"),
    "position-snapshot-ge": ("if (cell.kind == WriteKind::None || cell.position <= snapshot) {", "if (cell.kind == WriteKind::None || cell.position < snapshot) {"),
    "position-dispatch-ge": ("if (last_dispatch > oldest) {", "if (last_dispatch >= oldest) {"),
    "position-unranged-ge": ("if (!stale && last_unranged > oldest) {", "if (!stale && last_unranged >= oldest) {"),
    "order-dispatch-before-unranged": ("        if (!stale && last_unranged > oldest) {\n            return Reason::Unranged;\n        }\n        if (last_dispatch > oldest) {\n            return Reason::Dispatch;\n        }\n",
                                       "        if (last_dispatch > oldest) {\n            return Reason::Dispatch;\n        }\n        if (!stale && last_unranged > oldest) {\n            return Reason::Unranged;\n        }\n"),
    "order-written-before-collision": ("        if (collided) {\n            return Reason::Collision;\n        }\n        if (reported", "        if (collided && !reported) {\n            return Reason::Collision;\n        }\n        if (reported"),
    "order-unranged-before-space": ("                if (cell->space != space) {\n                    return Reason::Generation;\n                }\n", "                if (cell->space != space && last_unranged == 0) {\n                    return Reason::Generation;\n                }\n"),
    "collision-ignored": ("                if (cell.key != key) {\n                    collided = true;", "                if (cell.key != key) {\n                    (void)collided;"),
    "oldest-is-the-last-page": ("snapshot_oldest = (std::min)(snapshot_oldest, cell->position);", "snapshot_oldest = cell->position;"),
    "page-found-by-cell-only": ("return cell.taken && cell.page == page ? &cell : nullptr;", "return cell.taken ? &cell : nullptr;"),
    "snapshot-replacement-uncounted": ("                } else if (cell.page != page) {\n                    ++replaced;", "                } else if (cell.page != page) {"),
    # docs/draw-path-plan.md 27 (C-3): the queued-write query and the getters.
    "queued-consumed-strict": ("cell.position <= consumed) {", "cell.position < consumed) {"),
    "queued-consumed-inverted": ("cell.position <= consumed) {", "cell.position > consumed) {"),
    "queued-maybe-as-none": ("return cell.key == key ? QueuedWrite::Exact : QueuedWrite::Maybe;", "return cell.key == key ? QueuedWrite::Exact : QueuedWrite::None;"),
    "queued-maybe-as-exact": ("return cell.key == key ? QueuedWrite::Exact : QueuedWrite::Maybe;", "return QueuedWrite::Exact;"),
    "queued-empty-cell-is-exact": ("if (cell.kind == WriteKind::None || cell.position <= consumed) {", "if (cell.kind != WriteKind::None && cell.position <= consumed) {"),
    "last-dispatch-reads-unranged": ("        return last_dispatch;\n", "        return last_unranged;\n"),
    "last-unranged-reads-dispatch": ("        return last_unranged;\n", "        return last_dispatch;\n"),
}

# Additions to MD for docs/draw-path-plan.md 27 (C-3): the wrapper of the query.
MD_MUTATIONS.update({
    "queued-unaligned-looked-up": ("        if (!device || (address & 3) != 0) {\n            return MacroReadSim::QueuedWrite::Maybe;",
                                   "        if (!device) {\n            return MacroReadSim::QueuedWrite::Maybe;"),
    "queued-untranslated-is-none": ("            return MacroReadSim::QueuedWrite::Maybe;", "            return MacroReadSim::QueuedWrite::None;"),
    "queued-gpu-address-looked-up": ("return tracker.QueuedAt(*device, consumed);", "return tracker.QueuedAt(address, consumed);"),
    "queued-ignores-consumed": ("return tracker.QueuedAt(*device, consumed);", "return tracker.QueuedAt(*device, 0);"),
    "md-last-dispatch-reads-unranged": ("        return tracker.LastDispatch();\n", "        return tracker.LastUnranged();\n"),
    "md-last-unranged-reads-dispatch": ("        return tracker.LastUnranged();\n", "        return tracker.LastDispatch();\n"),
})

# The miss reason Unranged explained (statistics only): the source of each note, the attribution of a miss, the
# comparison with the stale snapshot, and that none of it runs with the statistics off.
MD_MUTATIONS.update({
    "cause-unranged-source-not-recorded": ("            tracker.NoteUnrangedSource(source);\n", ""),
    "cause-host-wait-source-not-recorded": ("            tracker.NoteHostWaitSource(source);\n", ""),
    "cause-notes-counted-with-statistics-off": ("        ++totals.unranged;\n        if (publish) [[unlikely]] {\n            tracker.NoteUnrangedSource",
                                                "        ++totals.unranged;\n        if (true) {\n            tracker.NoteUnrangedSource"),
    "cause-engine-class-lost": ("engine == DrawPathStats::EngineClass::TwoD  ? Source::Engine2D", "engine == DrawPathStats::EngineClass::TwoD  ? Source::EngineOther"),
    "cause-untranslatable-untagged": ("            NoteUnranged(position, Source::Untranslatable);\n            return;\n        }\n        tracker.NoteUpload",
                                      "            NoteUnranged(position);\n            return;\n        }\n        tracker.NoteUpload"),
    "cause-attribution-uncounted": ("    ++m.totals.unranged_by[source];\n", ""),
    "cause-both-uncounted": ("    m.totals.unranged_both += cause.both ? 1 : 0;\n", ""),
    "ceiling-with-statistics-off": ("if (m.Publishes() && decision.reason == Reason::Unranged) [[unlikely]] {", "if (decision.reason == Reason::Unranged) {"),
    "ceiling-for-every-reason": ("if (m.Publishes() && decision.reason == Reason::Unranged) [[unlikely]] {", "if (m.Publishes()) {"),
    "ceiling-same-different-swapped": ("++(same ? m.totals.stale_same : m.totals.stale_different)[stale_source];",
                                       "++(same ? m.totals.stale_different : m.totals.stale_same)[stale_source];"),
    "ceiling-candidate-after-the-drain": ("        std::size_t stale_source = SourceCount; // SourceCount: nothing to compare after the read\n",
                                          "        env.Drain();\n        std::size_t stale_source = SourceCount;\n"),
    # MDStat-B1: the stale hit from memory is not read (counted apart); the mutants read the memory in the probes' place,
    # or compare the forwarded buffer in its place, or drop the count.
    "ceiling-hit-reads-memory": ("            stale_source = StaleCandidate(m, words.size(), space);",
                                 "            m.read_candidate.resize(words.size());\n            env.ReadUnsafe(address, std::span<std::uint32_t>{m.read_candidate});\n            stale_source = StaleCandidate(m, words.size(), space);"),
    "ceiling-hit-unread-uncounted": ("        ++m.totals.stale_unread;\n        return SourceCount;", "        return SourceCount;"),
    "ceiling-hit-compared-with-forward": ("    if (stale == Reason::Hit) {\n        ++m.totals.stale_unread;\n        return SourceCount;\n    }\n",
                                          "    if (false) {\n        ++m.totals.stale_unread;\n        return SourceCount;\n    }\n"),
    "ceiling-publish-forgets-unread": ("    Add(counters.stale_unread, t.stale_unread);\n", ""),
    "ceiling-take-forgets-unread": ("    t.stale_unread = Take(counters.stale_unread);\n", ""),
    "ceiling-missing-compared": ("    if (!cause.complete) {\n        ++m.totals.stale_missing;\n        return SourceCount;\n    }\n", ""),
    "ceiling-later-reason-compared": ("    if (stale != Reason::Hit && stale != Reason::Forwardable) {", "    if (false) {"),
    "ceiling-publish-forgets-same": ("        Add(counters.stale_same[source], t.stale_same[source]);\n", ""),
    "ceiling-take-forgets-notes": ("        t.notes_by[source] = Take(counters.notes_by[source]);\n", ""),
    "ceiling-line-same-different-swapped": ("return rate(t.stale_same[s]) + \" same \" + rate(t.stale_different[s]) + \" different\";",
                                            "return rate(t.stale_different[s]) + \" same \" + rate(t.stale_same[s]) + \" different\";"),
})
SIM_MUTATIONS.update({
    "cause-wrong-source-when-both": ("result.source = host ? last_host_source : unranged ? last_unranged_source : Source::Untagged;",
                                     "result.source = unranged ? last_unranged_source : host ? last_host_source : Source::Untagged;"),
    "cause-both-is-either": ("result.both = host && unranged;", "result.both = host || unranged;"),
    "cause-unranged-at-the-snapshot-is-since": ("oldest != ~std::uint64_t{0} && last_unranged > oldest;", "oldest != ~std::uint64_t{0} && last_unranged >= oldest;"),
    "cause-unranged-source-not-kept": ("        last_unranged_source = source;\n", "        (void)source;\n"),
    "cause-host-source-not-kept": ("        last_host_source = source;\n", "        (void)source;\n"),
    "ceiling-stale-sees-the-host-wait": ("if (!stale && cell->host_epoch != host_epoch) {", "if (cell->host_epoch != host_epoch) {"),
    "ceiling-stale-sees-the-unranged-note": ("if (!stale && last_unranged > oldest) {", "if (last_unranged > oldest) {"),
    "ceiling-stale-misses-a-page": ("                if (cell == nullptr || cell->space != space) {\n                    result.complete = false;",
                                    "                if (cell == nullptr || cell->space != space) {"),
})

# The what-if of relaxed rules (statistics only): the notes it keeps, the page class, the candidate, the counts, the line.
MD_MUTATIONS.update({
    "whatif-defer-still-drops": ("            if (source != Source::Defer) {\n                relaxed_notes.unranged_other",
                                 "            if (true) {\n                relaxed_notes.unranged_other"),
    "whatif-other-unranged-not-kept": ("                relaxed_notes.unranged_other = position; // the what-if keeps dropping on every other source\n", ""),
    "whatif-launch-not-kept": ("            relaxed_notes.launch = position;\n", ""),
    "whatif-upload-as-launch": ("            relaxed_notes.upload = position;\n", "            relaxed_notes.launch = position;\n"),
    "whatif-entry-uncounted": ("        ++totals.compute_entries[static_cast<std::size_t>(entry)];\n", ""),
    "whatif-reset-keeps-the-notes": ("        relaxed_notes = {}; // positions begin again; the report pages are device pages and stay\n", ""),
    "whatif-report-page-not-kept": ("                report_pages.insert(*device >> kPageBits); // the what-if's page class, sticky\n", ""),
    "whatif-report-page-with-statistics-off": ("            if (publish) [[unlikely]] {\n                report_pages.insert",
                                               "            if (true) {\n                report_pages.insert"),
    "whatif-every-page-a-report": ("                if (m.ReportPage(page)) {", "                if (m.ReportPage(page) || true) {"),
    "whatif-gpu-written-not-sampled": ("    if (AnyGpuWritten(env, m.read_segments)) {\n        read.page = PageClass::GpuWritten;",
                                       "    if (false) {\n        read.page = PageClass::GpuWritten;"),
    "whatif-gpu-written-by-page-number": ("            if (env.GpuWritten(page << 12)) {", "            if (env.GpuWritten(page)) {"),
    "whatif-consumed-is-the-position": ("RelaxedRead read{true, m.FirstBlocker(relaxed, env.Consumed()), PageClass::Plain};",
                                        "RelaxedRead read{true, m.FirstBlocker(relaxed, env.Position()), PageClass::Plain};"),
    "whatif-incomplete-uncounted": ("        ++m.totals.relaxed_incomplete;\n", ""),
    "whatif-incomplete-classified": ("    if (!relaxed.complete) {\n        ++m.totals.relaxed_incomplete;\n        return {};\n    }\n",
                                     "    if (!relaxed.complete) {\n        ++m.totals.relaxed_incomplete;\n    }\n"),
    "whatif-forward-not-compared": ("    if (relaxed.reason == Reason::Forwardable) {\n        m.relaxed_candidate.resize(count);",
                                    "    if (false) {\n        m.relaxed_candidate.resize(count);"),
    # MDStat-B1: a memory candidate is not read before the drain, and is counted as not compared.
    "whatif-reads-memory": ("            relaxed = RelaxedBefore(m, env, words.size(), space);",
                            "            m.relaxed_candidate.resize(words.size());\n            env.ReadUnsafe(address, std::span<std::uint32_t>{m.relaxed_candidate});\n            relaxed = RelaxedBefore(m, env, words.size(), space);"),
    "whatif-memory-counted-as-compared": ("    if (relaxed.reason == Reason::Forwardable) {\n        m.relaxed_candidate.resize(count);",
                                          "    m.relaxed_candidate.assign(count, 0);\n    read.compared = true;\n    if (relaxed.reason == Reason::Forwardable) {\n        m.relaxed_candidate.resize(count);"),
    "whatif-not-compared-as-same": ("        !read.compared ? RelaxedNotCompared\n", "        !read.compared ? std::size_t{0}\n"),
    "whatif-publish-drops-not-compared": ("for (std::size_t outcome = 0; outcome < RelaxedOutcomeCount; ++outcome) {\n                Add(", "for (std::size_t outcome = 0; outcome < 2; ++outcome) {\n                Add("),
    "whatif-total-ignores-not-compared": ("sum += page[0] + page[1] + page[RelaxedNotCompared];", "sum += page[0] + page[1];"),
    "whatif-candidate-after-the-drain": ("        RelaxedRead relaxed; // statistics only: not counted unless publishing\n",
                                         "        RelaxedRead relaxed;\n        env.Drain();\n"),
    "whatif-with-statistics-off": ("        if (m.Publishes()) [[unlikely]] {\n            relaxed = RelaxedBefore",
                                   "        if (true) {\n            relaxed = RelaxedBefore"),
    "whatif-only-unranged-misses": ("        if (m.Publishes()) [[unlikely]] {\n            relaxed = RelaxedBefore",
                                    "        if (m.Publishes() && decision.reason == Reason::Unranged) {\n            relaxed = RelaxedBefore"),
    "whatif-same-different-swapped": ("[static_cast<std::size_t>(read.page)][same ? 0 : 1];", "[static_cast<std::size_t>(read.page)][same ? 1 : 0];"),
    "whatif-first-touch-of-gpu-written": ("    if (read.page != PageClass::GpuWritten && AnyGpuWritten(env, m.read_segments)) {",
                                          "    if (AnyGpuWritten(env, m.read_segments)) {"),
    "whatif-first-touch-unsampled": ("    if (read.page != PageClass::GpuWritten && AnyGpuWritten(env, m.read_segments)) {",
                                     "    if (read.page != PageClass::GpuWritten) {"),
    "whatif-publish-forgets-the-matrix": ("                Add(counters.relaxed[blocker][page][outcome], t.relaxed[blocker][page][outcome]);\n", ""),
    "whatif-take-forgets-first-touch": ("    t.became_gpu_written = Take(counters.became_gpu_written);\n", ""),
    "whatif-publish-forgets-entries": ("        Add(counters.compute_entries[entry], t.compute_entries[entry]);\n", ""),
    "whatif-line-launch-ran-as-none": ("    line += \"; launch already run: \" + pages(Blocker::LaunchRan);", "    line += \"; launch already run: \" + pages(Blocker::None);"),
    "whatif-line-plain-as-report": ("        return \"plain \" + pair(PageClass::Plain)", "        return \"plain \" + pair(PageClass::Report)"),
    "whatif-line-different-as-same": ("\"/\" + Fixed(Detail::PerSecond(cell[1], seconds), 0);", "\"/\" + Fixed(Detail::PerSecond(cell[0], seconds), 0);"),
    "whatif-line-total-same-only": ("            sum += page[0] + page[1];", "            sum += page[0];"),
})
SIM_MUTATIONS.update({
    "whatif-relaxed-ignores-space": ("                if (cell == nullptr || cell->space != space) {\n                    return result;",
                                     "                if (cell == nullptr || (cell->space != space && false)) {\n                    return result;"),
    "whatif-relaxed-sees-dispatch": ("        result.complete = true;\n        result.reason = ClassifyWrites(segments, forward);",
                                     "        result.complete = true;\n        result.reason = last_dispatch > result.oldest ? Reason::Written : ClassifyWrites(segments, forward);"),
    "whatif-blocker-unranged-ge": ("if (notes.unranged_other > relaxed.oldest) {", "if (notes.unranged_other >= relaxed.oldest) {"),
    "whatif-blocker-consumed-strict": ("return notes.launch > consumed ? Blocker::LaunchQueued", "return notes.launch >= consumed ? Blocker::LaunchQueued"),
})

# docs/draw-path-plan.md 28 (MD-B1): the GPU-written page guard of every decision that would skip the drain, and the
# always-on count of the drains that saw a page's first GPU write.
MDB1_LOOP = ("    for (const Segment& segment : segments) {\n        if (segment.words == 0) {\n            continue;\n        }\n        const std::uint64_t last_page = (segment.address + segment.words * 4 - 1) >> 12;\n        for (std::uint64_t page = segment.address >> 12; page <= last_page; ++page) {\n            if (env.GpuWritten(page << 12)) {")
MD_MUTATIONS.update({
    "mdb1-guard-dropped": ("    const Decision decision =\n        GuardGpuWrittenPages(env, m.read_segments, m.Decide(m.read_segments, space, m.read_forward.data()));",
                           "    const Decision decision = m.Decide(m.read_segments, space, m.read_forward.data());"),
    "mdb1-unfed-trusted": ("    if (!env.GpuWrittenFed()) {\n        return {Action::Miss, Reason::GpuWrittenUnfed};",
                           "    if (false) {\n        return {Action::Miss, Reason::GpuWrittenUnfed};"),
    "mdb1-unfed-as-written": ("return {Action::Miss, Reason::GpuWrittenUnfed}; // a clean", "return {Action::Miss, Reason::GpuWrittenPage}; // a clean"),
    "mdb1-bits-ignored": ("    if (AnyGpuWritten(env, segments)) {\n        return {Action::Miss, Reason::GpuWrittenPage};",
                          "    if (false) {\n        return {Action::Miss, Reason::GpuWrittenPage};"),
    "mdb1-guard-overrides-the-rules": ("    if (decision.action == Action::Miss) {\n        return decision;\n    }\n    if (!env.GpuWrittenFed()) {",
                                       "    if (!env.GpuWrittenFed()) {"),
    "mdb1-forward-not-guarded": ("    if (decision.action == Action::Miss) {\n        return decision;\n    }\n    if (!env.GpuWrittenFed()) {",
                                 "    if (decision.action != Action::Hit) {\n        return decision;\n    }\n    if (!env.GpuWrittenFed()) {"),
    "mdb1-first-segment-only": (MDB1_LOOP, MDB1_LOOP.replace("if (segment.words == 0) {", "if (segment.words == 0 || &segment != &segments.front()) {")),
    "mdb1-detector-without-the-sample-before": ("        const bool clean_before = decision.reason != Reason::GpuWrittenPage &&",
                                                "        const bool clean_before = true || decision.reason != Reason::GpuWrittenPage &&"),
    "mdb1-detector-trusts-unfed-bits": ("decision.reason != Reason::GpuWrittenUnfed && env.GpuWrittenFed() &&", "decision.reason != Reason::GpuWrittenUnfed &&"),
    "mdb1-detector-uncounted": ("            ++m.totals.written_during_drain;\n", ""),
    "mdb1-publish-forgets-the-detector": ("    Add(counters.written_during_drain, t.written_during_drain);\n", ""),
    "mdb1-line-reasons-swapped": ("miss(Reason::GpuWrittenPage);", "miss(Reason::GpuWrittenUnfed);"),
    "mdb1-line-detector-missing": ("    line += \"; drained reads whose pages became GPU-written during the drain \" + rate(t.written_during_drain);\n", ""),
})

CEC_MUTATIONS = {
    "native-launch-bit-ignored": ("return (argument & 2) != 0 ? Class::Launch : Class::Other;", "return Class::Launch;"),
    "native-launch-bit-one": ("return (argument & 2) != 0 ? Class::Launch : Class::Other;", "return (argument & 1) != 0 ? Class::Launch : Class::Other;"),
    "native-action-any": ("return (argument & 15) > 1 ? Class::Launch : Class::Other;", "return (argument & 15) > 0 ? Class::Launch : Class::Other;"),
    "native-action-whole-argument": ("return (argument & 15) > 1 ? Class::Launch : Class::Other;", "return argument > 1 ? Class::Launch : Class::Other;"),
    "native-inline-qmd-other": ("    case InlineQmd:\n        return Class::Launch;", "    case InlineQmd:\n        return Class::Other;"),
    "native-qmd-action0-launches": ("    case QmdAction0:\n        return Class::Other;", "    case QmdAction0:\n        return Class::Launch;"),
    "native-macro-other": ("    if (method >= MacroStart) {\n", "    if (false) {\n"),
    "native-range-ignored": ("    if (method >= NativeMethods) {\n", "    if (false) {\n"),
    "native-exec-not-upload": ("    case ExecUpload:\n    case DataUpload:\n        return Class::UploadData; // ProcessNativeMethod",
                               "    case DataUpload:\n        return Class::UploadData; // ProcessNativeMethod"),
    "native-report-other": ("    case ReportSemaphoreD:\n        return Class::Report;\n    default:\n        return Class::Other; // a register",
                            "    default:\n        return Class::Other; // a register"),
    "legacy-launch-other": ("        return Class::Launch; // ProcessLaunch", "        return Class::Other; // ProcessLaunch"),
    "legacy-data-not-upload": ("    case ExecUpload:\n    case DataUpload:\n        return Class::UploadData;\n    case ReportSemaphoreD:\n        return Class::Report;\n    default:\n        return Class::Other;\n    }\n}",
                               "    case ExecUpload:\n        return Class::UploadData;\n    case ReportSemaphoreD:\n        return Class::Report;\n    default:\n        return Class::Other;\n    }\n}"),
    "mode-ignored": ("return mode == Mode::Native ? OfNative(method, argument) : OfLegacy(method);", "return mode == Mode::Native || true ? OfNative(method, argument) : OfLegacy(method);"),
    "stronger-inverted": ("? a : b;", "? b : a;"),
    "entry-first-word-only": ("for (std::size_t index = 0; index < count; ++index) {", "for (std::size_t index = 0; index < count && index < 1; ++index) {"),
    "entry-past-the-count": ("for (std::size_t index = 0; index < count; ++index) {", "for (std::size_t index = 0; index <= count && count != 0; ++index) {"),
}


# The FrontRunOnBack what-if by macro (statistics only): the class cache per start and code generation, the most frequent
# first refused method, the counts by class, the window and the gauges, the line.
MD_MUTATIONS.update({
    "by-macro-classifies-every-read": ("        if (cell == 0) {\n", "        if (true) {\n"),
    "by-macro-generation-ignored": ("            macro_classes.clear();\n", ""),
    "by-macro-starts-not-reset": ("            macro_starts = {};\n            refused_methods.clear();", "            refused_methods.clear();"),
    "by-macro-refused-not-reset": ("            refused_methods.clear();\n", ""),
    "by-macro-refused-counts-other-classes": ("            if (found == MacroClass::NotBackWritable) {", "            if (true) {"),
    "by-macro-refused-tie-highest": ("method < totals.refused_method)", "method > totals.refused_method)"),
    "by-macro-drained-always": ("totals.macro_drained[index] += drained ? 1 : 0;", "totals.macro_drained[index] += 1;"),
    "by-macro-wait-uncounted": ("        totals.macro_wait_ticks[index] += wait_ticks;\n", ""),
    "by-macro-reads-not-taken": ("t.macro_reads[c] = Take(counters.macro_reads[c]);", "t.macro_reads[c] = counters.macro_reads[c].load();"),
    "by-macro-starts-taken": ("t.macro_starts[c] = counters.macro_starts[c].load(std::memory_order_relaxed);", "t.macro_starts[c] = Take(counters.macro_starts[c]);"),
    "by-macro-refused-not-published": ("    counters.refused_method_macros.store(t.refused_method_macros, std::memory_order_relaxed);\n", ""),
    "by-macro-wait-not-per-us": ("static_cast<double>(t.macro_wait_ticks[c]) / ticks_per_us / seconds", "static_cast<double>(t.macro_wait_ticks[c]) / seconds"),
    "by-macro-reads-not-per-second": ("return rate(t.macro_reads[c]) + \"/\"", "return std::to_string(t.macro_reads[c]) + \"/\""),
})

# Part A (macro_effects.h, the AnalyzeEffects port): the abstract interpretation and the order of the eligibility.
EFFECTS = ("video_core/macro_effects.h", ROOT / "src/video_core/macro_effects.h")
EFFECTS_TEST = ROOT / "src/tests/video_core/macro_effects.cpp"
EFFECTS_MUTATIONS = {
    "effects-join-keeps-the-first": ("                if (to != from) {\n                    to = Unknown;\n                }", "                (void)to;\n                (void)from;"),
    "effects-unknown-predicate-one-side": ("                mask_count = 2;\n", "                mask_count = 1;\n"),
    "effects-loop-not-started-over": ("                            reach(repeat, end_next, state);", "                            (void)repeat;"),
    "effects-unknown-method-ignored": ("                        effects.methods_known = false;\n                    }\n                    // As the interpreter",
                                       "                    }\n                    // As the interpreter"),
    "effects-no-increment": ("Known(state.method.value + state.increment.value)", "Known(state.method.value)"),
    "effects-end-ignored": ("            if (last) {\n                continue;", "            if (false) {\n                continue;"),
    "effects-cancel-end-ignored": ("                            cancel_end = f.cancel_end;", "                            cancel_end = false;"),
    "effects-dread-not-data-ram": ("                case 30:\n                    effects.data_ram = true;\n", "                case 30:\n"),
    "effects-cap-not-conservative": ("            effects.methods_known = false;\n            effects.data_ram = true;\n", ""),
    "classify-157-ignored": ("    if (has(MmeDmaRead)) {\n        return {Eligibility::DmaRead, 0};\n    }\n", ""),
    "classify-data-ram-before-computed": ("    if (!effects.methods_known) {\n        return {Eligibility::ComputedMethod, 0};\n    }\n    if (effects.data_ram) {\n        return {Eligibility::DataRam, 0};\n    }",
                                          "    if (effects.data_ram) {\n        return {Eligibility::DataRam, 0};\n    }\n    if (!effects.methods_known) {\n        return {Eligibility::ComputedMethod, 0};\n    }"),
    "classify-back-writable-not-asked": ("        if (!back_writable(method)) {", "        if (false && !back_writable(method)) {"),
    "classify-register-read-ignored": ("    if (!effects.register_reads_known || !effects.register_reads.empty()) {", "    if (false) {"),
    "classify-register-read-unknown-ignored": ("    if (!effects.register_reads_known || !effects.register_reads.empty()) {", "    if (!effects.register_reads.empty()) {"),
    "classify-register-read-method-lost": ("effects.register_reads.empty() ? 0 : effects.register_reads.front()}", "0}"),
    "classify-register-read-after-writable": ("    if (!effects.register_reads_known || !effects.register_reads.empty()) {\n        return {Eligibility::RegisterRead, effects.register_reads.empty() ? 0 : effects.register_reads.front()};\n    }\n    for (const Word method : effects.methods) {\n        if (!back_writable(method)) {\n            return {Eligibility::NotBackWritable, method};\n        }\n    }\n",
                                              "    for (const Word method : effects.methods) {\n        if (!back_writable(method)) {\n            return {Eligibility::NotBackWritable, method};\n        }\n    }\n    if (!effects.register_reads_known || !effects.register_reads.empty()) {\n        return {Eligibility::RegisterRead, effects.register_reads.empty() ? 0 : effects.register_reads.front()};\n    }\n"),
    "classify-refused-method-lost": ("            return {Eligibility::NotBackWritable, method};", "            return {Eligibility::NotBackWritable, 0};"),
}


# Part B (macro_on_back.h, policy macro_on_back): ownership, the front's rules, routing, code copy, escapes, verify, line.
ON_BACK = ("video_core/macro_on_back.h", ROOT / "src/video_core/macro_on_back.h")
ON_BACK_TEST = ROOT / "src/tests/video_core/macro_on_back.cpp"
ON_BACK_MUTATIONS = {
    "mob-mark-no-register": ("            Set(reg_until[method], end);\n", ""),
    "mob-mark-no-shadow": ("                Set(shadow_until[method], end);\n", ""),
    "mob-read-no-wait": ("        env.Wait(until, WaitReason::RegisterRead);\n", ""),
    "mob-read-not-copied": ("        regs[method] = env.BackRegister(method);\n        owner.TakeRegister(method);",
                            "        owner.TakeRegister(method);"),
    "mob-replay-no-copy": ("            shadow[method] = env.BackShadow(method);\n", ""),
    "mob-write-not-forced": ("    bool stale_compare = reg != 0;", "    bool stale_compare = false;"),
    "mob-track-shadow-not-forced": ("        stale_compare |= word != 0;\n", ""),
    "mob-code-wait-skipped": ("        last_end = (std::max)(last_end, end);", "        last_end = 0;"),
    "mob-code-copy-generation-ignored": ("    return !copy_valid || copy_generation != generation;", "    return !copy_valid;"),
    "mob-decide-ignores-demoted": ("Eligibility::Eligible || demoted) {", "Eligibility::Eligible) {"),
    "mob-decide-ignores-mode": ("    if (mode == Mode::Off || plan.eligibility", "    if (plan.eligibility"),
    "mob-too-many-parameters-on-back": ("    return parameters > MaxParameters ? Route::TooManyParameters : Route::Back;",
                                        "    return Route::Back;"),
    "mob-escape-not-counted": ("        count.fetch_add(1, std::memory_order_release);\n", ""),
    "mob-escape-not-demoted": ("                plans.Demote(start);\n", ""),
    "mob-escape-ownership-kept": ("        owner.Forget();\n        seen = ", "        seen = "),
    "mob-plan-keeps-fifo-methods": ("method != 0x154 && method != 0x155 && method != 0x158", "true"),
    "mob-plans-not-reset-on-generation": ("            plans.clear();\n", ""),
    "mob-forget-keeps-count": ("        owned = 0;\n", ""),
    "mob-clear-touched-drops-owned": ("            if (reg_until[method] == 0 && shadow_until[method] == 0) {\n                touched_mark",
                                      "            if (true) {\n                touched_mark"),
    "mob-dryrun-replay-not-shadow": ("            value = Shadow(method);\n", ""),
    "mob-compare-words-skipped": ("    if (back.words != front.words) {\n        return Difference::Words;\n    }\n", ""),
    "mob-compare-shadow-skipped": ("        if (Tracks(control) && back_shadow(method) != front.Shadow(method)) {", "        if (false) {"),
    "mob-format-wait-not-per-us": ("static_cast<double>(ticks) / ticks_per_us / seconds", "static_cast<double>(ticks) / seconds"),
    "mob-take-leaves-calls": ("    t.calls = take(c.calls);", "    t.calls = c.calls.load();"),
}

if __name__ == "__main__":
    requested = sys.argv[1:]
    codes = []
    for (rel, path), mutations, test, tag in ((MD, MD_MUTATIONS, TEST, "[macro-read-md]"),
                                              (SIM, SIM_MUTATIONS, TEST, "[macro-read-md]"),
                                              (EFFECTS, EFFECTS_MUTATIONS, EFFECTS_TEST, "[macro-effects]"),
                                              (ON_BACK, ON_BACK_MUTATIONS, ON_BACK_TEST, "[macro-on-back]"),
                                              (CEC, CEC_MUTATIONS, CEC_TEST, "[compute-entry-class]")):
        chosen = [name for name in requested if name in mutations]
        if requested and not chosen:
            continue
        codes.append(header_mutants.main(ROOT, path, rel, test, tag, mutations, OUT / path.stem,
                                         "macro-read-md mutants (" + rel + ")", chosen if requested else [],
                                         warnings=["-Wall", "-Wextra"]))
    sys.exit(max(codes) if codes else 2)
