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

        # The open performance rounds (docs/draw-path-plan.md 32.153 to 32.163), without statistics. Pieces, to compose:
        # "pin" is the Base, "pin combo" the Combo, "pin sl", "pin combo sl ind"; with statistics, "medio combo-bal".
        pin      = @{ EDEN_POLICY = 'gpu_thread_placement=pin' }
        combo    = @{ EDEN_POLICY = 'render_thread=on,macro_query_reads=stale' }
        sl       = @{ EDEN_POLICY = 'front_wake=event,release_landing=fenced,acquire_equal=latched,front_release_notes=all' }
        ind      = @{ EDEN_POLICY = 'gpu_written_lists=indirect' }
        # P-4 (32.163): runs of quiet macro writes as one ring entry. p4 to measure ("combo-bal p4", "pin p4"); p4v checks
        # every pair against the single-entry path and is not for measuring (use it alone with a round: "medio combo-bal p4v").
        p4       = @{ EDEN_POLICY = 'macro_write_batch=on' }
        p4v      = @{ EDEN_POLICY = 'macro_write_batch=verify' }
        # The same, whole, under one name: the Base and the Combo with every SL experiment on.
        'sl-todas' = @{ EDEN_POLICY = 'gpu_thread_placement=pin,front_wake=event,release_landing=fenced,acquire_equal=latched,front_release_notes=all,gpu_written_lists=indirect' }
        'combo-sl' = @{ EDEN_POLICY = 'gpu_thread_placement=pin,render_thread=on,macro_query_reads=stale,front_wake=event,release_landing=fenced,acquire_equal=latched,front_release_notes=all,gpu_written_lists=indirect' }

        # BAL (32.160 and 32.161; only acts with the Combo): the eleven front drains that may wait for E alone, and the
        # carried list draw posted to R. "bal" is the piece; "combo-bal" is the Combo with every SL experiment and BAL.
        bal      = @{ EDEN_POLICY = 'route_drain_native_acquire=e,route_drain_semaphore_acquire=e,route_drain_acquire=e,route_drain_macro_memory=e,route_drain_signal_sync=e,route_drain_list_cut=e,route_drain_gpu_written_list=e,route_drain_back_macro_read=e,route_drain_back_macro_replay=e,route_drain_back_macro_code=e,route_drain_back_macro_escape=e,route_carried_draw=post' }
        'combo-bal' = @{ EDEN_POLICY = 'gpu_thread_placement=pin,render_thread=on,macro_query_reads=stale,front_wake=event,release_landing=fenced,acquire_equal=latched,front_release_notes=all,gpu_written_lists=indirect,route_drain_native_acquire=e,route_drain_semaphore_acquire=e,route_drain_acquire=e,route_drain_macro_memory=e,route_drain_signal_sync=e,route_drain_list_cut=e,route_drain_gpu_written_list=e,route_drain_back_macro_read=e,route_drain_back_macro_replay=e,route_drain_back_macro_code=e,route_drain_back_macro_escape=e,route_carried_draw=post' }
    }
}
