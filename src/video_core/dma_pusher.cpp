// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <utility>

#include "common/logging.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/policy_registry.h"
#include "video_core/accuracy_parts.h"
#include "video_core/dma_pusher.h"
#include "video_core/control/channel_state.h"
#include "video_core/engines/fermi_2d.h"
#include "video_core/engines/kepler_compute.h"
#include "video_core/engines/kepler_memory.h"
#include "video_core/engines/maxwell_3d.h"
#include "video_core/engines/maxwell_dma.h"
#include "video_core/gpu.h"
#include "video_core/surface.h"
#include "video_core/textures/decoders.h"
#include "video_core/back_thread_stats.h"
#include "video_core/gpu_split.h"
#include "video_core/gpu_written_list.h"
#include "video_core/gpu_written_pages.h"
#include "video_core/guest_memory.h"
#include "video_core/list_diag/thread_mark.h"
#include "common/log_budget.h"
#include "video_core/memory_manager.h"
#include "video_core/rasterizer_interface.h"
#include "video_core/texture_cache/discard_watch.h"

namespace Tegra {

namespace {
// docs/critical-path-study.md 10.129 N1, list_cut_render_wait=verify: the guest words of the entry the front reads after a
// list cut, read as the unsafe path reads them, summed up (FNV-1a over the words) before and after the full wait.
struct CutEntryWords {
    MemoryManager* memory;
    GPUVAddr address;
    u64 words;
};
bool DigestCutEntryWords(void* context, u64* digest) {
    const auto& entry = *static_cast<const CutEntryWords*>(context);
    // Words that do not translate are read as zeros: nothing to compare (counted as not compared by the split).
    if (!entry.memory->IsFullyMappedRange(entry.address, entry.words * sizeof(u32))) {
        return false;
    }
    Common::ScratchBuffer<CommandHeader> scratch;
    Tegra::Memory::GpuGuestMemory<CommandHeader, Tegra::Memory::GuestMemoryFlags::UnsafeRead> headers(
        *entry.memory, entry.address, entry.words, &scratch);
    u64 hash = 0xcbf29ce484222325ULL;
    const CommandHeader* const words = headers.data();
    for (size_t i = 0; i < headers.size(); ++i) {
        hash = (hash ^ words[i].argument) * 0x100000001b3ULL;
    }
    *digest = hash;
    return true;
}
// The page classification of a command list entry (docs/gpu-produced-data-plan.md 15.13 step 3): the front's, and the one
// list_cut_target=verify takes twice around the wait of sync (docs/critical-path-study.md 10.129 N2).
VideoCommon::GpuWrittenList::EntryPages ClassifyListEntry(const MemoryManager& memory, GPUVAddr address, u64 bytes) {
    // 15.9 item 4: a translation and an atomic load per page of the entry (two for a page with no written bit).
    return VideoCommon::GpuWrittenList::ClassifyEntry(
        address, bytes, [&memory](GPUVAddr at) -> std::optional<u64> { return memory.GpuToCpuAddress(at); },
        VideoCommon::SessionGpuWrittenPages(), VideoCommon::SessionGpuReachPages());
}
// N2 verify: the classification as one number (0: no page written nor reached; 1: written; else the reached page).
bool ClassifyCutEntry(void* context, u64* digest) {
    const auto& entry = *static_cast<const CutEntryWords*>(context);
    const auto pages = ClassifyListEntry(*entry.memory, entry.address, entry.words * sizeof(u32));
    *digest = pages.written ? 1 : pages.reach_page ? 2 | (*pages.reach_page << 2) : 0;
    return true;
}
} // namespace

void DmaPusher::NoteBoundEngine(const Engines::EngineInterface* engine, Engines::EngineTypes engine_type) {
    namespace BackStats = VideoCommon::BackStats;
    // V10.7: the full line of the ring by engine, and the MD mechanism of the policy macro_memory_reads (draw-path-plan
    // 14.3), which classifies engines by this registry with or without statistics.
    const bool full_statistics = BackStats::Probes(VideoCommon::BackStatsSelection::Group::Engine,
                                                   VideoCommon::BackStatsSelection::Level::Full);
    const bool md_runs = Core::Policy::Session().macro_memory_reads != Core::Policy::MacroMemoryReads::Drain;
    if (!full_statistics && !md_runs) {
        return;
    }
    using VideoCommon::DrawPathStats::EngineClass;
    EngineClass engine_class = EngineClass::Other;
    switch (engine_type) {
    case Engines::EngineTypes::Maxwell3D:
        engine_class = EngineClass::Maxwell3D;
        break;
    case Engines::EngineTypes::KeplerCompute:
        engine_class = EngineClass::Compute;
        break;
    case Engines::EngineTypes::MaxwellDMA:
        engine_class = EngineClass::Dma;
        break;
    case Engines::EngineTypes::Fermi2D:
        engine_class = EngineClass::TwoD;
        break;
    case Engines::EngineTypes::Nv01Timer:
    case Engines::EngineTypes::KeplerMemory:
        break;
    }
    VideoCommon::DrawPathStats::NoteBoundEngine(BackStats::engine_registry, engine, engine_class, full_statistics, md_runs);
}

constexpr u32 MacroRegistersStart = 0xE00;
constexpr u32 ComputeInline = 0x6D;

/// docs/gpu-produced-data-plan.md 15.13 step 7: the policy gpu_written_lists (cut: true), read once.
bool GpuWrittenListsCut() {
    static const bool cut = Core::Policy::Session().gpu_written_lists_cut;
    return cut;
}

/// docs/critical-path-study.md 8.6, SL-5: gpu_written_lists=indirect, read once.
bool GpuWrittenListsIndirect() {
    static const bool indirect = Core::Policy::Session().gpu_written_lists_indirect;
    return indirect;
}

/// docs/gpu-produced-data-plan.md 15.59: the policy gpu_list_reads, read once.
Core::Policy::GpuListReads GpuListReadsPolicy() {
    static const Core::Policy::GpuListReads mode = Core::Policy::Session().gpu_list_reads;
    return mode;
}

/// held_write_answer=mirror (docs/draw-path-plan.md 11), read once.
bool HeldWriteAnswerMirror() {
    static const bool mirror = Core::Policy::Session().held_write_answer_mirror;
    return mirror;
}

DmaPusher::DmaPusher(Core::System& system_, MemoryManager& memory_manager_, Control::ChannelState& channel_state_)
    : system{system_}
    , memory_manager{memory_manager_}
    , channel_state{channel_state_}
    , signal_sync{false}
    , synced{false}
{}

DmaPusher::~DmaPusher() = default;

void DmaPusher::DispatchCalls() {
    dma_state.is_last_call = true;
    while (system.IsPoweredOn()) {
        if (!Step()) {
            break;
        }
    }
    if (auto& split = VideoCommon::GpuSplit::Get(); split.Active()) {
        split.Defer([gpu = &system.GPU()] {
            // docs/back-thread-split-plan.md 3.38: read by the full ring line only.
            const VideoCommon::BackStats::ScopedSharedTime list_end{
                VideoCommon::BackStats::shared.list_end, VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Engine, VideoCommon::BackStatsSelection::Level::Full)};
            gpu->FlushCommandsBatched();
            gpu->OnCommandListEnd();
        });
        split.Publish();
        return;
    }
    system.GPU().FlushCommandsBatched();
    system.GPU().OnCommandListEnd();
}

bool DmaPusher::HasFailedNativeWork() const {
    // With the GPU thread split the back thread clears the flags after each method it runs
    // (gpu_split.cpp), as this does on one thread.
    if (VideoCommon::GpuSplit::Get().Active()) {
        return false;
    }
    const auto& context = channel_state.native_macro_context;
    if (!channel_state.native_abi || !context ||
        !(context->engine.native_execution_failed || context->compute_engine.native_execution_failed)) {
        return false;
    }
    // Drop the failed work (a skipped draw or dispatch) and keep the game running instead of
    // hanging on its fences.
    static std::atomic<u32> reported{};
    if (reported.fetch_add(1) < 32) {
        LOG_WARNING(HW_GPU, "Native GPU work failed; skipping it and continuing the channel");
    }
    context->engine.native_execution_failed = false;
    context->compute_engine.native_execution_failed = false;
    return false;
}

