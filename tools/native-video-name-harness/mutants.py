# SPDX-License-Identifier: GPL-3.0-or-later
"""V1.1 mutations of the codec-name parser; the shared executor accepts only normal CHECK/REQUIRE failures."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools/common"))
import header_mutants
REL = "core/hle/service/am/service/native_video_codec_name.h"
MUTATIONS = {
    # The old rule: the buffer must be exactly "name\0" (size name+1).
    "exact-size-required": ("    parsed.terminated = end != buffer.end();\n",
                            "    parsed.terminated = end != buffer.end();\n    if (buffer.size() != parsed.text.size() + 1) { parsed.text = {}; }\n"),
    "first-zero-ignored": ("const auto end = std::find(buffer.begin(), buffer.end(), u8{0});", "const auto end = buffer.end();"),
    "av01-not-a-synonym": (' || parsed.text == "video/av01"', ""),
    "prefix-match": ('parsed.text == "video/vp9"', 'parsed.text.starts_with("video/vp9")'),
    "hevc-as-av1": ('parsed.text == "video/hevc"', 'parsed.text == "video/hevc") {\n        parsed.codec = VideoCodecName::Av1;\n    } else if (false'),
    "vp8-as-vp9": ('parsed.text == "video/vp8"', 'parsed.text == "video/vp8") {\n        parsed.codec = VideoCodecName::Vp9;\n    } else if (false'),
    "terminated-always": ("parsed.terminated = end != buffer.end();", "parsed.terminated = true;"),
    "control-bytes-raw": ("out += (c >= 0x20 && c < 0x7f) ? c : '.';", "out += c;"),
}
if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, ROOT / "src" / REL, REL, ROOT / "src/tests/core/native_video_codec_name.cpp",
        "[native-video-name]", MUTATIONS, Path(os.environ.get("NATIVE_VIDEO_NAME_MUTANTS_OUT", "/tmp/native-video-name-mutants")),
        "native video name mutants", sys.argv[1:], warnings=["-Wall", "-Wextra"], compile_args=["-O2"]))
