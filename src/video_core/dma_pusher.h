// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <condition_variable>
#include <span>
#include <vector>
#include <boost/container/small_vector.hpp>
#include <queue>

#include "common/bit_field.h"
#include "common/common_types.h"
#include "common/scratch_buffer.h"
#include "video_core/engines/engine_interface.h"
#include "video_core/engines/front_release_notes.h"
#include "video_core/engines/puller.h"
#include "video_core/gpu_written_list.h"
#include "video_core/gpu_written_list_indirect.h"
#include "video_core/list_diag/cmd.h"

namespace Core {
class System;
}

namespace Tegra {

namespace Control {
struct ChannelState;
}

class GPU;
class MemoryManager;

enum class SubmissionMode : u32 {
    IncreasingOld = 0,
    Increasing = 1,
    NonIncreasingOld = 2,
    NonIncreasing = 3,
    Inline = 4,
    IncreaseOnce = 5
};

// Note that, traditionally, methods are treated as 4-byte addressable locations, and hence
// their numbers are written down multiplied by 4 in Docs. Here we are not multiply by 4.
// So the values you see in docs might be multiplied by 4.
// Register documentation:
// https://github.com/NVIDIA/open-gpu-doc/blob/ab27fc22db5de0d02a4cabe08e555663b62db4d4/classes/host/cla26f.h
//
// Register Description (approx):
// https://github.com/NVIDIA/open-gpu-doc/blob/ab27fc22db5de0d02a4cabe08e555663b62db4d4/manuals/volta/gv100/dev_pbdma.ref.txt
enum class BufferMethods : u32 {
    BindObject = 0x0,
    Illegal = 0x1,
    Nop = 0x2,
    SemaphoreAddressHigh = 0x4,
    SemaphoreAddressLow = 0x5,
    SemaphoreSequencePayload = 0x6,
    SemaphoreOperation = 0x7,
    NonStallInterrupt = 0x8,
    WrcacheFlush = 0x9,
    MemOpA = 0xA,
    MemOpB = 0xB,
    MemOpC = 0xC,
    MemOpD = 0xD,
    RefCnt = 0x14,
    SemaphoreAcquire = 0x1A,
    SemaphoreRelease = 0x1B,
    SyncpointPayload = 0x1C,
    SyncpointOperation = 0x1D,
    WaitForIdle = 0x1E,
    CRCCheck = 0x1F,
    Yield = 0x20,
    NonPullerMethods = 0x40,
};

struct CommandListHeader {
    union {
        u64 raw;
        BitField<0, 40, GPUVAddr> addr;
        BitField<40, 1, u64> allow_flush;
        BitField<41, 1, u64> is_push_buffer;
        BitField<42, 21, u64> size;
        BitField<63, 1, u64> sync;
    };
};
static_assert(sizeof(CommandListHeader) == sizeof(u64), "CommandListHeader is incorrect size");

union CommandHeader {
    u32 argument;
    BitField<0, 13, u32> method;
    BitField<0, 24, u32> method_count_;
    BitField<13, 3, u32> subchannel;
    BitField<16, 13, u32> arg_count;
    BitField<16, 13, u32> method_count;
    BitField<29, 3, SubmissionMode> mode;
};
static_assert(std::is_standard_layout_v<CommandHeader>, "CommandHeader is not standard layout");
static_assert(sizeof(CommandHeader) == sizeof(u32), "CommandHeader has incorrect size!");

inline CommandHeader BuildCommandHeader(BufferMethods method, u32 arg_count, SubmissionMode mode) {
    CommandHeader result{};
    result.method.Assign(static_cast<u32>(method));
    result.arg_count.Assign(arg_count);
    result.mode.Assign(mode);
    return result;
}

struct CommandList final {
    CommandList() = default;
    explicit CommandList(std::size_t size) : command_lists(size) {}
    CommandList(std::size_t size, boost::container::default_init_t)
        : command_lists(size, boost::container::default_init) {}
    explicit CommandList(boost::container::small_vector<CommandHeader, 512>&& prefetch_command_list_)
        : prefetch_command_list{std::move(prefetch_command_list_)} {}

