// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <optional>

#include "common/assert.h"
#include "common/log_budget.h"
#include "common/logging.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/policy_registry.h"
#include "video_core/video_core.h"
#include "video_core/control/channel_state.h"
#include "video_core/dma_pusher.h"
#include "video_core/engines/fermi_2d.h"
#include "video_core/engines/kepler_compute.h"
#include "video_core/engines/kepler_memory.h"
#include "video_core/engines/maxwell_3d.h"
#include "video_core/engines/maxwell_dma.h"
#include "video_core/engines/puller.h"
#include "video_core/gpu.h"
#include "video_core/host1x/host1x.h"
#include "video_core/back_thread_stats.h"
#include "video_core/gpu_split.h"
#include "video_core/accuracy_parts.h"
#include "video_core/gpu_written_pages.h"
#include "video_core/macro_read_md_memory.h"
#include "video_core/list_diag/thread_mark.h"
#include "video_core/memory_manager.h"
#include "video_core/rasterizer_interface.h"

namespace Tegra::Engines {

namespace {

constexpr u32 Gf100BindClassMask = 0xffff;
constexpr u32 Gf100BindValidMask =  0x1f0000 | Gf100BindClassMask;

// Guest CPU writes to cached memory may be held until the next command list (vk_rasterizer.cpp, OnCPUWrite). A
// semaphore acquire is where an already-running command list waits for the guest CPU or GPU to release, so held writes
// must be applied before a semaphore readback (which would otherwise overwrite them) and before the list continues.
// Callers have drained the split's back thread, so the front may use the rasterizer safely.
void ApplyHeldCpuWrites(DmaPusher& dma_pusher) {
    dma_pusher.rasterizer->InvalidateGPUCache();
}

u32 ReadNativeSemaphoreWord(DmaPusher& dma_pusher, GPUVAddr address) {
    const auto cpu_address = dma_pusher.memory_manager.GpuToCpuAddress(address);
    if (cpu_address && dma_pusher.rasterizer->MustFlushRegion(*cpu_address, sizeof(u32), VideoCommon::CacheType::BufferCache)) {
        // Held guest writes go in first: the readback would otherwise put the GPU's older copy over them.
        ApplyHeldCpuWrites(dma_pusher);
        namespace BackStats = VideoCommon::BackStats;
        // docs/back-thread-split-plan.md 3.38: read by the medium "Fences" line only.
        const u64 readback_start = BackStats::Probes(VideoCommon::BackStatsSelection::Group::Queries, VideoCommon::BackStatsSelection::Level::Medium) ? BackStats::Stamp() : 0;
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

// docs/draw-path-plan.md 27 (C-3 relaxed) and 30.3 (C3-B2): a puller release the front's notes will keep by device word,
// bound to the device address the front translates it to here, before it is sent: the back publishes it there
// (PublishRelease), so the word a note names is the word the release writes even if the page table changes before the
// back runs it. Nothing bound without the notes (acquire_answer=drain, split stopped): the back translates as before.
struct BoundRelease {
    AcquireAnswer::ReleaseTarget target;
    AcquireAnswer::Translation translation;
};
BoundRelease BindReleaseForAcquires(DmaPusher& dma_pusher, GPUVAddr address) {
    auto& split = VideoCommon::GpuSplit::Get();
    if (split.ReleaseNotes() == nullptr || !split.Active()) [[likely]] {
        return {};
    }
    // The generation is read before the table (map_generation.h reader protocol).
    const AcquireAnswer::Translation translation{dma_pusher.memory_manager.GetID(),
                                                 dma_pusher.memory_manager.CommandMapGeneration()};
    // An address that does not translate is not bound nor noted: an acquire there does not translate either and drains.
    if (const auto device = dma_pusher.memory_manager.GpuToCpuAddress(address)) {
        return {{*device, true}, translation};
    }
    return {};
}

// The release bound above was just sent (its entry is committed): the notes keep it at the position after it.
void NoteReleaseForAcquires(const BoundRelease& bound, u32 payload, u64 bytes) {
    if (bound.target.bound) {
        VideoCommon::GpuSplit::Get().NoteRelease(bound.target.device, payload, bytes, bound.translation);
    }
}

// The back's publication of a puller release: at the bound device address, or through its own translation of `address`.
void PublishRelease(VideoCore::RasterizerInterface* rasterizer, AcquireAnswer::ReleaseTarget target, GPUVAddr address,
                    VideoCommon::QueryPropertiesFlags properties, u32 payload) {
    // docs/draw-path-plan.md 27 (the QMD feed): what lands is published for the split's front, under the puller.
    const AcquireAnswer::PublishScope publish{AcquireAnswer::Producer::Puller};
    AcquireAnswer::Publish(
        target,
        [&](u64 device) {
            if (rasterizer->QueryAtDevice(device, VideoCommon::QueryType::Payload, properties, payload, 0)) {
                return true;
            }
            // Only the Vulkan rasterizer runs the split, and it takes a device address: a backend that does not would
            // reopen C3-B2 for this release, so it is said.
            static Common::LogBudget budget{4};
            if (const auto note = budget.Next(); note.log) {
                LOG_ERROR(HW_GPU,
                          "[AcquireAnswer] the rasterizer cannot publish a noted release at its bound device address "
                          "{:#x}; published through GPU address {:#x}; {} in this session",
                          device, address, note.total);
            }
            return false;
        },
        [&] { rasterizer->Query(address, VideoCommon::QueryType::Payload, properties, payload, 0); });
}

namespace AA = AcquireAnswer;
static_assert(static_cast<u8>(Core::Policy::AcquireAnswer::Drain) == static_cast<u8>(AA::Mode::Drain));
static_assert(static_cast<u8>(Core::Policy::AcquireAnswer::Noted) == static_cast<u8>(AA::Mode::Noted));
static_assert(static_cast<u8>(Core::Policy::AcquireAnswer::Verify) == static_cast<u8>(AA::Mode::Verify));

// Policy acquire_answer, read once by the front.
AA::Mode AnswerMode() {
    static const AA::Mode mode = static_cast<AA::Mode>(Core::Policy::Session().acquire_answer);
    return mode;
}

// Whether a release the back runs is in guest memory once it ran its entry: fence operations not delayed
// (FenceManager::SignalFenceCoalesced runs them at once) and payload queries not ordered (QueryCacheBase::CounterReport
// writes them at once). The accuracy can change while the game runs: read at each decision.
bool ReleasesLandAtOnce() {
    const bool delay_fence = Settings::IsGPUFenceBehaviorDefault()
                                 ? Settings::IsGPULevelHigh()
                                 : Settings::IsGPUFenceBehaviorBalanced() || Settings::IsGPUFenceBehaviorAccurate();
    return !delay_fence && !VideoCommon::IsHighAccuracyPart(VideoCommon::HighAccuracyPart::QueryOrdering);
}

// The answer without the drain (acquire_answer.h). Reads only what the front may: the page table, the session's
// GPU-written page bits, its own notes, the words the back published (PublishedWords) and its published position. Never guest memory (C3-B1, draw-path-plan
// 30.1: the back's QMD releases and the guest CPU write the word with plain copies); no cache, no scheduler.
AA::Decision DecideWithoutDrain(DmaPusher& dma_pusher, u32 op, GPUVAddr address, u32 value) {
    auto& split = VideoCommon::GpuSplit::Get();
    const AA::ReleaseNotes* const notes = split.ReleaseNotes();
    AA::Inputs in;
    in.op = op;
    in.value = value;
    in.front_macros = split.Active() && split.FrontMacros() && notes != nullptr;
    in.releases_land_at_once = ReleasesLandAtOnce();
    static const bool lists_fed = Core::Policy::Session().gpu_written_lists_cut;
    in.lists_fed = lists_fed;
    // The rest only when the reasons before them hold (the order of AA::ReasonBeforeNotes).
    if (AA::OpSupported(op) && in.front_macros && in.releases_land_at_once && in.lists_fed) {
        // C3-B2: the generation before the table, as for the note it is compared with.
        in.translation = {dma_pusher.memory_manager.GetID(), dma_pusher.memory_manager.CommandMapGeneration()};
        const auto device = dma_pusher.memory_manager.GpuToCpuAddress(address);
        in.translated = device.has_value() && (address & 3) == 0;
        in.syncpoint_shim = dma_pusher.memory_manager.OverlapsSyncpointShim(address, sizeof(u32));
        // C3-B3 (draw-path-plan 30.9): the generation again after the lookups; Decide drains unless it did not move.
        std::atomic_thread_fence(std::memory_order_acquire);
        in.translation_after = dma_pusher.memory_manager.CommandMapGeneration();
        if (in.translated) {
            in.page_gpu_written = VideoCommon::SessionGpuWrittenPages().Test(*device);
            in.queued = notes->At(*device, split.ConsumedNow());
            // The QMD feed: what the back already published at the word (atomics on both sides; no guest memory).
            in.published = AA::SessionPublishedWords().At(*device);
        }
    }
    return AA::Decide(in);
}

// Verify: the drained word against what noted would have answered; counted with the statistics, the first ones logged.
void VerifyAnswer(DmaPusher& dma_pusher, const AA::Decision& decision, u32 op, GPUVAddr address, u32 value, bool drained_ready,
                  u32 drained_word, bool poll) {
    const AA::Disagreement kind = AA::Compare(decision, drained_ready, drained_word);
    // A fresh acquire noted finds unmet drains anyway (only a poll waits for the valve): no lateness there.
    if (kind == AA::Disagreement::None || (kind == AA::Disagreement::Late && !poll)) {
        return;
    }
    namespace BackStats = VideoCommon::BackStats;
    if (BackStats::Enabled()) {
        AA::Add(BackStats::shared.acquire_answer.disagreements[static_cast<std::size_t>(kind)]);
    }
    static Common::LogBudget budget{16};
    if (const auto note = budget.Next(); note.log) {
        static constexpr std::array<const char*, AA::DisagreementCount> names{"none", "late", "unlanded", "wrong",
                                                                               "decreased"};
        static constexpr std::array<const char*, 3> answers{"met by a published release", "met by a queued release",
                                                            "not met"};
        LOG_WARNING(HW_GPU,
                    "[AcquireAnswer] verify: {} at a {} of channel {}, semaphore {:#x} {} {:#x}: noted would have "
                    "answered {} (value {:#x}, producer {}, position {:#x}), the drained word is {:#x}; {} in this "
                    "session",
                    names[static_cast<std::size_t>(kind)], poll ? "poll" : "fresh acquire",
                    dma_pusher.channel_state.bind_id, address, op == AA::OpAcquireEqual ? "==" : ">=", value,
                    answers[static_cast<std::size_t>(decision.answer) < answers.size()
                                ? static_cast<std::size_t>(decision.answer)
                                : answers.size() - 1],
                    decision.value, static_cast<u32>(decision.producer), decision.release_position, drained_word,
                    note.total);
    }
}

[[nodiscard]] u64 NowNanoseconds() {
    return static_cast<u64>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                std::chrono::steady_clock::now().time_since_epoch())
                                .count());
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

// docs/draw-path-plan.md 32.202: policy native_read_back as it runs (fence outside Vulkan, 32.216 D6: no traps there, so
// idle runs as quiet): whether native channels arm read traps. Per call, as the GPU reads it per session: the backend is
// the session's setting.
bool ReadBackTraps() {
    return Core::Policy::NativeReadBackTraps(VideoCore::EffectiveNativeReadBack());
}

// docs/draw-path-plan.md 32.202: the fence mode in effect at an acquire of this channel. Idle is in effect only where read
// traps arm (the policy and a native channel); elsewhere as quiet. Each outcome of idle is said once in the log. Per call:
// two reads of frozen policies and one of the channel's memory manager.
NativeAcquireFences::Effective EffectiveFencesMode(const DmaPusher& dma_pusher) {
    const NativeAcquireFences::Mode mode = AcquireFencesMode();
    const NativeAcquireFences::Effective effective =
        NativeAcquireFences::EffectiveMode(mode, ReadBackTraps(), dma_pusher.memory_manager.UsesNativeTiling());
    if (mode == NativeAcquireFences::Mode::Idle) [[unlikely]] {
        static std::array<std::atomic<bool>, 3> announced{};
        const auto outcome = static_cast<std::size_t>(effective.fallback);
        if (outcome < announced.size() && !announced[outcome].load(std::memory_order_relaxed) &&
            !announced[outcome].exchange(true, std::memory_order_relaxed)) {
            switch (effective.fallback) {
            case NativeAcquireFences::Fallback::None:
                LOG_INFO(HW_GPU,
                         "[AcquireFences] native_acquire_fences=idle in effect (first on channel {}): a native channel "
                         "and native_read_back={}, whose read traps deliver the GPU writes the forced wait delivered",
                         dma_pusher.channel_state.bind_id,
                         Core::Policy::NativeReadBackName(VideoCore::EffectiveNativeReadBack()));
                break;
            case NativeAcquireFences::Fallback::ReadBackFence:
                LOG_INFO(HW_GPU,
                         "[AcquireFences] native_acquire_fences=idle in effect as quiet on every channel: "
                         "native_read_back=fence arms no read traps, and without the forced wait GPU-written data would "
                         "reach the guest late (speed-round V1.5)");
                break;
            case NativeAcquireFences::Fallback::NotNative:
                LOG_INFO(HW_GPU,
                         "[AcquireFences] native_acquire_fences=idle in effect as quiet on channel {} (the first of its "
                         "kind): not a native channel, its GPU writes are copied back at fences and arm no read traps",
                         dma_pusher.channel_state.bind_id);
                break;
            }
        }
    }
    return effective;
}

// SL-3 (docs/critical-path-study.md 8.6): policy acquire_equal, read once by the front.
bool EqualLatched() {
    static const bool latched = Core::Policy::Session().acquire_equal_latched;
    return latched;
}

// Whether a suspension holds its met answer until the step resumes the channel (AcquireAnswer::ResumeMemo): only with the
// latch (acquire_equal=latched, the default since docs/draw-path-plan.md 32.215); without it each look is decided afresh,
// as before.
bool KeepsMetAnswer() {
    static const bool keeps = EqualLatched();
    return keeps;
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
        // 3.38: `ticks` are of the medium "Split drains by caller" line; D5's own stamps (`probe`) are basic.
        const BackStats::ScopedSharedTime fence_time{ticks, BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)};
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
    case Puller::FenceOperation::Acquire: {
        const u32 sp_id = static_cast<u32>(regs.fence_action.syncpoint_id.Value());
        const u32 sp_val = regs.fence_value;
        OnBack([rasterizer = dma_pusher.rasterizer,
                &syncpoints = dma_pusher.system.GPU().Host1x().GetSyncpointManager(), sp_id, sp_val] {
            if (syncpoints.IsReadyHost(sp_id, sp_val)) {
                rasterizer->ReleaseFences(false);
                return;
            }
            rasterizer->ReleaseFences(true);
        });
        break;
    }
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

void Puller::BeginSuspension(DmaPusher& dma_pusher) {
    suspended_since_ns = NowNanoseconds();
    suspension_alarmed = false;
    resume_memo.Clear();
    // SL-1 (front_wake=event): the word this channel waits for, so that the write that lands on it wakes the front.
    // SL-3 (acquire_equal=latched): the same registration holds the latch the poll of an equal acquire looks at.
    latch_registered = false;
    if (VideoCommon::FrontWake::tracking.load(std::memory_order_relaxed) && native_acquire) {
        if (const auto device = dma_pusher.memory_manager.GpuToCpuAddress(native_acquire->address)) {
            latch_registered = VideoCommon::FrontWake::SessionWords().Add(this, *device, native_acquire->value,
                                                                          native_acquire->operation);
            latch_device = *device;
        }
    }
}

// docs/draw-path-plan.md 32.143 (AGENTS.md 5.1, nothing fails in silence): a channel suspended on a native acquire for
// more than 2 s logs an error, once per suspension, in every mode and with the statistics off. The front drains the back
// first (an error path: it may then ask the fence manager), and reads the word through the drained path's read.
void Puller::CheckSuspensionAlarm(DmaPusher& dma_pusher, u64 now_ns) {
    constexpr u64 AlarmNanoseconds = 2'000'000'000;
    if (suspension_alarmed || now_ns - suspended_since_ns < AlarmNanoseconds || dma_pusher.memory_manager.IsShuttingDown()) {
        return;
    }
    suspension_alarmed = true;
    DrainBack(VideoCommon::BackStats::DrainNativeAcquire);
    const u32 word = ReadNativeSemaphoreWord(dma_pusher, native_acquire->address);
    const auto work = dma_pusher.rasterizer->PendingFenceWork();
    const auto& policy = Core::Policy::Session();
    static constexpr std::array<const char*, 3> fence_modes{"idle", "force", "quiet"};
    static constexpr std::array<const char*, 3> answer_modes{"drain", "noted", "verify"};
    const auto fence_mode = static_cast<std::size_t>(policy.native_acquire_fences);
    const auto answer_mode = static_cast<std::size_t>(policy.acquire_answer);
    static std::atomic<u64> alarms{};
    LOG_ERROR(HW_GPU,
              "[AcquireAlarm] channel {} suspended for {:.1f} s on semaphore {:#x}: word {:#x} (last seen {:#x}), waits "
              "for {} {:#x}; native_acquire_fences={}, acquire_answer={}; fence manager: {}; {} alarm(s) in this session",
              dma_pusher.channel_state.bind_id, static_cast<double>(now_ns - suspended_since_ns) / 1e9,
              native_acquire->address, word, acquire_observed,
              native_acquire->operation == AA::OpAcquireEqual     ? "=="
              : native_acquire->operation == AA::OpAcquireGequal  ? ">="
                                                                  : "mask",
              native_acquire->value, fence_mode < fence_modes.size() ? fence_modes[fence_mode] : "?",
              answer_mode < answer_modes.size() ? answer_modes[answer_mode] : "?",
              work ? fmt::format("fences in flight {}, uncommitted operations {}, committed flushes {}, uncommitted "
                                 "flushes {}, coalesced pending {}",
                                 work->fences_in_flight, work->uncommitted_operations, work->committed_flushes,
                                 work->uncommitted_flushes, work->coalesced_pending)
                   : std::string{"not given by the backend"},
              alarms.fetch_add(1, std::memory_order_relaxed) + 1);
}

bool Puller::CanResumeNativeAcquire(DmaPusher& dma_pusher, bool idle) {
    if (!native_acquire) {
        return false;
    }
    // The front loop's look and the step's look of one resume (AcquireAnswer::ResumeMemo): with the experiments whose
    // decision cannot always see a word that meets the acquire, a met answer is held until the step resumes the channel.
    // Off with both at their defaults: each look decides afresh, as before.
    return resume_memo.Check(KeepsMetAnswer(), [&] { return LookAtNativeAcquire(dma_pusher, idle); });
}

bool Puller::LookAtNativeAcquire(DmaPusher& dma_pusher, bool idle) {
    CheckSuspensionAlarm(dma_pusher, NowNanoseconds());
    namespace BackStats = VideoCommon::BackStats;
    // SL-3 (acquire_equal=latched, docs/critical-path-study.md 8.6; the model of xLichx 1d471c6 puller.cpp CanResumeAcquire):
    // a poll of an equal acquire whose word is in the latch table does not drain. The write that lands with the target
    // value (the back, the fence thread) lights the latch, so the counter that goes on to N+1 is not missed; a write the
    // latch does not see (the guest CPU) is found by the drain of the 1 ms valve, which takes the path below as before.
    // A mask acquire, a full table (latch_registered false) and a moved mapping keep the drain.
    if (native_acquire->operation == AA::OpAcquireEqual && latch_registered && EqualLatched() &&
        !dma_pusher.memory_manager.IsShuttingDown()) {
        const u64 latch_now = NowNanoseconds();
        const auto device = dma_pusher.memory_manager.GpuToCpuAddress(native_acquire->address);
        if (device && *device == latch_device) {
            u64 latch_position = 0;
            const bool lit = VideoCommon::FrontWake::SessionWords().TakeLit(this, latch_position);
            if (!lit && AnswerMode() == AA::Mode::Noted) {
                // Check queued/published GPU releases before sleeping behind the 1 ms latch valve so a release
                // queued by another channel resumes immediately instead of stalling up to 1 ms.
                const AA::Decision fast = DecideWithoutDrain(dma_pusher, native_acquire->operation,
                                                             native_acquire->address, native_acquire->value);
                if (fast.answer == AA::Answer::MetByQueued || fast.answer == AA::Answer::MetByPublished) {
                    if (BackStats::Enabled()) {
                        AA::CountDecision(BackStats::shared.acquire_answer.poll, fast);
                    }
                    VideoCommon::GpuSplit::Get().NoteQueuedRelease(fast.release_position);
                    acquire_observed = fast.value;
                    if (VideoCommon::CmdDiag::enabled.load(std::memory_order_relaxed)) {
                        auto& split = VideoCommon::GpuSplit::Get();
                        VideoCommon::CmdDiag::NoteDependency({reinterpret_cast<u64>(&dma_pusher.channel_state),
                            dma_pusher.memory_manager.GetID(),
                            split.Active() ? split.CommandCapturePosition() : VideoCommon::CmdDiag::owner_position,
                            native_acquire->address, acquire_observed, native_acquire->value, true, false});
                    }
                    return true;
                }
            }
            const bool valve_open = acquire_valve.Open(latch_now);
            switch (AA::OnEqualPoll(lit, valve_open)) {
            case AA::EqualPollStep::Resume:
                if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
                    BackStats::Add(BackStats::shared.acquire_equal_latch_resumed, 1);
                }
                // What the front reads after the acquire waits for the entry that wrote the word.
                VideoCommon::GpuSplit::Get().NoteQueuedRelease(latch_position);
                acquire_observed = native_acquire->value; // what the latch saw land; the word is not read
                if (VideoCommon::CmdDiag::enabled.load(std::memory_order_relaxed)) {
                    auto& split = VideoCommon::GpuSplit::Get();
                    VideoCommon::CmdDiag::NoteDependency({reinterpret_cast<u64>(&dma_pusher.channel_state),
                        dma_pusher.memory_manager.GetID(), split.Active() ? split.CommandCapturePosition() : VideoCommon::CmdDiag::owner_position,
                        native_acquire->address, acquire_observed, native_acquire->value, true, false});
                }
                return true;
            case AA::EqualPollStep::Wait:
                if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
                    BackStats::Add(BackStats::shared.acquire_equal_poll_waits, 1);
                }
                return false;
            case AA::EqualPollStep::Drain: {
                // When GPUBack is actively busy executing work (whose GPU release will light the latch via OnWrite),
                // avoid forcing a multi-millisecond DrainBack every 1 ms unless guest RAM already holds the target
                // value (a guest CPU write) or the 16 ms safety valve elapsed.
                constexpr u64 BusySafetyValveNs = 16'000'000;
                auto& split = VideoCommon::GpuSplit::Get();
                if (!idle && split.Active() && !split.BackIdle() &&
                    acquire_valve.Elapsed(latch_now) < BusySafetyValveNs &&
                    dma_pusher.memory_manager.Read<u32>(native_acquire->address) != native_acquire->value) {
                    if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
                        BackStats::Add(BackStats::shared.acquire_equal_poll_waits, 1);
                    }
                    return false;
                }
                if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
                    BackStats::Add(BackStats::shared.acquire_equal_valve_drains, 1);
                }
                acquire_valve.Drained(latch_now);
                break;
            }
            }
        }
    }
    // docs/draw-path-plan.md 27 (C-3 relaxed): acquire_answer=noted resumes the channel without the drain when a queued
    // release meets the acquire, and a busy poll whose queued release falls short waits without the drain until the
    // 1 ms valve opens; everything else drains, and the word is read only after it (C3-B1, 30.1). verify decides the
    // same, then drains as drain does and compares. The front uses no cache, no scheduler and no guest memory here.
    const AA::Mode answer_mode = AnswerMode();
    std::optional<AA::Decision> noted;
    const u64 now = answer_mode != AA::Mode::Drain ? NowNanoseconds() : 0;
    if (answer_mode != AA::Mode::Drain && !dma_pusher.memory_manager.IsShuttingDown()) {
        noted = DecideWithoutDrain(dma_pusher, native_acquire->operation, native_acquire->address,
                                   native_acquire->value);
        const AA::Poll poll = AA::OnPoll(native_acquire->operation, *noted, idle, acquire_valve.Open(now));
        if (BackStats::Enabled()) {
            auto& counters = BackStats::shared.acquire_answer;
            AA::CountDecision(counters.poll, *noted);
            const bool equal = native_acquire->operation == AA::OpAcquireEqual;
            if (poll.step == AA::PollStep::Wait) {
                AA::Add(counters.poll_waits);
                if (equal) {
                    AA::Add(counters.poll_equal_waits);
                }
            } else if (poll.cause == AA::DrainCause::Valve) {
                AA::Add(counters.poll_valve);
                if (equal) {
                    AA::Add(counters.poll_equal_valve);
                }
            } else if (poll.cause == AA::DrainCause::Idle) {
                AA::Add(counters.poll_idle);
                if (equal) {
                    AA::Add(counters.poll_equal_idle);
                }
            }
        }
        if (answer_mode == AA::Mode::Noted) {
            if (poll.step == AA::PollStep::Resume) {
                // What the front reads after the acquire waits for the work sent before the release (queued) or for the
                // entry that wrote it (published).
                VideoCommon::GpuSplit::Get().NoteQueuedRelease(noted->release_position);
                acquire_observed = noted->value; // what meets it; the word is not read
                if (VideoCommon::CmdDiag::enabled.load(std::memory_order_relaxed)) {
                    auto& split = VideoCommon::GpuSplit::Get();
                    VideoCommon::CmdDiag::NoteDependency({reinterpret_cast<u64>(&dma_pusher.channel_state),
                        dma_pusher.memory_manager.GetID(), split.Active() ? split.CommandCapturePosition() : VideoCommon::CmdDiag::owner_position,
                        native_acquire->address, acquire_observed, native_acquire->value, true, false});
                }
                return true;
            }
            if (poll.step == AA::PollStep::Wait) {
                return false;
            }
        }
    }
    if (answer_mode != AA::Mode::Drain) {
        acquire_valve.Drained(now);
    }
    // The release may still be queued for the split GPU thread's back half (and the caches
    // ReadNativeSemaphoreWord asks are its state). From here on the back is idle, and the front
    // may use the rasterizer (the fences below) until it sends more.
    DrainBack(VideoCommon::BackStats::DrainNativeAcquire);
    if (!native_acquire || dma_pusher.memory_manager.IsShuttingDown()) return false;
    u32 observed = ReadNativeSemaphoreWord(dma_pusher, native_acquire->address);
    bool matched = native_acquire->Matches(observed);
    if (noted && answer_mode == AA::Mode::Verify) {
        VerifyAnswer(dma_pusher, *noted, native_acquire->operation, native_acquire->address, native_acquire->value, matched,
                     observed, true);
    }
    if (!matched) {
        // docs/speed-round.md V1.2: with native_acquire_fences=idle the acquire did not wait for the GPU. When the
        // front has nothing else from the guest to process (an idle turn), the release may depend on the GPU
        // finishing (or, with delayed fence operations, on the next fence): wait for it once per suspension, as the
        // acquire did before; later idle turns only release what the GPU finished. Busy turns and force: nothing.
        NativeAcquireFences::Action check = acquire_fences.OnCheck(EffectiveFencesMode(dma_pusher).mode, idle);
        switch (check) {
        case NativeAcquireFences::Action::None:
            break;
        case NativeAcquireFences::Action::Release:
            dma_pusher.rasterizer->ReleaseFences(false);
            observed = ReadNativeSemaphoreWord(dma_pusher, native_acquire->address);
            matched = native_acquire->Matches(observed);
            break;
        case NativeAcquireFences::Action::Force:
            if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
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
    acquire_observed = observed;
    return matched;
}

bool Puller::ResumeNativeAcquire(DmaPusher& dma_pusher) {
    if (!native_acquire) return true;
    // A step of the channel (DmaPusher::Step), not an idle turn of the front loop.
    if (!CanResumeNativeAcquire(dma_pusher, false)) return false;
    // Apply held guest CPU writes before the resumed command list continues. Using OnBack orders the flush on
    // GPUBack when LookAtNativeAcquire resumed without DrainBack (acquire_equal=latched / acquire_answer=noted).
    OnBack([rasterizer = dma_pusher.rasterizer] { rasterizer->InvalidateGPUCache(); });
    // Suspending a native channel on a semaphore and resuming it is the normal flow (Bananza: ~40/s each). Log the
    // first ones and then the running total at powers of two (bounded in a long session; the budget restarts with the
    // game), instead of a warning per event; the statistics count them all.
    static Common::LogBudget resume_budget{16};
    if (const auto note = resume_budget.Next(); note.log) {
        LOG_WARNING(HW_GPU,
                    "Native channel resumed after semaphore: channel={}, address={:#x}, current={}, required={} "
                    "(resumes so far: {})",
                    dma_pusher.channel_state.bind_id, native_acquire->address, acquire_observed,
                    native_acquire->value, note.total);
    }
    native_acquire.reset();
    resume_memo.Clear();
    VideoCommon::FrontWake::SessionWords().Remove(this); // SL-1 (nothing while nothing waits)
    return true;
}

void Puller::ProcessSemaphoreTriggerMethod(DmaPusher& dma_pusher) {
    const auto semaphoreOperationMask = 0xF;
    const auto op = GpuSemaphoreOperation(regs.semaphore_trigger & semaphoreOperationMask);
    static_assert(static_cast<u32>(GpuSemaphoreOperation::AcquireGequal) == AcquireAnswer::OpAcquireGequal);
    static_assert(static_cast<u32>(GpuSemaphoreOperation::AcquireEqual) == AcquireAnswer::OpAcquireEqual);
    if (op == GpuSemaphoreOperation::WriteLong) {
        const GPUVAddr sequence_address{regs.semaphore_address.SemaphoreAddress()};
        const u32 payload = regs.semaphore_sequence;
        const auto properties = dma_pusher.channel_state.native_abi && (regs.semaphore_trigger & (1U << 24))
            ? VideoCommon::QueryPropertiesFlags::IsAFence : VideoCommon::QueryPropertiesFlags::HasTimeout;
        const BoundRelease bound = BindReleaseForAcquires(dma_pusher, sequence_address);
        OnBack([rasterizer = dma_pusher.rasterizer, sequence_address, properties, payload, target = bound.target] {
            VideoCommon::CmdDiag::NoteDependency({VideoCommon::CmdDiag::owner_channel, VideoCommon::CmdDiag::owner_address_space,
            VideoCommon::CmdDiag::owner_position, sequence_address, payload, payload, false, true});
        VideoCommon::BackStats::NoteRelease(sequence_address, VideoCommon::BackStats::ReleasePuller);
            PublishRelease(rasterizer, target, sequence_address, properties, payload);
        });
        // IsAFence alone writes the payload (4 bytes); with the timestamp (HasTimeout) it writes 16 (query_cache.h,
        // CounterReport).
        const u64 release_bytes =
            properties == VideoCommon::QueryPropertiesFlags::IsAFence ? sizeof(u32) : 4 * sizeof(u32);
        NoteSemaphoreWrite(dma_pusher, sequence_address, release_bytes);
        NoteReleaseForAcquires(bound, payload, release_bytes);
    } else {
        // docs/draw-path-plan.md 27 (C-3 relaxed): acquire_answer=noted answers a native acquire met by the last release
        // sent to it and still queued (the commands after the acquire follow it on the back) without the drain; anything
        // else takes the drained path below, as with drain, and the word is read only there (C3-B1, 30.1). verify
        // decides the same, drains as drain does and compares after the drain.
        const AA::Mode answer_mode = dma_pusher.channel_state.native_abi ? AnswerMode() : AA::Mode::Drain;
        static const bool zero_gequal_skip = [] {
            const char* const env = std::getenv("EDEN_ZERO_ACQUIRE_SKIP");
            return env == nullptr || env[0] != '0';
        }();
        if (zero_gequal_skip && answer_mode == AA::Mode::Noted && op == GpuSemaphoreOperation::AcquireGequal &&
            regs.semaphore_sequence == 0 && VideoCommon::GpuSplit::Get().Active()) {
            // Unsigned `word >= 0` is always satisfied (including on the syncpoint shim page 0xbffffff000);
            // apply held CPU writes in stream order on the back thread without draining GPUBack or stalling Front.
            OnBack([rasterizer = dma_pusher.rasterizer] { rasterizer->InvalidateGPUCache(); });
            return;
        }
        std::optional<AA::Decision> noted;
        // SL-3 (acquire_equal=latched): a fresh equal acquire is decided too, even with acquire_answer=drain.
        const bool latched_equal = dma_pusher.channel_state.native_abi && op == GpuSemaphoreOperation::AcquireEqual &&
                                   EqualLatched();
        if (answer_mode != AA::Mode::Drain || latched_equal) {
            namespace BackStats = VideoCommon::BackStats;
            auto& split = VideoCommon::GpuSplit::Get();
            noted = DecideWithoutDrain(dma_pusher, static_cast<u32>(op), regs.semaphore_address.SemaphoreAddress(),
                                       regs.semaphore_sequence);
            if (answer_mode != AA::Mode::Drain && BackStats::Enabled()) {
                auto& counters = BackStats::shared.acquire_answer;
                AA::CountDecision(counters.fresh, *noted);
                // The share a front prediction of compute QMD releases could answer (not built: the QMD is read on the
                // back): no release noted to the word while a compute entry is still queued.
                if (noted->reason == AA::Reason::NoQueuedRelease && split.LastComputeEntry() > split.ConsumedNow()) {
                    AA::Add(counters.unnoted_compute_queued);
                }
            }
            if (AA::PassesWithoutDrain(answer_mode, *noted)) {
                // What the front reads after the acquire waits for the work sent before the release.
                split.NoteQueuedRelease(noted->release_position);
                return;
            }
            // SL-3: the back published exactly the target, nothing is queued to the word and its page is not
            // GPU-written (Decide); the word in guest memory must say the same before the acquire goes on. The read is
            // unsynchronised (the guest CPU may be storing the word, C3-B1): a stale value only sends the acquire to
            // the drain below, which is what happened before; the published value alone is not trusted, since the guest
            // CPU resets equality words without the table seeing it.
            if (latched_equal && answer_mode != AA::Mode::Verify && AA::FreshEqualCandidate(static_cast<u32>(op), *noted)) {
                const u32 memory_word = dma_pusher.memory_manager.Read<u32>(regs.semaphore_address.SemaphoreAddress());
                if (AA::FreshEqualMemoryAgrees(memory_word, regs.semaphore_sequence)) {
                    if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
                        BackStats::Add(BackStats::shared.acquire_equal_fresh_answered, 1);
                    }
                    split.NoteQueuedRelease(noted->published_position);
                    return;
                }
                if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
                    BackStats::Add(BackStats::shared.acquire_equal_fresh_memory_differs, 1);
                }
            }
            // Non-draining unmet AcquireEqual suspend (Fritchii EXP12=4): when guest memory does not
            // already hold the target, register the suspension latch first, re-check queued/published
            // releases and guest memory to close the registration race, and suspend without draining
            // GPUBack. GPUBack/FenceThread releases light the latch and wake Front immediately; guest
            // CPU writes are caught by the 1 ms acquire_valve. EDEN_ACQUIRE_NO_DRAIN=0 disables.
            static const bool acquire_no_drain = [] {
                const char* const env = std::getenv("EDEN_ACQUIRE_NO_DRAIN");
                return env == nullptr || env[0] != '0';
            }();
            if (acquire_no_drain && answer_mode == AA::Mode::Noted && latched_equal && split.Active() &&
                NativeSemaphoreWait::Supported(static_cast<u32>(op)) &&
                !dma_pusher.memory_manager.IsShuttingDown()) {
                const GPUVAddr sem_addr = regs.semaphore_address.SemaphoreAddress();
                const u32 peek_word = dma_pusher.memory_manager.Read<u32>(sem_addr);
                if (peek_word != regs.semaphore_sequence) {
                    native_acquire = NativeSemaphoreWait{sem_addr, regs.semaphore_sequence, static_cast<u32>(op)};
                    BeginSuspension(dma_pusher);
                    if (latch_registered) {
                        const AA::Decision recheck = DecideWithoutDrain(
                            dma_pusher, static_cast<u32>(op), sem_addr, regs.semaphore_sequence);
                        if (AA::PassesWithoutDrain(answer_mode, recheck)) {
                            VideoCommon::FrontWake::SessionWords().Remove(this);
                            latch_registered = false;
                            native_acquire.reset();
                            split.NoteQueuedRelease(recheck.release_position);
                            return;
                        }
                        const u32 recheck_word = dma_pusher.memory_manager.Read<u32>(sem_addr);
                        if (recheck_word == regs.semaphore_sequence) {
                            VideoCommon::FrontWake::SessionWords().Remove(this);
                            latch_registered = false;
                            native_acquire.reset();
                            // Fall through to DrainBack so an already-met guest write resumes immediately.
                        } else {
                            acquire_fences.Begin();
                            acquire_valve.Drained(NowNanoseconds());
                            acquire_observed = recheck_word;
                            if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split,
                                                  VideoCommon::BackStatsSelection::Level::Medium)) {
                                BackStats::Add(BackStats::shared.acquire_ops[0], 1);
                                BackStats::Add(BackStats::shared.acquire_suspended, 1);
                            }
                            // The first one, then the total at powers of two: bounded in a long session.
                            static Common::LogBudget no_drain_budget{1};
                            if (const auto note = no_drain_budget.Next(); note.log) {
                                LOG_INFO(HW_GPU, "[AcquireNoDrain] suspended without drain: total={}", note.total);
                            }
                            return;
                        }
                    } else {
                        native_acquire.reset();
                    }
                }
            }
        }
        // Acquires read what the back may still have to write: let it finish first. From here
        // on the back is idle, and the front may use the rasterizer until it sends more. Nothing
        // reads the word before the drain (docs/draw-path-plan.md 28.2, C3-B1: the guest CPU may be
        // storing it, and a plain read racing that store is a data race on the host).
        const bool probe = VideoCommon::BackStats::Enabled() && dma_pusher.channel_state.native_abi;
        if (noted && noted->reason == AA::Reason::Untranslated) [[unlikely]] {
            static std::atomic<u32> untranslated_logs{0};
            if (untranslated_logs.fetch_add(1, std::memory_order_relaxed) < 6) {
                const GPUVAddr sem_addr = regs.semaphore_address.SemaphoreAddress();
                const auto dev = dma_pusher.memory_manager.GpuToCpuAddress(sem_addr);
                LOG_INFO(HW_GPU,
                         "[AcquireUntranslated] ch={} op={} addr={:#x} seq={:#x} mapped={} aligned={}",
                         dma_pusher.channel_state.bind_id, static_cast<u32>(op), sem_addr,
                         regs.semaphore_sequence, dev.has_value(), (sem_addr & 3) == 0);
            }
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
                const bool ready_at_once = ready();
                if (noted && answer_mode == AA::Mode::Verify) {
                    VerifyAnswer(dma_pusher, *noted, static_cast<u32>(op), regs.semaphore_address.SemaphoreAddress(),
                                 regs.semaphore_sequence, ready_at_once, word, false);
                }
                // 3.38: `probe` (D5, the alarm) runs at every level; the sources and the operations feed the medium
                // "Split drains by caller" line only.
                if (probe && BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
                    if (ready_at_once) {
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
                if (!ready_at_once) {
                    // docs/speed-round.md V1.1, V1.2 and V9.1: the release that satisfies an unmet native acquire
                    // comes from command lists of another channel or from the guest CPU, not from the GPU finishing;
                    // but the forced wait also delivers what the fence manager holds, which the guest may read (V1.5).
                    // force: the forced wait, as before. idle: only release what the GPU already finished; the forced
                    // wait moves to the idle turns of the suspension (CanResumeNativeAcquire). quiet: the forced wait
                    // unless the fence manager has nothing to deliver; its state is read here, after the full drain
                    // above and before anything else goes to the back (the exception AGENTS.md 4 allows).
                    // 32.202: idle only where read traps arm; elsewhere as quiet, counted.
                    const NativeAcquireFences::Effective effective_fences = EffectiveFencesMode(dma_pusher);
                    const NativeAcquireFences::Mode fences_mode = effective_fences.mode;
                    if (effective_fences.fallback != NativeAcquireFences::Fallback::None &&
                        BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split,
                                          VideoCommon::BackStatsSelection::Level::Medium)) {
                        BackStats::Add(BackStats::shared.acquire_idle_as_quiet, 1);
                    }
                    std::optional<VideoCommon::FenceWaitStats::FenceWork> fence_work;
                    if (NativeAcquireFences::ReadsFenceWork(fences_mode)) {
                        fence_work = dma_pusher.rasterizer->PendingFenceWork();
                    }
                    const bool force_at_acquire =
                        NativeAcquireFences::AtAcquire(fences_mode, fence_work) == NativeAcquireFences::Action::Force;
                    if (force_at_acquire) {
                        word = ForceFencesForAcquire(dma_pusher, regs.semaphore_address.SemaphoreAddress(), probe,
                                                     BackStats::shared.acquire_fence_ticks,
                                                     NativeAcquireFences::ReadsFenceWork(fences_mode) ? &fence_work
                                                                                                      : nullptr);
                    } else {
                        if (probe && fences_mode == NativeAcquireFences::Mode::Quiet) {
                            BackStats::Add(BackStats::shared.fence_wait_quiet_skipped, 1);
                        }
                        const BackStats::ScopedSharedTime fence_time{BackStats::shared.acquire_fence_ticks,
                                                                     BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)};
                        dma_pusher.rasterizer->ReleaseFences(false);
                        word = ReadNativeSemaphoreWord(dma_pusher, regs.semaphore_address.SemaphoreAddress());
                    }
                }
                if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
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
                        BeginSuspension(dma_pusher);
                        acquire_fences.Begin(); // a new suspension owes its forced wait (V1.2)
                        if (answer_mode != AA::Mode::Drain || latched_equal) {
                            acquire_valve.Drained(NowNanoseconds()); // the drain above opens the 1 ms window
                        }
                        acquire_observed = word;
                        static std::atomic<u64> suspensions{}; // rate-limited like the resume above
                        if (const u64 count = ++suspensions; count <= 16 || count % 4096 == 0) {
                            LOG_WARNING(HW_GPU, "Native channel suspended for semaphore: channel={}, address={:#x}, current={}, required={} (suspensions so far: {})",
                                        dma_pusher.channel_state.bind_id, native_acquire->address, word, native_acquire->value, count);
                        }
                    }
                } else {
                    ApplyHeldCpuWrites(dma_pusher);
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
        if (!dma_pusher.channel_state.native_abi) {
            ApplyHeldCpuWrites(dma_pusher);
        }
    }
}

