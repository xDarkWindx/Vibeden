# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check of CQ4 (common/page_filtered_range_set.h) and CQ5 (video_core/engines/front_method_class.h),
docs/perf-ledger.md 9.2, and of C-2 (video_core/engines/front_instance_loop.h, docs/ocarina-walk-design.md 38 and
41.1), and of V2.1 (video_core/texture_cache/descriptor_table.h and view_descriptor_index.h, docs/speed-round.md), on the shared executor (tools/common/header_mutants.py). Only a normal CHECK/REQUIRE failure
kills a mutant; anything else is exit 2.

Usage: python3 -I tools/cq-harness/mutants.py [mutation-name...]"""
import os
from pathlib import Path
import subprocess
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("CQ_MUTANTS_OUT", Path(os.environ.get("TMPDIR", "/tmp")) / "cq-mutants"))

CQ4_REL = "common/page_filtered_range_set.h"
CQ4 = {
    # The two named by docs/perf-ledger.md 9.2.
    "cq4-no-recompute-on-subtract": ("""            ClearBits(first_whole, std::min<std::uint64_t>(past_whole - 1, last));
        }
        Recompute(span.first);
        if (last != span.first) {
            Recompute(last);
        }""", "        }"),
    "cq4-query-tests-first-page-only": ("if (!AnyBit(span.first, span.last_in_map)) {",
                                        "if (!AnyBit(span.first, span.first)) {"),
    # More of the invariant.
    "cq4-subtract-clears-partial-first-page": (
        "(start % PageSize) == 0 ? span.first", "(start % PageSize) < PageSize ? span.first"),
    "cq4-subtract-skips-last-end": ("        if (last != span.first) {\n            Recompute(last);\n        }\n",
                                    ""),
    "cq4-add-marks-first-page-only": ("SetBits(span.first, span.last_in_map);", "SetBits(span.first, span.first);"),
    "cq4-clear-keeps-map": ("        std::fill(words.begin(), words.end(), 0);\n", ""),
    "cq4-recompute-per-page": ("""        Recompute(span.first);
        if (last != span.first) {""", """        for (std::uint64_t p = span.first; p <= last && p < span.first + 4096; ++p) {
            if (PageMarked(p)) {
                ++recompute_lookups;
            }
        }
        Recompute(span.first);
        if (last != span.first) {"""),
    "cq4-past-map-uses-map": ("        if (span.past_map) {\n            return exact.Intersects(base_address, size);\n        }\n",
                              ""),
}

CQ5_REL = "video_core/engines/front_method_class.h"
CQ5 = {
    "cq5-wrong-outside-entry": ("    MAXWELL3D_REG_INDEX(falcon[4]),", "    MAXWELL3D_REG_INDEX(falcon[5]),"),
    "cq5-wrong-instance-entry": ("    MAXWELL3D_REG_INDEX(vertex_array_instance_subsequent),\n};",
                                 "    MAXWELL3D_REG_INDEX(vertex_array_instance_first) + 2,\n};"),
    "cq5-const-buffer-words-short": ("for (std::uint32_t i = 0; i < 16; ++i)", "for (std::uint32_t i = 0; i < 15; ++i)"),
}

C2_REL = "video_core/engines/front_instance_loop.h"
C2 = {
    # The four the closing (docs/ocarina-walk-design.md 38 and 41.1) names.
    "c2-first-keeps-loop": ("""            if (draw.instance_id == Maxwell3D::Regs::Draw::InstanceId::First) {
                instance_loop = false;
            } else if""", """            if (draw.instance_id == Maxwell3D::Regs::Draw::InstanceId::First) {
            } else if"""),
    "c2-end-skipped-outside-loop": ("""            if (!instance_loop) {
                return false; // Outside the loop DrawEnd draws
            }
""", ""),
    "c2-skip-different-value": ("return shadow_kept && current == value && !sink_pending;",
                                "return shadow_kept && !sink_pending;"),
    "c2-reset-keeps-loop": ("""        instance_loop = false;
        sink_pending = true;""", "        sink_pending = true;"),
    # More of the invariant.
    "c2-inline-keeps-loop": ("""            instance_loop = false;
            break;
        default:""", """            break;
        default:"""),
    "c2-skip-with-sink-pending": ("return shadow_kept && current == value && !sink_pending;",
                                  "return shadow_kept && current == value;"),
    "c2-skip-shadow-changed": ("return shadow_kept && current == value && !sink_pending;",
                               "return current == value && !sink_pending;"),
    "c2-direct-write-not-in-sink": ("sink_pending = !from_macro;", "sink_pending = false;"),
    # docs/native-shader-gaps.md S16.37: the policy front_instance_loop=off.
    "c2-policy-ignored": ("if (skipping && Skips(method, value, current, shadow_kept)) {",
                          "if (Skips(method, value, current, shadow_kept)) {"),
    "c2-policy-cleared-by-reset": ("        instance_loop = false;\n        sink_pending = true;\n    }",
                                   "        instance_loop = false;\n        sink_pending = true;\n        skipping = true;\n    }"),
}

DT_REL = "video_core/texture_cache/descriptor_table.h"
DT = {
    # V2.1 (docs/speed-round.md): the deferred clear of Invalidate.
    "dt-read-skips-clear": ("""        if (invalidated) [[unlikely]] {
            std::ranges::fill(read_descriptors, 0);
            invalidated = false;
        }
""", ""),
    "dt-invalidate-noop": ("    void Invalidate() noexcept {\n        invalidated = true;\n    }",
                           "    void Invalidate() noexcept {\n    }"),
    "dt-isread-ignores-mark": ("        return !invalidated && index / 64 < read_descriptors.size() &&",
                               "        return index / 64 < read_descriptors.size() &&"),
    "dt-read-keeps-mark": ("            std::ranges::fill(read_descriptors, 0);\n            invalidated = false;",
                           "            std::ranges::fill(read_descriptors, 0);"),
}

VDI_REL = "video_core/texture_cache/view_descriptor_index.h"
VDI = {
    # V2.1 (docs/speed-round.md): the reverse index against the scan it replaces.
    "vdi-touches-inactive-channels": ("""                if (std::ranges::find(active_channels, channel) == active_channels.end()) {
                    continue;
                }
""", ""),
    "vdi-erases-other-view": ("it != map.end() && it->second == removed", "it != map.end()"),
    "vdi-keeps-forgotten-views": ("            refs.erase(found);\n", ""),
    "vdi-record-dropped": ("        refs[view].emplace_back(channel, descriptor);", "        (void)refs[view];"),
    "vdi-first-record-only": ("            for (const auto& [channel, descriptor] : found->second) {",
                              "            for (const auto& [channel, descriptor] : std::span{found->second}.first(1)) {"),
}


def run(argv):
    known = set(CQ4) | set(CQ5) | set(C2) | set(DT) | set(VDI)
    unknown = set(argv) - known
    if unknown:
        print(f"EXECUTOR ERROR: unknown mutation: {unknown}", file=sys.stderr)
        return 2
    picked4 = [a for a in argv if a in CQ4]
    picked5 = [a for a in argv if a in CQ5]
    picked2 = [a for a in argv if a in C2]
    pickeddt = [a for a in argv if a in DT]
    pickedvdi = [a for a in argv if a in VDI]
    if not argv or picked4:
        code = header_mutants.main(ROOT, ROOT / "src" / CQ4_REL, CQ4_REL,
                                   ROOT / "src/tests/common/page_filtered_range_set.cpp", "[page-filtered-range-set]",
                                   CQ4, OUT / "cq4", "cq4 mutants", picked4)
        if code != 0:
            return code
    fmt_inc = None
    if not argv or picked5 or picked2 or pickeddt or pickedvdi:
        fmt_inc = subprocess.run(["sh", str(HERE / "fmt.sh")], check=True, capture_output=True,
                                 text=True).stdout.strip()
    if not argv or picked5:
        code = header_mutants.main(ROOT, ROOT / "src" / CQ5_REL, CQ5_REL,
                                   ROOT / "src/tests/video_core/front_method_class.cpp", "[front-method-class]",
                                   CQ5, OUT / "cq5", "cq5 mutants", picked5,
                                   warnings=["-Wall", "-Wextra", "-Wno-attributes", "-Wno-unused-parameter"],
                                   extra_includes=[fmt_inc], compile_args=["-O1", "-DFMT_HEADER_ONLY"])
        if code != 0:
            return code
    if not argv or picked2:
        code = header_mutants.main(ROOT, ROOT / "src" / C2_REL, C2_REL,
                                   ROOT / "src/tests/video_core/front_instance_loop.cpp", "[front-instance-loop]",
                                   C2, OUT / "c2", "c2 mutants", picked2,
                                   warnings=["-Wall", "-Wextra", "-Wno-attributes", "-Wno-unused-parameter"],
                                   extra_includes=[fmt_inc], compile_args=["-O1", "-DFMT_HEADER_ONLY"])
        if code != 0:
            return code
    if not argv or pickeddt:
        code = header_mutants.main(ROOT, ROOT / "src" / DT_REL, DT_REL,
                                   ROOT / "src/tests/video_core/descriptor_table.cpp", "[descriptor-table]",
                                   DT, OUT / "dt", "dt mutants", pickeddt,
                                   warnings=["-Wall", "-Wextra", "-Wno-attributes", "-Wno-unused-parameter"],
                                   extra_includes=[fmt_inc], compile_args=["-O1", "-DFMT_HEADER_ONLY"])
        if code != 0:
            return code
    if not argv or pickedvdi:
        code = header_mutants.main(ROOT, ROOT / "src" / VDI_REL, VDI_REL,
                                   ROOT / "src/tests/video_core/view_descriptor_index.cpp", "[view-descriptor-index]",
                                   VDI, OUT / "vdi", "vdi mutants", pickedvdi,
                                   warnings=["-Wall", "-Wextra", "-Wno-attributes", "-Wno-unused-parameter"],
                                   extra_includes=[fmt_inc], compile_args=["-O1", "-DFMT_HEADER_ONLY"])
        if code != 0:
            return code
    return 0


if __name__ == "__main__":
    sys.exit(run(sys.argv[1:]))
