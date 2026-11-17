// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <atomic>
#include <cstdlib>

#include "common/assert.h"
#include "common/log_budget.h"
#include "common/logging.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/policy_registry.h"
#include "video_core/control/channel_state.h"
#include "video_core/dma_pusher.h"
#include "video_core/engines/fermi_2d.h"
#include "video_core/engines/kepler_compute.h"
#include "video_core/engines/kepler_memory.h"
#include "video_core/engines/maxwell_3d.h"
#include "video_core/engines/maxwell_dma.h"
#include "video_core/engines/native_acquire_readable.h"
#include "video_core/engines/puller.h"
#include "video_core/gpu.h"
#include "video_core/back_thread_stats.h"
#include "video_core/gpu_split.h"
#include "video_core/gpu_written_pages.h"
#include "video_core/macro_read_md_memory.h"
#include "video_core/list_diag/thread_mark.h"
#include "video_core/memory_manager.h"
#include "video_core/rasterizer_interface.h"

namespace Tegra::Engines {

namespace {

constexpr u32 Gf100BindClassMask = 0xffff;
constexpr u32 Gf100BindValidMask =  0x1f0000 | Gf100BindClassMask;

u32 ReadNativeSemaphoreWord(DmaPusher& dma_pusher, GPUVAddr address) {
    const auto cpu_address = dma_pusher.memory_manager.GpuToCpuAddress(address);
    if (cpu_address && dma_pusher.rasterizer->MustFlushRegion(*cpu_address, sizeof(u32), VideoCommon::CacheType::BufferCache)) {
        namespace BackStats = VideoCommon::BackStats;
        const u64 readback_start = BackStats::Enabled() ? BackStats::Stamp() : 0;
        dma_pusher.rasterizer->FlushRegion(*cpu_address, sizeof(u32), VideoCommon::CacheType::BufferCache);
        if (readback_start != 0) {
            BackStats::Add(BackStats::shared.semaphore_readbacks, 1);
            BackStats::Add(BackStats::shared.semaphore_readback_ticks, BackStats::Stamp() - readback_start);
        }
        const u32 value = dma_pusher.memory_manager.Read<u32>(address);
        LOG_WARNING(HW_GPU, "Native semaphore buffer readback: address={:#x}, current={}", address, value);
        return value;
    }
    return dma_pusher.memory_manager.Read<u32>(address);
}


// With the GPU thread split (gpu_split.h) the rasterizer belongs to the back thread: work that
// only feeds it runs there in order; reads of what it wrote first wait for it (DrainBack).
template <typename Func>
void OnBack(const Func& func) {
    if (auto& split = VideoCommon::GpuSplit::Get(); split.Active()) {
        split.Defer(func);
    } else {
        func();
    }
}

// MD (docs/draw-path-plan.md 14.3): the semaphore the puller writes through the rasterizer's Query is a ranged write of
// `bytes` bytes at the semaphore address, noted after the Defer that carries it was committed. Nothing without the split
// or without the mechanism.
void NoteSemaphoreWrite(DmaPusher& dma_pusher, GPUVAddr address, size_t bytes) {
    auto& split = VideoCommon::GpuSplit::Get();
    if (auto* const md = split.MacroMd(); md != nullptr && split.Active()) [[unlikely]] {
        VideoCommon::MacroReadMd::MemoryTranslate env{dma_pusher.memory_manager};
        VideoCommon::MacroReadMd::NoteSemaphoreWrite(*md, env, address, bytes, split.CommandCapturePosition());
    }
}

void DrainBack(VideoCommon::BackStats::DrainSite site) {
    auto& split = VideoCommon::GpuSplit::Get();
    split.Drain(site);
    // EDEN_LIST_DIAG: with the split, the thread that drained is the front, and it may use the rasterizer from
    // here (docs/list-diag-design.md, 3.8.6). Without the split there is no drain and no mark: other/unknown.
    if (split.Active()) {
        VideoCommon::ListDiag::MarkThread(VideoCommon::ListDiag::ThreadRole::Front);
    }
}

// docs/speed-round.md V1.2 and V9.1: policy native_acquire_fences, read once by the front.
NativeAcquireFences::Mode AcquireFencesMode() {
    static const NativeAcquireFences::Mode mode = [] {
        switch (Core::Policy::Session().native_acquire_fences) {
        case Core::Policy::NativeAcquireFences::Idle:
            return NativeAcquireFences::Mode::Idle;
        case Core::Policy::NativeAcquireFences::Quiet:
            return NativeAcquireFences::Mode::Quiet;
        case Core::Policy::NativeAcquireFences::Force:
            break;
        }
        return NativeAcquireFences::Mode::Force;
    }();
    return mode;
}

// docs/draw-path-plan.md 27 (C-3, step A): policy native_acquire_answer, read once by the front. verify decides before the
// drain of a fresh native acquire whether it is met, then drains as before and checks the decision; drain does nothing.
bool AcquireAnswerVerify() {
    static const bool verify = Core::Policy::Session().native_acquire_answer_verify;
    return verify;
}

/// What the front decided before the drain of a fresh native acquire (native_acquire_answer=verify).
struct AcquireAnswerProbe {
    NativeAcquireReadable::Decision decision;
    u32 word_before;  ///< the word the decision read (0 when it read none)
    bool work_queued; ///< something sent is above the back's consumed position: what a narrowed cut would wait for
};

/// The decision of NativeAcquireReadable with its inputs, read on the front BEFORE the drain: no cache and no rasterizer
/// (AGENTS.md 4: the front consults neither before a full drain). The word is a plain read of guest memory, made only
/// when the other inputs say no writer of the back can be touching it (NativeAcquireReadable::MayReadWord, C3-B1).
AcquireAnswerProbe DecideAcquireAnswer(DmaPusher& dma_pusher, GPUVAddr address, u32 op, u32 value) {
    namespace Readable = NativeAcquireReadable;
    auto& split = VideoCommon::GpuSplit::Get();
    const auto& memory = dma_pusher.memory_manager;
    // 15.13: the page bits are fed only with gpu_written_lists=cut.
    static const bool lists_cut = Core::Policy::Session().gpu_written_lists_cut;
    Readable::Inputs in;
    in.op = op;
    in.value = value;
    in.lists_cut = lists_cut;
    // As FenceManager::SignalFenceCoalesced: with delayed fences a puller release lands at fence completion, after the
    // back ran its entry, so `consumed` does not say it landed.
    in.delayed_fences = Settings::IsGPUFenceBehaviorDefault()
                            ? Settings::IsGPULevelHigh()
                            : Settings::IsGPUFenceBehaviorBalanced() || Settings::IsGPUFenceBehaviorAccurate();
    in.syncpoint_shim = memory.OverlapsSyncpointShim(address, sizeof(u32));
    VideoCommon::MacroReadMd::Mechanism* const md = split.Active() ? split.MacroMd() : nullptr;
    in.tracker_available = md != nullptr;
    bool work_queued = false;
    if (md != nullptr) {
        // `consumed` first, the word after it: whatever the back wrote while running the entries below `consumed` is
        // in memory for the read (GpuSplit::ConsumedNow). A later `consumed` would only be more permissive.
        const u64 consumed = split.ConsumedNow();
        work_queued = split.CommandCapturePosition() > consumed;
        if (const std::optional<DAddr> device = memory.GpuToCpuAddress(address)) {
            in.page_gpu_written = VideoCommon::SessionGpuWrittenPages().Test(*device);
        }
        VideoCommon::MacroReadMd::MemoryTranslate env{memory};
        // Maybe for an address that is not aligned or does not translate: no read then.
        in.queued = md->QueuedWriteAt(env, address, consumed);
        in.dispatch_since = md->LastDispatch() > consumed;
        in.unranged_since = md->LastUnranged() > consumed;
        // C3-B1: the word last, and only when every writer of the back is excluded; a write the back is copying to the
        // same address would otherwise race with this plain read.
        if (Readable::MayReadWord(in)) {
            in.word = memory.TryRead<u32>(address);
        }
    }
    return {Readable::Decide(in), in.word.value_or(0), work_queued};
}

/// After the drain: the check of the decision against the drained word (`drained_ready`: the acquire's ready() on it,
/// before any fence work). A contradiction is a defect of the decision: one error line within a budget, and counted.
void CheckAcquireAnswer(const AcquireAnswerProbe& probe, GPUVAddr address, u32 op, u32 value, u32 drained_word,
                        bool drained_ready) {
    namespace Readable = NativeAcquireReadable;
    const bool contradicted = Readable::Contradicts(probe.decision, probe.word_before, drained_ready, drained_word);
    if (contradicted) [[unlikely]] {
        static Common::LogBudget budget{8};
        if (const Common::LogBudget::Note note = budget.Next(); note.log) {
            LOG_ERROR(HW_GPU,
                      "[NativeAcquireAnswer] verify contradiction at {:#x}: op {}, value {}, word before the drain {}, "
                      "after it {} (docs/draw-path-plan.md 27; {} in this session)",
                      address, op, value, probe.word_before, drained_word, note.total);
        }
    }
    if (VideoCommon::BackStats::Enabled()) {
        Readable::Count(VideoCommon::BackStats::shared.native_acquire_answer, probe.decision, probe.work_queued,
                        contradicted);
    }
}

// The forced fence wait for an unmet native acquire (FenceManager::WaitPendingFences(true): the front waits for the
// host GPU to finish all it was given), then the word again; its time goes to `ticks`. Called by the front after a full
// drain (the back is idle), before it sends anything else. D5, statistics only (`probe`): the fence manager's state
// before the wait (`known_work`, when the caller already read it after the same drain; read here otherwise), what the
// wait delivered and its time by kind; the delivery counters grow only when fences complete.
u32 ForceFencesForAcquire(DmaPusher& dma_pusher, GPUVAddr address, bool probe, std::atomic<u64>& ticks,
                          const std::optional<VideoCommon::FenceWaitStats::FenceWork>* known_work = nullptr) {
    namespace BackStats = VideoCommon::BackStats;
    std::optional<VideoCommon::FenceWaitStats::FenceWork> fence_work;
    u64 bytes_before = 0, image_bytes_before = 0, batches_before = 0, start = 0;
    if (probe) {
        fence_work = known_work ? *known_work : dma_pusher.rasterizer->PendingFenceWork();
        bytes_before = BackStats::shared.delivered_buffer_bytes_total.load(std::memory_order_relaxed);
        image_bytes_before = BackStats::shared.delivered_image_guest_bytes_total.load(std::memory_order_relaxed);
        batches_before = BackStats::shared.delivered_query_batches_total.load(std::memory_order_relaxed);
        start = BackStats::Stamp();
    }
    u32 word;
    {
        const BackStats::ScopedSharedTime fence_time{ticks};
        dma_pusher.rasterizer->ReleaseFences(true);
        word = ReadNativeSemaphoreWord(dma_pusher, address);
    }
    if (probe) {
        const u64 wait_ticks = BackStats::Stamp() - start;
        BackStats::NoteAcquireFenceWait(
            VideoCommon::FenceWaitStats::Classify(fence_work),
            BackStats::shared.delivered_buffer_bytes_total.load(std::memory_order_relaxed) - bytes_before,
            BackStats::shared.delivered_image_guest_bytes_total.load(std::memory_order_relaxed) - image_bytes_before,
            BackStats::shared.delivered_query_batches_total.load(std::memory_order_relaxed) - batches_before,
            wait_ticks);
    }
    return word;
}

} // Anonymous namespace

void Puller::ProcessBindMethod(DmaPusher& dma_pusher, const MethodCall& method_call) {
    LOG_DEBUG(HW_GPU, "Binding subchannel {} to engine {:#x}", method_call.subchannel, method_call.argument);
    u32 engine = method_call.argument;
    if ((engine & ~Gf100BindClassMask) != 0 && (engine & ~Gf100BindValidMask) == 0) {
        engine &= Gf100BindClassMask;
    }

    // Binding changes engine state the back thread uses (macro modes, tiling).
    DrainBack(VideoCommon::BackStats::DrainBind);
    if (dma_pusher.channel_state.native_abi) dma_pusher.memory_manager.EnableNativeTiling();
    const auto engine_id = static_cast<EngineID>(engine);
    bound_engines[method_call.subchannel] = engine_id;
    switch (engine_id) {
    case EngineID::FERMI_TWOD_A:
        dma_pusher.BindSubchannel(&dma_pusher.channel_state.payload->fermi_2d, method_call.subchannel, EngineTypes::Fermi2D);
        break;
    case EngineID::AMPERE_B:
        if (!dma_pusher.channel_state.native_abi) { UNIMPLEMENTED_MSG("Native GPU class on legacy channel"); return; }
        dma_pusher.channel_state.payload->maxwell_3d.SetNativeTuringMacroMode(true);
        dma_pusher.BindSubchannel(&dma_pusher.channel_state.payload->maxwell_3d, method_call.subchannel, EngineTypes::Maxwell3D);
        break;
    case EngineID::MAXWELL_B:
        dma_pusher.channel_state.payload->maxwell_3d.SetNativeTuringMacroMode(false);
        dma_pusher.BindSubchannel(&dma_pusher.channel_state.payload->maxwell_3d, method_call.subchannel, EngineTypes::Maxwell3D);
        break;
    case EngineID::AMPERE_COMPUTE_B:
        if (!dma_pusher.channel_state.native_abi) { UNIMPLEMENTED_MSG("Native GPU class on legacy channel"); return; }
        [[fallthrough]];
    case EngineID::KEPLER_COMPUTE_B:
        if (engine_id == EngineID::AMPERE_COMPUTE_B && dma_pusher.channel_state.native_macro_context) {
            auto& context = *dma_pusher.channel_state.native_macro_context;
            dma_pusher.channel_state.payload->kepler_compute.SetNativeMacroMode(&context.engine, context.positions, &context);
        } else {
            dma_pusher.channel_state.payload->kepler_compute.SetNativeMacroMode(
                engine_id == EngineID::AMPERE_COMPUTE_B ? &dma_pusher.channel_state.payload->maxwell_3d.GetNativeMacroEngine() : nullptr,
                dma_pusher.channel_state.payload->maxwell_3d.GetNativeMacroPositions());
        }
        dma_pusher.BindSubchannel(&dma_pusher.channel_state.payload->kepler_compute, method_call.subchannel, EngineTypes::KeplerCompute);
        break;
    case EngineID::AMPERE_DMA_COPY_B:
        if (!dma_pusher.channel_state.native_abi) { UNIMPLEMENTED_MSG("Native GPU class on legacy channel"); return; }
        [[fallthrough]];
    case EngineID::MAXWELL_DMA_COPY_A:
        dma_pusher.BindSubchannel(&dma_pusher.channel_state.payload->maxwell_dma, method_call.subchannel, EngineTypes::MaxwellDMA);
        break;
    case EngineID::KEPLER_INLINE_TO_MEMORY_B:
        dma_pusher.BindSubchannel(&dma_pusher.channel_state.payload->kepler_memory, method_call.subchannel, EngineTypes::KeplerMemory);
        break;
    case EngineID::NV01_TIMER:
        dma_pusher.BindSubchannel(&dma_pusher.channel_state.payload->nv01_timer, method_call.subchannel, EngineTypes::Nv01Timer);
        break;
    default:
        UNIMPLEMENTED_MSG("Unimplemented engine {:04X}", engine_id);
        break;
    }
}

void Puller::ProcessFenceActionMethod(DmaPusher& dma_pusher) {
    switch (regs.fence_action.op) {
    case Puller::FenceOperation::Acquire:
        // UNIMPLEMENTED_MSG("Channel Scheduling pending.");
        // WaitFence(regs.fence_action.syncpoint_id, regs.fence_value);
        OnBack([rasterizer = dma_pusher.rasterizer] { rasterizer->ReleaseFences(); });
        break;
    case Puller::FenceOperation::Increment:
        OnBack([rasterizer = dma_pusher.rasterizer,
                id = static_cast<u32>(regs.fence_action.syncpoint_id.Value())] {
            rasterizer->SignalSyncPoint(id);
        });
        break;
    default:
        UNIMPLEMENTED_MSG("Unimplemented operation {}", regs.fence_action.op.Value());
        break;
    }
}

bool Puller::CanResumeNativeAcquire(DmaPusher& dma_pusher, bool idle) {
    if (!native_acquire) {
        return false;
    }
    // The release may still be queued for the split GPU thread's back half (and the caches
    // ReadNativeSemaphoreWord asks are its state). From here on the back is idle, and the front
    // may use the rasterizer (the fences below) until it sends more.
    DrainBack(VideoCommon::BackStats::DrainNativeAcquire);
    if (!native_acquire || dma_pusher.memory_manager.IsShuttingDown()) return false;
    u32 observed = ReadNativeSemaphoreWord(dma_pusher, native_acquire->address);
    bool matched = native_acquire->Matches(observed);
    if (!matched) {
        // docs/speed-round.md V1.2: with native_acquire_fences=idle the acquire did not wait for the GPU. When the
        // front has nothing else from the guest to process (an idle turn), the release may depend on the GPU
        // finishing (or, with delayed fence operations, on the next fence): wait for it once per suspension, as the
        // acquire did before; later idle turns only release what the GPU finished. Busy turns and force: nothing.
        namespace BackStats = VideoCommon::BackStats;
        switch (acquire_fences.OnCheck(AcquireFencesMode(), idle)) {
        case NativeAcquireFences::Action::None:
            break;
        case NativeAcquireFences::Action::Release:
            dma_pusher.rasterizer->ReleaseFences(false);
            observed = ReadNativeSemaphoreWord(dma_pusher, native_acquire->address);
            matched = native_acquire->Matches(observed);
            break;
        case NativeAcquireFences::Action::Force:
            if (BackStats::Enabled()) {
                BackStats::Add(BackStats::shared.acquire_idle_forced, 1);
            }
            observed = ForceFencesForAcquire(dma_pusher, native_acquire->address, BackStats::Enabled(),
                                             BackStats::shared.acquire_idle_force_ticks);
            matched = native_acquire->Matches(observed);
            break;
        }
    }
    if (VideoCommon::CmdDiag::enabled.load(std::memory_order_relaxed)) {
        auto& split = VideoCommon::GpuSplit::Get();
        VideoCommon::CmdDiag::NoteDependency({reinterpret_cast<u64>(&dma_pusher.channel_state),
            dma_pusher.memory_manager.GetID(), split.Active() ? split.CommandCapturePosition() : VideoCommon::CmdDiag::owner_position,
            native_acquire->address, observed, native_acquire->value, matched, false});
    }
    return matched;
}

bool Puller::ResumeNativeAcquire(DmaPusher& dma_pusher) {
    if (!native_acquire) return true;
    // A step of the channel (DmaPusher::Step), not an idle turn of the front loop.
    if (!CanResumeNativeAcquire(dma_pusher, false)) return false;
    // Suspending a native channel on a semaphore and resuming it is the normal flow (Bananza: ~40/s each). Log the
    // first ones and then a running total, instead of a warning per event; the statistics count them all.
    static std::atomic<u64> resumes{};
    if (const u64 count = ++resumes; count <= 16 || count % 4096 == 0) {
        LOG_WARNING(HW_GPU,
                    "Native channel resumed after semaphore: channel={}, address={:#x}, current={}, required={} "
                    "(resumes so far: {})",
                    dma_pusher.channel_state.bind_id, native_acquire->address,
                    dma_pusher.memory_manager.Read<u32>(native_acquire->address), native_acquire->value, count);
    }
    native_acquire.reset();
    return true;
}

void Puller::ProcessSemaphoreTriggerMethod(DmaPusher& dma_pusher) {
    const auto semaphoreOperationMask = 0xF;
    const auto op = GpuSemaphoreOperation(regs.semaphore_trigger & semaphoreOperationMask);
    if (op == GpuSemaphoreOperation::WriteLong) {
        const GPUVAddr sequence_address{regs.semaphore_address.SemaphoreAddress()};
        const u32 payload = regs.semaphore_sequence;
        const auto properties = dma_pusher.channel_state.native_abi && (regs.semaphore_trigger & (1U << 24))
            ? VideoCommon::QueryPropertiesFlags::IsAFence : VideoCommon::QueryPropertiesFlags::HasTimeout;
        OnBack([rasterizer = dma_pusher.rasterizer, sequence_address, properties, payload] {
            VideoCommon::CmdDiag::NoteDependency({VideoCommon::CmdDiag::owner_channel, VideoCommon::CmdDiag::owner_address_space,
            VideoCommon::CmdDiag::owner_position, sequence_address, payload, payload, false, true});
        VideoCommon::BackStats::NoteRelease(sequence_address, VideoCommon::BackStats::ReleasePuller);
            rasterizer->Query(sequence_address, VideoCommon::QueryType::Payload, properties, payload, 0);
        });
        // IsAFence alone writes the payload (4 bytes); with the timestamp (HasTimeout) it writes 16 (query_cache.h,
        // CounterReport).
        NoteSemaphoreWrite(dma_pusher, sequence_address,
                           properties == VideoCommon::QueryPropertiesFlags::IsAFence ? sizeof(u32) : 4 * sizeof(u32));
    } else {
        // Acquires read what the back may still have to write: let it finish first. From here
        // on the back is idle, and the front may use the rasterizer until it sends more.
        // Statistics only: the word as guest memory holds it before the drain (a plain read; the
        // back may be writing it, which is what the drain is for).
        const bool probe = VideoCommon::BackStats::Enabled() && dma_pusher.channel_state.native_abi;
        const u32 word_before =
            probe ? dma_pusher.memory_manager.Read<u32>(regs.semaphore_address.SemaphoreAddress()) : 0;
        // docs/draw-path-plan.md 27 (C-3, step A): with native_acquire_answer=verify, the decision whether this acquire
        // is met without the drain, made before it; the drained path below runs unchanged and checks it. With drain,
        // nothing of this runs.
        static_assert(static_cast<u32>(GpuSemaphoreOperation::AcquireGequal) == NativeAcquireReadable::OpAcquireGequal);
        std::optional<AcquireAnswerProbe> answer;
        if (dma_pusher.channel_state.native_abi && AcquireAnswerVerify()) [[unlikely]] {
            answer = DecideAcquireAnswer(dma_pusher, regs.semaphore_address.SemaphoreAddress(), static_cast<u32>(op),
                                         regs.semaphore_sequence);
        }
        DrainBack(VideoCommon::BackStats::DrainSemaphoreAcquire);
        do {
            u32 word = dma_pusher.memory_manager.Read<u32>(regs.semaphore_address.SemaphoreAddress());
            if (dma_pusher.channel_state.native_abi) {
                word = ReadNativeSemaphoreWord(dma_pusher, regs.semaphore_address.SemaphoreAddress());
                const auto satisfies = [&](u32 value) {
                    if (op == GpuSemaphoreOperation::AcquireEqual) return value == regs.semaphore_sequence;
                    if (op == GpuSemaphoreOperation::AcquireGequal) return value >= regs.semaphore_sequence;
                    if (op == GpuSemaphoreOperation::AcquireMask) return (value & regs.semaphore_sequence) != 0;
                    return false;
                };
                const auto ready = [&] { return satisfies(word); };
                namespace BackStats = VideoCommon::BackStats;
                if (probe) {
                    if (satisfies(word_before)) {
                        BackStats::Add(BackStats::shared.acquire_ready_before, 1);
                    }
                    // The raw word again: `word` may come from a readback of a GPU buffer, which
                    // is not a change the drain made (counted apart, semaphore_readbacks).
                    const u32 word_after = dma_pusher.memory_manager.Read<u32>(
                        regs.semaphore_address.SemaphoreAddress());
                    if (word_before != word_after) {
                        BackStats::Add(BackStats::shared.acquire_changed, 1);
                        // The back is idle after the drain: its notes are safe to read here.
                        BackStats::Add(BackStats::shared.acquire_release_source[BackStats::LastRelease(
                                           regs.semaphore_address.SemaphoreAddress())],
                                       1);
                    }
                    if (op == GpuSemaphoreOperation::AcquireEqual) {
                        BackStats::Add(BackStats::shared.acquire_ops[0], 1);
                    } else if (op == GpuSemaphoreOperation::AcquireGequal) {
                        BackStats::Add(BackStats::shared.acquire_ops[1], 1);
                    } else if (op == GpuSemaphoreOperation::AcquireMask) {
                        BackStats::Add(BackStats::shared.acquire_ops[2], 1);
                    }
                }
                const bool ready_at_once = ready();
                if (answer) [[unlikely]] {
                    CheckAcquireAnswer(*answer, regs.semaphore_address.SemaphoreAddress(), static_cast<u32>(op),
                                       regs.semaphore_sequence, word, ready_at_once);
                }
                if (!ready_at_once) {
                    // docs/speed-round.md V1.1, V1.2 and V9.1: the release that satisfies an unmet native acquire
                    // comes from command lists of another channel or from the guest CPU, not from the GPU finishing;
                    // but the forced wait also delivers what the fence manager holds, which the guest may read (V1.5).
                    // force: the forced wait, as before. idle: only release what the GPU already finished; the forced
                    // wait moves to the idle turns of the suspension (CanResumeNativeAcquire). quiet: the forced wait
                    // unless the fence manager has nothing to deliver; its state is read here, after the full drain
                    // above and before anything else goes to the back (the exception AGENTS.md 4 allows).
                    const NativeAcquireFences::Mode fences_mode = AcquireFencesMode();
                    std::optional<VideoCommon::FenceWaitStats::FenceWork> fence_work;
                    if (NativeAcquireFences::ReadsFenceWork(fences_mode)) {
                        fence_work = dma_pusher.rasterizer->PendingFenceWork();
                    }
                    if (NativeAcquireFences::AtAcquire(fences_mode, fence_work) == NativeAcquireFences::Action::Force) {
                        word = ForceFencesForAcquire(dma_pusher, regs.semaphore_address.SemaphoreAddress(), probe,
                                                     BackStats::shared.acquire_fence_ticks,
                                                     NativeAcquireFences::ReadsFenceWork(fences_mode) ? &fence_work
                                                                                                      : nullptr);
                    } else {
                        if (probe && fences_mode == NativeAcquireFences::Mode::Quiet) {
                            BackStats::Add(BackStats::shared.fence_wait_quiet_skipped, 1);
                        }
                        const BackStats::ScopedSharedTime fence_time{BackStats::shared.acquire_fence_ticks};
                        dma_pusher.rasterizer->ReleaseFences(false);
                        word = ReadNativeSemaphoreWord(dma_pusher, regs.semaphore_address.SemaphoreAddress());
                    }
                }
                if (BackStats::Enabled()) {
                    BackStats::Add(ready_at_once ? BackStats::shared.acquire_ready
                                   : ready()     ? BackStats::shared.acquire_ready_after_fences
                                                 : BackStats::shared.acquire_suspended,
                                   1);
                }
                if (!ready()) {
                    if (!NativeSemaphoreWait::Supported(static_cast<u32>(op))) {
                        if (auto context = dma_pusher.channel_state.native_macro_context) context->engine.native_execution_failed = true;
                        LOG_ERROR(HW_GPU, "Unsupported native semaphore operation {}", static_cast<u32>(op));
                    } else {
                        native_acquire = NativeSemaphoreWait{regs.semaphore_address.SemaphoreAddress(), regs.semaphore_sequence, static_cast<u32>(op)};
                        acquire_fences.Begin(); // a new suspension owes its forced wait (V1.2)
                        static std::atomic<u64> suspensions{}; // rate-limited like the resume above
                        if (const u64 count = ++suspensions; count <= 16 || count % 4096 == 0) {
                            LOG_WARNING(HW_GPU, "Native channel suspended for semaphore: channel={}, address={:#x}, current={}, required={} (suspensions so far: {})",
                                        dma_pusher.channel_state.bind_id, native_acquire->address, word, native_acquire->value, count);
                        }
                    }
                }
                break;
            }
            regs.acquire_source = true;
            regs.acquire_value = regs.semaphore_sequence;
            if (op == GpuSemaphoreOperation::AcquireEqual) {
                regs.acquire_active = true;
                regs.acquire_mode = false;
                if (word != regs.acquire_value) {
                    dma_pusher.rasterizer->ReleaseFences();
                    continue;
                }
            } else if (op == GpuSemaphoreOperation::AcquireGequal) {
                regs.acquire_active = true;
                regs.acquire_mode = true;
                if (word < regs.acquire_value) {
                    dma_pusher.rasterizer->ReleaseFences();
                    continue;
                }
            } else if (op == GpuSemaphoreOperation::AcquireMask) {
                if (word && regs.semaphore_sequence == 0) {
                    dma_pusher.rasterizer->ReleaseFences();
                    continue;
                }
            } else {
                LOG_ERROR(HW_GPU, "Invalid semaphore operation");
            }
        } while (false);
    }
}

void Puller::ProcessSemaphoreRelease(DmaPusher& dma_pusher) {
    const GPUVAddr sequence_address{regs.semaphore_address.SemaphoreAddress()};
    const u32 payload = regs.semaphore_release;
    OnBack([rasterizer = dma_pusher.rasterizer, sequence_address, payload] {
        VideoCommon::CmdDiag::NoteDependency({VideoCommon::CmdDiag::owner_channel, VideoCommon::CmdDiag::owner_address_space,
            VideoCommon::CmdDiag::owner_position, sequence_address, payload, payload, false, true});
        VideoCommon::BackStats::NoteRelease(sequence_address, VideoCommon::BackStats::ReleasePuller);
        rasterizer->Query(sequence_address, VideoCommon::QueryType::Payload,
                          VideoCommon::QueryPropertiesFlags::IsAFence, payload, 0);
    });
    NoteSemaphoreWrite(dma_pusher, sequence_address, sizeof(u32)); // IsAFence alone: the payload
}

void Puller::ProcessSemaphoreAcquire(DmaPusher& dma_pusher) {
    DrainBack(VideoCommon::BackStats::DrainAcquire);
    u32 word = dma_pusher.memory_manager.Read<u32>(regs.semaphore_address.SemaphoreAddress());
    const auto value = regs.semaphore_acquire;
    while (word != value) {
        regs.acquire_active = true;
        regs.acquire_value = value;
        dma_pusher.rasterizer->ReleaseFences();
        word = dma_pusher.memory_manager.Read<u32>(regs.semaphore_address.SemaphoreAddress());
        // TODO(kemathe73) figure out how to do the acquire_timeout
        regs.acquire_mode = false;
        regs.acquire_source = false;
    }
}

/// Calls a GPU puller method.
void Puller::CallPullerMethod(DmaPusher& dma_pusher, const MethodCall& method_call) {
    regs.reg_array[method_call.method] = method_call.argument;
    const auto method = static_cast<BufferMethods>(method_call.method);

    switch (method) {
    case BufferMethods::BindObject: {
        ProcessBindMethod(dma_pusher, method_call);
        break;
    }
    case BufferMethods::Nop:
    case BufferMethods::SemaphoreAddressHigh:
    case BufferMethods::SemaphoreAddressLow:
    case BufferMethods::SemaphoreSequencePayload:
    case BufferMethods::SyncpointPayload:
    case BufferMethods::WrcacheFlush:
        break;
    case BufferMethods::RefCnt:
        OnBack([rasterizer = dma_pusher.rasterizer] { rasterizer->SignalReference(); });
        break;
    case BufferMethods::SyncpointOperation:
        ProcessFenceActionMethod(dma_pusher);
        break;
    case BufferMethods::WaitForIdle:
        OnBack([rasterizer = dma_pusher.rasterizer] { rasterizer->WaitForIdle(); });
        VideoCommon::GpuSplit::Get().NoteHostWait(
            VideoCommon::MacroReadSim::Source::HostWaitIdle); // MD: a host-level wait (14.3)
        break;
    case BufferMethods::SemaphoreOperation: {
        ProcessSemaphoreTriggerMethod(dma_pusher);
        break;
    }
    case BufferMethods::NonStallInterrupt: {
        LOG_ERROR(HW_GPU, "Special puller engine method NonStallInterrupt not implemented");
        break;
    }
    case BufferMethods::MemOpA: {
        LOG_TRACE(HW_GPU, "Memory Operation A: argument={:#x}", method_call.argument);
        break;
    }
    case BufferMethods::MemOpB: {
        // Implement this better.
        OnBack([rasterizer = dma_pusher.rasterizer] { rasterizer->InvalidateGPUCache(); });
        break;
    }
    case BufferMethods::MemOpC:
    case BufferMethods::MemOpD: {
        LOG_TRACE(HW_GPU, "Memory Operation {}: argument={:#x}",
                  method == BufferMethods::MemOpC ? 'C' : 'D', method_call.argument);
        break;
    }
    case BufferMethods::SemaphoreAcquire: {
        ProcessSemaphoreAcquire(dma_pusher);
        break;
    }
    case BufferMethods::SemaphoreRelease: {
        ProcessSemaphoreRelease(dma_pusher);
        break;
    }
    case BufferMethods::Yield: {
        // TODO(Kmather73): Research and implement this method.
        LOG_ERROR(HW_GPU, "Special puller engine method Yield not implemented");
        break;
    }
    default:
        LOG_ERROR(HW_GPU, "Special puller engine method {:X} not implemented", method);
        break;
    }
}

/// Calls a GPU engine method.
void Puller::CallEngineMethod(DmaPusher& dma_pusher, const MethodCall& method_call) {
    const EngineID engine = bound_engines[method_call.subchannel];
    switch (engine) {
    case EngineID::FERMI_TWOD_A:
        dma_pusher.channel_state.payload->fermi_2d.CallMethod(dma_pusher.system, method_call.method, method_call.argument, method_call.IsLastCall());
        break;
    case EngineID::AMPERE_B:
    case EngineID::MAXWELL_B:
        dma_pusher.channel_state.payload->maxwell_3d.CallMethod(dma_pusher.system, method_call.method, method_call.argument, method_call.IsLastCall());
        break;
    case EngineID::AMPERE_COMPUTE_B:
        if (!dma_pusher.channel_state.native_abi) { UNIMPLEMENTED_MSG("Native GPU class on legacy channel"); return; }
        [[fallthrough]];
    case EngineID::KEPLER_COMPUTE_B:
        dma_pusher.channel_state.payload->kepler_compute.CallMethod(dma_pusher.system, method_call.method, method_call.argument, method_call.IsLastCall());
        break;
    case EngineID::AMPERE_DMA_COPY_B:
        if (!dma_pusher.channel_state.native_abi) { UNIMPLEMENTED_MSG("Native GPU class on legacy channel"); return; }
        [[fallthrough]];
    case EngineID::MAXWELL_DMA_COPY_A:
        dma_pusher.channel_state.payload->maxwell_dma.CallMethod(dma_pusher.system, method_call.method, method_call.argument, method_call.IsLastCall());
        break;
    case EngineID::KEPLER_INLINE_TO_MEMORY_B:
        dma_pusher.channel_state.payload->kepler_memory.CallMethod(dma_pusher.system, method_call.method, method_call.argument, method_call.IsLastCall());
        break;
    case EngineID::NV01_TIMER:
        dma_pusher.channel_state.payload->nv01_timer.CallMethod(dma_pusher.system, method_call.method, method_call.argument, method_call.IsLastCall());
        break;
    default:
        UNIMPLEMENTED_MSG("Unimplemented engine");
        break;
    }
}

/// Calls a GPU engine multivalue method.
void Puller::CallEngineMultiMethod(DmaPusher& dma_pusher, u32 method, u32 subchannel, const u32* base_start, u32 amount, u32 methods_pending) {
    const EngineID engine = bound_engines[subchannel];
    switch (engine) {
    case EngineID::FERMI_TWOD_A:
        dma_pusher.channel_state.payload->fermi_2d.CallMultiMethod(dma_pusher.system, method, base_start, amount, methods_pending);
        break;
    case EngineID::AMPERE_B:
    case EngineID::MAXWELL_B:
        dma_pusher.channel_state.payload->maxwell_3d.CallMultiMethod(dma_pusher.system, method, base_start, amount, methods_pending);
        break;
    case EngineID::AMPERE_COMPUTE_B:
        if (!dma_pusher.channel_state.native_abi) { UNIMPLEMENTED_MSG("Native GPU class on legacy channel"); return; }
        [[fallthrough]];
    case EngineID::KEPLER_COMPUTE_B:
        dma_pusher.channel_state.payload->kepler_compute.CallMultiMethod(dma_pusher.system, method, base_start, amount, methods_pending);
        break;
    case EngineID::AMPERE_DMA_COPY_B:
        if (!dma_pusher.channel_state.native_abi) { UNIMPLEMENTED_MSG("Native GPU class on legacy channel"); return; }
        [[fallthrough]];
    case EngineID::MAXWELL_DMA_COPY_A:
        dma_pusher.channel_state.payload->maxwell_dma.CallMultiMethod(dma_pusher.system, method, base_start, amount, methods_pending);
        break;
    case EngineID::KEPLER_INLINE_TO_MEMORY_B:
        dma_pusher.channel_state.payload->kepler_memory.CallMultiMethod(dma_pusher.system, method, base_start, amount, methods_pending);
        break;
    case EngineID::NV01_TIMER:
        dma_pusher.channel_state.payload->nv01_timer.CallMultiMethod(dma_pusher.system, method, base_start, amount, methods_pending);
        break;
    default:
        UNIMPLEMENTED_MSG("Unimplemented engine");
        break;
    }
}

/// Calls a GPU method.
void Puller::CallMethod(DmaPusher& dma_pusher, const MethodCall& method_call) {
    LOG_TRACE(HW_GPU, "Processing method {:08X} on subchannel {}", method_call.method, method_call.subchannel);
    ASSERT(method_call.subchannel < bound_engines.size());

    if (ExecuteMethodOnEngine(dma_pusher, method_call.method)) {
        CallEngineMethod(dma_pusher, method_call);
    } else {
        CallPullerMethod(dma_pusher, method_call);
    }
}

/// Calls a GPU multivalue method.
void Puller::CallMultiMethod(DmaPusher& dma_pusher, u32 method, u32 subchannel, const u32* base_start, u32 amount, u32 methods_pending) {
    LOG_TRACE(HW_GPU, "Processing method {:08X} on subchannel {}", method, subchannel);
    ASSERT(subchannel < bound_engines.size());
    if (ExecuteMethodOnEngine(dma_pusher, method)) {
        CallEngineMultiMethod(dma_pusher, method, subchannel, base_start, amount, methods_pending);
    } else {
        for (u32 i = 0; i < amount; i++) {
            CallPullerMethod(dma_pusher, MethodCall{
                method,
                base_start[i],
                subchannel,
                methods_pending - i,
            });
        }
    }
}

/// Determines where the method should be executed.
[[nodiscard]] bool Puller::ExecuteMethodOnEngine(DmaPusher& dma_pusher, u32 method) {
    const auto buffer_method = BufferMethods(method);
    return buffer_method >= BufferMethods::NonPullerMethods;
}

} // namespace Tegra::Engines