bool DmaPusher::Step() {
    command_observation.reset();
    if (HasFailedNativeWork()) return false;
    if (!ib_enable || dma_pushbuffer.empty()) {
        return false;
    }

    if (!puller.ResumeNativeAcquire(*this)) return false;

    CommandList& command_list = dma_pushbuffer.front();

    const size_t prefetch_size = command_list.prefetch_command_list.size();
    const size_t command_list_size = command_list.command_lists.size();

    if (VideoCommon::CmdDiag::enabled.load(std::memory_order_relaxed)) {
        if (auto s = VideoCommon::CmdDiag::active.load()) {
            if (prefetch_size) ++s->host_prefetch;
            if (!prefetch_size && !command_list_size) ++s->empty;
        }
    }
    if (prefetch_size == 0 && command_list_size == 0) {
        dma_pushbuffer.pop();
        dma_pushbuffer_subindex = 0;
        return true;
    }

    if (prefetch_size > 0) {
        const std::span<const CommandHeader> commands{command_list.prefetch_command_list};
        command_resume_offset += ProcessCommands(commands.subspan(command_resume_offset), command_resume_offset);
        if (puller.HasPendingNativeAcquire() || HasFailedNativeWork()) return false;
        command_resume_offset = 0;
        dma_pushbuffer.pop();
        return true;
    }

    auto& current_command = command_list.command_lists[dma_pushbuffer_subindex];
    const CommandListHeader& header = current_command;
    dma_state.dma_get = header.addr;
    if (!header.size && VideoCommon::CmdDiag::enabled.load(std::memory_order_relaxed))
        if (auto s = VideoCommon::CmdDiag::active.load()) ++s->empty;

    if (signal_sync && !synced) {
        std::unique_lock lk(sync_mutex);
        sync_cv.wait(lk, [this]() { return synced; });
        signal_sync = false;
        synced = false;
    }

    bool between_methods_cut_skipped = false;
    static const bool list_wait_skip = [] {
        const char* const value = std::getenv("EDEN_LIST_WAIT_SKIP");
        const bool on = value == nullptr || value[0] != '0';
        LOG_INFO(HW_GPU,
                 "[ListWaitSkip] EDEN_LIST_WAIT_SKIP={} (skip WaitListCut on between-methods entries with no DMA copy pending)",
                 on ? "on" : "off");
        return on;
    }();
    static u64 lws_skipped_no_copy = 0;
    static u64 lws_skipped_copy_disjoint = 0;
    static u64 lws_wait_mid_method = 0;
    static u64 lws_wait_copy_overlap = 0;
    static u64 lws_wait_copy_unranged = 0;
    static u64 lws_retry_gpu_written = 0;
    // docs/gpu-produced-data-plan.md 15.13 step 1: an entry with the sync bit is a host-level wait, and the work sent
    // before it is the cut (noted once, not again when the entry resumes after an acquire). Before deciding an entry,
    // the front waits for the back to reach the last cut, so every GPU write before it has set its page bits. Acquires
    // (semaphore, native) drain already. With gpu_written_lists=off, as before.
    if (auto& cut_split = VideoCommon::GpuSplit::Get(); lists_cut && cut_split.Active()) {
        if (header.sync && command_resume_offset == 0) {
            cut_split.NoteListCut();
            if (VideoCommon::BackStats::Enabled()) {
                VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.gpu_lists.cut_points, 1);
            }
        }
        if (header.size > 0 && cut_split.HasPendingListCut()) {
            const auto log_lws = [&] {
                const u64 total = lws_skipped_no_copy + lws_skipped_copy_disjoint + lws_wait_mid_method +
                                  lws_wait_copy_overlap + lws_wait_copy_unranged;
                if (total != 0 && (total & ((1ULL << 24) - 1ULL)) == 0) {
                    LOG_INFO(HW_GPU,
                             "[ListWaitSkip] no_copy={} copy_disjoint={} wait(mid_method={} copy_overlap={} copy_unranged={}) retry_gpu_written={}",
                             lws_skipped_no_copy, lws_skipped_copy_disjoint, lws_wait_mid_method,
                             lws_wait_copy_overlap, lws_wait_copy_unranged, lws_retry_gpu_written);
                }
            };
            // SL-5: an entry of a carried kind already known GPU-written (the page bits are sticky) need not wait:
            // carried, the back takes its words at its place; falling back, it waits below before it is read.
            if (lists_indirect && IndirectSkipsCut(static_cast<u32>(header.size))) [[unlikely]] {
                indirect_cut_skipped = true;
            } else if (list_wait_skip && dma_state.method_count == 0) {
                // Adapted from Fritchii EDEN_NX2_LIST_WAIT_SKIP + FRITCHII_LIST_COPY_SKIP: a between-methods
                // command buffer entry is CPU-written unless a queued MaxwellDMA copy overlaps its device range.
                bool copy_may_write = false;
                bool copy_disjoint = false;
                bool copy_unranged = false;
                if (cut_split.CopyWritersPendingAtCut()) {
                    const u64 entry_bytes = u64{header.size} * sizeof(u32);
                    u64 off = 0;
                    for (u32 ext = 0; ext < 8 && off < entry_bytes; ++ext) {
                        const GPUVAddr cur = dma_state.dma_get + off;
                        const auto dev = memory_manager.GpuToCpuAddress(cur);
                        if (!dev) {
                            copy_may_write = true;
                            copy_unranged = true;
                            break;
                        }
                        const u64 rem = entry_bytes - off;
                        const u64 span = memory_manager.DeviceContiguousSize(cur, rem);
                        if (span == 0) {
                            copy_may_write = true;
                            copy_unranged = true;
                            break;
                        }
                        const u64 chunk = (std::min)(span, rem);
                        const auto st = cut_split.CheckDmaWriteRangeOverlap(*dev, *dev + chunk);
                        if (st == VideoCommon::GpuSplit::DmaOverlapStatus::Overlap) {
                            copy_may_write = true;
                            break;
                        }
                        if (st == VideoCommon::GpuSplit::DmaOverlapStatus::Unranged) {
                            copy_may_write = true;
                            copy_unranged = true;
                            break;
                        }
                        if (st == VideoCommon::GpuSplit::DmaOverlapStatus::Disjoint) {
                            copy_disjoint = true;
                        }
                        off += chunk;
                    }
                    if (!copy_may_write && off < entry_bytes) {
                        copy_may_write = true;
                        copy_unranged = true;
                    }
                }
                if (!copy_may_write) {
                    between_methods_cut_skipped = true;
                    if (copy_disjoint) {
                        ++lws_skipped_copy_disjoint;
                    } else {
                        ++lws_skipped_no_copy;
                    }
                    log_lws();
                } else {
                    if (copy_unranged) {
                        ++lws_wait_copy_unranged;
                    } else {
                        ++lws_wait_copy_overlap;
                    }
                    log_lws();
                    CutEntryWords entry_words{&memory_manager, dma_state.dma_get, u64{header.size}};
                    cut_split.WaitListCut(&DigestCutEntryWords, &entry_words, &ClassifyCutEntry);
                }
            } else {
                if (list_wait_skip && cut_split.Active()) {
                    ++lws_wait_mid_method;
                    log_lws();
                }
                // N1 verify: the entry's words, N2 verify: its classification, should the cut compare them (read only
                // then).
                CutEntryWords entry_words{&memory_manager, dma_state.dma_get, u64{header.size}};
                cut_split.WaitListCut(&DigestCutEntryWords, &entry_words, &ClassifyCutEntry);
            }
        }
    }

    if (header.size > 0) {
        // Observation 2 of docs/gpu-contract-inventory.md 7.10.18: the words of this list, read below or kept
        // from the submission, come from guest memory. Only the published copy is consulted: no cache, no scheduler.
        VideoCommon::DiscardWatch::ObserveGpuRead(memory_manager, dma_state.dma_get,
                                                  u64{header.size} * sizeof(u32),
                                                  VideoCommon::DiscardWatch::Reader::CommandList);
        // A safe read flushes the caches, which belong to the split's back thread while it runs
        // (the split only starts with unsafe reads; the settings can change mid-game).
        const bool use_safe = !VideoCommon::GpuSplit::Get().Active() &&
                              (Settings::IsDMALevelDefault() ? Settings::IsGPULevelHigh() : Settings::IsDMALevelSafe());
        // docs/gpu-produced-data-plan.md 15.13 steps 3 and 5: an entry in a page the GPU wrote takes the copy from its
        // submission with the bytes the GPU wrote before the last cut (the wait above made its bits current). Not on
        // the safe read, which flushes and reads memory as before. With gpu_written_lists=off, never.
        VideoCommon::GpuWrittenList::EntryPages entry_pages{};
        if (lists_cut && !use_safe) {
            entry_pages = ClassifyGpuWrittenEntry(dma_state.dma_get, u64{header.size} * sizeof(u32));
            if (entry_pages.written && between_methods_cut_skipped) [[unlikely]] {
                ++lws_retry_gpu_written;
                CutEntryWords entry_words{&memory_manager, dma_state.dma_get, u64{header.size}};
                VideoCommon::GpuSplit::Get().WaitListCut(&DigestCutEntryWords, &entry_words, &ClassifyCutEntry);
                entry_pages = ClassifyGpuWrittenEntry(dma_state.dma_get, u64{header.size} * sizeof(u32));
            }
            if (!entry_pages.written && entry_pages.reach_page) {
                NoteReachedEntry(dma_state.dma_get, *entry_pages.reach_page);
            }
        }
        const EntryStart entry_start = ClassifyEntryStart();
        const bool gpu_written = entry_pages.written;
        bool carried = false;
        if (gpu_written && lists_indirect) [[unlikely]] {
            // docs/critical-path-study.md 8.6, SL-5: an entry of the compute or the draw kind is carried (placeholders
            // in command_headers, processed below). Every other GPU-written entry falls back to cut, counted by kind or
            // by reason.
            namespace LI = VideoCommon::ListIndirect;
            const LI::Classified classified = ClassifyIndirectEntry(static_cast<u32>(header.size));
            LI::FallBack reason = classified.reason;
            if (classified.candidate) {
                NoteIndirectCandidate(classified.kind);
                reason = classified.kind == LI::Kind::ComputeCall ? CarryComputeEntry(command_list, header)
                                                                  : CarryDrawEntry(command_list, header);
            }
            carried = reason == LI::FallBack::Count;
            if (!carried) {
                NoteIndirectFallBack(reason);
            }
        }
        const auto schedule_dirty_check = [&](bool force_dirty_check) {
            if (entry_start != EntryStart::MacroData && entry_start != EntryStart::InlineData) {
                return;
            }
            const size_t words = std::min<size_t>(dma_state.method_count, header.size);
            auto* const engine_state = subchannels[dma_state.subchannel];
            if (auto& split = VideoCommon::GpuSplit::Get(); split.Active()) {
                // Exact fast path: with gpu_written_lists cut active and TextureFlush off, MustFlushRegion checks
                // only BufferCache guarded by SessionGpuWrittenPages. Entries composed by ProcessGpuWrittenEntry
                // already supply fresh GPU words directly, so skipping split.Defer(IsMemoryDirty) avoids both
                // 20k/s deferred checks on GPUBack and a redundant second back-thread drain on every cut.
                const bool need_dirty_check =
                    force_dirty_check || !lists_cut ||
                    VideoCommon::IsHighAccuracyPart(VideoCommon::HighAccuracyPart::TextureFlush);
                if (need_dirty_check) {
                    subchannel_dirty_maybe[dma_state.subchannel] = true;
                    split.Defer([engine_state, memory = &memory_manager,
                                 address = GPUVAddr{dma_state.dma_get}, bytes = words * sizeof(u32)] {
                        engine_state->current_dirty = memory->IsMemoryDirty(address, bytes);
                    });
                } else if (subchannel_dirty_maybe[dma_state.subchannel]) {
                    subchannel_dirty_maybe[dma_state.subchannel] = false;
                    split.Defer([engine_state] { engine_state->current_dirty = false; });
                }
            } else {
                engine_state->current_dirty = memory_manager.IsMemoryDirty(dma_state.dma_get, words * sizeof(u32));
            }
        };
        if (!(gpu_written && !carried && lists_cut && !use_safe)) {
            schedule_dirty_check(entry_pages.written);
        }
        if (!carried && std::exchange(indirect_cut_skipped, false)) [[unlikely]] {
            // SL-5: read as cut after all: the wait skipped above (the entry's page bits were set already).
            CutEntryWords entry_words{&memory_manager, dma_state.dma_get, u64{header.size}};
            VideoCommon::GpuSplit::Get().WaitListCut(&DigestCutEntryWords, &entry_words, &ClassifyCutEntry);
        }
        indirect_cut_skipped = false;
        // The words as submitted, unless this entry resumes after an acquire (the words after it
        // may be new) or the GPU has newer words that the safe read would flush.
        const bool submitted = command_resume_offset == 0 &&
                               dma_pushbuffer_subindex < command_list.submitted_offsets.size() &&
                               !(use_safe && memory_manager.IsMemoryDirty(dma_state.dma_get,
                                                                          header.size * sizeof(u32)));
        if (VideoCommon::CmdDiag::enabled.load(std::memory_order_relaxed)) {
            try {
            using namespace VideoCommon::CmdDiag;
            auto session = active.load();
            if (session && channel_state.native_abi && channel_state.memory_manager_owner && rasterizer->SupportsCommandCapture()) {
                auto& split = VideoCommon::GpuSplit::Get();
                Identity id{};
                // C4: an entry in a page the GPU wrote, composed (15.13 step 5).
                id.source = gpu_written ? 3 : submitted ? 0 : use_safe ? 1 : 2;
                id.channel = reinterpret_cast<u64>(&channel_state);
                id.address_space = memory_manager.GetID();
                id.submission = command_list.diagnostic_submission;
                id.entry = dma_pushbuffer_subindex;
                id.resume = command_resume_offset;
                id.generation = memory_manager.CommandMapGeneration();
                id.submission_generation = submitted && dma_pushbuffer_subindex < command_list.submitted_generations.size() ?
                    command_list.submitted_generations[dma_pushbuffer_subindex] : 0;
                if (submitted && !id.submission_generation) id.generation = 0;
                id.position = split.Active() ? split.CommandCapturePosition() : ++owner_position;
                id.address = dma_state.dma_get + command_resume_offset * 4;
                id.bytes = (header.size - command_resume_offset) * 4;
                if (auto request = session->Admit(id)) {
                    const auto channel = channel_state.shared_from_this();
                    const std::weak_ptr<Session> weak_session = session;
                    const std::weak_ptr<Request> weak_request = request;
                    request->execute = [weak_session, weak_request, channel, r = rasterizer] {
                        auto session = weak_session.lock();
                        auto request = weak_request.lock();
                        if (!session || !request) return;
                        request->started = true;
                        if (!request->Pending()) { session->Retire(request); return; }
                        try {
                            r->CaptureCommandList(session, request, channel->memory_manager_owner);
                        } catch (const std::exception& error) {
                            session->disabled = true;
                            request->Terminal(State::Failed, error.what());
                        } catch (...) {
                            session->disabled = true;
                            request->Terminal(State::Failed, "unknown capture callback failure");
                        }
                    };
                    if (split.Active()) {
                        if (!split.TryCommandCapture([](void* raw) { static_cast<Request*>(raw)->execute(); }, request.get())) {
                            ++session->queue_full;
                            request->Terminal(State::Unavailable, "queue-full");
                            session->Retire(request);
                        }
                    } else request->execute();
                    request->Wait();
                    if (!request->Pending() && request->Expired()) session->disabled = true;
                    command_observation = std::make_unique<Observation>();
                    command_observation->session = session;
                    command_observation->request = request;
                    command_observation->generation = [memory = channel->memory_manager_owner] { return memory->CommandMapGeneration(); };
                    LOG_INFO(HW_GPU, "[CmdDiag] session={} attempt={} epoch={} channel={} AS={} submission={} entry={} resume={} cut={} source={} terminal={} reason={} tick={} pin-bytes={} queue-us={} cpu-wait-us={} owner-us={} AMG-not-proven limited-dependency pending-engine-work={} evidence-overflow={} occlusion-queries-perturbed",
                        request->id.session, request->id.attempt, request->id.epoch, id.channel, id.address_space,
                        id.submission, id.entry, id.resume, id.position,
                        gpu_written ? "C4" : submitted ? "C1" : use_safe ? "C2" : "C3",
                        static_cast<int>(request->state), request->reason, request->tick.load(), request->pin_bytes.load(), request->queue_us.load(), request->wait_us.load(), request->owner_us.load(),
                        request->pending_engine.load(), request->evidence_overflow.load());
                    if (request->state == State::Ready) {
                        LOG_INFO(HW_GPU, "[CmdDiag] attempt={} generation={} gpu-address={:#x} device-address={:#x} bytes={} producer-evidence-count={} producer-coverage=limited",
                            request->id.attempt, request->generation.load(), request->id.address,
                            request->device_address.load(), request->id.bytes, request->evidence.size());
                        for (const auto& e : request->evidence)
                            LOG_INFO(HW_GPU, "[CmdDiag] attempt={} producer epoch={} channel={} position={} kind={} address={:#x} size={} recorded={} (footprint only)",
                                request->id.attempt, e.epoch, e.channel, e.position, e.kind, e.address, e.size, e.recorded);
                        for (const auto& d : request->dependencies)
                            LOG_INFO(HW_GPU, "[CmdDiag] attempt={} dependency epoch={} channel={} AS={} position={} address={:#x} observed={} required={} matched={} scheduled-release={} origin-known={} release-channel={} release-position={} (scheduled footprint, limited-dependency)",
                                request->id.attempt,d.epoch,d.channel,d.address_space,d.position,d.address,d.observed,d.required,d.matched,d.release,d.known_origin,d.release_channel,d.release_position);
                    }
                }
            } else if (session && session->unavailable++ < 16) {
                LOG_INFO(HW_GPU, "[CmdDiag] unsupported-backend/abi/channel-lifetime");
            }
            } catch (const std::exception& error) {
                if (auto session = VideoCommon::CmdDiag::active.load()) {
                    session->disabled = true;
                    std::shared_ptr<VideoCommon::CmdDiag::Request> request;
                    { std::lock_guard lock{session->mutex}; request = session->slot; }
                    if (request) request->Terminal(VideoCommon::CmdDiag::State::Failed, "front capture failure");
                }
                command_observation.reset();
                LOG_ERROR(HW_GPU, "[CmdDiag] front capture failed; continuing legacy source: {}", error.what());
            }
        }
        if (carried) [[unlikely]] {
            // SL-5: the words stay on the host GPU; the front parses their slot's placeholders.
            const std::span<const CommandHeader> commands{command_headers.data(), header.size};
            command_resume_offset += ProcessCommands(commands, 0);
        } else if (gpu_written && ProcessGpuWrittenEntry(command_list, header)) {
            // Processed from the composed words; clear stale current_dirty only if a prior entry set it.
            if (subchannel_dirty_maybe[dma_state.subchannel]) [[unlikely]] {
                schedule_dirty_check(false);
            }
        } else {
            if (gpu_written && lists_cut && !use_safe) [[unlikely]] {
                // ProcessGpuWrittenEntry returned false (unavailable fallback): restore legacy dirty check.
                schedule_dirty_check(true);
            }
            if (submitted) {
                const std::span<const CommandHeader> commands{
                    command_list.submitted_words.data() +
                        command_list.submitted_offsets[dma_pushbuffer_subindex],
                    header.size};
                command_resume_offset += ProcessCommands(commands, 0);
            } else if (use_safe) {
                Tegra::Memory::GpuGuestMemory<Tegra::CommandHeader, Tegra::Memory::GuestMemoryFlags::SafeRead>headers(memory_manager, dma_state.dma_get, header.size, &command_headers);
                const std::span<const CommandHeader> commands{headers.data(), headers.size()};
                command_resume_offset += ProcessCommands(commands.subspan(command_resume_offset), command_resume_offset);
            } else {
                Tegra::Memory::GpuGuestMemory<Tegra::CommandHeader, Tegra::Memory::GuestMemoryFlags::UnsafeRead>headers(memory_manager, dma_state.dma_get, header.size, &command_headers);
                const std::span<const CommandHeader> commands{headers.data(), headers.size()};
                command_resume_offset += ProcessCommands(commands.subspan(command_resume_offset), command_resume_offset);
            }
        }
    }

    if (command_observation) {
        auto& o = *command_observation;
        o.Finalize();
        o.session->observed += o.comparable;
        o.session->different += o.differences;
        LOG_INFO(HW_GPU, "[CmdDiag] attempt={} consumed-to={} compared={} differences={} unavailable={} full-equality=false AMG-not-proven limited-dependency",
            o.request->id.attempt, command_resume_offset, o.comparable, o.differences, o.unavailable);
        for (const auto& difference : o.first_differences)
            LOG_INFO(HW_GPU, "[CmdDiag] word={} class={} executed={} reference={}", difference.offset,
                static_cast<int>(difference.kind), difference.executed, difference.reference);
        command_observation.reset();
    }
    if (puller.HasPendingNativeAcquire() || HasFailedNativeWork()) return false;
    command_resume_offset = 0;
    if (++dma_pushbuffer_subindex >= command_list_size) {
        dma_pushbuffer.pop();
        dma_pushbuffer_subindex = 0;
    } else {
        signal_sync = command_list.command_lists[dma_pushbuffer_subindex].sync && Settings::values.sync_memory_operations.GetValue();
    }

    if (signal_sync) {
        VideoCommon::GpuSplit::Get().Drain(VideoCommon::BackStats::DrainSignalSync);
        rasterizer->SignalFence([this]() {
            std::scoped_lock lk(sync_mutex);
            synced = true;
            sync_cv.notify_all();
        });
    }

    return true;
}

