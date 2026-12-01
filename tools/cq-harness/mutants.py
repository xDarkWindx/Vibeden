# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check of CQ4 (common/page_filtered_range_set.h) and CQ5 (video_core/engines/front_method_class.h),
docs/perf-ledger.md 9.2, and of C-2 (video_core/engines/front_instance_loop.h, docs/ocarina-walk-design.md 38 and
41.1), of the macro back-writable methods (video_core/engines/macro_back_writable.h), of V2.1 (video_core/texture_cache/descriptor_table.h and view_descriptor_index.h, docs/speed-round.md), and of DC3-F1
(video_core/texture_cache/image_info.h, docs/critical-path-study.md 10.171 item 3), on the shared executor (tools/common/header_mutants.py). Only a normal CHECK/REQUIRE failure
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


FSN_REL = "video_core/engines/front_sim_note.h"
FSN = {
    # MD-0 (docs/draw-path-plan.md 14.1): what the front notes about the guest memory of an executable 3D method.
    "fsn-offset-after-the-increment": (" - std::uint64_t{words} * sizeof(std::uint32_t);\n", ";\n"),
    "fsn-offset-back-one-word": ("regs[MAXWELL3D_REG_INDEX(const_buffer.offset)] - std::uint64_t{words} * sizeof(std::uint32_t)",
                                 "regs[MAXWELL3D_REG_INDEX(const_buffer.offset)] - sizeof(std::uint32_t)"),
    "fsn-upload-first-word-only": ("for (std::uint32_t word = 0; word < words; ++word) {", "for (std::uint32_t word = 0; word < 1; ++word) {"),
    "fsn-buffer-address-low-only": ("std::uint64_t address = (std::uint64_t{regs[MAXWELL3D_REG_INDEX(const_buffer.address_high)]} << 32) |",
                                    "std::uint64_t address = (std::uint64_t{0} << 32) |"),
    "fsn-report-address-low-only": ("sink.Report((std::uint64_t{regs[MAXWELL3D_REG_INDEX(report_semaphore.address_high)]} << 32) |",
                                    "sink.Report((std::uint64_t{0} << 32) |"),
    "fsn-buffer-15-is-not-an-upload": ("method < cb_data + 16", "method < cb_data + 15"),
    "fsn-draw-class-inverted": ("(FrontMethodClass::Of(method) & FrontMethodClass::OutsideDrawManager) == 0",
                                "(FrontMethodClass::Of(method) & FrontMethodClass::OutsideDrawManager) != 0"),
    "fsn-report-is-a-draw": ("        sink.Report((std::uint64_t{regs[MAXWELL3D_REG_INDEX(report_semaphore.address_high)]} << 32) |\n"
                             "                        regs[MAXWELL3D_REG_INDEX(report_semaphore.address_low)],\n                    position);",
                             "        sink.Draw(position);"),
    "fsn-launch-dma-not-noted": ("method == MAXWELL3D_REG_INDEX(launch_dma) || ", ""),
    "fsn-inline-data-not-noted": (" || method == MAXWELL3D_REG_INDEX(inline_data)", ""),
    "fsn-unranged-is-a-draw": ("        sink.Unranged(position);\n    } else if (method == MAXWELL3D_REG_INDEX(wait_for_idle))", "        sink.Draw(position);\n    } else if (method == MAXWELL3D_REG_INDEX(wait_for_idle))"),
    # MD (docs/draw-path-plan.md 14.3): the same classification for the mechanism, with the values.
    "fsn-md-value-of-the-wrong-word": ("values != nullptr ? values[word] : 0", "values != nullptr ? values[words - 1 - word] : 0"),
    "fsn-md-value-lost": ("mechanism.NoteUpload(env, address, value, position);", "mechanism.NoteUpload(env, address, 0, position);"),
    "fsn-md-wait-for-idle-not-noted": ("    } else if (method == MAXWELL3D_REG_INDEX(wait_for_idle)) {\n        sink.HostWait(position);\n    }", "    }"),
    "fsn-md-host-wait-ignored": ("void HostWait(std::uint64_t) { mechanism.NoteHostWait(VideoCommon::MacroReadSim::Source::HostWait3DIdle); }", "void HostWait(std::uint64_t) {}"),
    "fsn-md-draw-drops-the-snapshots": ("void Draw(std::uint64_t) {} // draws do not drop", "void Draw(std::uint64_t position) { mechanism.NoteUnranged(position); } // draws do not drop"),
    "fsn-md-report-of-four-bytes": ("mechanism.NoteWrite(env, address, 16, position);", "mechanism.NoteWrite(env, address, 4, position);"),
    "fsn-md-unranged-ignored": ("void Unranged(std::uint64_t position) {\n        mechanism.NoteUnranged(position, VideoCommon::MacroReadSim::Source::Inline3D);\n    }", "void Unranged(std::uint64_t) {}"),
    "fsn-sim-sink-wait-noted": ("    void HostWait(std::uint64_t) {}\n};", "    void HostWait(std::uint64_t position) { sim.NoteUnranged(position); }\n};"),
}


