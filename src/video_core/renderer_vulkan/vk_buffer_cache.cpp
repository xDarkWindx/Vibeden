// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <cstdlib>
#include <chrono>
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstring>
#include <span>
#include <vector>

#include "common/log_budget.h"
#include "common/thread.h"
#include "core/policy_registry.h"
#include "video_core/buffer_commands.h"
#include "video_core/buffer_cache/buffer_cache_base.h"
#include "video_core/buffer_cache/upload_reorder_flow.h"
#include "shader_recompiler/exception.h"
#include "video_core/lot_census.h"
#include "video_core/renderer_vulkan/vk_buffer_cache.h"

#include "video_core/renderer_vulkan/maxwell_to_vk.h"
#include "video_core/renderer_vulkan/vk_graphics_pipeline.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vk_side_queue.h"
#include "video_core/renderer_vulkan/vk_staging_buffer_pool.h"
#include "video_core/renderer_vulkan/vk_update_descriptor.h"
#include "video_core/vulkan_common/oom_fallback.h"
#include "video_core/vulkan_common/vulkan_device.h"
#include "video_core/vulkan_common/vulkan_memory_allocator.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"
#include "video_core/texture_cache/util.h"

namespace Vulkan {
namespace {
VkBufferCopy MakeBufferCopy(const VideoCommon::BufferCopy& copy) {
    return VkBufferCopy{
        .srcOffset = copy.src_offset,
        .dstOffset = copy.dst_offset,
        .size = copy.size,
    };
}

VkIndexType IndexTypeFromNumElements(const Device& device, u32 num_elements) {
    if (num_elements <= 0xff && device.IsExtIndexTypeUint8Supported()) {
        return VK_INDEX_TYPE_UINT8_EXT;
    }
    if (num_elements <= 0xffff) {
        return VK_INDEX_TYPE_UINT16;
    }
    return VK_INDEX_TYPE_UINT32;
}

size_t BytesPerIndex(VkIndexType index_type) {
    switch (index_type) {
    case VK_INDEX_TYPE_UINT8_EXT:
        return 1;
    case VK_INDEX_TYPE_UINT16:
        return 2;
    case VK_INDEX_TYPE_UINT32:
        return 4;
    default:
        ASSERT_MSG(false, "Invalid index type={}", index_type);
        return 1;
    }
}

static_assert(OomFallback::ErrorOutOfHostMemory == VK_ERROR_OUT_OF_HOST_MEMORY &&
              OomFallback::ErrorOutOfDeviceMemory == VK_ERROR_OUT_OF_DEVICE_MEMORY &&
              OomFallback::ErrorTooManyObjects == VK_ERROR_TOO_MANY_OBJECTS);

VkBufferCreateInfo GuestBufferCreateInfo(const Device& device, u64 size) {
    VkBufferUsageFlags flags =
        VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT |
        VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT |
        VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
        VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT |
        VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
    if (device.IsExtTransformFeedbackSupported()) {
        flags |= VK_BUFFER_USAGE_TRANSFORM_FEEDBACK_BUFFER_BIT_EXT;
    }
    if (device.IsExtConditionalRendering()) {
        flags |= VK_BUFFER_USAGE_CONDITIONAL_RENDERING_BIT_EXT;
    }
    if (device.IsBufferDeviceAddressSupported()) {
        flags |= VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    }
    return VkBufferCreateInfo{
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .size = size,
        .usage = flags,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .queueFamilyIndexCount = 0,
        .pQueueFamilyIndices = nullptr,
    };
}

/// Lote A (docs/architecture-plan.md 14, A3; Fritchii cfd69216 / 05a9b32c, Lichii #1931/#1963): a guest buffer that runs
/// out of memory (a) is retried once after the staging pool freed its idle buffers (at most once a second, no wait for
/// the GPU), and (b) then created over the budget; only when that fails too it is an error.
vk::Buffer CreateGuestBuffer(const Device& device, const MemoryAllocator& memory_allocator,
                             StagingBufferPool& staging_pool, u64 size, VkDeviceSize sparse_alignment) {
    static OomFallback::ReleaseCooldown release_cooldown;
    const VkBufferCreateInfo buffer_ci = GuestBufferCreateInfo(device, size);
    const VkDeviceSize alignment = sparse_alignment > 1 ? sparse_alignment : 1;
    const auto create = [&] { return memory_allocator.CreateBuffer(buffer_ci, MemoryUsage::DeviceLocal, alignment); };
    try {
        return create();
    } catch (const vk::Exception& first) {
        if (!OomFallback::IsMemoryPressure(static_cast<OomFallback::Result>(first.GetResult()))) {
            throw;
        }
        const auto now_ms = static_cast<u64>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                                 std::chrono::steady_clock::now().time_since_epoch())
                                                 .count());
        if (release_cooldown.TryFire(now_ms)) {
            const size_t released = staging_pool.ReleaseIdleBuffers();
            static std::atomic<u64> releases{};
            if (const u64 count = ++releases; count <= 8 || std::has_single_bit(count)) {
                LOG_WARNING(Render_Vulkan,
                            "Guest buffer of {} bytes ran out of memory ({}): released {} idle staging buffers ({} so far)",
                            size, first.what(), released, count);
            }
            try {
                return create();
            } catch (const vk::Exception& second) {
                if (!OomFallback::IsMemoryPressure(static_cast<OomFallback::Result>(second.GetResult()))) {
                    throw;
                }
            }
        }
        try {
            return memory_allocator.CreateBufferOverBudget(buffer_ci, MemoryUsage::DeviceLocal, alignment);
        } catch (const vk::Exception& last) {
            LOG_CRITICAL(Render_Vulkan, "Guest buffer of {} bytes failed over the budget too: {}", size, last.what());
            throw;
        }
    }
}

namespace BC = VideoCommon::BufferCommands;

// docs/draw-path-plan.md 29 (PD-2 E1): a packet holds a VkBuffer as an opaque 64-bit word.
static_assert(sizeof(VkBuffer) == sizeof(u64));
static_assert(sizeof(VkDeviceSize) == sizeof(u64));
[[nodiscard]] u64 ToHandle(VkBuffer buffer) noexcept {
    return std::bit_cast<u64>(buffer);
}
[[nodiscard]] VkBuffer FromHandle(u64 handle) noexcept {
    return std::bit_cast<VkBuffer>(handle);
}

// The barriers of the buffer copies and clears (one definition for the direct and the replayed records).
constexpr VkMemoryBarrier COPY_READ_BARRIER{
    .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
    .pNext = nullptr,
    .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
    .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
};
constexpr VkMemoryBarrier COPY_WRITE_BARRIER{
    .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
    .pNext = nullptr,
    .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
    .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
};
// T4.3 M2: before the first reordered copy of an upload command buffer (UploadFlow::EmitReorderedCopy, decided on the worker)
constexpr VkMemoryBarrier UPLOAD_BEGIN_BARRIER{
    .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
    .pNext = nullptr,
    .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
    .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
};

// The branches and the barrier recipe are shared with the harness (buffer_cache/upload_reorder_flow.h); this adapter only
// forwards them to the scheduler and to the command buffer, with the same captures as before. Used by CopyBuffer (direct)
// and by the replay of a packet.
struct CopyRecorder {
    Scheduler& scheduler;
    VkBuffer src_buffer;
    VkBuffer dst_buffer;
    const boost::container::small_vector<VkBufferCopy, 8>& vk_copies;

