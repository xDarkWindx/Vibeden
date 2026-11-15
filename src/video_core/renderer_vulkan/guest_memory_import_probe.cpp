// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/unified-memory-plan.md 4 (UM-0). The decisions are in guest_memory_import.h (tested without a driver); this file
// only talks to Vulkan and logs. The exact lines it can print are listed in docs/unified-memory-plan.md 4.1.

#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <exception>
#include <optional>
#include <string>
#include <vector>

#include <fmt/format.h>

#include "common/logging.h"
#include "video_core/renderer_vulkan/guest_memory_import.h"
#include "video_core/renderer_vulkan/guest_memory_import_probe.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/vulkan_common/vk_enum_string_helper.h"
#include "video_core/vulkan_common/vulkan_device.h"
#include "video_core/vulkan_common/vulkan_memory_allocator.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace Vulkan {
namespace {

namespace GMI = GuestMemoryImport;

constexpr std::size_t kCheckBytes = 4096;
constexpr u8 kSentinel = 0xA5;

constexpr VkBufferUsageFlags kImportUsage =
    VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT |
    VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;

const char* HandleTypeName(VkExternalMemoryHandleTypeFlagBits type) {
    return type == VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT ? "HOST_ALLOCATION"
                                                                            : "HOST_MAPPED_FOREIGN_MEMORY";
}

std::string SizeText(u64 bytes) {
    return bytes >= (u64{1} << 30) ? fmt::format("{} GiB", bytes >> 30) : fmt::format("{} MiB", bytes >> 20);
}

/// A buffer and the imported memory bound to it. Destroys the buffer first, then frees the memory.
class ImportedBlock {
public:
    ImportedBlock(const vk::Device& device_, const vk::DeviceDispatch& dld_) : device{*device_}, dld{&dld_} {}
    ImportedBlock(const ImportedBlock&) = delete;
    ImportedBlock& operator=(const ImportedBlock&) = delete;
    ~ImportedBlock() {
        if (buffer) {
            dld->vkDestroyBuffer(device, buffer, nullptr);
        }
        if (memory) {
            dld->vkFreeMemory(device, memory, nullptr);
        }
    }

