// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2015 Citra Emulator Project
// SPDX-FileCopyrightText: 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <span>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#include <boost/container/small_vector.hpp>

#include "common/assert.h"
#include "common/atomic_ops.h"
#include "common/common_types.h"
#include "common/heap_tracker.h"
#include "common/log_budget.h"
#include "common/logging.h"
#include "common/page_table.h"
#include "common/scope_exit.h"
#include "common/settings.h"
#include "common/swap.h"
#include "core/core.h"
#include "core/arm/arm_interface.h"
#include "core/device_memory.h"
#include "core/gpu_dirty_memory_manager.h"
#include "core/hardware_properties.h"
#include "core/hle/kernel/k_page_table.h"
#include "core/hle/kernel/k_process.h"
#include "core/landing_write_gate.h"
#include "core/memory.h"
#include "core/policy_registry.h"
#include "core/read_trap_pages.h"
#include "core/virtual_address_range.h"
#include "video_core/back_thread_stats.h"
#include "video_core/list_diag.h"
#include "video_core/gpu.h"
#include "video_core/buffer_cache/buffer_write_states.h"
#include "video_core/buffer_cache/held_write_mirror.h"
#include "video_core/draw_shortcuts.h"
#include "video_core/gpu_written_list.h"
#include "video_core/host1x/gpu_device_memory_manager.h"
#include "video_core/host1x/host1x.h"
#include "video_core/rasterizer_download_area.h"

namespace Core::Memory {

static inline bool AddressSpaceContains(const Common::PageTable& table, const Common::ProcessAddress addr, const std::size_t size) {
    const Common::ProcessAddress max_addr = 1ULL << table.GetAddressSpaceBits();
    return addr + size >= addr && addr + size <= max_addr;
}

// A guest spinning on a bad pointer reads or writes unmapped memory tens of thousands of times a
// second, one ERROR line each (xLichx 528dae4b: a 101 MB log). One budget per direction, shared by
// every access size: the first 64 of a session, then every power of two, with the total.
static Common::LogBudget unmapped_read_budget{64};
static Common::LogBudget unmapped_write_budget{64};

struct ThreadLandingGateState {
    u32 depth{0};
    std::size_t slot{Core::LandingWriteGate::kSharedSlot};
    bool sys_core_locked{false};
};
thread_local ThreadLandingGateState thread_landing_gate{};

// Implementation class used to keep the specifics of the memory subsystem hidden
// from outside classes. This also allows modification to the internals of the memory
// subsystem without needing to rebuild all files that make use of the memory interface.
struct Memory::Impl {
    explicit Impl(Core::System& system_) : system{system_} {}

    void SetCurrentPageTable(Kernel::KProcess& process) {
        current_page_table = &process.GetPageTable().GetImpl();

        if (process.IsApplication() && Settings::IsFastmemEnabled()) {
            current_page_table->fastmem_arena = system.DeviceMemory().buffer.VirtualBasePointer();
        } else {
            current_page_table->fastmem_arena = nullptr;
        }

#ifdef __ANDROID__
        heap_tracker.emplace(system.DeviceMemory().buffer);
        host_buffer = std::addressof(*heap_tracker);
#else
        host_buffer = std::addressof(system.DeviceMemory().buffer);
#endif
        const bool vulkan =
            Settings::values.renderer_backend.GetValue() == Settings::RendererBackend::Vulkan;
        const auto& session = Core::Policy::Session();
        {
            const char* val = std::getenv("EDEN_STORE_MEMO");
            store_memo_enabled = val == nullptr || val[0] != '0';
            LOG_INFO(HW_Memory, "[StoreMemo] EDEN_STORE_MEMO={} (per-core held-grain skip)",
                     store_memo_enabled ? "on" : "off");
        }
        read_traps_policy = Core::Policy::NativeReadBackTraps(
            Core::Policy::NativeReadBackOnBackend(session.native_read_back, vulkan));
        buffer_notice_self =
            vulkan && session.cpu_write_buffer_notice == Core::Policy::CpuWriteBufferNotice::Self;
        // docs/critical-path-study.md 10.168 item 1 (GR-B1): one bit per page of this process's address space, fresh
        // storage (10.177 GR-D6: no memset over atomics). Before the process runs: no reader and no arm yet.
        if (read_traps_policy) {
            read_trap_pages.Reset(u64{1} << (current_page_table->GetAddressSpaceBits() - YUZU_PAGEBITS));
        }
        // docs/critical-path-study.md 10.164 (GR1), 10.231, 10.234 (GR2-B2): the protection in effect (TextureCache
        // and RasterizerVulkan decide with the same call), said once per process.
        const auto requested = static_cast<ReadTraps::Protection>(session.guest_read_protection);
        const bool reactive_flushing = Settings::values.use_reactive_flushing.GetValue();
        const bool fastmem = current_page_table != nullptr && current_page_table->fastmem_arena != nullptr;
        const bool nce = Settings::values.cpu_backend.GetValue() == Settings::CpuBackend::Nce;
        const ReadTraps::EffectiveProtection effective = ReadTraps::DecideProtection(
            requested, read_traps_policy, reactive_flushing, vulkan, fastmem, nce);
        guest_read_protection = effective.mode;
        owner_fallback_no_fastmem =
            requested == ReadTraps::Protection::Owner && effective.fallback == ReadTraps::ProtectionFallback::NoFastmem;
        LogGuestReadProtection(requested, effective);
    }

    /// docs/critical-path-study.md 10.164, 10.231, 10.234: what the protection of guest reads runs as, and why when it
    /// is not the mode asked for.
    void LogGuestReadProtection(ReadTraps::Protection requested, ReadTraps::EffectiveProtection effective) {
        constexpr std::array<const char*, 3> names{"blanket", "owner", "verify"};
        const char* const asked = names[static_cast<size_t>(requested)];
        if (effective.mode == ReadTraps::Protection::Owner) {
            VideoCommon::BackStats::shared.guest_read_owner_active.store(true, std::memory_order_relaxed);
            LOG_INFO(HW_Memory,
                     "[GuestReadProtection] guest_read_protection=owner: only guest pages with a GPU owner trap reads "
                     "(map of {} guest pages; buffer and image owners drop read permission, post-flush "
                     "generation-checked disarm restores read; line \"Guest read protection\")",
                     read_trap_pages.PageCount());
            return;
        }
        if (effective.mode == ReadTraps::Protection::Verify) {
            VideoCommon::BackStats::shared.guest_read_verify_active.store(true, std::memory_order_relaxed);
            LOG_INFO(HW_Memory,
                     "[GuestReadProtection] guest_read_protection=verify: every read of a cached page traps (the blanket "
                     "protection of reactive flushing); buffer and image owners arm a map of {} guest pages in shadow, "
                     "reads disarm it, and each flush a read finds is compared with it (disagree must be 0; line "
                     "\"Guest read protection\")",
                     read_trap_pages.PageCount());
            return;
        }
        if (effective.fallback == ReadTraps::ProtectionFallback::None) {
            LOG_INFO(HW_Memory, "[GuestReadProtection] guest_read_protection=blanket: every read of a cached page traps{}",
                     !read_traps_policy                                   ? ""
                     : Settings::values.use_reactive_flushing.GetValue() ? " (reactive flushing)"
                                                                          : " unless selective read traps leave it "
                                                                            "unarmed (reactive flushing off)");
            return;
        }
        const char* reason = "";
        switch (effective.fallback) {
        case ReadTraps::ProtectionFallback::NonVulkanBackend:
            reason = "non-Vulkan backend runs native_read_back as fence (critical-path-study.md 10.234 GR2-B2)";
            break;
        case ReadTraps::ProtectionFallback::NoReadTraps:
            reason = "native_read_back=fence arms no read trap (critical-path-study.md 10.168 GR-B3)";
            break;
        case ReadTraps::ProtectionFallback::ReactiveFlushingOff:
            reason = "reactive flushing is off: the selective read traps of before run, with no blanket protection to "
                     "keep or compare against";
            break;
        case ReadTraps::ProtectionFallback::Nce:
            reason = "NCE takes every fault as a write (critical-path-study.md 10.231, 10.234 GR2-B2)";
            break;
        case ReadTraps::ProtectionFallback::NoFastmem:
            reason = "no fastmem arena on this process: every cached read is a callback (critical-path-study.md 10.231, "
                     "10.234 GR2-B2)";
            break;
        case ReadTraps::ProtectionFallback::None:
            break;
        }
        LOG_WARNING(HW_Memory, "[GuestReadProtection] guest_read_protection={} asked, running blanket: {}", asked, reason);
    }

    void MapMemoryRegion(Common::PageTable& page_table, Common::ProcessAddress base, u64 size,
                         Common::PhysicalAddress target, Common::MemoryPermission perms,
                         bool separate_heap) {
        ASSERT_MSG((size & YUZU_PAGEMASK) == 0, "non-page aligned size: {:016X}", size);
        ASSERT_MSG((base & YUZU_PAGEMASK) == 0, "non-page aligned base: {:016X}", GetInteger(base));
        ASSERT_MSG(target >= DramMemoryMap::Base, "Out of bounds target: {:016X}",
                   GetInteger(target));
        MapPages(page_table, base / YUZU_PAGESIZE, size / YUZU_PAGESIZE, target,
                 Common::PageType::Memory);

        if (current_page_table->fastmem_arena) {
            host_buffer->Map(GetInteger(base), GetInteger(target) - DramMemoryMap::Base, size, perms, separate_heap);
        }
    }

    void UnmapRegion(Common::PageTable& page_table, Common::ProcessAddress base, u64 size,
                     bool separate_heap) {
        ASSERT_MSG((size & YUZU_PAGEMASK) == 0, "non-page aligned size: {:016X}", size);
        ASSERT_MSG((base & YUZU_PAGEMASK) == 0, "non-page aligned base: {:016X}", GetInteger(base));
        MapPages(page_table, base / YUZU_PAGESIZE, size / YUZU_PAGESIZE, 0,
                 Common::PageType::Unmapped);

        if (&page_table == current_page_table) {
            // docs/critical-path-study.md 10.168 GR-B4, 10.231: after entries became Unmapped and before host Unmap,
            // drain any concurrent Arm/Disarm under read_trap_mutex.
            ClearReadTrapPages(GetInteger(base) >> YUZU_PAGEBITS, (GetInteger(base) + size) >> YUZU_PAGEBITS);
        }
        if (current_page_table->fastmem_arena) {
            host_buffer->Unmap(GetInteger(base), size, separate_heap);
        }
    }

    void ProtectRegion(Common::PageTable& page_table, VAddr vaddr, u64 size,
                       Common::MemoryPermission perms) {
        ASSERT_MSG((size & YUZU_PAGEMASK) == 0, "non-page aligned size: {:016X}", size);
        ASSERT_MSG((vaddr & YUZU_PAGEMASK) == 0, "non-page aligned base: {:016X}", vaddr);

        if (!current_page_table->fastmem_arena) {
            return;
        }

        u64 protect_bytes = 0, protect_begin = 0;

        current_page_table->entries.CommitRegion(vaddr >> YUZU_PAGEBITS, (vaddr + size) >> YUZU_PAGEBITS);
        for (u64 addr = vaddr; addr < vaddr + size; addr += YUZU_PAGESIZE) {
            const Common::PageType page_type = current_page_table->entries.GetUnchecked(addr >> YUZU_PAGEBITS).Type();
            switch (page_type) {
            case Common::PageType::RasterizerCachedMemory:
                if (protect_bytes > 0) {
                    host_buffer->Protect(protect_begin, protect_bytes, perms);
                    protect_bytes = 0;
                }
                break;
            default:
                if (protect_bytes == 0)
                    protect_begin = addr;
                protect_bytes += YUZU_PAGESIZE;
            }
        }

        if (protect_bytes > 0) {
            host_buffer->Protect(protect_begin, protect_bytes, perms);
        }
    }

    [[nodiscard]] u8* GetPointerFromRasterizerCachedMemory(u64 vaddr) const {
        if (u64 paddr = current_page_table->entries[vaddr >> YUZU_PAGEBITS].Pointer(true); paddr)
            return reinterpret_cast<u8*>(paddr) + vaddr;
        return {};
    }

    [[nodiscard]] u8* GetPointerFromDebugMemory(u64 vaddr) const {
        if (u64 paddr = current_page_table->entries[vaddr >> YUZU_PAGEBITS].Pointer(true); paddr)
            return reinterpret_cast<u8*>(paddr) + vaddr;
        return {};
    }

    u8 Read8(const Common::ProcessAddress addr) {
        return Read<u8>(addr);
    }

    u16 Read16(const Common::ProcessAddress addr) {
        if ((addr & 1) == 0) {
            return Read<u16_le>(addr);
        } else {
            const u32 a{Read<u8>(addr)};
            const u32 b{Read<u8>(addr + sizeof(u8))};
            return static_cast<u16>((b << 8) | a);
        }
    }

    u32 Read32(const Common::ProcessAddress addr) {
        if ((addr & 3) == 0) {
            return Read<u32_le>(addr);
        } else {
            const u32 a{Read16(addr)};
            const u32 b{Read16(addr + sizeof(u16))};
            return (b << 16) | a;
        }
    }

