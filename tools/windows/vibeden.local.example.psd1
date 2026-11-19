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

    # Environment of each run. Add your own: name = @{ VARIABLE = 'value'; ... }.
    # "run" clears every EDEN_* variable of the session first, so a run gets exactly its profile, and warns about
    # an EDEN_* name the tree's source does not read. The variables and their values: docs/env-switches.md.
    # "status" lists the profiles of this example that your vibeden.local.psd1 lacks.
    Profiles     = @{
        play     = @{ }
        # The statistics at the basic level: the performance lines only (docs/back-thread-split-plan.md 3.29).
        base     = @{ EDEN_BACK_THREAD_STATS = '1' }
        # Levels and the memo check, to compose with base ("base medio keep"): the parts of the variable are a list, so
        # the items are joined and the emulator takes the highest level. medio adds the outcome of the work and the
        # health counters, full every line of the report, verify the check of the binding memos (costs ~1-2%).
        medio    = @{ EDEN_BACK_THREAD_STATS = '2' }
        full     = @{ EDEN_BACK_THREAD_STATS = 'full' }
        verify   = @{ EDEN_BACK_THREAD_STATS = 'verify' }
        # The held-write grain is 4 B by default (held_write_grain = grain-4); legacy64 selects the old 64 B.
        legacy64 = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_POLICY = 'held_write_grain=legacy-64' }
        diag     = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_LIST_DIAG = 'pop,blk' }
        blkcmp   = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_LIST_DIAG = 'pop,blk,blkcmp' }
        blkcmp64 = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_POLICY = 'held_write_grain=legacy-64'; EDEN_LIST_DIAG = 'pop,blk,blkcmp' }
        refresh  = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_NX2_MACRO_REFRESH = '1' }

        # Arms of the open or expected A/B runs (docs/handoff-planner.md 3): variables that change behavior. Each one
        # moves to the commented list below once its A/B is done. A diagnostic that only a triage needs (segment
        # values, the cmd list diagnostic) is not an arm and gets no profile here: add it locally.
        # Native storage windows off: the exact 7.9.2 behavior, the other arm of the windows A/B (inventory 7.9.20).
        win0     = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_NATIVE_SSBO_MARK_WINDOW_MIB = '0'; EDEN_NATIVE_SSBO_SYNC_WINDOW_MIB = '0' }
        # The two arms that, with win0, bisect the flickering dark shadow of the Ocarina without a rebuild
        # (native-shader-gaps.md S16.34): contained images kept (exact 7.10.18), and the pointer tables of M17 not bound
        # (move the shader disk cache away for tpoff: the cache does not tell the modes apart).
        keep     = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_POLICY = 'contained_images=keep' }
        tpoff    = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_POLICY = 'native_table_pointers=off' }
        # The consumer of GPU-written command lists on (docs/gpu-produced-data-plan.md 15.25; the default is off until its
        # acceptance): "base full lists" is one run with full statistics and the consumer on.
        lists    = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_POLICY = 'gpu_written_lists=cut' }
        # AV1 through ffmpeg instead of the default gav1 (video-plan.md O1g; Cpu or Gpu follows the emulator setting).
        av1ff    = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_NX2_AV1_DECODER = 'ffmpeg' }
        # The decoder's image release completes at once after the end of a video (video-plan.md 3 and 4): the "with"
        # arm of the end-of-stream comparison, and of an A/B if it becomes the default.
        eosnow   = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_NX2_VDEC_EOS_RELEASE_NOW = '1' }
        # A colour view bound as it is under a depth-compare descriptor of a buffer-backed texture table, as the
        # reference fork does (native-shader-gaps.md S13.47): the arm that shows whether the Ocarina shadows appear.
        bind     = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_POLICY = 'buffer_table_depth_on_color=bind' }
        # The second lowering mode off (native-shader-gaps.md S15.22): programs the token model refuses stay refused.
        # The other arm of the image comparison; move the game's disk shader cache away when switching.
        nobarrier = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_POLICY = 'barrier_noop_fallback=off' }
        # The Phi handle heuristic off (native-shader-gaps.md S15.21): the shadow-sampling programs stay refused.
        # Same rule about the disk shader cache.
        nophi    = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_POLICY = 'texture_handle_float_arm=refuse' }
        # Both off: the image as it was before the two shader mitigations of 2026-11-12.
        noshader = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_POLICY = 'barrier_noop_fallback=off,texture_handle_float_arm=refuse' }

        # One-off validations, already done; uncomment one only to repeat it. A new validation profile goes here
        # commented once its run is done, so the everyday list stays short.
        # L4 wave 1 (docs/l4-policy-design.md 5.10, validated 5.17): effective values and origins in [Policy].
        # 'pol-alias64'     = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_DIRTY_GRAIN = '64' }
        # 'pol-merge0'      = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_POLICY = 'held_write_merge=off' }
        # 'pol-aliasmerge0' = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_HELD_WRITE_MERGE = '0' }
        # 'pol-conflict'    = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_DIRTY_GRAIN = '64'; EDEN_POLICY = 'held_write_grain=grain-4' }
        # 'pol-bad'         = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_POLICY = 'held_write_grain=grain-8' }
        # invalid8          = @{ EDEN_DIRTY_GRAIN = '8' }
        # Start-up held_write_grain line without statistics (validated 2026-11-07).
        # nostats           = @{ }
        # nostats64         = @{ EDEN_DIRTY_GRAIN = '64' }
        # Invalid diagnostic configuration: must log an error and turn the whole diagnostic off (validated, lote 2).
        # diagbad           = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_LIST_DIAG = 'pop,bogus' }
    }
}
