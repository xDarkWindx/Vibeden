# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/draw-path-plan.md 18.2 (video_core/draw_shortcuts.h).

Mutates a COPY of the header (the source is never touched), builds src/tests/video_core/draw_shortcuts.cpp against it and
runs every [draw-shortcuts] case alone through tools/common/header_mutants.py."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("DRAW_SHORTCUTS_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "draw-shortcuts-mutants"))
HEADER = ROOT / "src/video_core/draw_shortcuts.h"
TEST = ROOT / "src/tests/video_core/draw_shortcuts.cpp"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    "key-ignores-valid": ("in.pipeline_valid && in.same_channel && in.registers_clean", "in.same_channel && in.registers_clean"),
    "key-ignores-channel": ("in.pipeline_valid && in.same_channel && in.registers_clean",
                            "in.pipeline_valid && in.registers_clean"),
    "key-ignores-registers": ("in.same_channel && in.registers_clean && in.shaders_clean",
                              "in.same_channel && in.shaders_clean"),
    "key-ignores-shaders": ("in.registers_clean && in.shaders_clean &&\n           in.topology_same",
                            "in.registers_clean &&\n           in.topology_same"),
    "key-ignores-topology": ("in.topology_same && in.settings_same", "in.settings_same"),
    "key-ignores-settings": ("in.topology_same && in.settings_same;", "in.topology_same;"),
    "index-ignores-known": ("last.known && wanted.known && last.buffer == wanted.buffer",
                            "last.buffer == wanted.buffer"),
    "index-ignores-buffer": ("last.buffer == wanted.buffer && last.offset", "last.offset"),
    "index-ignores-offset": ("last.offset == wanted.offset &&\n           last.type", "last.type"),
    "index-ignores-type": ("last.offset == wanted.offset &&\n           last.type == wanted.type;",
                           "last.offset == wanted.offset;"),
    "rescale-ignores-known": ("last.known && wanted.known && last.layout == wanted.layout",
                              "last.layout == wanted.layout"),
    "rescale-ignores-layout": ("last.layout == wanted.layout && last.words == wanted.words",
                               "last.words == wanted.words"),
    "rescale-ignores-words": ("last.layout == wanted.layout && last.words == wanted.words;",
                              "last.layout == wanted.layout;"),
    "rescale-last-word-unchecked": ("last.words == wanted.words;",
                                    "last.words[0] == wanted.words[0] && last.words[1] == wanted.words[1] &&\n"
                                    "           last.words[2] == wanted.words[2] && last.words[3] == wanted.words[3] &&\n"
                                    "           last.words[4] == wanted.words[4];"),
    "classify-buffer-before-image": ("    if (probe.image) {\n        return FirstChange::Image;\n    }",
                                     "    if (probe.buffer_armed) {\n        return FirstChange::BufferArmed;\n    }\n"
                                     "    if (probe.image) {\n        return FirstChange::Image;\n    }"),
    "classify-armed-before-gpu": ("    if (probe.buffer_gpu_modified) {\n        return FirstChange::BufferGpuModified;\n    }\n"
                                  "    if (probe.buffer_armed) {\n        return FirstChange::BufferArmed;\n    }",
                                  "    if (probe.buffer_armed) {\n        return FirstChange::BufferArmed;\n    }\n"
                                  "    if (probe.buffer_gpu_modified) {\n        return FirstChange::BufferGpuModified;\n    }"),
    "classify-query-before-shader": ("    if (probe.shader) {\n        return FirstChange::Shader;\n    }\n"
                                     "    if (probe.query) {\n        return FirstChange::Query;\n    }",
                                     "    if (probe.query) {\n        return FirstChange::Query;\n    }\n"
                                     "    if (probe.shader) {\n        return FirstChange::Shader;\n    }"),
    "classify-query-ignored": ("    if (probe.query) {\n        return FirstChange::Query;\n    }\n", ""),
    "note-differed-counted-as-taken": ("Detail::Add(differed ? counters.differed[index] : counters.taken[index], 1);",
                                       "Detail::Add(counters.taken[index], differed ? 1 : 1);"),
    "note-differed-not-counted": ("Detail::Add(differed ? counters.differed[index] : counters.taken[index], 1);",
                                  "Detail::Add(differed ? counters.taken[index] : counters.taken[index], 1);"),
    "take-keeps-differed": ("totals.differed[item] = Detail::Take(counters.differed[item]);",
                            "totals.differed[item] = counters.differed[item].load();"),
    "format-rate-of-window": ("Fixed(Detail::PerSecond(t.taken[index], seconds), 0) + \"/s taken, \"",
                              "Fixed(Detail::PerSecond(t.taken[index], seconds * 2.0), 0) + \"/s taken, \""),
    "quiet-kind-swapped": ("counters.by_first[static_cast<std::size_t>(kind)][static_cast<std::size_t>(first)], 1);",
                           "counters.by_first[static_cast<std::size_t>(kind) * 0][static_cast<std::size_t>(first)], 1);"),
    "quiet-percent-of-first": ("Detail::Percent(by_first[static_cast<std::size_t>(FirstChange::None)], batches)",
                               "Detail::Percent(by_first[static_cast<std::size_t>(FirstChange::Image)], batches)"),
    "quiet-batches-skip-none": ("for (const std::uint64_t value : by_first[static_cast<std::size_t>(kind)]) {\n            sum += value;",
                                "for (const std::uint64_t value : by_first[static_cast<std::size_t>(kind)]) {\n            sum += value == by_first[static_cast<std::size_t>(kind)][0] ? 0 : value;"),
    "judge-ignores-bits-quiet": ("    if (!bits_quiet) {", "    if (!bits_quiet && first == FirstChange::Count) {"),
    "judge-disagree-is-raced": ("return bits_still_quiet ? BitsVerdict::Disagree : BitsVerdict::Raced;", "return bits_still_quiet ? BitsVerdict::Raced : BitsVerdict::Disagree;"),
    "judge-none-is-disagree": ("    if (first == FirstChange::None) {\n        return BitsVerdict::Agree;", "    if (first == FirstChange::Count) {\n        return BitsVerdict::Agree;"),
    "verdict-notasked-counted": ("    if (verdict == BitsVerdict::NotAsked) {\n        return;\n    }\n", ""),
    "verdict-raced-counted-as-disagreed": ("    } else if (verdict == BitsVerdict::Raced) {\n        Detail::Add(counters.raced, 1);", "    } else if (verdict == BitsVerdict::Raced) {\n        Detail::Add(counters.disagreed, 1);"),
    "verdict-kind-ignored": ("Detail::Add(counters.bits_quiet[static_cast<std::size_t>(kind)], 1);", "Detail::Add(counters.bits_quiet[static_cast<std::size_t>(kind) * 0], 1);"),
    "take-keeps-raced": ("    totals.raced = Detail::Take(counters.raced);", "    totals.raced = counters.raced.load();"),
    "line-bits-off-ignored": ("    if (!t.bits_on) {\n        return line + \"; quiet bits (draw-path-plan 20.1): off\";\n    }\n", ""),
    # docs/critical-path-study.md 10.133 T2: the texture half of a guest write (cpu_write_texture_notice=map).
    "tn-skip-with-owner-active-before": ("    if (!quiet(address, size)) {\n        return TextureNoticeBefore::LockNow;",
                                         "    if (!quiet(address, size) && false) {\n        return TextureNoticeBefore::LockNow;"),
    "tn-no-retest-after": ("        if (!quiet(range.address, std::uint64_t{range.size})) {",
                           "        if (false && !quiet(range.address, std::uint64_t{range.size})) {"),
    "tn-retest-without-fence": ("    pending.count = 0;\n    fence();", "    pending.count = 0;\n    (void)fence;"),
    "tn-fence-after-first-test": ("    pending.count = 0;\n    fence();\n    std::uint32_t told = 0;\n    for (std::uint32_t index = 0; index < count; ++index) {\n        const NoticeRange range = pending.ranges[index];\n",
                                  "    pending.count = 0;\n    std::uint32_t told = 0;\n    for (std::uint32_t index = 0; index < count; ++index) {\n        const NoticeRange range = pending.ranges[index];\n        if (index == 1) {\n            fence();\n        }\n"),
    "tn-overflow-is-lock-now": ("        return TextureNoticeBefore::Overflow;", "        return TextureNoticeBefore::LockNow;"),
    "tn-unfit-noted": ("    if (size > (std::numeric_limits<std::uint32_t>::max)()) {",
                       "    if (size > (std::numeric_limits<std::uint64_t>::max)()) {"),
    "tn-pending-kept": ("    pending.count = 0;\n    fence();", "    fence();"),
    "tn-one-decision-for-all": ("        const NoticeRange range = pending.ranges[index];",
                                "        const NoticeRange range = pending.ranges[0];"),
    "tn-count-overflow-as-unfit": ("    case TextureNoticeBefore::Overflow:\n        Detail::Add(counters.overflow, 1);",
                                   "    case TextureNoticeBefore::Overflow:\n        Detail::Add(counters.unfit, 1);"),
    "tn-count-told-as-quiet": ("    Detail::Add(counters.told_after, told);\n    Detail::Add(counters.quiet_after, noted - told);",
                               "    Detail::Add(counters.told_after, told * 0);\n    Detail::Add(counters.quiet_after, noted);"),
    "tn-verify-notasked-compared": ("    if (verdict == BitsVerdict::NotAsked) {\n        Detail::Add(counters.not_compared, 1);\n        return;\n    }\n    Detail::Add(counters.compared, 1);",
                                    "    if (verdict == BitsVerdict::NotAsked) {\n        Detail::Add(counters.compared, 1);\n        return;\n    }\n    Detail::Add(counters.compared, 1);"),
    "tn-verify-raced-as-disagree": ("    } else if (verdict == BitsVerdict::Raced) {\n        Detail::Add(counters.raced, 1);\n    }\n}\n\n[[nodiscard]] inline TextureNoticeTotals",
                                    "    } else if (verdict == BitsVerdict::Raced) {\n        Detail::Add(counters.disagree, 1);\n    }\n}\n\n[[nodiscard]] inline TextureNoticeTotals"),
    "tn-take-keeps-disagree": ("    t.disagree = Detail::Take(counters.disagree);", "    t.disagree = counters.disagree.load();"),
    # The component (critical-path-study.md 10.135 T2-B1), killed by the fake owner that arms and reads mid-write.
    "tn-component-no-notice-when-armed": ("{ (void)notify(range_address, range_size); });",
                                          "{ if (range_size == 0) { (void)notify(range_address, range_size); } });"),
    "tn-component-completion-without-fence": ("pending, [] { Map::Fence(); },", "pending, [] {},"),
    # verify's shadow (10.135 T2-B1 (b)).
    "tn-verify-shadow-not-run": ("    if (mode == TextureNoticeMode::Verify) {\n        // The shadow",
                                 "    if (mode == TextureNoticeMode::Verify && false) {\n        // The shadow"),
    "tn-verify-shadow-without-fence": ("        pending.count = 0;\n        Map::Fence();", "        pending.count = 0;"),
    "tn-line-verify-shows-map": ("    if (verify) {\n        return line + \"verify: compared \"",
                                 "    if (verify && false) {\n        return line + \"verify: compared \""),
    "line-set-and-cleared-swapped": ("\"; bits set \" + rate(t.bits_set) +\n            \", cleared by arming \" + rate(t.bits_cleared)", "\"; bits set \" + rate(t.bits_cleared) +\n            \", cleared by arming \" + rate(t.bits_set)"),
}

if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/draw_shortcuts.h", TEST, "[draw-shortcuts]", MUTATIONS,
                                 OUT, "draw-shortcuts mutants", sys.argv[1:]))