VideoCommon::GpuWrittenList::EntryPages DmaPusher::ClassifyGpuWrittenEntry(GPUVAddr address, u64 bytes) const {
    return ClassifyListEntry(memory_manager, address, bytes);
}

void DmaPusher::NoteReachedEntry(GPUVAddr address, u64 device_page) const {
    // 15.25 item 3, the limit the user accepted (CL-B8): nothing in silence. Per entry: an entry with a GPU-written page
    // is not counted even when another of its pages is only in a reach (15.27, CL-D9).
    if (VideoCommon::BackStats::Enabled()) {
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.gpu_lists.reach_entries, 1);
    }
    static Common::LogBudget budget{16};
    if (const auto note = budget.Next(); note.log) {
        LOG_WARNING(HW_GPU,
                    "[GpuWrittenLists] entry at {:#x}: no GPU-written page, a written binding reaches device page {:#x} "
                    "past its mark: not consumed (accepted limit, docs/gpu-produced-data-plan.md 15.25; entries with a "
                    "GPU-written page are not counted; exact: EDEN_NATIVE_SSBO_MARK_WINDOW_MIB=0); {} in this session",
                    address, device_page, note.total);
    }
}

DmaPusher::EntryStart DmaPusher::ClassifyEntryStart() const {
    if (!dma_state.method_count) {
        return EntryStart::Command;
    }
    if (!subchannels[dma_state.subchannel]) {
        return EntryStart::OtherData;
    }
    const auto engine = subchannel_type[dma_state.subchannel];
    if (engine == Engines::EngineTypes::Maxwell3D && dma_state.method >= MacroRegistersStart) {
        return EntryStart::MacroData;
    }
    if (engine == Engines::EngineTypes::KeplerCompute && dma_state.method == ComputeInline && dma_state.non_incrementing) {
        return EntryStart::InlineData;
    }
    return EntryStart::OtherData;
}