void Puller::ProcessSemaphoreRelease(DmaPusher& dma_pusher) {
    const GPUVAddr sequence_address{regs.semaphore_address.SemaphoreAddress()};
    const u32 payload = regs.semaphore_release;
    const BoundRelease bound = BindReleaseForAcquires(dma_pusher, sequence_address);
    OnBack([rasterizer = dma_pusher.rasterizer, sequence_address, payload, target = bound.target] {
        VideoCommon::CmdDiag::NoteDependency({VideoCommon::CmdDiag::owner_channel, VideoCommon::CmdDiag::owner_address_space,
            VideoCommon::CmdDiag::owner_position, sequence_address, payload, payload, false, true});
        VideoCommon::BackStats::NoteRelease(sequence_address, VideoCommon::BackStats::ReleasePuller);
        PublishRelease(rasterizer, target, sequence_address, VideoCommon::QueryPropertiesFlags::IsAFence, payload);
    });
    NoteSemaphoreWrite(dma_pusher, sequence_address, sizeof(u32)); // IsAFence alone: the payload
    NoteReleaseForAcquires(bound, payload, sizeof(u32));
}

void Puller::ProcessSemaphoreAcquire(DmaPusher& dma_pusher) {
    DrainBack(VideoCommon::BackStats::DrainAcquire);
    const GPUVAddr address = regs.semaphore_address.SemaphoreAddress();
    u32 word = dma_pusher.memory_manager.Read<u32>(address);
    const auto value = regs.semaphore_acquire;
    const auto wait_start = std::chrono::steady_clock::now();
    auto next_report = wait_start + std::chrono::seconds(5);
    while (word != value) {
        // Stopping the game must not wait for a semaphore nothing will release.
        if (dma_pusher.memory_manager.IsShuttingDown()) {
            LOG_WARNING(HW_GPU, "Semaphore acquire abandoned for shutdown: address={:#x}, current={}, required={}",
                        address, word, value);
            return;
        }
        regs.acquire_active = true;
        regs.acquire_value = value;
        dma_pusher.rasterizer->ReleaseFences();
        word = dma_pusher.memory_manager.Read<u32>(address);
        if (const auto now = std::chrono::steady_clock::now(); now >= next_report) {
            next_report = now + std::chrono::seconds(5);
            LOG_WARNING(HW_GPU, "GPU waiting {} s for semaphore: address={:#x}, current={}, required={}",
                        std::chrono::duration_cast<std::chrono::seconds>(now - wait_start).count(),
                        address, word, value);
        }
        // TODO(kemathe73) figure out how to do the acquire_timeout
        regs.acquire_mode = false;
        regs.acquire_source = false;
    }
    ApplyHeldCpuWrites(dma_pusher);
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