    bool Read32Acquire(const Common::ProcessAddress addr, u32& value) {
        value = 0;
        if (!current_page_table || (addr & 3) != 0) {
            return false;
        }
        auto* pointer = GetPointerImpl(GetInteger(addr), [] {}, [&] {
            if (ReadAsksRasterizer(GetInteger(addr), sizeof(u32), ReadTraps::ReadSite::Acquire)) {
                HandleRasterizerDownload(GetInteger(addr), sizeof(u32));
            }
        });
        if (!pointer) {
            return false;
        }
        u32_le actual{};
        static_cast<void>(Common::AtomicCompareAndSwap(reinterpret_cast<u32_le*>(pointer),
                                                     u32_le{0}, u32_le{0}, actual));
        value = actual;
        return true;
    }

    u64 Read64(const Common::ProcessAddress addr) {
        if ((addr & 7) == 0) {
            return Read<u64_le>(addr);
        } else {
            const u32 a{Read32(addr)};
            const u32 b{Read32(addr + sizeof(u32))};
            return (static_cast<u64>(b) << 32) | a;
        }
    }

    void Write8(const Common::ProcessAddress addr, const u8 data) {
        Write<u8>(addr, data);
    }

    void Write16(const Common::ProcessAddress addr, const u16 data) {
        if ((addr & 1) == 0) {
            Write<u16_le>(addr, data);
        } else {
            Write<u8>(addr, static_cast<u8>(data));
            Write<u8>(addr + sizeof(u8), static_cast<u8>(data >> 8));
        }
    }

    void Write32(const Common::ProcessAddress addr, const u32 data) {
        if ((addr & 3) == 0) {
            Write<u32_le>(addr, data);
        } else {
            Write16(addr, static_cast<u16>(data));
            Write16(addr + sizeof(u16), static_cast<u16>(data >> 16));
        }
    }

    void Write64(const Common::ProcessAddress addr, const u64 data) {
        if ((addr & 7) == 0) {
            Write<u64_le>(addr, data);
        } else {
            Write32(addr, static_cast<u32>(data));
            Write32(addr + sizeof(u32), static_cast<u32>(data >> 32));
        }
    }

    bool WriteExclusive8(const Common::ProcessAddress addr, const u8 data, const u8 expected) {
        return WriteExclusive<u8>(addr, data, expected);
    }

    bool WriteExclusive16(const Common::ProcessAddress addr, const u16 data, const u16 expected) {
        return WriteExclusive<u16_le>(addr, data, expected);
    }

    bool WriteExclusive32(const Common::ProcessAddress addr, const u32 data, const u32 expected) {
        return WriteExclusive<u32_le>(addr, data, expected);
    }

    bool WriteExclusive64(const Common::ProcessAddress addr, const u64 data, const u64 expected) {
        return WriteExclusive<u64_le>(addr, data, expected);
    }

    std::string ReadCString(Common::ProcessAddress vaddr, std::size_t max_length) {
        std::string string;
        string.reserve(max_length);
        for (std::size_t i = 0; i < max_length; ++i) {
            const char c = Read<s8>(vaddr);
            if (c == '\0') {
                break;
            }
            string.push_back(c);
            ++vaddr;
        }
        string.shrink_to_fit();
        return string;
    }

    template<typename F1, typename F2, typename F3>
    inline bool WalkBlock(const Common::ProcessAddress addr, const std::size_t size, F1&& on_unmapped, F2&& on_memory, F3&& on_rasterizer) {
        std::size_t offset = 0;
        if (!AddressSpaceContains(*current_page_table, addr, size)) {
            on_unmapped(offset, size, addr);
            return false;
        }
        std::size_t remaining_size = size;
        std::size_t page_index = addr >> YUZU_PAGEBITS;
        std::size_t page_offset = addr & YUZU_PAGEMASK;
        bool user_accessible = true;

        current_page_table->entries.CommitRegion(page_index, page_index + (size >> YUZU_PAGEBITS) + 1);
        while (remaining_size != 0) {
            const std::size_t copy_amount = (std::min)(std::size_t(YUZU_PAGESIZE) - page_offset, remaining_size);
            const auto current_vaddr = u64((page_index << YUZU_PAGEBITS) + page_offset);
            const auto [pointer, type, _] = current_page_table->entries.GetUnchecked(page_index).PointerTypeBlock();
            switch (type) {
            case Common::PageType::Unmapped: {
                user_accessible = false;
                on_unmapped(offset, copy_amount, current_vaddr);
                break;
            }
            case Common::PageType::Memory: {
                u8* mem_ptr = reinterpret_cast<u8*>(pointer + page_offset + (page_index << YUZU_PAGEBITS));
                on_memory(offset, copy_amount, mem_ptr);
                break;
            }
            case Common::PageType::DebugMemory: {
                u8* const mem_ptr = GetPointerFromDebugMemory(current_vaddr);
                on_memory(offset, copy_amount, mem_ptr);
                break;
            }
            case Common::PageType::RasterizerCachedMemory: {
                u8* const host_ptr = GetPointerFromRasterizerCachedMemory(current_vaddr);
                on_rasterizer(current_vaddr, offset, copy_amount, host_ptr);
                break;
            }
            default:
                UNREACHABLE();
            }
            page_index++;
            page_offset = 0;
            offset += copy_amount;
            remaining_size -= copy_amount;
        }
        return user_accessible;
    }

    bool ReadBlockImpl(const Common::ProcessAddress addr, void* buffer, const std::size_t size, bool unsafe) {
        return WalkBlock(addr, size,
        [addr, size, &buffer](const std::size_t offset, const std::size_t copy_amount, const Common::ProcessAddress current_vaddr) {
            LOG_ERROR(HW_Memory, "Unmapped @ {:#016x} (start address = {:#016x}, size = {})", GetInteger(current_vaddr), GetInteger(addr), size);
            std::memset(reinterpret_cast<u8*>(buffer) + offset, 0, copy_amount);
        },
        [&](const std::size_t offset, const std::size_t copy_amount, const u8* const ptr) {
            std::memcpy(reinterpret_cast<u8*>(buffer) + offset, ptr, copy_amount);
        },
        [&](const Common::ProcessAddress current_vaddr, const std::size_t offset, const std::size_t copy_amount, const u8* const ptr) {
            if (!unsafe &&
                ReadAsksRasterizer(GetInteger(current_vaddr), copy_amount, ReadTraps::ReadSite::Block)) {
                HandleRasterizerDownload(GetInteger(current_vaddr), copy_amount);
            }
            std::memcpy(reinterpret_cast<u8*>(buffer) + offset, ptr, copy_amount);
        });
    }

    [[nodiscard]] inline const u8* GetSpan(const VAddr addr, const std::size_t size) const noexcept {
        return (current_page_table->entries[addr >> YUZU_PAGEBITS].Block() == current_page_table->entries[(addr + size) >> YUZU_PAGEBITS].Block()) ? GetPointerSilent(addr) : nullptr;
    }
    [[nodiscard]] inline u8* GetSpan(const VAddr addr, const std::size_t size) noexcept {
        return (current_page_table->entries[addr >> YUZU_PAGEBITS].Block() == current_page_table->entries[(addr + size) >> YUZU_PAGEBITS].Block()) ? GetPointerSilent(addr) : nullptr;
    }

    bool WriteBlockImpl(const Common::ProcessAddress addr, const void* buffer, const std::size_t size, bool unsafe) {
        return WalkBlock(addr, size,
        [addr, size](const std::size_t offset, const std::size_t copy_amount, const Common::ProcessAddress current_vaddr) {
            LOG_ERROR(HW_Memory, "Unmapped @ {:#016x} (start address = {:#016x}, size = {})", GetInteger(current_vaddr), GetInteger(addr), size);
        },
        [&](const std::size_t offset, const std::size_t copy_amount, u8* const ptr) {
            std::memcpy(ptr, reinterpret_cast<u8 const*>(buffer) + offset, copy_amount);
        },
        [&](const Common::ProcessAddress current_vaddr, const std::size_t offset, const std::size_t copy_amount, u8* const ptr) {
            if (!unsafe) {
                HandleRasterizerWrite(GetInteger(current_vaddr), copy_amount, VideoCommon::BackStats::DirtySource::WriteBlock);
            }
            std::memcpy(ptr, reinterpret_cast<u8 const*>(buffer) + offset, copy_amount);
            if (!unsafe) {
                CompleteRasterizerWrite();
            }
        });
    }

    bool ZeroBlock(const Common::ProcessAddress addr, const std::size_t size) {
        return WalkBlock(addr, size,
        [addr, size](const std::size_t offset, const std::size_t copy_amount, const Common::ProcessAddress current_vaddr) {
            LOG_ERROR(HW_Memory, "Unmapped @ {:#016x} (start address = {:#016x}, size = {})", GetInteger(current_vaddr), GetInteger(addr), size);
        },
        [=](const std::size_t offset, const std::size_t copy_amount, u8* const ptr) {
            std::memset(ptr, 0, copy_amount);
        },
        [&](const Common::ProcessAddress current_vaddr, const std::size_t offset, const std::size_t copy_amount, u8* const ptr) {
            HandleRasterizerWrite(GetInteger(current_vaddr), copy_amount, VideoCommon::BackStats::DirtySource::ZeroBlock);
            std::memset(ptr, 0, copy_amount);
            CompleteRasterizerWrite();
        });
    }

    bool CopyBlock(Common::ProcessAddress dest_addr, Common::ProcessAddress src_addr, const std::size_t size) {
        // The walk is over the source: each callback reads `ptr` (and downloads cached pages) and writes the destination
        // at the same offset. Walking dest_addr copied the destination onto itself (inherited from yuzu).
        return WalkBlock(src_addr, size,
        [&](const std::size_t offset, const std::size_t copy_amount, const Common::ProcessAddress current_vaddr) {
            LOG_ERROR(HW_Memory, "Unmapped @ {:#016x} (start address = {:#016x}, size = {})", GetInteger(current_vaddr), GetInteger(src_addr), size);
            ZeroBlock(dest_addr + offset, copy_amount);
        },
        [&](const std::size_t offset, const std::size_t copy_amount, const u8* const ptr) {
            WriteBlockImpl(dest_addr + offset, ptr, copy_amount, false);
        },
        [&](const Common::ProcessAddress current_vaddr, const std::size_t offset, const std::size_t copy_amount, u8* const ptr) {
            if (ReadAsksRasterizer(GetInteger(current_vaddr), copy_amount, ReadTraps::ReadSite::Copy)) {
                HandleRasterizerDownload(GetInteger(current_vaddr), copy_amount);
            }
            WriteBlockImpl(dest_addr + offset, ptr, copy_amount, false);
        });
    }

    template <typename Callback>
    Result PerformCacheOperation(Common::ProcessAddress dest_addr, std::size_t size, Callback&& cb) {
        bool had_unmapped = false;
        WalkBlock(dest_addr, size,
            [&](const std::size_t offset, const std::size_t copy_amount, const Common::ProcessAddress current_vaddr) {
                LOG_ERROR(HW_Memory, "Unmapped @ {:#018X}", GetInteger(current_vaddr));
                had_unmapped = true;
            },
            [](const std::size_t offset, const std::size_t copy_amount, u8* const host_ptr) {},
            [&](const Common::ProcessAddress current_vaddr, const std::size_t offset, const std::size_t copy_amount, u8* const host_ptr) { cb(current_vaddr, offset, copy_amount); }
        );
        return had_unmapped ? Kernel::ResultInvalidCurrentMemory : ResultSuccess;
    }

    Result InvalidateDataCache(Common::ProcessAddress dest_addr, std::size_t size) {
        auto on_rasterizer = [&](const Common::ProcessAddress current_vaddr, const std::size_t offset, const std::size_t block_size) {
            // dc ivac: Invalidate to point of coherency
            // GPU flush -> CPU invalidate
            if (ReadAsksRasterizer(GetInteger(current_vaddr), block_size, ReadTraps::ReadSite::CacheInvalidate)) {
                HandleRasterizerDownload(GetInteger(current_vaddr), block_size);
            }
        };
        return PerformCacheOperation(dest_addr, size, on_rasterizer);
    }

    Result StoreDataCache(Common::ProcessAddress dest_addr, std::size_t size) {
        auto on_rasterizer = [&](const Common::ProcessAddress current_vaddr, const std::size_t offset, const std::size_t block_size) {
            // dc cvac: Store to point of coherency
            // CPU flush -> GPU invalidate
            HandleRasterizerWrite(GetInteger(current_vaddr), block_size, VideoCommon::BackStats::DirtySource::CacheOp);
            CompleteRasterizerWrite(); // the stores came before this notice
        };
        return PerformCacheOperation(dest_addr, size, on_rasterizer);
    }

