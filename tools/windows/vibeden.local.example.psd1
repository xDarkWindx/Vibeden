# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
# Local settings for tools/windows/vibeden.ps1. Copy to vibeden.local.psd1 (the script does it on the first run),
# then edit. vibeden.local.psd1 is not committed.
@{
    # The source tree you build from (a clone of xDarkWindx/Vibeden on the dev branch).
    Source       = 'E:\GitRepos\Vibeden'
    # A second tree for A/B runs against an older commit (git worktree add ..\Vibeden-pai <commit>); '' if unused.
    ParentSource = 'E:\GitRepos\Vibeden-pai'
    # Where the emulator runs from. The portable "user" folder in it is never touched by deploy.
    Install      = 'E:\EmuRoms\Emuladores\Vibeden'
    # Branch that "update" fast-forwards the Source tree to.
    Branch       = 'dev'
    # Branch of origin that 'logs -Push' sends the saved logs to (optional; default 'logs').
    # LogsBranch = 'logs'
    # Working runs kept per game by 'logs -Push' and 'logs -Pack', in logs\archived and on that branch (optional;
    # default 8; 0 keeps everything). The performance history stays outside the count.
    # LogsKeepPerGame = 8
    # Days before the newest run in which nothing leaves logs\archived, repeats and failed starts included, so a
    # debugging session of several days keeps all its logs (optional; default 3). The branch keeps the last 24 h whole.
    # LogsKeepDays = 3

    BuildDir     = 'build'
    # Where -Pgo keeps the profile database and the training runs (optional; default <Install>\pgo).
    # PgoDir     = 'E:\EmuRoms\Emuladores\Vibeden\pgo'
    # The "tests" action: its own build folder (the game's build is not touched) and the default Catch2 filter
    # ('' runs every test). -Filter on the command line wins.
    TestBuildDir = 'build-tests'
    TestFilter   = '[policy-pure]'
    # Release, as Eden's docs/Build.md recommends. The project sets its MSVC flags only for Release (/GS-, and links
    # with /INCREMENTAL:NO /OPT:REF,ICF in src/CMakeLists.txt); RelWithDebInfo keeps CMake's defaults (/Ob1, so less
    # inlining, and an incremental link), which make a larger and slower executable. Release still writes a PDB
    # (/DEBUG), with function names but no line numbers. Every arm of an A/B must use the same build type.
    BuildType    = 'Release'
    Generator    = 'Ninja'
    # Name of the deployed executable, without .exe (the Pai tree gets <ExeBase>-pai.exe).
    ExeBase      = 'vibeden'

    # Same choices as the Windows job of .github/workflows/build.yml, with the bundled Qt (the MSVC default).
    CMakeArgs    = @(
        '-DCMAKE_C_COMPILER=cl', '-DCMAKE_CXX_COMPILER=cl',
        '-DENABLE_QT=ON', '-DCPMUTIL_FORCE_BUNDLED=ON', '-DYUZU_CMD=ON', '-DYUZU_ROOM=OFF',
        '-DBUILD_TESTING=OFF', '-DYUZU_TESTS=OFF', '-DDYNARMIC_TESTS=OFF',
        '-DENABLE_CUBEB=OFF', '-DENABLE_RESHADE=OFF', '-DENABLE_OPENGL=OFF',
        '-DENABLE_WEB_SERVICE=OFF', '-DENABLE_LTO=OFF', '-DYUZU_DISABLE_LLVM=ON', '-DENABLE_WERROR=OFF',
        # Full debug info for a profiler (function, inline and line attribution) in a Release build: /Z7 in every
        # object. The executable's code is the same (the project links with /OPT:REF,ICF explicitly); the PDB and the
        # build time grow. Without it, the Release PDB has only public symbols: no lines, no inlined frames.
        '-DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT=Embedded'
    )

    # The profiles are tracked in vibeden.profiles.psd1 and read from the tree on every use. Only what is yours alone goes
    # here: name = @{ VARIABLE = 'value'; ... }. A name the tracked file uses is replaced by it. An old "Profiles" block
    # in this file is no longer read (a name that is not found says so): delete it, or rename it to LocalProfiles to keep its profiles.
    LocalProfiles = @{ }
}
