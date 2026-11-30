# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/critical-path-study.md 10.140 (U1): video_core/page_ledger.h, the one owner of the session's
per-page structures, and the begin of it in video_core/session_lifecycle.h's Reset. Mutates a COPY of the header and
runs the [page-ledger] cases of src/tests/video_core/page_ledger.cpp alone through tools/common/header_mutants.py; only
an assertion kills."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("PAGE_LEDGER_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "page-ledger-mutants"))
HEADER = ROOT / "src/video_core/page_ledger.h"
LIFECYCLE_HEADER = ROOT / "src/video_core/session_lifecycle.h"
TEST = ROOT / "src/tests/video_core/page_ledger.cpp"

MUTATIONS = {
    # The accessor of today's loose instance (a function static), not the ledger's part.
    "written-loose-instance": ("    return session_page_ledger.GpuWritten();\n",
                               "    static GpuWrittenPages pages;\n    return pages;\n"),
    "reach-loose-instance": ("    return session_page_ledger.GpuReach();\n",
                             "    static GpuWrittenPages pages;\n    return pages;\n"),
    "quiet-published-loose": ("        session_quiet_pages.store(quiet, std::memory_order_release);",
                              "        session_quiet_pages.store(new QuietPages(), std::memory_order_release);"),
    "owner-published-loose": ("session_owner_quiet_pages[i].store(quiet_owners[i], std::memory_order_release);",
                              "session_owner_quiet_pages[i].store(new QuietPages(), std::memory_order_release);"),
    "begin-keeps-written": ("        gpu_written.Clear();\n", ""),
    "begin-keeps-reach": ("        gpu_reach.Clear();\n", ""),
    "begin-keeps-mirror": ("            clear_mirror(*mirror);\n            mirror_fresh = true;",
                           "            mirror_fresh = true;"),
    "begin-keeps-marks": ("        delete marks;\n        marks = nullptr;\n", ""),
    "begin-keeps-quiet": ("            ClearQuiet();\n            quiet_fresh = true;", "            quiet_fresh = true;"),
    "clear-quiet-skips-owners": ("            owner->Clear();\n", "            (void)owner;\n"),
    "publish-never-clears": ("        } else if (!quiet_fresh) {\n            ClearQuiet();",
                             "        } else if (!quiet_fresh) {\n            (void)0;"),
    "attach-always-clears": ("        } else if (!mirror_fresh) {", "        } else if (true) {"),
}

LIFECYCLE_MUTATIONS = {
    "reset-begins-no-ledger": ("                begin(*ledger);\n", "                (void)ledger;\n"),
}

if __name__ == "__main__":
    names = sys.argv[1:]
    lifecycle_names = [name for name in names if name in LIFECYCLE_MUTATIONS]
    header_names = [name for name in names if name not in LIFECYCLE_MUTATIONS]
    status = 0
    if not names or header_names:
        status = header_mutants.main(ROOT, HEADER, "video_core/page_ledger.h", TEST, "[page-ledger]", MUTATIONS, OUT,
                                     "page-ledger mutants", header_names)
    if status == 0 and (not names or lifecycle_names):
        status = header_mutants.main(ROOT, LIFECYCLE_HEADER, "video_core/session_lifecycle.h", TEST, "[page-ledger]",
                                     LIFECYCLE_MUTATIONS, OUT.parent / (OUT.name + "-lifecycle"),
                                     "page-ledger lifecycle mutants", lifecycle_names)
    sys.exit(status)