    Result FlushDataCache(Common::ProcessAddress dest_addr, std::size_t size) {
        auto on_rasterizer = [&](const Common::ProcessAddress current_vaddr, const std::size_t offset, const std::size_t block_size) {
            // dc civac: Store to point of coherency, and invalidate from cache
            // CPU flush -> GPU invalidate
            HandleRasterizerWrite(GetInteger(current_vaddr), block_size, VideoCommon::BackStats::DirtySource::CacheOp);
            CompleteRasterizerWrite(); // the stores came before this notice
        };
        return PerformCacheOperation(dest_addr, size, on_rasterizer);
    }

    void MarkRegionDebug(u64 vaddr, u64 size, bool debug) {
        if (vaddr == 0 || !AddressSpaceContains(*current_page_table, vaddr, size)) {
            return;
        }

        if (current_page_table->fastmem_arena) {
            const auto perm{debug ? Common::MemoryPermission{}
                                  : Common::MemoryPermission::ReadWrite};
            host_buffer->Protect(vaddr, size, perm);
        }

        // Iterate over a contiguous CPU address space, marking/unmarking the region.
        // The region is at a granularity of CPU pages.

        const u64 num_pages = ((vaddr + size - 1) >> YUZU_PAGEBITS) - (vaddr >> YUZU_PAGEBITS) + 1;

        current_page_table->entries.CommitRegion(vaddr >> YUZU_PAGEBITS, (vaddr >> YUZU_PAGEBITS) + num_pages);
        for (u64 i = 0; i < num_pages; ++i, vaddr += YUZU_PAGESIZE) {
            auto& entry = current_page_table->entries.GetUnchecked(vaddr >> YUZU_PAGEBITS);
            const auto [pointer, type, block] = entry.PointerTypeBlock(true);
            if (debug) {
                // Switch page type to debug if now debug
                switch (type) {
                case Common::PageType::Unmapped:
                    ASSERT(false && "Attempted to mark unmapped pages as debug");
                    break;
                case Common::PageType::RasterizerCachedMemory:
                case Common::PageType::DebugMemory:
                    // Page is already marked.
                    break;
                case Common::PageType::Memory:
                    entry.MarkDebug(pointer, block);
                    break;
                default:
                    UNREACHABLE();
                }
            } else {
                // Switch page type to non-debug if now non-debug
                switch (type) {
                case Common::PageType::Unmapped:
                    ASSERT(false && "Attempted to mark unmapped pages as non-debug");
                    break;
                case Common::PageType::RasterizerCachedMemory:
                case Common::PageType::Memory:
                    // Don't mess with already non-debug or rasterizer memory.
                    break;
                case Common::PageType::DebugMemory: {
                    entry.Store(false, Common::PageType::Memory, block, pointer);
                    break;
                }
                default:
                    UNREACHABLE();
                }
            }
        }
    }

    void RasterizerMarkRegionCached(u64 vaddr, u64 size, bool cached) {
        if (vaddr == 0 || !AddressSpaceContains(*current_page_table, vaddr, size)) {
            return;
        }

        const u64 first_page = vaddr >> YUZU_PAGEBITS;
        const u64 num_pages = ((vaddr + size - 1) >> YUZU_PAGEBITS) - first_page + 1;
        current_page_table->entries.CommitRegion(first_page, first_page + num_pages);

        if (cached) {
            // Find the tight sub-range of pages actually transitioning into RasterizerCachedMemory.
            // Overlapping GPU regions frequently re-mark already-cached pages; skipping VirtualProtect
            // when no page changes avoids redundant NtProtectVirtualMemory syscalls and TLB shootdowns.
            u64 dirty_first = num_pages;
            u64 dirty_last = 0;
            for (u64 i = 0; i < num_pages; ++i) {
                const Common::PageType page_type =
                    current_page_table->entries.GetUnchecked(first_page + i).Type();
                if (page_type == Common::PageType::Memory || page_type == Common::PageType::DebugMemory) {
                    if (dirty_first == num_pages) {
                        dirty_first = i;
                    }
                    dirty_last = i;
                }
            }
            if (dirty_first == num_pages) {
                return;
            }
            if (current_page_table->fastmem_arena) {
                Common::MemoryPermission perm{};
                if (!Settings::values.use_reactive_flushing.GetValue() || SelectiveReadTraps()) {
                    perm |= Common::MemoryPermission::Read;
                }
                const u64 protect_vaddr = (first_page + dirty_first) << YUZU_PAGEBITS;
                const u64 protect_size = (dirty_last - dirty_first + 1) << YUZU_PAGEBITS;
                if (ReadTraps::ReprotectAfterCache(read_traps_policy, true, perm != Common::MemoryPermission{}))
                    [[unlikely]] {
                    ProtectCachedRegionWithTraps(protect_vaddr, protect_size, perm);
                } else {
                    host_buffer->Protect(protect_vaddr, protect_size, perm);
                }
            }
            for (u64 i = dirty_first; i <= dirty_last; ++i) {
                auto& entry = current_page_table->entries.GetUnchecked(first_page + i);
                const Common::PageType page_type = entry.Type();
                if (page_type == Common::PageType::Memory || page_type == Common::PageType::DebugMemory) {
                    entry.MarkRasterizerCached();
                }
            }
            return;
        }

        u64 uncached_first = num_pages;
        u64 uncached_last = 0;
        for (u64 i = 0; i < num_pages; ++i) {
            auto& entry = current_page_table->entries.GetUnchecked(first_page + i);
            const Common::PageType page_type = entry.Type();
            switch (page_type) {
            case Common::PageType::Unmapped: // NOLINT(bugprone-branch-clone)
                break;
            case Common::PageType::DebugMemory:
            case Common::PageType::Memory:
                break;
            case Common::PageType::RasterizerCachedMemory: {
                if (uncached_first == num_pages) {
                    uncached_first = i;
                }
                uncached_last = i;
                if (auto [ptr, _, block] = entry.PointerTypeBlock(true); ptr == 0) {
                    entry.Store(false, Common::PageType::Unmapped, block, 0);
                } else {
                    entry.Store(false, Common::PageType::Memory, block, ptr);
                }
                break;
            }
            default:
                UNREACHABLE();
            }
        }
        if (uncached_first == num_pages) {
            return;
        }
        // docs/critical-path-study.md 10.168 GR-B4, 10.177 GR-D6, 10.231: strict uncache order
        // (PageType -> ClearReadTrapPages under read_trap_mutex -> Protect(Read|Write)) prevents a concurrent
        // Disarm or Arm from leaving an uncached page with Read-only or None permission.
        const u64 clear_first = first_page + uncached_first;
        const u64 clear_count = uncached_last - uncached_first + 1;
        ClearReadTrapPages(clear_first, clear_first + clear_count);
        if (current_page_table->fastmem_arena) {
            host_buffer->Protect(clear_first << YUZU_PAGEBITS, clear_count << YUZU_PAGEBITS,
                                 Common::MemoryPermission::Read | Common::MemoryPermission::Write);
        }
    }

