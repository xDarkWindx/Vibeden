# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check of the overlay's thread rows: common/thread_budget_view.h, common/thread_budget.h and
common/thread_budget.cpp, on the shared executor (tools/common/header_mutants.py), through thread_budget_unit.cpp (which
includes the .cpp, so a mutated copy of any of the three files goes first on the include path). Only a normal
CHECK/REQUIRE failure kills a mutant; anything else is exit 2. The real-thread cases run on Linux only.

Usage: python3 thread_mutants.py [mutation-name...]"""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("THREAD_BUDGET_MUTANTS_OUT", Path(os.environ.get("TMPDIR", "/tmp")) / "thread-budget-mutants"))
TEST = HERE / "thread_budget_unit.cpp"

# file -> {name: (old, new)}; each pattern must occur exactly once in its file.
MUTATIONS = {
    "common/thread_budget_view.h": {
        "work-is-cpu": ("return std::clamp(cpu - spin, 0.0, 1.0);", "return std::clamp(cpu, 0.0, 1.0);"),
        "work-not-saturated-at-zero": ("return std::clamp(cpu - spin, 0.0, 1.0);", "return (std::min)(cpu - spin, 1.0);"),
        "busiest-is-first": ("if (!row.present || work > row.work_share) {", "if (!row.present) {"),
        "ms-not-scaled": ("row.work_ms = row.work_share * view.frame_ms;", "row.work_ms = row.work_share;"),
        "limit-strict": ("row.work_share >= LimitShare", "row.work_share > LimitShare"),
        "limit-threshold-higher": ("inline constexpr double LimitShare = 0.85;", "inline constexpr double LimitShare = 0.9;"),
        "limit-first-not-largest": ("(!view.limited || row.work_share > view.limit_share)", "(!view.limited)"),
        "no-frames-not-checked": ("if (!(fps > 1.0)) {", "if (false) {"),
        "first-sample-valid": ("if (!sample.valid) {", "if (false) {"),
        "absent-row-shown": ("    if (!row.present) {\n        return {};\n    }\n", ""),
        "spin-shown-for-all": ("if (SpinMeasured(group)) {", "if (true) {"),
        "report-line-spin-for-all": ("if (SpinMeasured(static_cast<Group>(group))) {", "if (true) {"),
        "report-line-first-is-valid": ("    } else if (!sample.valid) {\n", "    } else if (false) {\n"),
    },
    "common/thread_budget.h": {
        "spin-begin-ignores-wanted": ("    if (!Wanted()) [[likely]] {\n        return 0;\n    }\n", ""),
        "spin-begin-ignores-registration": ("    if (Detail::spin_ticks == nullptr) {\n        return 0;\n    }\n", ""),
        "spin-end-adds-nothing": ("counter->load(std::memory_order_relaxed) + (now > start ? now - start : 0)",
                                  "counter->load(std::memory_order_relaxed)"),
        "wanted-is-overlay-only": ("return Detail::wanted.load(std::memory_order_relaxed) != 0;",
                                   "return (Detail::wanted.load(std::memory_order_relaxed) & Detail::OverlayBit) != 0;"),
        "overlay-hide-clears-report": (
            "Detail::wanted.fetch_and(static_cast<std::uint8_t>(~Detail::OverlayBit), std::memory_order_relaxed);",
            "Detail::wanted.store(0, std::memory_order_relaxed);"),
    },
    "common/thread_budget.cpp": {
        "guard-keeps-slot": ("        Release(*slot);\n        slot = nullptr;\n", "        slot = nullptr;\n"),
        "fresh-not-baseline": ("if (fresh || !window_ok", "if (!window_ok"),
        "reset-ignored": ("    registry.overlay.started = false;\n", ""),
        "readers-share-one-window": ("return TakeLocked(registry, reader);", "return TakeLocked(registry, registry.overlay);"),
        "spin-in-wall-units": ("share.spin = static_cast<double>(spin - previous_spin) / stamp_ticks;",
                               "share.spin = static_cast<double>(spin - previous_spin) / wall_ns;"),
        "rename-keeps-slot": ("        if (!kept) {\n            guard.Leave();\n", "        if (!kept) {\n"),
        "front-name-wrong": ('if (view == "GPU") {', 'if (view == "GPU0") {'),
        "short-window-valid": ("wall_ns > 1e8 && stamp_ok", "stamp_ok"),
    },
}

if __name__ == "__main__":
    argv = sys.argv[1:]
    every = {name for group in MUTATIONS.values() for name in group}
    unknown = set(argv) - every
    if unknown:
        print(f"EXECUTOR ERROR: unknown mutation: {unknown}", file=sys.stderr)
        sys.exit(2)
    for rel, group in MUTATIONS.items():
        names = [name for name in argv if name in group]
        if argv and not names:
            continue
        status = header_mutants.main(ROOT, ROOT / "src" / rel, rel, TEST, "[threads]", group,
                                     OUT / rel.replace("/", "_"), f"thread rows mutants ({rel})", names,
                                     warnings=["-Wall", "-Wextra"])
        if status != 0:
            sys.exit(status)
    sys.exit(0)
