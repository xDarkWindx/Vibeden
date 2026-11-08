# SPDX-License-Identifier: GPL-3.0-or-later
"""O1c ring mutations; the shared executor accepts only normal CHECK/REQUIRE failures."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools/common"))
import header_mutants
REL = "core/hle/service/audio/nx2_sysmix_ring.h"
MUTATIONS = {
    "filled-no-modulo": ("return (write + capacity - read) % capacity;", "return write - read;"),
    "free-off-by-one": ("return capacity - 1 - filled;", "return capacity - filled;"),
    "indices-allow-capacity": ("write < capacity && read < capacity", "write <= capacity && read <= capacity"),
    "split-never-wraps": ("std::min(count, capacity - read)", "count"),
    "buffer-wrap-unchecked": (" && buffer + size >= buffer", ""),
    "buffer-size-unchecked": ("size >= MinBufferSize", "size > 0"),
    "buffer-align-unchecked": (" && (buffer % 4) == 0", ""),
    "open-forgets-empty-slot": ("u64{Capacity(frames)} * channels", "u64{frames} * channels"),
    "open-frames-unbounded": ("frames > MaxFrames || ", ""),
    "open-channels-unbounded": (" || channels > MaxChannels", ""),
    "data-offset-flag-ignored": ("(open_flags & 1)", "(open_flags & 2)"),
    "owed-drops-fraction": ("accumulator -= owed;", "accumulator = 0;"),
    "float-scale": ("* 32768.0f;", "* 32767.0f;"),
    # Poison nonfinite inputs with a finite nonzero sample: unlike replacing the guard
    # with true, this cannot turn NaN-to-integer UB into accidental assertion coverage.
    "float-nonfinite-kept": ("std::isfinite(value)", "std::isfinite(value) || (value = 0.5f, true)"),
    "mono-not-duplicated": ("(channels == 1 ? 0 : channel)", "channel"),
    "output-sample-rate-any": (" && sample_rate == 48000", ""),
    "props-zero-channels": ("put32(0x108, DeviceChannels);", "put32(0x108, 0);"),
    "props-zero-device-id": ("put32(0x220, DeviceId);", "put32(0x220, 0);"),
    "props-not-cleared": ("    block.fill(0);", ""),
    "name-unterminated": ("std::min(requested_name.size(), NameSize - 1)", "std::min(requested_name.size(), NameSize)"),
}
if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, ROOT / "src" / REL, REL,
        ROOT / "src/tests/core/nx2_sysmix_ring.cpp", "[nx2-audio]", MUTATIONS,
        Path(os.environ.get("NX2_AUDIO_OUT", "/tmp/nx2-audio-mutants")),
        "nx2 audio mutants", sys.argv[1:], warnings=["-Wall", "-Wextra"], compile_args=["-O2"]))
