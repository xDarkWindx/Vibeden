#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Cloud compile check of the Qt frontend (src/yuzu): g++ -fsyntax-only of whole translation units against the repo's
# own include layout and the Qt 6 development packages of the distribution. msvc-check skips the Qt files by design, so
# without this tool a Qt change reaches the user's Windows MSVC build uncompiled. It is a filter, not a proof: see
# README.md for what it cannot see. Nothing is skipped in silence: a missing package, a failed fetch or a failed uic
# run stops the tool with exit 2, and every file ends as an "ok" or a "fail" line.
#
# Usage: sh tools/qt-check/run.sh [<base>] [--all] [-- file.cpp ...]
#   (no arguments)  src/yuzu/main_window.cpp and every .cpp under src/yuzu/theme and src/yuzu/game
#   <base>          that set plus every .cpp under src/yuzu changed in <base>..HEAD (deleted files ignored)
#   --all           also every other .cpp under src/yuzu (breakpad.cpp excepted, it is printed as skipped)
#   -- files        exactly these files, relative to the repository root (an empty list is an error)
# Env:   MSVC_CHECK_OUT  work directory (default ${TMPDIR:-/tmp}/msvc-check, shared with msvc-check; this tool uses
#                        its include/ for fmt and Vulkan and its qt-check/ subfolder for the rest)
#        JOBS            parallel compiles, a positive integer (default: number of cores)
# Exit:  0 every file ok; 1 at least one file failed; 2 the tool could not run (dependency, fetch, uic, arguments,
#        JOBS, an internal failure of the runner itself).
# Warnings: with clang++ on the PATH (18 tested) the compile also fails on the two MSVC errors of the project's /we
#        list that g++ cannot see the same way and that reached the user's build (2026-11-30): a local hiding a
#        member, another local or a global (C4456-C4459, clang -Wshadow) and an unused lambda capture (C5233).
#        Without clang++ it is g++ with no extra warning, and the final line says so.
# Needs: g++ (13 tested) or clang++, curl, Python 3, pkg-config and
#        apt-get install -y qt6-base-dev qt6-base-dev-tools qt6-charts-dev libsimpleini-dev nlohmann-json3-dev \
#                           libssl-dev libboost-dev
set -eu

