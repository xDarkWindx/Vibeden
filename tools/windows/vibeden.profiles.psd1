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
        # Levels and the memo check, to compose with base or with a round ("base medio", "medio combo-sl"): the parts
        # of the variable are a list, so the items are joined and the emulator takes the highest level. medio adds the outcome of the work and the
        # health counters, full every line of the report, verify the check of the binding memos (costs ~1-2%).
        medio    = @{ EDEN_BACK_THREAD_STATS = '2' }
        full     = @{ EDEN_BACK_THREAD_STATS = 'full' }
        verify   = @{ EDEN_BACK_THREAD_STATS = 'verify' }
        # Video, pieces to compose ("combo-sl eosnow"). eosnow: the decoder's image release completes at once at the end
        # of a video, the workaround for the Ocarina stopping on a black screen after the opening video (video-plan.md
        # V-e, open). Only a new game plays that video: a run that loads a save does not need it. av1ff: AV1 through ffmpeg instead of the default gav1, the other arm of the pending A/B (O1g).
        eosnow   = @{ EDEN_NX2_VDEC_EOS_RELEASE_NOW = '1' }
        av1ff    = @{ EDEN_NX2_AV1_DECODER = 'ffmpeg' }

        # The open performance rounds (docs/draw-path-plan.md 32.153 to 32.158), without statistics. Pieces, to compose:
        # "pin" is the Base, "pin combo" the Combo, "pin sl", "pin combo sl ind"; with statistics, "medio combo-sl".
        pin      = @{ EDEN_POLICY = 'gpu_thread_placement=pin' }
        combo    = @{ EDEN_POLICY = 'render_thread=on,macro_query_reads=stale' }
        sl       = @{ EDEN_POLICY = 'front_wake=event,release_landing=fenced,acquire_equal=latched,front_release_notes=all' }
        # sl134: the SL experiments without the fenced landing (SL-2), for the round of 32.170.
        sl134    = @{ EDEN_POLICY = 'front_wake=event,acquire_equal=latched,front_release_notes=all' }
        ind      = @{ EDEN_POLICY = 'gpu_written_lists=indirect' }
        # QR-1 (docs/env-switches.md): the compute QMD read without the wait for the GPU, exact: only the QMD an inline launch
        # just wrote (compose: "pin combo ind qmdi"). The relaxed and the comparing modes were measured (draw-path-plan 32.170).
        qmdi     = @{ EDEN_POLICY = 'qmd_read=inline' }
        # draw-path-plan 32.182 (experiment): native channels copy GPU-written buffer data back when the guest reads an armed
        # page, not at fences (nrt), with the unmet native acquire not waiting for the GPU (idle; alone it is the ceiling of
        # 32.176, with the wrong brightness). The arm: "pin combo ind sl134 qmdi idle nrt"; the ceiling without nrt.
        nrt      = @{ EDEN_POLICY = 'native_read_back=trap' }
        # draw-path-plan 32.186 step 2: as nrt, the reading guest thread waits for its download and lands it; the back goes
        # on. The arm: "pin combo ind sl134 qmdi idle nrta".
        nrta     = @{ EDEN_POLICY = 'native_read_back=trap-async' }
        # draw-path-plan 32.188: as nrta, the GPU writes over pages read before are copied back right after their dispatch
        # and at the frame's end, so a later read finds them landed or in flight. The arm: "pin combo ind sl134 qmdi idle
        # nrte". nrtec: the same, each read an early copy served compared with a synchronous download (slow; a check).
        nrte     = @{ EDEN_POLICY = 'native_read_back=trap-early' }
        nrtec    = @{ EDEN_POLICY = 'native_read_back=trap-early-check' }
        # draw-path-plan 32.193 (experiment): the back hands a posted draw to the render thread comparing only the constant
        # buffer bindings bound since the last packet and capturing handles only of the stages with descriptors. The arm:
        # "pin combo ind sl134 qmdi idle nrte dhl". dhv: both ways built and compared, the walk's posted (a check, slower).
        dhl      = @{ EDEN_POLICY = 'draw_handoff=lean' }
        dhv      = @{ EDEN_POLICY = 'draw_handoff=verify' }
        # draw-path-plan 32.207: dhs is the control of dhv, the walk on both sides (the capture reads the guest memory twice
        # as under dhv): a difference it shows comes from the double read, not from lean. The arm: "base-nova dhs".
        dhs      = @{ EDEN_POLICY = 'draw_handoff=verify-self' }
        # draw-path-plan 32.199 (experiment): a compute macro's upload words that follow each other in the ring are written
        # as one inline upload per 4 KiB page, not one per word. The arm: "pin combo ind sl134 qmdi idle nrte iur".
        iur      = @{ EDEN_POLICY = 'inline_upload_runs=run' }
        # draw-path-plan 32.204 (experiment): payload releases and clean memory flushes go on without catching the render
        # thread up. The arm: "base-nova rcc"; rccv: decides as rcc, catches up as before and compares (a check, slower).
        rcc      = @{ EDEN_POLICY = 'render_catch_ups=cut' }
        rccv     = @{ EDEN_POLICY = 'render_catch_ups=verify' }
        # draw-path-plan 32.207 (experiment): a native draw or dispatch whose storage bindings are each one contiguous
        # range, without overlaps, resolves them one by one instead of the grouped preparation. The arm: "base-nova gsn";
        # gsv: prepares as before and compares with the one-by-one resolution (a check, slower).
        gsn      = @{ EDEN_POLICY = 'grouped_storage=needed' }
        gsv      = @{ EDEN_POLICY = 'grouped_storage=verify' }
        # draw-path-plan 32.207 (experiment): a uniform buffer bind translates inside the slot's last page and keeps the
        # slot's buffer while the new range stays inside it. The arm: "base-nova upm"; upmv: decides as upm, binds as before
        # and compares (a check, slower).
        upm      = @{ EDEN_POLICY = 'uniform_page_memo=on' }
        upmv     = @{ EDEN_POLICY = 'uniform_page_memo=verify' }
        idle     = @{ EDEN_POLICY = 'native_acquire_fences=idle' }
        # The same, whole, under one name: the Base and the Combo with every SL experiment on.
        'sl-todas' = @{ EDEN_POLICY = 'gpu_thread_placement=pin,front_wake=event,release_landing=fenced,acquire_equal=latched,front_release_notes=all,gpu_written_lists=indirect' }
        'combo-sl' = @{ EDEN_POLICY = 'gpu_thread_placement=pin,render_thread=on,macro_query_reads=stale,front_wake=event,release_landing=fenced,acquire_equal=latched,front_release_notes=all,gpu_written_lists=indirect' }
        # The new base of draw-path-plan 32.201 (promotion pending review): every measured gain on, under one name.
        'base-nova' = @{ EDEN_POLICY = 'gpu_thread_placement=pin,render_thread=on,macro_query_reads=stale,gpu_written_lists=indirect,front_wake=event,acquire_equal=latched,front_release_notes=all,qmd_read=inline,native_acquire_fences=idle,native_read_back=trap-early,inline_upload_runs=run' }
    }
}