    void RecordReordered() {
        // The lambda runs on the scheduler's worker. It captures the scheduler (stable; it outlives the queued commands, as the
        // `this` of SubmitExecution does), the handles and the copies BY VALUE, and never `this` of this local Recorder nor the
        // tick: whether this copy carries the begin barrier is decided there, by the gate of the command buffer it is recorded into.
        scheduler.RecordWithUploadBuffer([scheduler = &scheduler, src_buffer = src_buffer, dst_buffer = dst_buffer,
                                          vk_copies = vk_copies](vk::CommandBuffer, vk::CommandBuffer upload_cmdbuf) {
            struct Sink {
                Scheduler& scheduler;
                vk::CommandBuffer& upload_cmdbuf;
                VkBuffer src_buffer;
                VkBuffer dst_buffer;
                const boost::container::small_vector<VkBufferCopy, 8>& vk_copies;
                bool ClaimUploadBegin() {
                    return scheduler.ClaimUploadBegin();
                }
                void UploadBeginBarrier() {
                    if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Upload, VideoCommon::BackStatsSelection::Level::Full)) { // the full upload reordering line (3.38)
                        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.upload_begin_barriers, 1);
                    }
                    upload_cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                                                  UPLOAD_BEGIN_BARRIER);
                }
                void Copy() {
                    upload_cmdbuf.CopyBuffer(src_buffer, dst_buffer, vk_copies);
                }
            } sink{*scheduler, upload_cmdbuf, src_buffer, dst_buffer, vk_copies};
            VideoCommon::UploadFlow::EmitReorderedCopy(sink);
        });
    }
    void RequestOutsideRenderPass() {
        scheduler.RequestOutsideRenderPassOperationContext();
    }
    void RecordInOrder(bool barrier) {
        scheduler.Record([src_buffer = src_buffer, dst_buffer = dst_buffer, vk_copies = vk_copies,
                          barrier](vk::CommandBuffer cmdbuf) {
            struct Sink {
                vk::CommandBuffer& cmdbuf;
                VkBuffer src_buffer;
                VkBuffer dst_buffer;
                const boost::container::small_vector<VkBufferCopy, 8>& vk_copies;
                void BarrierA() {
                    cmdbuf.PipelineBarrier(vk::PIPELINE_STAGE_GRAPHICS_COMPUTE_TRANSFER,
                                           VK_PIPELINE_STAGE_TRANSFER_BIT, 0, COPY_READ_BARRIER);
                }
                void Copy() {
                    cmdbuf.CopyBuffer(src_buffer, dst_buffer, vk_copies);
                }
                void BarrierB() {
                    cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT,
                                           vk::PIPELINE_STAGE_GRAPHICS_COMPUTE, 0, COPY_WRITE_BARRIER);
                }
            } sink{cmdbuf, src_buffer, dst_buffer, vk_copies};
            VideoCommon::UploadFlow::EmitInOrderCopy(sink, barrier);
        });
    }
};

// The same branches written into a packet (or a verify log): the copy path is decided when the copy is asked for, as direct.
template <class Sink>
struct SinkCopyRecorder {
    Sink& sink;
    u64 src_buffer;
    u64 dst_buffer;
    std::span<const BC::Copy> copies;
    void RecordReordered() {
        sink.CopyReordered(src_buffer, dst_buffer, copies);
    }
    void RequestOutsideRenderPass() {
        sink.OutsideRenderPass();
    }
    void RecordInOrder(bool barrier) {
        sink.CopyInOrder(src_buffer, dst_buffer, barrier, copies);
    }
};

boost::container::small_vector<VkBufferCopy, 8> ToVkCopies(std::span<const BC::Copy> copies) {
    boost::container::small_vector<VkBufferCopy, 8> vk_copies(copies.size());
    std::ranges::transform(copies, vk_copies.begin(), [](const BC::Copy& copy) {
        return VkBufferCopy{.srcOffset = copy.src_offset, .dstOffset = copy.dst_offset, .size = copy.size};
    });
    return vk_copies;
}
} // Anonymous namespace

// docs/draw-path-plan.md 29 (PD-2 E1): what records the buffer side's commands into the scheduler, directly (Emit outside a
// draw scope or under direct) or from a packet (the replay). Every lambda is the one the runtime recorded before E1, with the
// same captures by value; only where the arguments come from differs.
struct BufferCacheRuntime::CommandExecutor {
    BufferCacheRuntime& runtime;
    Scheduler& scheduler;

    // docs/draw-path-plan.md 29 (PD-2 E4b): with draws posted the runtime records on E and the scheduler is the render
    // thread's: the gate's hook is not touched from here (the render thread's own gate catches it up and flushes the
    // pending packet on E, RasterizerVulkan::GateOnEngine).
    void Arm() {
        if (!runtime.posting) {
            scheduler.SetPendingBufferCommands(&runtime);
        }
    }
    void Disarm() {
        if (!runtime.posting) {
            scheduler.SetPendingBufferCommands(nullptr);
        }
    }
    void OutsideRenderPass() {
        scheduler.RequestOutsideRenderPassOperationContext();
    }
    void CopyInOrder(u64 src, u64 dst, bool barrier, std::span<const BC::Copy> copies) {
        const auto vk_copies = ToVkCopies(copies);
        CopyRecorder{scheduler, FromHandle(src), FromHandle(dst), vk_copies}.RecordInOrder(barrier);
    }
    void CopyReordered(u64 src, u64 dst, std::span<const BC::Copy> copies) {
        const auto vk_copies = ToVkCopies(copies);
        CopyRecorder{scheduler, FromHandle(src), FromHandle(dst), vk_copies}.RecordReordered();
    }
    void PreCopyBarrier() {
        scheduler.Record([](vk::CommandBuffer cmdbuf) {
            cmdbuf.PipelineBarrier(vk::PIPELINE_STAGE_GRAPHICS_COMPUTE_TRANSFER, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                   0, COPY_READ_BARRIER);
        });
    }
    void PostCopyBarrier() {
        scheduler.Record([](vk::CommandBuffer cmdbuf) {
            cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, vk::PIPELINE_STAGE_GRAPHICS_COMPUTE,
                                   0, COPY_WRITE_BARRIER);
        });
    }
    void ClearBuffer(u64 dest, u32 offset, u64 size_, u32 value) {
        const VkBuffer dest_buffer = FromHandle(dest);
        const size_t size = static_cast<size_t>(size_);
        scheduler.Record([dest_buffer, offset, size, value](vk::CommandBuffer cmdbuf) {
            cmdbuf.PipelineBarrier(vk::PIPELINE_STAGE_GRAPHICS_COMPUTE_TRANSFER, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                   0, COPY_READ_BARRIER);
            cmdbuf.FillBuffer(dest_buffer, offset, size, value);
            cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, vk::PIPELINE_STAGE_GRAPHICS_COMPUTE,
                                   0, COPY_WRITE_BARRIER);
        });
    }
    void FillWhole(u64 handle) {
        scheduler.Record([buffer = FromHandle(handle)](vk::CommandBuffer cmdbuf) {
            cmdbuf.FillBuffer(buffer, 0, VK_WHOLE_SIZE, 0);
        });
    }
    void IndexBind(u64 handle, u64 vk_offset, u32 type) {
        // docs/draw-path-plan.md 18.2 item 2: the bind is recorded only when the host binding (the handle, not the buffer id,
        // which can name another buffer after a re-creation) differs from the last one of this command buffer. Decided here,
        // when the bind is recorded, so that a replayed packet asks the scheduler's state at its own place in the order.
        const VkBuffer vk_buffer = FromHandle(handle);
        const auto vk_index_type = static_cast<VkIndexType>(type);
        const VideoCommon::DrawShortcuts::IndexBind wanted{.buffer = handle, .offset = vk_offset, .type = type, .known = true};
        const bool record = scheduler.UpdateIndexBuffer(wanted);
        const bool check = scheduler.DrawShortcutsCheck();
        Scheduler* const scheduler_ = &scheduler;
        if (record) {
            scheduler.Record([scheduler_, vk_buffer, vk_offset, vk_index_type, wanted, check](vk::CommandBuffer cmdbuf) {
                cmdbuf.BindIndexBuffer(vk_buffer, vk_offset, vk_index_type);
                if (check) {
                    scheduler_->WorkerNoteIndexBind(wanted);
                }
            });
            return;
        }
        if (!check) {
            return;
        }
        // Self-check: the worker's own record of the command buffer must hold this bind. If it does not, the bind is made
        // (the old result), counted, and the first ones logged.
        scheduler.Record([scheduler_, vk_buffer, vk_offset, vk_index_type, wanted](vk::CommandBuffer cmdbuf) {
            namespace DrawShortcuts = VideoCommon::DrawShortcuts;
            const bool matches = scheduler_->WorkerIndexBindMatches(wanted);
            DrawShortcuts::NoteDraw(VideoCommon::BackStats::shared.draw_shortcuts, DrawShortcuts::Item::IndexBind, !matches);
            if (matches) {
                return;
            }
            static Common::LogBudget budget{8};
            if (const auto note = budget.Next(); note.log) {
                LOG_ERROR(Render_Vulkan,
                          "[DrawShortcuts] index bind: skipped, but the command buffer does not hold buffer {:#x} offset {} "
                          "type {}; bound anyway; {} so far",
                          wanted.buffer, wanted.offset, wanted.type, note.total);
            }
            cmdbuf.BindIndexBuffer(vk_buffer, vk_offset, vk_index_type);
            scheduler_->WorkerNoteIndexBind(wanted);
        });
    }
    void IndexBindForget(u64 handle, u64 offset, u32 type) {
        // docs/draw-path-plan.md 18.2 item 2: this bind is not one the scheduler remembers, so the next index bind of the
        // draw path is recorded whatever it was (and the worker's shadow, kept only by the self-check, forgets it too).
        scheduler.ForgetIndexBuffer();
        const bool check = scheduler.DrawShortcutsCheck();
        Scheduler* const scheduler_ = &scheduler;
        scheduler.Record([buffer_ = FromHandle(handle), offset, index_type_ = static_cast<VkIndexType>(type), check,
                          scheduler_](vk::CommandBuffer cmdbuf) {
            cmdbuf.BindIndexBuffer(buffer_, offset, index_type_);
            if (check) {
                scheduler_->WorkerNoteIndexBind({});
            }
        });
    }
    void VertexBuffer(u32 index, u64 handle, u32 offset) {
        scheduler.NoteVertexBind(index, FromHandle(handle), offset, 0, 0, false);
        scheduler.Record([index, buffer = FromHandle(handle), offset](vk::CommandBuffer cmdbuf) {
            cmdbuf.BindVertexBuffer(index, buffer, offset);
        });
    }
    void VertexBufferExt(u32 index, u64 handle, u32 offset, u32 size, u32 stride) {
        {
            const VkBuffer buffer = FromHandle(handle);
            scheduler.NoteVertexBind(index, buffer, buffer != VK_NULL_HANDLE ? offset : 0,
                                     buffer != VK_NULL_HANDLE ? size : VK_WHOLE_SIZE, stride, true);
        }
        scheduler.Record([index, buffer = FromHandle(handle), offset, size, stride](vk::CommandBuffer cmdbuf) {
            const VkDeviceSize vk_offset = buffer != VK_NULL_HANDLE ? offset : 0;
            const VkDeviceSize vk_size = buffer != VK_NULL_HANDLE ? size : VK_WHOLE_SIZE;
            const VkDeviceSize vk_stride = stride;
            cmdbuf.BindVertexBuffers2EXT(index, 1, &buffer, &vk_offset, &vk_size, &vk_stride);
        });
    }
    using Handles = boost::container::static_vector<VkBuffer, VideoCommon::NUM_VERTEX_BUFFERS>;
    using Words = boost::container::static_vector<u64, VideoCommon::NUM_VERTEX_BUFFERS>;
    static Handles ToHandles(std::span<const u64> handles) {
        Handles result;
        for (const u64 handle : handles) {
            result.push_back(FromHandle(handle));
        }
        return result;
    }
    static Words ToWords(std::span<const u64> words) {
        return Words(words.begin(), words.end());
    }
    void VertexBuffers(u32 first, std::span<const u64> buffers, std::span<const u64> offsets) {
        for (size_t i = 0; i < buffers.size(); ++i) {
            scheduler.NoteVertexBind(first + static_cast<u32>(i), FromHandle(buffers[i]), offsets[i], 0, 0, false);
        }
        scheduler.Record([first, buffers_ = ToHandles(buffers), offsets_ = ToWords(offsets)](vk::CommandBuffer cmdbuf) {
            cmdbuf.BindVertexBuffers(first, static_cast<u32>(buffers_.size()), buffers_.data(), offsets_.data());
        });
    }
    void VertexBuffersExt(u32 first, std::span<const u64> buffers, std::span<const u64> offsets, std::span<const u64> sizes,
                          std::span<const u64> strides) {
        for (size_t i = 0; i < buffers.size(); ++i) {
            scheduler.NoteVertexBind(first + static_cast<u32>(i), FromHandle(buffers[i]), offsets[i], sizes[i], strides[i],
                                     true);
        }
        scheduler.Record([first, buffers_ = ToHandles(buffers), offsets_ = ToWords(offsets), sizes_ = ToWords(sizes),
                          strides_ = ToWords(strides)](vk::CommandBuffer cmdbuf) {
            cmdbuf.BindVertexBuffers2EXT(first, static_cast<u32>(buffers_.size()), buffers_.data(), offsets_.data(),
                                         sizes_.data(), strides_.data());
        });
    }
    void TransformFeedback(u32 index, u64 handle, u32 offset, u32 size) {
        scheduler.Record([index, buffer = FromHandle(handle), offset, size](vk::CommandBuffer cmdbuf) {
            const VkDeviceSize vk_offset = offset;
            const VkDeviceSize vk_size = size;
            cmdbuf.BindTransformFeedbackBuffersEXT(index, 1, &buffer, &vk_offset, &vk_size);
        });
    }
    void TransformFeedbacks(std::span<const u64> buffers, std::span<const u64> offsets, std::span<const u64> sizes) {
        scheduler.Record([buffers_ = ToHandles(buffers), offsets_ = ToWords(offsets), sizes_ = ToWords(sizes)](
                             vk::CommandBuffer cmdbuf) {
            cmdbuf.BindTransformFeedbackBuffersEXT(0, static_cast<u32>(buffers_.size()), buffers_.data(), offsets_.data(),
                                                   sizes_.data());
        });
    }
};