    VkDevice device;
    const vk::DeviceDispatch* dld;
    VkBuffer buffer{};
    VkDeviceMemory memory{};
};

struct ImportOutcome {
    bool imported{};
    VkResult first_failure{VK_SUCCESS};
};

/// The functional check of step (c): the GPU copies kCheckBytes of the imported buffer into an ordinary host buffer
/// of the emulator, and the bytes are compared with the CPU's view of the same memory. Returns the text for the summary.
std::string ReadBack(MemoryAllocator& memory_allocator, Scheduler& scheduler, VkBuffer imported, const u8* block,
                     std::size_t block_size) {
    // A window with data makes a match meaningful; an all-zero block still checks the path (the target starts as 0xA5).
    std::size_t offset = 0;
    for (std::size_t page = 0; page + kCheckBytes <= block_size; page += kCheckBytes) {
        bool nonzero = false;
        for (std::size_t i = 0; i < kCheckBytes && !nonzero; ++i) {
            nonzero = block[page + i] != 0;
        }
        if (nonzero) {
            offset = page;
            break;
        }
    }
    std::size_t nonzero_bytes = 0;
    for (std::size_t i = 0; i < kCheckBytes; ++i) {
        nonzero_bytes += block[offset + i] != 0 ? 1 : 0;
    }
    const VkBufferCreateInfo ci{
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .size = kCheckBytes,
        .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .queueFamilyIndexCount = 0,
        .pQueueFamilyIndices = nullptr,
    };
    vk::Buffer target = memory_allocator.CreateBuffer(ci, MemoryUsage::Download);
    if (!target.IsHostVisible()) {
        LOG_INFO(Render_Vulkan, "[GuestMemoryImport] read check: the target buffer is not host visible; check skipped");
        return "not_run";
    }
    std::memset(target.Mapped().data(), kSentinel, kCheckBytes);
    target.Flush();

    std::array<u8, kCheckBytes> before{};
    std::memcpy(before.data(), block + offset, kCheckBytes);

    scheduler.RequestOutsideRenderPassOperationContext();
    scheduler.Record([src = imported, dst = *target, offset](vk::CommandBuffer cmdbuf) {
        const VkBufferCopy region{.srcOffset = offset, .dstOffset = 0, .size = kCheckBytes};
        cmdbuf.CopyBuffer(src, dst, region);
        const VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_TRANSFER_WRITE_BIT,
                                      VK_ACCESS_HOST_READ_BIT};
        cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, barrier);
    });
    scheduler.Finish();
    target.Invalidate();

    std::array<u8, kCheckBytes> after{};
    std::memcpy(after.data(), block + offset, kCheckBytes);
    if (before != after) {
        LOG_INFO(Render_Vulkan,
                 "[GuestMemoryImport] read check: the memory changed while the GPU read it (offset {:#x}); inconclusive",
                 offset);
        return "inconclusive";
    }
    const std::size_t diff = GMI::FirstDifference(before.data(), target.Mapped().data(), kCheckBytes);
    if (diff == kCheckBytes) {
        LOG_INFO(Render_Vulkan,
                 "[GuestMemoryImport] read check: GPU read matches ({} bytes at block offset {:#x}, {} of them non-zero)",
                 kCheckBytes, offset, nonzero_bytes);
        return nonzero_bytes != 0 ? "matches" : "matches_all_zero";
    }
    LOG_INFO(Render_Vulkan,
             "[GuestMemoryImport] read check: GPU read differs at byte {} of the window at block offset {:#x} "
             "(CPU {:#04x}, GPU {:#04x})",
             diff, offset, before[diff], target.Mapped()[diff]);
    return fmt::format("differs_at_{}", diff);
}

