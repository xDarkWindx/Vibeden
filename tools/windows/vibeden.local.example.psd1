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

    BuildDir     = 'build'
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

    # Environment of each run. Add your own: name = @{ VARIABLE = 'value'; ... }.
    # "run" clears every EDEN_* variable of the session first, so a run gets exactly its profile.
    Profiles     = @{
        play     = @{ }
        # The held-write grain is 4 B by default (held_write_grain = grain-4, since bb19cfd); legacy64 is the old 64 B.
        base     = @{ EDEN_BACK_THREAD_STATS = '1' }
        grain4   = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_DIRTY_GRAIN = '4' }
        legacy64 = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_DIRTY_GRAIN = '64' }
        diag     = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_LIST_DIAG = 'pop,blk' }
        blkcmp   = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_LIST_DIAG = 'pop,blk,blkcmp' }
        blkcmp64 = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_DIRTY_GRAIN = '64'; EDEN_LIST_DIAG = 'pop,blk,blkcmp' }
        refresh  = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_NX2_MACRO_REFRESH = '1' }
        # Validation of the start-up held_write_grain line: no statistics, so only the start-up line can say the grain.
        nostats   = @{ }
        nostats64 = @{ EDEN_DIRTY_GRAIN = '64' }
        invalid8  = @{ EDEN_DIRTY_GRAIN = '8' }
        # L4 wave 1 (docs/l4-policy-design.md 5.10): check effective values and origins in [Policy].
        'pol-default'     = @{ EDEN_BACK_THREAD_STATS = '1' }
        'pol-alias64'     = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_DIRTY_GRAIN = '64' }
        'pol-policy64'    = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_POLICY = 'held_write_grain=legacy-64' }
        'pol-merge0'      = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_POLICY = 'held_write_merge=off' }
        'pol-aliasmerge0' = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_HELD_WRITE_MERGE = '0' }
        'pol-conflict'    = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_DIRTY_GRAIN = '64'; EDEN_POLICY = 'held_write_grain=grain-4' }
        'pol-bad'         = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_POLICY = 'held_write_grain=grain-8' }
        # Validation of the diagnostic's configuration: an invalid value must log an error and turn the whole diagnostic off.
        diagbad   = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_LIST_DIAG = 'pop,bogus' }
    }
}