template <class Call>
void BufferCacheRuntime::Emit(Call&& call) {
    CommandExecutor executor{*this, scheduler};
    // The one test of the direct path: a draw scope is open only under staged or verify.
    if (command_stager.Open()) [[unlikely]] {
        NoteReplay(command_stager.Stage(call, executor));
        return;
    }
    call(executor);
}

void BufferCacheRuntime::FlushPending(BC::FlushReason reason) {
    CommandExecutor executor{*this, scheduler};
    NoteReplay(command_stager.Flush(reason, executor));
}

void BufferCacheRuntime::FlushBeforeDirect(BC::FlushReason reason) {
    if (command_stager.Pending()) {
        FlushPending(reason);
    }
}

void BufferCacheRuntime::BeginDrawCommands() {
    command_stager.Begin(VideoCommon::BackStats::Enabled());
}

void BufferCacheRuntime::EndDrawCommands() {
    CommandExecutor executor{*this, scheduler};
    NoteReplay(command_stager.End(executor));
}

bool BufferCacheRuntime::DetachDrawCommands(BC::Packet& out) {
    CommandExecutor executor{*this, scheduler};
    return command_stager.Detach(out, executor);
}

bool BufferCacheRuntime::RetainCommandBuffer(Buffer& buffer) {
    if (posting) {
        auto* const cont = RenderHalves::phase == RenderHalves::Phase::EHalf ? RenderHalves::continuation : nullptr;
        if (wfi_retention.Retain(buffer.Handle(), buffer, scheduler.CurrentTick(), cont ? cont->number : 0,
                                 cont ? &cont->retained_wfi_joins : nullptr,
                                 [this](u64 tick) { return scheduler.IsFree(tick); })) {
            return true;
        }
    }
    return command_pin.Retain(buffer);
}

void BufferCacheRuntime::RecordWfiTargets(std::span<const WfiSyncTarget> targets) {
    if (!targets.empty()) {
        wfi_retention.RecordedTargets(targets, scheduler.CurrentTick());
    }
}

void BufferCacheRuntime::ReplayDetached(const BC::Packet& packet, std::span<const VkBuffer> joins, u64 number) {
    if (!packet.Empty()) {
        CommandExecutor executor{*this, scheduler};
        BC::Replay(packet, executor);
    }
    if (!joins.empty()) {
        wfi_retention.RecordedJoins(joins, number, scheduler.CurrentTick());
    }
}

BufferCacheRuntime::DrawCommandsScope::~DrawCommandsScope() {
    if (ended) {
        return;
    }
    try {
        runtime.EndDrawCommands();
    } catch (const std::exception& e) {
        LOG_ERROR(Render_Vulkan, "[BufferCommands] the replay at the end of a draw that left by an exception failed: {}",
                  e.what());
    }
}

void BufferCacheRuntime::NoteReplay(const BC::ReplayResult& result) {
    if (!result.checked || result.comparison.differences == 0) [[likely]] {
        return;
    }
    static Common::LogBudget budget{8};
    if (const auto note = budget.Next(); note.log) {
        std::string first;
        for (u32 i = 0; i < result.comparison.kept; ++i) {
            const BC::Difference& d = result.comparison.first[i];
            first += fmt::format("{}command {}: direct {}, packet {}, word {}", i != 0 ? "; " : "", d.command,
                                 BC::KindName(d.expected), BC::KindName(d.got), d.word);
        }
        LOG_ERROR(Render_Vulkan,
                  "[BufferCommands] verify: {} of {} commands of a packet differ from the direct calls ({}); the direct "
                  "result was recorded; {} packets so far",
                  result.comparison.differences, result.comparison.commands, first, note.total);
    }
}

