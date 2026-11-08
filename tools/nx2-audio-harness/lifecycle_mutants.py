# SPDX-License-Identifier: GPL-3.0-or-later
"""Lifecycle sensitivity of the complete production services, using deterministic collaborators."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools/common"))
import header_mutants
REL = "core/hle/service/audio/nx2_audio_services.h"
MUTATIONS = {
    "child-does-not-retain-parent": ("user_session{std::move(user_session_)}", "user_session{}"),
    "timer-not-unscheduled": ("system.CoreTiming().UnscheduleEvent(drain_timer);", "/* mutation: leave timer scheduled */"),
    "child-not-unlisted": ("streams->streams.erase(stream->id);", "/* mutation: leave stale stream in list */"),
}
if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, ROOT / "src" / REL, REL, HERE / "lifecycle.cpp",
        "[nx2-audio-lifecycle]", MUTATIONS, Path(os.environ.get("NX2_AUDIO_LIFECYCLE_MUTANTS_OUT",
        "/tmp/nx2-audio-lifecycle-mutants")), "nx2 audio lifecycle mutants", sys.argv[1:],
        warnings=["-Wall", "-Wextra"], extra_includes=[HERE / "fakes"], compile_args=["-O2"]))