    boost::container::small_vector<CommandListHeader, 512> command_lists;
    boost::container::small_vector<CommandHeader, 512> prefetch_command_list;
    /// The entries' words when they were submitted (native ABI), entry i at submitted_offsets[i]:
    /// executed instead of the memory, which the game may already be refilling for a later frame.
    u64 diagnostic_submission{};
    std::vector<u64> submitted_generations;
    std::vector<CommandHeader> submitted_words;
    std::vector<u32> submitted_offsets;
};

/// @brief The DmaPusher class implements DMA submission to FIFOs, providing an area of memory that the
/// emulated app fills with commands and tells PFIFO to process. The pushbuffers are then assembled
/// into a "command stream" consisting of 32-bit words that make up "commands".
/// See https://envytools.readthedocs.io/en/latest/hw/fifo/dma-pusher.html#fifo-dma-pusher for
/// details on this implementation.
class DmaPusher final {
    friend struct CommandListDiagnosticHarness;
public:
    explicit DmaPusher(Core::System& system_, MemoryManager& memory_manager_, Control::ChannelState& channel_state_);
    ~DmaPusher();

    void Push(CommandList&& entries) {
        dma_pushbuffer.push(std::move(entries));
    }

    void DispatchCalls();
    [[nodiscard]] bool HasPendingNativeAcquire() const { return puller.HasPendingNativeAcquire(); }
    /// `idle`: the guest queue was empty on this turn of the front loop (docs/speed-round.md V1.2).
    [[nodiscard]] bool CanResumeNativeAcquire(bool idle) {
        return !HasFailedNativeWork() && puller.CanResumeNativeAcquire(*this, idle);
    }

    void BindSubchannel(Engines::EngineInterface* engine, u32 subchannel_id, Engines::EngineTypes engine_type) {
        subchannels[subchannel_id] = engine;
        subchannel_type[subchannel_id] = engine_type;
        subchannel_dirty_maybe[subchannel_id] = true;
        NoteBoundEngine(engine, engine_type);
    }

