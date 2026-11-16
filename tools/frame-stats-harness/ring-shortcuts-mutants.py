# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/draw-path-plan.md 23 (video_core/ring_shortcuts.h).

Mutates a COPY of the header (the source is never touched), builds src/tests/video_core/ring_shortcuts.cpp against it and
runs every [ring-shortcuts] case alone through tools/common/header_mutants.py."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("RING_SHORTCUTS_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "ring-shortcuts-mutants"))
HEADER = ROOT / "src/video_core/ring_shortcuts.h"
TEST = ROOT / "src/tests/video_core/ring_shortcuts.cpp"

# Each pattern must occur exactly once in the header.
# Not listed, equivalent mutants: dropping `size == 0` or the wrap test from Lookup (the page checks after them refuse the same ranges).
MUTATIONS = {
    "mark-ignores-policy": ("return policy_on && !executable;", "return (policy_on || !policy_on) && !executable;"),
    "mark-marks-executable": ("return policy_on && !executable;", "return policy_on && (executable || !executable);"),
    "route-ignores-mark": ("return marked && !executable && method < registers;", "return (marked || !marked) && !executable && method < registers;"),
    "route-ignores-executable": ("return marked && !executable && method < registers;", "return marked && (executable || !executable) && method < registers;"),
    "route-ignores-range": ("return marked && !executable && method < registers;", "return marked && !executable && (method < registers || method >= registers);"),
    "route-range-off-by-one": ("method < registers;", "method <= registers;"),
    "memo-ignores-valid": ("if (!valid || generation != generation_ || size == 0) {", "if (generation != generation_ || size == 0) {"),
    "memo-ignores-generation": ("if (!valid || generation != generation_ || size == 0) {", "if (!valid || (generation != generation_ && false) || size == 0) {"),
    "memo-ignores-page": ("if (page != gpu_page_ || (last >> PageBits) != page) {", "if ((last >> PageBits) != page) {"),
    "memo-allows-crossing": ("if (page != gpu_page_ || (last >> PageBits) != page) {", "if (page != gpu_page_) {"),
    "memo-drops-offset": ("return device_page_ + (gpu_addr & PageMask);", "return device_page_;"),
    "memo-fill-keeps-offset": ("device_page_ = device_addr - (gpu_addr & PageMask);", "device_page_ = device_addr;"),
    "memo-fill-ignores-generation": ("generation_ = generation_before;", "generation_ = generation_before * 0;"),
    "memo-drop-keeps-valid": ("    constexpr void Drop() noexcept {\n        valid = false;", "    constexpr void Drop() noexcept {\n        valid = valid;"),
    "skip-ignores-policy": ("return policy_on && bits_quiet() && !removals_pending();", "return (policy_on || !policy_on) && bits_quiet() && !removals_pending();"),
    "skip-ignores-bits": ("return policy_on && bits_quiet() && !removals_pending();", "return policy_on && (static_cast<void>(bits_quiet()), true) && !removals_pending();"),
    "skip-ignores-removals": ("return policy_on && bits_quiet() && !removals_pending();", "return policy_on && bits_quiet() && (static_cast<void>(removals_pending()), true);"),
    "skip-removals-first": ("return policy_on && bits_quiet() && !removals_pending();", "return policy_on && !removals_pending() && bits_quiet();"),
    "note-macro-swapped": ("short_path ? counters.macro_short : counters.macro_full", "short_path ? counters.macro_full : counters.macro_short"),
    "note-cb-hit-ignored": ("    if (memo_hit) {\n        Detail::Add(counters.cb_memo_hits, 1);\n    }\n", "    if (memo_hit && false) {\n        Detail::Add(counters.cb_memo_hits, 1);\n    }\n"),
    "note-cb-left-out-ignored": ("    if (left_out) {\n        Detail::Add(counters.cb_left_out, 1);\n    }\n", "    if (left_out && false) {\n        Detail::Add(counters.cb_left_out, 1);\n    }\n"),
    "verdict-notasked-counted": ("    if (verdict == DrawShortcuts::BitsVerdict::NotAsked) {\n        return;\n    }\n", ""),
    "verdict-raced-as-disagreed": ("    } else if (verdict == DrawShortcuts::BitsVerdict::Raced) {\n        Detail::Add(counters.cb_raced, 1);", "    } else if (verdict == DrawShortcuts::BitsVerdict::Raced) {\n        Detail::Add(counters.cb_disagreed, 1);"),
    "take-keeps-disagreed": ("totals.cb_disagreed = Detail::Take(counters.cb_disagreed);", "totals.cb_disagreed = counters.cb_disagreed.load();"),
    "take-keeps-reports": ("totals.reports_compact = Detail::Take(counters.reports_compact);", "totals.reports_compact = counters.reports_compact.load();"),
    "format-off-ignored": ("    if (!t.on) {\n        return line + \"off\";\n    }\n", ""),
    "format-hit-percent-of-left-out": ("Fixed(Detail::Percent(t.cb_memo_hits, t.cb_short), 1)", "Fixed(Detail::Percent(t.cb_memo_hits, t.cb_left_out), 1)"),
    "format-rate-of-window": ("return Fixed(Detail::PerSecond(value, seconds), 0) + \"/s\";", "return Fixed(Detail::PerSecond(value, seconds * 2.0), 0) + \"/s\";"),
    "format-disagreements-are-raced": ("std::to_string(t.cb_disagreed) + \" (must be 0)", "std::to_string(t.cb_raced) + \" (must be 0)"),
}

if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/ring_shortcuts.h", TEST, "[ring-shortcuts]", MUTATIONS,
                                 OUT, "ring-shortcuts mutants", sys.argv[1:]))