self=$0
case $self in /*) ;; *) self=$(pwd)/$self ;; esac
here=$(CDPATH='' cd -- "$(dirname -- "$self")" && pwd)
root=$(CDPATH='' cd -- "$here/../.." && pwd)
out=${MSVC_CHECK_OUT:-"${TMPDIR:-/tmp}/msvc-check"}
inc="$out/include"          # fmt and Vulkan, the same folder and files as msvc-check
qc="$out/qt-check"          # everything else this tool fetches or generates
gen="$qc/gen"               # uic output and the dep_hashes.h stub (regenerated on every run)
logs="$qc/log"

die() { echo "qt-check: $*" >&2; exit 2; }

# ---------------------------------------------------------------------------------------------------------------
# The one place where the compile configuration lives. Keep it in step with:
#   - src/qt_common/CMakeLists.txt  target_compile_definitions(qt_common PUBLIC ...): the QT_* list is READ from there
#     (below), so it cannot drift; the lines here are the conditional ones CMake sets from options.
#   - src/yuzu/CMakeLists.txt       ENABLE_WEB_SERVICE (PRIVATE), YUZU_CRASH_DUMPS, ENABLE_UPDATE_CHECKER
#   - CMakeLists.txt                ENABLE_OPENGL (ON on Windows x86_64), ENABLE_RESHADE (ON, HAS_RESHADE comes from
#                                   src/video_core/CMakeLists.txt), YUZU_ROOM (ON, add_compile_definitions) and the
#                                   other option defaults
#   - src/CMakeLists.txt            BUILD_ID
# Every default-ON option that changes src/yuzu code is defined below; the default-OFF ones (YUZU_CRASH_DUMPS,
# ENABLE_UPDATE_CHECKER, USE_DISCORD_PRESENCE, YUZU_USE_QT_MULTIMEDIA, YUZU_USE_QT_WEB_ENGINE) are not compiled.
# ---------------------------------------------------------------------------------------------------------------
EXTRA_DEFINES='-DHAS_OPENGL -DHAS_RESHADE -DYUZU_ROOM -DENABLE_WEB_SERVICE -DBUILD_ID="x86_64" -DFMT_HEADER_ONLY'
# Include roots: src (qt_common/..., core/..., common/...), src/yuzu (the frontend's own headers), glad (vendored),
# then the folders this tool fills: uic output, frozen, SDL3, httplib, and fmt/Vulkan from the msvc-check cache.
# The cache comes first on purpose: the system fmt is version 9 and the project pins 12.
QT_PACKAGES="Qt6Widgets Qt6DBus Qt6Test Qt6Concurrent Qt6Network Qt6Charts"
# Headers the sources need from the distribution; probed before any compile so that a missing package is one
# explicit error and not 100 identical "fail" lines.
SYSTEM_HEADERS="nlohmann/json.hpp SimpleIni.h openssl/ssl.h boost/container/small_vector.hpp"

# ----- one file (internal mode, started once per file by the xargs below) -------------------------------------
if [ "${1:-}" = "--one" ]; then
    f=$2
    res="$logs/$(echo "$f" | tr '/' '_').res"
    log="$logs/$(echo "$f" | tr '/' '_').log"
    rm -f "$res"
    status=0
    # shellcheck disable=SC2086
    $QC_CXX -std=c++20 -fsyntax-only -fPIC $QC_WARN $QC_DEFINES \
        -I"$root/src" -I"$root/src/yuzu" -I"$root/externals/glad/include" -I"$gen" -I"$inc" \
        -I"$QC_FROZEN/include" -I"$QC_SDL/include" -I"$QC_HTTPLIB" $QC_QTF "$root/$f" >"$log" 2>&1 || status=$?
    if [ "$status" -eq 0 ]; then
        echo "ok   $f" >"$res"
    else
        {
            echo "fail $f"
            first=$(grep -m1 -E 'error|fatal' "$log" || true)
            [ -n "$first" ] || first="g++ exited with status $status and printed no error line"
            echo "       $first"
        } >"$res"
    fi
    exit 0
fi

# ----- arguments ----------------------------------------------------------------------------------------------
usage="usage: sh tools/qt-check/run.sh [<base>] [--all] [-- file.cpp ...]"
all=0
base=""
explicit=0
files=""
while [ "$#" -gt 0 ]; do
    case $1 in
        --all) all=1; shift ;;
        --) shift; explicit=1; files="$*"; break ;;
        -*) die "unknown argument '$1' ($usage)" ;;
        *) [ -z "$base" ] || die "more than one <base> ('$base' and '$1'; $usage)"; base=$1; shift ;;
    esac
done
if [ "$explicit" -eq 1 ]; then
    case $files in
        *[![:space:]]*) ;;
        *) die "an explicit file list was given but it is empty ($usage)" ;;
    esac
    [ "$all" -eq 0 ] || die "--all and an explicit file list do not combine"
    [ -z "$base" ] || die "<base> and an explicit file list do not combine"
fi
jobs=${JOBS:-$(nproc 2>/dev/null || echo 4)}
case $jobs in
    ''|*[!0-9]*|0|00*) die "JOBS must be a positive integer, got '$jobs'" ;;
esac

# Any other non-zero exit before the final verdict (a failed mkdir, a full disk, a `set -e` hit) is the tool failing, not
# a file: it must not read as the exit 1 of "a file failed".
verdict=0
trap 'rc=$?; if [ "$rc" -ne 0 ] && [ "$verdict" -eq 0 ] && [ "$rc" -ne 2 ]; then echo "qt-check: internal failure (status $rc)" >&2; exit 2; fi' EXIT

start=$(date +%s)
cd "$root"
for tool in g++ curl python3 pkg-config git xargs awk; do
    command -v "$tool" >/dev/null 2>&1 || die "'$tool' not found (see the Needs line of tools/qt-check/run.sh)"
done
# shellcheck disable=SC2086
pkg-config --exists $QT_PACKAGES 2>/dev/null ||
    die "Qt 6 development packages missing ($QT_PACKAGES): apt-get install -y qt6-base-dev qt6-base-dev-tools qt6-charts-dev"
for h in $SYSTEM_HEADERS; do
    # SI_NO_CONVERSION is what src/frontend_common/config.h defines before it includes SimpleIni.h.
    printf '#define SI_NO_CONVERSION 1\n#include <%s>\n' "$h" | g++ -std=c++20 -fsyntax-only -x c++ - >/dev/null 2>&1 ||
        die "system header <$h> missing: apt-get install -y libsimpleini-dev nlohmann-json3-dev libssl-dev libboost-dev"
done
uic=$(pkg-config --variable=libexecdir Qt6Core 2>/dev/null || true)/uic
[ -x "$uic" ] || uic=$(command -v uic 2>/dev/null || command -v uic-qt6 2>/dev/null || true)
[ -n "$uic" ] && [ -x "$uic" ] || die "uic not found: apt-get install -y qt6-base-dev-tools"

# ----- defines: the QT_* list of qt_common is read, not copied ------------------------------------------------
qt_defs=$(sed -n '/^target_compile_definitions(qt_common PUBLIC$/,/^)/p' src/qt_common/CMakeLists.txt |
    sed 's/#.*//' | tr -s ' \t' '\n\n' | grep '^QT_' || true)
