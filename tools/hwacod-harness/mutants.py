#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutations of the hwacod wire checks, batch state and batch decoder. Each one is applied to the real source, the
-O2 build of run.sh runs, and the mutant counts as killed only when it compiles and a Catch2 case fails; the source is
restored after every mutant, also on an error.

  python3 -I tools/hwacod-harness/mutants.py
"""
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PROTOCOL = "src/core/hle/service/audio/hardware_audio_codec_protocol.cpp"
BATCH = "src/audio_core/opus/batch_decoder.cpp"
MUTATIONS = {
    "copy-handle-count-ignored": (PROTOCOL, " &&\n                     handles.num_handles_to_copy == shape.copy_handles, ResultInvalidHandle);",
                                  ", ResultInvalidHandle);"),
    "parameter-buffer-any-size": (PROTOCOL, "R_UNLESS(x.Size() == 0x120, ResultInvalidArgument);", ""),
    "sfci-magic-ignored": (PROTOCOL, "words[offset] == 0x49434653 && ", ""),
    # The rate check of ParseParameters is dominated by the one of HostDecoder::RequiredBytes, which it returns at the
    # end with the same result: mutating only the first is equivalent (it survives), so the mutant is the second.
    "required-bytes-sample-rate-any": (BATCH, "std::ranges::find(SampleRates, config.rate) != SampleRates.end()",
                                       "config.rate > 0"),
    "duration-any": (PROTOCOL, "micros == 2500 || micros == 5000", "micros >= 0 || micros == 5000"),
    "transfer-regions-may-overlap": (PROTOCOL, "R_UNLESS(!Overlaps(offset, size, transfer_regions[j].first, transfer_regions[j].second),",
                                     "R_UNLESS(true || !Overlaps(offset, size, transfer_regions[j].first, transfer_regions[j].second),"),
    "reclaim-count-unchecked": (PROTOCOL, "R_UNLESS(count == consumed, ResultInvalidArgument);", ""),
    "task-io-reused": (PROTOCOL, "R_UNLESS(!Leases()[task.io].occupied && !seen[task.io], ResultBufferCountReached);", ""),
    "reset-ignored": (BATCH, "    if (reset) {", "    if (false && reset) {"),
    "frame-limit-ignored": (BATCH, "std::min<size_t>(config.frame_samples, output.size() / config.channels)",
                            "(output.size() / config.channels)"),
}


def main():
    out = Path(os.environ.get("HWACOD_OUT", "/tmp/hwacod-mutants"))
    env = dict(os.environ, HWACOD_BUILDS="o2", HWACOD_OUT=str(out))
    killed = 0
    for name, (rel, old, new) in MUTATIONS.items():
        path = ROOT / rel
        original = path.read_text()
        if original.count(old) != 1:
            print(f"{name}: the text to mutate is not in {rel} exactly once")
            return 2
        try:
            path.write_text(original.replace(old, new))
            run = subprocess.run(["sh", str(ROOT / "tools/hwacod-harness/run.sh")], env=env,
                                 capture_output=True, text=True)
        finally:
            path.write_text(original)
        text = run.stdout + run.stderr
        if run.returncode != 0 and "failed" in text and "test cases" in text:
            killed += 1
            print(f"{name}: killed")
        elif run.returncode != 0:
            print(f"{name}: did not build or crashed (not a kill)\n{text[-2000:]}")
            return 1
        else:
            print(f"{name}: SURVIVED")
    print(f"hwacod mutants: {killed} of {len(MUTATIONS)} killed")
    return 0 if killed == len(MUTATIONS) else 1


if __name__ == "__main__":
    sys.exit(main())
