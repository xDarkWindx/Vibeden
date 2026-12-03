# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/critical-path-study.md 10.140 (U1 to U4, with 10.151 and 10.153) and 10.145 (UB1): video_core/page_ledger.h, the one
owner of the session's per-page structures, its pending position, its live image bits and its uniform keep owner, the
begin of it in video_core/session_lifecycle.h's Reset, and the serial maximum of video_core/render_pages.h the pending
position uses. Mutates a COPY of the header and runs the [page-ledger] cases of src/tests/video_core/page_ledger.cpp alone through tools/common/header_mutants.py; only
an assertion kills."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("PAGE_LEDGER_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "page-ledger-mutants"))
HEADER = ROOT / "src/video_core/page_ledger.h"
LIFECYCLE_HEADER = ROOT / "src/video_core/session_lifecycle.h"
TEST = ROOT / "src/tests/video_core/page_ledger.cpp"

MUTATIONS = {
    # The accessor of today's loose instance (a function static), not the ledger's part.
    "written-loose-instance": ("    return session_page_ledger.GpuWritten();\n",
                               "    static GpuWrittenPages pages;\n    return pages;\n"),
    "reach-loose-instance": ("    return session_page_ledger.GpuReach();\n",
                             "    static GpuWrittenPages pages;\n    return pages;\n"),
    "quiet-published-loose": ("        session_quiet_pages.store(quiet, std::memory_order_release);",
                              "        session_quiet_pages.store(new QuietPages(), std::memory_order_release);"),
    "owner-published-loose": ("session_owner_quiet_pages[i].store(quiet_owners[i], std::memory_order_release);",
                              "session_owner_quiet_pages[i].store(new QuietPages(), std::memory_order_release);"),
    "begin-keeps-written": ("        gpu_written.Clear();\n", ""),
    "begin-keeps-reach": ("        gpu_reach.Clear();\n", ""),
    "begin-keeps-mirror": ("            clear_mirror(*mirror);\n            mirror_fresh = true;",
                           "            mirror_fresh = true;"),
    "begin-keeps-marks": ("        delete marks;\n        marks = nullptr;\n", ""),
    "begin-keeps-quiet": ("            ClearQuiet();\n            quiet_fresh = true;", "            quiet_fresh = true;"),
    "clear-quiet-skips-owners": ("            owner->Clear();\n", "            (void)owner;\n"),
    "publish-never-clears": ("        } else if (!quiet_fresh) {\n            ClearQuiet();",
                             "        } else if (!quiet_fresh) {\n            (void)0;"),
    "attach-always-clears": ("        } else if (!mirror_fresh) {", "        } else if (true) {"),
    # U2: the pending position.
    "pending-inclusive": ("if (position > played && position > newest) {", "if (position >= played && position > newest) {"),
    "pending-raise-first-page-only": (
        "            for (std::size_t page = first; page <= last; ++page) {\n                std::atomic<std::uint8_t>& kind",
        "            for (std::size_t page = first; page <= last && page == first; ++page) {\n                std::atomic<std::uint8_t>& kind"),
    "pending-read-first-page-only": (
        "            for (std::size_t page = first; page <= last; ++page) {\n                if (kinds != PendingKind::All &&",
        "            for (std::size_t page = first; page <= last && page == first; ++page) {\n                if (kinds != PendingKind::All &&"),
    "chunk-run-first-only": ("            page = run_end + 1;\n", "            page = last + 1;\n"),
    "pending-oldest-of-range": ("if (position > played && position > newest) {", "if (position > played && (newest == 0 || position < newest)) {"),
    "begin-keeps-pending": ("        delete pending;\n        pending = nullptr;\n", ""),
    "create-keeps-pending": ("        delete pending;\n        delete live_images;\n        delete active_reports;\n        delete registrations;\n"
                             "        registrations = nullptr;\n        marks = new RenderPages::Marks();\n        pending = new PendingPositions();",
                             "        delete live_images;\n        delete active_reports;\n        delete registrations;\n"
                             "        registrations = nullptr;\n        marks = new RenderPages::Marks();\n"
                             "        if (pending == nullptr) {\n            pending = new PendingPositions();\n        }"),
    "pending-chunk-per-write": ("        if (chunk != nullptr) {\n            return chunk;\n        }\n        Chunk* const fresh",
                                "        if (chunk != nullptr && false) {\n            return chunk;\n        }\n        Chunk* const fresh"),
    # 10.163 U4: the sticky kind. Not set, read as "any kind", the fetch_or skipped for a page that has another kind
    # already, the retire raising no Image kind, the type alone never found.
    "kind-not-set": ("                    kind.fetch_or(kinds, std::memory_order_relaxed);\n", "                    (void)0;\n"),
    "kind-filter-ignored": ("                if (kinds != PendingKind::All &&\n", "                if (false &&\n"),
    "kind-skip-when-any": ("                if ((kind.load(std::memory_order_relaxed) & kinds) != kinds) {",
                           "                if (kind.load(std::memory_order_relaxed) == 0) {"),
    "retire-kind-pool": ("                      position, PendingKind::Image);", "                      position, PendingKind::Pool);"),
    "has-kind-never": ("                found = (chunk->kinds[page % kChunkPages].load(std::memory_order_relaxed) & kinds) != 0;",
                       "                found = (void(kinds), false);"),
    # U3: the live image and the decision "this page is left with no image".
    "live-clear-under-neighbour": (
        "    for (const Range& range : staying) {\n        if (range.size != 0) {\n            scratch.push_back(PagesTouched(range));",
        "    for (const Range& range : staying) {\n        if (range.size != 0) {\n            scratch.push_back(PageRun{"
        "(range.address + 0xfff) >> RenderPages::kPageBits, ((range.address + range.size) >> RenderPages::kPageBits) - 1});"),
    "live-sparse-contiguous-only": (
        "    for (const Range& segment : segments) {\n        visit(segment);\n    }\n",
        "    visit(Range{segments.empty() ? contiguous.address : segments.front().address, contiguous.size});\n"),
    "live-clear-before-set-on-swap": (
        "    for (const Range& range : incoming) {\n        sink.Set(range);\n    }\n"
        "    ForEachUncoveredRun(leaving, staying, incoming, scratch, [&](const PageRun& run) {\n"
        "        sink.Raise(run, position);\n        sink.Clear(run);\n    });\n",
        "    ForEachUncoveredRun(leaving, staying, incoming, scratch, [&](const PageRun& run) {\n"
        "        sink.Raise(run, position);\n        sink.Clear(run);\n    });\n"
        "    for (const Range& range : incoming) {\n        sink.Set(range);\n    }\n"),
    "live-clear-before-raise": ("        sink.Raise(run, position);\n        sink.Clear(run);\n",
                                "        sink.Clear(run);\n        sink.Raise(run, position);\n"),
    "begin-keeps-live": ("        delete live_images;\n        live_images = nullptr;\n", ""),
    "create-keeps-live": (
        "        delete live_images;\n        delete active_reports;\n        delete registrations;\n        registrations = nullptr;\n"
        "        marks = new RenderPages::Marks();\n        pending = new PendingPositions();\n        live_images = new LiveImagePages();",
        "        delete active_reports;\n        delete registrations;\n        registrations = nullptr;\n"
        "        marks = new RenderPages::Marks();\n        pending = new PendingPositions();\n"
        "        if (live_images == nullptr) {\n            live_images = new LiveImagePages();\n        }"),
    # U4: the active report owner kept across a second hand-out (a page of the last one reads active).
    "create-keeps-active": (
        "        delete active_reports;\n        delete registrations;\n        registrations = nullptr;\n"
        "        marks = new RenderPages::Marks();\n        pending = new PendingPositions();\n        live_images = new LiveImagePages();\n"
        "        active_reports = new ActiveReportPages();",
        "        delete registrations;\n        registrations = nullptr;\n"
        "        marks = new RenderPages::Marks();\n        pending = new PendingPositions();\n        live_images = new LiveImagePages();\n"
        "        if (active_reports == nullptr) {\n            active_reports = new ActiveReportPages();\n        }"),
    # U3 (10.151): the retire position. 10.142 U3-B1: without the + 1, a page leaves at the last packet published while
    # the back may be building the next one, which can re-create the image and read the memory.
    "retire-position-no-plus-one": ("        return source != nullptr ? source->load(std::memory_order_seq_cst) + 1 : 0;",
                                    "        return source != nullptr ? source->load(std::memory_order_seq_cst) : 0;"),
    "retire-source-kept-at-begin": ("        retire_source.store(nullptr, std::memory_order_release); // the last session's channel is gone\n",
                                    ""),
    # U3 (10.151): the texture cache's calls. A page going off with no position raised; a sparse image leaving by the
    # GPU mapping now (ForEachSparseSegment) instead of its recorded segments; JoinImages' new image not held; the
    # leaving image counted as its own staying view.
    "leave-without-position": (
        "    LedgerWriter sink{*live, *pending, [&ledger] { return ledger.RetirePosition(); }, ledger.RetireEpochCounter()};\n"
        "    Retire(sink, scratch.leaving,",
        "    LedgerWriter sink{*live, *pending, [] { return std::uint64_t{0}; }, ledger.RetireEpochCounter()};\n"
        "    Retire(sink, scratch.leaving,"),
    "leave-sparse-by-mapping-now": ("        if (registered) {\n            cache.ForEachRecordedSegment(id, keep);",
                                    "        if (registered && false) {\n            cache.ForEachRecordedSegment(id, keep);"),
    "leave-drops-incoming": (
        "    Retire(sink, scratch.leaving, scratch.staying, incoming, scratch.runs);",
        "    Retire(sink, scratch.leaving, scratch.staying, incoming.first(0), scratch.runs);"),
    "leave-own-view-stays": ("            if (owner != id) {\n                scratch.staying.push_back(view);",
                             "            if (owner != id || true) {\n                scratch.staying.push_back(view);"),
    # 10.163 ([D] of U3): JoinImages' leftover preliminary pages of a remapped sparse image kept live, or dropped under
    # a view that still holds them.
    "leftover-kept-live": ("    Retire(sink, preliminary, scratch.staying, {}, scratch.runs);",
                           "    (void)sink;"),
    "leftover-ignores-views": ("        cache.ForEachViewInBuckets(range, [&scratch](const Range& view, const auto&) { scratch.staying.push_back(view); });",
                               "        cache.ForEachViewInBuckets(range, [](const Range&, const auto&) {});"),
    # UB1 (10.145): the owner "uniform keep" and its page index. A page with a live keep answering "no keep":
    "keep-add-sets-no-bit": ("            bits[page / 64] |= std::uint64_t{1} << (page % 64);\n            range = SlotRange",
                             "            range = SlotRange"),
    "keep-remove-frees-shared-page": (
        "            if (std::all_of(members.begin(), members.end(), [](std::uint64_t word) { return word == 0; })) {",
        "            if (true) {"),
    "keep-replace-keeps-old-page": ("        Remove(slot);\n        if (size == 0) {", "        if (size == 0) {"),
    "keep-lost-answers-none": ("        out = SlotMask{};\n        if (lost) {", "        out = SlotMask{};\n        if (false) {"),
    "keep-lost-may-not-hold": ("        if (lost) {\n            return true;\n        }\n        bool any = false;",
                               "        bool any = false;"),
    "keep-full-table-not-lost": ("                lost = true; // the table is full", "                (void)0; // the table is full"),
    "keep-past-space-indexed": ("            lost = true; // past the space", "            (void)0; // past the space"),
    "keep-erase-no-shift": ("            if (((next - home) & kMask) >= ((next - hole) & kMask)) {", "            if (((next - home) & kMask) > kMask) {"),
    "keep-begin-keeps": ("            uniform_keeps->Clear();\n            uniform_keeps_fresh = true;",
                         "            uniform_keeps_fresh = true;"),
    "keep-attach-never-clears": ("        } else if (!uniform_keeps_fresh) {\n            uniform_keeps->Clear();",
                                 "        } else if (!uniform_keeps_fresh) {\n            (void)0;"),
    # The index finding the wrong keep:
    "keep-index-neighbour-page": ("                const std::size_t table_index = Find(page);\n                if (table_index == kNotFound) {\n"
                                  "                    broken = true;",
                                  "                const std::size_t table_index = Find(page + 1);\n                if (table_index == kNotFound) {\n"
                                  "                    broken = true;"),
    "keep-index-first-word-only": ("                for (std::size_t i = 0; i < kMaskWords; ++i) {\n                    out[i] |=",
                                   "                for (std::size_t i = 0; i < 1; ++i) {\n                    out[i] |="),
    "keep-clear-keeps-bits": ("            range.live = false;\n            for (std::uint64_t page = range.first; page <= range.last; ++page) {\n"
                              "                bits[page / 64] &=",
                              "            range.live = false;\n            for (std::uint64_t page = range.first; page < range.first; ++page) {\n"
                              "                bits[page / 64] &="),
    "keep-clear-keeps-table": ("        if (++generation == 0) {", "        if (generation == 0) {"),
    # UB1: the decision of uniform_keep_index=page. The index ending the wrong keep:
    "keep-page-unfiltered": ("    const SlotMask by_index = FilterSlots(candidates, slot_count, overlaps);",
                             "    const SlotMask by_index = candidates;"),
    "keep-page-neighbour-slot": ("            if (slot < slot_count && overlaps(slot)) {\n                ended[word]",
                                 "            if (slot < slot_count && overlaps(slot + 1)) {\n                ended[word]"),
    "keep-page-doubt-trusted": ("    if (decision.answer == UniformKeepPages::Answer::Doubt) {", "    if (false) {"),
    # UB1: verify. Not comparing, and deciding by the index instead of the sweep:
    "keep-verify-no-compare": ("        decision.disagree = by_index != decision.ended;", "        decision.disagree = false;"),
    "keep-verify-decides-by-index": ("    if (mode == Mode::Verify) {\n        decision.ended = SweepSlots(slot_count, overlaps);",
                                     "    if (mode == Mode::Verify) {\n        decision.ended = by_index;"),
    # U4 (10.153): render_marks. The guard waiting for a packet nobody posted (no min), ignoring a report played and not
    # landed, reading the position before the live image:
    "stream-wait-no-min": ("        const std::uint64_t up_to = (std::min)(in.position, in.posted);",
                           "        const std::uint64_t up_to = in.position;"),
    "stream-no-active-report": ("    if (in.live_image || in.shader || in.active_report) {\n        return {Wait::All, in.posted};",
                                "    if (in.live_image || in.shader) {\n        return {Wait::All, in.posted};"),
    "stream-position-inclusive": ("    if (in.position > in.played) {\n        const std::uint64_t up_to",
                                  "    if (in.position >= in.played && in.position != 0) {\n        const std::uint64_t up_to"),
    "read-position-before-live": (
        "    ledger_read.live_image = live.Any(address, size);\n    if (ledger_read.live_image) {\n        return ledger_read; // everything posted is waited for: the position adds nothing\n    }\n    ledger_read.position = pending.PendingUpTo(address, size, played);",
        "    ledger_read.position = pending.PendingUpTo(address, size, played);\n    ledger_read.live_image = live.Any(address, size);\n    if (ledger_read.live_image) {\n        ledger_read.position = 0;\n        return ledger_read;\n    }"),
    # The retire epoch (the key of the back's render target memo): never moved, or moved per run instead of per retire.
    "epoch-never-moved": ("                retire_epoch->fetch_add(1, std::memory_order_seq_cst);\n", "                (void)0;\n"),
    "epoch-moved-per-run": ("            position_sampled = true;\n", ""),
    "leave-without-epoch": (
        "    LedgerWriter sink{*live, *pending, [&ledger] { return ledger.RetirePosition(); }, ledger.RetireEpochCounter()};\n"
        "    Retire(sink, scratch.leaving,",
        "    LedgerWriter sink{*live, *pending, [&ledger] { return ledger.RetirePosition(); }};\n"
        "    Retire(sink, scratch.leaving,"),
    "epoch-after-position": (
        "        if (!position_sampled) {\n            if (retire_epoch != nullptr) {\n"
        "                // A post that still saw the old epoch published its predecessor before this sample.\n"
        "                retire_epoch->fetch_add(1, std::memory_order_seq_cst);\n"
        "                epoch_open = true;\n            }\n            position = read_position();",
        "        if (!position_sampled) {\n            position = read_position();\n            if (retire_epoch != nullptr) {\n"
        "                retire_epoch->fetch_add(1, std::memory_order_seq_cst);\n                epoch_open = true;\n            }"),
    "retire-no-scope-finish": ("            sink.Finish();", "            (void)sink;"),
    "retire-finishes-before-clear": ("        sink.Raise(run);\n        sink.Clear(run);",
                                    "        sink.Raise(run);\n        if constexpr (requires { sink.Finish(); }) { sink.Finish(); }\n        sink.Clear(run);"),
    "memo-confirms-odd-epoch": ("    if (!PageLedger::RetireEpochSettled(epoch)) {", "    if (false) {"),
    "memo-ignores-epoch-after-scan": ("                        read_epoch() == epoch;",
                                     "                        (void(read_epoch), true);"),
    "memo-only-requires-any-live-page": ("                            return live.All(range.address, range.size);",
                                         "                            return live.Any(range.address, range.size);"),
    # The active report owner (U4-B2): a landing that frees nothing, a page read as its first word's only.
    "active-remove-noop": ("            count.fetch_sub(1, std::memory_order_release);", "            (void)count;"),
    "active-first-page-only": ("        const std::uint64_t pages = (std::min)(last - first, std::uint64_t{kBuckets - 1}) + 1;",
                               "        const std::uint64_t pages = (void(last), 1);"),
    # 10.163 U4-B3: the owner as a bit per page instead of a count (the first report to finish frees the second), and a
    # report across a page counted on its first page only.
    "active-count-as-bit": ("            count.fetch_add(1, std::memory_order_release);", "            count.store(1, std::memory_order_release);"),
    "active-add-first-page-only": ("    void Add(std::uint64_t address, std::uint64_t bytes) {\n        ForEachBucket(address, bytes,",
                                   "    void Add(std::uint64_t address, std::uint64_t bytes) {\n        ForEachBucket(address, (void(bytes), 1),"),
    "begin-keeps-active": ("        delete active_reports;\n        active_reports = nullptr;\n", ""),
    # verify: the registration shadow not written, written outside a posted packet, read inclusively; the report check
    # off by one; a disagreement never said; a limited wait counted as played; a shadow that outlives the marks.
    "shadow-not-recorded": ("        if (registrations != nullptr && packet != 0) {", "        if (false && registrations != nullptr && packet != 0) {"),
    "shadow-outside-packet": ("        if (registrations != nullptr && packet != 0) {", "        if (registrations != nullptr) {"),
    "shadow-inclusive": ("    const std::uint64_t registered = registrations.PendingUpTo(address, size, ledger.up_to);",
                         "    const std::uint64_t registered = registrations.PendingUpTo(address, size, ledger.up_to - 1);"),
    "report-covered-off-by-one": ("    return packet == 0 || pending.PendingUpTo(address, bytes, packet - 1) != 0;",
                                  "    return packet == 0 || pending.PendingUpTo(address, bytes, packet) != 0;"),
    "compare-never-disagree": ("            } else {\n                c.disagree = true;\n            }", "            }"),
    "compare-limited-as-played": ("        c.reason = Freed::Limited;", "        c.reason = Freed::Played;"),
    "compare-target-not-stricter": ("            if (sticky_target && !in.live_image && !in.shader && !in.active_report) {",
                                    "            if (false && sticky_target) {"),
    "create-keeps-shadow": ("        delete registrations;\n        registrations = nullptr;\n        marks = new RenderPages::Marks();",
                            "        marks = new RenderPages::Marks();"),
    # 10.163 U4: the consumers' questions by kind, and verify's comparison of them. An image without the live bit or
    # without a copy's surface, a render target without the copy's, a pool asked of every kind, the report qualifier of
    # another kind, a disagreement never said or never an alarm.
    "ledger-image-no-live": ("    return live.Any(address, size) ||\n           pending.PendingUpTo(address, size, played, PendingKind::Image | PendingKind::Blit) != 0;",
                             "    return (void(live), false) ||\n           pending.PendingUpTo(address, size, played, PendingKind::Image | PendingKind::Blit) != 0;"),
    "ledger-image-no-blit": ("pending.PendingUpTo(address, size, played, PendingKind::Image | PendingKind::Blit) != 0;",
                             "pending.PendingUpTo(address, size, played, PendingKind::Image) != 0;"),
    "ledger-target-no-blit": ("    return pending.PendingUpTo(address, size, played, PendingKind::RenderTarget | PendingKind::Blit) != 0;",
                              "    return pending.PendingUpTo(address, size, played, PendingKind::RenderTarget) != 0;"),
    "ledger-pool-any-kind": ("    return pending.PendingUpTo(address, size, played, PendingKind::Pool) != 0;",
                             "    return pending.PendingUpTo(address, size, played) != 0;"),
    "ledger-report-page-other-kind": ("    return pending.HasKind(address, size, PendingKind::Report);",
                                      "    return pending.HasKind(address, size, PendingKind::Pool);"),
    "consumer-never-disagree": ("    return {sticky_free && !ledger_free, !sticky_free && ledger_free};",
                                "    return {false, !sticky_free && ledger_free};"),
    "consumer-disagree-no-alarm": ("        return disagree + shadow_read_ahead + uncovered + consumers != 0;",
                                   "        return disagree + shadow_read_ahead + uncovered + (void(consumers), 0) != 0;"),
}