VideoCommon::ListIndirect::Classified DmaPusher::ClassifyIndirectEntry(u32 size) const {
    namespace LI = VideoCommon::ListIndirect;
    LI::EntryShape shape;
    shape.size = size;
    shape.resumed = command_resume_offset != 0;
    shape.method = dma_state.method;
    shape.method_count = dma_state.method_count;
    if (dma_state.method_count != 0 && subchannels[dma_state.subchannel] != nullptr) {
        const auto type = subchannel_type[dma_state.subchannel];
        shape.engine = type == Engines::EngineTypes::KeplerCompute ? LI::Engine::Compute
                       : type == Engines::EngineTypes::Maxwell3D   ? LI::Engine::Maxwell3D
                                                                   : LI::Engine::Other;
    }
    return LI::Classify(shape);
}

bool DmaPusher::IndirectSkipsCut(u32 size) const {
    // Every kind is carried now (compute and draw): a candidate falling back waits after all (the caller).
    const VideoCommon::ListIndirect::Classified classified = ClassifyIndirectEntry(size);
    return classified.candidate && ClassifyGpuWrittenEntry(dma_state.dma_get, u64{size} * sizeof(u32)).written;
}

VideoCommon::ListIndirect::FallBack DmaPusher::CarryComputeEntry(const CommandList& command_list,
                                                                 const CommandListHeader& header) {
    namespace LI = VideoCommon::ListIndirect;
    namespace BackStats = VideoCommon::BackStats;
    auto& split = VideoCommon::GpuSplit::Get();
    const u32 count = static_cast<u32>(header.size);
    if (!split.Active() || !split.FrontMacros()) {
        return LI::FallBack::FrontOff;
    }
    auto* const compute = static_cast<Engines::KeplerCompute*>(subchannels[dma_state.subchannel]);
    if (!compute->FrontRunsMacros()) {
        return LI::FallBack::FrontOff;
    }
    LI::SlotTable* const slots = rasterizer->ListSlots();
    if (slots == nullptr) {
        return LI::FallBack::NoSlot;
    }
    // The words must be on one contiguous mapped device range now; the back translates them again at its place (a remap
    // in between is the limit "cut" declares too, docs/gpu-produced-data-plan.md 15.13 step 6(iii)).
    const u64 bytes = u64{count} * sizeof(u32);
    const auto first = memory_manager.GpuToCpuAddress(dma_state.dma_get);
    const auto last = memory_manager.GpuToCpuAddress(dma_state.dma_get + bytes - 1);
    if (!first || !last || *last != *first + bytes - 1) {
        return LI::FallBack::Placement;
    }
    const std::optional<u32> slot = slots->Acquire();
    if (!slot) {
        return LI::FallBack::NoSlot;
    }
    const LI::FallBack taken = compute->FrontTakeListWords(split, dma_state.method, count, *slot);
    if (taken != LI::FallBack::Count) {
        slots->Release(*slot); // Nothing was sent with it
        return taken;
    }
    // At the entry's place: after the work sent before it, the host GPU copies the words into the slot.
    split.Defer([rasterizer_ = rasterizer, address = GPUVAddr{dma_state.dma_get}, count, slot_ = *slot] {
        rasterizer_->SnapshotListWords(address, count, slot_);
    });
    if (indirect_verify) [[unlikely]] {
        VerifyCarriedEntry(command_list, header, *slot);
    }
    command_headers.resize_destructive(count);
    for (u32 k = 0; k < count; ++k) {
        command_headers[k].argument = LI::Placeholder(*slot, k);
    }
    if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
        auto& indirect = BackStats::shared.list_indirect;
        BackStats::Add(indirect.carried[static_cast<size_t>(LI::Kind::ComputeCall)], 1);
        BackStats::Add(indirect.words_placed, count);
        BackStats::Add(indirect.cut_waits_skipped, indirect_cut_skipped ? 1 : 0);
    }
    return LI::FallBack::Count;
}

VideoCommon::ListIndirect::FallBack DmaPusher::CarryDrawEntry(const CommandList& command_list,
                                                              const CommandListHeader& header) {
    namespace LI = VideoCommon::ListIndirect;
    namespace BackStats = VideoCommon::BackStats;
    auto& split = VideoCommon::GpuSplit::Get();
    const u32 count = static_cast<u32>(header.size);
    if (!split.Active() || !split.FrontMacros()) {
        return LI::FallBack::FrontOff;
    }
    auto* const maxwell3d = static_cast<Engines::Maxwell3D*>(subchannels[dma_state.subchannel]);
    if (!maxwell3d->FrontRunsMacros()) {
        return LI::FallBack::FrontOff;
    }
    LI::SlotTable* const slots = rasterizer->ListSlots();
    if (slots == nullptr) {
        return LI::FallBack::NoSlot;
    }
    // As the compute kind (CarryComputeEntry): one contiguous mapped device range now.
    const u64 bytes = u64{count} * sizeof(u32);
    const auto first = memory_manager.GpuToCpuAddress(dma_state.dma_get);
    const auto last = memory_manager.GpuToCpuAddress(dma_state.dma_get + bytes - 1);
    if (!first || !last || *last != *first + bytes - 1) {
        return LI::FallBack::Placement;
    }
    const std::optional<u32> slot = slots->Acquire();
    if (!slot) {
        return LI::FallBack::NoSlot;
    }
    LI::DrawWords words{};
    const LI::FallBack taken = maxwell3d->FrontTakeListDraw(system, split, dma_state.method, *slot, words);
    if (taken != LI::FallBack::Count) {
        slots->Release(*slot); // Nothing was sent with it
        return taken;
    }
    // At the entry's place: after the work sent before it, the host GPU copies the words into the slot and builds the
    // draw command from them (outside the render pass: the draw right after begins it again).
    split.Defer([rasterizer_ = rasterizer, address = GPUVAddr{dma_state.dma_get}, slot_ = *slot, words] {
        rasterizer_->SnapshotListDraw(address, slot_, words);
    });
    if (indirect_verify) [[unlikely]] {
        VerifyCarriedEntry(command_list, header, *slot);
    }
    command_headers.resize_destructive(count);
    for (u32 k = 0; k < count; ++k) {
        command_headers[k].argument = LI::Placeholder(*slot, k);
    }
    if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
        auto& indirect = BackStats::shared.list_indirect;
        BackStats::Add(indirect.carried[static_cast<size_t>(LI::Kind::DrawCall)], 1);
        BackStats::Add(indirect.words_placed, count);
        BackStats::Add(indirect.cut_waits_skipped, indirect_cut_skipped ? 1 : 0);
    }
    return LI::FallBack::Count;
}

void DmaPusher::VerifyCarriedEntry(const CommandList& command_list, const CommandListHeader& header, u32 slot) {
    namespace LI = VideoCommon::ListIndirect;
    namespace BackStats = VideoCommon::BackStats;
    // gpu_list_reads=verify: the words "cut" reads (after a drain, composed with the provenance as entry) against the
    // slot's, which the host GPU copied at the entry's place. They may differ legitimately where a producer sent after
    // the last cut wrote the words (cut does not see it, the slot does); otherwise a difference is a defect of one of
    // the two. The carried words are used either way. The drain and the reads change the timing.
    auto& split = VideoCommon::GpuSplit::Get();
    const u32 count = static_cast<u32>(header.size);
    const u64 bytes = u64{count} * sizeof(u32);
    split.Drain(BackStats::DrainGpuWrittenList);
    const VideoCommon::GpuWrittenList::Chunks chunks = VideoCommon::GpuWrittenList::SplitByPage(
        dma_state.dma_get, bytes, [this](GPUVAddr page) { return memory_manager.GpuToCpuAddress(page); });
    std::span<const u8> submitted_bytes;
    if (command_resume_offset == 0 && dma_pushbuffer_subindex < command_list.submitted_offsets.size()) {
        submitted_bytes = {reinterpret_cast<const u8*>(command_list.submitted_words.data() +
                                                       command_list.submitted_offsets[dma_pushbuffer_subindex]),
                           static_cast<size_t>(bytes)};
    }
    std::array<u32, LI::SlotWords> cut_words{};
    const std::span<u8> out{reinterpret_cast<u8*>(cut_words.data()), static_cast<size_t>(bytes)};
    const std::optional<VideoCommon::GpuWrittenList::EntryRead> read =
        rasterizer->ReadGpuWrittenList(chunks, submitted_bytes, out);
    std::array<u32, LI::SlotWords> slot_words{};
    rasterizer->ReadListSlots(std::span<const u32>{&slot, 1}, slot_words);
    if (!read) {
        return; // Not composed: the renderer's error, counted by the cut path when it reads
    }
    const bool different = !std::equal(cut_words.begin(), cut_words.begin() + count, slot_words.begin());
    if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
        BackStats::Add(BackStats::shared.list_indirect.verify_compared, 1);
        BackStats::Add(BackStats::shared.list_indirect.verify_different, different ? 1 : 0);
    }
    if (!different) {
        return;
    }
    static Common::LogBudget budget{16};
    if (const auto note = budget.Next(); note.log) {
        LOG_ERROR(HW_GPU,
                  "[ListIndirect] verify difference at {:#x} (method {:#x}): slot {} holds {:#010x} {:#010x} {:#010x}, "
                  "cut reads {:#010x} {:#010x} {:#010x} ({} words; a producer after the last cut is a legitimate "
                  "difference); the slot's words are used; {} entries in this session",
                  dma_state.dma_get, dma_state.method, slot, slot_words[0], slot_words[1], slot_words[2], cut_words[0],
                  cut_words[1], cut_words[2], count, note.total);
    }
}

void DmaPusher::NoteIndirectCandidate(VideoCommon::ListIndirect::Kind kind) {
    if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.list_indirect.candidates[static_cast<size_t>(kind)],
                                    1);
    }
}

void DmaPusher::NoteIndirectFallBack(VideoCommon::ListIndirect::FallBack reason) {
    if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
        VideoCommon::BackStats::Add(
            VideoCommon::BackStats::shared.list_indirect.fell_back[static_cast<size_t>(reason)], 1);
    }
}

