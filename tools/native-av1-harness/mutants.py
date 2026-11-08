# SPDX-License-Identifier: GPL-3.0-or-later
"""AV1 value/metadata sensitivity, on the common assertion-only Catch2 executor."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/common"))
import header_mutants
PKG = Path(os.environ["NATIVE_AV1_FFMPEG"])
OUT = Path(os.environ.get("NATIVE_AV1_MUTANTS_OUT", "/tmp/native-av1-mutants"))
BASE = "video_core/host1x/"
GROUPS = {
    "native_av1_frame.h": {
        "nv12-swapped-chroma": ("src[x * 2 + plane - 1]", "src[x * 2 + 2 - plane]"),
        "no-stride-validation": ("u64(stride < 0 ? -stride : stride) < row_bytes", "false"),
        "wrong-matrix": ("frame.matrix = static_cast<u32>(source.colorspace);", "frame.matrix = 0;"),
        "range-dropped": ("frame.full_range = source.color_range == AVCOL_RANGE_JPEG || source.format == AV_PIX_FMT_YUVJ420P;", "frame.full_range = false;"),
    },
    "native_av1_decoder.h": {
        "default-is-ffmpeg": ('if (value.empty() || value == "gav1") return NativeAv1Backend::Gav1;',
                              'if (value.empty() || value == "gav1") return NativeAv1Backend::Ffmpeg;'),
    },
    "native_av1_decoder.cpp": {
        "timestamp-changed": ("result.timestamp = stamp.timestamp;", "result.timestamp = stamp.timestamp + 1;"),
        "reset-does-not-flush": ("if (impl->open) avcodec_flush_buffers(impl->context);", "/* mutation: keep EOF state */"),
        "hardware-unavailable-without-reason": ('impl->Fail(hardware ? "AV1 hardware decoder/device unavailable" : "FFmpeg has no libdav1d decoder");', 'impl->Fail("");'),
    },
}
if __name__ == "__main__":
    if len(sys.argv) != 1:
        raise SystemExit("usage: mutants.py (runs all eight mutations)")
    for file, mutations in GROUPS.items():
        rel = BASE + file
        code = header_mutants.main(ROOT, ROOT / "src" / rel, rel,
            ROOT / "src/tests/video_core/native_av1.cpp", "[native-av1]", mutations,
            OUT / file, "native AV1 " + file, [], warnings=["-Wall", "-Wextra"],
            extra_includes=[PKG / "include"], compile_args=["-O2", "-include", BASE + "native_av1_decoder.cpp"],
            link_args=["-Wl,--start-group", *[str(PKG / "lib" / ("lib" + x + ".a")) for x in
                ("avcodec", "avutil", "swresample")], "-Wl,--end-group", "-l:libva.so.2", "-l:libva-drm.so.2",
                "-l:libva-x11.so.2", "-l:libX11.so.6", "-l:libdrm.so.2", "-l:libz.so.1", "-lm", "-ldl"])
        if code: raise SystemExit(code)