# U2: the serial maximum and its window (render_pages.h), killed by the [page-ledger] cases of the pending position.
SERIAL_HEADER = ROOT / "src/video_core/render_pages.h"
SERIAL_MUTATIONS = {
    "serial-lowers": ("    while (SerialDistance(seen, packet) > kSerialWindow) {", "    while (seen != value) {"),
    "serial-u32-plain": ("    while (SerialDistance(seen, packet) > kSerialWindow) {", "    while (seen < value) {"),
    "serial-window-half-space": ("inline constexpr std::uint32_t kSerialWindow = std::uint32_t{1} << 16;",
                                 "inline constexpr std::uint32_t kSerialWindow = (std::uint32_t{1} << 31) - 1;"),
    "serial-zero-is-a-packet": ("    return stored != 0 && distance <= kSerialWindow ? distance : kSerialWindow + 1;",
                                "    return distance <= kSerialWindow ? distance : kSerialWindow + 1;"),
    "serial-value-zero": ("    return value != 0 ? value : 1;", "    return value;"),
}

LIFECYCLE_MUTATIONS = {
    "reset-begins-no-ledger": ("                begin(*ledger);\n", "                (void)ledger;\n"),
}

if __name__ == "__main__":
    names = sys.argv[1:]
    lifecycle_names = [name for name in names if name in LIFECYCLE_MUTATIONS]
    serial_names = [name for name in names if name in SERIAL_MUTATIONS]
    header_names = [name for name in names if name not in LIFECYCLE_MUTATIONS and name not in SERIAL_MUTATIONS]
    status = 0
    if not names or header_names:
        status = header_mutants.main(ROOT, HEADER, "video_core/page_ledger.h", TEST, "[page-ledger]", MUTATIONS, OUT,
                                     "page-ledger mutants", header_names)
    if status == 0 and (not names or lifecycle_names):
        status = header_mutants.main(ROOT, LIFECYCLE_HEADER, "video_core/session_lifecycle.h", TEST, "[page-ledger]",
                                     LIFECYCLE_MUTATIONS, OUT.parent / (OUT.name + "-lifecycle"),
                                     "page-ledger lifecycle mutants", lifecycle_names)
    if status == 0 and (not names or serial_names):
        status = header_mutants.main(ROOT, SERIAL_HEADER, "video_core/render_pages.h", TEST, "[page-ledger]",
                                     SERIAL_MUTATIONS, OUT.parent / (OUT.name + "-serial"), "page-ledger serial mutants",
                                     serial_names)
    sys.exit(status)