    /// docs/critical-path-study.md 10.168 GR-B4 (verify), 10.231 (owner): pages that left the rasterizer's cache or the
    /// address space leave the owner map under read_trap_mutex (serializing with any concurrent Arm or Disarm before
    /// the caller restores Read|Write or unmaps). Blanket with reactive flushing keeps the lock-free path of before.
    void ClearReadTrapPages(u64 first, u64 end) {
        if (guest_read_protection == ReadTraps::Protection::Blanket && !SelectiveReadTraps()) {
            return;
        }
        u64 cleared = 0;
        {
            std::scoped_lock lock{read_trap_mutex};
            if (read_trap_pages.Count() != 0) {
                cleared = read_trap_pages.Clear(first, end);
            }
        }
        if (cleared != 0 && VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage,
                                                           VideoCommon::BackStatsSelection::Level::Medium)) {
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.grp_pages_cleared, cleared);
        }
    }

    /// docs/draw-path-plan.md 32.182 and critical-path-study.md 10.231 (GR2): the core protects armed pages itself when
    /// reactive flushing is off (legacy selective) or guest_read_protection=owner is active, with fastmem and not NCE.
    [[nodiscard]] bool SelectiveReadTraps() const {
        return ReadTraps::SelectiveProtectionFor(
            guest_read_protection, read_traps_policy, Settings::values.use_reactive_flushing.GetValue(),
            current_page_table != nullptr && current_page_table->fastmem_arena != nullptr,
            Settings::values.cpu_backend.GetValue() == Settings::CpuBackend::Nce);
    }

    /// docs/critical-path-study.md 10.168 GR-B3 (a): the one decision of every caller of HandleRasterizerDownload
    /// (core/read_trap_pages.h SiteAsksRasterizer). Without read traps nothing is armed and every read asks, as before.
    [[nodiscard]] bool ReadAsksRasterizer(u64 vaddr, u64 size, ReadTraps::ReadSite site) const {
        if (!read_traps_policy) {
            return true;
        }
        // Fast path for Owner mode: SiteAsksRasterizer checks only armed() and does not depend on
        // SelectiveReadTraps() (which reads multiple settings).
        if (guest_read_protection == ReadTraps::Protection::Owner) [[likely]] {
            return ReadTrapArmed(vaddr & 0xffffffffffffULL, size);
        }
        // AARCH64 masks the upper 16 bits, as GetPointerImpl.
        return ReadTraps::SiteAsksRasterizer(guest_read_protection, SelectiveReadTraps(), site,
                                             [&] { return ReadTrapArmed(vaddr & 0xffffffffffffULL, size); });
    }

    /// A GPU write of a native channel armed read traps on [vaddr, vaddr + size) (BufferCache::ArmReadTraps, through the
    /// device memory manager; the back, under the buffer cache's mutex). The cores drop their cached read areas, so the
    /// next read there asks the rasterizer; with selective protection the cached pages also lose read permission until
    /// that read. Port of RasterizerArmReadTraps of xLichx 1d471c6; the blanket protection of reactive flushing is used
    /// as it is instead of being turned off.
    void RasterizerArmReadTraps(u64 vaddr, u64 size, ReadTraps::Owner owner) {
        namespace BackStats = VideoCommon::BackStats;
        const bool stats = BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage,
                                             VideoCommon::BackStatsSelection::Level::Medium);
        if (!read_traps_policy) [[unlikely]] {
            // Only a native_read_back mode with traps arms: an arm without one is a defect of the caller, said and dropped.
            static Common::LogBudget budget{4};
            if (const auto note = budget.Next(); note.log) {
                LOG_ERROR(HW_Memory, "[ReadBack] read trap armed at {:#x} ({} bytes) with native_read_back=fence; "
                                     "ignored; {} in this session", vaddr, size, note.total);
            }
            return;
        }
        if (vaddr == 0 || size == 0 || current_page_table == nullptr ||
            !AddressSpaceContains(*current_page_table, vaddr, size)) [[unlikely]] {
            if (stats) {
                BackStats::Add(BackStats::shared.read_trap_arm_outside, 1);
            }
            static Common::LogBudget budget{8};
            if (const auto note = budget.Next(); note.log) {
                LOG_WARNING(HW_Memory, "[ReadBack] read trap at {:#x} ({} bytes) outside the address space; not armed; "
                                       "{} in this session", vaddr, size, note.total);
            }
            return;
        }
        if (owner == ReadTraps::Owner::Image) {
            ArmImageReadTraps(vaddr, size, stats);
            return;
        }
        const bool selective = SelectiveReadTraps();
        static std::once_flag mode_logged;
        std::call_once(mode_logged, [selective, mode = guest_read_protection] {
            LOG_INFO(HW_Memory,
                     "[ReadBack] native_read_back with traps: GPU writes of native channels arm read traps; read protection: {}",
                     mode == ReadTraps::Protection::Owner
                         ? "selective (guest_read_protection=owner: only GPU-owned pages, until post-flush disarm)"
                     : selective ? "selective (reactive flushing off: only armed pages, until their first read)"
                                 : "the blanket one (reactive flushing on, or no fastmem): armed pages drop the cores' "
                                   "read areas");
        });
        if (stats) {
            BackStats::Add(BackStats::shared.read_trap_core_arms, 1);
        }
        const auto bump = [this] {
            // Before the protection: a read inside an area a core keeps would skip the flush of this trap. A read between
            // the two reads guest memory directly, racing the GPU write that armed it. After it (ReadTraps::PageMap::Arm
            // bumps again when it protected): an area a core made while the pages were being protected is dropped too.
            read_trap_generation.fetch_add(1, std::memory_order_release);
        };
        // docs/critical-path-study.md 10.164 (verify): without selective protection the map is the owner map in shadow,
        // armed with no protection call and one bump, as before.
        const bool shadow = !selective && guest_read_protection == ReadTraps::Protection::Verify;
        if (!selective && !shadow) {
            bump();
            return;
        }
        const u64 first = vaddr >> YUZU_PAGEBITS;
        const u64 end = ((vaddr + size - 1) >> YUZU_PAGEBITS) + 1;
        ReadTraps::PageMap<TrapWords>::ArmResult armed{};
        {
            std::scoped_lock lock{read_trap_mutex};
            armed = read_trap_pages.Arm(
                first, end, [this](u64 page) { return IsCachedPage(page); }, selective,
                [this](u64 run_first, u64 run_pages) {
                    host_buffer->Protect(run_first << YUZU_PAGEBITS, run_pages << YUZU_PAGEBITS,
                                         Common::MemoryPermission{});
                },
                bump);
        }
        if (stats) {
            if (selective) {
                BackStats::Add(BackStats::shared.read_trap_pages_protected, armed.armed);
            }
            if (guest_read_protection == ReadTraps::Protection::Verify ||
                guest_read_protection == ReadTraps::Protection::Owner) {
                BackStats::Add(BackStats::shared.grp_buffer_pages_armed, armed.armed);
            }
            if (armed.outside != 0) {
                BackStats::Add(BackStats::shared.read_trap_arm_outside, 1);
            }
        }
    }

    [[nodiscard]] bool IsCachedPage(u64 page) const {
        return std::as_const(current_page_table->entries)[page].Type() == Common::PageType::RasterizerCachedMemory;
    }

    /// docs/critical-path-study.md 10.164 "Quem arma" item 2 (verify), 10.231 / 10.234 (owner): an image that became
    /// GPU-modified (TextureCache, under its mutex, through the device memory manager) arms the owner map and drops
    /// the cores' read areas. In Owner, selective protection drops host Read permission; in Verify, shadow only.
    void ArmImageReadTraps(u64 vaddr, u64 size, bool stats) {
        namespace BackStats = VideoCommon::BackStats;
        if (guest_read_protection != ReadTraps::Protection::Verify &&
            guest_read_protection != ReadTraps::Protection::Owner) [[unlikely]] {
            if (owner_fallback_no_fastmem) {
                // docs/critical-path-study.md 10.234 (GR2-B2), 10.236: a non-application process without a fastmem
                // arena legitimately runs Blanket while TextureCache enabled Owner for the application process.
                return;
            }
            // The texture cache arms images only when DecideProtection gives verify or owner, with the same inputs: a
            // defect of the caller (or a setting that changed between the two), said and dropped.
            BackStats::Add(BackStats::shared.grp_image_arms_dropped, 1);
            static Common::LogBudget budget{4};
            if (const auto note = budget.Next(); note.log) {
                LOG_ERROR(HW_Memory, "[GuestReadProtection] image read trap at {:#x} ({} bytes) while the protection in "
                                     "effect is neither verify nor owner; ignored; {} in this session",
                          vaddr, size, note.total);
            }
            return;
        }
        const bool selective = SelectiveReadTraps();
        ReadTraps::PageMap<TrapWords>::ArmResult armed{};
        {
            std::scoped_lock lock{read_trap_mutex};
            armed = read_trap_pages.Arm(
                vaddr >> YUZU_PAGEBITS, ((vaddr + size - 1) >> YUZU_PAGEBITS) + 1,
                [this](u64 page) { return IsCachedPage(page); }, selective,
                [this](u64 run_first, u64 run_pages) {
                    host_buffer->Protect(run_first << YUZU_PAGEBITS, run_pages << YUZU_PAGEBITS,
                                         Common::MemoryPermission{});
                },
                [this] { read_trap_generation.fetch_add(1, std::memory_order_release); });
        }
        if (stats) {
            BackStats::Add(BackStats::shared.grp_image_pages_armed, armed.armed);
            if (selective && armed.armed != 0) {
                BackStats::Add(BackStats::shared.read_trap_pages_protected, armed.armed);
            }
            if (armed.outside != 0) {
                BackStats::Add(BackStats::shared.read_trap_arm_outside, 1);
            }
        }
    }

    /// docs/critical-path-study.md 10.168 GR-B4 (3), 10.178 GR-B6, 10.231 (owner): a run of guest pages leaves the map
    /// (and restores Read in Owner if still cached) unless an arm ran since `generation`.
    bool DisarmReadTrapsIfUnchanged(u64 vaddr, u64 size, u64 generation) {
        if (size == 0) {
            return false;
        }
        const bool selective = SelectiveReadTraps();
        ReadTraps::PageMap<TrapWords>::AreaResult result{};
        {
            std::scoped_lock lock{read_trap_mutex};
            u64 run_first = 0;
            u64 run_pages = 0;
            const auto flush_run = [this, &run_first, &run_pages] {
                if (run_pages != 0) {
                    host_buffer->Protect(run_first << YUZU_PAGEBITS, run_pages << YUZU_PAGEBITS,
                                         Common::MemoryPermission::Read);
                    run_pages = 0;
                }
            };
            result = read_trap_pages.DisarmArea(
                vaddr >> YUZU_PAGEBITS, ((vaddr + size - 1) >> YUZU_PAGEBITS) + 1, generation,
                [this, selective, &run_first, &run_pages, &flush_run](u64 page) {
                    if (selective && IsCachedPage(page)) {
                        if (run_pages != 0 && page == run_first + run_pages) {
                            ++run_pages;
                        } else {
                            flush_run();
                            run_first = page;
                            run_pages = 1;
                        }
                    }
                });
            flush_run();
        }
        if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage,
                                           VideoCommon::BackStatsSelection::Level::Medium)) {
            namespace BackStats = VideoCommon::BackStats;
            BackStats::Add(BackStats::shared.grp_area_disarms, 1);
            BackStats::Add(BackStats::shared.grp_area_pages_disarmed, result.disarmed);
            if (selective && result.disarmed != 0) {
                BackStats::Add(BackStats::shared.read_trap_pages_disarmed, result.disarmed);
            }
            if (result.refused) {
                BackStats::Add(BackStats::shared.grp_area_refused, 1); // 10.178 GR-D5
            }
        }
        return !result.refused;
    }

    /// Whether a page of [vaddr, vaddr + size) is armed. Without the mutex (docs/critical-path-study.md 10.168 GR-B2: the
    /// only lock-free operation of the map; a stale zero is a read racing the GPU write that armed it).
    [[nodiscard]] bool ReadTrapArmed(u64 vaddr, u64 size) const {
        if (read_trap_pages.Count() == 0) {
            return false;
        }
        return read_trap_pages.Armed(vaddr >> YUZU_PAGEBITS, ((vaddr + size - 1) >> YUZU_PAGEBITS) + 1);
    }

    /// RasterizerMarkRegionCached caches [vaddr, vaddr + size) with selective read traps: serialize under
    /// read_trap_mutex and grant `perm` only to unarmed runs so an already-armed page never transiently regains Read.
    void ProtectCachedRegionWithTraps(u64 vaddr, u64 size, Common::MemoryPermission perm) {
        if (size == 0) {
            return;
        }
        std::scoped_lock lock{read_trap_mutex};
        const u64 first = vaddr >> YUZU_PAGEBITS;
        const u64 end = ((vaddr + size - 1) >> YUZU_PAGEBITS) + 1;
        if (read_trap_pages.Count() == 0 || !read_trap_pages.Armed(first, end)) {
            host_buffer->Protect(vaddr, size, perm);
            return;
        }
        read_trap_pages.ForEachUnarmedRun(first, end, [this, perm](u64 run_first, u64 run_pages) {
            host_buffer->Protect(run_first << YUZU_PAGEBITS, run_pages << YUZU_PAGEBITS, perm);
        });
    }

    /// A read of a cached page reached the rasterizer (legacy selective mode with reactive flushing off only): the traps
    /// of its pages did their job. The page stays cached, so it gets read permission only (writes stay trapped).
    void DisarmReadTraps(u64 vaddr, size_t size) {
        if (read_trap_pages.Count() == 0) {
            return;
        }
        // In verify's shadow the pages keep the blanket protection: no permission is given back.
        const bool selective = SelectiveReadTraps();
        u64 disarmed = 0;
        {
            std::scoped_lock lock{read_trap_mutex};
            u64 run_first = 0;
            u64 run_pages = 0;
            const auto flush_run = [this, &run_first, &run_pages] {
                if (run_pages != 0) {
                    host_buffer->Protect(run_first << YUZU_PAGEBITS, run_pages << YUZU_PAGEBITS,
                                         Common::MemoryPermission::Read);
                    run_pages = 0;
                }
            };
            disarmed = read_trap_pages.Disarm(vaddr >> YUZU_PAGEBITS, ((vaddr + size - 1) >> YUZU_PAGEBITS) + 1,
                                              [this, selective, &run_first, &run_pages, &flush_run](u64 page) {
                                                  if (selective && IsCachedPage(page)) {
                                                      if (run_pages != 0 && page == run_first + run_pages) {
                                                          ++run_pages;
                                                      } else {
                                                          flush_run();
                                                          run_first = page;
                                                          run_pages = 1;
                                                      }
                                                  }
                                              });
            flush_run();
        }
        if (disarmed != 0 && VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage,
                                                            VideoCommon::BackStatsSelection::Level::Medium)) {
            VideoCommon::BackStats::Add(selective ? VideoCommon::BackStats::shared.read_trap_pages_disarmed
                                                  : VideoCommon::BackStats::shared.grp_read_pages_disarmed,
                                        disarmed);
        }
    }

    /**
     * Maps a region of pages as a specific type.
     *
     * @param page_table The page table to use to perform the mapping.
     * @param base       The base address to begin mapping at.
     * @param size       The total size of the range in bytes.
     * @param target     The target address to begin mapping from.
     * @param type       The page type to map the memory as.
     */
    void MapPages(Common::PageTable& page_table, Common::ProcessAddress base_address, u64 size,
                  Common::PhysicalAddress target, Common::PageType type) {
        auto base = GetInteger(base_address);

        LOG_DEBUG(HW_Memory, "Mapping {:016X} onto {:016X}-{:016X}", GetInteger(target),
                  base * YUZU_PAGESIZE, (base + size) * YUZU_PAGESIZE);

        const auto end = base + size;
        ASSERT_MSG(end <= page_table.entries.size(), "out of range mapping at {:016X}", base + page_table.entries.size());

        if (!target) {
            ASSERT_MSG(type != Common::PageType::Memory,
                       "Mapping memory page without a pointer @ {:016x}", base * YUZU_PAGESIZE);

            page_table.entries.ZeroRegion(base, end);
        } else {
            auto current_block = block_count.fetch_add(1, std::memory_order_relaxed);
            ASSERT(current_block != 65535);

            page_table.entries.CommitRegion(base, end);
            while (base != end) {
                auto host_ptr = reinterpret_cast<u64>(system.DeviceMemory().GetPointer<u8>(target)) - (base << YUZU_PAGEBITS);;
                auto& entry = page_table.entries.GetUnchecked(base);

                entry.Store(false, type, current_block, host_ptr);
                ASSERT_MSG(page_table.entries[base].Pointer(),
                           "memory mapping base yield a nullptr within the table");

                base += 1;
                target += YUZU_PAGESIZE;
            }
        }
    }

    template<typename F, typename G>
    [[nodiscard]] u8* GetPointerImpl(u64 vaddr, F&& on_unmapped, G&& on_rasterizer) const {
        // AARCH64 masks the upper 16 bit of all memory accesses
        vaddr &= 0xffffffffffffULL;
        if (AddressSpaceContains(*current_page_table, vaddr, 1)) [[likely]] {
            // Avoid adding any extra logic to this fast-path block
            const auto raw = current_page_table->entries[vaddr >> YUZU_PAGEBITS].Raw();
            if (auto pointer = Common::PageTable::PageEntryData::ExtractPointer(raw); pointer) [[likely]] {
                return reinterpret_cast<u8*>(pointer + vaddr);
            } else {
                switch (static_cast<Common::PageType>(raw.type)) {
                case Common::PageType::Memory:
                    ASSERT_MSG(false, "Mapped memory page without a pointer @ {:#016x}", vaddr);
                    return nullptr;
                case Common::PageType::DebugMemory: {
                    // Reuse the atomic page-table snapshot loaded above instead of indexing entries again.
                    const u64 paddr = Common::PageTable::PageEntryData::ExtractPointer(raw, true);
                    return paddr ? reinterpret_cast<u8*>(paddr) + vaddr : nullptr;
                }
                case Common::PageType::RasterizerCachedMemory: {
                    const u64 paddr = Common::PageTable::PageEntryData::ExtractPointer(raw, true);
                    u8* const host_ptr{paddr ? reinterpret_cast<u8*>(paddr) + vaddr : nullptr};
                    // docs/critical-path-study.md 10.65.1 piece 1: a callback that takes the pointer gets the one this walk
                    // found, so HandleRasterizerWrite does not walk the page table a second time for it.
                    if constexpr (std::is_invocable_v<G, u8*>) {
                        on_rasterizer(host_ptr);
                    } else {
                        on_rasterizer();
                    }
                    return host_ptr;
                }
                case Common::PageType::Unmapped: [[unlikely]] {
                    on_unmapped();
                    return nullptr;
                }
                default:
                    UNREACHABLE();
                }
                return nullptr;
            }
        } else {
            on_unmapped();
            return nullptr;
        }
    }

    [[nodiscard]] u8* GetPointer(const Common::ProcessAddress vaddr) const {
        return GetPointerImpl(
            GetInteger(vaddr),
            [vaddr]() {
                LOG_ERROR(HW_Memory, "Unmapped GetPointer @ {:#016x}", GetInteger(vaddr));
            },
            []() {});
    }

    [[nodiscard]] u8* GetPointerSilent(const Common::ProcessAddress vaddr) const {
        return GetPointerImpl(
            GetInteger(vaddr), []() {}, []() {});
    }

    /// @brief Reads a particular data type out of memory at the given virtual address.
    /// @param vaddr The virtual address to read the data type from.
    /// @tparam T The data type to read out of memory.
    /// @returns The instance of T read from the specified virtual address.
    template <typename T>
    inline T Read(Common::ProcessAddress vaddr) noexcept requires(std::is_trivially_copyable_v<T>) {
        const u64 addr = GetInteger(vaddr);
        if (auto const ptr = GetPointerImpl(addr, [addr]() {
            if (const Common::LogBudget::Note note = unmapped_read_budget.Next(); note.log) {
                LOG_ERROR(HW_Memory, "Unmapped Read{} @ {:#016x} (total {})", sizeof(T) * 8, addr, note.total);
            }
        }, [&](u8* host_ptr) {
            // docs/draw-path-plan.md 32.182: with selective read traps, a read of a cached page none armed is served
            // from guest memory, as the fastmem read of it is (reactive flushing off).
            if (ReadAsksRasterizer(addr, sizeof(T), ReadTraps::ReadSite::Value)) {
                HandleRasterizerDownload(addr, sizeof(T), host_ptr);
            }
        }); ptr) [[likely]] {
            // It may be tempting to rewrite this particular section to use "reinterpret_cast";
            // afterall, it's trivially copyable so surely it can be copied ov- Alignment.
            // Remember, alignment. memcpy() will deal with all the alignment extremely fast.
            T result{};
            std::memcpy(&result, ptr, sizeof(T));
            return result;
        }
        return T{};
    }

    enum class WriteDone : u8 {
        None,
        GateOnly,
        Full,
    };

    /// @brief Writes a particular data type to memory at the given virtual address.
    /// @param vaddr The virtual address to write the data type to.
    /// @tparam T The data type to write to memory.
    template <typename T>
    inline void Write(Common::ProcessAddress vaddr, const T data) noexcept requires(std::is_trivially_copyable_v<T>) {
        const u64 addr = GetInteger(vaddr);
        WriteDone write_done = WriteDone::None;
        std::size_t gate_slot = 0;
        if (auto const ptr = GetPointerImpl(addr, [addr, data]() {
            if (const Common::LogBudget::Note note = unmapped_write_budget.Next(); note.log) {
                LOG_ERROR(HW_Memory, "Unmapped Write{} @ {:#016x} = {:#016x} (total {})", sizeof(T) * 8, addr, u64(data),
                          note.total);
            }
        }, [&](u8* host_ptr) {
            write_done = HandleRasterizerWriteFast(addr, sizeof(T), VideoCommon::BackStats::DirtySource::WriteT,
                                                   host_ptr, gate_slot);
        }); ptr) [[likely]] {
            std::memcpy(ptr, &data, sizeof(T));
        }
        if (write_done == WriteDone::GateOnly) [[unlikely]] {
            Core::SessionLandingWriteGate().EndGuestWrite(gate_slot);
        } else if (write_done == WriteDone::Full) [[unlikely]] {
            CompleteRasterizerWrite();
        }
    }

    template <typename T>
    bool WriteExclusive(Common::ProcessAddress vaddr, const T data, const T expected) {
        WriteDone write_done = WriteDone::None;
        std::size_t gate_slot = 0;
        u8* const ptr = GetPointerImpl(
            GetInteger(vaddr),
            [vaddr, data]() {
                LOG_ERROR(HW_Memory, "Unmapped WriteExclusive{} @ {:#016x} = {:#016x}",
                          sizeof(T) * 8, GetInteger(vaddr), static_cast<u64>(data));
            },
            [&](u8* host_ptr) {
                write_done = HandleRasterizerWriteFast(GetInteger(vaddr), sizeof(T),
                                                       VideoCommon::BackStats::DirtySource::Exclusive, host_ptr,
                                                       gate_slot);
            });
        if (ptr) {
            const bool stored = Common::AtomicCompareAndSwap(reinterpret_cast<T*>(ptr), data, expected);
            if (write_done == WriteDone::GateOnly) [[unlikely]] {
                Core::SessionLandingWriteGate().EndGuestWrite(gate_slot);
            } else if (write_done == WriteDone::Full) [[unlikely]] {
                CompleteRasterizerWrite();
            }
            return stored;
        }
        if (write_done == WriteDone::GateOnly) [[unlikely]] {
            Core::SessionLandingWriteGate().EndGuestWrite(gate_slot);
        } else if (write_done == WriteDone::Full) [[unlikely]] {
            CompleteRasterizerWrite(); // nothing stored; no answer stays pending on this thread
        }
        return true;
    }

    bool WriteExclusive128(Common::ProcessAddress vaddr, const u128 data, const u128 expected) {
        WriteDone write_done = WriteDone::None;
        std::size_t gate_slot = 0;
        u8* const ptr = GetPointerImpl(
            GetInteger(vaddr),
            [vaddr, data]() {
                LOG_ERROR(HW_Memory, "Unmapped WriteExclusive128 @ {:#016x} = {:#016x}{:016X}",
                          GetInteger(vaddr), static_cast<u64>(data[1]), static_cast<u64>(data[0]));
            },
            [&](u8* host_ptr) {
                write_done = HandleRasterizerWriteFast(GetInteger(vaddr), sizeof(u128),
                                                       VideoCommon::BackStats::DirtySource::Exclusive, host_ptr,
                                                       gate_slot);
            });
        if (ptr) {
            const bool stored = Common::AtomicCompareAndSwap(reinterpret_cast<u64*>(ptr), data, expected);
            if (write_done == WriteDone::GateOnly) [[unlikely]] {
                Core::SessionLandingWriteGate().EndGuestWrite(gate_slot);
            } else if (write_done == WriteDone::Full) [[unlikely]] {
                CompleteRasterizerWrite();
            }
            return stored;
        }
        if (write_done == WriteDone::GateOnly) [[unlikely]] {
            Core::SessionLandingWriteGate().EndGuestWrite(gate_slot);
        } else if (write_done == WriteDone::Full) [[unlikely]] {
            CompleteRasterizerWrite(); // nothing stored; no answer stays pending on this thread
        }
        return true;
    }

    /// `host_ptr`: the host pointer of `v_address` when the caller's walk already found it (Read<T> passes it, as
    /// HandleRasterizerWrite's callers do); null walks the page table here.
    void HandleRasterizerDownload(VAddr v_address, size_t size, const u8* host_ptr = nullptr) {
        VideoCommon::BackStats::NoteGuestCachedRead(); // draw-path-plan 19.1
        const auto* p = host_ptr != nullptr ? host_ptr : GetPointerImpl(v_address, []() {}, []() {});
        if (!gpu_device_memory) [[unlikely]] {
            gpu_device_memory = &system.Host1x().MemoryManager();
        }
        const size_t core = system.GetCurrentHostThreadID();
        VideoCommon::BackStats::NoteGuestCore(core);
        // docs/critical-path-study.md 10.168 GR-B5 (verify), 10.231 / 10.234 GR2-B1 (owner): capture generation and
        // armed state once before ApplyOpOnPointer; never disarm before OnCPURead, and disarm only after joint
        // approval of every device view under v_address.
        const u64 masked_vaddr = v_address & 0xffffffffffffULL;
        TrackedRead tracked{};
        if (guest_read_protection == ReadTraps::Protection::Owner ||
            guest_read_protection == ReadTraps::Protection::Verify) [[unlikely]] {
            tracked.track = true;
            tracked.verify = guest_read_protection == ReadTraps::Protection::Verify;
            tracked.generation = read_trap_pages.Generation();
            tracked.armed_before = ReadTrapArmed(masked_vaddr, size);
        }
        boost::container::small_vector<std::pair<DAddr, size_t>, 4> areas_to_disarm;
        bool all_clean_for_disarm = true;
        size_t views_checked = 0;
        if (core >= rasterizer_read_areas.size()) [[unlikely]] {
            // docs/draw-path-plan.md 32.216 (D8): a thread that is not a guest core (a service thread, id at or above
            // NUM_CPU_CORES) indexed the per-core arrays past their end. It keeps no area and asks every time, with its
            // own scratch, so no lock is held across OnCPURead (which may wait for a read back) and core 3 is untouched.
            if (read_traps_policy && !tracked.track) [[unlikely]] {
                DisarmReadTraps(masked_vaddr, size);
            }
            static thread_local Common::ScratchBuffer<u32> service_scratch;
            gpu_device_memory->ApplyOpOnPointer(p, service_scratch, [&](DAddr address) {
                const auto area = ReadThroughRasterizer(address, size, v_address, tracked);
                if (tracked.track) {
                    ++views_checked;
                    all_clean_for_disarm &= area.clean_for_disarm;
                    if (area.clean_for_disarm && area.end_address > area.start_address) {
                        areas_to_disarm.emplace_back(static_cast<DAddr>(area.start_address),
                                                     static_cast<size_t>(area.end_address - area.start_address));
                    }
                }
            });
            if (tracked.track) {
                (void)FinishTrackedDisarm(masked_vaddr, size, tracked.generation, views_checked != 0,
                                          all_clean_for_disarm, areas_to_disarm);
            }
            return;
        }
        auto& current_area = rasterizer_read_areas[core];
        if (read_traps_policy) [[unlikely]] {
            // docs/draw-path-plan.md 32.182: an arm since this core made its area may lie inside it.
            const u64 generation = read_trap_generation.load(std::memory_order_acquire);
            if (read_area_generations[core] != generation) {
                if (current_area.end_address != current_area.start_address &&
                    VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage,
                                                   VideoCommon::BackStatsSelection::Level::Medium)) {
                    VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_trap_area_drops, 1);
                }
                current_area = {};
                read_area_generations[core] = generation;
            }
            if (!tracked.track) {
                DisarmReadTraps(masked_vaddr, size);
            }
        }
        VideoCore::RasterizerDownloadArea last_area{};
        gpu_device_memory->ApplyOpOnPointer(p, scratch_buffers[core], [&](DAddr address) {
            const DAddr end_address = address + size;
            if (!(tracked.track && tracked.armed_before) &&
                current_area.start_address <= address && end_address <= current_area.end_address) [[likely]] {
                return;
            }
            const auto area = ReadThroughRasterizer(address, size, v_address, tracked);
            if (!tracked.track) [[likely]] {
                current_area = area;
                return;
            }
            ++views_checked;
            all_clean_for_disarm &= area.clean_for_disarm;
            last_area = area;
            if (area.clean_for_disarm && area.end_address > area.start_address) {
                areas_to_disarm.emplace_back(static_cast<DAddr>(area.start_address),
                                             static_cast<size_t>(area.end_address - area.start_address));
            }
        });
        if (tracked.track && views_checked != 0) [[unlikely]] {
            if (FinishTrackedDisarm(masked_vaddr, size, tracked.generation, true, all_clean_for_disarm,
                                    areas_to_disarm) &&
                views_checked == 1) {
                current_area = last_area;
            } else {
                current_area = {};
            }
        }
    }

    /// What HandleRasterizerDownload captured before ApplyOpOnPointer in Owner and Verify modes.
    struct TrackedRead {
        bool track{};
        bool verify{};
        bool armed_before{};
        u64 generation{};
    };

    /// One OnCPURead; in verify, compares its finding against the map (10.168 GR-B5). Disarm never runs inside
    /// ApplyOpOnPointer: FinishTrackedDisarm runs once after every device view approves (10.234 GR2-B1).
    VideoCore::RasterizerDownloadArea ReadThroughRasterizer(DAddr address, size_t size, VAddr v_address,
                                                            const TrackedRead& tracked) {
        VideoCore::RasterizerDownloadArea area = system.GPU().OnCPURead(address, size);
        if (tracked.verify) [[unlikely]] {
            VerifyRead(area, v_address, size, tracked);
        }
        return area;
    }

    /// docs/critical-path-study.md 10.234 (GR2-B1): after ApplyOpOnPointer checked every device view of v_address,
    /// disarm v_address and each handed-back device area only when every view approved (clean_for_disarm) and no arm
    /// ran since `generation`.
    bool FinishTrackedDisarm(u64 masked_vaddr, size_t size, u64 generation, bool any_view_checked,
                             bool all_clean_for_disarm,
                             const boost::container::small_vector<std::pair<DAddr, size_t>, 4>& areas_to_disarm) {
        if (!any_view_checked || !all_clean_for_disarm) {
            return false;
        }
        if (!DisarmReadTrapsIfUnchanged(masked_vaddr, size, generation)) {
            return false;
        }
        if (read_trap_pages.Count() != 0) {
            for (const auto& [area_start, area_size] : areas_to_disarm) {
                gpu_device_memory->DisarmReadTrapArea(area_start, area_size, self, generation);
            }
        }
        return true;
    }

    /// docs/critical-path-study.md 10.164 (verify): a flush GetFlushArea found on the read's pages with none of them
    /// armed before the read is what the owner mode would have read stale: counted (must be 0) and logged with the site
    /// that should have armed.
    void VerifyRead(const VideoCore::RasterizerDownloadArea& area, VAddr v_address, size_t size,
                    const TrackedRead& tracked) {
        namespace BackStats = VideoCommon::BackStats;
        const bool image = area.found == VideoCore::FlushFound::Image;
        const bool on_read = image || area.found == VideoCore::FlushFound::Buffer;
        ReadTraps::Verdict verdict =
            ReadTraps::JudgeRead(on_read, area.found == VideoCore::FlushFound::BufferBeside, tracked.armed_before);
        if (verdict == ReadTraps::Verdict::Disagree && read_trap_pages.Generation() != tracked.generation &&
            ReadTrapArmed(v_address & 0xffffffffffffULL, size)) {
            // An owner armed the read's pages after the read looked (the GPU write raced the read, as with owner): the
            // finding has its arm; counted apart.
            verdict = ReadTraps::Verdict::Agree;
            BackStats::Add(BackStats::shared.grp_armed_during, 1);
        }
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage,
                              VideoCommon::BackStatsSelection::Level::Medium)) {
            BackStats::Add(BackStats::shared.grp_compared, 1);
            if (on_read) {
                BackStats::Add(image ? BackStats::shared.grp_found_image : BackStats::shared.grp_found_buffer, 1);
            } else if (verdict == ReadTraps::Verdict::Beside) {
                BackStats::Add(BackStats::shared.grp_found_beside, 1);
            }
        }
        if (verdict != ReadTraps::Verdict::Disagree) [[likely]] {
            return;
        }
        BackStats::Add(image ? BackStats::shared.grp_disagree_image : BackStats::shared.grp_disagree_buffer, 1);
        static Common::LogBudget budget{8};
        if (const auto note = budget.Next(); note.log) {
            LOG_ERROR(HW_Memory,
                      "[GuestReadProtection] verify disagree: a read at {:#x} ({} bytes) found {} to flush with no armed "
                      "page under it; the site that should have armed: {}; {} in this session",
                      v_address, size, image ? "a GPU-modified image" : "GPU-written buffer bytes",
                      image ? "TextureCache (MarkModification, a join or an alias that became GPU-modified)"
                            : "BufferCache::ArmReadTraps (a GPU write of a native channel)",
                      note.total);
        }
    }

    /// docs/gpu-produced-data-plan.md 15.66 (LW-B1): HandleRasterizerWrite notifies before the store; once the store is
    /// in guest memory, a notice that moved the CPU-overwrite generation (OnCPUWrite over GPU words of a list page) moves
    /// it again, so the front's snapshot taken in between is not used after the store. 15.68: a write the mirror held
    /// (no OnCPUWrite) rechecks its pages with one acq_rel read-modify-write and moves it if they became list pages.
    /// Otherwise two thread-local reads. docs/critical-path-study.md 10.133 T2 (cpu_write_texture_notice=map): the ranges
    /// whose texture notice OnCPUWrite left for after the store are tested again here (the rasterizer fences first); with
    /// verify, the same test in shadow (10.135 T2-B1); with the policy at locked, one test of a member. Every caller runs it after its store, or after a failed
    /// exclusive store, on the thread that ran HandleRasterizerWrite.
    void CompleteRasterizerWrite() {
        // docs/critical-path-study.md 10.235, 10.238 (BW3-B2): Phase 2A runs AFTER the RAM store and BEFORE releasing
        // LandingWriteGate (zero cache locks; only leaf gpu_dirty_managers[core].guard on fallback).
        if (thread_landing_gate.depth == 1 && buffer_notice_self &&
            VideoCommon::ThreadBufferNotices().count != 0) [[unlikely]] {
            (void)VideoCommon::Bw3CompletePhase2A(
                VideoCommon::SessionBufferWriteStates(), VideoCommon::ThreadBufferNotices(),
                VideoCommon::ThreadBufferPhase2B(),
                [this](std::size_t core, u64 sub_addr, u64 sub_size) {
                    VideoCommon::ListDiag::CollectNotice(gpu_dirty_managers[core], static_cast<unsigned>(core),
                                                         sub_addr, sub_size);
                },
                VideoCommon::SessionBw3FallbackPublished(), VideoCommon::SessionBw3SelfCounters());
        }
        // Release the landing write gate immediately after Phase 2A, before CompleteGuestCpuWrite/CompleteCPUWrite.
        const bool gate_used = thread_landing_gate.depth != 0;
        if (gate_used && --thread_landing_gate.depth == 0) {
            Core::SessionLandingWriteGate().EndGuestWrite(thread_landing_gate.slot);
            if (thread_landing_gate.sys_core_locked) [[unlikely]] {
                thread_landing_gate.sys_core_locked = false;
                sys_core_guard.unlock();
            }
        }
        VideoCommon::CompleteGuestCpuWrite(gate_used);
        if ((texture_notice_after && VideoCommon::DrawShortcuts::ThreadTextureNotices().count != 0) ||
            (buffer_notice_self && !VideoCommon::ThreadBufferPhase2B().Empty())) [[unlikely]] {
            system.GPU().CompleteCPUWrite();
        }
    }

    /// Ultra-lean inline fast path for single-alias guest CPU scalar stores on held Vulkan pages:
    /// - CoreStoreMemo hit returns WriteDone::None (skips LandingWriteGate + Collect + CompleteRasterizerWrite).
    /// - Normal HeldWriteMirror hit enters LandingWriteGate, verifies page is not listed under gate, collects directly,
    ///   and returns WriteDone::GateOnly (caller executes a single inline EndGuestWrite instead of CompleteRasterizerWrite).
    [[nodiscard]] inline WriteDone HandleRasterizerWriteFast(VAddr v_address, size_t size,
                                                             VideoCommon::BackStats::DirtySource src,
                                                             const u8* host_ptr, std::size_t& out_gate_slot) {
        const size_t host_thread_id = system.GetCurrentHostThreadID();
        if (held_mirror_direct && host_ptr != nullptr && gpu_device_memory != nullptr &&
            host_thread_id < Core::Hardware::NUM_CPU_CORES && size != 0 &&
            (read_traps_policy || buffer_notice_self) && thread_landing_gate.depth == 0 &&
            !VideoCommon::ListDiag::BindingPossible() && !VideoCommon::BackStats::VerifyHeldMirror() &&
            !VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Held,
                                            VideoCommon::BackStatsSelection::Level::Full)) [[likely]] {
            if (auto* const mirror = VideoCommon::session_page_ledger.HeldMirror(); mirror != nullptr) [[likely]] {
                if (const DAddr address = gpu_device_memory->FastSingleDeviceAddress(host_ptr);
                    address != 0) [[likely]] {
                    auto& dirty_mgr = gpu_dirty_managers[host_thread_id];
                    const u32 memo_grain_shift = dirty_mgr.Grain() == Core::DirtyGrain::B4 ? 2u : 6u;
                    const u32 memo_block_shift = memo_grain_shift + 5u;
                    const DAddr end_addr = address + size - 1;
                    const u64 block_key = address >> memo_block_shift;
                    const bool single_block = (end_addr >> memo_block_shift) == block_key;
                    u32 write_mask = 0;
                    if (single_block) [[likely]] {
                        const u32 lo = static_cast<u32>((address >> memo_grain_shift) & 31u);
                        const u32 hi = static_cast<u32>((end_addr >> memo_grain_shift) & 31u);
                        write_mask = (~u32{0} >> (31u - (hi - lo))) << lo;
                    }
                    auto& gate = Core::SessionLandingWriteGate();
                    auto& memo_table = store_memos[host_thread_id];
                    const u64 mirror_epoch = mirror->UnmarkEpoch();
                    const u64 landing_epoch = gate.LandingEpoch();
                    if (store_memo_enabled && single_block) [[likely]] {
                        const CoreStoreMemo& memo = memo_table[block_key & (kStoreMemoSlots - 1)];
                        if (memo.block_key == block_key && (memo.dirty_mask & write_mask) == write_mask &&
                            memo.gather_epoch == dirty_mgr.GatherEpoch() &&
                            memo.mirror_epoch == mirror_epoch &&
                            memo.landing_epoch == landing_epoch && !gate.AnyLandingActive()) [[likely]] {
                            return WriteDone::None;
                        }
                    }
                    const u64 page = address >> YUZU_PAGEBITS;
                    const bool single_page = (end_addr >> YUZU_PAGEBITS) == page;
                    bool is_held = false;
                    if (single_page && memo_table.held_page == page &&
                        memo_table.held_mirror_epoch == mirror_epoch) [[likely]] {
                        is_held = true;
                    } else if (mirror->AllHeld(address, size)) [[likely]] {
                        is_held = true;
                        if (single_page) [[likely]] {
                            memo_table.held_page = page;
                            memo_table.held_mirror_epoch = mirror_epoch;
                        }
                    }
                    if (is_held) [[likely]] {
                        gate.BeginGuestWrite(host_thread_id);
                        if (!mirror->HasAnyListed() || !mirror->AnyListed(address, size)) [[likely]] {
                            const u64 gather_epoch_before = dirty_mgr.GatherEpoch();
                            dirty_mgr.Collect(address, size);
                            if (store_memo_enabled && single_block && (gather_epoch_before & 1u) == 0 &&
                                dirty_mgr.GatherEpoch() == gather_epoch_before) [[likely]] {
                                CoreStoreMemo& dst = memo_table[block_key & (kStoreMemoSlots - 1)];
                                if (dst.block_key == block_key && dst.gather_epoch == gather_epoch_before &&
                                    dst.mirror_epoch == mirror_epoch && dst.landing_epoch == landing_epoch) {
                                    dst.dirty_mask |= write_mask;
                                } else {
                                    dst = CoreStoreMemo{
                                        .block_key = block_key,
                                        .gather_epoch = gather_epoch_before,
                                        .landing_epoch = landing_epoch,
                                        .mirror_epoch = mirror_epoch,
                                        .dirty_mask = write_mask,
                                    };
                                }
                            }
                            out_gate_slot = host_thread_id;
                            return WriteDone::GateOnly;
                        }
                        gate.EndGuestWrite(host_thread_id);
                    }
                }
            }
        }
        HandleRasterizerWrite(v_address, size, src, host_ptr);
        return WriteDone::Full;
    }

    /// `host_ptr`: the host pointer of `v_address` when the caller's walk already found it (GetPointerImpl hands it to an
    /// `on_rasterizer` that takes it; 10.65.1 piece 1); null walks the page table here, as before.
    void HandleRasterizerWrite(VAddr v_address, size_t size,
                               VideoCommon::BackStats::DirtySource src =
                                   VideoCommon::BackStats::DirtySource::Other,
                               const u8* host_ptr = nullptr) {
        const auto* p = host_ptr != nullptr ? host_ptr : GetPointerImpl(v_address, []() {}, []() {});
        constexpr size_t sys_core = Core::Hardware::NUM_CPU_CORES;
        const size_t host_thread_id = system.GetCurrentHostThreadID();
        VideoCommon::BackStats::NoteGuestCore(host_thread_id);
        const size_t core = (std::min)(host_thread_id,
                                     sys_core); // guest cores 0..NUM_CPU_CORES-1 are lock-free; service threads share slot NUM_CPU_CORES.
        if (!gpu_device_memory) [[unlikely]] {
            gpu_device_memory = &system.Host1x().MemoryManager();
        }
        // Guard on sys_core; when BW3 defers a write on guest core 5 (core == sys_core), hand sys_core_guard to
        // CompleteRasterizerWrite so Phase 2A's CollectNotice on gpu_dirty_managers[5] preserves single-writer W1
        // without acquiring sys_core_guard inside LandingWriteGate.
        bool keep_sys_core_locked = false;
        const bool need_sys_core_lock = (core == sys_core) && !thread_landing_gate.sys_core_locked;
        if (need_sys_core_lock) [[unlikely]] {
            sys_core_guard.lock();
        }
        SCOPE_EXIT {
            if (need_sys_core_lock && !keep_sys_core_locked) [[unlikely]] {
                sys_core_guard.unlock();
            }
        };
        // Guest cores own scratch_buffers[host_thread_id] exclusively (HandleRasterizerDownload runs unlocked);
        // keep service threads (host_thread_id >= NUM_CPU_CORES) off slot 5.
        Common::ScratchBuffer<u32>* scratch_ptr{};
        if (host_thread_id < scratch_buffers.size()) [[likely]] {
            scratch_ptr = &scratch_buffers[host_thread_id];
        } else {
            static thread_local Common::ScratchBuffer<u32> service_write_scratch;
            scratch_ptr = &service_write_scratch;
        }
        auto& scratch = *scratch_ptr;
        DAddr first_collect_addr = 0;
        u32 collect_count = 0;
        std::array<DAddr, 4> extra_collect_inline{};
        std::vector<DAddr> extra_collect_overflow;
        const auto push_extra_collect = [&](DAddr addr) {
            if (collect_count <= extra_collect_inline.size()) [[likely]] {
                extra_collect_inline[collect_count - 1] = addr;
            } else {
                extra_collect_overflow.push_back(addr);
            }
        };
        // Guest CPU cores are never GPUBack/GPUFront/Render, so when held_write_answer=mirror is active on Vulkan
        // without verify/full-held stats we can query session_page_ledger.HeldMirror() directly inlined.
        const bool direct_mirror =
            held_mirror_direct && host_thread_id < Core::Hardware::NUM_CPU_CORES &&
            !VideoCommon::BackStats::VerifyHeldMirror() &&
            !VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Held,
                                            VideoCommon::BackStatsSelection::Level::Full);
        VideoCommon::HeldWriteMirror* const mirror =
            direct_mirror ? VideoCommon::session_page_ledger.HeldMirror() : nullptr;
        const bool can_store_memo =
            store_memo_enabled && direct_mirror && mirror != nullptr && size != 0 &&
            thread_landing_gate.depth == 0 && !VideoCommon::ListDiag::BindingPossible();
        const u32 memo_grain_shift =
            (can_store_memo && gpu_dirty_managers[core].Grain() == Core::DirtyGrain::B4) ? 2u : 6u;
        u64 memo_mirror_epoch = 0;
        u64 memo_landing_epoch = 0;
        u64 memo_gather_epoch = 0;
        u32 alias_count = 0;
        bool mirror_answered = false;
        bool memo_hit = false;
        DAddr memo_hit_addr = 0;
        gpu_device_memory->ApplyOpOnPointer(p, scratch, [&](DAddr address) {
            ++alias_count;
            if (memo_hit) [[unlikely]] {
                // Aliased physical page mapped to multiple device addresses: undo fast skip and collect both.
                memo_hit = false;
                if (mirror->AnswerHeld(memo_hit_addr, size)) {
                    first_collect_addr = memo_hit_addr;
                    collect_count = 1;
                }
            }
            if (mirror != nullptr && address != 0 && size != 0) {
                const u32 memo_block_shift = memo_grain_shift + 5u;
                const DAddr end_addr = address + size - 1;
                if (can_store_memo && alias_count == 1 &&
                    (end_addr >> memo_block_shift) == (address >> memo_block_shift)) {
                    const u64 block_key = address >> memo_block_shift;
                    const u32 lo = static_cast<u32>((address >> memo_grain_shift) & 31u);
                    const u32 hi = static_cast<u32>((end_addr >> memo_grain_shift) & 31u);
                    const u32 write_mask = (~u32{0} >> (31u - (hi - lo))) << lo;
                    const CoreStoreMemo& memo = store_memos[core][block_key & (kStoreMemoSlots - 1)];
                    if (memo.block_key == block_key && (memo.dirty_mask & write_mask) == write_mask &&
                        memo.gather_epoch == gpu_dirty_managers[core].GatherEpoch() &&
                        memo.mirror_epoch == mirror->UnmarkEpoch() &&
                        memo.landing_epoch == Core::SessionLandingWriteGate().LandingEpoch() &&
                        !Core::SessionLandingWriteGate().AnyLandingActive()) {
                        memo_hit = true;
                        memo_hit_addr = address;
                        return;
                    }
                    memo_mirror_epoch = mirror->UnmarkEpoch();
                    memo_landing_epoch = Core::SessionLandingWriteGate().LandingEpoch();
                }
                if (mirror->AnswerHeld(address, size)) [[likely]] {
                    mirror_answered = true;
                    if (collect_count == 0) [[likely]] {
                        first_collect_addr = address;
                    } else {
                        push_extra_collect(address);
                    }
                    ++collect_count;
                    return;
                }
            }
            auto& current_area = rasterizer_write_areas[core];
            PAddr subaddress = address >> YUZU_PAGEBITS;
            // Performance note:
            // It may not be a good idea to assume accesses are within the same subaddress (i.e same page)
            // It is often the case the games like to access wildly different addresses. Hence why I propose
            // we should let the compiler just do it's thing...
            // docs/draw-path-plan.md 11 (E2a). held_write_answer=lock: ask the rasterizer (the buffer cache lock) unless
            // this is the page the core last had held, as always, and the query below is never made. =mirror: the
            // buffer cache's lock-free mirror answers first; a covered write is held with no lock (the same Collect
            // follows), anything else asks the lock, and last_address is neither read nor written.
            const VideoCommon::HeldWritePlan plan = VideoCommon::PlanHeldWrite(
                held_mirror_policy, current_area.last_address == subaddress, [&] {
                    if (mirror != nullptr) {
                        return VideoCommon::HeldMirrorAnswer::NotCovered;
                    }
                    return (address != 0 && size != 0) ? system.GPU().QueryHeldWriteMirror(address, size)
                                                       : VideoCommon::HeldMirrorAnswer::NotCovered;
                });
            if (plan.ask_locked) {
                const VideoCommon::ScopedBw3CallerCore bw3_caller{buffer_notice_self ? host_thread_id
                                                                                     : Core::Hardware::NUM_CPU_CORES};
                namespace BackStats = VideoCommon::BackStats;
                // Statistics only: would one of this core's last 16 held pages have been held again
                // without asking (the rejected EDEN_CPU_WRITE_PAGES experiment, removed;
                // docs/back-thread-split-plan.md 3.13)? Remembered pages hold only until this
                // core's held writes are applied (InvalidateGPUCache at each command list, or a
                // fence), so the count does not include pages the GPU stopped owning since.
                bool remembered = false;
                // docs/back-thread-split-plan.md 3.38: the full held line only.
                if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Held, VideoCommon::BackStatsSelection::Level::Full)) {
                    current_area.ForgetBefore(gpu_dirty_managers[core].GatherEpoch());
                    remembered = current_area.Remembers(subaddress);
                }
                // Short circuit the need to check for address/size
                auto const do_collection = (address != 0 && size != 0)
                    && system.GPU().OnCPUWrite(address, size);
                if (!do_collection) {
                    return;
                }
                if (plan.remember_page) {
                    current_area.last_address = subaddress;
                }
                if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Held, VideoCommon::BackStatsSelection::Level::Full)) {
                    if (remembered) {
                        BackStats::Add(BackStats::shared.cpu_write_would_hit, 1);
                    } else {
                        current_area.Remember(subaddress);
                    }
                }
            }
            if (collect_count == 0) [[likely]] {
                first_collect_addr = address;
            } else {
                push_extra_collect(address);
            }
            ++collect_count;
        });
        if (memo_hit) [[likely]] {
            return;
        }
        // Lock-order invariant (docs/critical-path-study.md 10.224 [B], 10.235 BW3-B2): enter LandingWriteGate AFTER
        // all OnCPUWrite calls finish (never while holding or about to acquire buffer_cache.mutex) and BEFORE
        // CollectNotice + RAM store.
        if (read_traps_policy || buffer_notice_self) {
            static_assert(Core::Hardware::NUM_CPU_CORES <= Core::LandingWriteGate::kDedicatedSlots);
            const std::size_t gate_slot = host_thread_id < Core::Hardware::NUM_CPU_CORES
                                              ? host_thread_id
                                              : Core::LandingWriteGate::kSharedSlot;
            if (thread_landing_gate.depth++ == 0) {
                thread_landing_gate.slot = gate_slot;
                Core::SessionLandingWriteGate().BeginGuestWrite(gate_slot);
                if (core == sys_core && buffer_notice_self && VideoCommon::ThreadBufferNotices().count != 0) [[unlikely]] {
                    keep_sys_core_locked = true;
                    thread_landing_gate.sys_core_locked = true;
                }
            }
        }
        const auto collect_one = [&](DAddr address) {
            // EDEN_LIST_DIAG (parts pop, blk): the same Collect, with the lot of the notice observed
            // (video_core/list_diag.h). Off: the flag is read and the Collect is the one of always.
            // docs/back-thread-split-plan.md 3.38: the two full held lines (~20 atomics per held piece).
            if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Held,
                                               VideoCommon::BackStatsSelection::Level::Full)) [[unlikely]] {
                // Held pieces that cross the end of a 2 KiB transformation (the D1 split of
                // GPUDirtyMemoryManager::CollectT; docs/gpu-contract-inventory.md, 7.4.1). Same form as there.
                namespace BackStats = VideoCommon::BackStats;
                BackStats::Add(BackStats::shared.dirty_held_calls, 1);
                if (Core::GPUDirtyMemoryManager::CrossesTransform(address, size)) {
                    BackStats::Add(BackStats::shared.dirty_cross_calls, 1);
                    BackStats::Add(BackStats::shared.dirty_cross_bytes, size);
                    BackStats::Add(BackStats::shared.dirty_cross_by_source[static_cast<size_t>(src)], 1);
                }
                // Size and alignment of the same held pieces (docs/t4-coherence-fix-plan.md, 4).
                BackStats::shared.held_shape.Add(address, size, static_cast<size_t>(src));
            }
            VideoCommon::ListDiag::CollectNotice(gpu_dirty_managers[core], static_cast<unsigned>(core),
                                                 address, size);
        };
        if (collect_count != 0) [[likely]] {
            if (can_store_memo && alias_count == 1 && collect_count == 1 && mirror_answered) {
                memo_gather_epoch = gpu_dirty_managers[core].GatherEpoch();
            }
            collect_one(first_collect_addr);
            if (collect_count > 1) [[unlikely]] {
                const size_t inline_n =
                    (std::min)(static_cast<size_t>(collect_count - 1), extra_collect_inline.size());
                for (size_t i = 0; i < inline_n; ++i) {
                    collect_one(extra_collect_inline[i]);
                }
                for (const DAddr address : extra_collect_overflow) {
                    collect_one(address);
                }
            }
            const u32 memo_block_shift = memo_grain_shift + 5u;
            const DAddr first_end_addr = first_collect_addr + size - 1;
            if (can_store_memo && alias_count == 1 && collect_count == 1 && mirror_answered &&
                (memo_gather_epoch & 1u) == 0 &&
                gpu_dirty_managers[core].GatherEpoch() == memo_gather_epoch &&
                (first_end_addr >> memo_block_shift) == (first_collect_addr >> memo_block_shift) &&
                (!mirror->HasAnyListed() || !mirror->AnyListed(first_collect_addr, size))) {
                const u64 block_key = first_collect_addr >> memo_block_shift;
                const u32 lo = static_cast<u32>((first_collect_addr >> memo_grain_shift) & 31u);
                const u32 hi = static_cast<u32>((first_end_addr >> memo_grain_shift) & 31u);
                const u32 write_mask = (~u32{0} >> (31u - (hi - lo))) << lo;
                CoreStoreMemo& dst = store_memos[core][block_key & (kStoreMemoSlots - 1)];
                if (dst.block_key == block_key && dst.gather_epoch == memo_gather_epoch &&
                    dst.mirror_epoch == memo_mirror_epoch && dst.landing_epoch == memo_landing_epoch) {
                    dst.dirty_mask |= write_mask;
                } else {
                    dst = CoreStoreMemo{
                        .block_key = block_key,
                        .gather_epoch = memo_gather_epoch,
                        .landing_epoch = memo_landing_epoch,
                        .mirror_epoch = memo_mirror_epoch,
                        .dirty_mask = write_mask,
                    };
                }
            }
        }
    }

    struct GPUDirtyState {
        PAddr last_address;
        /// Recently held pages, for the statistics only (BackStats), round robin.
        static constexpr u32 RecentPages = 16;
        std::array<PAddr, RecentPages> recent{};
        u32 filled{};
        u32 next{};
        u64 epoch{}; ///< GPUDirtyMemoryManager::GatherEpoch the recent pages were held in

        void ForgetBefore(u64 current_epoch) {
            if (epoch != current_epoch) {
                epoch = current_epoch;
                filled = 0;
                next = 0;
            }
        }

        [[nodiscard]] bool Remembers(PAddr page) const {
            for (u32 index = 0; index < filled; ++index) {
                if (recent[index] == page) {
                    return true;
                }
            }
            return false;
        }

        void Remember(PAddr page) {
            if (filled < RecentPages) {
                recent[filled++] = page;
                return;
            }
            recent[next] = page;
            next = next + 1 < RecentPages ? next + 1 : 0;
        }
    };

    void InvalidateGPUMemory(u8* p, size_t size) {
        const size_t host_thread_id = system.GetCurrentHostThreadID();
        VideoCommon::BackStats::NoteGuestCore(host_thread_id);
        if (!gpu_device_memory) [[unlikely]] {
            gpu_device_memory = &system.Host1x().MemoryManager();
        }
        // Guest cores own scratch_buffers[host_thread_id] exclusively (matching HandleRasterizerDownload);
        // service threads (host_thread_id >= NUM_CPU_CORES) use a thread-local scratch so they never race core 5.
        static thread_local Common::ScratchBuffer<u32> service_invalidate_scratch;
        auto& scratch = host_thread_id < scratch_buffers.size() ? scratch_buffers[host_thread_id]
                                                                : service_invalidate_scratch;
        auto& gpu = system.GPU();
        gpu_device_memory->ApplyOpOnPointer(
            p, scratch, [&](DAddr address) { gpu.InvalidateRegion(address, size, true); });
    }

    Core::System& system;
    /// docs/draw-path-plan.md 11: the policy held_write_answer is `mirror` (read once; the policy is frozen per process).
    const bool held_mirror_policy{Core::Policy::Session().held_write_answer_mirror};
    /// Direct inlined HeldWriteMirror query on Vulkan guest cores (no GPU/Rasterizer virtual hop or CatchUpRender).
    const bool held_mirror_direct{held_mirror_policy &&
                                  Settings::values.renderer_backend.GetValue() == Settings::RendererBackend::Vulkan};
    /// docs/critical-path-study.md 10.133 T2: the policy cpu_write_texture_notice is `map` or `verify` (read once; frozen
    /// per process; 10.135 T2-B1: verify's shadow tests after the store too). Only a renderer that notes ranges (Vulkan)
    /// leaves any for CompleteRasterizerWrite.
    const bool texture_notice_after{Core::Policy::Session().cpu_write_texture_notice !=
                                    Core::Policy::CpuWriteTextureNotice::Locked};
    /// docs/critical-path-study.md 10.232, 10.235 (BW3): cpu_write_buffer_notice=self on Vulkan.
    bool buffer_notice_self{Settings::values.renderer_backend.GetValue() == Settings::RendererBackend::Vulkan &&
                            Core::Policy::Session().cpu_write_buffer_notice ==
                                Core::Policy::CpuWriteBufferNotice::Self};
    Tegra::MaxwellDeviceMemoryManager* gpu_device_memory{};
    Common::PageTable* current_page_table = nullptr;

    std::array<VideoCore::RasterizerDownloadArea, Core::Hardware::NUM_CPU_CORES> rasterizer_read_areas{};
    /// docs/draw-path-plan.md 32.182, critical-path-study.md 10.234 (GR2-B2): effective read-traps flag on this
    /// backend (recomputed in SetCurrentPageTable before the process runs), arm count per core, and armed pages under
    /// read_trap_mutex (a leaf: nothing else is taken under it).
    bool read_traps_policy{Core::Policy::NativeReadBackTraps(Core::Policy::NativeReadBackOnBackend(
        Core::Policy::Session().native_read_back,
        Settings::values.renderer_backend.GetValue() == Settings::RendererBackend::Vulkan))};
    std::array<u64, Core::Hardware::NUM_CPU_CORES> read_area_generations{};
    std::atomic<u64> read_trap_generation{};
    /// docs/critical-path-study.md 10.164, 10.231: who stops a guest read of a cached page, in effect
    /// (SetCurrentPageTable, before the process runs; blanket until then).
    ReadTraps::Protection guest_read_protection{ReadTraps::Protection::Blanket};
    /// True when requested == Owner fell back to Blanket solely because this process has no fastmem arena (10.234 GR2-B2).
    bool owner_fallback_no_fastmem{false};
    /// The Memory this implements: the device memory manager keys its processes by it (DisarmReadTrapArea).
    const Memory* self{};
    std::mutex read_trap_mutex;
    /// docs/critical-path-study.md 10.168 item 1 (GR-B1): the storage of the armed-page map, reserved for the whole address
    /// space and committed on demand (as PageTable::entries); a page never committed reads as zero.
    struct TrapWords {
        std::unique_ptr<Common::SparseLargeVector<std::atomic<u64>>> words;
        void Reset(u64 count) {
            words = std::make_unique<Common::SparseLargeVector<std::atomic<u64>>>(count);
        }
        [[nodiscard]] u64 Load(u64 index) const {
            return (*words)[index].load(std::memory_order_acquire);
        }
        std::atomic<u64>& At(u64 index) {
            return words->GetAndFault(index);
        }
    };
    struct CoreStoreMemo {
        u64 block_key{~u64{0}};
        u64 gather_epoch{};
        u64 landing_epoch{};
        u64 mirror_epoch{};
        u32 dirty_mask{};
        u32 pad{};
    };
    static constexpr size_t kStoreMemoSlots = 16;
    struct alignas(64) CoreStoreMemoTable {
        std::array<CoreStoreMemo, kStoreMemoSlots> slots{};
        u64 held_page{~u64{0}};
        u64 held_mirror_epoch{};
        CoreStoreMemo& operator[](size_t i) noexcept { return slots[i]; }
        const CoreStoreMemo& operator[](size_t i) const noexcept { return slots[i]; }
    };
    ReadTraps::PageMap<TrapWords> read_trap_pages;
    bool store_memo_enabled{true};
    std::array<GPUDirtyState, Core::Hardware::NUM_CPU_CORES + 1> rasterizer_write_areas{};
    std::array<CoreStoreMemoTable, Core::Hardware::NUM_CPU_CORES> store_memos{};
    std::array<Common::ScratchBuffer<u32>, Core::Hardware::NUM_CPU_CORES> scratch_buffers{};
    std::span<Core::GPUDirtyMemoryManager> gpu_dirty_managers;
    std::mutex sys_core_guard;
