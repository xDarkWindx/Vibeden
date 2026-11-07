// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// The upload reordering flow (docs/t4-coherence-fix-plan.md, 10.5.7 and 10.5.13), taken out of the Vulkan and BufferCache code so
// that the harness (tools/upload-reorder-harness) runs THE decisions and THE command recipes, not a copy of them.
// Every function is the code that sits at the call site, with the Vulkan calls behind small callbacks (a "sink"); the extraction
// itself changed nothing, T4.3 (M1 and M2, docs/t4-coherence-fix-plan.md 11.5) adds the marks and the begin barrier here. The production sinks forward to vk::CommandBuffer; the test sinks record the operations.
//
// What lives here:
//   - MarkUsage, ResetFreeBuffers                      the tracker, its tick, the reset by IsFree        (BufferCache runtime)
//   - CanReorderUpload, UsesUploadCmdbuf               the permission and the choice of path             (BufferCacheRuntime)
//   - RecordCopyPath, EmitInOrderCopy                  the reordered branch and A -> copy -> B, B and A only when `barrier`
//                                                                                                        (BufferCacheRuntime::CopyBuffer)
//   - UploadBeginGate, EmitReorderedCopy               T4.3 M2: the begin barrier of an upload command buffer, once, by the worker
//   - EmitSubmissionEnd, SubmitOrder                   the barrier before End and the order [upload, main] (Scheduler, MasterSemaphore)
//   - RunMappedUpload, RunInlineMemory                 the sequences of MappedUploadMemory and InlineMemoryImplementation
//   - the barrier descriptors                          the masks of those barriers, with Vulkan's numeric values; the Vulkan side
//                                                      static_asserts them against VK_*, so a drift is a compile error
//
// What stays where it was (read only by the harness): the handle checks, the statistics, the diagnostic hook, the Vulkan calls,
// RequestOutsideRenderPassOperationContext's own work, the capture of the lambdas, the staging pool's choice of source.

#include <array>
#include <cstring>
#include <span>

#include "common/common_types.h"