Buffer::Buffer(BufferCacheRuntime& runtime, VideoCommon::NullBufferParams null_params)
    : VideoCommon::BufferBase(null_params), scheduler{&runtime.scheduler}, tracker{4096} {
    if (runtime.device.HasNullDescriptor()) {
        return;
    }
    device = &runtime.device;
    buffer = runtime.CreateNullBuffer();
    is_null = true;
    if (device->IsBufferDeviceAddressSupported()) {
        device_address = device->GetLogical().GetBufferDeviceAddress(*buffer);
    }
}

Buffer::Buffer(BufferCacheRuntime& runtime, DAddr cpu_addr_, u64 size_bytes_,
               bool sparse_compatible_)
    : VideoCommon::BufferBase(cpu_addr_, size_bytes_), device{&runtime.device},
      scheduler{&runtime.scheduler},
      buffer{CreateGuestBuffer(*device, runtime.memory_allocator, runtime.staging_pool, SizeBytes(),
                               runtime.SparseAlignmentFor(sparse_compatible_))},
      tracker{SizeBytes()} {
    sparse_compatible = sparse_compatible_;
    if (runtime.device.HasDebuggingToolAttached()) {
        buffer.SetObjectNameEXT(fmt::format("Buffer {:#x}", CpuAddr()).c_str());
    }
    if (device->IsBufferDeviceAddressSupported()) {
        device_address = device->GetLogical().GetBufferDeviceAddress(*buffer);
    }
}

void Buffer::MarkUsage(u64 offset, u64 size) noexcept {
    VideoCommon::UploadFlow::MarkUsage(tracker, last_usage_tick, scheduler->CurrentTick(), offset, size);
}

VkBufferView Buffer::View(u32 offset, u32 size, VideoCore::Surface::PixelFormat format) {
    if (!device) {
        // Null buffer supported, return a null descriptor
        return VK_NULL_HANDLE;
    } else if (is_null) {
        // Null buffer not supported, adjust offset and size
        offset = 0;
        size = 0;
    }
    // Draws usually bind the view they bound last: check it before searching the list (which
    // grows with every distinct range of a large buffer).
    const auto matches = [offset, size, format](const BufferView& view) {
        return offset == view.offset && size == view.size && format == view.format;
    };
    if (last_view < views.size() && matches(views[last_view])) {
        return *views[last_view].handle;
    }
    const auto it{std::ranges::find_if(views, matches)};
    if (it != views.end()) {
        last_view = static_cast<size_t>(it - views.begin());
        return *it->handle;
    }
    last_view = views.size();
    views.push_back({
        .offset = offset,
        .size = size,
        .format = format,
        .handle = device->GetLogical().CreateBufferView({
            .sType = VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .buffer = *buffer,
            .format = MaxwellToVK::SurfaceFormat(*device, FormatType::Buffer, false, format).format,
            .offset = offset,
            .range = size,
        }),
    });
    return *views.back().handle;
}

class QuadIndexBuffer {
public:
    QuadIndexBuffer(const Device& device_, MemoryAllocator& memory_allocator_,
                    Scheduler& scheduler_, StagingBufferPool& staging_pool_)
        : device{device_}, memory_allocator{memory_allocator_}, scheduler{scheduler_},
          staging_pool{staging_pool_} {}

    virtual ~QuadIndexBuffer() = default;

    /// Whether UpdateBuffer rebuilds the table (it finishes the scheduler and records a copy itself).
    [[nodiscard]] bool NeedsUpdate(u32 num_indices_) const noexcept {
        return num_indices_ > num_indices;
    }

    void UpdateBuffer(u32 num_indices_) {
        if (num_indices_ <= num_indices) {
            return;
        }

        // Retire the previous index buffer asynchronously instead of stalling the GPU with
        // scheduler.Finish(), and over-allocate by 1.5x to avoid repeated growth stalls.
        std::erase_if(retired_buffers,
                      [this](const RetiredBuffer& r) { return scheduler.IsFree(r.tick); });
        if (buffer) {
            retired_buffers.push_back(RetiredBuffer{
                .buffer = std::move(buffer),
                .commit = std::move(memory_commit),
                .tick = scheduler.CurrentTick(),
            });
        }

        const u32 grown = num_indices > 0 ? (num_indices + num_indices / 2) : num_indices_;
        num_indices = (std::max)(num_indices_, grown);
        index_type = IndexTypeFromNumElements(device, num_indices);

        const u32 num_quads = GetQuadsNum(num_indices);
        const u32 num_triangle_indices = num_quads * 6;
        const u32 num_first_offset_copies = 4;
        const size_t bytes_per_index = BytesPerIndex(index_type);
        const size_t size_bytes = num_triangle_indices * bytes_per_index * num_first_offset_copies;
        const VkBufferCreateInfo buffer_ci = {
            .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .size = size_bytes,
            .usage = VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
            .queueFamilyIndexCount = 0,
            .pQueueFamilyIndices = nullptr,
        };
        buffer = memory_allocator.CreateBuffer(buffer_ci, MemoryUsage::DeviceLocal);
        if (device.HasDebuggingToolAttached()) {
            buffer.SetObjectNameEXT("Quad LUT");
        }

        const bool host_visible = buffer.IsHostVisible();
        const StagingBufferRef staging = [&] {
            if (host_visible) {
                return StagingBufferRef{};
            }
            return staging_pool.Request(size_bytes, MemoryUsage::Upload);
        }();

        u8* staging_data = host_visible ? buffer.Mapped().data() : staging.mapped_span.data();
        const size_t quad_size = bytes_per_index * 6;

        for (u32 first = 0; first < num_first_offset_copies; ++first) {
            for (u32 quad = 0; quad < num_quads; ++quad) {
                MakeAndUpdateIndices(staging_data, quad_size, quad, first);
                staging_data += quad_size;
            }
        }

        if (!host_visible) {
            scheduler.RequestOutsideRenderPassOperationContext();
            scheduler.Record([src_buffer = staging.buffer, src_offset = staging.offset,
                              dst_buffer = *buffer, size_bytes](vk::CommandBuffer cmdbuf) {
                const VkBufferCopy copy{
                    .srcOffset = src_offset,
                    .dstOffset = 0,
                    .size = size_bytes,
                };
                const VkBufferMemoryBarrier write_barrier{
                    .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
                    .pNext = nullptr,
                    .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                    .dstAccessMask = VK_ACCESS_INDEX_READ_BIT,
                    .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                    .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                    .buffer = dst_buffer,
                    .offset = 0,
                    .size = size_bytes,
                };
                cmdbuf.CopyBuffer(src_buffer, dst_buffer, copy);
                cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT,
                                       VK_PIPELINE_STAGE_VERTEX_INPUT_BIT, 0, write_barrier);
            });
        } else {
            buffer.Flush();
        }
    }

    struct Binding {
        VkBuffer buffer;
        size_t offset;
        VkIndexType type;
    };
    /// The bind of the table for a draw from `first` (recorded by the runtime as an index bind the scheduler forgets).
    [[nodiscard]] Binding BindingFor(u32 first) const {
        const size_t sub_first_offset = static_cast<size_t>(first % 4) * GetQuadsNum(num_indices);
        const size_t offset =
            (sub_first_offset + GetQuadsNum(first)) * 6ULL * BytesPerIndex(index_type);
        return {*buffer, offset, index_type};
    }

protected:
    virtual u32 GetQuadsNum(u32 num_indices) const = 0;

    virtual void MakeAndUpdateIndices(u8* staging_data, size_t quad_size, u32 quad, u32 first) = 0;

    const Device& device;
    MemoryAllocator& memory_allocator;
    Scheduler& scheduler;
    StagingBufferPool& staging_pool;

    struct RetiredBuffer {
        vk::Buffer buffer{};
        MemoryCommit commit{};
        u64 tick{};
    };
    std::vector<RetiredBuffer> retired_buffers;
    vk::Buffer buffer{};
    MemoryCommit memory_commit{};
    VkIndexType index_type{};
    u32 num_indices = 0;
};

class QuadArrayIndexBuffer : public QuadIndexBuffer {
public:
    QuadArrayIndexBuffer(const Device& device_, MemoryAllocator& memory_allocator_,
                         Scheduler& scheduler_, StagingBufferPool& staging_pool_)
        : QuadIndexBuffer(device_, memory_allocator_, scheduler_, staging_pool_) {}

    ~QuadArrayIndexBuffer() = default;

private:
    u32 GetQuadsNum(u32 num_indices_) const override {
        return num_indices_ / 4;
    }