/// Steps b1 to b6 for one block and one handle type. Leaves the imported block in `block` on success.
ImportOutcome Import(const Device& device, ImportedBlock& block, VkExternalMemoryHandleTypeFlagBits handle_type,
                     const u8* base, u64 size, u64 alignment,
                     const VkPhysicalDeviceMemoryProperties& memory_properties) {
    const char* const type_name = HandleTypeName(handle_type);
    const std::string label = fmt::format("{} {}", type_name, SizeText(size));
    const auto& dld = device.GetDispatchLoader();
    const VkDevice logical = *device.GetLogical();

    if (!GMI::IsImportable(reinterpret_cast<std::uintptr_t>(base), size, alignment)) {
        LOG_INFO(Render_Vulkan,
                 "[GuestMemoryImport] {}: not tried, the pointer {:#x} or the size is not a multiple of the alignment {}",
                 label, reinterpret_cast<std::uintptr_t>(base), alignment);
        return {false, VK_ERROR_INITIALIZATION_FAILED};
    }

    VkMemoryHostPointerPropertiesEXT pointer_properties{};
    pointer_properties.sType = VK_STRUCTURE_TYPE_MEMORY_HOST_POINTER_PROPERTIES_EXT;
    VkResult result = device.GetLogical().GetMemoryHostPointerPropertiesEXT(handle_type, base, pointer_properties);
    if (result != VK_SUCCESS) {
        LOG_INFO(Render_Vulkan, "[GuestMemoryImport] {}: vkGetMemoryHostPointerPropertiesEXT failed: {}", label,
                 string_VkResult(result));
        return {false, result};
    }
    LOG_INFO(Render_Vulkan, "[GuestMemoryImport] {}: vkGetMemoryHostPointerPropertiesEXT memoryTypeBits={:#x}", label,
             pointer_properties.memoryTypeBits);
    std::vector<std::uint32_t> property_flags(memory_properties.memoryTypeCount);
    for (u32 i = 0; i < memory_properties.memoryTypeCount; ++i) {
        property_flags[i] = memory_properties.memoryTypes[i].propertyFlags;
        if ((pointer_properties.memoryTypeBits & (1u << i)) != 0) {
            LOG_INFO(Render_Vulkan, "[GuestMemoryImport] {}:   allowed type {} flags={:#x} heap={} heap_flags={:#x}",
                     label, i, property_flags[i], memory_properties.memoryTypes[i].heapIndex,
                     memory_properties.memoryHeaps[memory_properties.memoryTypes[i].heapIndex].flags);
        }
    }

    const VkExternalMemoryBufferCreateInfo external_ci{
        .sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO,
        .pNext = nullptr,
        .handleTypes = static_cast<VkExternalMemoryHandleTypeFlags>(handle_type),
    };
    const VkBufferCreateInfo buffer_ci{
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .pNext = &external_ci,
        .flags = 0,
        .size = size,
        .usage = kImportUsage,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .queueFamilyIndexCount = 0,
        .pQueueFamilyIndices = nullptr,
    };
    result = dld.vkCreateBuffer(logical, &buffer_ci, nullptr, &block.buffer);
    if (result != VK_SUCCESS) {
        block.buffer = VK_NULL_HANDLE;
        LOG_INFO(Render_Vulkan, "[GuestMemoryImport] {}: vkCreateBuffer failed: {}", label, string_VkResult(result));
        return {false, result};
    }
    const VkMemoryRequirements requirements = device.GetLogical().GetBufferMemoryRequirements(block.buffer);
    LOG_INFO(Render_Vulkan, "[GuestMemoryImport] {}: buffer requirements size={} alignment={} memoryTypeBits={:#x}",
             label, requirements.size, requirements.alignment, requirements.memoryTypeBits);

    const auto type_index =
        GMI::ChooseImportMemoryType(requirements.memoryTypeBits, pointer_properties.memoryTypeBits, property_flags);
    if (!type_index) {
        LOG_INFO(Render_Vulkan,
                 "[GuestMemoryImport] {}: no memory type is allowed by both the buffer ({:#x}) and the pointer ({:#x})",
                 label, requirements.memoryTypeBits, pointer_properties.memoryTypeBits);
        return {false, VK_ERROR_FEATURE_NOT_PRESENT};
    }
    if (requirements.size != size) {
        // The import takes exactly the block; a padded requirement is reported and tried anyway with the block size.
        LOG_INFO(Render_Vulkan, "[GuestMemoryImport] {}: the buffer requires {} bytes, the block is {}", label,
                 requirements.size, size);
    }

    const VkImportMemoryHostPointerInfoEXT import_info{
        .sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_HOST_POINTER_INFO_EXT,
        .pNext = nullptr,
        .handleType = handle_type,
        .pHostPointer = const_cast<u8*>(base),
    };
    const VkMemoryAllocateInfo allocate_info{
        .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .pNext = &import_info,
        .allocationSize = size,
        .memoryTypeIndex = *type_index,
    };
    result = dld.vkAllocateMemory(logical, &allocate_info, nullptr, &block.memory);
    if (result != VK_SUCCESS) {
        block.memory = VK_NULL_HANDLE;
        LOG_INFO(Render_Vulkan, "[GuestMemoryImport] {}: vkAllocateMemory (import) into type {} failed: {}", label,
                 *type_index, string_VkResult(result));
        return {false, result};
    }
    result = dld.vkBindBufferMemory(logical, block.buffer, block.memory, 0);
    if (result != VK_SUCCESS) {
        LOG_INFO(Render_Vulkan, "[GuestMemoryImport] {}: vkBindBufferMemory failed: {}", label, string_VkResult(result));
        return {false, result};
    }
    LOG_INFO(Render_Vulkan, "[GuestMemoryImport] {}: imported and bound as a VkBuffer (memory type {}, flags={:#x})",
             label, *type_index, property_flags[*type_index]);
    return {true, VK_SUCCESS};
}