bool DmaPusher::ProcessGpuWrittenEntry(const CommandList& command_list, const CommandListHeader& header) {
    namespace List = VideoCommon::GpuWrittenList;
    namespace BackStats = VideoCommon::BackStats;
    const u64 read_start = BackStats::Enabled() ? BackStats::Stamp() : 0;
    auto& split = VideoCommon::GpuSplit::Get();
    const u64 bytes = u64{header.size} * sizeof(u32);
    // The copy from the submission, unless the entry resumes after an acquire or has none (15.13 step 6(ii)).
    const bool has_copy =
        command_resume_offset == 0 && dma_pushbuffer_subindex < command_list.submitted_offsets.size();
    // The address is translated page by page when the entry is read (a remap between the submission and the execution
    // is a declared limit, 15.13 step 6(iii)).
    const auto translate = [this, bytes] {
        return List::SplitByPage(dma_state.dma_get, bytes,
                                 [this](GPUVAddr page) { return memory_manager.GpuToCpuAddress(page); });
    };
    command_headers.resize_destructive(header.size);
    const std::span<u8> out{reinterpret_cast<u8*>(command_headers.data()), static_cast<size_t>(bytes)};
    std::span<const u8> submitted_bytes;
    if (has_copy) {
        submitted_bytes = {reinterpret_cast<const u8*>(command_list.submitted_words.data() +
                                                       command_list.submitted_offsets[dma_pushbuffer_subindex]),
                           static_cast<size_t>(bytes)};
    }
    // docs/gpu-produced-data-plan.md 15.59 (LW-1): with gpu_list_reads=cut or verify, an entry with a copy from its
    // submission is composed from the front's snapshot of the list pages while it holds (the same cut epoch, the same
    // CPU-overwrite generation, every page of the entry covered): no drain, no rasterizer, no cache. Otherwise the drain
    // below, and the snapshot is taken again. Without the split the epoch does not move: read as entry.
    //
    // 15.65 (LW-1c), gpu_list_reads=auto: a held snapshot that serves the entry (the same test as cut) composes it (C);
    // otherwise the rent-or-buy decider says whether this entry is read as entry (rent, E) or takes the snapshot after
    // the drain (buy, S; it then serves the rest of the epoch). Each sample is the front time of that path, measured
    // on it (BackStats::Stamp, rdtsc, also with the statistics off; the commands are not part of it). The first drain
    // of an epoch waits for everything the back got since the cut, whichever path follows: the same for both, so the
    // sample of the epoch's first entry starts after it (that wait inflated the chooser of 15.61, 15.62).
    const bool auto_read = list_reads == ListReads::Auto && has_copy && split.Active();
    const u64 auto_start = auto_read ? BackStats::Stamp() : 0;
    bool by_cut = (list_reads == ListReads::Verify || auto_read) && has_copy &&
                  split.Active();
    const bool verify = by_cut && list_reads == ListReads::Verify;
    if (verify) {
        list_verify_scratch.resize(static_cast<size_t>(bytes));
    }
    // Where the snapshot composes: the entry's words, or with verify the scratch compared with the drained words.
    const std::span<u8> composed_target =
        verify ? std::span<u8>{list_verify_scratch.data(), static_cast<size_t>(bytes)} : out;
    List::SnapshotReason reason = List::SnapshotReason::Use;
    bool snapshot_composed = false; ///< composed_target holds the entry from the snapshot
    List::Composed composed;
    if (auto_read && (!list_snapshot.Valid() || list_snapshot.Epoch() != split.ListCutEpoch())) {
        // auto in a renting epoch: no snapshot of this epoch, the answer of Decide without translating the entry twice.
        reason = list_snapshot.Valid() ? List::SnapshotReason::NewEpoch : List::SnapshotReason::First;
    } else if (by_cut) {
        const List::Chunks chunks = translate();
        reason = list_snapshot.Decide(split.ListCutEpoch(), List::CpuOverwriteGeneration(), chunks);
        if (reason == List::SnapshotReason::Use) {
            const List::ListSnapshot::Composed from = list_snapshot.ComposeFrom(composed_target, submitted_bytes, chunks);
            snapshot_composed = NoteSnapshotComposition(from, dma_state.dma_get);
            if (snapshot_composed && !verify) {
                if (read_start != 0) {
                    BackStats::Add(BackStats::shared.gpu_lists.snapshot_entries, 1);
                }
                if (auto_read) {
                    list_read_decider.NoteCompose(BackStats::Stamp() - auto_start);
                }
                NoteGpuWrittenEntry(read_start, from.composed, true, 0, false, 0, command_list);
                const std::span<const CommandHeader> commands{command_headers.data(), header.size};
                command_resume_offset += ProcessCommands(commands.subspan(command_resume_offset), command_resume_offset);
                return true;
            }
            if (!snapshot_composed) {
                reason = List::SnapshotReason::First; // dropped: taken again below
            }
        }
    }
    // 15.65: the held snapshot cannot serve this entry. A snapshot invalidated in a bought epoch (a page outside it, the
    // CPU generation) asks again and gets Buy: one more S sample (its own drain and snapshot, the same path), counted
    // as a retake, not as the epoch's purchase. Buying in the middle of an epoch takes the snapshot after the drain
    // below, as every snapshot.
    bool auto_first = false;
    if (auto_read) {
        by_cut = list_read_decider.AtEntry(split.ListCutEpoch()) ==
                 VideoCommon::GpuWrittenList::ListReadDecider::Decision::Buy;
        auto_first = list_read_decider.EntriesThisEpoch() == 0;
        NoteAutoDecision();
    }
    // 15.13 step 5: the back runs everything sent before this entry (every producer before the cut and the bits it
    // set); from here the front uses the rasterizer until it sends more (AGENTS.md 4, the exception after a DrainBack).
    const bool drain_waited = split.Drain(BackStats::DrainGpuWrittenList);
    const u64 drained_stamp = read_start != 0 || auto_first ? BackStats::Stamp() : 0;
    const u64 drain_end = read_start != 0 ? drained_stamp : 0;
    const u64 auto_sample_start = auto_first ? drained_stamp : auto_start;
    if (split.Active()) {
        VideoCommon::ListDiag::MarkThread(VideoCommon::ListDiag::ThreadRole::Front);
    }
    const List::Chunks chunks = translate();
    u64 downloaded_bytes = 0;
    bool composed_here = false; ///< `out` holds the entry from the snapshot just taken (cut)
    if (by_cut && reason != List::SnapshotReason::Use) {
        // 15.59: the entry's pages become list pages, what is dirty over every list page is downloaded, and the
        // snapshot is taken for this cut; the entry is composed from it (verify: into the scratch, compared below).
        const std::optional<List::SnapshotTaken> taken =
            rasterizer->TakeGpuWrittenListSnapshot(chunks, split.ListCutEpoch(), list_snapshot);
        if (!taken) {
            // The renderer has the consumer and not the snapshot: an error, counted and logged; read as entry.
            list_snapshot.Clear();
            if (read_start != 0) {
                BackStats::Add(BackStats::shared.gpu_lists.unavailable, 1);
            }
            static Common::LogBudget budget{4};
            if (const auto note = budget.Next(); note.log) {
                LOG_ERROR(HW_GPU,
                          "[GpuListReads] the renderer has the consumer but took no snapshot for the entry at {:#x}: "
                          "read as gpu_list_reads=entry; {} in this session",
                          dma_state.dma_get, note.total);
            }
        } else {
            downloaded_bytes = taken->downloaded_bytes;
            if (read_start != 0) {
                auto& lists = BackStats::shared.gpu_lists;
                BackStats::Add(reason == List::SnapshotReason::First           ? lists.snapshots_first
                               : reason == List::SnapshotReason::NewEpoch      ? lists.snapshots_epoch
                               : reason == List::SnapshotReason::PageOutside   ? lists.snapshots_outside
                                                                               : lists.snapshots_cpu,
                               1);
                BackStats::Add(lists.snapshot_bytes, list_snapshot.CopiedBytes());
            }
            const List::ListSnapshot::Composed from = list_snapshot.ComposeFrom(composed_target, submitted_bytes, chunks);
            if (NoteSnapshotComposition(from, dma_state.dma_get)) {
                composed = from.composed;
                snapshot_composed = verify;
                composed_here = !verify;
            }
        }
    }
    if (!composed_here) {
        const std::optional<List::EntryRead> read = rasterizer->ReadGpuWrittenList(chunks, submitted_bytes, out);
        if (!read) {
            // 15.25 item 7 (CL-B7): the renderer said it has the consumer; not composing is an error, counted and
            // logged, and the entry is read as before.
            if (BackStats::Enabled()) {
                BackStats::Add(BackStats::shared.gpu_lists.unavailable, 1);
            }
            static Common::LogBudget budget{4};
            if (const auto note = budget.Next(); note.log) {
                LOG_ERROR(HW_GPU,
                          "[GpuWrittenLists] the renderer has the consumer but did not compose the entry at {:#x}: read "
                          "as before (the copy from the submission or memory without a flush); {} in this session",
                          dma_state.dma_get, note.total);
            }
            return false;
        }
        composed = read->composed;
        downloaded_bytes += read->downloaded_bytes;
        if (snapshot_composed) {
            CompareVerifiedEntry(composed_target, out, dma_state.dma_get, reason == List::SnapshotReason::Use);
        }
    }
    if (auto_read) {
        // A buy whose snapshot was not taken or did not compose read the entry as entry after an error (counted and
        // logged above): neither an S nor an E sample.
        if (composed_here) {
            list_read_decider.NoteBuy(BackStats::Stamp() - auto_sample_start);
        } else if (!by_cut) {
            list_read_decider.NoteRent(BackStats::Stamp() - auto_sample_start);
        }
    }
    NoteGpuWrittenEntry(read_start, composed, has_copy, drain_end, drain_waited, downloaded_bytes, command_list);
    const std::span<const CommandHeader> commands{command_headers.data(), header.size};
    command_resume_offset += ProcessCommands(commands.subspan(command_resume_offset), command_resume_offset);
    return true;
}

void DmaPusher::NoteAutoDecision() {
    namespace BackStats = VideoCommon::BackStats;
    const auto& decider = list_read_decider;
    const VideoCommon::GpuWrittenList::ListReadDecider::Counters& now = decider.GetCounters();
    if (BackStats::Enabled()) {
        auto& lists = BackStats::shared.gpu_lists;
        BackStats::Add(lists.auto_bought_first, now.bought_first - list_read_reported.bought_first);
        BackStats::Add(lists.auto_bought_mid, now.bought_mid - list_read_reported.bought_mid);
        BackStats::Add(lists.auto_rented_only, now.rented_only - list_read_reported.rented_only);
        BackStats::Add(lists.auto_refreshes, now.refreshes - list_read_reported.refreshes);
        BackStats::Add(lists.auto_retakes, now.retakes - list_read_reported.retakes);
        BackStats::StoreAutoGauges(decider.EntriesPerEpoch(), decider.SnapshotCost(), decider.EntryCost(),
                                   decider.ComposeCost(), decider.BreakEven());
    }
    list_read_reported = now;
    if (now.regime_changes == list_read_regimes_logged) {
        return;
    }
    list_read_regimes_logged = now.regime_changes;
    // Microseconds with the calibration of the last statistics report (none with the statistics off: ticks).
    const double ticks_per_us = BackStats::TicksPerMicrosecond();
    const double scale = ticks_per_us > 0.0 ? ticks_per_us : 1.0;
    static Common::LogBudget budget{8};
    if (const auto note = budget.Next(); note.log) {
        LOG_INFO(HW_GPU,
                 "[GpuListReads] auto (docs/gpu-produced-data-plan.md 15.65): now {} (n_hat {:.1f} entries per cut, "
                 "b {:.1f}, S {:.2f} {}, E {:.2f} {}); {} changes in this session",
                 decider.PredictsBuyFirst() ? "buying the snapshot at the first entry of a cut"
                                            : "renting (read per entry), buying when a cut reaches b",
                 decider.EntriesPerEpoch(), decider.BreakEven(), decider.SnapshotCost() / scale,
                 ticks_per_us > 0.0 ? "us" : "ticks", decider.EntryCost() / scale, ticks_per_us > 0.0 ? "us" : "ticks",
                 note.total);
    }
}

