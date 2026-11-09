# SPDX-License-Identifier: GPL-3.0-or-later
"""7.5.13 mutations of the publication sections and of the atomic flags; the shared executor accepts only normal
CHECK/REQUIRE failures (a signal or an unexpected exception is an executor error, a survivor exits 1).
Usage: python3 -I mutants.py [mutation-name...]"""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools/common"))
import header_mutants
TEST = ROOT / "src/tests/video_core/query_publication.cpp"
OUT = Path(os.environ.get("QUERY_PUBLICATION_MUTANTS_OUT", "/tmp/query-publication-mutants"))
PUB = "video_core/query_cache/query_publication.h"
BASE = "video_core/query_cache/query_base.h"
SECTION = """    std::scoped_lock lock{mutex};
    if (True(query.flags & (QueryFlagBits::IsRewritten | QueryFlagBits::IsInvalidated))) {
        return false;
    }
    Hook::AfterDecision();
    write();
    return true;"""
GROUPS = {
    PUB: {
        # R1 decides under no lock and writes under it: R2 can publish in between (the 7.5.12 interleaving).
        "decision-outside-lock": (SECTION, """    if (True(query.flags & (QueryFlagBits::IsRewritten | QueryFlagBits::IsInvalidated))) {
        return false;
    }
    Hook::AfterDecision();
    std::scoped_lock lock{mutex};
    write();
    return true;"""),
        "deferred-ignores-rewritten": ("True(query.flags & (QueryFlagBits::IsRewritten | QueryFlagBits::IsInvalidated))",
                                       "True(query.flags & QueryFlagBits::IsInvalidated)"),
        "deferred-ignores-invalidated": ("True(query.flags & (QueryFlagBits::IsRewritten | QueryFlagBits::IsInvalidated))",
                                         "True(query.flags & QueryFlagBits::IsRewritten)"),
        "early-entry-not-erased": ("        sub_container.erase(it);\n", ""),
        "early-older-not-marked": ("                old_query->flags |= QueryFlagBits::IsRewritten;\n", ""),
        "early-ignores-map": ("    if (page_it != cached_queries.end()) {", "    if (false && page_it != cached_queries.end()) {"),
        "suppressed-skips-accumulation": ("    streamer.SetAccumulationValue(query.value);\n    if (early) {",
                                          "    if (early) {\n        streamer.SetAccumulationValue(query.value);"),
        "not-final-accumulates": ("""    if (False(query.flags & QueryFlagBits::IsFinalValueSynced)) [[unlikely]] {
        return Outcome::NotFinal;
    }
""", ""),
        "invalidated-writes": ("""    if (True(query.flags & QueryFlagBits::IsInvalidated)) {
        return Outcome::Invalidated;
    }
""", ""),
        "early-path-never-taken": ("    if (early) {\n        PublishEarly", "    if (false) {\n        PublishEarly"),
    },
    BASE: {
        # A load/store pair instead of one RMW loses a bit another thread sets in between.
        "flags-or-not-atomic": ("bits.fetch_or(static_cast<u32>(value), std::memory_order_acq_rel);",
                                "bits.store(bits.load(std::memory_order_relaxed) | static_cast<u32>(value), std::memory_order_relaxed);"),
    },
}
if __name__ == "__main__":
    names = set(sys.argv[1:])
    known = {m for g in GROUPS.values() for m in g}
    if names - known:
        print(f"EXECUTOR ERROR: unknown: {names - known}", file=sys.stderr)
        raise SystemExit(2)
    for rel, mutations in GROUPS.items():
        sel = [m for m in mutations if not names or m in names]
        if not sel:
            continue
        code = header_mutants.main(ROOT, ROOT / "src" / rel, rel, TEST, "[query-publication]", mutations,
                                   OUT / Path(rel).stem, "7.5.13 " + Path(rel).name, sel,
                                   warnings=["-Wall", "-Wextra", "-Wno-unused-parameter"], compile_args=["-O2"])
        if code:
            raise SystemExit(code)