    template <typename T>
    static std::array<T, 6> MakeIndices(u32 quad, u32 first) {
        std::array<T, 6> indices{0, 1, 2, 0, 2, 3};
        for (T& index : indices) {
            index = static_cast<T>(first + index + quad * 4);
        }
        return indices;
    }

    void MakeAndUpdateIndices(u8* staging_data, size_t quad_size, u32 quad, u32 first) override {
        switch (index_type) {
        case VK_INDEX_TYPE_UINT8_EXT:
            std::memcpy(staging_data, MakeIndices<u8>(quad, first).data(), quad_size);
            break;
        case VK_INDEX_TYPE_UINT16:
            std::memcpy(staging_data, MakeIndices<u16>(quad, first).data(), quad_size);
            break;
        case VK_INDEX_TYPE_UINT32:
            std::memcpy(staging_data, MakeIndices<u32>(quad, first).data(), quad_size);
            break;
        default:
            ASSERT(false);
            break;
        }
    }
};

class QuadStripIndexBuffer : public QuadIndexBuffer {
public:
    QuadStripIndexBuffer(const Device& device_, MemoryAllocator& memory_allocator_,
                         Scheduler& scheduler_, StagingBufferPool& staging_pool_)
        : QuadIndexBuffer(device_, memory_allocator_, scheduler_, staging_pool_) {}

    ~QuadStripIndexBuffer() = default;

private:
    u32 GetQuadsNum(u32 num_indices_) const override {
        return num_indices_ >= 4 ? (num_indices_ - 2) / 2 : 0;
    }

    template <typename T>
    static std::array<T, 6> MakeIndices(u32 quad, u32 first) {
        std::array<T, 6> indices{0, 3, 1, 0, 2, 3};
        for (T& index : indices) {
            index = static_cast<T>(first + index + quad * 2);
        }
        return indices;
    }

    void MakeAndUpdateIndices(u8* staging_data, size_t quad_size, u32 quad, u32 first) override {
        switch (index_type) {
        case VK_INDEX_TYPE_UINT8_EXT:
            std::memcpy(staging_data, MakeIndices<u8>(quad, first).data(), quad_size);
            break;
        case VK_INDEX_TYPE_UINT16:
            std::memcpy(staging_data, MakeIndices<u16>(quad, first).data(), quad_size);
            break;
        case VK_INDEX_TYPE_UINT32:
            std::memcpy(staging_data, MakeIndices<u32>(quad, first).data(), quad_size);
            break;
        default:
            ASSERT(false);
            break;
        }
    }
};

BufferCacheRuntime::BufferCacheRuntime(const Device& device_, MemoryAllocator& memory_allocator_,
                                       Scheduler& scheduler_, StagingBufferPool& staging_pool_,
                                       GuestDescriptorQueue& guest_descriptor_queue_,
                                       ComputePassDescriptorQueue& compute_pass_descriptor_queue,
                                       DescriptorPool& descriptor_pool)
    : device{device_}, memory_allocator{memory_allocator_}, scheduler{scheduler_},
      master_semaphore{scheduler_.GetMasterSemaphore()}, staging_pool{staging_pool_},
      guest_descriptor_queue{guest_descriptor_queue_},
      quad_index_pass(device, scheduler, descriptor_pool, staging_pool,
                      compute_pass_descriptor_queue),
      multi_range_buffers(device_),
      uniform_buffer_alignment{static_cast<u32>(device_.GetUniformBufferAlignment())},
      storage_buffer_alignment{static_cast<u32>(device_.GetStorageBufferAlignment())},
      max_storage_buffer_range{device_.GetMaxStorageBufferRange()} {
    const VkDriverIdKHR driver_id = device.GetDriverID();
    limit_dynamic_storage_buffers = driver_id == VK_DRIVER_ID_QUALCOMM_PROPRIETARY ||
                                    driver_id == VK_DRIVER_ID_ARM_PROPRIETARY;
    if (limit_dynamic_storage_buffers) {
        max_dynamic_storage_buffers = device.GetMaxDescriptorSetStorageBuffersDynamic();
    }    
    if (device.SupportsUint8Indices()) {
        uint8_pass = std::make_unique<Uint8Pass>(device, scheduler, descriptor_pool, staging_pool,
                                                 compute_pass_descriptor_queue);
    }
    quad_array_index_buffer = std::make_shared<QuadArrayIndexBuffer>(device_, memory_allocator_,
                                                                     scheduler_, staging_pool_);
    quad_strip_index_buffer = std::make_shared<QuadStripIndexBuffer>(device_, memory_allocator_,
                                                                     scheduler_, staging_pool_);
    // docs/draw-path-plan.md 29 (PD-2 E1): the buffer side of graphics draws is staged (recorded into a packet replayed in
    // order) exactly where render_thread=on needs it, and direct elsewhere (capture_compat, which turns the render thread
    // off, included). The policy buffer_commands that chose it is retired (docs/critical-path-study.md 10.7.3).
    const BC::Mode mode = Core::Policy::Session().render_thread == Core::Policy::RenderThread::On ? BC::Mode::Staged
                                                                                                 : BC::Mode::Direct;
    command_stager = BC::Stager{mode};
    BC::stats.mode = mode;
    if (mode != BC::Mode::Direct) {
        LOG_INFO(Render_Vulkan, "[BufferCommands] the buffer side of graphics draws is recorded from a packet replayed in "
                                "order (draw-path-plan 29, E1; render_thread=on)");
    }
}

StagingBufferRef BufferCacheRuntime::UploadStagingBuffer(size_t size) {
    return staging_pool.Request(size, MemoryUsage::Upload);
}

StagingBufferRef BufferCacheRuntime::DownloadStagingBuffer(size_t size, bool deferred) {
    return staging_pool.Request(size, MemoryUsage::Download, deferred);
}

VkFormat BufferCacheRuntime::TexelBufferFormat(VideoCore::Surface::PixelFormat format) const {
    return MaxwellToVK::SurfaceFormat(device, FormatType::Buffer, false, format).format;
}

VideoCommon::ListDiag::StagingState BufferCacheRuntime::StagingCoherence(const StagingBufferRef& ref) {
    return staging_pool.Coherence(ref);
}

void BufferCacheRuntime::InvalidateStaging(const StagingBufferRef& ref) {
    staging_pool.Invalidate(ref);
}

void BufferCacheRuntime::FreeDeferredStagingBuffer(StagingBufferRef& ref) {
    staging_pool.FreeDeferred(ref);
}

u64 BufferCacheRuntime::GetDeviceLocalMemory() const {
    return device.GetDeviceLocalMemory();
}

u64 BufferCacheRuntime::GetDeviceMemoryUsage() const {
    return device.GetDeviceMemoryUsage();
}

bool BufferCacheRuntime::CanReportMemoryUsage() const {
    return device.CanReportMemoryUsage();
}

void BufferCacheRuntime::TickFrame(Common::SlotVector<Buffer>& slot_buffers) noexcept {
    InvalidateKeptUniforms();
    if (posting) {
        wfi_retention.Collect([this](u64 tick) { return scheduler.IsFree(tick); });
    }
    VideoCommon::UploadFlow::ResetFreeBuffers(slot_buffers.begin(), slot_buffers.end(),
                                              [this](u64 tick) { return scheduler.IsFree(tick); });
}

bool BufferCacheRuntime::IsFree(u64 tick) {
    return scheduler.IsFree(tick);
}

void BufferCacheRuntime::Wait(u64 tick) {
    const VideoCommon::BackStats::WaitOriginScope origin{VideoCommon::GpuWaitOrigins::Origin::BufferCache}; // GW
    scheduler.Wait(tick);
}

bool BufferCacheRuntime::WaitSubmittedListCopyTick(u64 tick) {
    MasterSemaphore& semaphore = scheduler.GetMasterSemaphore();
    if (!VideoCommon::ListPageCopies::TickSubmitted(tick, semaphore.CurrentTick())) [[unlikely]] {
        // The producer flushes before E finishes the method and the front drains E first: never expected.
        static Common::LogBudget budget{8};
        if (const auto note = budget.Next(); note.log) {
            LOG_ERROR(Render_Vulkan,
                      "[GpuListCopies] the copy tick {} is not submitted (current {}): the page is downloaded; {} in "
                      "this session",
                      tick, semaphore.CurrentTick(), note.total);
        }
        return false;
    }
    const VideoCommon::BackStats::WaitOriginScope origin{VideoCommon::GpuWaitOrigins::Origin::BufferCache}; // GW
    semaphore.Wait(tick);
    return true;
}