# The 3D methods a macro run on the split's back may write (video_core/engines/macro_back_writable.h, FrontRunOnBack).
MBW_REL = "video_core/engines/macro_back_writable.h"
MBW = {
    "mbw-wait-for-idle-back-only": ("    MAXWELL3D_REG_INDEX(tiled_cache_barrier),\n};", "    MAXWELL3D_REG_INDEX(wait_for_idle),\n};"),
    "mbw-const-buffer-offset-allowed": ("method - const_buffer < 4", "method - const_buffer < 3"),
    "mbw-report-allowed": ("method - report < 4 || ", ""),
    "mbw-upload-allowed": (" || method - upload < upload_end - upload", ""),
    "mbw-logic-op-allowed": ("    MAXWELL3D_REG_INDEX(logic_op.enable),\n};", "    MAXWELL3D_REG_INDEX(load_mme.start_address_ptr),\n};"),
    "mbw-dma-read-allowed": ("method >= 0x156 && method <= 0x15a", "method >= 0x158 && method <= 0x15a"),
    "mbw-macro-range-allowed": ("    if (method >= Maxwell3D::Regs::NUM_REGS) {\n        return false;", "    if (method >= Maxwell3D::Regs::NUM_REGS) {\n        return true;"),
    "mbw-every-executable-allowed": ("        return false;\n    }\n    for (const std::uint32_t tracked", "        return true;\n    }\n    for (const std::uint32_t tracked"),
}

# DC3-F1 (docs/critical-path-study.md 10.171 item 3): the TIC entry the texture cache and a posted dispatch read.
TEI_REL = "video_core/texture_cache/image_info.h"
TEI = {
    # The one 10.171 names: read the raw entry (the layer base bits stay on a native title).
    "tei-reads-raw-entry": ("    if (native) {\n        entry.layer_base_0_2", "    if (false) {\n        entry.layer_base_0_2"),
    # More of the rule.
    "tei-keeps-high-layer-bits": ("        entry.layer_base_3_7.Assign(0);\n", ""),
    "tei-no-layer-offset": ("    return config.Address() - layer_offset;", "    return config.Address();"),
    "tei-buffer-offset": ("    if (buffer) {\n        return config.Address();\n    }\n", ""),
}


def run(argv):
    known = set(CQ4) | set(CQ5) | set(C2) | set(DT) | set(VDI) | set(FSN) | set(MBW) | set(TEI)
    unknown = set(argv) - known
    if unknown:
        print(f"EXECUTOR ERROR: unknown mutation: {unknown}", file=sys.stderr)
        return 2
    picked4 = [a for a in argv if a in CQ4]
    picked5 = [a for a in argv if a in CQ5]
    picked2 = [a for a in argv if a in C2]
    pickeddt = [a for a in argv if a in DT]
    pickedvdi = [a for a in argv if a in VDI]
    pickedfsn = [a for a in argv if a in FSN]
    pickedmbw = [a for a in argv if a in MBW]
    pickedtei = [a for a in argv if a in TEI]
    if not argv or picked4:
        code = header_mutants.main(ROOT, ROOT / "src" / CQ4_REL, CQ4_REL,
                                   ROOT / "src/tests/common/page_filtered_range_set.cpp", "[page-filtered-range-set]",
                                   CQ4, OUT / "cq4", "cq4 mutants", picked4)
        if code != 0:
            return code
    fmt_inc = None
    if not argv or picked5 or picked2 or pickeddt or pickedvdi or pickedfsn or pickedmbw or pickedtei:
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
    if not argv or pickedfsn:
        code = header_mutants.main(ROOT, ROOT / "src" / FSN_REL, FSN_REL,
                                   ROOT / "src/tests/video_core/front_sim_note.cpp", "[front-sim-note]",
                                   FSN, OUT / "fsn", "fsn mutants", pickedfsn,
                                   warnings=["-Wall", "-Wextra", "-Wno-attributes", "-Wno-unused-parameter"],
                                   extra_includes=[fmt_inc], compile_args=["-O1", "-DFMT_HEADER_ONLY"])
        if code != 0:
            return code
    if not argv or pickedmbw:
        code = header_mutants.main(ROOT, ROOT / "src" / MBW_REL, MBW_REL,
                                   ROOT / "src/tests/video_core/front_method_class.cpp", "[macro-back-writable]",
                                   MBW, OUT / "mbw", "mbw mutants", pickedmbw,
                                   warnings=["-Wall", "-Wextra", "-Wno-attributes", "-Wno-unused-parameter"],
                                   extra_includes=[fmt_inc], compile_args=["-O1", "-DFMT_HEADER_ONLY"])
        if code != 0:
            return code
    if not argv or pickedtei:
        code = header_mutants.main(ROOT, ROOT / "src" / TEI_REL, TEI_REL,
                                   ROOT / "src/tests/video_core/texture_entry_image.cpp", "[texture-entry-image]",
                                   TEI, OUT / "tei", "tei mutants", pickedtei,
                                   warnings=["-Wall", "-Wextra", "-Wno-attributes", "-Wno-unused-parameter"],
                                   extra_includes=[fmt_inc], compile_args=["-O1", "-DFMT_HEADER_ONLY"])
        if code != 0:
            return code
    return 0


if __name__ == "__main__":
    sys.exit(run(sys.argv[1:]))