bool DmaPusher::NoteSnapshotComposition(const VideoCommon::GpuWrittenList::ListSnapshot::Composed& from,
                                        GPUVAddr address) {
    if (from.missed_bytes == 0) [[likely]] {
        return true;
    }
    // 15.59: the snapshot holds every GPU-written range of its pages, so a read outside them is a defect, never a
    // limit: counted and logged, the snapshot dropped and the entry read after a drain.
    list_snapshot.Clear();
    if (VideoCommon::BackStats::Enabled()) {
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.gpu_lists.snapshot_missed, 1);
    }
    static Common::LogBudget budget{4};
    if (const auto note = budget.Next(); note.log) {
        LOG_ERROR(HW_GPU,
                  "[GpuListReads] the snapshot composed the entry at {:#x} with {} bytes outside its ranges: dropped, "
                  "the entry is read after a drain; {} in this session",
                  address, from.missed_bytes, note.total);
    }
    return false;
}

void DmaPusher::CompareVerifiedEntry(std::span<const u8> from_snapshot, std::span<const u8> drained, GPUVAddr address,
                                     bool earlier_snapshot) const {
    namespace BackStats = VideoCommon::BackStats;
    // 15.59, gpu_list_reads=verify: the drained bytes are executed; the snapshot's are only compared.
    size_t first = drained.size();
    size_t different = 0;
    for (size_t i = 0; i < drained.size(); ++i) {
        if (from_snapshot[i] != drained[i]) {
            first = (std::min)(first, i);
            ++different;
        }
    }
    if (BackStats::Enabled()) {
        BackStats::Add(BackStats::shared.gpu_lists.verify_compared, 1);
        BackStats::Add(BackStats::shared.gpu_lists.verify_different, different != 0 ? 1 : 0);
    }
    if (different == 0) {
        return;
    }
    static Common::LogBudget budget{16};
    if (const auto note = budget.Next(); note.log) {
        LOG_ERROR(HW_GPU,
                  "[GpuListReads] verify difference at {:#x}: {} of {} bytes differ, the first at +{:#x} (snapshot "
                  "{:#04x}, drained {:#04x}); snapshot {}; the drained bytes are used; {} entries in this session",
                  address, different, drained.size(), first, from_snapshot[first], drained[first],
                  earlier_snapshot ? "of an earlier entry of this cut" : "just taken for this entry", note.total);
    }
}

void DmaPusher::NoteGpuWrittenEntry(u64 read_start, const VideoCommon::GpuWrittenList::Composed& composed,
                                    bool has_copy, u64 drain_end, bool drain_waited, u64 downloaded_bytes,
                                    const CommandList& command_list) {
    namespace BackStats = VideoCommon::BackStats;
    if (read_start == 0) {
        return;
    }
    auto& lists = BackStats::shared.gpu_lists;
    BackStats::Add(lists.positive, 1);
    BackStats::Add(lists.read_ticks, BackStats::Stamp() - read_start);
    BackStats::Add(lists.gpu_bytes, composed.gpu_bytes);
    if (!has_copy) {
        BackStats::Add(lists.resumed, 1);
    }
    // 15.48 item 1 and 15.51 (a), (b): what decides the cost path. Only an entry read from its start is classified
    // (a resumed one starts where the acquire left it, not where the filter would look).
    if (command_resume_offset == 0) {
        const EntryStart entry_start = ClassifyEntryStart();
        if (entry_start != EntryStart::Command) {
            BackStats::Add(lists.in_method, 1);
            BackStats::Add(lists.in_macro, entry_start == EntryStart::MacroData ? 1 : 0);
            BackStats::Add(lists.in_inline, entry_start == EntryStart::InlineData ? 1 : 0);
        }
    }
    if (downloaded_bytes != 0) {
        BackStats::Add(lists.downloaded, 1);
        BackStats::Add(lists.downloaded_bytes, downloaded_bytes);
    }
    // 15.59: an entry composed from the snapshot did not drain (drain_end 0).
    if (drain_end != 0) {
        BackStats::Add(lists.drain_pending, drain_waited ? 1 : 0);
        BackStats::Add(lists.drain_ticks, drain_end - read_start);
    }
    // 15.13 step 6(iii): the generation of the command map is kept per entry only with EDEN_LIST_DIAG=cmd.
    if (has_copy && dma_pushbuffer_subindex < command_list.submitted_generations.size()) {
        const u64 submitted_generation = command_list.submitted_generations[dma_pushbuffer_subindex];
        if (submitted_generation != 0 && submitted_generation != memory_manager.CommandMapGeneration()) {
            BackStats::Add(lists.remapped, 1);
        }
    }
}

size_t DmaPusher::ProcessCommands(std::span<const CommandHeader> commands, size_t word_offset) {
    if (VideoCommon::CmdDiag::enabled.load(std::memory_order_relaxed)) return ProcessCommandsImpl<true>(commands, word_offset);
    return ProcessCommandsImpl<false>(commands, word_offset);
}

template <bool Observe>
size_t DmaPusher::ProcessCommandsImpl(std::span<const CommandHeader> commands, size_t word_offset) {
    for (size_t index = 0; index < commands.size();) {
        if constexpr (Observe) {
            if (!VideoCommon::GpuSplit::Get().Active()) {
                ++VideoCommon::CmdDiag::owner_position;
                if (auto s = VideoCommon::CmdDiag::active.load()) VideoCommon::CmdDiag::owner_epoch = s->epoch;
            }
        }
        // Data word of methods command
        if (dma_state.method_count && dma_state.non_incrementing) {
            auto const& command_header = commands[index]; //must ref (MUltiMethod re)
            dma_state.dma_word_offset = u64((word_offset + index) * sizeof(u32));
            u32 max_write = u32(std::min<std::size_t>(index + dma_state.method_count, commands.size()) - index);
            if (channel_state.native_abi && dma_state.method < non_puller_methods) max_write = 1;
            CallMultiMethod<Observe>(&command_header.argument, max_write);
            dma_state.method_count -= max_write;
            dma_state.is_last_call = true;
            index += max_write;
        } else if (dma_state.method_count) {
            auto const command_header = commands[index]; //can copy
            dma_state.dma_word_offset = u64((word_offset + index) * sizeof(u32));
            dma_state.is_last_call = dma_state.method_count <= 1;
            if constexpr (Observe) if (command_observation) command_observation->Scalar(command_header.argument, word_offset + index,
                dma_state.method >= MacroRegistersStart ? VideoCommon::CmdDiag::Word::Macro : VideoCommon::CmdDiag::Word::Argument);
            CallMethod(command_header.argument);
            dma_state.method += !dma_state.non_incrementing ? 1 : 0;
            dma_state.non_incrementing |= dma_increment_once;
            dma_state.method_count--;
            index++;
        } else {
            auto const command_header = commands[index]; //can copy
            if constexpr (Observe) if (command_observation) command_observation->Scalar(command_header.argument, word_offset + index, VideoCommon::CmdDiag::Word::Header);
            // No command active - this is the first word of a new one
            switch (command_header.mode) {
            case SubmissionMode::Increasing:
                SetState(command_header);
                dma_state.non_incrementing = false;
                dma_increment_once = false;
                break;
            case SubmissionMode::NonIncreasing:
                SetState(command_header);
                dma_state.non_incrementing = true;
                dma_increment_once = false;
                break;
            case SubmissionMode::Inline:
                dma_state.method = command_header.method;
                dma_state.subchannel = command_header.subchannel;
                dma_state.dma_word_offset = u64(-s64(dma_state.dma_get)); // negate to set address as 0
                CallMethod(command_header.arg_count);
                dma_state.non_incrementing = true;
                dma_increment_once = false;
                break;
            case SubmissionMode::IncreaseOnce:
                SetState(command_header);
                dma_state.non_incrementing = false;
                dma_increment_once = true;
                break;
            default:
                break;
            }
            index++;
        }
        if (puller.HasPendingNativeAcquire() || HasFailedNativeWork()) return index;
    }
    return commands.size();
}

void DmaPusher::SetState(const CommandHeader& command_header) {
    dma_state.method = command_header.method;
    dma_state.subchannel = command_header.subchannel;
    dma_state.method_count = command_header.method_count;
}

bool DmaPusher::WantsSegment() const {
    // current_dma_segment is read by macro parameter collection (Maxwell3D) and inline uploads
    // (KeplerCompute data_upload).
    const auto engine = subchannel_type[dma_state.subchannel];
    return engine == Engines::EngineTypes::KeplerCompute ||
           (engine == Engines::EngineTypes::Maxwell3D && dma_state.method >= MacroRegistersStart);
}

void DmaPusher::CallMethod(u32 argument) {
    if (dma_state.method < non_puller_methods) {
        puller.CallPullerMethod(*this, Engines::Puller::MethodCall{
            dma_state.method,
            argument,
            dma_state.subchannel,
            dma_state.method_count,
        });
    } else {
        auto subchannel = subchannels[dma_state.subchannel];
        if (auto& split = VideoCommon::GpuSplit::Get(); split.Active()) {
            const GPUVAddr segment = dma_state.dma_get + dma_state.dma_word_offset;
            if (split.FrontMacros()) {
                const auto type = subchannel_type[dma_state.subchannel];
                if (type == Engines::EngineTypes::Maxwell3D) {
                    auto* const maxwell3d = static_cast<Engines::Maxwell3D*>(subchannel);
                    if (maxwell3d->FrontRunsMacros()) {
                        maxwell3d->FrontCallMethod(system, split, dma_state.method, argument,
                                                   dma_state.is_last_call);
                        return;
                    }
                } else if (type == Engines::EngineTypes::KeplerCompute) {
                    auto* const compute = static_cast<Engines::KeplerCompute*>(subchannel);
                    if (compute->FrontRunsMacros()) {
                        compute->FrontCallMethod(system, split, dma_state.method, argument,
                                                 dma_state.is_last_call, &segment);
                        return;
                    }
                }
            }
            split.Method(subchannel, dma_state.method, argument, dma_state.is_last_call,
                         WantsSegment() ? &segment : nullptr);
            if (subchannel_type[dma_state.subchannel] == Engines::EngineTypes::Maxwell3D) {
                split.NoteUnnoted3DEntry(); // MD: a 3D engine whose macros do not run on the front is not followed
            } else if (subchannel_type[dma_state.subchannel] == Engines::EngineTypes::MaxwellDMA &&
                       split.AllReleaseNotes()) [[unlikely]] {
                NoteCopyWrites(subchannel, dma_state.method, &argument, 1); // SL-4
            } else if (subchannel_type[dma_state.subchannel] == Engines::EngineTypes::Fermi2D &&
                       split.AllReleaseNotes()) [[unlikely]] {
                NoteFermi2DWrites(subchannel, dma_state.method, &argument, 1);
            } else if (subchannel_type[dma_state.subchannel] == Engines::EngineTypes::KeplerMemory &&
                       split.AllReleaseNotes()) [[unlikely]] {
                NoteKeplerMemoryWrites(subchannel, dma_state.method, &argument, 1);
            }
            return;
        }
        if (!subchannel->execution_mask[dma_state.method]) {
            subchannel->method_sink.emplace_back(dma_state.method, argument);
        } else {
            subchannel->ConsumeSink(system);
            subchannel->current_dma_segment = dma_state.dma_get + dma_state.dma_word_offset;
            subchannel->CallMethod(system, dma_state.method, argument, dma_state.is_last_call);
        }
    }
}

