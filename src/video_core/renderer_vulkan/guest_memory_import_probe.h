// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>

#include "common/common_types.h"

namespace Vulkan {

class Device;
class MemoryAllocator;
class Scheduler;

/// docs/unified-memory-plan.md 4 (UM-0), policy guest_memory_import=probe. Tries to import the emulated physical memory
/// (`backing`, `backing_size` bytes: Common::HostMemory::BackingBasePointer) as a VkBuffer through
/// VK_EXT_external_memory_host, reads 4 KiB of it with the GPU and compares them with the CPU's view, then destroys every
/// object it made. Logs each step with the tag [GuestMemoryImport]. Nothing is used for rendering. Never throws: a failed
/// probe is a log line and the emulator goes on. Call once, from the thread that built the renderer, after the scheduler
/// exists and before the first guest frame.
void RunGuestMemoryImportProbe(const Device& device, MemoryAllocator& memory_allocator, Scheduler& scheduler,
                               const u8* backing, std::size_t backing_size) noexcept;

} // namespace Vulkan
