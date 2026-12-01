#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Cloud approximation of the MSVC warnings that this project turns into errors (/we in src/CMakeLists.txt and the
# per-target lists), using clang -fsyntax-only on the lines changed since a base commit. It exists so that most of the
# "fix for MSVC" commits never reach the user's Windows build. It is a filter, not a proof: see README.md for what it
# cannot see. Every file it could not check is printed, never skipped in silence.
#
# Usage: sh tools/msvc-check/run.sh <base-commit> [--all-lines] [-- file ...]
# Env:   MSVC_CHECK_OUT   work directory for fetched headers (default ${TMPDIR:-/tmp}/msvc-check)
# Needs: clang++ (18 tested), Python 3, curl, and the system Boost/Catch2 headers for files that use them.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${MSVC_CHECK_OUT:-"${TMPDIR:-/tmp}/msvc-check"}
inc="$out/include"
mkdir -p "$inc"

# Header-only dependencies, pinned to the versions of cpmfile.json, fetched once file by file (archive downloads are
# refused by the session proxy). A failed fetch is reported; files that need it end up as "not checked".
fetch() { # <repo/tag/path> <destination relative to $inc>
    [ -f "$inc/$2" ] && return 0
    mkdir -p "$(dirname "$inc/$2")"
    curl -sS -f -m 60 -o "$inc/$2" "https://raw.githubusercontent.com/$1" 2>/dev/null ||
        { rm -f "$inc/$2"; echo "msvc-check: could not fetch $1" >&2; }
}
for f in args.h base.h chrono.h color.h compile.h core.h format-inl.h format.h os.h ostream.h printf.h ranges.h std.h xchar.h; do
    fetch "fmtlib/fmt/12.1.0/include/fmt/$f" "fmt/$f"
done
# vulkan_wayland.h and vulkan_xlib.h: vulkan_wrapper.h includes them on Linux, so every vk_* file needs them.
for f in vulkan.h vulkan_core.h vk_platform.h vulkan_wayland.h vulkan_xlib.h; do
    fetch "KhronosGroup/Vulkan-Headers/v1.4.345/include/vulkan/$f" "vulkan/$f"
done
for f in vulkan_video_codecs_common.h vulkan_video_codec_h264std.h vulkan_video_codec_h264std_decode.h \
         vulkan_video_codec_h264std_encode.h vulkan_video_codec_h265std.h vulkan_video_codec_h265std_decode.h \
         vulkan_video_codec_h265std_encode.h vulkan_video_codec_av1std.h vulkan_video_codec_av1std_decode.h \
         vulkan_video_codec_av1std_encode.h vulkan_video_codec_vp9std.h vulkan_video_codec_vp9std_decode.h; do
    fetch "KhronosGroup/Vulkan-Headers/v1.4.345/include/vk_video/$f" "vk_video/$f"
done
fetch "GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator/v3.3.0/include/vk_mem_alloc.h" "vk_mem_alloc.h"
fetch "eden-emulator/sirit/v1.0.5/include/sirit/sirit.h" "sirit/sirit.h"
# common/httplib.h includes <httplib.h> (TLS through the system OpenSSL headers, libssl-dev).
fetch "yhirose/cpp-httplib/v0.46.0/httplib.h" "httplib.h"
for f in spirv.hpp11 spirv.h GLSL.std.450.h; do
    fetch "KhronosGroup/SPIRV-Headers/vulkan-sdk-1.4.341.0/include/spirv/unified1/$f" "spirv/unified1/$f"
done

# libopus, at the commit cpmfile.json pins (xiph/opus a3f0ec02b3); the source files include <opus.h> through the
# include/ folder the Opus target exports, so the headers go to the include root.
for f in opus.h opus_defines.h opus_types.h opus_multistream.h; do
    fetch "xiph/opus/a3f0ec02b3/include/$f" "$f"
done

exec python3 "$here/check.py" --root "$root" --include "$inc" "$@"