[ -n "$qt_defs" ] || die "no QT_* definitions found in src/qt_common/CMakeLists.txt (the block layout changed; update the sed in run.sh)"
echo "$qt_defs" | grep -qx 'QT_USE_QSTRINGBUILDER' ||
    die "QT_USE_QSTRINGBUILDER is not in the qt_common PUBLIC definitions; read the CMake file and fix run.sh"
if command -v clang++ >/dev/null 2>&1; then
    QC_CXX=clang++
    QC_WARN="-Wno-nullability-completeness -Werror=shadow -Werror=unused-lambda-capture"
    QC_NOTE="clang++ with the MSVC shadowing and lambda-capture errors"
else
    QC_CXX=g++
    QC_WARN=""
    QC_NOTE="g++ without clang++: shadowing and lambda captures not checked"
fi
export QC_CXX QC_WARN
QC_DEFINES="$EXTRA_DEFINES $(echo "$qt_defs" | sed 's/^/-D/' | tr '\n' ' ')"

# ----- dependencies: pinned to cpmfile.json, fetched file by file (the session proxy refuses archives) --------
cpm() { # <package> <field>
    python3 -I -c 'import json,sys; print(json.load(open(sys.argv[1]))[sys.argv[2]][sys.argv[3]])' \
        "$root/cpmfile.json" "$1" "$2" 2>/dev/null || die "cpmfile.json has no '$1' / '$2'"
}
fetch_failed=0
# A file is trusted only when a "<file>.version" stamp next to it names the same <repo/ref/path> (so a cpmfile.json bump
# refetches) and it arrived whole: the download goes to a temporary name and is moved into place, then the stamp is
# written. A stale or half-written file therefore never survives a failed fetch; the stamp files are ignored by msvc-check.
fetch() { # <repo/ref/path> <destination file>
    if [ -s "$2" ] && [ "$(cat "$2.version" 2>/dev/null || true)" = "$1" ]; then return 0; fi
    mkdir -p "$(dirname "$2")"
    tmp="$2.part.$$"
    if curl -sS -f -m 60 --retry 2 -o "$tmp" "https://raw.githubusercontent.com/$1" 2>/dev/null && [ -s "$tmp" ]; then
        mv -f "$tmp" "$2"
        echo "$1" >"$2.version.part.$$" && mv -f "$2.version.part.$$" "$2.version"
        return 0
    fi
    rm -f "$tmp" "$2" "$2.version"
    echo "qt-check: could not fetch $1" >&2
    fetch_failed=1
}
mkdir -p "$inc" "$qc" "$gen" "$logs"

fmt_repo=$(cpm fmt repo); fmt_ver=$(cpm fmt version)
for f in args.h base.h chrono.h color.h compile.h core.h format-inl.h format.h os.h ostream.h printf.h ranges.h std.h xchar.h; do
    fetch "$fmt_repo/$fmt_ver/include/fmt/$f" "$inc/fmt/$f"
done
vk_repo=$(cpm vulkan-headers repo); vk_ver=$(cpm vulkan-headers version)
for f in vulkan.h vulkan_core.h vk_platform.h vulkan_wayland.h vulkan_xlib.h; do
    fetch "$vk_repo/$vk_ver/include/vulkan/$f" "$inc/vulkan/$f"