#ifdef __ANDROID__
    std::optional<Common::HeapTracker> heap_tracker;
    Common::HeapTracker* host_buffer{};
#else
    Common::HostMemory* host_buffer{};
#endif
    std::atomic<u16> block_count = 0;
};

Memory::Memory(Core::System& system_) : system{system_} {
    Reset();
}

Memory::~Memory() = default;

void Memory::Reset() {
    impl = std::make_unique<Impl>(system);
    impl->self = this;
}

void Memory::SetCurrentPageTable(Kernel::KProcess& process) {
    impl->SetCurrentPageTable(process);
}

void Memory::MapMemoryRegion(Common::PageTable& page_table, Common::ProcessAddress base, u64 size,
                             Common::PhysicalAddress target, Common::MemoryPermission perms,
                             bool separate_heap) {
    impl->MapMemoryRegion(page_table, base, size, target, perms, separate_heap);
}

void Memory::UnmapRegion(Common::PageTable& page_table, Common::ProcessAddress base, u64 size,
                         bool separate_heap) {
    impl->UnmapRegion(page_table, base, size, separate_heap);
}

void Memory::ProtectRegion(Common::PageTable& page_table, Common::ProcessAddress vaddr, u64 size,
                           Common::MemoryPermission perms) {
    impl->ProtectRegion(page_table, GetInteger(vaddr), size, perms);
}

