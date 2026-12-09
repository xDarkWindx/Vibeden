// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstdint>
#include <cstdlib>
#include <stdexcept>
#include <utility>

#include "common/policy.h"
#include "core/held_write_policy.h"

namespace Core::Policy {

namespace Machine = Common::Policy;

// Adapters reuse the leaf parsers; they do not introduce a second lexical rule.
inline std::optional<size_t> GrainAlias(const char* raw) {
    const auto parsed = ResolveHeldWriteGrain(raw);
    if (IsHeldWriteGrainError(parsed)) {
        return std::nullopt;
    }
    return parsed.grain == DirtyGrain::B4 ? 0 : 1;
}

inline constexpr std::array<Machine::Mode, 2> kGrainModes{{
    {"grain-4", "experimental", HeldWriteGrainMitigationNote(DirtyGrain::B4)},
    {"legacy-64", "compat", "known neighbour-byte loss"},
}};
// docs/gpu-contract-inventory.md 7.10.18: a declared mitigation (AGENTS.md 4.1). "discard" deletes, without a
// download, the images whose guest range lies inside a render target created by a clear that covers it; "keep" is the
// exact behaviour. No alias: the choice was born in the registry.
inline constexpr std::array<Machine::Mode, 2> kContainedImagesModes{{
    {"discard", "experimental",
     "mitigation: bytes of a discarded image that the new target does not cover are not written back; a read of "
     "them through the GPU caches or as a command logs an error"},
    {"keep", "compat", ""},
}};
// docs/ocarina-walk-design.md 9.1 (P-1): the GPU timestamp of a session with a native (Switch 2) channel. "nanoseconds"
// follows zortos293/lichii 2940d9fab and 01ee235c1 and is the new default, A/B owed before main; "legacy-ticks" is
// the GPU ticks divided by the GPU Clocks multiplier for every title, as before. No alias: born in the registry.
inline constexpr std::array<Machine::Mode, 2> kNativeGpuTimeModes{{
    {"nanoseconds", "experimental", "new default; A/B against legacy-ticks owed before main"},
    {"legacy-ticks", "compat", ""},
}};
// docs/native-shader-gaps.md S15.22 (B2b) and S15.33 (B5): a native program the reconvergence-token model refuses at a
// barrier ("native barrier cancellation exit path" or "... mode") or at an EXIT inside an open scope ("native unclosed
// reconvergence scope") is lowered again with BSSY, BSYNC and BREAK as no-ops, as
// Eglantine origin/nx2 6be10b5c1 does. "on" is the new default (a declared mitigation); "off" is the refusal of before.
// The shader cache in disk does not tell the modes apart: move it away when changing the mode. No alias.
inline constexpr std::array<Machine::Mode, 2> kBarrierNoopFallbackModes{{
    {"on", "experimental",
     "mitigation: programs the token model refuses at a barrier run with BSSY/BSYNC/BREAK as no-ops; lane "
     "reconvergence there is not proven; move the shader disk cache away when changing the mode"},
    {"off", "compat", ""},
}};
// docs/native-shader-gaps.md S15.21 and S15.25 (B3): a buffer-backed texture handle reached through a Phi whose one
// non-handle arm cannot be proven unreachable from the use, when that arm is the result of FPAdd32, FPMul32, FPFma32 or a
// depth-compare sample. "accept" (the new default, a declared mitigation) resolves the use to the handle of the other
// arms; "refuse" keeps the refusal of before. The shader disk cache does not tell the modes apart: move it away when
// changing the mode. No alias.
inline constexpr std::array<Machine::Mode, 2> kTextureHandleFloatArmModes{{
    {"accept", "experimental",
     "mitigation: if the unproven arm runs, the use samples the other arms' handle instead of what the arm's bits would "
     "name; move the shader disk cache away when changing the mode"},
    {"refuse", "compat", ""},
}};
// docs/gpu-contract-inventory.md 7.9.42 (M17 phase 1) and 7.9.46 (phase 2): a native program's global access through a
// pointer loaded from a table that a constant buffer pointer points to, or read from a constant buffer array at a
// computed offset. "bind" (the new default) binds phases 1 and 2: the table entry as a storage buffer
// (Shader::StorageBufferDescriptor::indirect_offset), as zortos293/lichii 87d84d5 does for the immediate holder form,
// and, in compute programs only, the slots of pointer arrays and the entries of tables behind a phi, a select or an
// array slot (7.9.46); "off" leaves those accesses on the global path, which reads zero there, as before (bisection and the
// A/B arm). The phase-1-only mode "direct" is retired (docs/critical-path-study.md 10.7.3). Read at translation
// (HostTranslateInfo::native_table_pointers): the shader disk cache does not tell the modes apart. No alias.
inline constexpr std::array<Machine::Mode, 2> kNativeTablePointersModes{{
    {"bind", "experimental",
     "new default; A/B against off owed before main; move the shader disk cache away when changing the mode"},
    {"off", "compat", ""},
}};
// docs/native-shader-gaps.md S16.14 (run F): a native instruction the form check of the lowering flags (a bit its ISA row
// does not explain, a bit or field outside its declared form). "warn" (the new default, a declared mitigation) lowers it
// as before the check existed and logs a warning with the program, the instruction, the bit and the reason; "refuse"
// refuses it (the exact behaviour). The proof corpus has no Fire Emblem nor Pokopia native program (S16.9 M11): the
// default flips to "refuse" once the four reference games run without a warning. No alias.
inline constexpr std::array<Machine::Mode, 2> kNativeFormBitsModes{{
    {"warn", "experimental",
     "mitigation: a native instruction with a bit or field its form does not model is lowered as the form it "
     "matches and a warning names it; move the shader disk cache away when changing the mode"},
    {"refuse", "compat", ""},
}};
// docs/speed-round.md V1.2: when the front waits for the host GPU on an unmet native semaphore acquire. "force" (the
// default until 2026-11-19, as before V1) forces the fences at every unmet acquire; "idle" releases them without forcing at the acquire
// and forces them once per suspension, when the front has nothing else from the guest to process
// (video_core/engines/native_acquire_fences.h). "quiet" was the default from draw-path-plan.md 30.7 (round 71204fc) to
// 32.215; force stays selectable. "idle" alone breaks the image: the forced wait also delivered to the guest the
// downloads of GPU buffers that it reads, and without it they arrive late (Ocarina: the brightness of the screen varies;
// V1.5 of docs/speed-round.md, measured on Windows on 2026-11-14). So since docs/draw-path-plan.md 32.202 it is in
// effect only on a channel whose GPU writes arm read traps (native_read_back other than fence, a native channel), which
// deliver that data instead; elsewhere it is in effect as quiet (Tegra::Engines::NativeAcquireFences::EffectiveMode,
// said by the puller). With that rule it is the default since docs/draw-path-plan.md 32.215 (with
// native_read_back=trap-early); native_read_back=fence makes it quiet everywhere. "quiet" (V9.1) skips the forced wait only when the fence manager has nothing to deliver
// (no fence in flight, no uncommitted operation, no committed or uncommitted flush: FenceWaitStats::IsQuiet), and
// forces it otherwise, as "force" does; a backend that does not give that state is treated as pending. The modes keep
// their indices (idle 0, force 1, quiet 2). Read once by the Puller. No alias.
inline constexpr std::array<Machine::Mode, 3> kNativeAcquireFencesModes{{
    {"idle", "experimental",
     "default since draw-path-plan.md 32.215: in effect only on native channels with native_read_back other than fence "
     "(read traps deliver GPU-written data); elsewhere in effect as quiet, as without traps the data arrives late "
     "(Ocarina: the brightness varies)"},
    {"force", "compat", ""},
    {"quiet", "experimental",
     "mitigation: no forced fence wait at an unmet acquire when no fence work is pending (nothing to deliver); the "
     "default until draw-path-plan.md 32.215, and what idle is in effect as where read traps do not arm"},
}};
// docs/speed-round.md V3.1 item 4: who keeps the cache of built pipelines on Vulkan (our port of Frizti/Fritchii 70b39fe1).
// "auto" (the default) is "driver" on the drivers that keep a disk cache of built pipelines of their own (the NVIDIA and
// AMD proprietary drivers, the criterion of the reference) and "app" on the others, resolved where the pipeline cache is
// created (video_core/renderer_vulkan/pipeline_cache_owner.h); "app" does what the emulator did before on every driver
// (the setting use_vulkan_driver_pipeline_cache decides). The mode "driver" (the driver's cache on every driver) is
// retired (docs/critical-path-study.md 10.7.3). The emulator's shader disk
// cache (programs and keys, vulkan.bin) does not change. Read once by the Vulkan pipeline cache. No alias.
inline constexpr std::array<Machine::Mode, 2> kVkPipelineCacheModes{{
    {"auto", "experimental",
     "new default: driver on the NVIDIA and AMD proprietary drivers, app on the others; A/B against app owed before "
     "main"},
    {"app", "compat", ""},
}};
// docs/gpu-produced-data-plan.md 15.12, 15.13, 15.15 and 15.25: command list entries in pages the GPU wrote (stage 1).
// "cut" (the default since docs/gpu-produced-data-plan.md 15.58, user, 2026-11-16: without it whole surfaces of a scene are
// missing) waits, at an entry with the sync bit, for the back to run what the front sent
// before it (the cut), and executes an entry in a page the GPU wrote with the copy from its submission plus the bytes
// the GPU wrote before the cut, after a drain and a flush of the buffer cache (video_core/gpu_written_list.h). The name
// does not say exact: four limits are declared (a CPU rewrite of a GPU word after the submission, a remap between the
// submission and the execution, a resumed entry, and GPU bytes past a binding's mark, 15.25), each with a counter. "off"
// is the behaviour before: the copy from the submission or memory without a flush. "indirect" (docs/critical-path-study.md
// 8.6, SL-5; the default since docs/draw-path-plan.md 32.215, cut before) is "cut" everywhere, except that an entry whose
// GPU-written words are of a kind video_core/gpu_written_list_indirect.h carries is not read back: the front parses placeholders for its words and the
// back takes them over on the host GPU; every other entry and every other use of such a word falls back to "cut",
// counted by reason. Read once by the DmaPusher and the buffer cache. No alias.
inline constexpr std::array<Machine::Mode, 3> kGpuWrittenListsModes{{
    {"cut", "experimental",
     "the default until draw-path-plan.md 32.215; GPU bytes past a binding's mark are not consumed (counted; exact: "
     "EDEN_NATIVE_SSBO_MARK_WINDOW_MIB=0)"},
    {"off", "compat", ""},
    {"indirect", "experimental",
     "default since draw-path-plan.md 32.215, SL-5: cut, with the entries of the kinds it carries not read back (only "
     "the Vulkan backend carries them; elsewhere they fall back to cut, counted)"},
}};
// docs/draw-path-plan.md 11 (E2a), 15, and FEFW 2d961222bd: who answers "held" to a guest write on a page in the buffer cache.
// "lock" is the behaviour before: RasterizerVulkan::OnCPUWrite takes the buffer cache lock and asks BufferCache::OnCPUWrite.
// "mirror" keeps in the buffer cache a lock-free bitmap, one bit per 4 KiB device page, set only for a page the tracker
// reports GPU-modified, inside a registered buffer and not a list page of gpu_written_lists.
// "registered" (the new default) sets the held bit for every registered non-list page without waiting for GPU modification
// (avoiding OnCPUWrite lock stalls on pages before GPU write tracking marks them, paired with held-write flushing at
// semaphore acquires). Read once by the buffer cache and by Memory. No alias.
inline constexpr std::array<Machine::Mode, 3> kHeldWriteAnswerModes{{
    {"lock", "compat", ""},
    {"mirror", "experimental",
     "new default: a held answer comes from a lock-free page bitmap of GPU-modified registered non-list pages; "
     "A/B against lock owed before main"},
    {"registered", "experimental",
     "a held answer covers every registered non-list page without the buffer cache lock"},
}};
// docs/draw-path-plan.md 14 and 14.4 (MD): how a native macro's memory read is answered on the split's front. "snapshot"
// is the default since 2026-11-16 (verify: 0 different words in 21 thousand reads/s in Ocarina; the A/B and verify on the
// other three games are owed before main). "drain" is the behaviour before: every read drains the back, flushes the caches
// and reads. Where the split's front does not run macros the policy creates nothing (gpu_split.cpp, dma_pusher.cpp). "snapshot"
// answers from the guest memory (or from the uniform uploads sent since) without the drain when nothing sent since the
// last drained read of those pages can have changed the words. "verify" decides as "snapshot", then still drains and
// returns the drained words, and counts the reads whose candidate words differed. Read once when the split starts. No alias.
inline constexpr std::array<Machine::Mode, 3> kMacroMemoryReadsModes{{
    {"drain", "compat", ""},
    {"verify", "experimental",
     "experiment: the front decides each macro memory read as snapshot would, but still drains and returns the drained "
     "words; differences are counted"},
    {"snapshot", "experimental",
     "new default: a macro memory read is answered without the drain when nothing sent since the last drained read can have "
     "changed it; A/B against drain and verify on the other three games owed before main"},
}};
// docs/draw-path-plan.md 16.1, a declared experiment, diagnostic only: the Vulkan rasterizer does not record the draw
// calls ("draw-calls": everything else of a draw is prepared), returns at the entry of Draw and DrawIndirect ("draws") or
// also of DispatchCompute ("draws-dispatches"), to read the ceiling of the frame rate with the GPU's work removed. The image
// is wrong on purpose and the sample queries return zero. "off" changes nothing and logs nothing. Read once when the
// rasterizer is created; the OpenGL and null backends do not read it. No alias.
inline constexpr std::array<Machine::Mode, 4> kDiagSkipModes{{
    {"off", "compat", ""},
    {"draw-calls", "experimental",
     "experiment: diagnostic only; the draw calls are not recorded, the rest of each draw is prepared; the image is wrong "
     "on purpose"},
    {"draws", "experimental",
     "experiment: diagnostic only; Draw and DrawIndirect return at entry; the image is wrong on purpose"},
    {"draws-dispatches", "experimental",
     "experiment: diagnostic only; Draw, DrawIndirect and DispatchCompute return at entry; the image is wrong on purpose"},
}};
// docs/draw-path-plan.md 19.1 (guest_counter_read): how the CNTPCT the guest reads is taken from the host counter. "plain"
// (the default) reads rdtsc without the two lfence; "fenced" is the read of before. Only the guest's own reads (the JIT's
// CNTPCT callbacks) change; host timing, GetTimeNS, the GPU tick and the event scheduling keep the fenced read. Relaxes the
// order of the stamp against the instructions around it (a few instructions, never the scale or the epoch). Read once by
// CoreTiming when it is built. No alias. The experiment "inline" (the 64-bit JIT reading the counter in the block,
// docs/draw-path-plan.md 34) is retired (docs/critical-path-study.md 10.7.3).
inline constexpr std::array<Machine::Mode, 2> kGuestCounterReadModes{{
    {"plain", "experimental", "new default; A/B against fenced owed before main"},
    {"fenced", "compat", ""},
}};
// docs/gpu-produced-data-plan.md 15.59 (LW-1, gpu_list_reads): how the front reads a command list entry in a page the GPU
// wrote, under gpu_written_lists=cut. "entry" is the behaviour before: every such entry drains the split and reads through
// the buffer cache. The front can keep a snapshot of the GPU-written bytes of every known list page and compose the next
// entries from it, with no drain and no cache, until a cut, a CPU write over those bytes or a page outside the snapshot.
// "verify" decides as that snapshot, composes from it, then reads as entry, uses the entry result and counts and logs the
// entries whose bytes differ. "auto" (the default, 15.65, LW-1c) rents or buys per cut epoch (the mode that forced the
// snapshot at every cut, "cut", is retired: docs/critical-path-study.md 10.7.3): entries read as entry until the measured break-even, then the snapshot, or the snapshot at the first entry
// when the predicted entries per cut reach it (gpu_written_list.h ListReadDecider). Entries resumed after an acquire (no
// copy from the submission) read as entry under every mode. Read once by the DmaPusher. No alias.
inline constexpr std::array<Machine::Mode, 3> kGpuListReadsModes{{
    {"entry", "compat", ""},
    {"verify", "experimental", "experiment: decides as cut, reads as entry, counts the entries that differ"},
    {"auto", "experimental", "new default: per cut, rent (read per entry) or buy (the snapshot) by the measured break-even (15.65)"},
}};
// docs/gpu-contract-inventory.md 7.10.37 (superseded_targets): what becomes of a render target the game replaced by
// another of a different shape over the same memory. "sweep" (the default) deletes it without a download once per frame
// (video_core/texture_cache/superseded_target.h): GPU-written, 2D single level, layer and sample, never read by the CPU,
// 60 frames unused and covered by a newer image of another shape. "keep" is the exact behaviour before: it waits for the
// collector, which downloads it above the expected memory. Read by the texture cache once per frame. No alias.
inline constexpr std::array<Machine::Mode, 2> kSupersededTargetsModes{{
    {"sweep", "experimental",
     "mitigation: bytes of a superseded render target are not written back; a read of them through the GPU caches or "
     "as a command logs an error"},
    {"keep", "compat", ""},
}};
// render_thread (docs/draw-path-plan.md 29, PD-2 E2 and E4; video_core/render_thread.h): who runs the body of a Vulkan graphics
// draw (Draw, DrawIndirect, DrawTexture). "off" is the path of before: the thread that prepares draws runs it. "on" (E4, the
// default since 32.215, a declared relaxed mode, docs/draw-path-plan.md 29.4) starts a render thread ("GPURender"): plain
// draws are posted and the preparing thread runs ahead; the render thread plays them from its own view engine; everything
// else is lent (reasons counted). The buffer side of a draw is staged (a packet replayed in order) and the draw is prepared
// by the split body. The modes "lent" and "verify" (the hop alone, and the owner checks) are retired
// (docs/critical-path-study.md 10.7.3). Leftover: a page that becomes an image for a draw not played yet is read ahead of
// the stream, counted on the "Render thread" line. Read once by the Vulkan rasterizer; the OpenGL and null backends do not
// read it (the log says so when it is not off). No alias.
inline constexpr std::array<Machine::Mode, 2> kRenderThreadModes{{
    {"off", "compat", ""},
    {"on", "experimental", "default since draw-path-plan.md 32.215, relaxed, declared: plain draws posted to the render "
                           "thread, the rest lent; reads ahead of the stream counted; Vulkan only (elsewhere it runs as "
                           "off, said in the log)"},
}};
// docs/draw-path-plan.md 27 (C-3, relaxed) and video_core/engines/acquire_answer.h: how the split's front answers a native
// semaphore acquire. "noted" is the default on the dev since draw-path-plan.md 30.7 (round 71204fc); "drain" (the exact one, selectable) drains the back before reading the word, as before; "noted" (relaxed,
// declared; the Lichii's rule, xLichx build-341 9c9a1dfa) answers a gequal or equal acquire without the drain from the
// last release the front sent to the word (an equal acquire only by that; C3-E1, draw-path-plan 32.22, since the guest CPU
// resets equality semaphores and the published table does not see it), or a gequal one from the word the back published,
// and notes the releases of an inline compute QMD (C3-E2): a store as Known, an add (reduction) as KnownAdd, the sum on
// the word the back published. DECLARED ASSUMPTION of KnownAdd, as of the published table: the word's value does not
// drop between that publication and the add (a release the front did not note, from a non-inline QMD, or the guest CPU,
// that zeroes the word first breaks the sum; verify counts it as unlanded or decreased). An equal acquire never uses it.
// A noted release whose QMD then fails or is deferred (native_execution_failed, the scheduler's history limit) resumes an
// acquire without the word landing: verify counts it as unlanded. And lets a busy poll of a suspended acquire drain at
// most once per 1 ms; "verify" behaves as drain and counts where noted would have answered otherwise. The modes keep their
// indices (drain 0, noted 1, verify 2). Read once by the Puller and the split. No alias.
inline constexpr std::array<Machine::Mode, 3> kAcquireAnswerModes{{
    {"drain", "compat", ""},
    {"noted", "experimental",
     "new default, relaxed, declared: a gequal acquire is answered from the last release sent to its word or from "
     "memory, without the drain; a busy poll drains at most once per 1 ms; counted; A/B against drain owed before "
     "main"},
    {"verify", "experimental",
     "experiment: as drain, and what noted would answer is checked against the drained word; late, unlanded and wrong "
     "answers are counted and logged"},
}};
// gpu_thread_placement (docs/draw-path-plan.md 34, video_core/gpu_thread_placement.h): where the GPU threads and the
// guest cores run. "off" (the default until docs/draw-path-plan.md 32.215) leaves them to the system. "pin" (the default
// since; Windows; adapted from xFritchx bcb57076 and
// e9a04cc5) gives the split's front ("GPU"), its back ("GPUBack") and, when render_thread is not off, the render thread
// ("GPURender") one physical core each, never the core of logical processor 0, and keeps the guest cores on every other
// core, so no SMT sibling shares a GPU thread's core. Planned once from the topology and logged with the masks, or with
// why nothing is placed (too few cores; another OS: a warning, once). No alias.
inline constexpr std::array<Machine::Mode, 2> kGpuThreadPlacementModes{{
    {"off", "compat", ""},
    {"pin", "experimental",
     "default since draw-path-plan.md 32.215: the GPU threads get a physical core each and the guest cores keep off them "
     "(Windows; elsewhere nothing is placed, said in the log)"},
}};
// capture_compat (docs/measurement.md 5): diagnostic mode for NVIDIA Nsight Graphics / RenderDoc capture. "off" (the
// default) changes nothing; "on" disables fastmem, descriptor_buffer, aftermath, validation, async_presentation,
// async_shaders, vk_pipeline_cache, render_thread and gpu_thread_placement=pin. Read at startup;
// zero cost when off. No alias.
inline constexpr std::array<Machine::Mode, 2> kCaptureCompatModes{{
    {"off", "compat", ""},
    {"on", "experimental",
     "diagnostic: disables fastmem, descriptor_buffer, aftermath, validation, async_presentation, async_shaders, "
     "vk_pipeline_cache, render_thread and gpu_thread_placement=pin for capture"},
}};
// macro_query_reads (docs/draw-path-plan.md 32.20 item 3, PD2-E5-M1; video_core/render_view.h DecideMacroQueryRead): what a
// 3D macro's memory read of a counter report does when render_thread=on. "exact" (the default again since 2026-11-29,
// docs/critical-path-study.md 10.83: "stale" made the Ocarina flicker; it was the default from docs/draw-path-plan.md
// 32.215) catches the render thread up before every such read, as any read of guest memory does. "stale" (selectable;
// relaxed, declared; resolved at startup) lets the
// read go on without catching R up (and without the query cache's fence release) when the range is a page that only
// counter reports touched: no image, descriptor pool or render target of E's posts, none the buffer cache wrote, and the
// GPU-written page bits fed (gpu_written_lists=cut). The value it reads may then lag the reports R has not played yet:
// the occlusion loops that poll them take the older one. Counted (macro_query_reads_stale on the Render thread line).
// Inactive, said in the log, with render_thread other than on. No alias.
inline constexpr std::array<Machine::Mode, 2> kMacroQueryReadsModes{{
    {"exact", "compat", ""},
    {"stale", "experimental",
     "selectable, relaxed, declared (the default from draw-path-plan.md 32.215 to 2026-11-29; the Ocarina flickers with it, "
     "critical-path-study.md 10.83): a macro's read of a counter report does not catch the "
     "render thread up when only reports touched its page (render_thread=on; inactive otherwise, said in the log); "
     "counted"},
}};
// acquire_equal (docs/critical-path-study.md 8.3 to 8.6, SL-3): how the front answers an AcquireEqual semaphore acquire
// without draining the back. "drain" (the default until docs/draw-path-plan.md 32.215) as before: a fresh one never
// answers from a published word, and every poll of a suspended one drains. "latched" (the default since; the model of
// xDarkWindx/xLichx 1d471c6, nx2.h
// Nx2SemaphoreWaiters and puller.cpp CanResumeAcquire): a poll of a suspended one waits for the latch the landing write
// lights (the back or the fence thread; the guest CPU is seen by the 1 ms valve), and a fresh one whose target the back
// published, with no release queued and the word in memory equal, goes on without the drain. Needs the notes of
// acquire_answer (it turns them on by itself). Read once. No alias.
inline constexpr std::array<Machine::Mode, 2> kAcquireEqualModes{{
    {"drain", "compat", ""},
    {"latched", "experimental",
     "default since draw-path-plan.md 32.215, SL-3: an equal acquire is not drained for: a suspended one waits for the "
     "latch of the landing write, a fresh one met by the published word and memory goes on"},
}};

// collector_reach (docs/gpu-contract-inventory.md 7.10.43, VM-1; video_core/texture_cache/collector_budget.h): how far a
// pass of the texture cache's garbage collector reaches. "legacy" is the pass of before: every image it looks at, taken or
// not, spends a cap of 256, so the images it may not take (costly to load, to be downloaded, decoding) at the cold end of
// the LRU can use the cap up before it reaches those it may. "skip-free" (the default on the dev; mitigation, who may be
// deleted does not change): an image the pass may not take does not spend that cap, and a second cap of 4096 images walked
// per pass bounds its cost. Read by the texture cache at every pass. No alias.
inline constexpr std::array<Machine::Mode, 2> kCollectorReachModes{{
    {"skip-free", "experimental",
     "mitigation: the collector's pass does not spend its cap of images looked at on images it may not take, and a cap "
     "of 4096 images walked bounds its cost; who may be deleted does not change; A/B against legacy owed before main"},
    {"legacy", "compat", ""},
}};
// native_read_back (docs/draw-path-plan.md 32.182; port of the read traps of xLichx 1d471c6): how GPU-written buffer data of
// a native channel (native tiling, BufferCache::AsyncBufferDownloads false) reaches guest memory. "fence" as before: a guest
// read of a cached page only notes its pages (cpu_read_ranges) and the GPU writes there are copied back at the next fence.
// "trap-early" (the default since docs/draw-path-plan.md 32.215; 32.188, after the early downloads of xLichx 1d471c6,
// BufferCache::RecordEarlyDownloads): a GPU write arms read traps on its pages instead of a fence copy; the guest's first
// read of an armed page that the GPU modified flushes it on demand (GPU::OnCPURead), the GPU side submitting the read's
// download without waiting for the host GPU (the reading guest thread waits for its tick and writes guest memory, 32.186
// step 2); armed pages drop the cores' cached read areas, and with reactive flushing off they lose read permission until
// that read (selective protection). The GPU writes over the pages the guest read before are copied back right after the
// dispatch that wrote them and at the end of each frame, so that a later read finds them landed or in flight. Other channels
// keep their copies at fences. "trap-early-check": as trap-early, and every read an early copy serves is compared with a
// synchronous download of the same bytes (slow; a difference is counted and logged). The modes "trap" and "trap-async" (the
// same traps without the early copies, and with a synchronous or an asynchronous read) are retired
// (docs/critical-path-study.md 10.7.3). Read once per process. No alias.
inline constexpr std::array<Machine::Mode, 3> kNativeReadBackModes{{
    {"fence", "compat", ""},
    {"trap-early", "experimental",
     "default since draw-path-plan.md 32.215: GPU-written data is copied back when the guest reads an armed page, the GPU "
     "writes over pages read before are copied back after their dispatch and at frame end (native channels only)"},
    {"trap-early-check", "experimental",
     "experiment: as trap-early, each read an early copy serves is compared with a synchronous download; off by "
     "default"},
}};
// diag_ceiling (docs/critical-path-study.md 10.3), a declared experiment, diagnostic only: "early-no-flush" records the early
// read-back copies (native_read_back=trap-early) as before but does not make the submit they ask for (after a dispatch, at
// frame end); they ride the next natural submit, to read the ceiling the forced submits cost. The image is unchanged (the
// traps still serve every read); read waits may grow. "off" changes nothing and logs nothing. Read once when the Vulkan
// rasterizer is created. No alias.
inline constexpr std::array<Machine::Mode, 2> kDiagCeilingModes{{
    {"off", "compat", ""},
    {"early-no-flush", "experimental",
     "experiment: diagnostic only; the early read-back copies do not force a submit, they ride the next one; read waits may "
     "grow"},
}};
// e2_samples_budget (docs/critical-path-study.md 10.37.2, 10.40 and 10.125 P2; video_core/e2_samples_budget.h), only with
// render_thread=on: what the samples budget charges a posted packet. "off" (the default until 10.125 P2) is the path of
// before. "e2-2a": a posted draw or clear is charged a step only when its zpass counter is on (E decides; the slot carries
// the decision to R's PrepareCounter). "e2-2" (the default since 10.125 P2): e2-2a plus, at the limit of a tail's steps or
// reports, the budget pays a packet and posts on (the seal happens on R) instead of lending. Inactive, said in the log,
// with render_thread other than on. Read once when the Vulkan rasterizer is created. No alias.
inline constexpr std::array<Machine::Mode, 3> kE2SamplesBudgetModes{{
    {"off", "compat", ""},
    {"e2-2a", "experimental",
     "experiment: render_thread=on only; a posted draw or clear with its zpass counter off is not charged to the samples "
     "budget"},
    {"e2-2", "experimental",
     "default since critical-path-study.md 10.125 P2, declared (10.40): e2-2a plus a packet paid at the limit of "
     "a tail's steps or reports instead of a lend; the samples counter then seals on the render thread (render_thread=on; "
     "inactive otherwise, said in the log); counted; A/B against off owed before main"},
}};
// docs/perf-ledger.md 6.4: reuses fast-UBO stream slices within the open command buffer while no write hits their
// range (tracked per guest slot and invalidated on CPU/GPU/DMA/command writes, deletes, fences and frame boundaries).
// "on" is the default; "off" restores per-draw stream copy; "verify" compares guest bytes against a CPU shadow copy on
// every kept fast-UBO bind and logs mismatches under [UniformKeep]. Read once when buffer/rasterizer run. No alias.
inline constexpr std::array<Machine::Mode, 5> kUniformKeepReuseModes{{
    {"on", "experimental",
     "reuses fast-UBO stream slices within the open command buffer while no write hits their range (perf-ledger 6.4)"},
    {"off", "compat", ""},
    {"verify", "experimental",
     "compares guest bytes against a CPU shadow copy on every kept fast-UBO bind and logs mismatches under "
     "[UniformKeep]"},
    {"pool", "experimental",
     "default since critical-path-study.md 10.259: reuses fast-UBO slices by address and size across ticks in a 4x4 MiB "
     "ring with NativeRootTables cache; on and off selectable"},
    {"pool-verify", "experimental", "compare pool hits with guest memory while copying uniforms as usual"},
}};
// exact_query_flush (docs/critical-path-study.md 10.108 and 10.125 P1; video_core/render_view.h DecideExactFlush and
// PostedQueryWords), only with render_thread=on: what a flush of guest memory (the Vulkan rasterizer's FlushRegion) does
// for a range no posted work can still touch. "off" (the default until 10.125 P1) catches the render thread up before
// every flush, as any read of guest memory did before. "on" (the default since 10.125 P1): a range clean in every cache asked (no image or render target of E's posts, no counter
// report the render thread has not run or that has not landed, no GPU write of the buffer cache) returns without the
// catch-up. "verify": the full flush, and each clean prediction is checked against guest memory ("VERIFY MISMATCH" in
// the log). Either feeds the maps of posted and active reports that payload_query_on_engine reads. Inactive, said in the
// log, with render_thread other than on. Read once when the Vulkan rasterizer is created. No alias.
inline constexpr std::array<Machine::Mode, 3> kExactQueryFlushModes{{
    {"off", "compat", ""},
    {"on", "experimental",
     "default since critical-path-study.md 10.125 P1, relaxed, declared (10.108): a guest memory flush of a range no "
     "posted work can touch does not catch the render thread up (render_thread=on; inactive otherwise, said in the log); "
     "counted; A/B against off owed before main"},
    {"verify", "experimental",
     "diagnostic: the full flush, each clean prediction compared with guest memory; a difference is logged as VERIFY "
     "MISMATCH"},
}};
// payload_query_on_engine (docs/critical-path-study.md 10.108, 10.125 P1 and 10.133 P1-B1; video_core/render_view.h
// DecidePayloadOnEngine and RoutePayloadOnEngine, same values as PayloadOnEngineMode), only with render_thread=on and
// exact_query_flush other than off (whose report maps it reads; inactive, said in the log, otherwise): "off" (the
// default until 10.125 P1) catches the render thread up before a Payload report it does not post, as before. "on" (the
// default since 10.125 P1): a Payload report that is not a fence runs at once on the engine's thread, without the
// catch-up, when the render thread cannot still write or read its bytes (no report it has not run or that has not
// landed there, no image, pool or render target of a posted packet). "verify": decided as on, run as off, the report's
// bytes read before the catch-up compared with the ones after it, before the report writes (a difference: the render
// thread wrote there in between). With exact_query_flush=verify either acts as off, said in the log: the control keeps
// the order of before (10.133 P1-B1). "fence" (10.129 Q1), last in the list: on, and a Payload report with a fence runs
// on the engine's thread too, when the fences are not delayed (the relaxed default) and coalesced_signal_wait=none (else
// the report catches up as with on); verify and on leave the reports with a fence on the path of before. Read once when
// the Vulkan rasterizer is created. No alias.
inline constexpr std::array<Machine::Mode, 4> kPayloadQueryOnEngineModes{{
    {"off", "compat", ""},
    {"on", "experimental",
     "default from critical-path-study.md 10.125 P1 until 10.259, relaxed, declared (10.108): a Payload report clear "
     "of the render thread's work runs on the engine's thread without a catch-up (needs exact_query_flush other than off "
     "and render_thread=on; inactive otherwise, said in the log); counted"},
    {"verify", "experimental",
     "diagnostic: the path of off, each report on would run on the engine's thread compared around the catch-up; a "
     "difference is counted (disagree) and logged"},
    {"fence", "experimental",
     "default since critical-path-study.md 10.259, relaxed, declared (10.129 Q1): on, and a Payload report with a fence "
     "runs on the engine's thread without a catch-up too, with the fences not delayed and coalesced_signal_wait=none "
     "(needs what on needs; inactive for the fences otherwise, said in the log); counted"},
}};
// list_cut_render_wait (docs/critical-path-study.md 10.129 N1; video_core/render_thread.h PlanCutRenderWait, same values),
// only with render_thread=on (inactive, said in the log, otherwise): how far the split's front waits for the render
// thread at a list cut, after the back reached the cut. "all": every posted packet and the back's carried operations,
// as before. "mark": only up to the guest write mark, the last packet that carries a write the render thread makes to
// guest memory without a loan (a report, a posted wait for idle's sync). "verify": the mark's wait, then the full one,
// with the guest words of the entry the front reads compared around it (render_thread.h CutWaitCounters).
// Read at each start of the split. No alias.
inline constexpr std::array<Machine::Mode, 3> kListCutRenderWaitModes{{
    {"all", "compat", ""},
    {"mark", "experimental",
     "relaxed, declared (critical-path-study.md 10.129 N1): a list cut waits for the render thread only up to its last "
     "packet that writes guest memory (render_thread=on; inactive otherwise, said in the log)"},
    {"verify", "experimental",
     "diagnostic: the mark's wait, then the full wait as with all, the entry's words compared around it; a difference "
     "is counted (disagree) and logged"},
}};
// list_cut_target (docs/critical-path-study.md 10.129 N2; video_core/render_thread.h PlanCutTarget, same values): the ring
// position a list cut of the split's front waits for the back to reach. "sync": everything sent before the entry with
// the sync bit, as before. "writer": only up to the last entry that may write guest memory through the GPU (an entry to
// an engine other than the 3D one, a 3D entry that is not a pure register write, a deferred call). "verify": the sync
// wait, the entry classified once the back passed the writer's target and again at the sync one (render_thread.h
// CutTargetCounters). Read at each start of the split. No alias.
inline constexpr std::array<Machine::Mode, 3> kListCutTargetModes{{
    {"sync", "compat", ""},
    {"writer", "experimental",
     "relaxed, declared (critical-path-study.md 10.129 N2): a list cut waits for the back only up to the last entry "
     "that may write guest memory through the GPU"},
    {"verify", "experimental",
     "diagnostic: the wait of sync, the entry classified at the writer's target and again at the sync one; a "
     "difference is counted (disagree) and logged"},
}};
// posted_blit (docs/critical-path-study.md 10.129 B1, 10.163 item 5, and 10.251/10.257 P2-B; video_core/render_view.h
// PostedBlitMode, same values): a Fermi2D surface copy whose acceleration is known before it runs. "off" (default until
// 10.163 item 5): E catches the render thread up and runs the copy. "on" (default since 10.163 item 5): E posts must_accelerate
// copies. "verify": path of off checking must_accelerate copies. "proven-verify": diagnostic checking non-must_accelerate
// copies proved by TextureCache::ConfirmedGpuImages. "proven": on, plus non-must_accelerate copies proved by
// ConfirmedGpuImages posted with must_accelerate=true on the proven packet; software copies stay synchronous. Acts only
// with render_thread=on (inactive otherwise, said in the log). No alias.
inline constexpr std::array<Machine::Mode, 5> kPostedBlitModes{{
    {"off", "compat", ""},
    {"on", "experimental",
     "default since critical-path-study.md 10.163 item 5, relaxed, declared (10.129 B1): a must_accelerate surface "
     "copy is posted to the render thread instead of catching it up (render_thread=on; inactive otherwise, said in the "
     "log); A/B against off owed before main"},
    {"verify", "experimental",
     "diagnostic: the path of off, each copy that would be posted checked to answer true; a false answer is counted "
     "(disagree) and logged"},
    {"proven-verify", "experimental",
     "diagnostic (critical-path-study.md 10.251, 10.257 P2-B): the path of off, checks non-must_accelerate copies "
     "proved by TextureCache::ConfirmedGpuImages against BlitImage; a false answer without external eviction is "
     "counted (proven_disagree) and logged"},
    {"proven", "experimental",
     "relaxed, declared (critical-path-study.md 10.251, 10.257 P2-B): on, plus non-must_accelerate copies proved by "
     "TextureCache::ConfirmedGpuImages posted with must_accelerate=true on the proven packet; software copies stay "
     "synchronous (render_thread=on; inactive otherwise, said in the log)"},
}};
// wfi_guest_sync (docs/critical-path-study.md 10.129 W1 and 10.163 item 5; video_core/render_view.h WfiGuestSyncMode, same
// values): the values the guest (Payload) streamer has still to copy into the host buffers when a wait for idle is posted
// to the render thread. "refuse" (the default until 10.163 item 5): the WFI is not posted, E catches the render thread up
// and synchronizes them, as before. "carry" (the default since 10.163 item 5): E takes them with SyncWrites' filter and the posted WFI carries them; the render thread copies them from a staging buffer
// into the targets E obtained. "verify": refused as with refuse, the list carry would take compared with the one
// SyncWrites writes after the catch-up (render_view.h CompareWfiGuestValues). Acts only with render_thread=on (inactive
// otherwise, said in the log). No alias.
inline constexpr std::array<Machine::Mode, 3> kWfiGuestSyncModes{{
    {"refuse", "compat", ""},
    {"carry", "experimental",
     "default since critical-path-study.md 10.163 item 5, relaxed, declared (10.129 W1): a posted wait for idle carries "
     "the guest streamer's pending values instead of catching the render thread up (render_thread=on; inactive "
     "otherwise, said in the log); A/B against refuse owed before main"},
    {"verify", "experimental",
     "diagnostic: the path of refuse, the values carry would take compared with the ones synchronized after the "
     "catch-up; a difference is counted (disagree) and logged"},
}};
// coalesced_signal_wait (docs/critical-path-study.md 10.129 F1, 10.133; video_core/render_view.h CoalescedSignalWaitMode, same
// values): what E does before the rasterizer's wrappers of FenceManager::SignalFenceCoalesced and
// SignalFenceCoalescedDeferred (a QMD semaphore release, a Payload report with a fence). "catchup": E catches the render
// thread up first, as before. "none": with the fences not delayed (the relaxed default) the signal only runs the operation or
// appends it to E's list and touches no state of the render thread, so E does not reach it; with the fences delayed the
// signal is a regular fence and E catches up as with catchup (the decision is read once and handed to the fence manager).
// No verify (there is no value to compare; the counter says how many signals found R behind). Acts only with render_thread=on
// (inactive otherwise, said in the log). No alias.
inline constexpr std::array<Machine::Mode, 2> kCoalescedSignalWaitModes{{
    {"catchup", "compat", ""},
    {"none", "experimental",
     "default since critical-path-study.md 10.259, relaxed, declared (10.129 F1): a coalesced signal with the fences "
     "not delayed does not catch the render thread up (render_thread=on; inactive otherwise, said in the log)"},
}};
// posted_buffer_ops (docs/critical-path-study.md 10.129 B2, 10.133; video_core/render_view.h PostedBufferOpsMode, same
// values): a DMA buffer copy or clear (AccelerateDMA::BufferCopy, BufferClear), which uses only the buffer cache and needs
// the render thread only because it records into the scheduler. "off": the DMA engine catches the render thread up when it
// asks for the accelerator, as before. "staged": the copies with an image catch up there; a buffer operation asks the
// three conditions (fences not delayed, the stream-write guard for its ranges, no list page at the destination), catches
// up, and runs in a detached command scope replayed on E (same thread). "on": as staged, but an operation that meets the
// three conditions stamps its destination and posts its commands as a BufferOp packet without catching up. A failed
// condition takes the path of before, counted by reason. Acts only with render_thread=on (inactive otherwise, said in the
// log). No alias. The third operation (docs/critical-path-study.md 10.141 IU1, 10.171 item 4): an inline upload over pages
// a cache holds (RasterizerVulkan::AccelerateInlineToMemory), under the same conditions and only with render_marks=ledger.
inline constexpr std::array<Machine::Mode, 3> kPostedBufferOpsModes{{
    {"off", "compat", ""},
    {"staged", "experimental",
     "diagnostic: a DMA buffer copy or clear (or, with render_marks=ledger, an inline upload) that could be posted runs in "
     "a detached command scope replayed on the back thread after the catch-up of before"},
    {"on", "experimental",
     "relaxed, declared (critical-path-study.md 10.133 B2, 10.141 IU1): a DMA buffer copy or clear (or, with "
     "render_marks=ledger, an inline upload) whose fences, guard and list pages allow it is posted to the render thread "
     "instead of catching it up (render_thread=on; inactive otherwise, said in the log)"},
}};
// cpu_write_texture_notice (docs/critical-path-study.md 10.126 G1 consumer 3, 10.133 T2; video_core/draw_shortcuts.h
// NoteTextureNotice and CompleteTextureNotices): the texture half of a guest CPU write the buffer cache does not hold
// (RasterizerVulkan::OnCPUWrite). "locked": the texture cache lock and its WriteMemory before the store, as before. "map":
// a range whose pages all carry the texture owner's quiet bit (video_core/quiet_pages.h, QuietOwner::Texture) is noted
// and tested again after the store behind a full fence, told then only if the owner armed in between; any other range
// takes the path of before, before the store; the locked path sets the bit of pages it finds without an image to mark.
// "verify": the path of locked, with each range the bits call quiet judged against the classification under the lock (a
// difference is counted, disagree, and logged). The shader half (pipeline_cache.InvalidateRegion) and the buffer half do
// not change. Vulkan only (OpenGL and the null renderer stay on the path of before; the Vulkan rasterizer says the mode in
// effect as [CpuWriteTextureNotice]). No alias.
inline constexpr std::array<Machine::Mode, 3> kCpuWriteTextureNoticeModes{{
    {"locked", "compat", ""},
    {"map", "experimental",
     "relaxed, declared (critical-path-study.md 10.133 T2): a guest write whose pages the texture owner left quiet is "
     "not told to the texture cache before the store, but tested again after it (Vulkan only; the other renderers stay "
     "locked)"},
    {"verify", "experimental",
     "diagnostic: the path of locked, each range the texture owner's bits call quiet judged against the classification "
     "under the lock; a difference is counted (disagree) and logged"},
}};
// compute_sides (docs/critical-path-study.md 10.141 DC1; video_core/render_view.h ComputeSidesMode, same values): the order
// of the parts of a compute dispatch's configuration (Vulkan ComputePipeline::Configure), on the thread of before, nothing
// posted. "joint": the order of before (the texture side's resolution between the buffer side's binds and its update).
// "split": the buffer side whole before the texture side, as a posted draw; a pipeline with texel buffers stays joint
// (counted). No verify (the same dispatch is not configured twice). Vulkan only. No alias.
inline constexpr std::array<Machine::Mode, 2> kComputeSidesModes{{
    {"joint", "compat", ""},
    {"split", "experimental",
     "diagnostic: a compute dispatch configures its buffer side whole before its texture side, on the same thread "
     "(critical-path-study.md 10.141 DC1; texel buffer pipelines stay joint, counted)"},
}};
// posted_fence (docs/critical-path-study.md 10.141 FN1 as shrunk by 10.147 FN1-B3; 10.142 FN1-B1; video_core/render_view.h
// PostedFenceMode, same values): nothing is posted, so the name is the family's, the effect is only a skip. "off": the
// rasterizer's ReleaseFences(false) catches R up and asks the fence manager, as before. "on": it is skipped when the
// pending-coalesced mark is off and R is caught up (the fence manager would do nothing), on E only; any other release, and
// every other entry of the fence manager (sync point, reference, pending work, sync operation, fence behind, the plain
// fence), reaches R as before and is counted by entry. Acts only with render_thread=on (inactive otherwise, said in the
// log). No verify and no alias.
// "post" (docs/critical-path-study.md 10.176 item 2, FN2, with 10.178 FN2-B1 and FN2-D1): on's skip, and SignalSyncPoint,
// SignalReference and a ReleaseFences(false) whose coalesced mark is owed a fence are posted as a Fence packet the render
// thread plays, when the back's query streamers are quiet; otherwise they reach R, counted by reason. Acts only with
// render_thread=on and download_lots=positional; otherwise it acts as on, said in the log.
inline constexpr std::array<Machine::Mode, 3> kPostedFenceModes{{
    {"off", "compat", ""},
    {"on", "experimental",
     "relaxed, declared (critical-path-study.md 10.147 FN1): ReleaseFences(false) with the pending-coalesced mark off and "
     "the render thread caught up is skipped on the back thread, with no catch-up and no fence manager call "
     "(render_thread=on; inactive otherwise, said in the log)"},
    {"post", "experimental",
     "critical-path-study.md 10.176 FN2: on's skip, and a sync point, a reference fence and a release owed by the "
     "coalesced mark are posted as a Fence packet the render thread plays (render_thread=on and "
     "download_lots=positional; acts as on otherwise, said in the log)"},
}};
// HT3 (docs/critical-path-study.md 10.176): the producer-copy diagnostic is retired. The draw still
// borrows the render thread to download GPU-written handle tables and records until staged reads are available.
inline constexpr std::array<Machine::Mode, 2> kHandleTableReadModes{{
    {"lend", "compat", ""},
    {"staged", "experimental",
     "default since critical-path-study.md 10.259: read GPU-written handle table bytes on the render thread via "
     "staging; lend selectable"},
}};
// uniform_keep_index (docs/critical-path-study.md 10.145 UB1; video_core/page_ledger.h UniformKeepIndex::Mode, same values):
// how a guest write finds the uniform keeps it ends (BufferCache::NoteUniformWrite). "sweep": every slot is tested, the path
// of before (with EDEN_KEEP_PAGE_FILTER's filter when that key is on). "page": the ledger's uniform keep owner answers
// first, and only the keeps on the write's pages are tested; an index in doubt (full, or a range past the space) sweeps,
// counted. "verify": the sweep decides, and the set the index would have ended is compared with it (a difference is
// counted, disagree, and logged). Acts only where keeps exist (uniform_keep_reuse not off, the Vulkan backend); said once
// as [UniformKeepIndex]; counters on the "Uniform keep index" line. No alias.
inline constexpr std::array<Machine::Mode, 3> kUniformKeepIndexModes{{
    {"sweep", "compat", ""},
    {"page", "experimental",
     "a guest write looks up the uniform keeps it ends by the pages of the ledger's uniform keep owner instead of "
     "testing every slot; an index in doubt sweeps (critical-path-study.md 10.145 UB1; where keeps exist)"},
    {"verify", "experimental",
     "diagnostic: the sweep decides, and the keeps the page index would have ended are compared with it; a difference "
     "is counted (disagree) and logged"},
}};
// render_marks (docs/critical-path-study.md 10.140 U4, 10.153; video_core/page_ledger.h RenderMarks::Mode, same values): what
// the back thread's stream-write guard asks before a write while the render thread has packets to play (render_thread=on;
// inactive otherwise, said in the log). "sticky": the render marks of before (a page that ever held an image, a pool or a
// report catches the render thread up to everything posted). "ledger": the page ledger answers: a live image (or a shader
// page, or a report made and not landed) catches it up to everything posted; otherwise the page's pending position, and
// the kept pools' last use, catch it up only to that packet; a page with neither runs ahead, stamped. "verify": sticky
// decides, and the ledger's answer is compared with it: the ledger waiting where the marks run ahead is counted (disagree,
// must be 0) and logged; the ledger letting a write go that the marks hold is counted by reason, and the images the
// render thread registered over it meanwhile are counted (shadow_read_ahead, must be 0); a report the render thread runs
// over a page with no position is counted (uncovered, must be 0). Said once as [RenderMarks]; counters on the "Render
// marks" line. No alias.
inline constexpr std::array<Machine::Mode, 3> kRenderMarksModes{{
    {"sticky", "compat", ""},
    {"ledger", "experimental",
     "the stream-write guard asks the page ledger: a live image catches the render thread up to everything posted, a "
     "pending position only up to its packet (critical-path-study.md 10.153 U4; render_thread=on)"},
    {"verify", "experimental",
     "diagnostic: the sticky marks decide, and the ledger's answer is compared with them; the ledger waiting where the "
     "marks run ahead is counted (disagree) and logged"},
}};
// read_landing (docs/critical-path-study.md 10.163 item 2, LR1, and 10.171 item 2; video_core/buffer_cache/read_downloads.h
// LandBatchObserved): how the buffer cache lands the read downloads a call pops (LandReadDownloads: the reading guest
// thread, TickFrame, the sync operation). "entry" (the default until 10.171 item 2): each entry takes two photos of the CPU
// writes held (every manager's ForEachHeld, before and after it writes), the path of before. "batch" (the default since
// 10.171 item 2): one photo before the first entry and one after the last; the conditions of the entry
// landing hold for the whole batch (a held write over any entry or an apply pending drops every early entry whole; a race
// or a Gather after takes every early entry that wrote out of early_landed), more conservative, never less. Acts only where
// read downloads exist (native_read_back other than fence, Vulkan with memory maps); said once as [ReadLanding]; counters
// on the "Read landing" line. No alias.
inline constexpr std::array<Machine::Mode, 2> kReadLandingModes{{
    {"entry", "compat", ""},
    {"batch", "experimental",
     "default since critical-path-study.md 10.171 item 2: the read downloads a call lands take one photo of the held "
     "CPU writes before the first and one after the last, not two each; a marked batch drops every early entry "
     "(10.163 LR1); A/B against entry done (10.170, 10.173)"},
}};
// posted_dispatch (docs/critical-path-study.md 10.153 DC3 with the decisions of 10.168 item 2; video_core/render_view.h
// PostedDispatchMode, same values): a direct compute dispatch. "off": the dispatch catches the render thread up and runs
// whole on the back thread, as before. "on": a dispatch none of the counted refusals applies to (render_view.h
// DecideDispatchPost) is posted: the back thread captures the handle words, runs the buffer half with its commands
// detached in two segments, marks the compute TIC and TSC as guarded pools and the written images' pages, and the render
// thread plays the segment before, the texture half, the bind and the dispatch, then the segment after. List page copies
// and early downloads left by the dispatch are recorded on the back thread after the post, the render thread caught up
// first (counted). Acts only with render_thread=on and compute_sides=split (inactive otherwise, said in the log as
// [PostedDispatch]); counters on the "Posted dispatch" line. Vulkan only. No verify and no alias.
inline constexpr std::array<Machine::Mode, 2> kPostedDispatchModes{{
    {"off", "compat", ""},
    {"on", "experimental",
     "relaxed, declared (critical-path-study.md 10.153 DC3): a direct compute dispatch is posted to the render thread "
     "instead of catching it up; its texture half and its dispatch are recorded there (render_thread=on and "
     "compute_sides=split; inactive otherwise, said in the log)"},
}};
// download_lots (docs/critical-path-study.md 10.152 SB2, with 10.154 and SB2-B1 of 10.163; foundation, AGENTS.md 4.2;
// video_core/buffer_cache/download_lots.h Mode, same values): the buffer cache's download lots (the fence's and early_pending).
// "direct": every addition goes to the cache's lot, as before. "positional": an addition the back makes while it prepares a
// posted packet waits in that packet's lot; the back folds the lots of the packets it sees played before it uses a slot, and
// a commit takes the lots up to its position. Nothing changes for the game while every fence catches the render thread up
// (the commit's position is then every packet). Acts only with render_thread=on on Vulkan (inactive otherwise, said in the
// log as [DownloadLots]); counters on the "Download lots" line. No verify and no alias.
inline constexpr std::array<Machine::Mode, 2> kDownloadLotsModes{{
    {"direct", "compat", ""},
    {"positional", "experimental",
     "foundation (critical-path-study.md 10.152 SB2): a download the back queues while it prepares a posted packet waits "
     "in that packet's lot until a commit at or after the packet takes it (render_thread=on; inactive otherwise, said "
     "in the log)"},
}};
// submit_in_packet (docs/critical-path-study.md 10.152 SB3, with the condition of 10.159; foundation, AGENTS.md 4.2;
// video_core/submit_in_packet.h Mode, same values): the render thread's submission inside a posted packet. "off": the samples
// counter's Finish (PrepareCounter) as before, its wait through the cap. "on": inside a posted packet that submission is
// SubmitInPacket (a Flush that publishes no cap, counted by reason) and the wait is for the tick the render thread recorded
// into, on the device, without the cap; a tick the back stamped still waits through the cap. Acts only with
// render_thread=on on Vulkan (inactive otherwise, said in the log as [SubmitInPacket]); counters on the "Submit in packet"
// line. No verify and no alias.
inline constexpr std::array<Machine::Mode, 2> kSubmitInPacketModes{{
    {"off", "compat", ""},
    {"on", "experimental",
     "foundation (critical-path-study.md 10.152 SB3): inside a posted packet the samples counter submits without "
     "publishing a cap and waits for its recording tick on the device (render_thread=on; inactive otherwise, said in "
     "the log)"},
}};
// guest_read_protection (docs/critical-path-study.md 10.164 with 10.168 item 1, 10.178, 10.231, 10.234, 10.237;
// core/read_trap_pages.h Protection, same values): who stops a guest read of a cached page. "blanket": every cached
// page traps every read (reactive flushing), the path of before. "owner": only pages with a GPU owner trap (GR2; Vulkan
// with read traps, reactive flushing, fastmem and not NCE, otherwise runs as blanket, said in the log). "verify":
// blanket, with the owner map kept in shadow (buffer and image owners arm it and drop the cores' read areas, reads
// disarm it) and every GetFlushArea that finds a flush compared with it (a finding with no armed page under the read is
// disagree, counted and logged); only on Vulkan with read traps and reactive flushing on, otherwise blanket, said in the
// log. Said once as [GuestReadProtection]; counters on the "Guest read protection" line. No alias.
inline constexpr std::array<Machine::Mode, 3> kGuestReadProtectionModes{{
    {"blanket", "compat", ""},
    {"owner", "experimental",
     "only guest pages with a GPU owner stop the guest's reads (critical-path-study.md 10.231 GR2; Vulkan, read traps, "
     "reactive flushing, fastmem, not NCE; runs as blanket otherwise, said in the log)"},
    {"verify", "experimental",
     "diagnostic: the blanket protection, with the owner map kept in shadow; a flush a read finds over no armed page "
     "is counted (disagree) and logged (critical-path-study.md 10.164)"},
}};
// cpu_write_buffer_notice (docs/critical-path-study.md 10.143 BW, with BW-B1 of 10.147, 10.176 item 5, and 10.232 /
// 10.235 / 10.238 / 10.240 / 10.243 BW3; video_core/buffer_cache/buffer_write_states.h): the buffer cache's half of a
// guest CPU write. "locked": OnCPUWrite under buffer_cache.mutex, as before; no write state is kept (the lock's hooks
// test one pointer). "verify" (BW2): the same path, and the buffer cache keeps a 2-bit write state per page (put at the
// lock's outermost release, revoked wherever the words change); every OnCPUWrite compares, under the lock, the states of
// its pages with the words of now (a state they contradict is a disagreement, counted and logged: it must be 0) and
// counts the writes that would take the transition or skip the buffer half without the lock. "self" (BW3): a guest CPU
// core's write whose 4 KiB pages are all clean or quiet skips buffer_cache.mutex before the store and claims or falls
// back in two phases after it, with same-list consumer draining on GPUBack. quiet is put only with
// uniform_keep_index=page or uniform_keep_reuse=off (BW-B1); otherwise only clean, said in the log. Vulkan only (said in
// the log as [CpuWriteBufferNotice]); counters on its line every 600 frames. No alias.
inline constexpr std::array<Machine::Mode, 3> kCpuWriteBufferNoticeModes{{
    {"locked", "compat", ""},
    {"verify", "experimental",
     "diagnostic: the buffer cache keeps a write state per page and every locked guest CPU write compares it with the "
     "cache's words (disagree must be 0) and counts the writes that would go without the lock (critical-path-study.md "
     "10.143 BW2)"},
    {"self", "experimental",
     "relaxed, declared (critical-path-study.md 10.232 BW3): a guest core's CPU write whose 4 KiB pages are all clean "
     "or quiet skips buffer_cache.mutex before the store and claims or falls back in two phases after it (Vulkan only; "
     "inactive otherwise, said in the log)"},
}};
// query_copy_wait (docs/env-switches.md; video_core/query_cache/sample_segments.h CopyWait): how the copies of the
// occlusion samples wait for their queries (vk_query_cache.cpp SamplesStreamer::Checkpoint). "wait": the wait bit on
// every copy, exact. "last" (relaxed, declared): only the copy of a packet's newest query waits, and a transfer barrier
// orders the others, without the wait, after it; it assumes the queue completes queries in order. "auto" (the default):
// last on the AMD drivers, which wait on each query of a waiting copy separately, and wait on the others; resolved by
// the query cache, which knows the device, and said once as [QueryCopyWait]. No alias.
inline constexpr std::array<Machine::Mode, 3> kQueryCopyWaitModes{{
    {"auto", "experimental",
     "new default: last on the AMD drivers, wait on the others; A/B on AMD and NVIDIA owed before main"},
    {"wait", "compat", ""},
    {"last", "experimental",
     "relaxed: an occlusion sample copy waits for the newest query of its packet only, assuming the queue completes "
     "queries in order"},
}};
// policy inline_upload_defer (caches is the default; ported/adapted from FEFW 74c9f38e78 / EDEN_INLINE_DEFER):
// when RasterizerVulkan::AccelerateInlineToMemory falls back past quiet-page / posted paths and does not upload
// in place, whether cache invalidations wait for the next FlushCaching (merged with other writes).
// "immediate" (0): invalidate buffer, texture, and shader caches immediately.
// "caches"    (1, default): defer buffer and shader cache invalidation to FlushCaching (texture still invalidated).
// "all"       (2): defer texture cache invalidation as well (mitigation: readback/present before FlushCaching).
// Alias EDEN_INLINE_DEFER accepts 0, 1 or 2. Read once by RasterizerVulkan.
inline std::optional<size_t> InlineUploadDeferAlias(const char* raw) {
    if (raw == nullptr) {
        return std::nullopt;
    }
    const std::string_view value{raw};
    if (value == "0") {
        return 0;
    }
    if (value == "1") {
        return 1;
    }
    if (value == "2") {
        return 2;
    }
    return std::nullopt;
}

inline constexpr std::array<Machine::Mode, 3> kInlineUploadDeferModes{{
    {"immediate", "compat", ""},
    {"caches", "experimental",
     "new default: non-quiet fallback inline uploads not uploaded in-place defer buffer and shader cache invalidations "
     "to FlushCaching; A/B against immediate owed before main"},
    {"all", "experimental", "mitigation: also defers texture cache invalidation to FlushCaching"},
}};
// feedback_barrier (video_core/feedback_barrier.h): when a draw that samples the bound depth image ends the render pass.
// "always" (the code before) ends it at every such draw. "written" (default) ends it only when the open pass recorded a
// depth or stencil write since it began (or a clear waits): otherwise the draw reads what the pass loaded, already ordered
// by the barrier at the end of the previous pass. Ocarina: ~36,000 render pass ends a second came from this check (EDEN_RP_BREAKS), the
// device ran ~93% busy at 66 W; "written" took it from 40.3 to 49.3 FPS. Counted as [FeedbackBarrier]. Read once per
// process. No alias.
inline constexpr std::array<Machine::Mode, 2> kFeedbackBarrierModes{{
    {"always", "compat", ""},
    {"written", "experimental",
     "new default: a draw sampling the bound depth image ends the render pass only when the pass wrote depth or stencil "
     "since it began; A/B against always owed before main"},
}};
// color_feedback (video_core/feedback_barrier.h): when a draw that samples one of its colour render targets ends the render
// pass. "guest" (the code before) ends it only under a pending guest fragment barrier. "written" (default) also ends it
// whenever a pass is open or a clear waits (an open pass is taken as written): AMD read 64x64 blocks an earlier draw of
// the same pass had not written back as 0 (Bananza's punch tutorial video panel, a checkerboard). PC AMD cave A/B, 2 runs
// each: 58.1/58.8 FPS without, 58.9/58.1 with, within the noise. Counted as [ColorFeedback]. Read once per process. No
// alias.
inline constexpr std::array<Machine::Mode, 2> kColorFeedbackModes{{
    {"guest", "compat", ""},
    {"written", "experimental",
     "new default: a draw sampling one of its colour render targets ends the open render pass without a guest fragment "
     "barrier; A/B against guest owed before main"},
}};
// draw_handoff (docs/draw-path-plan.md 32.193, 32.207) is gone (32.214: lean no gain over the noise): an EDEN_POLICY item
// that names it is an unknown policy, an error, and EDEN_POLICY is not applied.
// native_acquire_answer (docs/draw-path-plan.md 27, C-3) is gone (28.2, C3-B1: its verify mode read the semaphore word
// before the drain, racing a guest CPU store): an EDEN_POLICY item that names it is an unknown policy, an error, and
// EDEN_POLICY is not applied.
inline constexpr std::array<Machine::Entry, 51> kEntries{{
    {"held_write_grain",
     kGrainModes,
     0,
     Machine::Boundary::Process,
     "EDEN_DIRTY_GRAIN",
     GrainAlias,
     "4 or 64",
     {}},
    {"contained_images", kContainedImagesModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"native_gpu_time", kNativeGpuTimeModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"barrier_noop_fallback", kBarrierNoopFallbackModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"texture_handle_float_arm", kTextureHandleFloatArmModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"native_table_pointers", kNativeTablePointersModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"native_form_bits", kNativeFormBitsModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"native_acquire_fences", kNativeAcquireFencesModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"vk_pipeline_cache", kVkPipelineCacheModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"gpu_written_lists", kGpuWrittenListsModes, 2, Machine::Boundary::Process, "", nullptr, "", {}},
    {"held_write_answer", kHeldWriteAnswerModes, 1, Machine::Boundary::Process, "", nullptr, "", {}},
    {"macro_memory_reads", kMacroMemoryReadsModes, 2, Machine::Boundary::Process, "", nullptr, "", {}},
    {"diag_skip", kDiagSkipModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"guest_counter_read", kGuestCounterReadModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"gpu_list_reads", kGpuListReadsModes, 2, Machine::Boundary::Process, "", nullptr, "", {}},
    {"superseded_targets", kSupersededTargetsModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"render_thread", kRenderThreadModes, 1, Machine::Boundary::Process, "", nullptr, "", {}},
    {"acquire_answer", kAcquireAnswerModes, 1, Machine::Boundary::Process, "", nullptr, "", {}},
    {"gpu_thread_placement", kGpuThreadPlacementModes, 1, Machine::Boundary::Process, "", nullptr, "", {}},
    {"capture_compat", kCaptureCompatModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"macro_query_reads", kMacroQueryReadsModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"collector_reach", kCollectorReachModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"acquire_equal", kAcquireEqualModes, 1, Machine::Boundary::Process, "", nullptr, "", {}},
    {"native_read_back", kNativeReadBackModes, 1, Machine::Boundary::Process, "", nullptr, "", {}},
    {"diag_ceiling", kDiagCeilingModes, 1, Machine::Boundary::Process, "", nullptr, "", {}},
    {"e2_samples_budget", kE2SamplesBudgetModes, 2, Machine::Boundary::Process, "", nullptr, "", {}},
    {"uniform_keep_reuse", kUniformKeepReuseModes, 3, Machine::Boundary::Process, "", nullptr, "", {}},
    {"exact_query_flush", kExactQueryFlushModes, 1, Machine::Boundary::Process, "", nullptr, "", {}},
    {"payload_query_on_engine", kPayloadQueryOnEngineModes, 3, Machine::Boundary::Process, "", nullptr, "", {}},
    {"list_cut_render_wait", kListCutRenderWaitModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"list_cut_target", kListCutTargetModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"posted_blit", kPostedBlitModes, 1, Machine::Boundary::Process, "", nullptr, "", {}},
    {"wfi_guest_sync", kWfiGuestSyncModes, 1, Machine::Boundary::Process, "", nullptr, "", {}},
    {"coalesced_signal_wait", kCoalescedSignalWaitModes, 1, Machine::Boundary::Process, "", nullptr, "", {}},
    {"posted_buffer_ops", kPostedBufferOpsModes, 2, Machine::Boundary::Process, "", nullptr, "", {}},
    {"cpu_write_texture_notice", kCpuWriteTextureNoticeModes, 1, Machine::Boundary::Process, "", nullptr, "", {}},
    {"compute_sides", kComputeSidesModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"posted_fence", kPostedFenceModes, 1, Machine::Boundary::Process, "", nullptr, "", {}},
    {"handle_table_read", kHandleTableReadModes, 1, Machine::Boundary::Process, "", nullptr, "", {}},
    {"uniform_keep_index", kUniformKeepIndexModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"render_marks", kRenderMarksModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"read_landing", kReadLandingModes, 1, Machine::Boundary::Process, "", nullptr, "", {}},
    {"posted_dispatch", kPostedDispatchModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"download_lots", kDownloadLotsModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"submit_in_packet", kSubmitInPacketModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"guest_read_protection", kGuestReadProtectionModes, 1, Machine::Boundary::Process, "", nullptr, "", {}},
    {"cpu_write_buffer_notice", kCpuWriteBufferNoticeModes, 2, Machine::Boundary::Process, "", nullptr, "", {}},
    {"query_copy_wait", kQueryCopyWaitModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"inline_upload_defer",
     kInlineUploadDeferModes,
     1,
     Machine::Boundary::Process,
     "EDEN_INLINE_DEFER",
     InlineUploadDeferAlias,
     "0, 1 or 2",
     {}},
    {"feedback_barrier", kFeedbackBarrierModes, 1, Machine::Boundary::Process, "", nullptr, "", {}},
    {"color_feedback", kColorFeedbackModes, 1, Machine::Boundary::Process, "", nullptr, "", {}},
}};

/// Projection of native_table_pointers, in the order of what each level binds (HostTranslateInfo takes the same values).
enum class NativeTablePointers : std::uint8_t { Off = 0, Bind = 2 };

/// Projection of vk_pipeline_cache, in the order of its modes. Auto is resolved against the driver by the Vulkan
/// pipeline cache (video_core/renderer_vulkan/pipeline_cache_owner.h), not here: the registry does not know the device.
enum class VkPipelineCacheOwner : std::uint8_t { Auto = 0, App = 1 };

/// Projection of macro_memory_reads, in the order of its modes (docs/draw-path-plan.md 14).
enum class MacroMemoryReads : std::uint8_t { Drain = 0, Verify = 1, Snapshot = 2 };

/// Projection of native_read_back, in the order of its modes (docs/draw-path-plan.md 32.182).
enum class NativeReadBack : std::uint8_t { Fence = 0, TrapEarly = 1, TrapEarlyCheck = 2 };
[[nodiscard]] constexpr const char* NativeReadBackName(NativeReadBack mode) {
    return mode == NativeReadBack::TrapEarly        ? "trap-early"
           : mode == NativeReadBack::TrapEarlyCheck ? "trap-early-check"
                                                    : "fence";
}
/// Whether a read's download is left in flight for the reading guest thread (every mode with traps; 32.186 step 2 and
/// 32.188).
[[nodiscard]] constexpr bool NativeReadBackAsync(NativeReadBack mode) {
    return mode != NativeReadBack::Fence;
}
/// Whether GPU writes over the pages read before are copied back early (docs/draw-path-plan.md 32.188).
[[nodiscard]] constexpr bool NativeReadBackEarly(NativeReadBack mode) {
    return mode != NativeReadBack::Fence;
}
/// Whether the mode takes read traps (every mode but fence; docs/draw-path-plan.md 32.182 and 32.186).
[[nodiscard]] constexpr bool NativeReadBackTraps(NativeReadBack mode) {
    return mode != NativeReadBack::Fence;
}
/// docs/draw-path-plan.md 32.216 (D6): the mode in effect on the session's backend. Only the Vulkan rasterizer lands
/// what a read trap asks for; elsewhere the selection runs as fence (no traps armed), so native_acquire_fences=idle falls
/// back to quiet by its own rule (32.202). VideoCore::EffectiveNativeReadBack applies it and says it once.
[[nodiscard]] constexpr NativeReadBack NativeReadBackOnBackend(NativeReadBack selected, bool vulkan) {
    return vulkan ? selected : NativeReadBack::Fence;
}

/// Projection of render_thread, in the order of its modes.
enum class RenderThread : std::uint8_t { Off = 0, On = 1 };

/// Projection of diag_skip, in the order of its modes (docs/draw-path-plan.md 16.1).
enum class DiagSkip : std::uint8_t { Off = 0, DrawCalls = 1, Draws = 2, DrawsDispatches = 3 };

/// Projection of diag_ceiling, in the order of its modes (docs/critical-path-study.md 10.3).
enum class DiagCeiling : std::uint8_t { Off = 0, EarlyNoFlush = 1 };

/// Projection of e2_samples_budget, in the order of its modes (docs/critical-path-study.md 10.37.2;
/// video_core/e2_samples_budget.h Mode takes the same values).
enum class E2SamplesBudget : std::uint8_t { Off = 0, Zpass = 1, Full = 2 };

/// Projection of gpu_list_reads, in the order of its modes (docs/gpu-produced-data-plan.md 15.59).
enum class GpuListReads : std::uint8_t { Entry = 0, Verify = 1, Auto = 2 };

/// Projection of acquire_answer, in the order of its modes (video_core/engines/acquire_answer.h Mode takes the same values).
enum class AcquireAnswer : std::uint8_t { Drain = 0, Noted = 1, Verify = 2 };

/// Projection of native_acquire_fences, in the order of its modes (docs/speed-round.md V1.2 and V9.1).
enum class NativeAcquireFences : std::uint8_t { Idle = 0, Force = 1, Quiet = 2 };

/// Projection of uniform_keep_reuse, in the order of its modes (docs/perf-ledger.md 6.4).
enum class UniformKeepReuse : std::uint8_t { On = 0, Off = 1, Verify = 2, Pool = 3, PoolVerify = 4 };

/// Projection of exact_query_flush, in the order of its modes (docs/critical-path-study.md 10.125 P1).
enum class ExactQueryFlush : std::uint8_t { Off = 0, On = 1, Verify = 2 };

/// Projection of payload_query_on_engine, in the order of its modes (docs/critical-path-study.md 10.133 P1-B1;
/// video_core/render_view.h PayloadOnEngineMode has the same values).
enum class PayloadQueryOnEngine : std::uint8_t { Off = 0, On = 1, Verify = 2, Fence = 3 };

/// Projection of list_cut_render_wait, in the order of its modes (docs/critical-path-study.md 10.129 N1;
/// video_core/render_thread.h CutRenderWait has the same values).
enum class ListCutRenderWait : std::uint8_t { All = 0, Mark = 1, Verify = 2 };

/// Projection of list_cut_target, in the order of its modes (docs/critical-path-study.md 10.129 N2;
/// video_core/render_thread.h CutTarget has the same values).
enum class ListCutTarget : std::uint8_t { Sync = 0, Writer = 1, Verify = 2 };

/// Projection of posted_blit, in the order of its modes (docs/critical-path-study.md 10.129 B1 and 10.251/10.257 P2-B;
/// video_core/render_view.h PostedBlitMode has the same values).
enum class PostedBlit : std::uint8_t { Off = 0, On = 1, Verify = 2, ProvenVerify = 3, Proven = 4 };

/// Projection of wfi_guest_sync, in the order of its modes (docs/critical-path-study.md 10.129 W1;
/// video_core/render_view.h WfiGuestSyncMode has the same values).
enum class WfiGuestSync : std::uint8_t { Refuse = 0, Carry = 1, Verify = 2 };

/// Projection of coalesced_signal_wait, in the order of its modes (docs/critical-path-study.md 10.129 F1;
/// video_core/render_view.h CoalescedSignalWaitMode has the same values).
enum class CoalescedSignalWait : std::uint8_t { Catchup = 0, None = 1 };

/// Projection of posted_buffer_ops, in the order of its modes (docs/critical-path-study.md 10.133 B2;
/// video_core/render_view.h PostedBufferOpsMode has the same values).
enum class PostedBufferOps : std::uint8_t { Off = 0, Staged = 1, On = 2 };

/// Projection of cpu_write_texture_notice, in the order of its modes (docs/critical-path-study.md 10.133 T2).
enum class CpuWriteTextureNotice : std::uint8_t { Locked = 0, Map = 1, Verify = 2 };

/// Projection of compute_sides, in the order of its modes (docs/critical-path-study.md 10.141 DC1;
/// video_core/render_view.h ComputeSidesMode has the same values).
enum class ComputeSides : std::uint8_t { Joint = 0, Split = 1 };
/// Projection of posted_fence, in the order of its modes (docs/critical-path-study.md 10.147 FN1;
/// video_core/render_view.h PostedFenceMode has the same values).
enum class PostedFence : std::uint8_t { Off = 0, On = 1, Post = 2 };
/// Projection of uniform_keep_index, in the order of its modes (docs/critical-path-study.md 10.145 UB1;
/// video_core/page_ledger.h UniformKeepIndex::Mode has the same values).
enum class UniformKeepIndex : std::uint8_t { Sweep = 0, Page = 1, Verify = 2 };

/// Projection of handle_table_read, in the order of its modes.
enum class HandleTableRead : std::uint8_t { Lend = 0, Staged = 1 };

/// Projection of render_marks, in the order of its modes (docs/critical-path-study.md 10.153 U4;
/// video_core/page_ledger.h RenderMarks::Mode has the same values).
enum class RenderMarks : std::uint8_t { Sticky = 0, Ledger = 1, Verify = 2 };

/// Projection of read_landing, in the order of its modes (docs/critical-path-study.md 10.163 item 2, LR1).
enum class ReadLanding : std::uint8_t { Entry = 0, Batch = 1 };

/// Projection of posted_dispatch, in the order of its modes (docs/critical-path-study.md 10.153 DC3;
/// video_core/render_view.h PostedDispatchMode has the same values).
enum class PostedDispatch : std::uint8_t { Off = 0, On = 1 };

/// Projection of download_lots, in the order of its modes (docs/critical-path-study.md 10.152 SB2;
/// video_core/buffer_cache/download_lots.h Mode has the same values).
enum class DownloadLots : std::uint8_t { Direct = 0, Positional = 1 };

/// Projection of submit_in_packet, in the order of its modes (docs/critical-path-study.md 10.152 SB3;
/// video_core/submit_in_packet.h Mode has the same values).
enum class SubmitInPacket : std::uint8_t { Off = 0, On = 1 };

/// Projection of guest_read_protection, in the order of its modes (docs/critical-path-study.md 10.164;
/// core/read_trap_pages.h Protection has the same values).
enum class GuestReadProtection : std::uint8_t { Blanket = 0, Owner = 1, Verify = 2 };

/// Projection of cpu_write_buffer_notice, in the order of its modes (docs/critical-path-study.md 10.143 BW2, 10.232 BW3).
enum class CpuWriteBufferNotice : std::uint8_t { Locked = 0, Verify = 1, Self = 2 };

/// Projection of query_copy_wait, in the order of its modes. Auto is resolved against the driver by the query cache
/// (video_core/query_cache/sample_segments.h ResolveCopyWait takes the mode's index), not here.
enum class QueryCopyWait : std::uint8_t { Auto = 0, Wait = 1, Last = 2 };

/// Projection of held_write_answer, in the order of its modes.
enum class HeldWriteAnswer : std::uint8_t { Lock = 0, Mirror = 1, Registered = 2 };

/// Projection of inline_upload_defer, in the order of its modes (immediate=0, caches=1, all=2).
enum class InlineUploadDefer : std::uint8_t { Immediate = 0, Caches = 1, All = 2 };

/// Projection of feedback_barrier, in the order of its modes (video_core/feedback_barrier.h Mode has the same values).
enum class FeedbackBarrier : std::uint8_t { Always = 0, Written = 1 };

/// Projection of color_feedback, in the order of its modes (video_core/feedback_barrier.h ColorMode has the same values).
enum class ColorFeedback : std::uint8_t { Guest = 0, Written = 1 };

struct Snapshot {
    Machine::Resolution resolution;
    HeldWriteGrain held_write_grain;
    bool discard_contained_images;
    bool native_gpu_nanoseconds;
    bool barrier_noop_fallback;
    bool texture_handle_float_arm_accept;
    NativeTablePointers native_table_pointers;
    bool native_form_bits_warn;
    NativeAcquireFences native_acquire_fences;
    VkPipelineCacheOwner vk_pipeline_cache;
    /// gpu_written_lists: true for "cut" (docs/gpu-produced-data-plan.md 15.13) and "indirect" (it is cut with the
    /// carried kinds on top), false for "off".
    bool gpu_written_lists_cut;
    /// held_write_answer: true when a lock-free mirror is active ("mirror" or "registered"), false for "lock".
    bool held_write_answer_mirror;
    /// macro_memory_reads (docs/draw-path-plan.md 14): the mode index, 0 drain, 1 verify, 2 snapshot.
    MacroMemoryReads macro_memory_reads;
    /// diag_skip (docs/draw-path-plan.md 16.1): the mode index, 0 off, 1 draw-calls, 2 draws, 3 draws-dispatches.
    DiagSkip diag_skip;
    /// guest_counter_read (docs/draw-path-plan.md 19.1): true for "plain", false for "fenced".
    bool guest_counter_plain;
    /// gpu_list_reads (docs/gpu-produced-data-plan.md 15.59): the mode index, 0 entry, 1 verify, 2 auto.
    GpuListReads gpu_list_reads;
    /// superseded_targets (docs/gpu-contract-inventory.md 7.10.37): true for "sweep", false for "keep".
    bool superseded_targets_sweep;
    /// render_thread (docs/draw-path-plan.md 29, PD-2 E2/E4): the mode index, 0 off, 1 on.
    RenderThread render_thread;
    /// acquire_answer (docs/draw-path-plan.md 27, C-3 relaxed): the mode index, 0 drain, 1 noted, 2 verify.
    AcquireAnswer acquire_answer;
    /// gpu_thread_placement (docs/draw-path-plan.md 34): true for "pin", false for "off".
    bool gpu_thread_placement_pin;
    /// capture_compat (docs/measurement.md 5): true for "on", false for "off".
    bool capture_compat;
    /// macro_query_reads (docs/draw-path-plan.md 32.20 item 3): true for "stale", false for "exact".
    bool macro_query_reads_stale;
    /// collector_reach (docs/gpu-contract-inventory.md 7.10.43): true for "skip-free", false for "legacy".
    bool collector_reach_skip_free;
    /// acquire_equal (docs/critical-path-study.md 8.6, SL-3): true for "latched", false for "drain".
    bool acquire_equal_latched;
    /// gpu_written_lists (docs/critical-path-study.md 8.6, SL-5): true for "indirect" only.
    bool gpu_written_lists_indirect;
    /// native_read_back (docs/draw-path-plan.md 32.182, 32.186, 32.188): the mode (NativeReadBack).
    NativeReadBack native_read_back;
    /// diag_ceiling (docs/critical-path-study.md 10.3): the mode (DiagCeiling).
    DiagCeiling diag_ceiling;
    /// e2_samples_budget (docs/critical-path-study.md 10.37.2): the mode (E2SamplesBudget).
    E2SamplesBudget e2_samples_budget;
    /// uniform_keep_reuse (docs/perf-ledger.md 6.4): the mode (UniformKeepReuse).
    UniformKeepReuse uniform_keep_reuse;
    /// exact_query_flush (docs/critical-path-study.md 10.125 P1): the mode (ExactQueryFlush).
    ExactQueryFlush exact_query_flush;
    /// payload_query_on_engine (docs/critical-path-study.md 10.125 P1, 10.133 P1-B1): the mode (PayloadQueryOnEngine).
    PayloadQueryOnEngine payload_query_on_engine;
    /// list_cut_render_wait (docs/critical-path-study.md 10.129 N1): the mode (ListCutRenderWait).
    ListCutRenderWait list_cut_render_wait;
    /// list_cut_target (docs/critical-path-study.md 10.129 N2): the mode (ListCutTarget).
    ListCutTarget list_cut_target;
    /// posted_blit (docs/critical-path-study.md 10.129 B1): the mode (PostedBlit).
    PostedBlit posted_blit;
    /// wfi_guest_sync (docs/critical-path-study.md 10.129 W1): the mode (WfiGuestSync).
    WfiGuestSync wfi_guest_sync;
    /// coalesced_signal_wait (docs/critical-path-study.md 10.129 F1): the mode (CoalescedSignalWait).
    CoalescedSignalWait coalesced_signal_wait;
    /// posted_buffer_ops (docs/critical-path-study.md 10.133 B2): the mode (PostedBufferOps).
    PostedBufferOps posted_buffer_ops;
    /// cpu_write_texture_notice (docs/critical-path-study.md 10.133 T2): the mode (CpuWriteTextureNotice).
    CpuWriteTextureNotice cpu_write_texture_notice;
    /// compute_sides (docs/critical-path-study.md 10.141 DC1): the mode (ComputeSides).
    ComputeSides compute_sides;
    /// posted_fence (docs/critical-path-study.md 10.147 FN1): the mode (PostedFence).
    PostedFence posted_fence;
    /// handle_table_read (docs/critical-path-study.md 10.176 HT3): the mode (HandleTableRead).
    HandleTableRead handle_table_read;
    /// uniform_keep_index (docs/critical-path-study.md 10.145 UB1): the mode (UniformKeepIndex).
    UniformKeepIndex uniform_keep_index;
    /// render_marks (docs/critical-path-study.md 10.153 U4): the mode (RenderMarks).
    RenderMarks render_marks;
    /// read_landing (docs/critical-path-study.md 10.163 item 2, LR1): the mode (ReadLanding).
    ReadLanding read_landing;
    /// posted_dispatch (docs/critical-path-study.md 10.153 DC3): the mode (PostedDispatch).
    PostedDispatch posted_dispatch;
    /// download_lots (docs/critical-path-study.md 10.152 SB2): the mode (DownloadLots).
    DownloadLots download_lots;
    /// submit_in_packet (docs/critical-path-study.md 10.152 SB3): the mode (SubmitInPacket).
    SubmitInPacket submit_in_packet;
    /// guest_read_protection (docs/critical-path-study.md 10.164): the mode asked for (GuestReadProtection); the one in
    /// effect is the core's (core/read_trap_pages.h EffectiveProtection).
    GuestReadProtection guest_read_protection;
    /// cpu_write_buffer_notice (docs/critical-path-study.md 10.143 BW2): the mode (CpuWriteBufferNotice).
    CpuWriteBufferNotice cpu_write_buffer_notice;
    /// query_copy_wait (docs/env-switches.md): the mode asked for (QueryCopyWait); auto is resolved by the query cache.
    QueryCopyWait query_copy_wait;
    /// held_write_answer: full mode (Lock, Mirror, Registered).
    HeldWriteAnswer held_write_answer;
    /// inline_upload_defer: fallback inline-upload cache invalidation deferral (Immediate, Caches, All).
    InlineUploadDefer inline_upload_defer;
    /// feedback_barrier (video_core/feedback_barrier.h): the mode (FeedbackBarrier).
    FeedbackBarrier feedback_barrier;
    /// color_feedback (video_core/feedback_barrier.h): the mode (ColorFeedback).
    ColorFeedback color_feedback;
};

/// Index of a policy in kEntries by name; the position of an entry is not a contract, its name is.
[[nodiscard]] constexpr size_t IndexOf(std::string_view name) {
    for (size_t i = 0; i < kEntries.size(); ++i) {
        if (kEntries[i].name == name) {
            return i;
        }
    }
    throw std::logic_error("policy_registry: no entry with that name");
}

[[nodiscard]] inline const Machine::Selection& Sel(const Machine::Resolution& resolution, std::string_view name) {
    return resolution.selected[IndexOf(name)];
}

template <class Reader>
Snapshot Resolve(Reader&& reader) {
    auto resolution = Machine::Resolve(kEntries, std::forward<Reader>(reader));
    if (!resolution.registry_errors.empty()) {
        throw std::logic_error(Machine::JoinErrors(resolution.registry_errors));
    }
    const auto& grain = Sel(resolution, "held_write_grain");
    HeldWriteGrain typed;
    typed.grain = grain.mode == 0 ? DirtyGrain::B4 : DirtyGrain::B64;
    switch (grain.origin) {
    case Machine::Origin::Default:
        if (grain.alias_raw) {
            // Preserve the old error line only when the default really is the final selection.
            typed.origin = HeldWriteGrainOrigin::InvalidAlias;
            typed.rejected = *grain.alias_raw;
        }
        break;
    case Machine::Origin::Alias:
        typed.origin = HeldWriteGrainOrigin::Alias;
        break;
    case Machine::Origin::Policy:
        typed.origin = HeldWriteGrainOrigin::Policy;
        break;
    }
    const bool discard_contained = Sel(resolution, "contained_images").mode == 0;
    const bool native_nanoseconds = Sel(resolution, "native_gpu_time").mode == 0;
    const bool barrier_noop = Sel(resolution, "barrier_noop_fallback").mode == 0;
    const bool float_arm_accept = Sel(resolution, "texture_handle_float_arm").mode == 0;
    const NativeTablePointers table_pointers =
        Sel(resolution, "native_table_pointers").mode == 0 ? NativeTablePointers::Bind : NativeTablePointers::Off;
    const bool form_bits_warn = Sel(resolution, "native_form_bits").mode == 0;
    const NativeAcquireFences acquire_fences = Sel(resolution, "native_acquire_fences").mode == 0   ? NativeAcquireFences::Idle
                                               : Sel(resolution, "native_acquire_fences").mode == 1 ? NativeAcquireFences::Force
                                                                                   : NativeAcquireFences::Quiet;
    const VkPipelineCacheOwner pipeline_cache =
        Sel(resolution, "vk_pipeline_cache").mode == 0 ? VkPipelineCacheOwner::Auto : VkPipelineCacheOwner::App;
    const bool gpu_written_lists_cut = Sel(resolution, "gpu_written_lists").mode != 1;
    const bool gpu_written_lists_indirect = Sel(resolution, "gpu_written_lists").mode == 2;
    const auto held_write_answer = static_cast<HeldWriteAnswer>(Sel(resolution, "held_write_answer").mode);
    const bool held_write_answer_mirror = held_write_answer != HeldWriteAnswer::Lock;
    const MacroMemoryReads macro_memory_reads = Sel(resolution, "macro_memory_reads").mode == 0   ? MacroMemoryReads::Drain
                                                : Sel(resolution, "macro_memory_reads").mode == 1 ? MacroMemoryReads::Verify
                                                                                    : MacroMemoryReads::Snapshot;
    const DiagSkip diag_skip = static_cast<DiagSkip>(Sel(resolution, "diag_skip").mode);
    const bool guest_counter_plain = Sel(resolution, "guest_counter_read").mode == 0;
    const bool capture_compat = Sel(resolution, "capture_compat").mode == 1;
    // capture_compat=on forces render_thread=Off and gpu_thread_placement_pin=false.
    const GpuListReads gpu_list_reads = Sel(resolution, "gpu_list_reads").mode == 0   ? GpuListReads::Entry
                                        : Sel(resolution, "gpu_list_reads").mode == 1 ? GpuListReads::Verify
                                                                                      : GpuListReads::Auto;
    const bool superseded_targets_sweep = Sel(resolution, "superseded_targets").mode == 0;
    const RenderThread render_thread =
        !capture_compat && Sel(resolution, "render_thread").mode == 1 ? RenderThread::On : RenderThread::Off;
    const AcquireAnswer acquire_answer = Sel(resolution, "acquire_answer").mode == 1   ? AcquireAnswer::Noted
                                         : Sel(resolution, "acquire_answer").mode == 2 ? AcquireAnswer::Verify
                                                                             : AcquireAnswer::Drain;
    const bool gpu_thread_placement_pin = !capture_compat && Sel(resolution, "gpu_thread_placement").mode == 1;
    const bool macro_query_reads_stale = Sel(resolution, "macro_query_reads").mode == 1;
    const bool collector_reach_skip_free = Sel(resolution, "collector_reach").mode == 0;
    const bool acquire_equal_latched = Sel(resolution, "acquire_equal").mode == 1;
    const auto native_read_back = static_cast<NativeReadBack>(Sel(resolution, "native_read_back").mode);
    const auto diag_ceiling = static_cast<DiagCeiling>(Sel(resolution, "diag_ceiling").mode);
    const auto e2_samples_budget = static_cast<E2SamplesBudget>(Sel(resolution, "e2_samples_budget").mode);
    const auto uniform_keep_reuse = static_cast<UniformKeepReuse>(Sel(resolution, "uniform_keep_reuse").mode);
    const auto exact_query_flush = static_cast<ExactQueryFlush>(Sel(resolution, "exact_query_flush").mode);
    const auto payload_query_on_engine =
        static_cast<PayloadQueryOnEngine>(Sel(resolution, "payload_query_on_engine").mode);
    const auto list_cut_render_wait = static_cast<ListCutRenderWait>(Sel(resolution, "list_cut_render_wait").mode);
    const auto list_cut_target = static_cast<ListCutTarget>(Sel(resolution, "list_cut_target").mode);
    const auto posted_blit = static_cast<PostedBlit>(Sel(resolution, "posted_blit").mode);
    const auto wfi_guest_sync = static_cast<WfiGuestSync>(Sel(resolution, "wfi_guest_sync").mode);
    const auto coalesced_signal_wait = static_cast<CoalescedSignalWait>(Sel(resolution, "coalesced_signal_wait").mode);
    const auto posted_buffer_ops = static_cast<PostedBufferOps>(Sel(resolution, "posted_buffer_ops").mode);
    const auto cpu_write_texture_notice =
        static_cast<CpuWriteTextureNotice>(Sel(resolution, "cpu_write_texture_notice").mode);
    const auto compute_sides = static_cast<ComputeSides>(Sel(resolution, "compute_sides").mode);
    const auto posted_fence = static_cast<PostedFence>(Sel(resolution, "posted_fence").mode);
    const auto handle_table_read = static_cast<HandleTableRead>(Sel(resolution, "handle_table_read").mode);
    const auto uniform_keep_index = static_cast<UniformKeepIndex>(Sel(resolution, "uniform_keep_index").mode);
    const auto render_marks = static_cast<RenderMarks>(Sel(resolution, "render_marks").mode);
    const auto read_landing = static_cast<ReadLanding>(Sel(resolution, "read_landing").mode);
    const auto posted_dispatch = static_cast<PostedDispatch>(Sel(resolution, "posted_dispatch").mode);
    const auto download_lots = static_cast<DownloadLots>(Sel(resolution, "download_lots").mode);
    const auto submit_in_packet = static_cast<SubmitInPacket>(Sel(resolution, "submit_in_packet").mode);
    const auto guest_read_protection =
        static_cast<GuestReadProtection>(Sel(resolution, "guest_read_protection").mode);
    const auto cpu_write_buffer_notice =
        static_cast<CpuWriteBufferNotice>(Sel(resolution, "cpu_write_buffer_notice").mode);
    const auto query_copy_wait = static_cast<QueryCopyWait>(Sel(resolution, "query_copy_wait").mode);
    const auto inline_upload_defer = static_cast<InlineUploadDefer>(Sel(resolution, "inline_upload_defer").mode);
    const auto feedback_barrier = static_cast<FeedbackBarrier>(Sel(resolution, "feedback_barrier").mode);
    const auto color_feedback = static_cast<ColorFeedback>(Sel(resolution, "color_feedback").mode);
    return {std::move(resolution), std::move(typed), discard_contained, native_nanoseconds, barrier_noop, float_arm_accept, table_pointers, form_bits_warn, acquire_fences, pipeline_cache, gpu_written_lists_cut, held_write_answer_mirror,
            macro_memory_reads, diag_skip, guest_counter_plain, gpu_list_reads, superseded_targets_sweep,
            render_thread, acquire_answer, gpu_thread_placement_pin,
            capture_compat, macro_query_reads_stale, collector_reach_skip_free, acquire_equal_latched,
            gpu_written_lists_indirect, native_read_back,
            diag_ceiling, e2_samples_budget, uniform_keep_reuse, exact_query_flush, payload_query_on_engine,
            list_cut_render_wait, list_cut_target, posted_blit, wfi_guest_sync, coalesced_signal_wait,
            posted_buffer_ops, cpu_write_texture_notice, compute_sides,
            posted_fence, handle_table_read,
            uniform_keep_index, render_marks, read_landing, posted_dispatch, download_lots, submit_in_packet,
            guest_read_protection, cpu_write_buffer_notice, query_copy_wait, held_write_answer, inline_upload_defer,
            feedback_barrier, color_feedback};
}

inline std::optional<std::string> ReadEnvironment(std::string_view name) {
    if (const char* raw = std::getenv(std::string{name}.c_str())) {
        return std::string{raw};
    }
    return std::nullopt;
}

// D2: the first access to EITHER field freezes BOTH, even before the logger exists.
// External-linkage inline function: one immutable local static across all translation units.
[[nodiscard]] inline const Snapshot& Session() {
    static const Snapshot snapshot = Resolve(ReadEnvironment);
    return snapshot;
}

/// The policies not at their default mode of this session, "name=mode, ..." or empty (Machine::NonDefault).
[[nodiscard]] inline std::string NonDefaultPolicies() {
    return Machine::NonDefault(kEntries, Session().resolution);
}

inline constexpr std::array<std::string_view, 16> kObservedNames{{
    "EDEN_GPU_SPLIT",
    "EDEN_GPU_HIGH_PARTS",
    "EDEN_NX2_MACRO_REFRESH",
    "EDEN_FLUSH_DRAWS",
    "EDEN_MME_JIT",
    "EDEN_NATIVE_FRONTEND",
    "EDEN_NX2_RESETFIX",
    "EDEN_NX2_VDEC_EOS_RELEASE_NOW",
    "EDEN_NO_HEAP_REUSE",
    "EDEN_CPU_WRITE_PAGES",
    "EDEN_TEXTURE_TABLE_STATS",
    // Their own effective line appears only when the path runs; listing them here puts the raw
    // value in the start-of-game line too, so every A/B log says which arm it was.
    "EDEN_NX2_AV1_DECODER",
    "EDEN_QUERY_SEGMENT_VALUES",
    // Windows of docs/gpu-contract-inventory.md 7.9.19: on by default, these keys change or turn them off.
    "EDEN_NATIVE_SSBO_MARK_WINDOW_MIB",
    "EDEN_NATIVE_SSBO_SYNC_WINDOW_MIB",
    // Retired alias (AGENTS.md 5.1): held_write_merge is always on, and a set key must not pass for a switch.
    "EDEN_HELD_WRITE_MERGE",
}};
using Observed = std::vector<std::pair<std::string, std::string>>;

// Called by the startup adapter, independently of the frozen L4 input.
template <class Reader>
Observed CollectObserved(Reader&& read) {
    Observed result;
    for (const auto name : kObservedNames) {
        if (auto raw = read(name)) {
            result.emplace_back(name, std::move(*raw));
        }
    }
    return result;
}

struct StartSettings {
    std::string gpu_accuracy;
    std::string dma_accuracy;
    bool disable_buffer_reorder;
    std::string renderer_backend;
};

inline Machine::Message LegacyGrainLine(const Snapshot& snapshot) {
    return {IsHeldWriteGrainError(snapshot.held_write_grain) ? Machine::Level::Error
                                                             : Machine::Level::Info,
            DescribeHeldWriteGrain(snapshot.held_write_grain)};
}

// Pure: the adapter supplies raw observations and the selected Settings at this game's start.
inline std::vector<Machine::Message> Describe(const Snapshot& snapshot, const Observed& observed,
                                              const StartSettings& settings) {
    std::vector<Machine::Message> lines = snapshot.resolution.problems;
    lines.push_back(Machine::Effective(kEntries, snapshot.resolution));
    for (size_t i = 0; i < kEntries.size(); ++i) {
        if (snapshot.resolution.selected[i].origin == Machine::Origin::Alias) {
            lines.push_back(
                {Machine::Level::Info,
                 "[Policy] " + std::string{kEntries[i].alias} +
                     " is an alias; prefer EDEN_POLICY=" + std::string{kEntries[i].name} + "=" +
                     std::string{kEntries[i].modes[snapshot.resolution.selected[i].mode].name}});
        }
    }
    if (!observed.empty()) {
        std::string text =
            "[Policy] observed (raw values, effect not interpreted; not owned by registry): ";
        bool first = true;
        for (const auto& [name, raw] : observed) {
            if (!first) {
                text += ", ";
            }
            first = false;
            text += name + "=" + raw;
            if (name == "EDEN_CPU_WRITE_PAGES") {
                text += " (removed rejected experiment; no effect)";
            } else if (name == "EDEN_HELD_WRITE_MERGE") {
                text += " (retired alias: the held-write merge is always on; no effect)";
            }
        }
        lines.push_back({Machine::Level::Info, std::move(text)});
    }
    lines.push_back({Machine::Level::Info,
                     "[Policy] settings at start: gpu_accuracy=" + settings.gpu_accuracy +
                         ", dma_accuracy=" + settings.dma_accuracy + ", disable_buffer_reorder=" +
                         (settings.disable_buffer_reorder ? "true" : "false") +
                         ", renderer_backend=" + settings.renderer_backend +
                         "; the split and the accuracy level can change while the game runs"});
    lines.push_back(
        {Machine::Level::Info,
         "[Policy] changing a policy needs a restart of the process (boundary: process)"});
    return lines;
}

} // namespace Core::Policy