void Probe(const Device& device, MemoryAllocator& memory_allocator, Scheduler& scheduler, const u8* backing,
           std::size_t backing_size) {
    if (!device.IsExternalMemoryHostEnabled()) {
        LOG_INFO(Render_Vulkan,
                 "[GuestMemoryImport] VK_EXT_external_memory_host is not offered by the device; the probe stops here");
        return;
    }
    if (backing == nullptr || backing_size == 0) {
        LOG_INFO(Render_Vulkan, "[GuestMemoryImport] the emulated physical memory has no backing; the probe stops here");
        return;
    }
    const u64 alignment = device.MinImportedHostPointerAlignment();
    const auto base_value = reinterpret_cast<std::uintptr_t>(backing);
    LOG_INFO(Render_Vulkan,
             "[GuestMemoryImport] VK_EXT_external_memory_host enabled; minImportedHostPointerAlignment={}; backing "
             "base={:#x} (aligned to {}), size={}",
             alignment, base_value, base_value & (~base_value + 1), SizeText(backing_size));

    const VkPhysicalDeviceMemoryProperties memory_properties = device.GetPhysical().GetMemoryProperties().memoryProperties;

    std::array<u64, 2> largest{};
    bool smallest_host_allocation_ok = false;
    std::string read_result = "not_run";
    const std::array handle_types{VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT,
                                  VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_MAPPED_FOREIGN_MEMORY_BIT_EXT};
    for (std::size_t t = 0; t < handle_types.size(); ++t) {
        if (t == 1 && smallest_host_allocation_ok) {
            break; // the foreign-memory type is tried only when the first type fails for the smallest block
        }
        for (const u64 size : GMI::kBlockSizes) {
            if (size > backing_size) {
                LOG_INFO(Render_Vulkan, "[GuestMemoryImport] {} {}: skipped, larger than the backing",
                         HandleTypeName(handle_types[t]), SizeText(size));
                continue;
            }
            const auto start = std::chrono::steady_clock::now();
            ImportedBlock block{device.GetLogical(), device.GetDispatchLoader()};
            const ImportOutcome outcome = Import(device, block, handle_types[t], backing, size, alignment, memory_properties);
            const auto elapsed_us =
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count();
            LOG_INFO(Render_Vulkan, "[GuestMemoryImport] {} {}: {} in {} us", HandleTypeName(handle_types[t]),
                     SizeText(size), outcome.imported ? "ok" : "failed", elapsed_us);
            if (outcome.imported) {
                largest[t] = size;
                if (t == 0 && size == GMI::kBlockSizes[0]) {
                    smallest_host_allocation_ok = true;
                }
                if (size == GMI::kBlockSizes[0] && read_result == "not_run") {
                    read_result = ReadBack(memory_allocator, scheduler, block.buffer, backing, size);
                }
            }
            // `block` goes out of scope here: buffer destroyed, then the memory freed, before the next size.
        }
    }
    LOG_INFO(Render_Vulkan,
             "[GuestMemoryImport] summary: extension=yes alignment={} largest_host_allocation={} "
             "largest_mapped_foreign={} gpu_read={}",
             alignment, largest[0] != 0 ? SizeText(largest[0]) : "none",
             largest[1] != 0 ? SizeText(largest[1]) : "none", read_result);
}

} // namespace

void RunGuestMemoryImportProbe(const Device& device, MemoryAllocator& memory_allocator, Scheduler& scheduler,
                               const u8* backing, std::size_t backing_size) noexcept {
    try {
        Probe(device, memory_allocator, scheduler, backing, backing_size);
    } catch (const vk::Exception& exception) {
        LOG_ERROR(Render_Vulkan, "[GuestMemoryImport] the probe stopped by a Vulkan error: {}", exception.what());
    } catch (const std::exception& exception) {
        LOG_ERROR(Render_Vulkan, "[GuestMemoryImport] the probe stopped by an exception: {}", exception.what());
    } catch (...) {
        LOG_ERROR(Render_Vulkan, "[GuestMemoryImport] the probe stopped by an unknown exception");
    }
}

} // namespace Vulkan