done
for f in vulkan_video_codecs_common.h vulkan_video_codec_h264std.h vulkan_video_codec_h264std_decode.h \
         vulkan_video_codec_h264std_encode.h vulkan_video_codec_h265std.h vulkan_video_codec_h265std_decode.h \
         vulkan_video_codec_h265std_encode.h vulkan_video_codec_av1std.h vulkan_video_codec_av1std_decode.h \
         vulkan_video_codec_av1std_encode.h vulkan_video_codec_vp9std.h vulkan_video_codec_vp9std_decode.h; do
    fetch "$vk_repo/$vk_ver/include/vk_video/$f" "$inc/vk_video/$f"
done
# VMA, Sirit and SPIRV-Headers: video_core/vulkan_common/vma.h and the shader recompiler headers that main_window.cpp
# reaches through core. Same files and destinations as msvc-check.
vma_repo=$(cpm vulkan-memory-allocator repo); vma_ver=$(cpm vulkan-memory-allocator version)
fetch "$vma_repo/$vma_ver/include/vk_mem_alloc.h" "$inc/vk_mem_alloc.h"
sirit_repo=$(cpm sirit repo); sirit_ver=$(cpm sirit version)
fetch "$sirit_repo/$sirit_ver/include/sirit/sirit.h" "$inc/sirit/sirit.h"
spv_repo=$(cpm spirv-headers repo); spv_ver=$(cpm spirv-headers version)
for f in spirv.hpp11 spirv.h GLSL.std.450.h; do
    fetch "$spv_repo/$spv_ver/include/spirv/unified1/$f" "$inc/spirv/unified1/$f"
done

# frozen (header-only, qt_common PUBLIC): the headers the frontend pulls in. A new include that is not in the list
# shows up as a "fail" with "No such file or directory": add the header here.
frozen_repo=$(cpm frozen repo); frozen_ver=$(cpm frozen version)
QC_FROZEN="$qc/frozen-$frozen_ver"
for f in map.h string.h bits/algorithms.h bits/basic_types.h bits/constexpr_assert.h bits/defines.h bits/elsa.h \
         bits/exceptions.h bits/hash_string.h bits/mpl.h bits/version.h; do
    fetch "$frozen_repo/$frozen_ver/include/frozen/$f" "$QC_FROZEN/include/frozen/$f"
done
# SDL3 (the public headers; the input code of the frontend includes <SDL3/SDL.h>), same rule.
sdl_repo=$(cpm sdl3 repo); sdl_ver=$(cpm sdl3 version)
QC_SDL="$qc/sdl3-$sdl_ver"
for f in SDL.h SDL_assert.h SDL_asyncio.h SDL_atomic.h SDL_audio.h SDL_begin_code.h SDL_bits.h SDL_blendmode.h \
         SDL_camera.h SDL_clipboard.h SDL_close_code.h SDL_cpuinfo.h SDL_dialog.h SDL_dlopennote.h SDL_endian.h \
         SDL_error.h SDL_events.h SDL_filesystem.h SDL_gamepad.h SDL_gpu.h SDL_guid.h SDL_haptic.h SDL_hidapi.h \
         SDL_hints.h SDL_init.h SDL_iostream.h SDL_joystick.h SDL_keyboard.h SDL_keycode.h SDL_loadso.h SDL_locale.h \
         SDL_log.h SDL_messagebox.h SDL_metal.h SDL_misc.h SDL_mouse.h SDL_mutex.h SDL_oldnames.h SDL_pen.h \
         SDL_pixels.h SDL_platform.h SDL_platform_defines.h SDL_power.h SDL_process.h SDL_properties.h SDL_rect.h \
         SDL_render.h SDL_scancode.h SDL_sensor.h SDL_stdinc.h SDL_storage.h SDL_surface.h SDL_system.h \
         SDL_thread.h SDL_time.h SDL_timer.h SDL_touch.h SDL_tray.h SDL_version.h SDL_video.h; do
    fetch "$sdl_repo/$sdl_ver/include/SDL3/$f" "$QC_SDL/include/SDL3/$f"
done
httplib_repo=$(cpm httplib repo); httplib_ver=$(cpm httplib version)
QC_HTTPLIB="$qc/httplib-$httplib_ver"
fetch "$httplib_repo/$httplib_ver/httplib.h" "$QC_HTTPLIB/httplib.h"
[ "$fetch_failed" -eq 0 ] || die "dependency fetch failed (see the lines above); nothing was checked"