    void BindRasterizer(VideoCore::RasterizerInterface* rasterizer);

private:
    /// docs/speed-round.md V10.3 items 5 and 6, statistics only: the engine's class for the back's ring by engine.
    static void NoteBoundEngine(const Engines::EngineInterface* engine, Engines::EngineTypes engine_type);
    static constexpr u32 non_puller_methods = 0x40;
    static constexpr u32 max_subchannels = 8;
    bool HasFailedNativeWork() const;
    bool Step();
    /// docs/gpu-produced-data-plan.md 15.13 step 3 with 15.25 item 3: the GPU-written and reach bits of the entry.
    [[nodiscard]] VideoCommon::GpuWrittenList::EntryPages ClassifyGpuWrittenEntry(GPUVAddr address, u64 bytes) const;
    /// 15.25 item 3: an entry with no GPU-written page and a page a written binding reaches past its mark.
    void NoteReachedEntry(GPUVAddr address, u64 device_page) const;
    /// Where the next words fall: not inside a method's data (Command), inside the data of a 3D macro or of a compute
    /// inline (non-incrementing) on a bound subchannel (the payloads whose dirty state the engine keeps, and the
    /// candidates of the Fritchii filter, docs/gpu-produced-data-plan.md 15.13 step 9), or inside other method data.
    enum class EntryStart : u8 { Command, MacroData, InlineData, OtherData };
    [[nodiscard]] EntryStart ClassifyEntryStart() const;
    /// 15.13 step 5: drains the back, reads the entry from the buffer cache (rasterizer) and processes it. False: the
    /// backend does not do it; nothing was processed.
    bool ProcessGpuWrittenEntry(const CommandList& command_list, const CommandListHeader& header);
    /// docs/gpu-produced-data-plan.md 15.59: whether a composition from the snapshot read only inside its ranges;
    /// otherwise counted, logged and the snapshot dropped.
    bool NoteSnapshotComposition(const VideoCommon::GpuWrittenList::ListSnapshot::Composed& from, GPUVAddr address);
    /// 15.65 (LW-1c): after the decider answered an entry: adds its counters and gauges to the statistics and logs a
    /// change of regime (buying at the first entry <-> renting).
    void NoteAutoDecision();
    /// 15.59, gpu_list_reads=verify: counts and logs an entry whose bytes from the snapshot differ from the drained ones.
    void CompareVerifiedEntry(std::span<const u8> from_snapshot, std::span<const u8> drained, GPUVAddr address,
                              bool earlier_snapshot) const;
    /// docs/critical-path-study.md 8.6, SL-5 (gpu_written_lists=indirect): what the entry about to be read is, as the
    /// kinds of video_core/gpu_written_list_indirect.h see it (dma_state and the bound engine).
    [[nodiscard]] VideoCommon::ListIndirect::Classified ClassifyIndirectEntry(u32 size) const;
    /// SL-5, before the cut wait: whether the entry is of a carried kind and its pages are known GPU-written already.
    [[nodiscard]] bool IndirectSkipsCut(u32 size) const;
    /// SL-5: carries a GPU-written entry of the draw kind: the 3D call takes a slot's placeholders (in command_headers,
    /// which the caller processes) and the back copies the words into the slot, and builds its draw command, at the
    /// entry's place. FallBack::Count when carried; otherwise why not, and nothing was kept or sent.
    [[nodiscard]] VideoCommon::ListIndirect::FallBack CarryDrawEntry(const CommandList& command_list,
                                                                     const CommandListHeader& header);
    /// SL-5: carries a GPU-written entry of the compute kind: the call takes a slot's placeholders (in command_headers,
    /// which the caller processes) and the back copies the words into the slot at the entry's place.
    /// FallBack::Count when carried; otherwise why not, and nothing was kept or sent.
    [[nodiscard]] VideoCommon::ListIndirect::FallBack CarryComputeEntry(const CommandList& command_list,
                                                                        const CommandListHeader& header);
    /// SL-5, gpu_list_reads=verify: the carried entry's words as cut reads them against its slot's (drains and waits).
    void VerifyCarriedEntry(const CommandList& command_list, const CommandListHeader& header, u32 slot);
    /// SL-5: a GPU-written entry of a kind, or one that fell back to cut (statistics on only).
    static void NoteIndirectCandidate(VideoCommon::ListIndirect::Kind kind);
    static void NoteIndirectFallBack(VideoCommon::ListIndirect::FallBack reason);
    /// The statistics of a positive entry (15.13 step 8, 15.48, 15.51); drain_end 0: no drain (15.59).
    void NoteGpuWrittenEntry(u64 read_start, const VideoCommon::GpuWrittenList::Composed& composed, bool has_copy,
                             u64 drain_end, bool drain_waited, u64 downloaded_bytes, const CommandList& command_list);
    size_t ProcessCommands(std::span<const CommandHeader> commands, size_t word_offset = 0);
    template <bool Observe> size_t ProcessCommandsImpl(std::span<const CommandHeader> commands, size_t word_offset);
    std::unique_ptr<VideoCommon::CmdDiag::Observation> command_observation;
    u64 command_submission{};

    size_t command_resume_offset{};

    void SetState(const CommandHeader& command_header);