void BufferCacheRuntime::Finish() {
    const VideoCommon::LotCensus::SubmitScope census_site{VideoCommon::LotCensus::SubmitSite::BufferRuntimeFinish}; // EDEN_LOT_CENSUS (SB1)
    scheduler.Finish();
}

u64 BufferCacheRuntime::SubmitForHostRead() {
    // As Finish: the tick recorded into is the one the submission signals.
    const u64 tick = scheduler.CurrentTick();
    const VideoCommon::LotCensus::SubmitScope census_site{VideoCommon::LotCensus::SubmitSite::BufferRuntimeHostRead}; // EDEN_LOT_CENSUS (SB1)
    scheduler.Flush();
    return tick;
}

void BufferCacheRuntime::WaitForHostRead(u64 tick) {
    // Not Scheduler::Wait: that may Flush the open tick and move the render thread's cap, both the recording thread's.
    // The tick went to the scheduler's worker (SubmitForHostRead) before the reader got it, ordered by the sync
    // operation's fence; the worker's queue submission may come later, which a host wait on the timeline allows.
    const VideoCommon::BackStats::WaitOriginScope origin{VideoCommon::GpuWaitOrigins::Origin::BufferCache}; // GW
    MasterSemaphore& semaphore = scheduler.GetMasterSemaphore();
    // docs/draw-path-plan.md 32.210: a read-back wait that passes 2 s says who waits on which tick, once per wait (the
    // diagnostic of a hang on close the dropped sync operations do not cover). Not on the fence path (no timed wait).
    constexpr u64 SlowWaitNs = 2'000'000'000;
    if (!semaphore.WaitFor(tick, SlowWaitNs)) [[unlikely]] {
        LOG_WARNING(Render_Vulkan,
                    "[ReadBack] thread '{}' has waited 2 s for the host GPU to reach read-back tick {} (logical tick {}, "
                    "known done {}); it waits on",
                    Common::GetCurrentThreadName(), tick, semaphore.CurrentTick(), semaphore.KnownGpuTick());
        semaphore.Wait(tick);
    }
}

u64 BufferCacheRuntime::HostReadDoneTick() {
    MasterSemaphore& semaphore = scheduler.GetMasterSemaphore();
    semaphore.Refresh();
    return semaphore.KnownGpuTick();
}

bool BufferCacheRuntime::SideCopyReady() {
    if (side_queue_failed || !device.HasSideQueue() || !device.HasTimelineSemaphore()) {
        return false;
    }
    if (!side_queue) {
        try {
            side_queue = std::make_unique<SideQueue>(device, scheduler.GetMasterSemaphore());
        } catch (const std::exception& error) {
            side_queue_failed = true;
            LOG_ERROR(Render_Vulkan, "[SideQueue] failed to create side queue: {}", error.what());
            return false;
        }
    }
    return true;
}

u64 BufferCacheRuntime::SideCopy(u64 main_tick, std::span<const SideCopyRegion> regions) {
    if (!side_queue || regions.empty()) {
        return 0;
    }
    boost::container::small_vector<SideQueue::Copy, 8> copies;
    copies.reserve(regions.size());
    for (const SideCopyRegion& r : regions) {
        copies.push_back(SideQueue::Copy{
            .src = r.src,
            .dst = r.dst,
            .region = VkBufferCopy{.srcOffset = r.src_offset, .dstOffset = r.dst_offset, .size = r.size},
        });
    }
    return side_queue->Submit(main_tick, copies);
}

bool BufferCacheRuntime::SideCopyDone(u64 value) {
    return side_queue && side_queue->IsDone(value);
}

u64 BufferCacheRuntime::SideCopyDoneValue() {
    return side_queue ? side_queue->RefreshDone() : 0;
}

void BufferCacheRuntime::WaitSideCopy(u64 value) {
    if (side_queue) {
        const VideoCommon::BackStats::WaitOriginScope origin{VideoCommon::GpuWaitOrigins::Origin::BufferCache};
        side_queue->Wait(value);
    }
}

u64 BufferCacheRuntime::QueueSubmittedTick() const noexcept {
    return master_semaphore.QueueSubmittedTick();
}

bool BufferCacheRuntime::CanReorderUpload(const Buffer& buffer,
                                          std::span<const VideoCommon::BufferCopy> copies) {
    return VideoCommon::UploadFlow::CanReorderUpload(Settings::values.disable_buffer_reorder.GetValue(), buffer,
                                                     copies);
}

void BufferCacheRuntime::CopyBuffer(VkBuffer dst_buffer, VkBuffer src_buffer,
                                    std::span<const VideoCommon::BufferCopy> copies, bool barrier,
                                    bool can_reorder_upload) {
    if (dst_buffer == VK_NULL_HANDLE || src_buffer == VK_NULL_HANDLE) {
        return;
    }
    // Measuring a popular game, this number never exceeds the specified size once data is warmed up
    boost::container::small_vector<VkBufferCopy, 8> vk_copies(copies.size());
    std::ranges::transform(copies, vk_copies.begin(), MakeBufferCopy);
    const bool stream = src_buffer == staging_pool.StreamBuf();
    if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Upload, VideoCommon::BackStatsSelection::Level::Full)) { // the full upload reordering line (3.38)
        // EFFECT (not permission): which path this copy takes. The permission, CanReorderUpload, is counted at
        // its callers (buffer_cache.h).
        u64 bytes = 0;
        for (const auto& copy : vk_copies) {
            bytes += copy.size;
        }
        VideoCommon::BackStats::NoteCopyPath(stream && can_reorder_upload ? VideoCommon::BackStats::CopyPath::UploadCmdbuf
                                             : stream                      ? VideoCommon::BackStats::CopyPath::InOrderUpload
                                                                           : VideoCommon::BackStats::CopyPath::InOrderOther,
                                             bytes);
    }
    // The masks the harness reads are the ones recorded here: a drift is a compile error, not a silent difference.
    namespace UF = VideoCommon::UploadFlow;
    static_assert(UF::Stage::Transfer == VK_PIPELINE_STAGE_TRANSFER_BIT);
    static_assert(UF::Stage::GraphicsCompute == vk::PIPELINE_STAGE_GRAPHICS_COMPUTE);
    static_assert(UF::Stage::GraphicsComputeTransfer == vk::PIPELINE_STAGE_GRAPHICS_COMPUTE_TRANSFER);
    static_assert(UF::kBarrierA.src_stage == vk::PIPELINE_STAGE_GRAPHICS_COMPUTE_TRANSFER &&
                  UF::kBarrierA.dst_stage == VK_PIPELINE_STAGE_TRANSFER_BIT &&
                  UF::kBarrierA.src_access == COPY_READ_BARRIER.srcAccessMask &&
                  UF::kBarrierA.dst_access == COPY_READ_BARRIER.dstAccessMask);
    static_assert(UF::kBarrierB.src_stage == VK_PIPELINE_STAGE_TRANSFER_BIT &&
                  UF::kBarrierB.dst_stage == vk::PIPELINE_STAGE_GRAPHICS_COMPUTE &&
                  UF::kBarrierB.src_access == COPY_WRITE_BARRIER.srcAccessMask &&
                  UF::kBarrierB.dst_access == COPY_WRITE_BARRIER.dstAccessMask);
    static_assert(UF::kBarrierUploadBegin.src_stage == VK_PIPELINE_STAGE_TRANSFER_BIT &&
                  UF::kBarrierUploadBegin.dst_stage == VK_PIPELINE_STAGE_TRANSFER_BIT &&
                  UF::kBarrierUploadBegin.src_access == UPLOAD_BEGIN_BARRIER.srcAccessMask &&
                  UF::kBarrierUploadBegin.dst_access == UPLOAD_BEGIN_BARRIER.dstAccessMask);
    static_assert(UF::Access::TransferRead == VK_ACCESS_TRANSFER_READ_BIT &&
                  UF::Access::TransferWrite == VK_ACCESS_TRANSFER_WRITE_BIT &&
                  UF::Access::MemoryRead == VK_ACCESS_MEMORY_READ_BIT &&
                  UF::Access::MemoryWrite == VK_ACCESS_MEMORY_WRITE_BIT);
    if (command_stager.Open()) [[unlikely]] {
        // PD-2 E1: the same path decision, written into the packet; the replay records it through CopyRecorder.
        boost::container::small_vector<BC::Copy, 8> staged(vk_copies.size());
        std::ranges::transform(vk_copies, staged.begin(), [](const VkBufferCopy& copy) {
            return BC::Copy{copy.srcOffset, copy.dstOffset, copy.size};
        });
        Emit([&](auto& sink) {
            SinkCopyRecorder<std::remove_reference_t<decltype(sink)>> recorder{sink, ToHandle(src_buffer),
                                                                             ToHandle(dst_buffer), staged};
            UF::RecordCopyPath(recorder, stream, can_reorder_upload, barrier);
        });
        return;
    }
    CopyRecorder recorder{scheduler, src_buffer, dst_buffer, vk_copies};
    UF::RecordCopyPath(recorder, stream, can_reorder_upload, barrier);
}

