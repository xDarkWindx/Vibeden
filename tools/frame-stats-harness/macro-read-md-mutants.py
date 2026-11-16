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
    "miss-snapshot-after-a-failed-read": ("        if (!env.ReadSafe(address, words)) {\n            return false;\n        }\n        m.Store",
                                           "        const bool read_ok = env.ReadSafe(address, words);\n        (void)read_ok;\n        m.Store"),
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
    "upload-untranslated-noted": ("        if ((address & 3) != 0 || !device) {\n            NoteUnranged(position);\n            return;\n        }\n        tracker.NoteUpload(*device, value, position);",
                                   "        if ((address & 3) != 0 || !device) {\n            return;\n        }\n        tracker.NoteUpload(*device, value, position);"),
    "write-untranslated-noted": ("            if (!device) {\n                NoteUnranged(position);\n                return;\n            }\n            const std::uint64_t from",
                                  "            if (!device) {\n                return;\n            }\n            const std::uint64_t from"),
    "semaphore-not-noted": ("    mechanism.NoteWrite(env, address, bytes, position);\n}\n\n/// The read of", "    (void)env; (void)address; (void)bytes; (void)position; (void)mechanism;\n}\n\n/// The read of"),
    "semaphore-one-word": ("    mechanism.NoteWrite(env, address, bytes, position);\n}\n\n/// The read of", "    mechanism.NoteWrite(env, address, 4, position);\n}\n\n/// The read of"),
    "write-not-noted": ("            tracker.NoteWrite(*device + (from & kPageMask), to - from + 1, position);\n", ""),
    "write-first-page-only": ("page <= last >> kPageBits; ++page) {\n            const auto device = Device(env, page << kPageBits);", "page <= (address >> kPageBits); ++page) {\n            const auto device = Device(env, page << kPageBits);"),
    "write-whole-page": ("tracker.NoteWrite(*device + (from & kPageMask), to - from + 1, position);", "tracker.NoteWrite(*device, 4096, position);"),
    "unranged-not-noted": ("        tracker.NoteUnranged(position);\n        ++totals.unranged;", "        ++totals.unranged;"),
    "host-wait-not-noted": ("        tracker.NoteHostWait();\n", ""),
    "dispatch-not-noted": ("        tracker.NoteDispatch(position);\n    }\n\n    // ---- Reads", "    }\n\n    // ---- Reads"),
    "compute-entry-is-unranged": ("    if (engine == DrawPathStats::EngineClass::Compute) {\n        mechanism.NoteDispatch(position);", "    if (engine == DrawPathStats::EngineClass::Compute) {\n        mechanism.NoteUnranged(position);"),
    "other-engine-is-a-dispatch": ("    } else {\n        mechanism.NoteUnranged(position);\n    }\n}", "    } else {\n        mechanism.NoteDispatch(position);\n    }\n}"),
    "3d-entry-is-unranged": ("    if (engine == DrawPathStats::EngineClass::Maxwell3D) {\n        return;\n    }", "    if (engine == DrawPathStats::EngineClass::Maxwell3D) {\n        mechanism.NoteUnranged(position);\n        return;\n    }"),
    "unknown-engine-ignored": ("    } else {\n        mechanism.NoteUnranged(position);\n    }\n}", "    } else if (engine != DrawPathStats::EngineClass::Unknown) {\n        mechanism.NoteUnranged(position);\n    }\n}"),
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
    "host-wait-ignored": ("        ++host_epoch;\n    }\n\n    /// The first reason", "    }\n\n    /// The first reason"),
    "host-wait-epoch-not-kept": ("cell = {page, position, space, host_epoch, true};", "cell = {page, position, space, 0, true};"),
    "host-wait-after-the-order": ("                if (cell->host_epoch != host_epoch) {\n                    return Reason::Unranged;\n                }\n", ""),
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
    "position-unranged-ge": ("if (last_unranged > oldest) {", "if (last_unranged >= oldest) {"),
    "order-dispatch-before-unranged": ("        if (last_unranged > oldest) {\n            return Reason::Unranged;\n        }\n        if (last_dispatch > oldest) {\n            return Reason::Dispatch;\n        }\n",
                                       "        if (last_dispatch > oldest) {\n            return Reason::Dispatch;\n        }\n        if (last_unranged > oldest) {\n            return Reason::Unranged;\n        }\n"),
    "order-written-before-collision": ("        if (collided) {\n            return Reason::Collision;\n        }\n        if (reported", "        if (collided && !reported) {\n            return Reason::Collision;\n        }\n        if (reported"),
    "order-unranged-before-space": ("                if (cell->space != space) {\n                    return Reason::Generation;\n                }\n", "                if (cell->space != space && last_unranged == 0) {\n                    return Reason::Generation;\n                }\n"),
    "collision-ignored": ("                if (cell.key != key) {\n                    collided = true;", "                if (cell.key != key) {\n                    (void)collided;"),
    "oldest-is-the-last-page": ("snapshot_oldest = (std::min)(snapshot_oldest, cell->position);", "snapshot_oldest = cell->position;"),
    "page-found-by-cell-only": ("return cell.taken && cell.page == page ? &cell : nullptr;", "return cell.taken ? &cell : nullptr;"),
    "snapshot-replacement-uncounted": ("                } else if (cell.page != page) {\n                    ++replaced;", "                } else if (cell.page != page) {"),
}


if __name__ == "__main__":
    requested = sys.argv[1:]
    codes = []
    for (rel, path), mutations in ((MD, MD_MUTATIONS), (SIM, SIM_MUTATIONS)):
        chosen = [name for name in requested if name in mutations]
        if requested and not chosen:
            continue
        codes.append(header_mutants.main(ROOT, path, rel, TEST, "[macro-read-md]", mutations, OUT / path.stem,
                                         "macro-read-md mutants (" + rel + ")", chosen if requested else [],
                                         warnings=["-Wall", "-Wextra"]))
    sys.exit(max(codes) if codes else 2)