    void CallMethod(u32 argument);
    template<bool Observe> void CallMultiMethod(const u32* base_start, u32 num_methods);
    [[nodiscard]] bool WantsSegment() const;
    /// SL-4 (front_release_notes=all): `count` words of `method` were just sent to the copy engine `engine`: its
    /// semaphore and destination registers are copied, and a launch notes both semaphore release and QMD write range.
    void NoteCopyWrites(const Engines::EngineInterface* engine, u32 method, const u32* words, u32 count);
    /// Tracks Fermi2D destination surface registers on Front and notes the destination write range at blit trigger.
    void NoteFermi2DWrites(const Engines::EngineInterface* engine, u32 method, const u32* words, u32 count);
    /// Tracks KeplerMemory (P2MF) inline upload registers on Front and notes destination write range at data words.
    void NoteKeplerMemoryWrites(const Engines::EngineInterface* engine, u32 method, const u32* words, u32 count);
    Engines::FrontReleaseNotes::CopySemaphoreCopy copy_semaphore; ///< Front only (NoteCopyWrites)
    struct FrontDmaDestState {
        const Engines::EngineInterface* engine{};
        u64 stamp{};
        u32 offset_out_upper{};
        u32 offset_out_lower{};
        s32 pitch_out{};
        u32 line_length_in{};
        u32 line_count{};
        u32 remap_dst_raw{};
        std::array<u32, 6> dst_params_words{};
        u8 seen_mask{}; ///< bit 0: upper, bit 1: lower, bit 2: line_length_in, bit 3: dst_params block/w/h
    } front_dma_dest{};
    struct FrontFermi2DDestState {
        const Engines::EngineInterface* engine{};
        u64 stamp{};
        std::array<u32, 10> dst_words{};
        u16 seen_mask{}; ///< bits 0..9 for dst surface words
    } front_fermi2d_dest{};
    struct FrontKeplerMemState {
        const Engines::EngineInterface* engine{};
        u64 stamp{};
        std::array<u32, 12> upload_words{};
        u32 exec_word{};
        u16 seen_mask{};
    } front_kepler_mem{};

public:
    Common::ScratchBuffer<CommandHeader> command_headers; ///< Buffer for list of commands fetched at once

    std::queue<CommandList> dma_pushbuffer; ///< Queue of command lists to be processed
    std::size_t dma_pushbuffer_subindex{};  ///< Index within a command list within the pushbuffer

    struct DmaState {
        u32 method;            ///< Current method
        u32 subchannel;        ///< Current subchannel
        u32 method_count;      ///< Current method count
        u32 length_pending;    ///< Large NI command length pending
        GPUVAddr dma_get;      ///< Currently read segment
        u64 dma_word_offset;   ///< Current word offset from address
        bool non_incrementing; ///< Current command's NI flag
        bool is_last_call;
    };

    Core::System& system;
    MemoryManager& memory_manager;
    Control::ChannelState& channel_state;

    DmaState dma_state{};
    std::array<Engines::EngineInterface*, max_subchannels> subchannels{};
    std::array<Engines::EngineTypes, max_subchannels> subchannel_type;
    /// Front-side shadow of whether subchannels[i]->current_dirty may still be true on the back thread.
    std::array<bool, max_subchannels> subchannel_dirty_maybe{true, true, true, true, true, true, true, true};

    Engines::Puller puller;
    std::mutex sync_mutex;
    std::condition_variable sync_cv;

    VideoCore::RasterizerInterface* rasterizer = nullptr;
    /// gpu_written_lists=cut with a renderer that has the consumer (15.25 item 7, CL-B7); set by BindRasterizer.
    bool lists_cut = false;
    /// docs/critical-path-study.md 8.6, SL-5: gpu_written_lists=indirect over an effective cut; set by BindRasterizer.
    bool lists_indirect = false;
    /// SL-5 with gpu_list_reads=verify: every carried entry is also read as cut and compared (VerifyCarriedEntry).
    bool indirect_verify = false;
    /// SL-5: the current entry skipped the cut wait (IndirectSkipsCut); front only, cleared once the entry is decided.
    bool indirect_cut_skipped = false;
    /// gpu_list_reads (docs/gpu-produced-data-plan.md 15.59), effective; set by BindRasterizer.
    enum class ListReads : u8 { Entry, Verify, Auto };
    ListReads list_reads = ListReads::Entry;
    /// 15.65 (LW-1c), gpu_list_reads=auto: the pure rent-or-buy decider, the counters already added to the statistics
    /// and the regime changes already logged. Front only.
    VideoCommon::GpuWrittenList::ListReadDecider list_read_decider;
    VideoCommon::GpuWrittenList::ListReadDecider::Counters list_read_reported;
    u64 list_read_regimes_logged{};
    /// 15.59: the front's snapshot of the list pages at one cut, and the scratch of gpu_list_reads=verify. Front only.
    VideoCommon::GpuWrittenList::ListSnapshot list_snapshot;
    std::vector<u8> list_verify_scratch;

    const bool ib_enable : 1 = true; ///< IB mode enabled
    bool dma_increment_once : 1 = false;
    bool signal_sync : 1 = false;
    bool synced : 1 = false;
};

} // namespace Tegra