bool Memory::IsValidVirtualAddress(const Common::ProcessAddress vaddr) const {
    const auto& page_table = *impl->current_page_table;
    const size_t page = vaddr >> YUZU_PAGEBITS;
    if (page >= page_table.entries.size()) {
        return false;
    }
    const auto [pointer, type, _] = page_table.entries[page].PointerTypeBlock();
    return pointer != 0 || type == Common::PageType::RasterizerCachedMemory ||
           type == Common::PageType::DebugMemory;
}

bool Memory::IsValidVirtualAddressRange(Common::ProcessAddress base, u64 size) const {
    return IsValidAddressRange(GetInteger(base), size, YUZU_PAGESIZE,
                               [this](u64 page) { return IsValidVirtualAddress(page); });
}

u8* Memory::GetPointer(Common::ProcessAddress vaddr) {
    return impl->GetPointer(vaddr);
}

u8* Memory::GetPointerSilent(Common::ProcessAddress vaddr) {
    return impl->GetPointerSilent(vaddr);
}

const u8* Memory::GetPointer(Common::ProcessAddress vaddr) const {
    return impl->GetPointer(vaddr);
}

u8 Memory::Read8(const Common::ProcessAddress addr) {
    return impl->Read8(addr);
}

u16 Memory::Read16(const Common::ProcessAddress addr) {
    return impl->Read16(addr);
}

