# SPDX-FileCopyrightText: Copyright 2026 Vibeden Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

# The run profiles the repository tracks. vibeden.ps1 reads this file from the main tree (Source of the local config),
# or from next to the script, on every use: a pull brings the new profiles and nothing is registered by hand. A profile
# under LocalProfiles in vibeden.local.psd1 with a name used here is replaced by this one; other local profiles stay.
# Only what is in use stays here: an arm whose A/B is done leaves the file (a one-off is typed at the Custom prompt).
# name = @{ VARIABLE = 'value'; ... }. "run" clears every EDEN_* variable of the session first, so a run gets exactly
# its profile, and warns about an EDEN_* name the tree's source does not read. Names compose ("pin combo", "medio pin combo"):
# EDEN_POLICY and the statistics variable are lists and are joined. The variables and their values: docs/env-switches.md.
@{
    Profiles = @{
        # No variable at all: the run the player gets. First in the list, and what runs when nothing is typed. Since
        # draw-path-plan 32.215 it is the new base (the seven policies of base-nova are the defaults).
        play     = @{ }
        # The statistics at the basic level: the performance lines only (docs/back-thread-split-plan.md 3.29).
        base     = @{ EDEN_BACK_THREAD_STATS = '1' }
        # Levels and the memo check, to compose with base or with a round ("base medio", "medio combo"): the parts
        # of the variable are a list, so the items are joined and the emulator takes the highest level. medio adds the outcome of the work and the
        # health counters, full every line of the report, verify the check of the binding memos (costs ~1-2%).
        medio    = @{ EDEN_BACK_THREAD_STATS = '2' }
        full     = @{ EDEN_BACK_THREAD_STATS = 'full' }
        verify   = @{ EDEN_BACK_THREAD_STATS = 'verify' }
        # Video, pieces to compose ("combo eosnow"). eosnow: the decoder's image release completes at once at the end
        # of a video, the workaround for the Ocarina stopping on a black screen after the opening video (video-plan.md
        # V-e, open). Only a new game plays that video: a run that loads a save does not need it. av1ff: AV1 through ffmpeg instead of the default gav1, the other arm of the pending A/B (O1g).
        eosnow   = @{ EDEN_NX2_VDEC_EOS_RELEASE_NOW = '1' }
        # Capture with RenderDoc (installed; docs/Debug.md "RenderDoc"): its Vulkan layer loads, and capture_compat=on turns
        # off what a capture cannot follow (fastmem, descriptor buffers, the render thread). Then tools/renderdoc/rdc.py
        # capture, or RenderDoc's F12. Composes ("renderdoc medio"); not a measurement profile.
        renderdoc = @{ ENABLE_VULKAN_RENDERDOC_CAPTURE = '1'; EDEN_POLICY = 'capture_compat=on' }
        av1ff    = @{ EDEN_NX2_AV1_DECODER = 'ffmpeg' }

        # The open performance rounds (docs/draw-path-plan.md 32.153 to 32.158), without statistics. Pieces, to compose:
        # "pin" is the Base, "pin combo" the Combo; with statistics, "medio combo". Since draw-path-plan 32.215 they only name
        # values that are defaults: they stay to write the arms of before, and on their own they run as play. An old arm
        # without them is typed at the Custom prompt (EDEN_POLICY=...). The profiles of the retired policies (sl, sl134,
        # qmdi, nrt, nrta, iur, antigo, ...) left with the pruning of E1-B (docs/critical-path-study.md 10.7.3): the modes
        # they named no longer exist.
        pin      = @{ EDEN_POLICY = 'gpu_thread_placement=pin' }
        combo    = @{ EDEN_POLICY = 'render_thread=on,macro_query_reads=stale' }
        ind      = @{ EDEN_POLICY = 'gpu_written_lists=indirect' }
        # draw-path-plan 32.188: native channels copy GPU-written buffer data back when the guest reads an armed page, the
        # GPU writes over pages read before are copied back right after their dispatch and at the frame's end, so a later
        # read finds them landed or in flight (the default). nrtec: the same, each read an early copy served compared with a
        # synchronous download (slow; a check).
        nrte     = @{ EDEN_POLICY = 'native_read_back=trap-early' }
        nrtec    = @{ EDEN_POLICY = 'native_read_back=trap-early-check' }
        idle     = @{ EDEN_POLICY = 'native_acquire_fences=idle' }
        # The new base of draw-path-plan 32.201, the defaults since 32.215: the seven policies that stayed selectable, under
        # one name. It names the defaults, so it runs as play; it stays as the explicit arm (and composes with medio, ...).
        'base-nova' = @{ EDEN_POLICY = 'gpu_thread_placement=pin,render_thread=on,macro_query_reads=stale,gpu_written_lists=indirect,acquire_equal=latched,native_acquire_fences=idle,native_read_back=trap-early' }
    }
}
