# SPDX-FileCopyrightText: Copyright 2026 Vibeden Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

# MSVC profile-guided optimization (cl /GL + link /LTCG with /GENPROFILE or /USEPROFILE).
#
# Computes four values and applies nothing by itself; src/CMakeLists.txt adds them to the flags it already sets for
# MSVC, which keeps third-party externals (added before src/) and dynarmic (added at the top of src/) out of it:
#   VIBEDEN_PGO_COMPILE_OPTIONS      list of compile options (generator expressions allowed)
#   VIBEDEN_PGO_EXE_LINK_FLAGS       appended to CMAKE_EXE_LINKER_FLAGS_RELEASE: /LTCG only, every executable needs it
#                                    for /GL objects
#   VIBEDEN_PGO_LIB_LINK_FLAGS       appended to CMAKE_STATIC_LINKER_FLAGS (lib.exe wants /LTCG for /GL objects)
#   VIBEDEN_PGO_PROFILE_LINK_OPTION  /GENPROFILE or /USEPROFILE with the .pgd, for the ONE executable that is profiled
#                                    (src/yuzu/CMakeLists.txt). A .pgd belongs to one image: two executables linked
#                                    with the same PGD= overwrite each other's database or fail on the locked file.
# With VIBEDEN_PGO=OFF all four are empty, so the configuration is exactly the one without this file.
#
# Why an error instead of a fallback: a build that was asked for PGO and silently is not one would be measured and
# trusted as optimized (AGENTS.md 5.1).

set(VIBEDEN_PGO_COMPILE_OPTIONS "")
set(VIBEDEN_PGO_EXE_LINK_FLAGS "")
set(VIBEDEN_PGO_LIB_LINK_FLAGS "")
set(VIBEDEN_PGO_PROFILE_LINK_OPTION "")

string(TOUPPER "${VIBEDEN_PGO}" _vibeden_pgo_mode)
if (_vibeden_pgo_mode STREQUAL "" OR _vibeden_pgo_mode STREQUAL "OFF")
    return()
endif()

if (NOT (_vibeden_pgo_mode STREQUAL "GENERATE" OR _vibeden_pgo_mode STREQUAL "USE"))
    message(FATAL_ERROR "VIBEDEN_PGO='${VIBEDEN_PGO}' is not valid: use OFF, GENERATE or USE.")
endif()

# clang-cl and the other compilers have their own, different profile format; only the cl/link pair is handled.
if (NOT MSVC OR CXX_CLANG)
    message(FATAL_ERROR "VIBEDEN_PGO=${VIBEDEN_PGO} is only implemented for MSVC cl/link (not clang-cl, not other compilers).")
endif()

if (NOT VIBEDEN_PGO_PGD OR NOT IS_ABSOLUTE "${VIBEDEN_PGO_PGD}")
    message(FATAL_ERROR "VIBEDEN_PGO=${VIBEDEN_PGO} needs VIBEDEN_PGO_PGD set to an absolute path (got '${VIBEDEN_PGO_PGD}').")
endif()

if (_vibeden_pgo_mode STREQUAL "USE" AND NOT EXISTS "${VIBEDEN_PGO_PGD}")
    message(FATAL_ERROR "VIBEDEN_PGO=USE but the profile database does not exist: ${VIBEDEN_PGO_PGD}. "
                        "Run the instrumented build, play, and merge its .pgc files first (tools/windows/README.md).")
endif()

# Backslashes by hand: file(TO_NATIVE_PATH) also escapes spaces on some CMake versions, which would break the quoting below.
string(REPLACE "/" "\\" _vibeden_pgd "${VIBEDEN_PGO_PGD}")
# One option, passed with target_link_options: the generator quotes the whole argument when the path has spaces.
if (_vibeden_pgo_mode STREQUAL "GENERATE")
    set(_vibeden_pgo_profile "/GENPROFILE:PGD=${_vibeden_pgd}")
else()
    set(_vibeden_pgo_profile "/USEPROFILE:PGD=${_vibeden_pgd}")
endif()

# Release only: that is where the project sets its MSVC optimization flags (src/CMakeLists.txt).
set(VIBEDEN_PGO_COMPILE_OPTIONS "$<$<COMPILE_LANGUAGE:C,CXX>:$<$<CONFIG:Release>:/GL>>")
set(VIBEDEN_PGO_EXE_LINK_FLAGS "/LTCG")
set(VIBEDEN_PGO_PROFILE_LINK_OPTION "${_vibeden_pgo_profile}")
set(VIBEDEN_PGO_LIB_LINK_FLAGS "/LTCG")

message(STATUS "Vibeden PGO: ${_vibeden_pgo_mode}, profile database ${VIBEDEN_PGO_PGD}")