u32 Memory::Read32(const Common::ProcessAddress addr) {
    return impl->Read32(addr);
}

bool Memory::Read32Acquire(const Common::ProcessAddress addr, u32& value) {
    return impl->Read32Acquire(addr, value);
}

u64 Memory::Read64(const Common::ProcessAddress addr) {
    return impl->Read64(addr);
}

void Memory::Write8(Common::ProcessAddress addr, u8 data) {
    impl->Write8(addr, data);
}

void Memory::Write16(Common::ProcessAddress addr, u16 data) {
    impl->Write16(addr, data);
}

void Memory::Write32(Common::ProcessAddress addr, u32 data) {
    impl->Write32(addr, data);
}

void Memory::Write64(Common::ProcessAddress addr, u64 data) {
    impl->Write64(addr, data);
}

bool Memory::WriteExclusive8(Common::ProcessAddress addr, u8 data, u8 expected) {
    return impl->WriteExclusive8(addr, data, expected);
}

bool Memory::WriteExclusive16(Common::ProcessAddress addr, u16 data, u16 expected) {
    return impl->WriteExclusive16(addr, data, expected);
}

bool Memory::WriteExclusive32(Common::ProcessAddress addr, u32 data, u32 expected) {
    return impl->WriteExclusive32(addr, data, expected);
}

