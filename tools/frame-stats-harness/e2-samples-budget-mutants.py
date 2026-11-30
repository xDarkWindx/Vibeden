# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/critical-path-study.md 10.37.2 and 10.40 (E2-2, policy e2_samples_budget): the pure parts.

Two headers, each mutated in a COPY (the copy precedes src/ on the include path; the source is never touched):
src/video_core/e2_samples_budget.h (E's charge, R's bit, the recharge switch) and the samples budget of
src/video_core/render_view.h (the recharge of E2-2b, SealOnRenderIsDefect, the seals part of the line). Each build is
src/tests/video_core/e2_samples_budget.cpp, whose [e2-samples-budget] cases run alone through the shared Catch2
executor via tools/common/header_mutants.py. Only a normal CHECK/REQUIRE failure kills a mutant. Names select mutants
of either header; none runs both batteries.

Not covered here (no cloud build): the rasterizer's wiring (TryPostDraw, TryPostClear, PlayDraw, ClearOn, PreparesZpass)
and the query cache's alarm (CheckpointFor); the msvc-check compiles them."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("E2_SAMPLES_BUDGET_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "e2-samples-budget-mutants"))
TEST = ROOT / "src/tests/video_core/e2_samples_budget.cpp"

# Each pattern must occur exactly once in its header.
POLICY_MUTATIONS = {
    # E2-2a: E charges by its register; R prepares by the bit (10.40 [B]).
    "e2-2a-charges-with-zpass-off": ("    return !SkipsZpassOff(mode) || zpass_enabled;", "    return ((void)mode, (void)zpass_enabled, true);"),
    "e2-2a-render-decides-by-register": ("    return slot_bit || register_enabled;", "    return ((void)slot_bit, register_enabled);"),
    "e2-2a-render-ignores-register": ("    return slot_bit || register_enabled;", "    return ((void)register_enabled, slot_bit);"),
    "e2-2a-divergence-with-off": ("    return mode != Mode::Off && slot_bit != register_enabled;",
                                  "    return ((void)mode, slot_bit != register_enabled);"),
    "e2-2a-zpass-mode-not-skipping": ("    return mode == Mode::Zpass || mode == Mode::Full;", "    return mode == Mode::Full;"),
    # E2-2b's switch.
    "e2-2b-recharges-with-diagnose": ("    return mode == Mode::Full && !diagnose_values;", "    return ((void)diagnose_values, mode == Mode::Full);"),
    "e2-2b-recharges-in-e2-2a": ("    return mode == Mode::Full && !diagnose_values;", "    return mode != Mode::Off && !diagnose_values;"),
    # The line.
    "line-said-with-off": ("    if (mode == Mode::Off) {\n        return {};", "    if (false) {\n        return {};"),
    "line-take-keeps-divergences": ("        s.divergences = take(divergences);", "        s.divergences = divergences.load();"),
}
BUDGET_MUTATIONS = {
    # E2-2b: the recharge of steps.
    "recharge-without-paying-packet": ("        --room.packets;\n        room.slices = Samples::MaxSlices;",
                                       "        room.slices = Samples::MaxSlices;"),
    "recharge-packets-not-margin-plus-one": (
        "room.slices > Margin || room.packets <= Margin + 1 ||", "room.slices > Margin || room.packets <= Margin ||"),
    "recharge-ignores-banks": ("            room.bank_slots <= Margin) {\n            return;",
                               "            false) {\n            return;"),
    "recharge-before-the-limit": ("if (!recharge || !valid || needs_refresh || room.slices > Margin ||",
                                  "if (!recharge || !valid || needs_refresh || room.slices > Margin + 8 ||"),
    "recharge-drops-tail-report": ("        room.slices = Samples::MaxSlices;\n        ++recharged_slices;",
                                   "        room.slices = Samples::MaxSlices;\n        room.tail_has_report = false;\n        ++recharged_slices;"),
    "recharge-clears-regions": ("        room.slices = Samples::MaxSlices;\n        ++recharged_slices;",
                                "        room.slices = Samples::MaxSlices;\n        room.region_count = 0;\n        ++recharged_slices;"),
    "recharge-ignores-switch": ("        if (!recharge || !valid || needs_refresh || room.slices > Margin ||",
                                "        if (!valid || needs_refresh || room.slices > Margin ||"),
    "recharge-reset-not-paid": ("        RechargeSlices(); // E2-2b: a zeroing on a full tail", "        // E2-2b: a zeroing on a full tail"),
    # E2-2b: the recharge of reports.
    "recharge-reports-without-paying-packet": ("        --room.packets;\n        room.reports = Samples::MaxReports;",
                                               "        room.reports = Samples::MaxReports;"),
    "recharge-reports-packets-not-margin-plus-one": ("room.reports > Margin || room.packets <= Margin + 1) {",
                                                     "room.reports > Margin || room.packets <= Margin) {"),
    "recharge-reports-never": ("    [[nodiscard]] bool TryReserveQuery(std::uint64_t address, std::uint64_t width) {\n        RechargeReports();",
                               "    [[nodiscard]] bool TryReserveQuery(std::uint64_t address, std::uint64_t width) {"),
    "recharge-reports-resets-slices": ("        room.reports = Samples::MaxReports;\n        ++recharged_reports;",
                                       "        room.reports = Samples::MaxReports;\n        room.slices = Samples::MaxSlices;\n        ++recharged_reports;"),
    "recharge-default-on": ("    bool recharge{};", "    bool recharge{true};"),
    # SealOnRenderIsDefect and the seals part of the line.
    "seal-accepts-other": ("cause == SealCause::Slices || cause == SealCause::Reset || cause == SealCause::Full)) {",
                           "cause == SealCause::Slices || cause == SealCause::Reset || cause == SealCause::Full || cause == SealCause::Other)) {"),
    "seal-paid-without-recharge": ("    if (seals_paid && (cause == SealCause::Slices", "    if (((void)seals_paid, true) && (cause == SealCause::Slices"),
    "seal-paid-not-full": ("cause == SealCause::Reset || cause == SealCause::Full)) {", "cause == SealCause::Reset)) {"),
    "seals-line-paid-other-hidden": ("\"; must be 0: other \" + std::to_string(at(SealCause::Other))", "\"; must be 0: other \" + std::to_string(0)"),
}

if __name__ == "__main__":
    argv = sys.argv[1:]
    batteries = [
        (ROOT / "src/video_core/e2_samples_budget.h", "video_core/e2_samples_budget.h", POLICY_MUTATIONS, "policy"),
        (ROOT / "src/video_core/render_view.h", "video_core/render_view.h", BUDGET_MUTATIONS, "budget"),
    ]
    unknown = set(argv) - set(POLICY_MUTATIONS) - set(BUDGET_MUTATIONS) - {"--controls"}
    if unknown:
        print(f"EXECUTOR ERROR: unknown mutation: {unknown}", file=sys.stderr)
        sys.exit(2)
    status = 0
    for header, rel, mutations, name in batteries:
        selected = [arg for arg in argv if arg in mutations or arg == "--controls"]
        if argv and not selected:
            continue  # names of the other header only
        result = header_mutants.main(ROOT, header, rel, TEST, "[e2-samples-budget]", mutations, OUT / name,
                                     f"e2_samples_budget mutants ({name})", selected)
        status = status or result
    sys.exit(status)