void BufferCacheRuntime::CopyBufferToDownload(VkBuffer dst_staging, Buffer& src_buffer,
                                              std::span<const VideoCommon::BufferCopy> copies) {
    const VkBuffer src_handle = src_buffer.Handle();
    if (dst_staging == VK_NULL_HANDLE || src_handle == VK_NULL_HANDLE || copies.empty()) {
        return;
    }
    boost::container::small_vector<VkBufferCopy, 8> vk_copies(copies.size());
    VkDeviceSize min_src = (std::numeric_limits<VkDeviceSize>::max)();
    VkDeviceSize max_src = 0;
    VkDeviceSize min_dst = (std::numeric_limits<VkDeviceSize>::max)();
    VkDeviceSize max_dst = 0;
    for (size_t i = 0; i < copies.size(); ++i) {
        const VkBufferCopy c = MakeBufferCopy(copies[i]);
        vk_copies[i] = c;
        min_src = (std::min)(min_src, c.srcOffset);
        max_src = (std::max)(max_src, c.srcOffset + c.size);
        min_dst = (std::min)(min_dst, c.dstOffset);
        max_dst = (std::max)(max_dst, c.dstOffset + c.size);
    }
    const VkDeviceSize src_span = max_src - min_src;
    const VkDeviceSize dst_span = max_dst - min_dst;
    scheduler.RequestOutsideRenderPassOperationContext();
    scheduler.Record([src_handle, dst_staging, vk_copies = std::move(vk_copies), min_src, src_span,
                      min_dst, dst_span](vk::CommandBuffer cmdbuf) {
        const VkBufferMemoryBarrier pre{
            .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .buffer = src_handle,
            .offset = min_src,
            .size = src_span,
        };
        cmdbuf.PipelineBarrier(vk::PIPELINE_STAGE_GRAPHICS_COMPUTE_TRANSFER,
                               VK_PIPELINE_STAGE_TRANSFER_BIT, 0, pre);
        cmdbuf.CopyBuffer(src_handle, dst_staging, vk_copies);
        // Destination is CPU-only download staging (synchronize only to HOST_READ); source needs
        // only a buffer-scoped WAR dependency for subsequent GPU writes, never a global read-cache flush.
        const VkBufferMemoryBarrier post_dst{
            .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_HOST_READ_BIT,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .buffer = dst_staging,
            .offset = min_dst,
            .size = dst_span,
        };
        cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0,
                               post_dst);
        const VkBufferMemoryBarrier post_src{
            .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
            .dstAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .buffer = src_handle,
            .offset = min_src,
            .size = src_span,
        };
        cmdbuf.PipelineBarrier(
            VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
                VK_PIPELINE_STAGE_TRANSFER_BIT,
            0, post_src);
    });
}

void BufferCacheRuntime::PreCopyBarrier() {
    Emit([](auto& sink) {
        sink.OutsideRenderPass();
        sink.PreCopyBarrier();
    });
}

void BufferCacheRuntime::PostCopyBarrier() {
    Emit([](auto& sink) {
        sink.OutsideRenderPass();
        sink.PostCopyBarrier();
    });
}

void BufferCacheRuntime::ClearBuffer(VkBuffer dest_buffer, u32 offset, size_t size, u32 value) {
    if (dest_buffer == VK_NULL_HANDLE) {
        return;
    }
    Emit([&](auto& sink) {
        sink.OutsideRenderPass();
        sink.ClearBuffer(ToHandle(dest_buffer), offset, static_cast<u64>(size), value);
    });
}

void BufferCacheRuntime::FlushStorageWrites() {
    const bool scatter = std::any_of(storage_batch.begin(), storage_batch.end(),
        [](const auto& entry) { return entry.written && !entry.ref.sparse; });
    if (scatter) {
        PreCopyBarrier();
        for (const auto& entry : storage_batch) {
            if (!entry.written || entry.ref.sparse) continue;
            VkDeviceSize source_offset = 0;
            for (const auto& source : entry.sources) {
                const std::array<VideoCommon::BufferCopy, 1> copy{{{
                    .src_offset = static_cast<u64>(source_offset),
                    .dst_offset = static_cast<u64>(source.offset),
                    .size = static_cast<size_t>(source.size),
                }}};
                CopyBuffer(source.handle, entry.ref.handle, copy, false);
                source_offset += source.size;
            }
            multi_range_buffers.Invalidate(entry.key);
        }
        PostCopyBarrier();
    }
    storage_batch.clear();
}

bool BufferCacheRuntime::BindMultiRangeStorageBuffer(u64 key, bool is_written, u32 offset, u32 size) {
    if (grouped_storage) {
        if (multi_range_sources.empty() || !multi_range_total ||
            offset % GetStorageBufferAlignment() || u64{offset} + size > multi_range_total)
            throw Shader::RuntimeError("Invalid grouped storage view");
        auto entry = std::find_if(storage_batch.begin(), storage_batch.end(),
            [&](const auto& candidate) { return candidate.key == key; });
        if (entry == storage_batch.end()) {
            const MultiRangeRef ref = multi_range_buffers.Get(device, scheduler, memory_allocator,
                key, multi_range_sources, multi_range_total);
            if (ref.handle == VK_NULL_HANDLE) throw Shader::RuntimeError("Grouped storage allocation failed");
            storage_batch.push_back({key, ref,
                std::vector<MultiRangeSource>(multi_range_sources.begin(), multi_range_sources.end()), is_written});
            entry = std::prev(storage_batch.end());
            if (!ref.sparse) {
                PreCopyBarrier();
                VkDeviceSize destination_offset = 0;
                for (const auto& source : entry->sources) {
                    const std::array<VideoCommon::BufferCopy, 1> copy{{{
                        .src_offset = static_cast<u64>(source.offset),
                        .dst_offset = static_cast<u64>(destination_offset),
                        .size = static_cast<size_t>(source.size),
                    }}};
                    CopyBuffer(ref.handle, source.handle, copy, false);
                    destination_offset += source.size;
                }
                PostCopyBarrier();
                multi_range_buffers.MarkGathered(key);
            }
        } else {
            entry->written |= is_written;
        }
        guest_descriptor_queue.AddBuffer(entry->ref.handle, entry->ref.address, offset, size);
        return true;
    }

    if (multi_range_sources.empty() || multi_range_total == 0) {
        return false;
    }
    const MultiRangeRef ref = multi_range_buffers.Get(device, scheduler, memory_allocator, key,
                                                     multi_range_sources, multi_range_total);
    if (ref.handle == VK_NULL_HANDLE) {
        return false;
    }
    if (is_written && !ref.sparse) {
        return false;
    }
    if (ref.needs_gather) {
        PreCopyBarrier();
        VkDeviceSize dst_offset = 0;
        for (const MultiRangeSource& source : multi_range_sources) {
            const std::array<VideoCommon::BufferCopy, 1> copy{VideoCommon::BufferCopy{
                .src_offset = u64(source.offset),
                .dst_offset = u64(dst_offset),
                .size = size_t(source.size),
            }};
            CopyBuffer(ref.handle, source.handle, copy, false);
            dst_offset += source.size;
        }
        PostCopyBarrier();
        multi_range_buffers.MarkGathered(key);
    }
    guest_descriptor_queue.AddBuffer(ref.handle, ref.address, 0, ref.size);
    return true;
}