bool Memory::WriteExclusive64(Common::ProcessAddress addr, u64 data, u64 expected) {
    return impl->WriteExclusive64(addr, data, expected);
}

bool Memory::WriteExclusive128(Common::ProcessAddress addr, u128 data, u128 expected) {
    return impl->WriteExclusive128(addr, data, expected);
}

std::string Memory::ReadCString(Common::ProcessAddress vaddr, std::size_t max_length) {
    return impl->ReadCString(vaddr, max_length);
}

bool Memory::ReadBlock(const Common::ProcessAddress src_addr, void* dest_buffer,
                       const std::size_t size) {
    return impl->ReadBlockImpl(src_addr, dest_buffer, size, false);
}

bool Memory::ReadBlockUnsafe(const Common::ProcessAddress src_addr, void* dest_buffer,
                             const std::size_t size) {
    return impl->ReadBlockImpl(src_addr, dest_buffer, size, true);
}

const u8* Memory::GetSpan(const VAddr src_addr, const std::size_t size) const {
    return impl->GetSpan(src_addr, size);
}

u8* Memory::GetSpan(const VAddr src_addr, const std::size_t size) {
    return impl->GetSpan(src_addr, size);
}

bool Memory::WriteBlock(const Common::ProcessAddress dest_addr, const void* src_buffer,
                        const std::size_t size) {
    return impl->WriteBlockImpl(dest_addr, src_buffer, size, false);
}

bool Memory::WriteBlockUnsafe(const Common::ProcessAddress dest_addr, const void* src_buffer,
                              const std::size_t size) {
    return impl->WriteBlockImpl(dest_addr, src_buffer, size, true);
}

bool Memory::CopyBlock(Common::ProcessAddress dest_addr, Common::ProcessAddress src_addr,
                       const std::size_t size) {
    return impl->CopyBlock(dest_addr, src_addr, size);
}

bool Memory::ZeroBlock(Common::ProcessAddress dest_addr, const std::size_t size) {
    return impl->ZeroBlock(dest_addr, size);
}

void Memory::SetGPUDirtyManagers(std::span<Core::GPUDirtyMemoryManager> managers) {
    impl->gpu_dirty_managers = managers;
}

Result Memory::InvalidateDataCache(Common::ProcessAddress dest_addr, const std::size_t size) {
    return impl->InvalidateDataCache(dest_addr, size);
}

Result Memory::StoreDataCache(Common::ProcessAddress dest_addr, const std::size_t size) {
    return impl->StoreDataCache(dest_addr, size);
}

Result Memory::FlushDataCache(Common::ProcessAddress dest_addr, const std::size_t size) {
    return impl->FlushDataCache(dest_addr, size);
}

void Memory::RasterizerMarkRegionCached(Common::ProcessAddress vaddr, u64 size, bool cached) {
    impl->RasterizerMarkRegionCached(GetInteger(vaddr), size, cached);
}

void Memory::RasterizerArmReadTraps(Common::ProcessAddress vaddr, u64 size, ReadTraps::Owner owner) {
    impl->RasterizerArmReadTraps(GetInteger(vaddr), size, owner);
}

void Memory::RasterizerDisarmReadTrapArea(Common::ProcessAddress vaddr, u64 size, u64 generation) {
    (void)impl->DisarmReadTrapsIfUnchanged(GetInteger(vaddr), size, generation);
}

void Memory::MarkRegionDebug(Common::ProcessAddress vaddr, u64 size, bool debug) {
    impl->MarkRegionDebug(GetInteger(vaddr), size, debug);
}

bool Memory::InvalidateNCE(Common::ProcessAddress vaddr, size_t size) {
    [[maybe_unused]] bool mapped = true;
    [[maybe_unused]] bool rasterizer = false;

    u8* const ptr = impl->GetPointerImpl(
        GetInteger(vaddr),
        [&] {
            LOG_ERROR(HW_Memory, "Unmapped InvalidateNCE for {} bytes @ {:#x}", size,
                      GetInteger(vaddr));
            mapped = false;
        },
        [&] { rasterizer = true; });
    if (rasterizer) {
        impl->InvalidateGPUMemory(ptr, size);
    }

#ifdef __ANDROID__
    if (!rasterizer && mapped) {
        impl->host_buffer->DeferredMapSeparateHeap(GetInteger(vaddr));
    }
#endif

    return mapped && ptr != nullptr;
}

bool Memory::InvalidateSeparateHeap(void* fault_address) {
#ifdef __ANDROID__
    return impl->host_buffer->DeferredMapSeparateHeap(static_cast<u8*>(fault_address));
#else
    return false;
#endif
}

} // namespace Core::Memory