template<bool Observe>
void DmaPusher::CallMultiMethod(const u32* base_start, u32 num_methods) {
    if (dma_state.method < non_puller_methods) {
        if constexpr (Observe) if (command_observation) command_observation->Missing(VideoCommon::CmdDiag::Route::FrontConsumed, num_methods);
        puller.CallMultiMethod(*this, dma_state.method, dma_state.subchannel, base_start, num_methods, dma_state.method_count);
    } else {
        auto subchannel = subchannels[dma_state.subchannel];
        if (auto& split = VideoCommon::GpuSplit::Get(); split.Active()) {
            const GPUVAddr segment = dma_state.dma_get + dma_state.dma_word_offset;
            if (split.FrontMacros()) {
                const auto type = subchannel_type[dma_state.subchannel];
                if (type == Engines::EngineTypes::Maxwell3D) {
                    auto* const maxwell3d = static_cast<Engines::Maxwell3D*>(subchannel);
                    if (maxwell3d->FrontRunsMacros()) {
                        if constexpr (Observe) if (command_observation) command_observation->Missing(VideoCommon::CmdDiag::Route::FrontConsumed, num_methods);
                        maxwell3d->FrontCallMultiMethod(system, split, dma_state.method, base_start,
                                                        num_methods, dma_state.method_count);
                        return;
                    }
                } else if (type == Engines::EngineTypes::KeplerCompute) {
                    auto* const compute = static_cast<Engines::KeplerCompute*>(subchannel);
                    if (compute->FrontRunsMacros()) {
                        if constexpr (Observe) if (command_observation) command_observation->Missing(VideoCommon::CmdDiag::Route::FrontConsumed, num_methods);
                        compute->FrontCallMultiMethod(system, split, dma_state.method, base_start,
                                                      num_methods, dma_state.method_count, &segment);
                        return;
                    }
                }
            }
            if constexpr (Observe) {
                if (command_observation) command_observation->ni_kind = dma_state.method >= MacroRegistersStart ? VideoCommon::CmdDiag::Word::Macro : VideoCommon::CmdDiag::Word::NI;
                split.MultiMethod(subchannel, dma_state.method, base_start, num_methods,
                    dma_state.method_count, WantsSegment() ? &segment : nullptr,
                    command_observation.get(), dma_state.dma_word_offset / 4);
            } else {
                split.MultiMethod(subchannel, dma_state.method, base_start, num_methods,
                    dma_state.method_count, WantsSegment() ? &segment : nullptr);
            }
            if (subchannel_type[dma_state.subchannel] == Engines::EngineTypes::Maxwell3D) {
                split.NoteUnnoted3DEntry(); // MD: see CallMethod
            } else if (subchannel_type[dma_state.subchannel] == Engines::EngineTypes::MaxwellDMA &&
                       split.AllReleaseNotes()) [[unlikely]] {
                NoteCopyWrites(subchannel, dma_state.method, base_start, num_methods); // SL-4
            } else if (subchannel_type[dma_state.subchannel] == Engines::EngineTypes::Fermi2D &&
                       split.AllReleaseNotes()) [[unlikely]] {
                NoteFermi2DWrites(subchannel, dma_state.method, base_start, num_methods);
            } else if (subchannel_type[dma_state.subchannel] == Engines::EngineTypes::KeplerMemory &&
                       split.AllReleaseNotes()) [[unlikely]] {
                NoteKeplerMemoryWrites(subchannel, dma_state.method, base_start, num_methods);
            }
            return;
        }
        if constexpr (Observe) if (command_observation) command_observation->Missing(VideoCommon::CmdDiag::Route::NoSplit, num_methods);
        subchannel->ConsumeSink(system);
        subchannel->current_dma_segment = dma_state.dma_get + dma_state.dma_word_offset;
        subchannel->CallMultiMethod(system, dma_state.method, base_start, num_methods, dma_state.method_count);
    }
}

// SL-4 (front_release_notes=all, docs/critical-path-study.md 8.6): MaxwellDMA::Launch ends every launch with
// ReleaseSemaphore, which writes the semaphore registers' payload (one word, or as 64 bits with a timestamp after it) at
// their address. The front keeps a copy of those registers as it sends them and notes the release at the position
// after the launch's entry: known with the payload copied, unknown with only the address copied, and without the address
// a blind write (ReleaseNotes::NoteBlind). Own port of xDarkWindx/xLichx 1d471c6 dma_pusher.cpp NoteEngineWrites. Not
// bound to the device word (C3-B2): the note keeps its translation's generation, which Decide compares with the
// acquire's.
namespace {

bool NoteGpuRangeToFrontQmd(const MemoryManager& memory_manager, VideoCommon::GpuSplit& split,
                            GPUVAddr dst_gpu, u64 size, bool note_dma = false) {
    if (size == 0) {
        return true;
    }
    if (size > (128ULL << 20)) {
        return false;
    }
    u64 off = 0;
    for (u32 ext = 0; ext < 16 && off < size; ++ext) {
        const GPUVAddr cur = dst_gpu + off;
        const auto dev = memory_manager.GpuToCpuAddress(cur);
        if (!dev) {
            return false;
        }
        const u64 rem = size - off;
        const u64 span = memory_manager.DeviceContiguousSize(cur, rem);
        if (span == 0) {
            return false;
        }
        const u64 chunk = (std::min)(span, rem);
        split.NoteExternalQmdWriteRange(*dev, *dev + chunk);
        if (note_dma) {
            split.NoteDmaWriteRange(*dev, *dev + chunk);
        }
        off += chunk;
    }
    return off >= size;
}

} // namespace

void DmaPusher::NoteCopyWrites(const Engines::EngineInterface* engine, u32 method, const u32* words, u32 count) {
    namespace AA = Engines::AcquireAnswer;
    namespace FRN = Engines::FrontReleaseNotes;
    auto& split = VideoCommon::GpuSplit::Get();
    const u64 stamp = split.Starts();
    // docs/back-thread-split-plan.md 3.38: the counters of the medium "Front release notes" line.
    const bool stats = VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium);
    if (front_dma_dest.engine != engine || front_dma_dest.stamp != stamp) {
        front_dma_dest = {};
        front_dma_dest.engine = engine;
        front_dma_dest.stamp = stamp;
    }
    for (u32 i = 0; i < count; ++i) {
        const u32 w = words[i];
        copy_semaphore.Write(engine, method, w, stamp);
        switch (method) {
        case 0x102:
            front_dma_dest.offset_out_upper = w;
            front_dma_dest.seen_mask |= 1U;
            break;
        case 0x103:
            front_dma_dest.offset_out_lower = w;
            front_dma_dest.seen_mask |= 2U;
            break;
        case 0x105:
            front_dma_dest.pitch_out = static_cast<s32>(w);
            break;
        case 0x106:
            front_dma_dest.line_length_in = w;
            front_dma_dest.seen_mask |= 4U;
            break;
        case 0x107:
            front_dma_dest.line_count = w;
            break;
        case 0x1c2:
            front_dma_dest.remap_dst_raw = w;
            break;
        case 0x1c3:
        case 0x1c4:
        case 0x1c5:
        case 0x1c6:
        case 0x1c7:
        case 0x1c8:
            front_dma_dest.dst_params_words[method - 0x1c3] = w;
            if (method <= 0x1c5) {
                front_dma_dest.seen_mask |= 8U;
            }
            break;
        default:
            break;
        }
        if (method != FRN::CopySemaphoreCopy::LaunchMethod) {
            continue;
        }
        // Track exact destination write range for FrontQmdView so unrelated DMA copies do not invalidate QMD notes.
        const u32 transfer_type = w & 3U;
        if (transfer_type != 0) {
            bool ranged = false;
            if ((front_dma_dest.seen_mask & 7U) == 7U) {
                GPUVAddr dst_gpu =
                    (static_cast<GPUVAddr>(front_dma_dest.offset_out_upper & 0xffU) << 32) |
                    front_dma_dest.offset_out_lower;
                const bool multi_line = ((w >> 9) & 1U) != 0;
                const bool dst_pitch = ((w >> 8) & 1U) != 0;
                const bool remap = ((w >> 10) & 1U) != 0;
                u64 copy_size = 0;
                bool size_known = false;
                if (!multi_line) {
                    const bool is_const_a = remap && ((front_dma_dest.remap_dst_raw & 7U) == 4U);
                    if (is_const_a) {
                        const u32 comp_size = ((front_dma_dest.remap_dst_raw >> 16) & 3U) + 1U;
                        copy_size = static_cast<u64>(front_dma_dest.line_length_in) * comp_size;
                        size_known = true;
                    } else {
                        const auto dst_kind = memory_manager.GetPageKind(dst_gpu);
                        if (dst_kind == PTEKind::PITCH) {
                            copy_size = front_dma_dest.line_length_in;
                            size_known = true;
                        } else if (front_dma_dest.line_length_in != 0) {
                            // 1D swizzled copies only permute bits inside 512-byte blocks (convert_linear_2_blocklinear_addr).
                            const GPUVAddr aligned_begin = dst_gpu & ~GPUVAddr{0x1ffULL};
                            const GPUVAddr aligned_end =
                                (dst_gpu + front_dma_dest.line_length_in + 0x1ffULL) & ~GPUVAddr{0x1ffULL};
                            dst_gpu = aligned_begin;
                            copy_size = aligned_end - aligned_begin;
                            size_known = true;
                        } else {
                            size_known = true;
                        }
                    }
                } else if (dst_pitch && front_dma_dest.line_count != 0 && front_dma_dest.line_length_in != 0 &&
                           front_dma_dest.pitch_out >= 0) {
                    copy_size = u64{front_dma_dest.line_count - 1} *
                                    static_cast<u64>(front_dma_dest.pitch_out) +
                                front_dma_dest.line_length_in;
                    size_known = true;
                } else if (!dst_pitch && (front_dma_dest.seen_mask & 8U) != 0) {
                    DMA::Parameters dst_params{};
                    std::memcpy(&dst_params, front_dma_dest.dst_params_words.data(), sizeof(dst_params));
                    if (dst_params.width != 0 && dst_params.height != 0) {
                        const u32 num_dst = ((front_dma_dest.remap_dst_raw >> 24) & 3U) + 1U;
                        const u32 comp_sz = ((front_dma_dest.remap_dst_raw >> 16) & 3U) + 1U;
                        const u32 base_bpp = remap ? (num_dst * comp_sz) : 1U;
                        const u32 depth = (std::max)(dst_params.depth, 1U);
                        copy_size = Texture::CalculateSize(true, base_bpp, dst_params.width, dst_params.height, depth,
                                                           dst_params.block_size.height, dst_params.block_size.depth);
                        size_known = copy_size != 0;
                    }
                }
                if (size_known) {
                    ranged = NoteGpuRangeToFrontQmd(memory_manager, split, dst_gpu, copy_size, true);
                }
            }
            if (!ranged) {
                split.NoteExternalQmdWriter(0, 1);
                split.NoteDmaUnrangedWrite();
            }
        }
        const FRN::CopyRelease release = FRN::ClassifyCopyLaunch(w);
        if (!release.writes) {
            continue;
        }
        const auto copied = copy_semaphore.At(engine, stamp);
        if (!copied.address_known) {
            split.NoteBlindRelease();
            split.NoteExternalQmdWriter(0, 2);
            split.NoteDmaUnrangedWrite();
            if (stats) {
                FRN::Count(FRN::SessionCounters().copy_blind);
            }
            continue;
        }
        // The generation before the table (map_generation.h reader protocol), as the puller's notes.
        const AA::Translation translation{memory_manager.GetID(), memory_manager.CommandMapGeneration()};
        const auto device = memory_manager.GpuToCpuAddress(copied.address);
        if (!device) {
            split.NoteDmaUnrangedWrite();
            continue; // An acquire there does not translate either: it drains
        }
        split.NoteExternalQmdWriteRange(*device, *device + release.bytes);
        split.NoteDmaWriteRange(*device, *device + release.bytes);
        if (copied.payload_known) {
            split.NoteRelease(*device, copied.payload, release.bytes, translation, AA::Producer::Dma);
            if (stats) {
                FRN::Count(FRN::SessionCounters().copy_known);
            }
        } else {
            split.NoteUnknownRelease(*device, release.bytes, translation, AA::Producer::Dma);
            if (stats) {
                FRN::Count(FRN::SessionCounters().copy_unknown);
            }
        }
    }
}

