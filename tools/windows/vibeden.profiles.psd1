# SPDX-FileCopyrightText: Copyright 2026 Vibeden Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

# The run profiles the repository tracks. vibeden.ps1 reads this file from the main tree (Source of the local config),
# or from next to the script, on every use: a pull brings the new profiles and nothing is registered by hand. A profile
# under LocalProfiles in vibeden.local.psd1 with a name used here is replaced by this one; other local profiles stay.
# Only what is in use stays here: an arm whose A/B is done leaves the file (a one-off is typed at the Custom prompt).
# name = @{ VARIABLE = 'value'; ... }. "run" clears every EDEN_* variable of the session first, so a run gets exactly
# its profile, and warns about an EDEN_* name the tree's source does not read. Names compose ("pin sl", "medio pin sl"):
# EDEN_POLICY and the statistics variable are lists and are joined. The variables and their values: docs/env-switches.md.
@{
    Profiles = @{
        # No variable at all: the run the player gets. First in the list, and what runs when nothing is typed.
        play     = @{ }
        # The statistics at the basic level: the performance lines only (docs/back-thread-split-plan.md 3.29).
        base     = @{ EDEN_BACK_THREAD_STATS = '1' }
        # Levels and the memo check, to compose with base or with a round ("base medio", "medio combo-bal"): the parts
        # of the variable are a list, so the items are joined and the emulator takes the highest level. medio adds the outcome of the work and the
        # health counters, full every line of the report, verify the check of the binding memos (costs ~1-2%).
        medio    = @{ EDEN_BACK_THREAD_STATS = '2' }
        full     = @{ EDEN_BACK_THREAD_STATS = 'full' }
        verify   = @{ EDEN_BACK_THREAD_STATS = 'verify' }
        # Video, pieces to compose ("combo-bal eosnow"). eosnow: the decoder's image release completes at once at the end
        # of a video, the workaround for the Ocarina stopping on a black screen after the opening video (video-plan.md
        # V-e, open). Only a new game plays that video: a run that loads a save does not need it. av1ff: AV1 through ffmpeg instead of the default gav1, the other arm of the pending A/B (O1g).
        eosnow   = @{ EDEN_NX2_VDEC_EOS_RELEASE_NOW = '1' }
        av1ff    = @{ EDEN_NX2_AV1_DECODER = 'ffmpeg' }

        # The open performance rounds (docs/draw-path-plan.md 32.153 to 32.161), without statistics. Pieces, to compose:
        # "pin" is the Base, "pin combo" the Combo, "pin sl", "pin combo sl ind"; with statistics, "medio combo-bal".
        pin      = @{ EDEN_POLICY = 'gpu_thread_placement=pin' }
        combo    = @{ EDEN_POLICY = 'render_thread=on,macro_query_reads=stale' }
        sl       = @{ EDEN_POLICY = 'front_wake=event,release_landing=fenced,acquire_equal=latched,front_release_notes=all' }
        # sl134: the SL experiments without the fenced landing (SL-2), for the round of 32.170.
        sl134    = @{ EDEN_POLICY = 'front_wake=event,acquire_equal=latched,front_release_notes=all' }
        ind      = @{ EDEN_POLICY = 'gpu_written_lists=indirect' }
        # QR-1 (docs/env-switches.md): the compute QMD read without the wait for the GPU, exact: only the QMD an inline launch
        # just wrote (compose: "pin combo ind qmdi"). The relaxed and the comparing modes were measured (draw-path-plan 32.170).
        qmdi     = @{ EDEN_POLICY = 'qmd_read=inline' }
        # Step 1 of draw-path-plan 32.174 (32.175, experiment): the releases SL-2 fences share one fence (rfb), and the
        # fence-marked reports go to the render thread too (rfp). Acts only with combo-sl: "combo-sl qmdi rfp".
        rfb      = @{ EDEN_POLICY = 'report_fences=batched' }
        rfp      = @{ EDEN_POLICY = 'report_fences=posted' }
        # draw-path-plan 32.177 (experiment): the forced GPU wait of an unmet native acquire only for a pending buffer or
        # image download (dlv), or for a query flush too (dlvq). For the arm without SL-2: "pin combo ind sl134 qmdi dlv".
        dlv      = @{ EDEN_POLICY = 'native_acquire_fences=deliver' }
        dlvq     = @{ EDEN_POLICY = 'native_acquire_fences=deliver-queries' }
        # Step 2 of draw-path-plan 32.178 (32.180, experiment): the SL-5 draw kind with macro_on_back on, refused only by a
        # register a back-run call owns (ldo; ldr: only by one the call reads), the carried draw posted to the render
        # thread. Acts only with combo-sl: "combo-sl qmdi ldo"; with BAL: "combo-sl qmdi bal ldo".
        ldo      = @{ EDEN_POLICY = 'list_draw_on_back=owner,route_carried_draw=post' }
        ldr      = @{ EDEN_POLICY = 'list_draw_on_back=reads,route_carried_draw=post' }
        # draw-path-plan 32.182 (experiment): native channels copy GPU-written buffer data back when the guest reads an armed
        # page, not at fences (nrt), with the unmet native acquire not waiting for the GPU (idle; alone it is the ceiling of
        # 32.176, with the wrong brightness). The arm: "pin combo ind sl134 qmdi idle nrt"; the ceiling without nrt.
        nrt      = @{ EDEN_POLICY = 'native_read_back=trap' }
        # draw-path-plan 32.186 (b): as nrt, a read downloads only its own area, not the pages read before.
        # The arm: "pin combo ind sl134 qmdi idle nrto".
        nrto     = @{ EDEN_POLICY = 'native_read_back=trap-own' }
        # draw-path-plan 32.186 step 2: as nrt, the reading guest thread waits for its download and lands it; the back goes
        # on. The arm: "pin combo ind sl134 qmdi idle nrta".
        nrta     = @{ EDEN_POLICY = 'native_read_back=trap-async' }
        # draw-path-plan 32.188: as nrta, the GPU writes over pages read before are copied back right after their dispatch
        # and at the frame's end, so a later read finds them landed or in flight. The arm: "pin combo ind sl134 qmdi idle
        # nrte". nrtec: the same, each read an early copy served compared with a synchronous download (slow; a check).
        nrte     = @{ EDEN_POLICY = 'native_read_back=trap-early' }
        nrtec    = @{ EDEN_POLICY = 'native_read_back=trap-early-check' }
        idle     = @{ EDEN_POLICY = 'native_acquire_fences=idle' }
        # The same, whole, under one name: the Base and the Combo with every SL experiment on.
        'sl-todas' = @{ EDEN_POLICY = 'gpu_thread_placement=pin,front_wake=event,release_landing=fenced,acquire_equal=latched,front_release_notes=all,gpu_written_lists=indirect' }
        'combo-sl' = @{ EDEN_POLICY = 'gpu_thread_placement=pin,render_thread=on,macro_query_reads=stale,front_wake=event,release_landing=fenced,acquire_equal=latched,front_release_notes=all,gpu_written_lists=indirect' }

        # BAL (32.160 and 32.161; only acts with the Combo): the eleven front drains that may wait for E alone, and the
        # carried list draw posted to R. "bal" is the piece; "combo-bal" is the Combo with every SL experiment and BAL.
        bal      = @{ EDEN_POLICY = 'route_drain_native_acquire=e,route_drain_semaphore_acquire=e,route_drain_acquire=e,route_drain_macro_memory=e,route_drain_signal_sync=e,route_drain_list_cut=e,route_drain_gpu_written_list=e,route_drain_back_macro_read=e,route_drain_back_macro_replay=e,route_drain_back_macro_code=e,route_drain_back_macro_escape=e,route_carried_draw=post' }
        'combo-bal' = @{ EDEN_POLICY = 'gpu_thread_placement=pin,render_thread=on,macro_query_reads=stale,front_wake=event,release_landing=fenced,acquire_equal=latched,front_release_notes=all,gpu_written_lists=indirect,route_drain_native_acquire=e,route_drain_semaphore_acquire=e,route_drain_acquire=e,route_drain_macro_memory=e,route_drain_signal_sync=e,route_drain_list_cut=e,route_drain_gpu_written_list=e,route_drain_back_macro_read=e,route_drain_back_macro_replay=e,route_drain_back_macro_code=e,route_drain_back_macro_escape=e,route_carried_draw=post' }
    }
}
