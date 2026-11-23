# SPDX-FileCopyrightText: Copyright 2026 Vibeden Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

# The run profiles the repository tracks. vibeden.ps1 reads this file from the main tree (Source of the local config),
# or from next to the script, on every use: a pull brings the new profiles and nothing is registered by hand. A profile
# of vibeden.local.psd1 with a name used here is replaced by this one; other local profiles stay.
# name = @{ VARIABLE = 'value'; ... }. "run" clears every EDEN_* variable of the session first, so a run gets exactly
# its profile, and warns about an EDEN_* name the tree's source does not read. Names compose ("pin sl", "medio pin sl"):
# EDEN_POLICY and the statistics variable are lists and are joined. The variables and their values: docs/env-switches.md.
@{
    Profiles = @{
        # The open performance rounds (docs/draw-path-plan.md 32.153 to 32.160), without statistics. Pieces, to compose:
        # "pin" is the Base, "pin combo" the Combo, "pin sl", "pin combo sl ind"; with statistics, "medio combo-bal".
        pin      = @{ EDEN_POLICY = 'gpu_thread_placement=pin' }
        combo    = @{ EDEN_POLICY = 'render_thread=on,macro_query_reads=stale' }
        sl       = @{ EDEN_POLICY = 'front_wake=event,release_landing=fenced,acquire_equal=latched,front_release_notes=all' }
        ind      = @{ EDEN_POLICY = 'gpu_written_lists=indirect' }
        # The same, whole, under one name: the Base and the Combo with every SL experiment on.
        'sl-todas' = @{ EDEN_POLICY = 'gpu_thread_placement=pin,front_wake=event,release_landing=fenced,acquire_equal=latched,front_release_notes=all,gpu_written_lists=indirect' }
        'combo-sl' = @{ EDEN_POLICY = 'gpu_thread_placement=pin,render_thread=on,macro_query_reads=stale,front_wake=event,release_landing=fenced,acquire_equal=latched,front_release_notes=all,gpu_written_lists=indirect' }

        # BAL (32.160 and 32.161; only acts with the Combo): the eleven front drains that may wait for E alone, and the
        # carried list draw posted to R. "bal" is the piece; "combo-bal" is the Combo with every SL experiment and BAL.
        bal      = @{ EDEN_POLICY = 'route_drain_native_acquire=e,route_drain_semaphore_acquire=e,route_drain_acquire=e,route_drain_macro_memory=e,route_drain_signal_sync=e,route_drain_list_cut=e,route_drain_gpu_written_list=e,route_drain_back_macro_read=e,route_drain_back_macro_replay=e,route_drain_back_macro_code=e,route_drain_back_macro_escape=e,route_carried_draw=post' }
        'combo-bal' = @{ EDEN_POLICY = 'gpu_thread_placement=pin,render_thread=on,macro_query_reads=stale,front_wake=event,release_landing=fenced,acquire_equal=latched,front_release_notes=all,gpu_written_lists=indirect,route_drain_native_acquire=e,route_drain_semaphore_acquire=e,route_drain_acquire=e,route_drain_macro_memory=e,route_drain_signal_sync=e,route_drain_list_cut=e,route_drain_gpu_written_list=e,route_drain_back_macro_read=e,route_drain_back_macro_replay=e,route_drain_back_macro_code=e,route_drain_back_macro_escape=e,route_carried_draw=post' }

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