# ----- generated headers: uic (the AUTOUIC step) and the CMake-generated dep_hashes.h ------------------------------
rm -f "$gen"/ui_*.h "$logs/uic.log"
for u in $(find src/yuzu src/qt_common -name '*.ui' | sort); do
    # uic prints "action not declared" warnings for some .ui files; they go to the log, a failure is shown.
    "$uic" "$u" -o "$gen/ui_$(basename "$u" .ui).h" 2>>"$logs/uic.log" || die "uic failed for $u (see $logs/uic.log)"
done
cat >"$gen/dep_hashes.h" <<'EOF'
// Stub of the CMake-generated dep_hashes.h: qt-check only needs the names to compile.
#pragma once
#include <array>
namespace Common {
static const constexpr std::array<const char*, 1> dep_names = {"stub"};
static const constexpr std::array<const char*, 1> dep_hashes = {"stub"};
static const constexpr std::array<const char*, 1> dep_urls = {"stub"};
} // namespace Common
EOF

# ----- the file list ------------------------------------------------------------------------------------------
if [ "$explicit" -eq 0 ]; then
    for d in src/yuzu/theme src/yuzu/game src/yuzu/main_window.cpp; do
        [ -e "$d" ] || die "$d does not exist: the default set needs it (pass -- files to check others)"
    done
    files="src/yuzu/main_window.cpp $(find src/yuzu/theme src/yuzu/game -name '*.cpp' | sort)"
    if [ -n "$base" ]; then
        git rev-parse --verify -q "$base^{commit}" >/dev/null || die "<base> '$base' is not a commit of this repository"
        # Changed files only: a deleted file has nothing to compile; a rename shows up under its new name.
        changed=$(git diff --name-only --diff-filter=d "$base..HEAD" -- src/yuzu | grep '\.cpp$' || true)
        for f in $changed; do
            if [ "$f" = src/yuzu/breakpad.cpp ]; then
                echo "skip src/yuzu/breakpad.cpp (YUZU_CRASH_DUMPS needs libbreakpad_client, not available here)"
            else
                files="$files $f"
            fi
        done
    fi
    if [ "$all" -eq 1 ]; then
        files="$files $(find src/yuzu -name '*.cpp' -not -path 'src/yuzu/theme/*' -not -path 'src/yuzu/game/*' \
            -not -name main_window.cpp -not -name breakpad.cpp | sort)"
        echo "skip src/yuzu/breakpad.cpp (YUZU_CRASH_DUMPS needs libbreakpad_client, not available here)"
    fi
fi
# One entry per file, first occurrence wins (the same file can come from the default set and from <base>).
# shellcheck disable=SC2086
files=$(printf '%s\n' $files | awk '!seen[$0]++')
for f in $files; do
    [ -f "$f" ] || die "$f does not exist (paths are relative to the repository root)"
done

# ----- compile ------------------------------------------------------------------------------------------------
QC_QTF=$(pkg-config --cflags $QT_PACKAGES)
export root gen inc logs QC_DEFINES QC_FROZEN QC_SDL QC_HTTPLIB QC_QTF
rm -f "$logs"/*.res "$logs"/*.log
# shellcheck disable=SC2086
printf '%s\n' $files | xargs -P "$jobs" -I{} sh "$self" --one {} ||
    die "the parallel runner failed (xargs status $?); results are incomplete, see $logs"

verdict=1
nok=0
nfail=0
nlost=0
for f in $files; do
    res="$logs/$(echo "$f" | tr '/' '_').res"
    if [ -f "$res" ]; then
        cat "$res"
        case $(head -n 1 "$res") in ok*) nok=$((nok + 1)) ;; *) nfail=$((nfail + 1)) ;; esac
    else
        echo "fail $f"
        echo "       no result recorded (the compile process was killed); see $logs"
        nlost=$((nlost + 1))
    fi
done
echo "qt-check: $nok ok, $nfail fail, $((nok + nfail + nlost)) files, $(( $(date +%s) - start )) s, $QC_NOTE (logs in $logs)"
# A file without a result is the runner's failure, not the file's: exit 2, never a quiet 1 or a 0.
[ "$nlost" -eq 0 ] || die "$nlost file(s) without a result: the runner was interrupted, see $logs"
[ "$nfail" -eq 0 ]