namespace VideoCommon::UploadFlow {

// ---- The masks the Vulkan side records, with Vulkan's numeric values (static_assert'ed against VK_* in vk_buffer_cache.cpp and
// vk_scheduler.cpp). The detector of the harness reads these through the sinks; it does not own another copy.
namespace Stage {
inline constexpr u32 VertexInput = 0x00000004;
inline constexpr u32 VertexShader = 0x00000008;
inline constexpr u32 FragmentShader = 0x00000080;
inline constexpr u32 ColorAttachmentOutput = 0x00000400;
inline constexpr u32 ComputeShader = 0x00000800;
inline constexpr u32 Transfer = 0x00001000;
inline constexpr u32 AllGraphics = 0x00008000;
inline constexpr u32 AllCommands = 0x00010000;
/// vk::PIPELINE_STAGE_GRAPHICS_COMPUTE
inline constexpr u32 GraphicsCompute = AllGraphics | ComputeShader;
/// vk::PIPELINE_STAGE_GRAPHICS_COMPUTE_TRANSFER
inline constexpr u32 GraphicsComputeTransfer = GraphicsCompute | Transfer;
} // namespace Stage

namespace Access {
inline constexpr u32 TransferRead = 0x00000800;
inline constexpr u32 TransferWrite = 0x00001000;
inline constexpr u32 MemoryRead = 0x00008000;
inline constexpr u32 MemoryWrite = 0x00010000;
} // namespace Access

struct BarrierDesc {
    u32 src_stage;
    u32 src_access;
    u32 dst_stage;
    u32 dst_access;
};

/// Before an in-order copy (READ_BARRIER in CopyBuffer): earlier work, including transfers, before this transfer.
inline constexpr BarrierDesc kBarrierA{Stage::GraphicsComputeTransfer, Access::MemoryWrite, Stage::Transfer,
                                       Access::TransferRead | Access::TransferWrite};
/// After an in-order copy (WRITE_BARRIER in CopyBuffer): the destination stages exclude TRANSFER (docs 10.5.4).
inline constexpr BarrierDesc kBarrierB{Stage::Transfer, Access::TransferWrite, Stage::GraphicsCompute,
                                       Access::MemoryRead | Access::MemoryWrite};
/// At the end of the upload command buffer, before its End (Scheduler::SubmitExecution).
inline constexpr BarrierDesc kBarrierUploadEnd{Stage::Transfer, Access::TransferWrite, Stage::AllCommands,
                                               Access::MemoryRead | Access::MemoryWrite};

/// T4.3 M2 (docs/t4-coherence-fix-plan.md, 11.5.3 and 11.5.11): at the start of the upload command buffer, before the first reordered
/// copy of that command buffer. Earlier TRANSFER writes of the queue (any submission, any command buffer) before this copy's transfer
/// read/write. The source is TRANSFER only: a source with every stage would make the upload wait for the draws of the previous frame.
inline constexpr BarrierDesc kBarrierUploadBegin{Stage::Transfer, Access::TransferWrite, Stage::Transfer,
                                                 Access::TransferRead | Access::TransferWrite};

// ---- Tracker and tick

/// Buffer::MarkUsage: the tracker, and the tick of the submission that is still open. A range of size zero marks nothing but
/// still refreshes the tick (the wrapper always did).
template <class Tracker>
void MarkUsage(Tracker& tracker, u64& last_usage_tick, u64 current_tick, u64 offset, u64 size) noexcept {
    tracker.Track(offset, size);
    last_usage_tick = current_tick;
}

/// BufferCacheRuntime::TickFrame: a buffer whose last use the GPU has finished starts over.
template <class It, class IsFree>
void ResetFreeBuffers(It first, It last, IsFree&& is_free) noexcept {
    for (It it = first; it != last; it++) {
        if (is_free(it->LastUsageTick())) {
            it->ResetUsageTracking();
        }
    }
}

// ---- Permission and path

/// BufferCacheRuntime::CanReorderUpload. `buffer.IsRegionUsed(offset, size)` is the tracker's IsUsed.
template <class Buffer, class Copies>
[[nodiscard]] bool CanReorderUpload(bool disable_buffer_reorder, const Buffer& buffer, const Copies& copies) {
    if (disable_buffer_reorder) {
        return false;
    }
    for (const auto& copy : copies) {
        if (buffer.IsRegionUsed(copy.dst_offset, copy.size)) {
            return false;
        }
    }
    return true;
}

/// The copy goes to the upload command buffer only when its source is the stream buffer AND the permission says so.
[[nodiscard]] constexpr bool UsesUploadCmdbuf(bool source_is_stream, bool can_reorder_upload) noexcept {
    return source_is_stream && can_reorder_upload;
}

// ---- Command recipes

/// In order: A -> copy -> B, where A and B are recorded only when `barrier`. The sink has BarrierA(), Copy(), BarrierB().
template <class Sink>
void EmitInOrderCopy(Sink& sink, bool barrier) {
    if (barrier) {
        sink.BarrierA();
    }
    sink.Copy();
    if (barrier) {
        sink.BarrierB();
    }
}

/// T4.3 M2: the gate of the begin barrier of one upload command buffer. It is owned by the thread that EXECUTES the commands (the
/// scheduler's worker), the same one that allocates the command buffers: Claim() is true for the first reordered copy executed on the
/// current upload command buffer and false for the rest; Rearm() is called ONLY when a new upload command buffer is allocated
/// (Scheduler::AllocateWorkerCommandBuffer), never per chunk, per dispatch, per submission on the producer side or per frame. There is
/// no lock and no atomic on purpose: one owner. A copy that never reaches the worker does not claim.
class UploadBeginGate {
public:
    [[nodiscard]] bool Claim() noexcept {
        if (claimed) {
            return false;
        }
        claimed = true;
        return true;
    }
    void Rearm() noexcept {
        claimed = false;
    }

private:
    bool claimed = false;
};

/// The reordered copy as the worker records it into the upload command buffer: the begin barrier when this is the first reordered copy of
/// that command buffer, then the copy. The sink has ClaimUploadBegin() (the gate of the scheduler), UploadBeginBarrier(), Copy().
template <class Sink>
void EmitReorderedCopy(Sink& sink) {
    if (sink.ClaimUploadBegin()) {
        sink.UploadBeginBarrier();
    }
    sink.Copy();
}

/// The two branches of CopyBuffer after the handle checks and the statistics. The recorder has
///   RecordReordered()       records the copy for the UPLOAD command buffer, as a command the worker runs with EmitReorderedCopy
///                           (the begin barrier of M2 is decided there, on the worker, not here)
///   RequestOutsideRenderPass()
///   RecordInOrder(barrier)  records, for the main command buffer, EmitInOrderCopy
/// The outside-render-pass request stays on the in-order branch only.
template <class Recorder>
void RecordCopyPath(Recorder& rec, bool source_is_stream, bool can_reorder_upload, bool barrier) {
    if (UsesUploadCmdbuf(source_is_stream, can_reorder_upload)) {
        rec.RecordReordered();
        return;
    }
    rec.RequestOutsideRenderPass();
    rec.RecordInOrder(barrier);
}

/// What the submission records into its two command buffers before handing them over: the barrier at the end of the upload
/// command buffer, then End of both (upload first, then main). The sink has UploadEndBarrier(), EndUpload(), EndMain().
template <class Sink>
void EmitSubmissionEnd(Sink& sink) {
    sink.UploadEndBarrier();
    sink.EndUpload();
    sink.EndMain();
}

/// The order of the command buffers handed to the queue: the upload one runs first.
template <class T>
[[nodiscard]] constexpr std::array<T, 2> SubmitOrder(const T& upload, const T& main) {
    return {upload, main};
}

// ---- Sequences of BufferCache

/// T4.3 M1: one MarkUsage per copy, on the destination range, for every copy of the batch. Called after the permission and the record.
template <class Env, class Buffer, class Copies>
void MarkWrittenCopies(Env& env, Buffer& buffer, const Copies& copies) {
    for (const auto& copy : copies) {
        env.MarkWritten(buffer, copy.dst_offset, copy.size);
    }
}

/// MappedUploadMemory after `if constexpr (USE_MEMORY_MAPS)`. Env:
///   UploadStaging(total)            -> staging with .buffer, .offset, .mapped_span
///   ReadGuest(buffer, copy, dst)    reads the guest bytes of the copy into the staging pointer
///   CanReorder(buffer, copies)      -> bool (the runtime's permission)
///   NotePermission(can_reorder, total)   (statistics, inside its own Enabled check)
///   RecordCopy(buffer, staging, copies, barrier, can_reorder)   (runtime.CopyBuffer)
///   MarkWritten(buffer, dst_offset, size)   (T4.3 M1: buffer.MarkUsage of the DESTINATION of one copy)
///
/// T4.3 M1 (docs/t4-coherence-fix-plan.md, 11.5.2 and 11.5.11): every copy of the upload marks its destination, in order or reordered,
/// AFTER the permission was computed (marking before would block the upload with its own mark) and AFTER the copies were recorded. The
/// tick is the one of the open submission, the one the copy was recorded into. The staging offsets are never marked.
template <class Env, class Buffer, class Copy>
void RunMappedUpload(Env& env, Buffer& buffer, u64 total_size_bytes, std::span<Copy> copies) {
    auto upload_staging = env.UploadStaging(total_size_bytes);
    const std::span<u8> staging_pointer = upload_staging.mapped_span;
    for (Copy& copy : copies) {
        u8* const src_pointer = staging_pointer.data() + copy.src_offset;
        env.ReadGuest(buffer, copy, src_pointer);
        // Apply the staging offset
        copy.src_offset += upload_staging.offset;
    }
    const bool can_reorder = env.CanReorder(buffer, copies);
    env.NotePermission(can_reorder, total_size_bytes);
    env.RecordCopy(buffer, upload_staging, copies, true, can_reorder);
    MarkWrittenCopies(env, buffer, copies);
}

/// InlineMemoryImplementation. Env, besides the members above:
///   kUploadsUseMemoryMaps, using Copy = BufferCopy
///   BlkcmpFirst(addr, size, bytes)  the diagnostic capture, FIRST (it checks its own flag)
///   ClearDownload(addr, size), SubtractGpuModified(addr, size)
///   FindBuffer(addr, size) -> Buffer&
///   Synchronize(buffer, addr, size)
///   ImmediateUpload(buffer, offset, bytes)    (the branch without memory maps)
template <class Env>
void RunInlineMemory(Env& env, u64 dest_address, size_t copy_size, std::span<const u8> inlined_buffer) {
    env.BlkcmpFirst(dest_address, copy_size, inlined_buffer);
    env.ClearDownload(dest_address, copy_size);
    env.SubtractGpuModified(dest_address, copy_size);

    auto& buffer = env.FindBuffer(dest_address, static_cast<u32>(copy_size));
    env.Synchronize(buffer, dest_address, static_cast<u32>(copy_size));

    if constexpr (Env::kUploadsUseMemoryMaps) {
        using Copy = typename Env::Copy;
        auto upload_staging = env.UploadStaging(copy_size);
        std::array copies{Copy{
            .src_offset = upload_staging.offset,
            .dst_offset = buffer.Offset(dest_address),
            .size = copy_size,
        }};
        u8* const src_pointer = upload_staging.mapped_span.data();
        std::memcpy(src_pointer, inlined_buffer.data(), copy_size);
        const bool can_reorder = env.CanReorder(buffer, copies);
        env.NotePermission(can_reorder, copy_size);
        env.RecordCopy(buffer, upload_staging, copies, true, can_reorder);
        MarkWrittenCopies(env, buffer, copies);
    } else {
        env.ImmediateUpload(buffer, buffer.Offset(dest_address), inlined_buffer.first(copy_size));
    }
}

} // namespace VideoCommon::UploadFlow