void DmaPusher::NoteFermi2DWrites(const Engines::EngineInterface* engine, u32 method, const u32* words, u32 count) {
    auto& split = VideoCommon::GpuSplit::Get();
    const u64 stamp = split.Starts();
    if (front_fermi2d_dest.engine != engine || front_fermi2d_dest.stamp != stamp) {
        front_fermi2d_dest = {};
        front_fermi2d_dest.engine = engine;
        front_fermi2d_dest.stamp = stamp;
    }
    constexpr u32 dst_base = FERMI2D_REG_INDEX(dst);
    constexpr u32 trigger_method = FERMI2D_REG_INDEX(pixels_from_memory.src_y0) + 1;
    for (u32 i = 0; i < count; ++i) {
        if (method >= dst_base && method < dst_base + 10U) {
            const u32 idx = method - dst_base;
            front_fermi2d_dest.dst_words[idx] = words[i];
            front_fermi2d_dest.seen_mask |= static_cast<u16>(1U << idx);
            continue;
        }
        if (method != trigger_method) {
            continue;
        }
        bool ranged = false;
        // Require destination address words (8..9) and height (7); other surface registers retain defaults/prior values.
        if ((front_fermi2d_dest.seen_mask & 0x380U) == 0x380U) {
            Engines::Fermi2D::Surface dst{};
            std::memcpy(&dst, front_fermi2d_dest.dst_words.data(), sizeof(dst));
            const GPUVAddr dst_gpu = dst.Address();
            u64 surface_size = 0;
            if (dst.linear == Engines::Fermi2D::MemoryLayout::Pitch) {
                surface_size = u64{dst.pitch} * dst.height;
            } else {
                const auto pixel_format = VideoCore::Surface::PixelFormatFromRenderTargetFormat(dst.format);
                const u32 bpp = VideoCore::Surface::BytesPerBlock(pixel_format);
                if (bpp != 0 && dst.width != 0 && dst.height != 0) {
                    const u32 depth = (std::max)(dst.depth, 1U);
                    surface_size = Texture::CalculateSize(true, bpp, dst.width, dst.height, depth,
                                                          dst.block_height, dst.block_depth);
                }
            }
            if (surface_size != 0) {
                ranged = NoteGpuRangeToFrontQmd(memory_manager, split, dst_gpu, surface_size);
            }
        }
        if (!ranged) {
            split.NoteExternalQmdWriter(0, 3);
        }
    }
}

void DmaPusher::NoteKeplerMemoryWrites(const Engines::EngineInterface* engine, u32 method, const u32* words,
                                       u32 count) {
    auto& split = VideoCommon::GpuSplit::Get();
    const u64 stamp = split.Starts();
    if (front_kepler_mem.engine != engine || front_kepler_mem.stamp != stamp) {
        front_kepler_mem = {};
        front_kepler_mem.engine = engine;
        front_kepler_mem.stamp = stamp;
    }
    constexpr u32 upload_base = KEPLERMEMORY_REG_INDEX(upload);
    constexpr u32 exec_method = KEPLERMEMORY_REG_INDEX(exec);
    constexpr u32 data_method = KEPLERMEMORY_REG_INDEX(data);
    for (u32 i = 0; i < count; ++i) {
        if (method >= upload_base && method < upload_base + 12U) {
            const u32 idx = method - upload_base;
            front_kepler_mem.upload_words[idx] = words[i];
            front_kepler_mem.seen_mask |= static_cast<u16>(1U << idx);
            continue;
        }
        if (method == exec_method) {
            front_kepler_mem.exec_word = words[i];
            front_kepler_mem.seen_mask |= static_cast<u16>(1U << 12);
            continue;
        }
        if (method != data_method) {
            continue;
        }
        bool ranged = false;
        // Require upload address words (2..3) and exec (bit 12).
        if ((front_kepler_mem.seen_mask & 0x100CU) == 0x100CU) {
            Engines::Upload::Registers upload{};
            std::memcpy(&upload, front_kepler_mem.upload_words.data(), sizeof(upload));
            const GPUVAddr dst_gpu = upload.dest.Address();
            const bool linear = (front_kepler_mem.exec_word & 1U) != 0;
            u64 size = 0;
            if (linear && upload.line_count != 0 && upload.line_length_in != 0) {
                size = u64{upload.line_count - 1} * upload.dest.pitch + upload.line_length_in;
            } else if (!linear && upload.dest.width != 0 && upload.dest.height != 0) {
                const u32 depth = (std::max)(upload.dest.depth, 1U);
                size = Texture::CalculateSize(true, 1U, upload.dest.width, upload.dest.height, depth,
                                              upload.dest.BlockHeight(), upload.dest.BlockDepth());
            }
            if (size != 0) {
                ranged = NoteGpuRangeToFrontQmd(memory_manager, split, dst_gpu, size);
            }
        }
        if (!ranged) {
            split.NoteExternalQmdWriter(0, 8);
        }
        break; // All data words in a multi-method target the same upload range.
    }
}

void DmaPusher::BindRasterizer(VideoCore::RasterizerInterface* rasterizer_) {
    rasterizer = rasterizer_;
    const bool has_consumer = rasterizer != nullptr && rasterizer->SupportsGpuWrittenLists();
    lists_cut = VideoCommon::GpuWrittenList::ConsumerOn(GpuWrittenListsCut(), has_consumer);
    // SL-5: indirect is cut with the carried kinds on top; without the consumer it is off like cut (said below).
    // Without the renderer's slots every entry falls back (counted, "no slot"), said once here.
    lists_indirect = lists_cut && GpuWrittenListsIndirect();
    indirect_verify = lists_indirect && GpuListReadsPolicy() == Core::Policy::GpuListReads::Verify;
    if (lists_indirect && rasterizer->ListSlots() == nullptr) {
        static Common::LogBudget budget{1};
        if (const auto note = budget.Next(); note.total == 1) {
            LOG_WARNING(HW_GPU, "[ListIndirect] gpu_written_lists=indirect requested, the renderer has no list slots: "
                                "every entry is read as cut (docs/critical-path-study.md 8.6, SL-5)");
        }
    }
    // docs/gpu-produced-data-plan.md 15.59: the snapshot holds while the CPU-overwrite generation does not move, and
    // only OnCPUWrite moves it before the held write is applied. held_write_answer=lock collects a write on the page a
    // core last had held without asking (core/memory.cpp), list page or not, so the generation would see it only when
    // the back applies it: with lock, every entry is read as entry, said once.
    const Core::Policy::GpuListReads reads = GpuListReadsPolicy();
    list_reads = reads == Core::Policy::GpuListReads::Verify ? ListReads::Verify
                 : reads == Core::Policy::GpuListReads::Auto ? ListReads::Auto
                                                             : ListReads::Entry;
    if (list_reads != ListReads::Entry && !HeldWriteAnswerMirror()) {
        list_reads = ListReads::Entry;
        static Common::LogBudget budget{1};
        if (const auto note = lists_cut ? budget.Next() : Common::LogBudget::Note{}; note.total == 1) {
            LOG_WARNING(HW_GPU, "[GpuListReads] gpu_list_reads={} requested with held_write_answer=lock: entry (a CPU "
                                "write the lock path does not ask about would not move the snapshot's generation; "
                                "docs/gpu-produced-data-plan.md 15.59)",
                        reads == Core::Policy::GpuListReads::Verify ? "verify" : "auto");
        }
    }
    if (GpuWrittenListsCut() && !has_consumer) {
        // 15.25 item 7 (CL-B7): the [Policy] line says cut; this says what runs. Once per session.
        static Common::LogBudget budget{1};
        if (const auto note = budget.Next(); note.total == 1) {
            LOG_WARNING(HW_GPU, "[GpuWrittenLists] gpu_written_lists={} requested, the renderer has no consumer: off "
                                "(no cut wait, no registry; docs/gpu-produced-data-plan.md 15.25)",
                        GpuWrittenListsIndirect() ? "indirect" : "cut");
        }
    }
}

} // namespace Tegra
