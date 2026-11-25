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

inline std::optional<size_t> MergeAlias(const char* raw) {
    const auto parsed = ResolveHeldWriteMerge(raw);
    if (parsed.invalid) {
        return std::nullopt;
    }
    return parsed.enabled ? 0 : 1;
}

inline constexpr std::array<Machine::Mode, 2> kGrainModes{{
    {"grain-4", "experimental", HeldWriteGrainMitigationNote(DirtyGrain::B4)},
    {"legacy-64", "compat", "known neighbour-byte loss"},
}};
inline constexpr std::array<Machine::Mode, 2> kMergeModes{{
    {"on", "compat", ""},
    {"off", "compat", ""},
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
// docs/native-shader-gaps.md S13.47: a depth-compare descriptor of a buffer-backed table whose record is a colour view
// (Ocarina form A: R16_FLOAT). "null" binds the null view, as S13b decided (VUID 06479: comparison needs a format with
// depth-comparison support); "bind" binds the colour view as it is, as Frizti/Fritchii fritchii-v5.8.4 does
// (pipeline_helper.h, PushImageDescriptors): undefined by Vulkan, an experiment until the round. No alias.
inline constexpr std::array<Machine::Mode, 2> kBufferTableDepthOnColorModes{{
    {"null", "compat", ""},
    {"bind", "experimental",
     "mitigation: a depth-compare descriptor samples a colour view, undefined by Vulkan (VUID 06479); the exact "
     "comparison would be in the shader"},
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
// array slot (7.9.46); "direct" binds phase 1 only (bisection and the A/B arm of phase 2); "off" leaves those accesses
// on the global path, which reads zero there, as before (bisection and the A/B arm of phase 1). Read at translation
// (HostTranslateInfo::native_table_pointers): the shader disk cache does not tell the modes apart. No alias.
inline constexpr std::array<Machine::Mode, 3> kNativeTablePointersModes{{
    {"bind", "experimental",
     "new default; A/B against off owed before main; move the shader disk cache away when changing the mode"},
    {"direct", "experimental",
     "phase 1 only (no pointer arrays nor dynamic tables); move the shader disk cache away when changing the mode"},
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
// docs/native-shader-gaps.md S16.37 (bisection switches): P-2a (docs/ocarina-walk-design.md 39 and 43). "skip" (the
// default, as since a7d8fd81) leaves out the guest upload of an image JoinImages creates when one alias copy of the join
// writes it whole; "upload" uploads it always, as before 0cd4d43c. Read once by the texture cache when it is built. No
// alias.
inline constexpr std::array<Machine::Mode, 2> kAliasCopyUploadModes{{
    {"skip", "experimental", "new default; A/B against upload owed before main"},
    {"upload", "compat", ""},
}};
// docs/native-shader-gaps.md S16.37 (bisection switches): C-2 (docs/ocarina-walk-design.md 38 and 42). "on" (the
// default, as since 84c9e69c) lets the split's front leave out the instance loop writes the back would ignore; "off"
// sends every write, as before. Read by the front thread when it creates its state. No alias.
inline constexpr std::array<Machine::Mode, 2> kFrontInstanceLoopModes{{
    {"on", "experimental", "new default; A/B against off owed before main"},
    {"off", "compat", ""},
}};
// docs/native-shader-gaps.md S16.37 (bisection switches): the depth-compare descriptors of buffer-backed texture tables.
// "bind" (the default, as today) binds the view a record resolves to, or the null view for the reasons of S13.47;
// "null" binds the null view for every record of such a descriptor, which is what the reference ends up doing for the 76
// fragment programs of the table at CB0+0x520 (S16.32). Read by each Vulkan pipeline when it is created. No alias.
inline constexpr std::array<Machine::Mode, 2> kBufferTableDepthCompareModes{{
    {"bind", "compat", ""},
    {"null", "experimental", "bisection: depth-compare descriptors of buffer-backed texture tables sample the null view"},
}};
// docs/native-shader-gaps.md S16.44: order of compute writes on the Vulkan backend (our port of Fritchii 57ed438cdc).
// "barrier" (the default) records a barrier before every dispatch, direct or indirect, one before the render pass that
// follows a dispatch, and a pipeline barrier with memory visibility in WaitForIdle; "legacy" records what the backend did
// before (video_core/renderer_vulkan/compute_write_order.h). Read once by the Vulkan scheduler when it is built. No alias.
inline constexpr std::array<Machine::Mode, 2> kComputeWriteOrderModes{{
    {"barrier", "experimental", "new default; A/B against legacy owed before main"},
    {"legacy", "compat", ""},
}};
// docs/speed-round.md V1.2: when the front waits for the host GPU on an unmet native semaphore acquire. "force" (the
// default until 2026-11-19, as before V1) forces the fences at every unmet acquire; "idle" releases them without forcing at the acquire
// and forces them once per suspension, when the front has nothing else from the guest to process
// (video_core/engines/native_acquire_fences.h). "quiet" is the default on the dev since draw-path-plan.md 30.7 (round
// 71204fc); force stays selectable. "idle" is not the default because it breaks the image: the forced wait
// also delivered to the guest the downloads of GPU buffers that it reads, and without it they arrive late (Ocarina: the
// brightness of the screen varies; V1.5 of docs/speed-round.md, measured on Windows on 2026-11-14). It stays
// selectable as an option, and since docs/draw-path-plan.md 32.202 it is in effect only on a channel whose GPU writes
// arm read traps (native_read_back other than fence, a native channel), which deliver that data instead; elsewhere it is
// in effect as quiet (Tegra::Engines::NativeAcquireFences::EffectiveMode, said by the puller). "quiet" (V9.1) skips the forced wait only when the fence manager has nothing to deliver
// (no fence in flight, no uncommitted operation, no committed or uncommitted flush: FenceWaitStats::IsQuiet), and
// forces it otherwise, as "force" does; a backend that does not give that state is treated as pending. The modes keep
// their indices (idle 0, force 1, quiet 2). Read once by the Puller. No alias.
inline constexpr std::array<Machine::Mode, 3> kNativeAcquireFencesModes{{
    {"idle", "experimental",
     "in effect only on native channels with native_read_back other than fence (read traps deliver GPU-written data); "
     "elsewhere in effect as quiet, as without traps the data arrives late (Ocarina: the brightness varies)"},
    {"force", "compat", ""},
    {"quiet", "experimental",
     "new default, mitigation: no forced fence wait at an unmet acquire when no fence work is pending (nothing to "
     "deliver); A/B against force owed before main"},
}};
// docs/speed-round.md V3.1 item 4: who keeps the cache of built pipelines on Vulkan (our port of Frizti/Fritchii 70b39fe1).
// "auto" (the default) is "driver" on the drivers that keep a disk cache of built pipelines of their own (the NVIDIA and
// AMD proprietary drivers, the criterion of the reference) and "app" on the others, resolved where the pipeline cache is
// created (video_core/renderer_vulkan/pipeline_cache_owner.h); "driver" leaves it to the driver on every driver: the
// emulator does not create, load or save its own VkPipelineCache blob (vulkan_pipelines.bin); "app" does what the
// emulator did before on every driver (the setting use_vulkan_driver_pipeline_cache decides). The emulator's shader disk
// cache (programs and keys, vulkan.bin) does not change. Read once by the Vulkan pipeline cache. No alias.
inline constexpr std::array<Machine::Mode, 3> kVkPipelineCacheModes{{
    {"auto", "experimental",
     "new default: driver on the NVIDIA and AMD proprietary drivers, app on the others; A/B against app owed before "
     "main"},
    {"driver", "experimental", "no VkPipelineCache of the emulator on any driver"},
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
// 8.6, SL-5; experiment, off by default) is "cut" everywhere, except that an entry whose GPU-written words are of a kind
// video_core/gpu_written_list_indirect.h carries is not read back: the front parses placeholders for its words and the
// back takes them over on the host GPU; every other entry and every other use of such a word falls back to "cut",
// counted by reason. Read once by the DmaPusher and the buffer cache. No alias.
inline constexpr std::array<Machine::Mode, 3> kGpuWrittenListsModes{{
    {"cut", "experimental",
     "new default; A/B against off owed before main; GPU bytes past a binding's mark are not consumed (counted; exact: "
     "EDEN_NATIVE_SSBO_MARK_WINDOW_MIB=0)"},
    {"off", "compat", ""},
    {"indirect", "experimental", "experiment SL-5: cut, with the entries of the kinds it carries not read back"},
}};
// docs/draw-path-plan.md 11 (E2a) and 15: who answers "held" to a guest write on a page the GPU modified. "mirror" is the
// default since the 2026-11-15 round (about 10% of the frame in FE; the A/B against "lock" is owed before main). "lock"
// is the behaviour before: RasterizerVulkan::OnCPUWrite takes the buffer cache lock and asks
// BufferCache::OnCPUWrite; the mirror below is not kept at all. "mirror" keeps in the buffer cache a lock-free bitmap, one
// bit per 4 KiB device page, that is set only for a page the tracker reports GPU-modified, inside a registered buffer
// and not a list page of gpu_written_lists; a guest write whose pages all have the bit is held without the lock (the
// same Collect follows); anything else takes the lock as before. The per-core last page (last_address) is not used in
// "mirror". Read once by the buffer cache and by Memory. No alias.
inline constexpr std::array<Machine::Mode, 2> kHeldWriteAnswerModes{{
    {"lock", "compat", ""},
    {"mirror", "experimental",
     "new default: a held answer comes from a lock-free page bitmap, not from the buffer cache lock; A/B against lock "
     "owed before main"},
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
// docs/unified-memory-plan.md 4 (UM-0), a declared experiment, diagnostic only: "probe" enables VK_EXT_external_memory_host
// when the driver offers it and, once at start-up, tries to import the emulated physical memory as a VkBuffer and to read
// it with the GPU, logging each step ([GuestMemoryImport]); nothing is used to render. "off" creates and logs nothing.
// Read once at device creation. No alias.
inline constexpr std::array<Machine::Mode, 2> kGuestMemoryImportModes{{
    {"off", "compat", ""},
    {"probe", "experimental",
     "experiment: diagnostic only; imports the emulated physical memory as a buffer once at start-up to see whether the "
     "driver accepts it, then destroys it; nothing renders from it"},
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
// CoreTiming when it is built. No alias. "inline" (docs/draw-path-plan.md 34, JIT-CLOCK; experiment, A/B against plain owed)
// is plain with the 64-bit JIT's x86-64 backend reading the counter in the block itself (rdtsc and the same arithmetic,
// bit-identical to plain), with no callback; it falls back to plain, logged, where it does not apply (another host, no
// invariant counter, single core, sync_core_speed) and per read while the CPU clock multiplier is not 1 (core_timing.h).
inline constexpr std::array<Machine::Mode, 3> kGuestCounterReadModes{{
    {"plain", "experimental", "new default; A/B against fenced owed before main"},
    {"fenced", "compat", ""},
    {"inline", "experimental", "experiment: the 64-bit JIT reads the counter inline (x86-64); A/B against plain owed"},
}};
// docs/draw-path-plan.md 23 (RR1, ring_shortcuts): three cuts in what the back thread does for register writes. "on" (the
// default): a macro write to a method that executes nothing is applied by the short path the writes outside macros already
// have (shadow RAM and dirty flags, no virtual call and no switch); the single-word constant buffer writes keep the
// translation of the current page and do not add a range to the invalidation accumulator when the quiet bit of its device
// page is set (video_core/quiet_pages.h); the per-draw report is built with a capture small enough for the library's
// inline callable storage. "off" does all of it as before. With the full statistics level of the group held the quiet skip
// of the constant buffer also runs the locked classification and counts a disagreement. Read once when the engine and the
// memory manager are built; the OpenGL and null backends do not read it. No alias.
inline constexpr std::array<Machine::Mode, 2> kRingShortcutsModes{{
    {"on", "experimental", "new default; A/B against off owed before main"},
    {"off", "compat", ""},
}};
// docs/draw-path-plan.md 20.1 (quiet_invalidations): invalidations that change nothing in any cache. "on" (the default) keeps
// one bit per 4 KiB device page, "an invalidation of this page does nothing" (video_core/quiet_pages.h); the batches of
// FlushCaching and the inline uploads whose pages all carry it return without taking the texture and buffer cache locks, and
// every point that can make an invalidation do something clears the bits first. "off" allocates no map, the hooks do nothing
// and every invalidation takes the locks as before. With the full statistics level of the group held the shortcut also runs
// the locked classification and counts a disagreement. Read once when the Vulkan rasterizer is built; the OpenGL and null
// backends do not read it. No alias.
inline constexpr std::array<Machine::Mode, 2> kQuietInvalidationsModes{{
    {"on", "experimental", "new default; A/B against off owed before main"},
    {"off", "compat", ""},
}};
// docs/draw-path-plan.md 18.2 (draw_shortcuts): the local cuts of the draw path. "on" (the default) lets a draw reuse the
// pipeline of the previous one when no register the key reads was written (video_core/draw_shortcuts.h), skip the index
// buffer bind and the rescaling push constants that repeat what the command buffer holds; "off" does all of it every draw,
// as before. With the full statistics level of the group descriptors each shortcut also computes the old result and counts a
// difference (the old result is used). Read once by the pipeline cache and the Vulkan scheduler when they are built; the
// OpenGL and null backends do not read it. No alias.
inline constexpr std::array<Machine::Mode, 2> kDrawShortcutsModes{{
    {"on", "experimental", "new default; A/B against off owed before main"},
    {"off", "compat", ""},
}};
// docs/draw-path-plan.md 24.3 (PD-1a, draw_sides): how the Vulkan graphics pipeline prepares one draw. "legacy" is the order
// of before: texture and buffer work alternating per stage. "split" (the default since draw-path-plan 25.1: same image as
// legacy on the Ocarina, 100% of the draws split, no range or flag error) runs one thread in the order pre-step,
// texture side (all stages), buffer side (all stages), join: the descriptor queue entries of each side go to their own
// ranges, the dirty flags a side writes are applied at the join, and the buffer-backed table downloads happen in the
// pre-step. A pipeline with texture or image buffer descriptors takes the legacy body under "split" (counted). "parallel"
// (docs/draw-path-plan.md 26, PD-1b; opt-in) is "split" with the texture side run by a helper thread of the back thread
// while the back runs the buffer side; what only the back may touch is asked of the back and served after the buffer side
// (video_core/draw_side_worker.h). With the "Draw sides" probes or the descriptor range self-check on, "parallel" runs as
// "split" (counted). Read once when a graphics pipeline is built; the OpenGL and null backends do not read it. No alias.
inline constexpr std::array<Machine::Mode, 3> kDrawSidesModes{{
    {"legacy", "compat", ""},
    {"split", "experimental", "new default; A/B against legacy owed before main"},
    {"parallel", "experimental", "opt-in experiment, A/B against split"},
}};
// docs/gpu-produced-data-plan.md 15.59 (LW-1, gpu_list_reads): how the front reads a command list entry in a page the GPU
// wrote, under gpu_written_lists=cut. "entry" is the behaviour before: every such entry drains the split and reads through
// the buffer cache. "cut" drains once per cut: the front keeps a snapshot of the GPU-written bytes of every
// known list page and composes the next entries from it, with no drain and no cache, until a cut, a CPU write over those
// bytes or a page outside the snapshot. "verify" decides as cut, composes from the snapshot, then reads as entry, uses the
// entry result and counts and logs the entries whose bytes differ. "auto" (the default, 15.65, LW-1c) rents or buys per
// cut epoch: entries read as entry until the measured break-even, then the snapshot, or the snapshot at the first entry
// when the predicted entries per cut reach it (gpu_written_list.h ListReadDecider). Entries resumed after an acquire (no
// copy from the submission) read as entry under every mode. Read once by the DmaPusher. No alias.
inline constexpr std::array<Machine::Mode, 4> kGpuListReadsModes{{
    {"entry", "compat", ""},
    {"cut", "experimental", "forces the snapshot at every cut"},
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
// macro_on_back (video_core/macro_on_back.h; own port of xDarkWindx/xLichx 9c9a1dfa FrontRunOnBack): a native 3D macro
// call that reads memory with the FIFO DMA read and writes only methods the back alone acts on runs whole on the split's
// back, which reads memory at the call's place in the stream as a drained front read does; the front does not drain and
// waits only for a register such a call may have written. Exact by construction (commands stay exact): nothing is
// relaxed, the drain moves. "on" is the default (docs/performance-roadmap.md 0: -3.2 ms per frame on the Ocarina, verify
// clean, no effect on the Fire Emblem); "off" is the path of before: the front runs every macro and drains for its reads.
// "verify" runs on the back and checks one call in four against a dry run on the front over two full drains (counted,
// logged). The A/B against off at the user's machine is owed before main. Read once per front state. No alias.
inline constexpr std::array<Machine::Mode, 3> kMacroOnBackModes{{
    {"off", "compat", ""},
    {"on", "experimental", "new default; A/B against off owed before main"},
    {"verify", "experimental", "experiment: as on, and one call in four is checked against a dry run on the front "
                               "between two drains; differences are counted and logged"},
}};
// buffer_commands (docs/draw-path-plan.md 29, PD-2 E1; video_core/buffer_commands.h): how the Vulkan buffer cache runtime
// records the buffer side of a graphics draw. "direct" (the default) is today's path: each bind, copy, barrier and clear is
// recorded into the scheduler where the buffer cache asks for it. "staged" writes them into a by-value packet while the
// draw's buffer side runs and replays the packet into the same scheduler calls, in the same order, at the end of the buffer
// side or before any other scheduler entry (the step a render thread needs; one thread here). "verify" stages, compares the
// replayed packet with the direct calls command by command (counted, logged) and records the direct result when they
// differ. Compute dispatches and calls outside a draw stay direct. With draw_sides=parallel, staged and verify run direct
// (an error in the log). Read once by the Vulkan buffer cache runtime; the OpenGL and null backends do not read it (the log
// says so when it is not direct). Experiment with a destination: E2 builds on staged after verify is clean on the four
// reference games and the frame time is within the gate of draw-path-plan 29. No alias.
inline constexpr std::array<Machine::Mode, 3> kBufferCommandsModes{{
    {"direct", "compat", ""},
    {"staged", "experimental", "experiment: the buffer side of a draw is recorded from a packet replayed in order; "
                               "A/B against direct owed"},
    {"verify", "experimental", "experiment: as staged, and every replayed packet is compared with the direct calls; "
                               "differences are counted and logged and the direct result is recorded"},
}};
// render_thread (docs/draw-path-plan.md 29, PD-2 E2; video_core/render_thread.h): who runs the body of a Vulkan graphics
// draw (Draw, DrawIndirect, DrawTexture). "off" (the default) is today's path: the thread that prepares draws runs it.
// "lent" starts a render thread ("GPURender") with the Vulkan rasterizer; every draw is a packet the preparing thread posts
// and parks on while the render thread runs the same code on the same engine and caches, then releases it: the hop's price,
// no gain expected. "verify" is lent with the owner checks (an entry of the scheduler used by the render thread outside a
// packet, or by another thread while it plays one; a draw body off the render thread): counted, must be 0. With
// draw_sides=parallel, lent and verify run off (an error in the log). Read once by the Vulkan rasterizer; the OpenGL and
// null backends do not read it (the log says so when it is not off). Experiment with a destination: E3 (the render thread's
// own register view) builds on lent after the hop is measured at the user's machine. No alias.
// "on" (E4, a declared relaxed mode, docs/draw-path-plan.md 29.4): plain draws are posted and the preparing thread runs
// ahead; the render thread plays them from its own view engine; everything else is lent (reasons counted). It implies
// draw_sides=split and buffer_commands=staged (a direct buffer_commands runs staged; the log says so) and is refused with
// draw_sides=parallel. Leftover: a page that becomes an image for a draw not played yet is read ahead of the stream,
// counted on the "Render thread" line.
inline constexpr std::array<Machine::Mode, 4> kRenderThreadModes{{
    {"off", "compat", ""},
    {"lent", "experimental", "experiment: every draw runs on the render thread while the preparing thread is parked; "
                             "A/B against off owed"},
    {"verify", "experimental", "experiment: as lent, and the owner checks of the hand-off run; violations are counted "
                               "and logged"},
    {"on", "experimental", "relaxed, declared: plain draws posted to the render thread, the rest lent; reads ahead of "
                           "the stream counted; A/B against off owed"},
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
// video_core/ring_publish.h: when the split's front publishes its ring words to the back. "back-idle" is the default on
// the dev since draw-path-plan.md 30.7 (round 71204fc). "batch" (the exact former
// behaviour, selectable) every publish_every words (8 after a drain, up to 256) and at the explicit publishes; "back-idle" also once
// 8 words are held while the back waits at the last published position (the references' rule, xLichx build-341
// 9c9a1dfa and xFritchx c36d853). Only when to publish moves; what is published and the wake-up protocol do not. The
// modes keep their indices (batch 0, back-idle 1). Read once by the split at a start. No alias.
inline constexpr std::array<Machine::Mode, 2> kFrontPublishModes{{
    {"batch", "compat", ""},
    {"back-idle", "experimental",
     "new default: publish once 8 words are held while the back waits for them; A/B against batch owed before main"},
}};
// gpu_thread_placement (docs/draw-path-plan.md 34, video_core/gpu_thread_placement.h): where the GPU threads and the
// guest cores run. "off" (the default) leaves them to the system. "pin" (Windows; adapted from xFritchx bcb57076 and
// e9a04cc5) gives the split's front ("GPU"), its back ("GPUBack") and, when render_thread is not off, the render thread
// ("GPURender") one physical core each, never the core of logical processor 0, and keeps the guest cores on every other
// core, so no SMT sibling shares a GPU thread's core. Planned once from the topology and logged with the masks, or with
// why nothing is placed (too few cores; another OS). Experiment with a destination: A/B against off on the user's machine.
// No alias.
inline constexpr std::array<Machine::Mode, 2> kGpuThreadPlacementModes{{
    {"off", "compat", ""},
    {"pin", "experimental",
     "experiment: the GPU threads get a physical core each and the guest cores keep off them (Windows); A/B against "
     "off owed"},
}};
// capture_compat (docs/measurement.md 5): diagnostic mode for NVIDIA Nsight Graphics / RenderDoc capture. "off" (the
// default) changes nothing; "on" disables fastmem, descriptor_buffer, aftermath, validation, async_presentation,
// async_shaders, vk_pipeline_cache, render_thread, draw_sides=parallel and gpu_thread_placement=pin. Read at startup;
// zero cost when off. No alias.
inline constexpr std::array<Machine::Mode, 2> kCaptureCompatModes{{
    {"off", "compat", ""},
    {"on", "experimental",
     "diagnostic: disables fastmem, descriptor_buffer, aftermath, validation, async_presentation, async_shaders, "
     "vk_pipeline_cache, render_thread, draw_sides=parallel and gpu_thread_placement=pin for capture"},
}};
// macro_query_reads (docs/draw-path-plan.md 32.20 item 3, PD2-E5-M1; video_core/render_view.h DecideMacroQueryRead): what a
// 3D macro's memory read of a counter report does when render_thread=on. "exact" (the default) catches the render thread
// up before every such read, as any read of guest memory does. "stale" (relaxed, declared; resolved at startup) lets the
// read go on without catching R up (and without the query cache's fence release) when the range is a page that only
// counter reports touched: no image, descriptor pool or render target of E's posts, none the buffer cache wrote, and the
// GPU-written page bits fed (gpu_written_lists=cut). The value it reads may then lag the reports R has not played yet:
// the occlusion loops that poll them take the older one. Counted (macro_query_reads_stale on the Render thread line).
// Inactive, said in the log, with render_thread other than on. No alias.
inline constexpr std::array<Machine::Mode, 2> kMacroQueryReadsModes{{
    {"exact", "compat", ""},
    {"stale", "experimental",
     "relaxed, declared: a macro's read of a counter report does not catch the render thread up when only reports touched "
     "its page (render_thread=on); counted; image A/B against exact owed before main"},
}};
// uniform_stream_reuse (docs/draw-path-plan.md 32.30 item 1, BC-U1; video_core/buffer_cache/uniform_stream_reuse.h): the small
// uniform buffers a draw streams to the GPU. "off" (the default, BC-U1-R) requests and fills a stream copy at every bind, as before. "on"
// (exact: the bytes are compared) rebinds the copy of an earlier bind of the same guest bytes in the same stream epoch. "verify" binds as off and compares the reused copy with the guest's bytes, counting a difference (must be
// 0). Read once by the buffer cache. No alias.
inline constexpr std::array<Machine::Mode, 5> kUniformStreamReuseModes{{
    {"off", "compat", ""},
    {"on", "experimental",
     "exact: a small uniform buffer whose guest bytes equal an earlier stream copy of the same tick rebinds "
     "that copy; counted; A/B against off owed before main"},
    {"verify", "experimental", "diagnostic: binds as off and compares what on would reuse with the guest's bytes"},
    {"keep", "experimental", "relaxed, declared: reuses a clean uniform by tracked guest writes and stream tick"},
    {"keep-verify", "experimental", "diagnostic: binds as off and checks keep's prediction using hashes in RAM"},
}};
// collector_reach (docs/gpu-contract-inventory.md 7.10.43, VM-1; video_core/texture_cache/collector_budget.h): how far a
// pass of the texture cache's garbage collector reaches. "legacy" is the pass of before: every image it looks at, taken or
// not, spends a cap of 256, so the images it may not take (costly to load, to be downloaded, decoding) at the cold end of
// the LRU can use the cap up before it reaches those it may. "skip-free" (the default on the dev; mitigation, who may be
// deleted does not change): an image the pass may not take does not spend that cap, and a second cap of 4096 images walked
// per pass bounds its cost. Read by the texture cache at every pass. No alias.
// front_wake (docs/critical-path-study.md 8.4 to 8.6, SL-1; video_core/front_wake.h): how the GPU thread's front waits with a
// native channel suspended and the guest queue empty. "sleep" (the default) sleeps 1 ms and looks again, as before.
// "event" (experiment) waits on an event a new guest command and a write landing on a waited word set, polling in 20 us
// slices for 500 us after its last progress (a guest CPU store sends nothing), then in 500 us sleeps. Read when the GPU
// thread starts. No alias.
inline constexpr std::array<Machine::Mode, 2> kFrontWakeModes{{
    {"sleep", "compat", ""},
    {"event", "experimental",
     "experiment SL-1: the front waits on an event (new command, landed write on a waited word) and polls in short "
     "slices for guest CPU stores; off by default"},
}};
// release_landing (docs/critical-path-study.md 8.4 to 8.6, SL-2): where a release marked as a fence (IsAFence: a puller
// semaphore release, a report with the fence bit, a plain QMD release, a DMA semaphore) lands; a QMD release that adds
// lands as the back runs it in both modes (xLichx 1d471c6 front_qmd.h 589-592). "at-once" (the default) as before: it runs at
// once on the back unless the fences are delayed, and the unmet acquire waits for the GPU (native_acquire_fences).
// "fenced" (experiment; own port of the mechanism of xDarkWindx/xLichx 1d471c6, query_cache.h 399-402 and
// fence_manager.h 89-97): it always goes behind a fence of its own, lands on the fence thread after that fence's
// downloads, publishes the word there for acquire_answer and wakes a front waiting on it; the unmet acquire no longer
// waits for the GPU. Read once. No alias.
inline constexpr std::array<Machine::Mode, 2> kReleaseLandingModes{{
    {"at-once", "compat", ""},
    {"fenced", "experimental",
     "experiment SL-2: a release marked as a fence lands behind a fence of its own, after the downloads before it; the "
     "unmet acquire does not wait for the GPU; off by default"},
}};
// acquire_equal (docs/critical-path-study.md 8.3 to 8.6, SL-3): how the front answers an AcquireEqual semaphore acquire
// without draining the back. "drain" (the default) as before: a fresh one never answers from a published word, and every
// poll of a suspended one drains. "latched" (experiment; the model of xDarkWindx/xLichx 1d471c6, nx2.h
// Nx2SemaphoreWaiters and puller.cpp CanResumeAcquire): a poll of a suspended one waits for the latch the landing write
// lights (the back or the fence thread; the guest CPU is seen by the 1 ms valve), and a fresh one whose target the back
// published, with no release queued and the word in memory equal, goes on without the drain. Needs the notes of
// acquire_answer (it turns them on by itself). Read once. No alias.
inline constexpr std::array<Machine::Mode, 2> kAcquireEqualModes{{
    {"drain", "compat", ""},
    {"latched", "experimental",
     "experiment SL-3: an equal acquire is not drained for: a suspended one waits for the latch of the landing write, a "
     "fresh one met by the published word and memory goes on; off by default"},
}};

// front_release_notes (docs/critical-path-study.md 8.3 to 8.6, SL-4; video_core/engines/front_release_notes.h): which
// releases the split's front notes for acquire_answer. "inline" (the default) as before: puller releases and the inline
// QMDs that launch at once with no dependency. "all" (experiment; own port of the mechanism of xDarkWindx/xLichx 1d471c6,
// front_qmd.h, maxwell_3d.cpp FrontNoteReport, dma_pusher.cpp NoteEngineWrites): also the 3D engine's reports, the copy
// engine's semaphores and the releases of compute QMDs launched by PCAS signals, which the front predicts by running the
// QMD scheduling on a table of its own. Read when the split starts. No alias.
inline constexpr std::array<Machine::Mode, 2> kFrontReleaseNotesModes{{
    {"inline", "compat", ""},
    {"all", "experimental",
     "experiment SL-4: the front also notes 3D reports, copy semaphores and the releases of QMDs launched by PCAS "
     "signals; off by default"},
}};
inline constexpr std::array<Machine::Mode, 2> kCollectorReachModes{{
    {"skip-free", "experimental",
     "mitigation: the collector's pass does not spend its cap of images looked at on images it may not take, and a cap "
     "of 4096 images walked bounds its cost; who may be deleted does not change; A/B against legacy owed before main"},
    {"legacy", "compat", ""},
}};
// geometry_bind_memo (docs/draw-path-plan.md 32.30 item 2, BC-G1; video_core/buffer_cache/geometry_binding_memo.h): the
// vertex and index bindings of the buffer cache, and (BC-S1) the synchronization of a storage binding's window. "off"
// computes and synchronizes them at every draw, as before. "on" (the
// default on the dev, exact: every input is in the key) keeps the binding computed for the same registers, mapping and
// buffer set, and skips the synchronization of a range left clean while no CPU bit was set in its tracker managers (not
// with GPU accuracy high). "verify" computes and synchronizes as off and counts where on would have differed (must be 0).
// Read once by the buffer cache. No alias.
inline constexpr std::array<Machine::Mode, 3> kGeometryBindMemoModes{{
    {"off", "compat", ""},
    {"on", "experimental",
     "new default, exact: a vertex or index binding is kept for the same registers, mapping and buffers, and a clean "
     "range (vertex, index or storage window) is not synchronized again until a CPU bit is set; counted; A/B against "
     "off owed before main"},
    {"verify", "experimental", "diagnostic: computes as off and compares what on would keep or skip"},
}};
// qmd_read (experiment QR-1, video_core/qmd_read.h): how the compute engine reads a QMD it is about to run (the 256-byte
// descriptor NativeQmdScheduler::Signal fetches). "flush" (the default) reads it through MemoryManager::ReadBlock, which
// first flushes the GPU-modified regions under it to guest memory (a download, so a wait for the GPU), as before.
// "inline" (experiment; EXACT) serves from the engine's registers the read of the QMD the inline launch (method 0x107)
// has just written, at the same address and inside that launch: nothing runs on the back between the write and the read,
// and what the GPU had pending on those bytes was written before the inline copy; every other read flushes. "direct"
// (experiment; RELAXED, declared) is "inline" and reads the other QMDs from guest memory as it is
// (MemoryManager::ReadBlockUnsafe): a field the GPU wrote that was not downloaded yet reads stale. "verify" reads the way
// of "direct" and the way of "flush", compares per scope (inline, other), counts and logs, and uses the flushing read.
// Read when a compute engine is made. No alias. Destination: promotion or retirement after the measure.
inline constexpr std::array<Machine::Mode, 4> kQmdReadModes{{
    {"flush", "compat", ""},
    {"inline", "experimental",
     "experiment QR-1, exact: the QMD an inline launch has just written is served from the engine's registers, other "
     "QMDs flush as before; off by default"},
    {"direct", "experimental",
     "experiment QR-1, relaxed: as inline, and the other QMDs are read from guest memory without the flush of the "
     "GPU-modified region (no wait for the GPU); a field the GPU wrote and that was not downloaded yet reads stale; off "
     "by default"},
    {"verify", "experimental",
     "experiment QR-1: reads the way of direct and of flush, counts and logs the differences per scope, uses the flushing "
     "read (as flush)"},
}};
// native_read_back (experiment, docs/draw-path-plan.md 32.182; port of the read traps of xLichx 1d471c6): how GPU-written
// buffer data of a native channel (native tiling, BufferCache::AsyncBufferDownloads false) reaches guest memory. "fence"
// (the default) as before: a guest read of a cached page only notes its pages (cpu_read_ranges) and the GPU writes there
// are copied back at the next fence. "trap" (experiment): a GPU write arms read traps on its pages instead of a fence copy;
// the guest's first read of an armed page that the GPU modified flushes it on demand (GPU::OnCPURead, a synchronous
// download), together with the GPU writes over the pages read before; armed pages drop the cores' cached read areas, and
// with reactive flushing off they lose read permission until that read (selective protection). Other channels keep their
// copies at fences. Read once per process. No alias. Destination: promotion or retirement after the measure.
// "trap-async" (experiment, 32.186 step 2; after the asynchronous read-back of xLichx 1d471c6): as trap, but the GPU side
// submits the read's download without waiting for the host GPU; the reading guest thread waits for its tick and writes
// guest memory, while the GPU side goes on (Vulkan; elsewhere as trap).
// "trap-early" (experiment, docs/draw-path-plan.md 32.188; after the early downloads of xLichx 1d471c6,
// BufferCache::RecordEarlyDownloads): as trap-async, and the GPU writes over the pages the guest read before are copied
// back right after the dispatch that wrote them and at the end of each frame, so that a later read finds them landed or
// in flight. "trap-early-check": as trap-early, and every read an early copy serves is compared with a synchronous
// download of the same bytes (slow; a difference is counted and logged).
inline constexpr std::array<Machine::Mode, 5> kNativeReadBackModes{{
    {"fence", "compat", ""},
    {"trap", "experimental",
     "experiment: native channels copy GPU-written buffer data back when the guest reads an armed page, not at fences; "
     "off by default"},
    {"trap-async", "experimental",
     "experiment: as trap, the reading guest thread waits for the download and writes it, not the GPU thread; off by "
     "default"},
    {"trap-early", "experimental",
     "experiment: as trap-async, the GPU writes over pages read before are copied back after their dispatch and at "
     "frame end; off by default"},
    {"trap-early-check", "experimental",
     "experiment: as trap-early, each read an early copy serves is compared with a synchronous download; off by "
     "default"},
}};
// draw_handoff (experiment, docs/draw-path-plan.md 32.193): how the back thread hands a posted draw to the render thread
// (render_thread=on). "walk" (the default) as before: the packet's constant buffer bindings are found by comparing all
// 160 of them with the last packet's, and the handle capture walks the five stages. "lean" (experiment): the engine notes
// the bindings ProcessCBBind writes and only those are compared, and the capture skips the stages without texture or
// image descriptors; the packet R plays is the same. "verify": builds both ways, counts and logs the differences, posts
// the walk's packet. "verify-self" (docs/draw-path-plan.md 32.207, a control for verify): as verify with the walk on both
// sides, so a difference comes from verify's double read of the guest memory, not from lean. Read once per process. No
// alias. Destination: promotion or retirement after the measure.
inline constexpr std::array<Machine::Mode, 4> kDrawHandoffModes{{
    {"walk", "compat", ""},
    {"lean", "experimental",
     "experiment: the posted draw's packet compares only the constant buffer bindings bound since the last one and "
     "captures handles only of the stages with descriptors; off by default"},
    {"verify", "experimental",
     "experiment: builds the packet as walk and as lean, counts and logs the differences, posts the walk's; off by "
     "default"},
    {"verify-self", "experimental",
     "experiment: a control for verify, builds the packet as walk twice, counts and logs the differences, posts the "
     "first; off by default"},
}};
// inline_upload_runs (experiment, docs/draw-path-plan.md 32.199): how the back thread writes the data words a compute
// macro sends to the upload port one by one (with the GPU thread split; native channels, a linear upload of one line).
// "word" (the default) as before: each word is its own inline upload (AccelerateInlineToMemory). "run" (experiment): a
// word the next ring entry continues is kept in the upload's buffer and written with the words after it, one upload per
// run inside one 4 KiB page (video_core/inline_upload_runs.h); the bytes and their places are the same. Read once per
// process. No alias. Destination: promotion or retirement after the measure.
inline constexpr std::array<Machine::Mode, 2> kInlineUploadRunsModes{{
    {"word", "compat", ""},
    {"run", "experimental",
     "experiment: a compute macro's upload words that follow each other in the ring are written as one inline upload "
     "per 4 KiB page; off by default"},
}};
// render_catch_ups (experiment, docs/draw-path-plan.md 32.204): whether the back thread (E) catches the render thread (R)
// up at a puller or 3D release and at a memory flush when what follows depends on nothing R still has to record
// (video_core/render_catch_ups.h). "all" (the default) as before: every such entry waits for R. "cut" (experiment): a
// release published at once on E (the payload counter, no delayed fence, no fenced landing) whose word no posted report
// and no other counter's registered report holds, and a flush whose pages no posted report, image, render target, GPU
// buffer write or registered report touches, go on without the wait. "verify": decides as cut, catches up as all and
// compares (the flush's bytes, the release's word), counted and logged. Only with render_thread=on. Read once per
// process. No alias. Destination: promotion or retirement after the measure.
inline constexpr std::array<Machine::Mode, 3> kRenderCatchUpsModes{{
    {"all", "compat", ""},
    {"cut", "experimental",
     "experiment: a payload release and a memory flush that depend on nothing the render thread still has to record go "
     "on without catching it up; off by default"},
    {"verify", "experimental",
     "experiment: decides as cut, catches the render thread up as all, compares and counts the differences; off by "
     "default"},
}};
// grouped_storage (experiment, docs/draw-path-plan.md 32.207): whether a native draw or dispatch runs the grouped storage
// preparation (buffer_cache.h PrepareGroupedStorage) when it does not need it. "always" (the default) as before: every
// native draw and dispatch prepares. "needed" (experiment): when every enabled storage binding is null or one
// device-contiguous range, and no two of them overlap in GPU or device addresses unless they are the same range
// (video_core/buffer_cache/grouped_storage_gate.h), each binding is resolved on its own (ResolveStorageBinding, with its
// memo), which gives the same buffers. "verify": prepares as always and, where needed would skip, resolves each binding
// the per-binding way on a copy and compares, counted and logged. Read once per process. No alias. Destination:
// promotion or retirement after the measure.
inline constexpr std::array<Machine::Mode, 3> kGroupedStorageModes{{
    {"always", "compat", ""},
    {"needed", "experimental",
     "experiment: a native draw or dispatch whose storage bindings are each one contiguous range, with no overlap, "
     "resolves them one by one instead of the grouped preparation; off by default"},
    {"verify", "experimental",
     "experiment: prepares as always and compares with the one-by-one resolution where needed would skip, counting the "
     "differences; off by default"},
}};
// uniform_page_memo (experiment, docs/draw-path-plan.md 32.207): the bind of a graphics uniform buffer that the exact-
// address memo misses (a constant buffer pointer sliding through a ring). "off" (the default) as before: the address is
// translated by walking the page table and the binding waits for FindBuffer at the draw. "on" (experiment): the slot
// keeps its last translated page (address space, mapping generation) and translates inside it from the kept base, and
// keeps the buffer UpdateUniformBuffers last resolved for it (channel, binding_epoch): a new range inside that buffer
// while the epoch has not moved takes it without FindBuffer (video_core/buffer_cache/uniform_page_memo.h). Not with
// accurate GPU fences. "verify": decides as on, binds as off and compares (the walk's address, FindBuffer's buffer),
// counted and logged. Read once per process. No alias. Destination: promotion or retirement after the measure.
inline constexpr std::array<Machine::Mode, 3> kUniformPageMemoModes{{
    {"off", "compat", ""},
    {"on", "experimental",
     "experiment: a uniform buffer bind translates inside the slot's last page and keeps the slot's buffer while the "
     "range stays inside it; off by default"},
    {"verify", "experimental",
     "experiment: decides as on, binds as off, compares and counts the differences; off by default"},
}};
// native_acquire_answer (docs/draw-path-plan.md 27, C-3) is gone (28.2, C3-B1: its verify mode read the semaphore word
// before the drain, racing a guest CPU store): an EDEN_POLICY item that names it is an unknown policy, an error, and
// EDEN_POLICY is not applied.
inline constexpr std::array<Machine::Entry, 49> kEntries{{
    {"held_write_grain",
     kGrainModes,
     0,
     Machine::Boundary::Process,
     "EDEN_DIRTY_GRAIN",
     GrainAlias,
     "4 or 64",
     {}},
    {"held_write_merge",
     kMergeModes,
     0,
     Machine::Boundary::Process,
     "EDEN_HELD_WRITE_MERGE",
     MergeAlias,
     "0 or 1",
     {}},
    {"contained_images", kContainedImagesModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"native_gpu_time", kNativeGpuTimeModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"buffer_table_depth_on_color", kBufferTableDepthOnColorModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"barrier_noop_fallback", kBarrierNoopFallbackModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"texture_handle_float_arm", kTextureHandleFloatArmModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"native_table_pointers", kNativeTablePointersModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"native_form_bits", kNativeFormBitsModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"alias_copy_upload", kAliasCopyUploadModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"front_instance_loop", kFrontInstanceLoopModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"buffer_table_depth_compare", kBufferTableDepthCompareModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"compute_write_order", kComputeWriteOrderModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"native_acquire_fences", kNativeAcquireFencesModes, 2, Machine::Boundary::Process, "", nullptr, "", {}},
    {"vk_pipeline_cache", kVkPipelineCacheModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"gpu_written_lists", kGpuWrittenListsModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"held_write_answer", kHeldWriteAnswerModes, 1, Machine::Boundary::Process, "", nullptr, "", {}},
    {"macro_memory_reads", kMacroMemoryReadsModes, 2, Machine::Boundary::Process, "", nullptr, "", {}},
    {"guest_memory_import", kGuestMemoryImportModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"diag_skip", kDiagSkipModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"draw_shortcuts", kDrawShortcutsModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"guest_counter_read", kGuestCounterReadModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"quiet_invalidations", kQuietInvalidationsModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"ring_shortcuts", kRingShortcutsModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"draw_sides", kDrawSidesModes, 1, Machine::Boundary::Process, "", nullptr, "", {}},
    {"gpu_list_reads", kGpuListReadsModes, 3, Machine::Boundary::Process, "", nullptr, "", {}},
    {"superseded_targets", kSupersededTargetsModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"macro_on_back", kMacroOnBackModes, 1, Machine::Boundary::Process, "", nullptr, "", {}},
    {"buffer_commands", kBufferCommandsModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"render_thread", kRenderThreadModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"acquire_answer", kAcquireAnswerModes, 1, Machine::Boundary::Process, "", nullptr, "", {}},
    {"front_publish", kFrontPublishModes, 1, Machine::Boundary::Process, "", nullptr, "", {}},
    {"gpu_thread_placement", kGpuThreadPlacementModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"capture_compat", kCaptureCompatModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"macro_query_reads", kMacroQueryReadsModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"uniform_stream_reuse", kUniformStreamReuseModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"geometry_bind_memo", kGeometryBindMemoModes, 1, Machine::Boundary::Process, "", nullptr, "", {}},
    {"collector_reach", kCollectorReachModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"front_wake", kFrontWakeModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"release_landing", kReleaseLandingModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"acquire_equal", kAcquireEqualModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"front_release_notes", kFrontReleaseNotesModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"qmd_read", kQmdReadModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"native_read_back", kNativeReadBackModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"draw_handoff", kDrawHandoffModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"inline_upload_runs", kInlineUploadRunsModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"render_catch_ups", kRenderCatchUpsModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"grouped_storage", kGroupedStorageModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
    {"uniform_page_memo", kUniformPageMemoModes, 0, Machine::Boundary::Process, "", nullptr, "", {}},
}};

/// Projection of native_table_pointers, in the order of what each level binds (HostTranslateInfo takes the same values).
enum class NativeTablePointers : std::uint8_t { Off = 0, Direct = 1, Bind = 2 };

/// Projection of vk_pipeline_cache, in the order of its modes. Auto is resolved against the driver by the Vulkan
/// pipeline cache (video_core/renderer_vulkan/pipeline_cache_owner.h), not here: the registry does not know the device.
enum class VkPipelineCacheOwner : std::uint8_t { Auto = 0, Driver = 1, App = 2 };

/// Projection of uniform_stream_reuse, in the order of its modes.
enum class UniformStreamReuse : std::uint8_t { Off = 0, On = 1, Verify = 2, Keep = 3, KeepVerify = 4 };

/// Projection of geometry_bind_memo, in the order of its modes.
enum class GeometryBindMemo : std::uint8_t { Off = 0, On = 1, Verify = 2 };

/// Projection of macro_memory_reads, in the order of its modes (docs/draw-path-plan.md 14).
enum class MacroMemoryReads : std::uint8_t { Drain = 0, Verify = 1, Snapshot = 2 };

/// Projection of qmd_read, in the order of its modes (video_core/qmd_read.h Mode takes the same values).
enum class QmdRead : std::uint8_t { Flush = 0, Inline = 1, Direct = 2, Verify = 3 };

/// Projection of native_read_back, in the order of its modes (docs/draw-path-plan.md 32.182).
enum class NativeReadBack : std::uint8_t { Fence = 0, Trap = 1, TrapAsync = 2, TrapEarly = 3, TrapEarlyCheck = 4 };
[[nodiscard]] constexpr const char* NativeReadBackName(NativeReadBack mode) {
    return mode == NativeReadBack::Trap             ? "trap"
           : mode == NativeReadBack::TrapAsync      ? "trap-async"
           : mode == NativeReadBack::TrapEarly      ? "trap-early"
           : mode == NativeReadBack::TrapEarlyCheck ? "trap-early-check"
                                                    : "fence";
}
/// Whether a read's download is left in flight for the reading guest thread (trap-async and the early modes; 32.186 step
/// 2 and 32.188).
[[nodiscard]] constexpr bool NativeReadBackAsync(NativeReadBack mode) {
    return mode == NativeReadBack::TrapAsync || mode == NativeReadBack::TrapEarly ||
           mode == NativeReadBack::TrapEarlyCheck;
}
/// Whether GPU writes over the pages read before are copied back early (docs/draw-path-plan.md 32.188).
[[nodiscard]] constexpr bool NativeReadBackEarly(NativeReadBack mode) {
    return mode == NativeReadBack::TrapEarly || mode == NativeReadBack::TrapEarlyCheck;
}
/// Whether the mode takes read traps (every mode but fence; docs/draw-path-plan.md 32.182 and 32.186).
[[nodiscard]] constexpr bool NativeReadBackTraps(NativeReadBack mode) {
    return mode != NativeReadBack::Fence;
}

/// Projection of draw_handoff, in the order of its modes (docs/draw-path-plan.md 32.193; video_core/draw_handoff.h Mode
/// takes the same values).
enum class DrawHandoff : std::uint8_t { Walk = 0, Lean = 1, Verify = 2, VerifySelf = 3 };

/// Projection of inline_upload_runs, in the order of its modes (docs/draw-path-plan.md 32.199;
/// video_core/inline_upload_runs.h Mode takes the same values).
enum class InlineUploadRuns : std::uint8_t { Word = 0, Run = 1 };

/// Projection of render_catch_ups, in the order of its modes (docs/draw-path-plan.md 32.204;
/// video_core/render_catch_ups.h Mode takes the same values).
enum class RenderCatchUps : std::uint8_t { All = 0, Cut = 1, Verify = 2 };

/// Projection of grouped_storage, in the order of its modes (docs/draw-path-plan.md 32.207;
/// video_core/buffer_cache/grouped_storage_gate.h Mode takes the same values).
enum class GroupedStorage : std::uint8_t { Always = 0, Needed = 1, Verify = 2 };

/// Projection of uniform_page_memo, in the order of its modes (docs/draw-path-plan.md 32.207;
/// video_core/buffer_cache/uniform_page_memo.h Mode takes the same values).
enum class UniformPageMemo : std::uint8_t { Off = 0, On = 1, Verify = 2 };

/// Projection of macro_on_back, in the order of its modes (video_core/macro_on_back.h).
enum class MacroOnBack : std::uint8_t { Off = 0, On = 1, Verify = 2 };

/// Projection of buffer_commands, in the order of its modes (video_core/buffer_commands.h Mode takes the same values).
enum class BufferCommands : std::uint8_t { Direct = 0, Staged = 1, Verify = 2 };

/// Projection of render_thread, in the order of its modes (video_core/render_thread.h Mode takes the same values).
enum class RenderThread : std::uint8_t { Off = 0, Lent = 1, Verify = 2, On = 3 };

/// Projection of diag_skip, in the order of its modes (docs/draw-path-plan.md 16.1).
enum class DiagSkip : std::uint8_t { Off = 0, DrawCalls = 1, Draws = 2, DrawsDispatches = 3 };

/// Projection of gpu_list_reads, in the order of its modes (docs/gpu-produced-data-plan.md 15.59).
enum class GpuListReads : std::uint8_t { Entry = 0, Cut = 1, Verify = 2, Auto = 3 };

/// Projection of front_publish, in the order of its modes (video_core/ring_publish.h Mode takes the same values).
enum class FrontPublish : std::uint8_t { Batch = 0, BackIdle = 1 };

/// Projection of acquire_answer, in the order of its modes (video_core/engines/acquire_answer.h Mode takes the same values).
enum class AcquireAnswer : std::uint8_t { Drain = 0, Noted = 1, Verify = 2 };

/// Projection of native_acquire_fences, in the order of its modes (docs/speed-round.md V1.2 and V9.1).
enum class NativeAcquireFences : std::uint8_t { Idle = 0, Force = 1, Quiet = 2 };

struct Snapshot {
    Machine::Resolution resolution;
    HeldWriteGrain held_write_grain;
    bool held_write_merge;
    bool discard_contained_images;
    bool native_gpu_nanoseconds;
    bool buffer_table_depth_on_color_bind;
    bool barrier_noop_fallback;
    bool texture_handle_float_arm_accept;
    NativeTablePointers native_table_pointers;
    bool native_form_bits_warn;
    bool alias_copy_upload_skip;
    bool front_instance_loop;
    bool buffer_table_depth_compare_null;
    bool compute_write_order_barrier;
    NativeAcquireFences native_acquire_fences;
    VkPipelineCacheOwner vk_pipeline_cache;
    /// gpu_written_lists: true for "cut" (docs/gpu-produced-data-plan.md 15.13) and "indirect" (it is cut with the
    /// carried kinds on top), false for "off".
    bool gpu_written_lists_cut;
    /// held_write_answer: true for "mirror" (docs/draw-path-plan.md 11), false for "lock".
    bool held_write_answer_mirror;
    /// macro_memory_reads (docs/draw-path-plan.md 14): the mode index, 0 drain, 1 verify, 2 snapshot.
    MacroMemoryReads macro_memory_reads;
    /// guest_memory_import (docs/unified-memory-plan.md 4, UM-0): true for "probe", false for "off".
    bool guest_memory_import_probe;
    /// diag_skip (docs/draw-path-plan.md 16.1): the mode index, 0 off, 1 draw-calls, 2 draws, 3 draws-dispatches.
    DiagSkip diag_skip;
    /// draw_shortcuts (docs/draw-path-plan.md 18.2): true for "on", false for "off".
    bool draw_shortcuts_on;
    /// guest_counter_read (docs/draw-path-plan.md 19.1): true for "plain" and "inline" (its fallback reads plain), false for
    /// "fenced".
    bool guest_counter_plain;
    /// quiet_invalidations (docs/draw-path-plan.md 20.1): true for "on", false for "off".
    bool quiet_invalidations_on;
    /// ring_shortcuts (docs/draw-path-plan.md 23): true for "on", false for "off".
    bool ring_shortcuts_on;
    /// draw_sides (docs/draw-path-plan.md 24.3): true for "split" and for "parallel" (both prepare the draw by sides), false
    /// for "legacy".
    bool draw_sides_split;
    /// draw_sides (docs/draw-path-plan.md 26, PD-1b): true for "parallel" only (the texture side on the helper thread).
    bool draw_sides_parallel;
    /// gpu_list_reads (docs/gpu-produced-data-plan.md 15.59): the mode index, 0 entry, 1 cut, 2 verify, 3 auto.
    GpuListReads gpu_list_reads;
    /// superseded_targets (docs/gpu-contract-inventory.md 7.10.37): true for "sweep", false for "keep".
    bool superseded_targets_sweep;
    /// macro_on_back (video_core/macro_on_back.h): the mode index, 0 off, 1 on, 2 verify.
    MacroOnBack macro_on_back;
    /// buffer_commands (docs/draw-path-plan.md 29, PD-2 E1): the mode index, 0 direct, 1 staged, 2 verify.
    BufferCommands buffer_commands;
    /// render_thread (docs/draw-path-plan.md 29, PD-2 E2/E4): the mode index, 0 off, 1 lent, 2 verify, 3 on.
    RenderThread render_thread;
    /// acquire_answer (docs/draw-path-plan.md 27, C-3 relaxed): the mode index, 0 drain, 1 noted, 2 verify.
    AcquireAnswer acquire_answer;
    /// front_publish (video_core/ring_publish.h): the mode index, 0 batch, 1 back-idle.
    FrontPublish front_publish;
    /// gpu_thread_placement (docs/draw-path-plan.md 34): true for "pin", false for "off".
    bool gpu_thread_placement_pin;
    /// guest_counter_read (docs/draw-path-plan.md 34, JIT-CLOCK): true for "inline" only.
    bool guest_counter_inline;
    /// capture_compat (docs/measurement.md 5): true for "on", false for "off".
    bool capture_compat;
    /// macro_query_reads (docs/draw-path-plan.md 32.20 item 3): true for "stale", false for "exact".
    bool macro_query_reads_stale;
    /// uniform_stream_reuse (docs/draw-path-plan.md 32.30 item 1): the mode index, including BC-U2 keep and keep-verify
    /// (video_core/buffer_cache/uniform_stream_reuse.h Mode takes the same values).
    UniformStreamReuse uniform_stream_reuse;
    /// geometry_bind_memo (docs/draw-path-plan.md 32.30 item 2): the mode index, 0 off, 1 on, 2 verify
    /// (video_core/buffer_cache/geometry_binding_memo.h Mode takes the same values).
    GeometryBindMemo geometry_bind_memo;
    /// collector_reach (docs/gpu-contract-inventory.md 7.10.43): true for "skip-free", false for "legacy".
    bool collector_reach_skip_free;
    /// front_wake (docs/critical-path-study.md 8.6, SL-1): true for "event", false for "sleep".
    bool front_wake_event;
    /// release_landing (docs/critical-path-study.md 8.6, SL-2): true for "fenced", false for "at-once".
    bool release_landing_fenced;
    /// acquire_equal (docs/critical-path-study.md 8.6, SL-3): true for "latched", false for "drain".
    bool acquire_equal_latched;
    /// front_release_notes (docs/critical-path-study.md 8.6, SL-4): true for "all", false for "inline".
    bool front_release_notes_all;
    /// gpu_written_lists (docs/critical-path-study.md 8.6, SL-5): true for "indirect" only.
    bool gpu_written_lists_indirect;
    /// qmd_read (experiment QR-1): the mode index, 0 flush, 1 inline, 2 direct, 3 verify.
    QmdRead qmd_read;
    /// native_read_back (docs/draw-path-plan.md 32.182, 32.186, 32.188): the mode (NativeReadBack).
    NativeReadBack native_read_back;
    /// draw_handoff (docs/draw-path-plan.md 32.193): the mode (DrawHandoff).
    DrawHandoff draw_handoff;
    /// inline_upload_runs (docs/draw-path-plan.md 32.199): the mode (InlineUploadRuns).
    InlineUploadRuns inline_upload_runs;
    /// render_catch_ups (docs/draw-path-plan.md 32.204): the mode (RenderCatchUps).
    RenderCatchUps render_catch_ups;
    /// grouped_storage (docs/draw-path-plan.md 32.207): the mode (GroupedStorage).
    GroupedStorage grouped_storage;
    /// uniform_page_memo (docs/draw-path-plan.md 32.207): the mode (UniformPageMemo).
    UniformPageMemo uniform_page_memo;
};

template <class Reader>
Snapshot Resolve(Reader&& reader) {
    auto resolution = Machine::Resolve(kEntries, std::forward<Reader>(reader));
    if (!resolution.registry_errors.empty()) {
        throw std::logic_error(Machine::JoinErrors(resolution.registry_errors));
    }
    const auto& grain = resolution.selected[0];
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
    const bool merge = resolution.selected[1].mode == 0;
    const bool discard_contained = resolution.selected[2].mode == 0;
    const bool native_nanoseconds = resolution.selected[3].mode == 0;
    const bool depth_on_color_bind = resolution.selected[4].mode == 1;
    const bool barrier_noop = resolution.selected[5].mode == 0;
    const bool float_arm_accept = resolution.selected[6].mode == 0;
    const NativeTablePointers table_pointers = resolution.selected[7].mode == 0   ? NativeTablePointers::Bind
                                               : resolution.selected[7].mode == 1 ? NativeTablePointers::Direct
                                                                                  : NativeTablePointers::Off;
    const bool form_bits_warn = resolution.selected[8].mode == 0;
    const bool alias_copy_skip = resolution.selected[9].mode == 0;
    const bool instance_loop_skip = resolution.selected[10].mode == 0;
    const bool depth_compare_null = resolution.selected[11].mode == 1;
    const bool compute_order_barrier = resolution.selected[12].mode == 0;
    const NativeAcquireFences acquire_fences = resolution.selected[13].mode == 0   ? NativeAcquireFences::Idle
                                               : resolution.selected[13].mode == 1 ? NativeAcquireFences::Force
                                                                                   : NativeAcquireFences::Quiet;
    const VkPipelineCacheOwner pipeline_cache = resolution.selected[14].mode == 0   ? VkPipelineCacheOwner::Auto
                                                : resolution.selected[14].mode == 1 ? VkPipelineCacheOwner::Driver
                                                                                    : VkPipelineCacheOwner::App;
    const bool gpu_written_lists_cut = resolution.selected[15].mode != 1;
    const bool gpu_written_lists_indirect = resolution.selected[15].mode == 2;
    const bool held_write_answer_mirror = resolution.selected[16].mode == 1;
    const MacroMemoryReads macro_memory_reads = resolution.selected[17].mode == 0   ? MacroMemoryReads::Drain
                                                : resolution.selected[17].mode == 1 ? MacroMemoryReads::Verify
                                                                                    : MacroMemoryReads::Snapshot;
    const bool guest_memory_import_probe = resolution.selected[18].mode == 1;
    const DiagSkip diag_skip = static_cast<DiagSkip>(resolution.selected[19].mode);
    const bool draw_shortcuts_on = resolution.selected[20].mode == 0;
    const bool guest_counter_plain = resolution.selected[21].mode != 1;
    const bool guest_counter_inline = resolution.selected[21].mode == 2;
    const bool quiet_invalidations_on = resolution.selected[22].mode == 0;
    const bool ring_shortcuts_on = resolution.selected[23].mode == 0;
    const bool capture_compat = resolution.selected[33].mode == 1;
    // render_thread=on (E4) needs the split draw and the staged buffer side; it is refused with parallel (rasterizer).
    // capture_compat=on forces render_thread=Off, draw_sides_parallel=false and gpu_thread_placement_pin=false.
    const bool render_thread_on = !capture_compat && resolution.selected[29].mode == 3;
    const bool draw_sides_split =
        resolution.selected[24].mode == 1 || resolution.selected[24].mode == 2 || render_thread_on;
    const bool draw_sides_parallel = !capture_compat && resolution.selected[24].mode == 2;
    const GpuListReads gpu_list_reads = resolution.selected[25].mode == 0   ? GpuListReads::Entry
                                        : resolution.selected[25].mode == 1 ? GpuListReads::Cut
                                        : resolution.selected[25].mode == 2 ? GpuListReads::Verify
                                                                            : GpuListReads::Auto;
    const bool superseded_targets_sweep = resolution.selected[26].mode == 0;
    const MacroOnBack macro_on_back = resolution.selected[27].mode == 1   ? MacroOnBack::On
                                      : resolution.selected[27].mode == 2 ? MacroOnBack::Verify
                                                                          : MacroOnBack::Off;
    const BufferCommands buffer_commands = resolution.selected[28].mode == 1   ? BufferCommands::Staged
                                           : resolution.selected[28].mode == 2 ? BufferCommands::Verify
                                           : render_thread_on                  ? BufferCommands::Staged
                                                                               : BufferCommands::Direct;
    const RenderThread render_thread = capture_compat                       ? RenderThread::Off
                                       : resolution.selected[29].mode == 1  ? RenderThread::Lent
                                       : resolution.selected[29].mode == 2  ? RenderThread::Verify
                                       : resolution.selected[29].mode == 3  ? RenderThread::On
                                                                            : RenderThread::Off;
    const AcquireAnswer acquire_answer = resolution.selected[30].mode == 1   ? AcquireAnswer::Noted
                                         : resolution.selected[30].mode == 2 ? AcquireAnswer::Verify
                                                                             : AcquireAnswer::Drain;
    const FrontPublish front_publish = resolution.selected[31].mode == 1 ? FrontPublish::BackIdle : FrontPublish::Batch;
    const bool gpu_thread_placement_pin = !capture_compat && resolution.selected[32].mode == 1;
    const bool macro_query_reads_stale = resolution.selected[34].mode == 1;
    const auto uniform_stream_reuse = static_cast<UniformStreamReuse>(resolution.selected[35].mode);
    const GeometryBindMemo geometry_bind_memo = resolution.selected[36].mode == 1   ? GeometryBindMemo::On
                                                : resolution.selected[36].mode == 2 ? GeometryBindMemo::Verify
                                                                                    : GeometryBindMemo::Off;
    const bool collector_reach_skip_free = resolution.selected[37].mode == 0;
    const bool front_wake_event = resolution.selected[38].mode == 1;
    const bool release_landing_fenced = resolution.selected[39].mode == 1;
    const bool acquire_equal_latched = resolution.selected[40].mode == 1;
    const bool front_release_notes_all = resolution.selected[41].mode == 1;
    const auto qmd_read = static_cast<QmdRead>(resolution.selected[42].mode);
    const auto native_read_back = static_cast<NativeReadBack>(resolution.selected[43].mode);
    const auto draw_handoff = static_cast<DrawHandoff>(resolution.selected[44].mode);
    const auto inline_upload_runs = static_cast<InlineUploadRuns>(resolution.selected[45].mode);
    const auto render_catch_ups = static_cast<RenderCatchUps>(resolution.selected[46].mode);
    const auto grouped_storage = static_cast<GroupedStorage>(resolution.selected[47].mode);
    const auto uniform_page_memo = static_cast<UniformPageMemo>(resolution.selected[48].mode);
    return {std::move(resolution), std::move(typed), merge, discard_contained, native_nanoseconds, depth_on_color_bind,
            barrier_noop, float_arm_accept, table_pointers, form_bits_warn, alias_copy_skip, instance_loop_skip,
            depth_compare_null, compute_order_barrier, acquire_fences, pipeline_cache, gpu_written_lists_cut, held_write_answer_mirror,
            macro_memory_reads, guest_memory_import_probe, diag_skip, draw_shortcuts_on, guest_counter_plain, quiet_invalidations_on,
            ring_shortcuts_on, draw_sides_split, draw_sides_parallel, gpu_list_reads, superseded_targets_sweep,
            macro_on_back, buffer_commands, render_thread, acquire_answer, front_publish, gpu_thread_placement_pin,
            guest_counter_inline, capture_compat, macro_query_reads_stale, uniform_stream_reuse,
            geometry_bind_memo, collector_reach_skip_free, front_wake_event, release_landing_fenced, acquire_equal_latched,
            front_release_notes_all, gpu_written_lists_indirect, qmd_read, native_read_back, draw_handoff,
            inline_upload_runs, render_catch_ups, grouped_storage, uniform_page_memo};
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
    "EDEN_INLINE_DEFER",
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
