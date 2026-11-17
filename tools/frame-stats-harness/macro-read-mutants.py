# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/draw-path-plan.md 14.1 (MD-0, video_core/macro_read_sim.h).

Mutates a COPY of the header (the copy precedes src/ on the include path; the source is never touched), builds
src/tests/video_core/macro_read_sim.cpp against it and runs every [macro-read-sim] case alone through the shared Catch2
executor via tools/common/header_mutants.py. Only a normal CHECK/REQUIRE failure kills a mutant; anything else is exit 2."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("MACRO_READ_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "macro-read-mutants"))
HEADER = ROOT / "src/video_core/macro_read_sim.h"
TEST = ROOT / "src/tests/video_core/macro_read_sim.cpp"

UNRANGED_DISPATCH = ("        if (!stale && last_unranged > oldest) {\n            return Reason::Unranged;\n        }\n"
                     "        if (last_dispatch > oldest) {\n            return Reason::Dispatch;\n        }\n")
SWAPPED = ("        if (last_dispatch > oldest) {\n            return Reason::Dispatch;\n        }\n"
           "        if (!stale && last_unranged > oldest) {\n            return Reason::Unranged;\n        }\n")

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    # Reason order.
    "order-dispatch-before-unranged": (UNRANGED_DISPATCH, SWAPPED),
    "order-written-before-collision": ("        if (collided) {\n            return Reason::Collision;", "        if (collided && !reported) {\n            return Reason::Collision;"),
    "order-unaligned-before-unranged": ("        if (!stale && last_unranged > oldest) {\n            return Reason::Unranged;\n        }\n",
                                        "        if ((segments[0].address & 3) != 0) {\n            return Reason::Collision;\n        }\n        if (!stale && last_unranged > oldest) {\n            return Reason::Unranged;\n        }\n"),
    "unaligned-not-unknown": ("            if ((segment.address & 3) != 0) {", "            if (false) {"),
    # Re-snapshot.
    "no-resnapshot-on-a-miss": ("        } else if (word_count != 0) {\n            tracker.Snapshot(segment, position, 0);\n        }",
                                "        }"),
    "resnapshot-on-a-hit": ("        if (reason == Reason::Hit) {\n            ++totals.hit_by[since];",
                            "        if (reason == Reason::Hit) {\n            tracker.Snapshot(segment, position, 0);\n            ++totals.hit_by[since];"),
    "resnapshot-on-forwardable": ("        } else if (reason == Reason::Forwardable) {\n            ++totals.forwardable_by[since];",
                                  "        } else if (reason == Reason::Forwardable) {\n            tracker.Snapshot(segment, position, 0);\n            ++totals.forwardable_by[since];"),
    "snapshot-kept-when-the-page-has-one": ("                cell = {page, position, space, host_epoch, true};",
                                            "                if (!cell.taken || cell.page != page) {\n                    cell = {page, position, space, host_epoch, true};\n                }"),
    "snapshot-replacement-uncounted": ("                } else if (cell.page != page) {\n                    ++replaced;",
                                       "                } else if (cell.page != page) {"),
    "snapshot-replacement-grows-pages": ("                } else if (cell.page != page) {\n                    ++replaced;",
                                         "                } else if (cell.page != page) {\n                    ++used;\n                    ++replaced;"),
    "snapshot-only-first-page": ("            for (std::uint64_t page = segment.address >> 12; page <= last_page; ++page) {\n                PageCell& cell", "            for (std::uint64_t page = segment.address >> 12; page <= (segment.address >> 12) + (last_page & 0); ++page) {\n                PageCell& cell"),
    "page-found-by-cell-only": ("return cell.taken && cell.page == page ? &cell : nullptr;", "return cell.taken ? &cell : nullptr;"),
    # Forwardable and written.
    "forwardable-with-one-word-uncovered": ("        if (reported || (uploaded != 0 && uploaded != total)) {\n            return Reason::Written;\n        }\n"
                                            "        return uploaded == total ? Reason::Forwardable : Reason::Hit;",
                                            "        if (reported) {\n            return Reason::Written;\n        }\n"
                                            "        return uploaded != 0 ? Reason::Forwardable : Reason::Hit;"),
    "report-is-forwardable": ("                reported = true;\n", "                ++uploaded;\n"),
    "report-covers-one-word": ("key <= (address + bytes - 1) >> 2", "key <= (address + (bytes & 0)) >> 2"),
    # Collision.
    "collision-ignored": ("                collided = true;", "                (void)collided;"),
    "collision-for-older-cells": ("            if (cell.kind == WriteKind::None || cell.position <= snapshot) {",
                                  "            if (cell.kind == WriteKind::None || (cell.position <= snapshot && false)) {"),
    # Draw and deferred.
    "draw-deferred-swapped": ("(last_draw > oldest ? 2 : 0) + (last_deferred > oldest ? 1 : 0)",
                              "(last_draw > oldest ? 1 : 0) + (last_deferred > oldest ? 2 : 0)"),
    "forwardable-counted-with-the-hits": ("            ++totals.forwardable_by[since];", "            ++totals.hit_by[since];"),
    # Positions: strictly greater.
    "position-unranged-ge": ("if (!stale && last_unranged > oldest) {", "if (!stale && last_unranged >= oldest) {"),
    "position-dispatch-ge": ("if (last_dispatch > oldest) {", "if (last_dispatch >= oldest) {"),
    "position-cell-lt": ("cell.position <= snapshot", "cell.position < snapshot"),
    "position-draw-ge": ("(last_draw > oldest ? 2 : 0)", "(last_draw >= oldest ? 2 : 0)"),
    "position-deferred-ge": ("(last_deferred > oldest ? 1 : 0)", "(last_deferred >= oldest ? 1 : 0)"),
    "oldest-is-the-last-page": ("snapshot_oldest = (std::min)(snapshot_oldest, cell->position);", "snapshot_oldest = cell->position;"),
    # The oldest snapshot of the read, computed inline: the word loop is in ClassifyWrites, where `oldest` is not in scope.
    "word-uses-the-oldest-snapshot": ("const std::uint64_t snapshot = Find((key << 2) >> 12)->position;",
                                      "const std::uint64_t snapshot = [&] { std::uint64_t o = ~std::uint64_t{0}; for (const Segment& s : segments) "
                                      "{ for (std::uint64_t p = s.address >> 12; s.words != 0 && p <= (s.address + s.words * 4 - 1) >> 12; ++p) "
                                      "{ o = (std::min)(o, Find(p)->position); } } return o; }();"),
    # Window, reset and the line.
    "take-keeps-the-counts": ("        return std::exchange(totals, Totals{});", "        return totals;"),
    "pages-gauge-missing": ("        totals.pages = tracker.Used();\n", ""),
    "reset-keeps-pages": ("        std::fill(pages.begin(), pages.end(), PageCell{});\n", ""),
    "reset-keeps-the-last-events": ("        last_dispatch = last_unranged = 0;\n", "        last_dispatch = 0;\n"),
    "line-not-per-second": ("Fixed(Detail::PerSecond(value, seconds), 0)", "Fixed(Detail::PerSecond(value, seconds * 0.0 + 1.0), 0)"),
    "line-words-each-inverted": ("Detail::Ratio(t.words, t.reads)", "Detail::Ratio(t.reads, t.words)"),
    "publish-forgets-reports": ("    Add(counters.reports, t.reports);\n", ""),
    # The what-if of relaxed rules (statistics only): Tracker::ClassifyRelaxed and FirstBlocker.
    "whatif-relaxed-oldest-is-the-last-page": ("result.oldest = (std::min)(result.oldest, cell->position);", "result.oldest = cell->position;"),
    "whatif-relaxed-always-complete": ("Relaxed result{false, ~std::uint64_t{0}, Reason::Hit};", "Relaxed result{true, ~std::uint64_t{0}, Reason::Hit};"),
    "whatif-relaxed-ignores-space": ("                if (cell == nullptr || cell->space != space) {\n                    return result;",
                                     "                if (cell == nullptr || (cell->space != space && false)) {\n                    return result;"),
    "whatif-blocker-collision-not-written": ("if (relaxed.reason == Reason::Collision || relaxed.reason == Reason::Written) {",
                                            "if (relaxed.reason == Reason::Written) {"),
    "whatif-blocker-unranged-ge": ("if (notes.unranged_other > relaxed.oldest) {", "if (notes.unranged_other >= relaxed.oldest) {"),
    "whatif-blocker-upload-ignored": ("    if (notes.upload > relaxed.oldest) {\n        return Blocker::Upload;", "    if (false) {\n        return Blocker::Upload;"),
    "whatif-blocker-launch-ge": ("if (notes.launch > relaxed.oldest) {", "if (notes.launch >= relaxed.oldest) {"),
    "whatif-blocker-consumed-strict": ("return notes.launch > consumed ? Blocker::LaunchQueued", "return notes.launch >= consumed ? Blocker::LaunchQueued"),
    "whatif-blocker-queued-ran-swapped": ("? Blocker::LaunchQueued : Blocker::LaunchRan;", "? Blocker::LaunchRan : Blocker::LaunchQueued;"),
    "whatif-blocker-upload-before-unranged": ("    if (notes.unranged_other > relaxed.oldest) {\n        return Blocker::UnrangedOther;\n    }\n    if (notes.upload > relaxed.oldest) {\n        return Blocker::Upload;\n    }\n",
                                              "    if (notes.upload > relaxed.oldest) {\n        return Blocker::Upload;\n    }\n    if (notes.unranged_other > relaxed.oldest) {\n        return Blocker::UnrangedOther;\n    }\n"),
    "whatif-blocker-written-dropped": ("    if (relaxed.reason == Reason::Collision || relaxed.reason == Reason::Written) {\n        return Blocker::Written;\n    }\n",
                                    ""),
}

# The Tracker's statistics of the miss reason Unranged (docs/draw-path-plan.md 14.3), checked by its own case here.
MUTATIONS.update({
    "cause-complete-ignores-the-space": ("if (cell == nullptr || cell->space != space) {\n                    result.complete = false;",
                                         "if (cell == nullptr || (cell->space != space && cell->taken && !cell->taken)) {\n                    result.complete = false;"),
    "cause-reset-keeps-the-sources": ("        last_unranged_source = last_host_source = Source::Untagged;\n", ""),
    "cause-host-wins-only-alone": ("result.source = host ? last_host_source : unranged ? last_unranged_source : Source::Untagged;",
                                   "result.source = host && !unranged ? last_host_source : unranged ? last_unranged_source : Source::Untagged;"),
    "ceiling-stale-ignores-the-dispatch": ("        if (last_dispatch > oldest) {\n            return Reason::Dispatch;",
                                           "        if (!stale && last_dispatch > oldest) {\n            return Reason::Dispatch;"),
})


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/macro_read_sim.h", TEST, "[macro-read-sim]", MUTATIONS,
                                 OUT, "macro-read mutants", sys.argv[1:]))