void BufferCacheRuntime::BindIndexBuffer(PrimitiveTopology topology, IndexFormat index_format,
                                         u32 base_vertex, u32 num_indices, VkBuffer buffer,
                                         u32 offset, [[maybe_unused]] u32 size) {
    VkIndexType vk_index_type = MaxwellToVK::IndexFormat(index_format);
    VkDeviceSize vk_offset = offset;
    VkBuffer vk_buffer = buffer;
    if (topology == PrimitiveTopology::Quads || topology == PrimitiveTopology::QuadStrip) {
        vk_index_type = VK_INDEX_TYPE_UINT32;
        // The conversion pass records into the scheduler itself (PD-2 E1: direct): what is staged goes first.
        FlushBeforeDirect(BC::FlushReason::ComputePass);
        std::tie(vk_buffer, vk_offset) =
            quad_index_pass.Assemble(index_format, num_indices, base_vertex, buffer, offset,
                                     topology == PrimitiveTopology::QuadStrip);
    } else if (vk_index_type == VK_INDEX_TYPE_UINT8_EXT && !device.IsExtIndexTypeUint8Supported()) {
        vk_index_type = VK_INDEX_TYPE_UINT16;
        if (uint8_pass) {
            FlushBeforeDirect(BC::FlushReason::ComputePass);
            std::tie(vk_buffer, vk_offset) = uint8_pass->Assemble(num_indices, buffer, offset);
        } else if (device.GetDriverID() == VK_DRIVER_ID_QUALCOMM_PROPRIETARY) {
            ReserveNullBuffer();
            vk_buffer = *null_buffer;
            vk_offset = 0;
        }
    }
    if (vk_buffer == VK_NULL_HANDLE) {
        // Vulkan doesn't support null index buffers. Replace it with our own null buffer.
        ReserveNullBuffer();
        vk_buffer = *null_buffer;
    }
    // docs/draw-path-plan.md 18.2 item 2 (the bind recorded only when it differs from the command buffer's) is decided by
    // CommandExecutor::IndexBind when the bind is recorded. The assembly above, the touch and the synchronization of the
    // caller run every draw.
    const auto vk_index = static_cast<u32>(vk_index_type);
    Emit([&](auto& sink) { sink.IndexBind(ToHandle(vk_buffer), vk_offset, vk_index); });
}

void BufferCacheRuntime::BindQuadIndexBuffer(PrimitiveTopology topology, u32 first, u32 count) {
    if (count == 0) {
        ReserveNullBuffer();
        // Not remembered by the scheduler (draw-path-plan 18.2 item 2). The null buffer is created once and never replaced.
        const u64 null_handle = ToHandle(*null_buffer);
        Emit([&](auto& sink) { sink.IndexBindForget(null_handle, 0, static_cast<u32>(VK_INDEX_TYPE_UINT32)); });
        return;
    }

    QuadIndexBuffer* const table = topology == PrimitiveTopology::Quads       ? quad_array_index_buffer.get()
                                   : topology == PrimitiveTopology::QuadStrip ? static_cast<QuadIndexBuffer*>(
                                                                                    quad_strip_index_buffer.get())
                                                                              : nullptr;
    if (table == nullptr) {
        return;
    }
    if (table->NeedsUpdate(first + count)) {
        // The rebuild finishes the scheduler and records its upload itself (PD-2 E1: direct): what is staged goes first.
        FlushBeforeDirect(BC::FlushReason::QuadIndexTable);
    }
    table->UpdateBuffer(first + count);
    const QuadIndexBuffer::Binding binding = table->BindingFor(first);
    Emit([&](auto& sink) {
        sink.IndexBindForget(ToHandle(binding.buffer), binding.offset, static_cast<u32>(binding.type));
    });
}

void BufferCacheRuntime::BindVertexBuffer(u32 index, VkBuffer buffer, u32 offset, u32 size, u32 stride) {
    if (index >= device.GetMaxVertexInputBindings()) {
        return;
    }
    if (device.IsExtExtendedDynamicStateSupported()) {
        Emit([&](auto& sink) { sink.VertexBufferExt(index, ToHandle(buffer), offset, size, stride); });
    } else {
        if (!device.HasNullDescriptor() && buffer == VK_NULL_HANDLE) {
            ReserveNullBuffer();
            buffer = *null_buffer;
            offset = 0;
        }
        Emit([&](auto& sink) { sink.VertexBuffer(index, ToHandle(buffer), offset); });
    }
}

void BufferCacheRuntime::BindVertexBuffers(VideoCommon::HostBindings<Buffer>& bindings) {
    boost::container::static_vector<u64, VideoCommon::NUM_VERTEX_BUFFERS> buffer_handles(bindings.buffers.size());
    for (u32 i = 0; i < bindings.buffers.size(); ++i) {
        auto handle = bindings.buffers[i]->Handle();
        if (handle == VK_NULL_HANDLE) {
            bindings.offsets[i] = 0;
            bindings.sizes[i] = VK_WHOLE_SIZE;
            if (!device.HasNullDescriptor()) {
                ReserveNullBuffer();
                handle = *null_buffer;
            }
        }
        buffer_handles[i] = ToHandle(handle);
    }
    const u32 device_max = device.GetMaxVertexInputBindings();
    const u32 min_binding = (std::min)(bindings.min_index, device_max);
    const u32 max_binding = (std::min)(bindings.max_index, device_max);
    const u32 binding_count = max_binding - min_binding;
    if (binding_count == 0) {
        return;
    }
    // max_index - min_index is the number of buffers (buffer_cache.h), so binding_count never passes the arrays.
    ASSERT(binding_count <= buffer_handles.size() && binding_count <= bindings.offsets.size() &&
           binding_count <= bindings.sizes.size() && binding_count <= bindings.strides.size());
    const std::span<const u64> handles{buffer_handles.data(), binding_count};
    const std::span<const u64> offsets{bindings.offsets.data(), binding_count};
    if (device.IsExtExtendedDynamicStateSupported()) {
        const std::span<const u64> sizes{bindings.sizes.data(), binding_count};
        const std::span<const u64> strides{bindings.strides.data(), binding_count};
        Emit([&](auto& sink) { sink.VertexBuffersExt(bindings.min_index, handles, offsets, sizes, strides); });
    } else {
        Emit([&](auto& sink) { sink.VertexBuffers(bindings.min_index, handles, offsets); });
    }
}

void BufferCacheRuntime::BindTransformFeedbackBuffer(u32 index, VkBuffer buffer, u32 offset,
                                                     u32 size) {
    if (!device.IsExtTransformFeedbackSupported()) {
        // Already logged in the rasterizer
        return;
    }
    if (buffer == VK_NULL_HANDLE) {
        // Vulkan doesn't support null transform feedback buffers.
        // Replace it with our own null buffer.
        ReserveNullBuffer();
        buffer = *null_buffer;
        offset = 0;
        size = 0;
    }
    Emit([&](auto& sink) { sink.TransformFeedback(index, ToHandle(buffer), offset, size); });
}

void BufferCacheRuntime::BindTransformFeedbackBuffers(VideoCommon::HostBindings<Buffer>& bindings) {
    if (!device.IsExtTransformFeedbackSupported()) {
        // Already logged in the rasterizer
        return;
    }
    boost::container::static_vector<u64, VideoCommon::NUM_VERTEX_BUFFERS> buffer_handles(bindings.buffers.size());
    for (u32 i = 0; i < bindings.buffers.size(); ++i) {
        auto handle = bindings.buffers[i]->Handle();
        if (handle == VK_NULL_HANDLE) {
            ReserveNullBuffer();
            handle = *null_buffer;
            bindings.offsets[i] = 0;
            bindings.sizes[i] = 0;
        }
        buffer_handles[i] = ToHandle(handle);
    }
    ASSERT(bindings.offsets.size() == buffer_handles.size() && bindings.sizes.size() == buffer_handles.size());
    Emit([&](auto& sink) { sink.TransformFeedbacks(buffer_handles, bindings.offsets, bindings.sizes); });
}

void BufferCacheRuntime::ReserveNullBuffer() {
    if (!null_buffer) {
        null_buffer = CreateNullBuffer();
    }
}

vk::Buffer BufferCacheRuntime::CreateNullBuffer() {
    VkBufferCreateInfo create_info{
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .size = 4,
        .usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
                 VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .queueFamilyIndexCount = 0,
        .pQueueFamilyIndices = nullptr,
    };
    if (device.IsExtTransformFeedbackSupported()) {
        create_info.usage |= VK_BUFFER_USAGE_TRANSFORM_FEEDBACK_BUFFER_BIT_EXT;
    }
    if (device.IsBufferDeviceAddressSupported()) {
        create_info.usage |= VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    }
    vk::Buffer ret = memory_allocator.CreateBuffer(create_info, MemoryUsage::DeviceLocal);
    if (device.HasDebuggingToolAttached()) {
        ret.SetObjectNameEXT("Null buffer");
    }

    Emit([handle = ToHandle(*ret)](auto& sink) {
        sink.OutsideRenderPass();
        sink.FillWhole(handle);
    });

    return ret;
}

} // namespace Vulkan
