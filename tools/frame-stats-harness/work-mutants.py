# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for D2 (docs/ocarina-walk-design.md 12): the work between presents in the Hub.

Mutates a COPY of src/video_core/frame_stats.h, builds src/tests/video_core/frame_stats.cpp against it and runs every
[frame_stats_work] case alone through the shared executor (tools/common/header_mutants.py). Only a normal CHECK/REQUIRE
failure kills a mutant; anything else is exit 2."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("WORK_MUTANTS_OUT", Path(os.environ.get("TMPDIR", "/tmp")) / "frame-stats-work-mutants"))
REL = "video_core/frame_stats.h"
CLOSE = "        if (!worst_ || interval_us > worst_->duration_us) {\n            worst_ = WorstInterval{interval_us, open_work_};\n        }\n        open_work_ = {};\n"
# Each pattern must occur exactly once in the header.
MUTATIONS = {
    # The four the design names.
    "open-not-zeroed-at-close": (CLOSE, "        if (!worst_ || interval_us > worst_->duration_us) {\n            worst_ = WorstInterval{interval_us, open_work_};\n        }\n"),
    "sum-into-worst-not-open": ("        open_work_.Add(kind, duration_us);\n        period_totals_.Add(kind, duration_us);",
                                "        if (worst_) {\n            worst_->work.Add(kind, duration_us);\n        }\n        period_totals_.Add(kind, duration_us);"),
    "totals-zeroed-at-close-not-read": (CLOSE, CLOSE + "        period_totals_ = {};\n"),
    "end-without-totals": ("        WorkPeriod p = ReadWork(end_abs);\n        p.partial = true;",
                           "        WorkPeriod p;\n        (void)ReadWork(end_abs);\n        p.partial = true;"),
    # The rest of the protocol.
    "totals-skip-open-work": ("        period_totals_.Add(kind, duration_us);", "        (void)0;"),
    "read-keeps-totals": ("        period_totals_ = {};\n        worst_.reset();", "        worst_.reset();"),
    "read-keeps-worst": ("        period_totals_ = {};\n        worst_.reset();", "        period_totals_ = {};"),
    "read-keeps-interval-count": ("        period_intervals_ = 0;\n", ""),
    "period-start-not-moved": ("        period_start_ = now_abs;\n        return p;", "        return p;"),
    "worst-takes-shorter": ("interval_us > worst_->duration_us", "interval_us < worst_->duration_us"),
    "worst-tie-takes-last": ("interval_us > worst_->duration_us", "interval_us >= worst_->duration_us"),
    "drop-limit-inclusive": ("if (interval_us > kDropLimitsUs[i]) {", "if (interval_us >= kDropLimitsUs[i]) {"),
    "drops-not-counted": ("                ++period_over_[i];\n", ""),
    "end-open-not-apart": ("        p.open_partial = open_work_;\n", ""),
    "end-closes-open-as-interval": ("        WorkPeriod p = ReadWork(end_abs);\n        p.partial = true;",
                                    "        CloseWorkInterval(0);\n        WorkPeriod p = ReadWork(end_abs);\n        p.partial = true;"),
    # Walk-B5 (docs/ocarina-walk-design.md 20): the work before the first present apart, the limits, the texts.
    "before-first-into-first-totals": ("            before_first_.Add(kind, duration_us);\n            return;",
                                       "            period_totals_.Add(kind, duration_us);\n            return;"),
    "before-first-never-reported": ("        if (before_first_ != WorkTally{}) {\n            p.before_first_present = before_first_;\n        }\n", ""),
    "before-first-reported-twice": ("        before_first_ = {};\n", ""),
    "untimed-duration-against-zero": ("        p.timed = has_first_;", "        p.timed = true;"),
    "limits-absolute": ("            p.start_t_us = period_start_ - origin_;", "            p.start_t_us = period_start_;"),
    "line-omits-start": ('Format("periodo de t=%s ms a t=%s ms, %.3f s", MsText(p.start_t_us).c_str(),\n                                   MsText(p.end_t_us).c_str(), seconds)',
                         'Format("periodo ate t=%s ms, %.3f s", MsText(p.end_t_us).c_str(), seconds)'),
    "line-omits-end": ('Format("periodo de t=%s ms a t=%s ms, %.3f s", MsText(p.start_t_us).c_str(),\n                                   MsText(p.end_t_us).c_str(), seconds)',
                       'Format("periodo de t=%s ms, %.3f s", MsText(p.start_t_us).c_str(), seconds)'),
    "line-omits-before-first": ("    if (p.before_first_present) {\n        text += \"; antes do primeiro present", "    if (false) {\n        text += \"; antes do primeiro present"),
    "tail-says-present-to-present": ('    text += p.partial ? ". Periodo final:', '    text += false ? ". Periodo final:'),
    # Walk-B5 (24, 26): the final period is not the tail, and its start is not the last present.
    "final-period-called-last-present": ('"periodo final nao lido de t=%s ms (o fim da ultima janela) ao fim da sessao em t=%s ms, "',
                                         '"de t=%s ms (o ultimo present) ao fim da sessao em t=%s ms, "'),
    "tail-from-period-start": ("                                 MsText(p.last_present_t_us).c_str(), MsText(p.end_t_us).c_str(),",
                               "                                 MsText(p.start_t_us).c_str(), MsText(p.end_t_us).c_str(),"),
    "last-present-not-set": ("            p.last_present_t_us = last_abs_ - origin_;\n", ""),
    "tail-length-is-period": ("MsText(p.end_t_us - std::min(p.last_present_t_us, p.end_t_us)).c_str()",
                              "MsText(p.end_t_us - p.start_t_us).c_str()"),
    "untimed-line-prints-duration": ("    if (!p.timed) {\n        text += \"nenhum present", "    if (false) {\n        text += \"nenhum present"),
    # docs/ocarina-walk-design.md 21: the window is the session's, from the option.
    "window-fixed": ("        if (t - open_t_ < window_us_) {", "        if (t - open_t_ < 5'000'000) {"),
    "session-ignores-config-window": ("          windows_{config.window_us} {}", "          windows_{} {}"),
    "window-out-of-range-accepted": ("    if (seconds < kMinWindowSeconds || seconds > kMaxWindowSeconds) {", "    if (seconds < kMinWindowSeconds) {"),
    "window-default-five": ("inline constexpr u32 kDefaultWindowSeconds = 4;", "inline constexpr u32 kDefaultWindowSeconds = 5;"),
    # Walk-B4: the D2 counters in the warning of calls outside the session.
    "outside-line-zeroes-work": ("static_cast<unsigned long long>(c.work_before_start), static_cast<unsigned long long>(c.work_late));",
                                 "0ULL, 0ULL);"),
    "outside-line-swaps-work": ("static_cast<unsigned long long>(c.work_before_start), static_cast<unsigned long long>(c.work_late));",
                                "static_cast<unsigned long long>(c.work_late), static_cast<unsigned long long>(c.work_before_start));"),
    "push-does-not-read": ("            r.work = session_->ReadWork(now);\n", ""),
    "late-work-accepted": ("        if (state_ != HubState::Active) {\n            ++(state_ == HubState::Idle ? counters_.work_before_start : counters_.work_late);\n            return;\n        }\n        session_->NoteWork(kind, duration_us);",
                           "        if (state_ == HubState::Idle) {\n            ++counters_.work_before_start;\n            return;\n        }\n        if (session_) {\n            session_->NoteWork(kind, duration_us);\n        }"),
    "refusal-combination-duplicated": ("        if (std::find(it->combinations.begin(), it->combinations.end(), combination) == it->combinations.end()) {\n            it->combinations.push_back(combination);\n        }",
                                       "        it->combinations.push_back(combination);"),
    "refusal-class-keeps-digits": ("        if (hex_prefix || (c >= '0' && c <= '9')) {", "        if (hex_prefix) {"),
    "refusal-class-keeps-hex-letters": ("(hex_prefix && ((message[i] >= 'a' && message[i] <= 'f') || (message[i] >= 'A' && message[i] <= 'F')))",
                                        "(hex_prefix && message[i] >= 'a' && message[i] <= 'f')"),
    # docs/speed-round.md V4.3 item 5: the compute builds as their own kind.
    "compute-not-in-tally-line": ('"envios de imagem %llu (%.1f ms); computes novos %llu (%.1f ms)",', '"envios de imagem %llu (%.1f ms)",'),
    "compute-shows-image-count": ("static_cast<unsigned long long>(t.count[at(WorkKind::ComputeBuilt)]), ms(t.us[at(WorkKind::ComputeBuilt)]));",
                                  "static_cast<unsigned long long>(t.count[at(WorkKind::ImageUpload)]), ms(t.us[at(WorkKind::ImageUpload)]));"),
    "compute-coverage-not-said": ('nao sao cronometrados; computes novos: "', 'nao sao cronometrados; "'),
}

if __name__ == "__main__":
    argv = sys.argv[1:]
    unknown = set(argv) - set(MUTATIONS)
    if unknown:
        print(f"EXECUTOR ERROR: unknown mutation: {unknown}", file=sys.stderr)
        sys.exit(2)
    sys.exit(header_mutants.main(ROOT, ROOT / "src" / REL, REL, ROOT / "src/tests/video_core/frame_stats.cpp",
                                 "[frame_stats_work]", MUTATIONS, OUT, "frame stats work mutants", argv,
                                 warnings=["-Wall", "-Wextra"]))
