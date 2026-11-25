# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for the render_catch_ups experiment (docs/draw-path-plan.md 32.204): the two decisions, the action,
counters and line of src/video_core/render_catch_ups.h. Mutates a COPY of the header, builds
src/tests/video_core/render_catch_ups.cpp against it and runs every [render-catch-ups] case alone through the shared
Catch2 executor (tools/common/header_mutants.py). Only a normal CHECK/REQUIRE failure kills a mutant."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("RENDER_CATCH_UPS_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "render-catch-ups-mutants"))
HEADER = ROOT / "src/video_core/render_catch_ups.h"
TEST = ROOT / "src/tests/video_core/render_catch_ups.cpp"

FENCE = "    if (in.is_fence ? in.fences_delayed : in.ordering_accurate) {"
# Each pattern must occur exactly once in the header.
MUTATIONS = {
    "release-halt-ignored": ("    if (in.fatal_halt) {\n        return Release::Halted;",
                             "    if (false) {\n        return Release::Halted;"),
    "release-any-counter": ("    if (!in.payload) {", "    if (false && !in.payload) {"),
    "release-no-address": ("    if (!in.address) {", "    if (false && !in.address) {"),
    "release-landing-ignored": ("    if (in.landing_fenced) {", "    if (false && in.landing_fenced) {"),
    "release-landing-fence-only": ("    if (in.landing_fenced) {", "    if (in.landing_fenced && in.is_fence) {"),
    "release-delayed-ignored": (FENCE, "    if (in.is_fence ? false : in.ordering_accurate) {"),
    "release-ordering-ignored": (FENCE, "    if (in.is_fence ? in.fences_delayed : false) {"),
    "release-ordering-on-fence": (FENCE, "    if (in.is_fence ? in.fences_delayed || in.ordering_accurate : in.ordering_accurate) {"),
    "release-delayed-on-early": (FENCE, "    if (in.is_fence ? in.fences_delayed : in.ordering_accurate || in.fences_delayed) {"),
    "release-posted-ignored": ("    if (in.posted_report) {\n        return Release::PostedReport;",
                               "    if (false) {\n        return Release::PostedReport;"),
    "release-foreign-ignored": ("    if (foreign_report()) {", "    if (false && foreign_report()) {"),
    "release-foreign-first": ("    if (in.fatal_halt) {\n        return Release::Halted;",
                              "    if (foreign_report()) {\n        return Release::ForeignReport;\n    }\n    if (in.fatal_halt) {\n        return Release::Halted;"),
    "flush-halt-ignored": ("    if (in.fatal_halt) {\n        return Flush::Halted;",
                           "    if (false) {\n        return Flush::Halted;"),
    "flush-empty-ignored": ("    if (in.empty) {", "    if (false && in.empty) {"),
    "flush-lists-ignored": ("    if (!in.lists_fed) {", "    if (false && !in.lists_fed) {"),
    "flush-targets-ignored": ("    if (!in.targets_marked) {", "    if (false && !in.targets_marked) {"),
    "flush-uncertain-ignored": ("    if (in.marking_uncertain) {", "    if (false && in.marking_uncertain) {"),
    "flush-posted-ignored": ("    if (in.posted_report) {\n        return Flush::PostedReport;",
                             "    if (false) {\n        return Flush::PostedReport;"),
    "flush-image-ignored": ("    if (in.image) {", "    if (false && in.image) {"),
    "flush-target-ignored": ("    if (in.render_target) {", "    if (false && in.render_target) {"),
    "flush-gpu-written-ignored": ("    if (in.gpu_written) {", "    if (false && in.gpu_written) {"),
    "flush-registered-ignored": ("    if (registered_report()) {", "    if (false && registered_report()) {"),
    "flush-registered-first": ("    if (in.fatal_halt) {\n        return Flush::Halted;",
                               "    if (registered_report()) {\n        return Flush::RegisteredReport;\n    }\n    if (in.fatal_halt) {\n        return Flush::Halted;"),
    "action-all-acts": ("    if (!cut || mode == Mode::All) {", "    if (!cut) {"),
    "action-refused-acts": ("    if (!cut || mode == Mode::All) {", "    if (!cut && mode == Mode::All) {"),
    "action-verify-skips": ("    return mode == Mode::Cut ? Action::Skip : Action::Verify;",
                            "    return mode != Mode::All ? Action::Skip : Action::Verify;"),
    "note-release-any-level": ("    if (!rates) {\n        return;\n    }\n    c.release[", "    if (!rates && verdict == Release::Count) {\n        return;\n    }\n    c.release["),
    "note-release-behind-any": ("    if (verdict == Release::Cut && behind) {", "    if (verdict == Release::Cut && (behind || !behind)) {"),
    "note-release-behind-refused": ("    if (verdict == Release::Cut && behind) {", "    if (behind) {"),
    "note-flush-any-level": ("    if (!rates) {\n        return;\n    }\n    c.flush[", "    if (!rates && verdict == Flush::Count) {\n        return;\n    }\n    c.flush["),
    "note-flush-behind-any": ("    if (verdict == Flush::Cut && behind) {", "    if (verdict == Flush::Cut && (behind || !behind)) {"),
    "compared-uncounted": ("    c.compared.fetch_add(1, std::memory_order_relaxed);", "    (void)c.compared;"),
    "compared-same-differs": ("    if (!differs) {\n        return false;\n    }\n    c.differences.fetch_add",
                              "    if (!differs && false) {\n        return false;\n    }\n    c.differences.fetch_add"),
    "compared-log-all": ("< kLoggedDifferences;", "< 1000;"),
    "take-keeps-total-out": ("    t.differences_total = c.differences_total.load(std::memory_order_relaxed);",
                             "    t.differences_total = take(c.differences_total);"),
    "take-keeps-differences": ("    t.differences = take(c.differences);",
                               "    t.differences = c.differences.load(std::memory_order_relaxed);"),
    "take-drops-not-compared": ("    t.not_compared = take(c.not_compared);", "    t.not_compared = 0;"),
    "take-flush-behind-kept": ("    t.flush_cut_behind = take(c.flush_cut_behind);",
                               "    t.flush_cut_behind = c.flush_cut_behind.load(std::memory_order_relaxed);"),
    "alarm-never": ("        return differences != 0;", "        return false;"),
    "verify-bytes": ("inline constexpr std::uint64_t kVerifyBytes = 64 * 1024;",
                     "inline constexpr std::uint64_t kVerifyBytes = 4 * 1024;"),
    "mode-name-verify": ("        return \"verify\";", "        return \"cut\";"),
    "line-release-behind-as-cut": ("<< \"/s (R behind \" << rate(t.release_cut_behind)",
                                   "<< \"/s (R behind \" << rate(t.release[0])"),
    "line-flush-from-cut": ("    for (std::size_t i = 1; i < kFlushKinds; ++i) {", "    for (std::size_t i = 0; i < kFlushKinds; ++i) {"),
    "line-difference-total": ("<< \" KiB not compared \" << rate(t.not_compared) << \"/s, differences (must be 0) \" << t.differences",
                              "<< \" KiB not compared \" << rate(t.not_compared) << \"/s, differences (must be 0) \" << t.differences_total"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/render_catch_ups.h", TEST, "[render-catch-ups]",
                                 MUTATIONS, OUT, "render-catch-ups mutants", sys.argv[1:]))
