# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check of CQ4 (common/page_filtered_range_set.h) and CQ5 (video_core/engines/front_method_class.h),
docs/perf-ledger.md 9.2, on the shared executor (tools/common/header_mutants.py). Only a normal CHECK/REQUIRE failure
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


def run(argv):
    known = set(CQ4) | set(CQ5)
    unknown = set(argv) - known
    if unknown:
        print(f"EXECUTOR ERROR: unknown mutation: {unknown}", file=sys.stderr)
        return 2
    picked4 = [a for a in argv if a in CQ4]
    picked5 = [a for a in argv if a in CQ5]
    if not argv or picked4:
        code = header_mutants.main(ROOT, ROOT / "src" / CQ4_REL, CQ4_REL,
                                   ROOT / "src/tests/common/page_filtered_range_set.cpp", "[page-filtered-range-set]",
                                   CQ4, OUT / "cq4", "cq4 mutants", picked4)
        if code != 0:
            return code
    if not argv or picked5:
        fmt_inc = subprocess.run(["sh", str(HERE / "fmt.sh")], check=True, capture_output=True,
                                 text=True).stdout.strip()
        code = header_mutants.main(ROOT, ROOT / "src" / CQ5_REL, CQ5_REL,
                                   ROOT / "src/tests/video_core/front_method_class.cpp", "[front-method-class]",
                                   CQ5, OUT / "cq5", "cq5 mutants", picked5,
                                   warnings=["-Wall", "-Wextra", "-Wno-attributes", "-Wno-unused-parameter"],
                                   extra_includes=[fmt_inc], compile_args=["-O1", "-DFMT_HEADER_ONLY"])
        if code != 0:
            return code
    return 0


if __name__ == "__main__":
    sys.exit(run(sys.argv[1:]))
