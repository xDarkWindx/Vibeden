// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "common/alignment.h"
#include "common/assert.h"
#include "common/logging.h"
#include "core/core.h"
#include "core/hle/kernel/k_page_table.h"
#include "core/hle/kernel/k_process.h"
#include "memory_manager.h"
#include "video_core/back_thread_stats.h"
#include "video_core/draw_sides.h"
#include "video_core/guest_memory.h"
#include "video_core/host1x/host1x.h"
#include "video_core/invalidation_accumulator.h"
#include "video_core/render_pages.h"
#include "video_core/ring_shortcuts.h"
#include "video_core/memory_manager.h"
#include "video_core/list_diag/cmd.h"
#include "video_core/rasterizer_interface.h"
#include "video_core/renderer_base.h"
#include "video_core/session_lifecycle.h"
#include "video_core/texture_cache/util.h"

namespace Tegra {

bool MemoryManager::IsShuttingDown() const {
    return system.IsShuttingDown();
}

using Tegra::Memory::GuestMemoryFlags;

std::atomic<size_t> MemoryManager::unique_identifier_generator{};

namespace {
/// docs/critical-path-study.md 10.19: every live manager, so that the drain reaches an address space bound to no channel
/// too. Never destroyed: a manager may outlive the static destructors' order (it is owned by the System).
Core::DeferredUnmapOwners<MemoryManager>& DeferredOwners() {
    static auto* const owners = new Core::DeferredUnmapOwners<MemoryManager>();
    return *owners;
}
} // namespace

MemoryManager::MemoryManager(Core::System& system_, MaxwellDeviceMemoryManager& memory_, u64 address_space_bits_, GPUVAddr split_address_, u64 big_page_bits_, u64 page_bits_)
    : system{system_}, memory{memory_}, address_space_bits{address_space_bits_}
    , split_address{split_address_}, page_bits{page_bits_}, big_page_bits{big_page_bits_}
    , entries{}, big_entries{}
    , page_table{address_space_bits, address_space_bits + page_bits - 38, page_bits != big_page_bits ? page_bits : 0}
    , kind_map{PTEKind::INVALID}, unique_identifier{unique_identifier_generator.fetch_add(1, std::memory_order_acq_rel)}
    , accumulator{}
{
    if (VideoCommon::CmdDiag::enabled.load(std::memory_order_relaxed))
        command_map_mutex = std::make_unique<std::shared_mutex>();
    address_space_size = 1ULL << address_space_bits;
    page_size = 1ULL << page_bits;
    page_mask = page_size - 1ULL;
    big_page_size = 1ULL << big_page_bits;
    big_page_mask = big_page_size - 1ULL;
    const u64 page_table_bits = address_space_bits - page_bits;
    const u64 big_page_table_bits = address_space_bits - big_page_bits;
    const u64 page_table_size = 1ULL << page_table_bits;
    const u64 big_page_table_size = 1ULL << big_page_table_bits;
    page_table_mask = page_table_size - 1;
    big_page_table_mask = big_page_table_size - 1;

    big_page_table_dev.ResizeAndClear(big_page_table_size);
    big_entries.resize(big_page_table_size / 32, 0);
    big_page_continuous.resize(big_page_table_size / continuous_bits, 0);
    entries.resize(page_table_size / 32, 0);
    DeferredOwners().Add(this);
}

MemoryManager::MemoryManager(Core::System& system_, u64 address_space_bits_, GPUVAddr split_address_, u64 big_page_bits_, u64 page_bits_)
    : MemoryManager(system_, system_.Host1x().MemoryManager(), address_space_bits_, split_address_, big_page_bits_, page_bits_)
{}

void MemoryManager::SetNativeSyncpointShim(GPUVAddr address) {
    native_syncpoint_shim.store(address, std::memory_order_release);
}

MemoryManager::~MemoryManager() {
    // An address space destroyed before the drain takes its held requests with it (counted by the queue): nothing reads
    // its tables any more.
    DeferredOwners().Remove(this);
}

std::size_t MemoryManager::DrainDeferredUnmaps() {
    return DeferredOwners().DrainAll([](MemoryManager& manager) {
        return manager.deferred_unmaps.Drain([&manager](const DeferredUnmap& request) {
            switch (request.kind) {
            case DeferredUnmap::Kind::Unmap:
                manager.UnmapNow(request.gpu_addr, request.size);
                break;
            case DeferredUnmap::Kind::MapSparse:
                manager.MapSparseNow(request.gpu_addr, request.size, request.is_big_pages);
                break;
            }
        });
    });
}

MemoryManager::EntryType MemoryManager::GetEntry(size_t position, bool is_big_page) const {
    if (is_big_page) {
        position = position >> big_page_bits;
        const u64 entry_mask = big_entries[position / 32];
        const size_t sub_index = position % 32;
        return static_cast<EntryType>((entry_mask >> (2 * sub_index)) & 0x03ULL);
    } else {
        position = position >> page_bits;
        const u64 entry_mask = entries[position / 32];
        const size_t sub_index = position % 32;
        return static_cast<EntryType>((entry_mask >> (2 * sub_index)) & 0x03ULL);
    }
}

void MemoryManager::SetEntry(size_t position, MemoryManager::EntryType entry, bool is_big_page) {
    if (is_big_page) {
        position = position >> big_page_bits;
        const u64 entry_mask = big_entries[position / 32];
        const size_t sub_index = position % 32;
        big_entries[position / 32] =
            (~(3ULL << sub_index * 2) & entry_mask) | (static_cast<u64>(entry) << sub_index * 2);
    } else {
        position = position >> page_bits;
        const u64 entry_mask = entries[position / 32];
        const size_t sub_index = position % 32;
        entries[position / 32] =
            (~(3ULL << sub_index * 2) & entry_mask) | (static_cast<u64>(entry) << sub_index * 2);
    }
}

PTEKind MemoryManager::GetPageKind(GPUVAddr gpu_addr) const {
    std::unique_lock<std::mutex> lock(guard);
    return kind_map.GetValueAt(gpu_addr);
}

inline bool MemoryManager::IsBigPageContinuous(size_t big_page_index) const {
    const u64 entry_mask = big_page_continuous[big_page_index / continuous_bits];
    const size_t sub_index = big_page_index % continuous_bits;
    return ((entry_mask >> sub_index) & 0x1ULL) != 0;
}

inline void MemoryManager::SetBigPageContinuous(size_t big_page_index, bool value) {
    const u64 continuous_mask = big_page_continuous[big_page_index / continuous_bits];
    const size_t sub_index = big_page_index % continuous_bits;
    big_page_continuous[big_page_index / continuous_bits] =
        (~(1ULL << sub_index) & continuous_mask) | (value ? 1ULL << sub_index : 0);
}

GPUVAddr MemoryManager::PageTableOp(GPUVAddr gpu_addr, [[maybe_unused]] DAddr dev_addr, size_t size, PTEKind kind, MemoryManager::EntryType entry_type) {
    [[maybe_unused]] u64 remaining_size{size};
    if (entry_type == EntryType::Mapped) {
        page_table.ReserveRange(gpu_addr, size);
    }
    // Pages whose entry type changes are reported to the rasterizer in contiguous runs instead of one call
    // per page (the cache invalidation behind each call is expensive for large sparse reservations).
    GPUVAddr run_start{};
    u64 run_size{};
    const auto flush_run = [&] {
        if (run_size != 0) {
            rasterizer->ModifyGPUMemory(unique_identifier, run_start, run_size);
            run_size = 0;
        }
    };
    for (u64 offset{}; offset < size; offset += page_size) {
        const GPUVAddr current_gpu_addr = gpu_addr + offset;
        [[maybe_unused]] const auto current_entry_type = GetEntry(current_gpu_addr, false);
        SetEntry(current_gpu_addr, entry_type, false);
        if (current_entry_type != entry_type) {
            if (run_size == 0) {
                run_start = current_gpu_addr;
            }
            run_size += page_size;
        } else {
            flush_run();
        }
        if (entry_type == EntryType::Mapped) {
            const DAddr current_dev_addr = dev_addr + offset;
            const auto index = PageEntryIndex(current_gpu_addr, false);
            const u32 sub_value = static_cast<u32>(current_dev_addr >> cpu_page_bits);
            page_table[index] = sub_value;
        }
        remaining_size -= page_size;
    }
    flush_run();
    kind_map.Map(gpu_addr, gpu_addr + size, kind);
    return gpu_addr;
}

GPUVAddr MemoryManager::BigPageTableOp(GPUVAddr gpu_addr, [[maybe_unused]] DAddr dev_addr, size_t size, PTEKind kind, MemoryManager::EntryType entry_type) {
    [[maybe_unused]] u64 remaining_size{size};
    // As in PageTableOp: report changed pages to the rasterizer in contiguous runs.
    GPUVAddr run_start{};
    u64 run_size{};
    const auto flush_run = [&] {
        if (run_size != 0) {
            rasterizer->ModifyGPUMemory(unique_identifier, run_start, run_size);
            run_size = 0;
        }
    };
    for (u64 offset{}; offset < size; offset += big_page_size) {
        const GPUVAddr current_gpu_addr = gpu_addr + offset;
        [[maybe_unused]] const auto current_entry_type = GetEntry(current_gpu_addr, true);
        SetEntry(current_gpu_addr, entry_type, true);
        if (current_entry_type != entry_type) {
            if (run_size == 0) {
                run_start = current_gpu_addr;
            }
            run_size += big_page_size;
        } else {
            flush_run();
        }
        if (entry_type == EntryType::Mapped) {
            const DAddr current_dev_addr = dev_addr + offset;
            const auto index = PageEntryIndex(current_gpu_addr, true);
            const u32 sub_value = static_cast<u32>(current_dev_addr >> cpu_page_bits);
            big_page_table_dev.Set(index, sub_value);
            const bool is_continuous = ([&] {
                uintptr_t base_ptr{
                    reinterpret_cast<uintptr_t>(memory.GetPointer<u8>(current_dev_addr))};
                if (base_ptr == 0) {
                    return false;
                }
                for (DAddr start_cpu = current_dev_addr + page_size;
                     start_cpu < current_dev_addr + big_page_size; start_cpu += page_size) {
                    base_ptr += page_size;
                    auto next_ptr = reinterpret_cast<uintptr_t>(memory.GetPointer<u8>(start_cpu));
                    if (next_ptr == 0 || base_ptr != next_ptr) {
                        return false;
                    }
                }
                return true;
            })();
            SetBigPageContinuous(index, is_continuous);
        }
        remaining_size -= big_page_size;
    }
    flush_run();
    {
        std::unique_lock<std::mutex> lock(guard);
        kind_map.Map(gpu_addr, gpu_addr + size, kind);
    }
    return gpu_addr;
}

void MemoryManager::BindRasterizer(VideoCore::RasterizerInterface* rasterizer_) {
    rasterizer = rasterizer_;
}

// docs/speed-round.md V8.3: the writer's side of the DeviceContiguousSize memo, for one change of [gpu_addr,
// gpu_addr + size). It drops the runs the change touches and marks the change in progress before the first write of the
// table (constructor) and drops them again and clears the mark after the last one (destructor, also on an early return
// or an exception). Each takes only the memo's mutex, briefly, under the command map mutex when it exists.
class MemoryManager::ContiguousChange {
public:
    ContiguousChange(MemoryManager& manager_, GPUVAddr gpu_addr_, std::size_t size_)
        : manager{manager_}, gpu_addr{gpu_addr_}, size{size_} {
        const std::size_t dropped = manager.contiguous_runs.BeginChange(gpu_addr, size, manager.big_page_size);
        if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage, VideoCommon::BackStatsSelection::Level::Medium)) { // the medium storage line (docs/back-thread-split-plan.md 3.38)
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.contiguous_mapping_changes, 1);
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.contiguous_runs_dropped, dropped);
        }
    }
    ~ContiguousChange() {
        const std::size_t dropped = manager.contiguous_runs.EndChange(gpu_addr, size, manager.big_page_size);
        if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage, VideoCommon::BackStatsSelection::Level::Medium)) {
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.contiguous_runs_dropped, dropped);
        }
    }
    ContiguousChange(const ContiguousChange&) = delete;
    ContiguousChange& operator=(const ContiguousChange&) = delete;

private:
    MemoryManager& manager;
    GPUVAddr gpu_addr;
    std::size_t size;
};

bool MemoryManager::RefusesRemap(GPUVAddr gpu_addr, std::size_t size, const Core::RequestReleases* released) {
    return deferred_unmaps.RefuseOverlap(
        [gpu_addr, size](const DeferredUnmap& held) {
            return Core::RangesOverlap(held.gpu_addr, held.size, gpu_addr, size);
        },
        released == nullptr ? "GPU VA map" : "GPU VA map batch", gpu_addr, size, released);
}

GPUVAddr MemoryManager::Map(GPUVAddr gpu_addr, DAddr dev_addr, std::size_t size, PTEKind kind, bool is_big_pages) {
    // 10.32: the held request would erase this mapping at the drain; refused, the table stays as the GPU reads it.
    if (RefusesRemap(gpu_addr, size)) [[unlikely]] {
        return 0;
    }
    std::unique_lock<std::shared_mutex> command_lock;
    if (command_map_mutex) command_lock = std::unique_lock{*command_map_mutex};
    // Inventory 7.9.37 (P1): declared after the lock, so the exit bump happens before it is released.
    const auto change = mapping_generation.Change();
    // V8.3: after the generation's change, so it closes before the exit bump (after the op's last write).
    const ContiguousChange contiguous_change{*this, gpu_addr, size};
    if (is_big_pages)
        return BigPageTableOp(gpu_addr, dev_addr, size, kind, EntryType::Mapped);
    return PageTableOp(gpu_addr, dev_addr, size, kind, EntryType::Mapped);
}

GPUVAddr MemoryManager::MapSparse(GPUVAddr gpu_addr, std::size_t size, bool is_big_pages) {
    // 10.23 (E1-A-B2): a sparse mapping's release (nvhost_as_gpu FreeMappingLocked, UnmapBuffer, Remap, NativeRemap)
    // turns Mapped entries into Reserved ones; from phase 1 to the drain it is held with Unmap, in one FIFO.
    const auto body = deferred_unmaps.DeferOrEnter({DeferredUnmap::Kind::MapSparse, gpu_addr, size, is_big_pages});
    if (!body) {
        return gpu_addr;
    }
    return MapSparseNow(gpu_addr, size, is_big_pages);
}

GPUVAddr MemoryManager::MapSparseNow(GPUVAddr gpu_addr, std::size_t size, bool is_big_pages) {
    std::unique_lock<std::shared_mutex> command_lock;
    if (command_map_mutex) command_lock = std::unique_lock{*command_map_mutex};
    // Inventory 7.9.37 (P1): declared after the lock, so the exit bump happens before it is released.
    const auto change = mapping_generation.Change();
    const ContiguousChange contiguous_change{*this, gpu_addr, size}; // V8.3, as in Map
    if (is_big_pages)
        return BigPageTableOp(gpu_addr, 0, size, PTEKind::INVALID, EntryType::Reserved);
    return PageTableOp(gpu_addr, 0, size, PTEKind::INVALID, EntryType::Reserved);
}

void MemoryManager::Unmap(GPUVAddr gpu_addr, std::size_t size) {
    if (size == 0) {
        return;
    }
    // 10.19 (E1-A-B2): from phase 1 to the drain after phase 4 the translation stays, for a GPFIFO still being fetched.
    // 10.23: counted in flight until the body ends, so that phase 1's entry waits for it.
    const auto body = deferred_unmaps.DeferOrEnter({DeferredUnmap::Kind::Unmap, gpu_addr, size, false});
    if (!body) {
        return;
    }
    UnmapNow(gpu_addr, size);
}

void MemoryManager::UnmapNow(GPUVAddr gpu_addr, std::size_t size) {
    std::unique_lock<std::shared_mutex> command_lock;
    if (command_map_mutex) command_lock = std::unique_lock{*command_map_mutex};
    // Inventory 7.9.37 (P1): declared after the lock, so the exit bump happens before it is released.
    const auto change = mapping_generation.Change();
    const ContiguousChange contiguous_change{*this, gpu_addr, size}; // V8.3, as in Map
    // Local scratch (not the shared member): Unmap runs on service threads while the GPU thread flushes
    // the invalidation accumulator, and a shared small_vector corrupted under that overlap (host access
    // violation in GetSubmappedRangeImpl during MKW's native compute).
    boost::container::small_vector<std::pair<DAddr, std::size_t>, 32> page_stash_local;
    GetSubmappedRangeImpl<false>(gpu_addr, size, page_stash_local);

    for (const auto& [map_addr, map_size] : page_stash_local) {
        rasterizer->UnmapMemory(map_addr, map_size);
    }

    BigPageTableOp(gpu_addr, 0, size, PTEKind::INVALID, EntryType::Free);
    PageTableOp(gpu_addr, 0, size, PTEKind::INVALID, EntryType::Free);
}

std::optional<DAddr> MemoryManager::GpuToCpuAddress(GPUVAddr gpu_addr) const {
    if (!IsWithinGPUAddressRange(gpu_addr)) [[unlikely]] {
        return std::nullopt;
    }
    // Lock-free 64-entry direct-mapped thread-local Big-Page TLB validated by CommandMapGeneration().
    // Every Map/MapSparse/Unmap opens mapping_generation.Change() (odd during change, bumped on exit).
    static constexpr std::size_t kBigPageTlbEntries = 64;
    struct BigPageTlb {
        struct Entry {
            std::uint64_t tag{~std::uint64_t{0}};
            DAddr dev_base{};
        };
        std::size_t as_id{~std::size_t{0}};
        u64 generation{};
        std::array<Entry, kBigPageTlbEntries> entries{};
    };
    thread_local BigPageTlb tlb{};
    const u64 gen = CommandMapGeneration();
    const bool stable = VideoCommon::MapGeneration::Stable(gen);
    const std::uint64_t big_page_idx = static_cast<std::uint64_t>(gpu_addr >> big_page_bits);
    const std::size_t slot = static_cast<std::size_t>((big_page_idx ^ (big_page_idx >> 6)) & (kBigPageTlbEntries - 1));
    if (stable && tlb.as_id == unique_identifier && tlb.generation == gen) [[likely]] {
        const auto& e = tlb.entries[slot];
        if (e.tag == big_page_idx) [[likely]] {
            return e.dev_base + (gpu_addr & big_page_mask);
        }
    }
    if (GetEntry(gpu_addr, true) != EntryType::Mapped) [[unlikely]] {
        if (GetEntry(gpu_addr, false) != EntryType::Mapped)
            return std::nullopt;
        const DAddr dev_addr_base = DAddr(page_table[PageEntryIndex(gpu_addr, false)]) << cpu_page_bits;
        return dev_addr_base + (gpu_addr & page_mask);
    }
    const DAddr dev_addr_base = DAddr(big_page_table_dev[PageEntryIndex(gpu_addr, true)]) << cpu_page_bits;
    if (stable) [[likely]] {
        std::atomic_thread_fence(std::memory_order_acquire);
        if (CommandMapGeneration() == gen) [[likely]] {
            if (tlb.as_id != unique_identifier || tlb.generation != gen) [[unlikely]] {
                for (auto& e : tlb.entries) {
                    e.tag = ~std::uint64_t{0};
                }
                tlb.as_id = unique_identifier;
                tlb.generation = gen;
            }
            tlb.entries[slot] = {big_page_idx, dev_addr_base};
        }
    }
    return dev_addr_base + (gpu_addr & big_page_mask);
}

std::optional<DAddr> MemoryManager::GpuToCpuAddress(GPUVAddr addr, std::size_t size) const {
    size_t page_index{addr >> page_bits};
    const size_t page_last{(addr + size + page_size - 1) >> page_bits};
    while (page_index < page_last) {
        const auto page_addr{GpuToCpuAddress(page_index << page_bits)};
        if (page_addr) {
            return page_addr;
        }
        ++page_index;
    }
    return std::nullopt;
}

// Inventory 7.9.59: Read is TryRead plus the assert, so both keep one body (one page lookup, the shim branch) and no
// caller of Read changes behaviour. TryRead is defined first in this file so Read can inline it.
template <typename T>
std::optional<T> MemoryManager::TryRead(GPUVAddr addr) const {
    VideoCommon::DrawSides::GuestRead(); // docs/draw-path-plan.md 24 (PD-0); Read goes through here
    if constexpr (sizeof(T) == sizeof(u32)) {
        const auto shim = native_syncpoint_shim.load(std::memory_order_acquire);
        if (shim && addr >= shim && addr - shim < 192 * sizeof(u32) &&
            Common::IsAligned(addr - shim, sizeof(u32))) {
            return static_cast<T>(system.Host1x().GetSyncpointManager().GetGuestSyncpointValue(
                static_cast<u32>((addr - shim) / sizeof(u32))));
        }
    }

    if (auto page_pointer{GetPointer(addr)}; page_pointer) {
        // NOTE: Avoid adding any extra logic to this fast-path block
        T value;
        std::memcpy(&value, page_pointer, sizeof(T));
        return value;
    }

    return std::nullopt;
}

template <typename T>
T MemoryManager::Read(GPUVAddr addr) const {
    if (const std::optional<T> value = TryRead<T>(addr)) {
        return *value;
    }

    ASSERT(false);

    return {};
}

template <typename T>
void MemoryManager::Write(GPUVAddr addr, T data) {
    VideoCommon::RenderPages::NoteStreamWrite(this, addr, sizeof(T)); // E4d: the render thread's guard
    if (auto page_pointer{GetPointer(addr)}; page_pointer) {
        // NOTE: Avoid adding any extra logic to this fast-path block
        std::memcpy(page_pointer, &data, sizeof(T));
        return;
    }

    ASSERT(false);
}

u32 MemoryManager::AddU32AtDevice(DAddr device_addr, u32 delta) {
    const u32 value = memory.Read<u32>(device_addr) + delta;
    memory.Write<u32>(device_addr, value);
    return value;
}

template std::optional<u8> MemoryManager::TryRead<u8>(GPUVAddr addr) const;
template std::optional<u16> MemoryManager::TryRead<u16>(GPUVAddr addr) const;
template std::optional<u32> MemoryManager::TryRead<u32>(GPUVAddr addr) const;
template std::optional<u64> MemoryManager::TryRead<u64>(GPUVAddr addr) const;
template u8 MemoryManager::Read<u8>(GPUVAddr addr) const;
template u16 MemoryManager::Read<u16>(GPUVAddr addr) const;
template u32 MemoryManager::Read<u32>(GPUVAddr addr) const;
template u64 MemoryManager::Read<u64>(GPUVAddr addr) const;
template void MemoryManager::Write<u8>(GPUVAddr addr, u8 data);
template void MemoryManager::Write<u16>(GPUVAddr addr, u16 data);
template void MemoryManager::Write<u32>(GPUVAddr addr, u32 data);
template void MemoryManager::Write<u64>(GPUVAddr addr, u64 data);

u8* MemoryManager::GetPointer(GPUVAddr gpu_addr) {
    const auto address{GpuToCpuAddress(gpu_addr)};
    if (!address) {
        return {};
    }

    return memory.GetPointer<u8>(*address);
}

const u8* MemoryManager::GetPointer(GPUVAddr gpu_addr) const {
    const auto address{GpuToCpuAddress(gpu_addr)};
    if (!address) {
        return {};
    }

    return memory.GetPointer<u8>(*address);
}

std::optional<MemoryManager::TranslatedPage> MemoryManager::TranslatePage(GPUVAddr gpu_page) const {
    const auto address{GpuToCpuAddress(gpu_page)};
    if (!address) {
        return std::nullopt;
    }
    return TranslatedPage{*address, memory.GetPointer<u8>(*address)};
}

#if defined(_MSC_VER) && !defined(__clang__) // no need for gcc / clang but msvc's compiler is more conservative with inlining.
#pragma inline_recursion(on)
#endif

template <typename FuncMapped, typename FuncReserved, typename FuncUnmapped>
inline void MemoryManager::MemoryOperation(GPUVAddr gpu_src_addr, std::size_t size, bool is_big_page, FuncMapped&& func_mapped, FuncReserved&& func_reserved, FuncUnmapped&& func_unmapped) const {
    using FuncMappedReturn =
        typename std::invoke_result<FuncMapped, std::size_t, std::size_t, std::size_t>::type;
    using FuncReservedReturn =
        typename std::invoke_result<FuncReserved, std::size_t, std::size_t, std::size_t>::type;
    using FuncUnmappedReturn =
        typename std::invoke_result<FuncUnmapped, std::size_t, std::size_t, std::size_t>::type;
    static constexpr bool BOOL_BREAK_MAPPED = std::is_same_v<FuncMappedReturn, bool>;
    static constexpr bool BOOL_BREAK_RESERVED = std::is_same_v<FuncReservedReturn, bool>;
    static constexpr bool BOOL_BREAK_UNMAPPED = std::is_same_v<FuncUnmappedReturn, bool>;
    u64 used_page_size;
    u64 used_page_mask;
    u64 used_page_bits;
    if (is_big_page) {
        used_page_size = big_page_size;
        used_page_mask = big_page_mask;
        used_page_bits = big_page_bits;
    } else {
        used_page_size = page_size;
        used_page_mask = page_mask;
        used_page_bits = page_bits;
    }
    std::size_t remaining_size{size};
    std::size_t page_index{gpu_src_addr >> used_page_bits};
    std::size_t page_offset{gpu_src_addr & used_page_mask};
    GPUVAddr current_address = gpu_src_addr;

    while (remaining_size > 0) {
        const std::size_t copy_amount{
            (std::min)(static_cast<std::size_t>(used_page_size) - page_offset, remaining_size)};
        auto entry = GetEntry(current_address, is_big_page);
        if (entry == EntryType::Mapped) [[likely]] {
            if constexpr (BOOL_BREAK_MAPPED) {
                if (func_mapped(page_index, page_offset, copy_amount)) {
                    return;
                }
            } else {
                func_mapped(page_index, page_offset, copy_amount);
            }

        } else if (entry == EntryType::Reserved) {
            if constexpr (BOOL_BREAK_RESERVED) {
                if (func_reserved(page_index, page_offset, copy_amount)) {
                    return;
                }
            } else {
                func_reserved(page_index, page_offset, copy_amount);
            }

        } else [[unlikely]] {
            if constexpr (BOOL_BREAK_UNMAPPED) {
                if (func_unmapped(page_index, page_offset, copy_amount)) {
                    return;
                }
            } else {
                func_unmapped(page_index, page_offset, copy_amount);
            }
        }
        page_index++;
        page_offset = 0;
        remaining_size -= copy_amount;
        current_address += copy_amount;
    }
}

void MemoryManager::ReadBlockImpl(GPUVAddr gpu_src_addr, void* dest_buffer, std::size_t size, [[maybe_unused]] VideoCommon::CacheType which, bool unsafe) const {
    VideoCommon::DrawSides::GuestRead(); // ReadBlock and ReadBlockUnsafe
    auto set_to_zero = [&]([[maybe_unused]] std::size_t page_index, [[maybe_unused]] std::size_t offset, std::size_t copy_amount) {
        std::memset(dest_buffer, 0, copy_amount);
        dest_buffer = static_cast<u8*>(dest_buffer) + copy_amount;
    };
    auto mapped_normal = [&](std::size_t page_index, std::size_t offset, std::size_t copy_amount) {
        const DAddr dev_addr_base = (DAddr(page_table[page_index]) << cpu_page_bits) + offset;
        if (!unsafe) {
            rasterizer->FlushRegion(dev_addr_base, copy_amount, which);
        }
        u8* physical = memory.GetPointer<u8>(dev_addr_base);
        // docs/critical-path-study.md 10.23 item 3: a device page unmapped just before the shutdown's window opened
        // reads as zeros while the window is open (counted); outside it the copy is what it always was.
        if (physical == nullptr) [[unlikely]] {
            if (VideoCommon::SessionLifecycle::Current().AbsorbNullRead(dest_buffer, copy_amount)) {
                dest_buffer = static_cast<u8*>(dest_buffer) + copy_amount;
                return;
            }
        }
        std::memcpy(dest_buffer, physical, copy_amount);
        dest_buffer = static_cast<u8*>(dest_buffer) + copy_amount;
    };
    auto mapped_big = [&](std::size_t page_index, std::size_t offset, std::size_t copy_amount) {
        const DAddr dev_addr_base = (DAddr(big_page_table_dev[page_index]) << cpu_page_bits) + offset;
        if (!unsafe) {
            rasterizer->FlushRegion(dev_addr_base, copy_amount, which);
        }
        if (!IsBigPageContinuous(page_index)) [[unlikely]] {
            memory.ReadBlockUnsafe(dev_addr_base, dest_buffer, copy_amount);
        } else {
            u8* physical = memory.GetPointer<u8>(dev_addr_base);
            // 10.23 item 3, as in mapped_normal: zeros only inside the window.
            if (physical != nullptr ||
                !VideoCommon::SessionLifecycle::Current().AbsorbNullRead(dest_buffer, copy_amount)) [[likely]] {
                std::memcpy(dest_buffer, physical, copy_amount);
            }
        }
        dest_buffer = static_cast<u8*>(dest_buffer) + copy_amount;
    };
    auto read_short_pages = [&](std::size_t page_index, std::size_t offset, std::size_t copy_amount) {
        GPUVAddr base = (page_index << big_page_bits) + offset;
        MemoryOperation(base, copy_amount, false, mapped_normal, set_to_zero, set_to_zero);
    };
    MemoryOperation(gpu_src_addr, size, true, mapped_big, set_to_zero, read_short_pages);
}

void MemoryManager::ReadBlock(GPUVAddr gpu_src_addr, void* dest_buffer, std::size_t size, VideoCommon::CacheType which) const {
    ReadBlockImpl(gpu_src_addr, dest_buffer, size, which, false);
}

void MemoryManager::ReadBlockUnsafe(GPUVAddr gpu_src_addr, void* dest_buffer, const std::size_t size) const {
    ReadBlockImpl(gpu_src_addr, dest_buffer, size, VideoCommon::CacheType::None, true);
}

void MemoryManager::WriteBlockImpl(GPUVAddr gpu_dest_addr, const void* src_buffer, std::size_t size, [[maybe_unused]] VideoCommon::CacheType which, bool unsafe, const GuestWriteNotice* note) {
    // docs/draw-path-plan.md 29.4 (PD-2 E4d): the render thread's guard sees the write before it lands.
    VideoCommon::RenderPages::NoteStreamWrite(this, gpu_dest_addr, size);
    auto just_advance = [&]([[maybe_unused]] std::size_t page_index, [[maybe_unused]] std::size_t offset, std::size_t copy_amount) {
        src_buffer = static_cast<const u8*>(src_buffer) + copy_amount;
    };
    auto mapped_normal = [&](std::size_t page_index, std::size_t offset, std::size_t copy_amount) {
        const DAddr dev_addr_base = (DAddr(page_table[page_index]) << cpu_page_bits) + offset;
        if (!unsafe) {
            rasterizer->InvalidateRegion(dev_addr_base, copy_amount, which);
        }
        u8* physical = memory.GetPointer<u8>(dev_addr_base);
        // 10.23 item 3: inside the shutdown's window a write to an unmapped device page is skipped (counted); outside
        // it the copy is what it always was.
        if (physical == nullptr) [[unlikely]] {
            if (VideoCommon::SessionLifecycle::Current().AbsorbNullWrite()) {
                src_buffer = static_cast<const u8*>(src_buffer) + copy_amount;
                return;
            }
        }
        std::memcpy(physical, src_buffer, copy_amount);
        if (note) {
            (*note)(dev_addr_base, copy_amount);
        }
        src_buffer = static_cast<const u8*>(src_buffer) + copy_amount;
    };
    auto mapped_big = [&](std::size_t page_index, std::size_t offset, std::size_t copy_amount) {
        const DAddr dev_addr_base = (DAddr(big_page_table_dev[page_index]) << cpu_page_bits) + offset;
        if (!unsafe) {
            rasterizer->InvalidateRegion(dev_addr_base, copy_amount, which);
        }
        if (!IsBigPageContinuous(page_index)) [[unlikely]] {
            memory.WriteBlockUnsafe(dev_addr_base, src_buffer, copy_amount, note);
        } else {
            u8* physical = memory.GetPointer<u8>(dev_addr_base);
            // 10.23 item 3, as in mapped_normal: skipped only inside the window.
            if (physical != nullptr || !VideoCommon::SessionLifecycle::Current().AbsorbNullWrite()) [[likely]] {
                std::memcpy(physical, src_buffer, copy_amount);
                if (note) {
                    (*note)(dev_addr_base, copy_amount);
                }
            }
        }
        src_buffer = static_cast<const u8*>(src_buffer) + copy_amount;
    };
    auto write_short_pages = [&](std::size_t page_index, std::size_t offset, std::size_t copy_amount) {
        GPUVAddr base = (page_index << big_page_bits) + offset;
        MemoryOperation(base, copy_amount, false, mapped_normal, just_advance, just_advance);
    };
    MemoryOperation(gpu_dest_addr, size, true, mapped_big, just_advance, write_short_pages);
}

void MemoryManager::WriteBlock(GPUVAddr gpu_dest_addr, const void* src_buffer, std::size_t size, VideoCommon::CacheType which) {
    WriteBlockImpl(gpu_dest_addr, src_buffer, size, which, false);
}

void MemoryManager::WriteBlockUnsafe(GPUVAddr gpu_dest_addr, const void* src_buffer, std::size_t size) {
    WriteBlockImpl(gpu_dest_addr, src_buffer, size, VideoCommon::CacheType::None, true);
}

void MemoryManager::WriteBlockUnsafe(GPUVAddr gpu_dest_addr, const void* src_buffer,
                                     std::size_t size, const GuestWriteNotice& note) {
    WriteBlockImpl(gpu_dest_addr, src_buffer, size, VideoCommon::CacheType::None, true, &note);
}

namespace {
/// docs/speed-round.md V10.7: the probes of V10.3 item 4 feed the full line of the flush caching batches (group held).
bool FlushBatchProbes() {
    return VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Held,
                                          VideoCommon::BackStatsSelection::Level::Full);
}
} // Anonymous namespace

void MemoryManager::WriteBlockCached(GPUVAddr gpu_dest_addr, const void* src_buffer, std::size_t size) {
    WriteBlockImpl(gpu_dest_addr, src_buffer, size, VideoCommon::CacheType::None, true);
    AccumulateCommandWrite(gpu_dest_addr, size);
}

void MemoryManager::AccumulateCommandWrite(GPUVAddr gpu_addr, std::size_t size) {
    accumulator.Add(gpu_addr, size);
    if (FlushBatchProbes()) {
        // V10.3 item 4 (docs/speed-round.md): a constant buffer upload (Maxwell3D::ProcessCBMultiData) of one word or
        // of several.
        const u8 origin = VideoCommon::DrawPathStats::CbufOrigin(size);
        flush_origins |= origin;
        VideoCommon::DrawPathStats::NoteAddition(VideoCommon::BackStats::shared.flush_batches, origin);
    }
}

bool MemoryManager::WriteBlockCachedMemo(VideoCommon::RingShortcuts::TranslationMemo& memo, GPUVAddr gpu_dest_addr,
                                         const void* src_buffer, std::size_t size, bool quiet_skip) {
    namespace RS = VideoCommon::RingShortcuts;
    // The memo speaks for 4 KiB of the GPU address space: it needs a page table at least that fine, and a write inside one
    // of those pages (a write across two takes the path of before, which splits it by page).
    const GPUVAddr last = gpu_dest_addr + size - 1;
    const bool probes = VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Held,
                                                       VideoCommon::BackStatsSelection::Level::Full);
    if (page_bits < RS::TranslationMemo::PageBits || size == 0 || last < gpu_dest_addr ||
        (gpu_dest_addr >> RS::TranslationMemo::PageBits) != (last >> RS::TranslationMemo::PageBits)) {
        if (probes) {
            RS::NoteConstBufferFallback(VideoCommon::BackStats::shared.ring_shortcuts);
        }
        return false;
    }
    // map_generation.h, reader protocol: the generation is read BEFORE the table.
    const u64 generation = CommandMapGeneration();
    std::optional<u64> dev_addr = memo.Lookup(gpu_dest_addr, size, generation);
    const bool memo_hit = dev_addr.has_value();
    if (!memo_hit) {
        const std::optional<DAddr> translated = GpuToCpuAddress(gpu_dest_addr);
        if (translated) {
            memo.Fill(gpu_dest_addr, *translated, generation);
            dev_addr = *translated;
        }
    }
    // The pointer is asked again for every write: the device-to-host mapping has no generation, only the GPU page table does.
    u8* const host = dev_addr ? memory.GetPointer<u8>(*dev_addr) : nullptr;
    if (host == nullptr) {
        if (probes) {
            RS::NoteConstBufferFallback(VideoCommon::BackStats::shared.ring_shortcuts);
        }
        return false;
    }
    if (quiet_skip && rasterizer != nullptr) {
        static const bool cb_equal_skip = [] {
            const char* const env = std::getenv("EDEN_CB_EQUAL_SKIP");
            const bool on = env == nullptr || env[0] != '0';
            LOG_INFO(HW_GPU, "[CbEqualSkip] EDEN_CB_EQUAL_SKIP={} (skip identical inline CB writes)",
                     on ? "on" : "off");
            return on;
        }();
        if (cb_equal_skip) {
            thread_local u64 equal_checks = 0;
            thread_local u64 equal_skips = 0;
            thread_local u64 equal_skip_bytes = 0;
            const u64 checks = ++equal_checks;
            bool same;
            if (size == 4) {
                u32 a;
                u32 b;
                std::memcpy(&a, host, 4);
                std::memcpy(&b, src_buffer, 4);
                same = a == b;
            } else if (size == 8) {
                u64 a;
                u64 b;
                std::memcpy(&a, host, 8);
                std::memcpy(&b, src_buffer, 8);
                same = a == b;
            } else if (size == 16) {
                u64 a0, a1, b0, b1;
                std::memcpy(&a0, host, 8);
                std::memcpy(&a1, host + 8, 8);
                std::memcpy(&b0, src_buffer, 8);
                std::memcpy(&b1, static_cast<const u8*>(src_buffer) + 8, 8);
                same = a0 == b0 && a1 == b1;
            } else {
                same = std::memcmp(host, src_buffer, size) == 0;
            }
            if (same && rasterizer->CanSkipEqualCommandWrite(*dev_addr, size)) {
                ++equal_skips;
                equal_skip_bytes += size;
                if ((checks & 0xFFFFFULL) == 0 && VideoCommon::BackStats::Enabled()) [[unlikely]] {
                    LOG_INFO(HW_GPU, "[CbEqualSkip] checks={} skipped={} ({:.1f}%) bytes_saved={:.1f} MiB",
                             checks, equal_skips, 100.0 * static_cast<double>(equal_skips) / static_cast<double>(checks),
                             static_cast<double>(equal_skip_bytes) / (1024.0 * 1024.0));
                }
                if (probes) {
                    RS::NoteConstBufferWrite(VideoCommon::BackStats::shared.ring_shortcuts, memo_hit, true);
                }
                return true;
            }
            // Periodic counter line: only with the statistics on (a default log has no line on a timer).
            if ((checks & 0xFFFFFULL) == 0 && VideoCommon::BackStats::Enabled()) [[unlikely]] {
                LOG_INFO(HW_GPU, "[CbEqualSkip] checks={} skipped={} ({:.1f}%) bytes_saved={:.1f} MiB",
                         checks, equal_skips, 100.0 * static_cast<double>(equal_skips) / static_cast<double>(checks),
                         static_cast<double>(equal_skip_bytes) / (1024.0 * 1024.0));
            }
        }
    }
    VideoCommon::RenderPages::NoteStreamWriteDevice(this, gpu_dest_addr, *dev_addr, size); // E4d: the render thread's guard
    std::memcpy(host, src_buffer, size);
    // Write first, then ask the bits (the order of draw-path-plan.md 20.1; the rasterizer fences).
    const bool left_out = quiet_skip && rasterizer != nullptr && rasterizer->QuietCommandWrite(*dev_addr, size);
    if (!left_out) {
        AccumulateCommandWrite(gpu_dest_addr, size);
    }
    if (probes) {
        RS::NoteConstBufferWrite(VideoCommon::BackStats::shared.ring_shortcuts, memo_hit, left_out);
    }
    return true;
}

void MemoryManager::AccumulateInvalidation(GPUVAddr gpu_addr, std::size_t size) {
    accumulator.Add(gpu_addr, size);
    if (FlushBatchProbes()) {
        // V10.3 item 4: a deferred inline upload (EDEN_INLINE_DEFER, RasterizerVulkan::AccelerateInlineToMemory).
        flush_origins |= VideoCommon::DrawPathStats::OriginInline;
        VideoCommon::DrawPathStats::NoteAddition(VideoCommon::BackStats::shared.flush_batches,
                                                 VideoCommon::DrawPathStats::OriginInline);
    }
}

void MemoryManager::FlushRegion(GPUVAddr gpu_addr, size_t size,
                                VideoCommon::CacheType which) const {
    auto do_nothing = [&]([[maybe_unused]] std::size_t page_index,
                          [[maybe_unused]] std::size_t offset,
                          [[maybe_unused]] std::size_t copy_amount) {};

    auto mapped_normal = [&](std::size_t page_index, std::size_t offset, std::size_t copy_amount) {
        const DAddr dev_addr_base = (DAddr(page_table[page_index]) << cpu_page_bits) + offset;
        rasterizer->FlushRegion(dev_addr_base, copy_amount, which);
    };
    auto mapped_big = [&](std::size_t page_index, std::size_t offset, std::size_t copy_amount) {
        const DAddr dev_addr_base = (DAddr(big_page_table_dev[page_index]) << cpu_page_bits) + offset;
        rasterizer->FlushRegion(dev_addr_base, copy_amount, which);
    };
    auto flush_short_pages = [&](std::size_t page_index, std::size_t offset, std::size_t copy_amount) {
        GPUVAddr base = (page_index << big_page_bits) + offset;
        MemoryOperation(base, copy_amount, false, mapped_normal, do_nothing, do_nothing);
    };
    MemoryOperation(gpu_addr, size, true, mapped_big, do_nothing, flush_short_pages);
}

bool MemoryManager::IsMemoryDirty(GPUVAddr gpu_addr, size_t size,
                                  VideoCommon::CacheType which) const {
    bool result = false;
    auto do_nothing = [&]([[maybe_unused]] std::size_t page_index,
                          [[maybe_unused]] std::size_t offset,
                          [[maybe_unused]] std::size_t copy_amount) { return false; };

    auto mapped_normal = [&](std::size_t page_index, std::size_t offset, std::size_t copy_amount) {
        const DAddr dev_addr_base =
            (static_cast<DAddr>(page_table[page_index]) << cpu_page_bits) + offset;
        result |= rasterizer->MustFlushRegion(dev_addr_base, copy_amount, which);
        return result;
    };
    auto mapped_big = [&](std::size_t page_index, std::size_t offset, std::size_t copy_amount) {
        const DAddr dev_addr_base =
            (static_cast<DAddr>(big_page_table_dev[page_index]) << cpu_page_bits) + offset;
        result |= rasterizer->MustFlushRegion(dev_addr_base, copy_amount, which);
        return result;
    };
    auto check_short_pages = [&](std::size_t page_index, std::size_t offset,
                                 std::size_t copy_amount) {
        GPUVAddr base = (page_index << big_page_bits) + offset;
        MemoryOperation(base, copy_amount, false, mapped_normal, do_nothing, do_nothing);
        return result;
    };
    MemoryOperation(gpu_addr, size, true, mapped_big, do_nothing, check_short_pages);
    return result;
}

size_t MemoryManager::MaxContinuousRange(GPUVAddr gpu_addr, size_t size) const {
    std::optional<DAddr> old_page_addr{};
    size_t range_so_far = 0;
    bool result{false};
    auto fail = [&]([[maybe_unused]] std::size_t page_index, [[maybe_unused]] std::size_t offset,
                    std::size_t copy_amount) {
        result = true;
        return true;
    };
    auto short_check = [&](std::size_t page_index, std::size_t offset, std::size_t copy_amount) {
        const DAddr dev_addr_base =
            (static_cast<DAddr>(page_table[page_index]) << cpu_page_bits) + offset;
        if (old_page_addr && *old_page_addr != dev_addr_base) {
            result = true;
            return true;
        }
        range_so_far += copy_amount;
        old_page_addr = {dev_addr_base + copy_amount};
        return false;
    };
    auto big_check = [&](std::size_t page_index, std::size_t offset, std::size_t copy_amount) {
        const DAddr dev_addr_base =
            (static_cast<DAddr>(big_page_table_dev[page_index]) << cpu_page_bits) + offset;
        if (old_page_addr && *old_page_addr != dev_addr_base) {
            return true;
        }
        range_so_far += copy_amount;
        old_page_addr = {dev_addr_base + copy_amount};
        return false;
    };
    auto check_short_pages = [&](std::size_t page_index, std::size_t offset,
                                 std::size_t copy_amount) {
        GPUVAddr base = (page_index << big_page_bits) + offset;
        MemoryOperation(base, copy_amount, false, short_check, fail, fail);
        return result;
    };
    MemoryOperation(gpu_addr, size, true, big_check, fail, check_short_pages);
    return range_so_far;
}

size_t MemoryManager::GetMemoryLayoutSize(GPUVAddr gpu_addr, size_t max_size) const {
    std::unique_lock<std::mutex> lock(guard);
    return kind_map.GetContinuousSizeFrom(gpu_addr);
}

void MemoryManager::InvalidateRegion(GPUVAddr gpu_addr, size_t size,
                                     VideoCommon::CacheType which) const {
    auto do_nothing = [&]([[maybe_unused]] std::size_t page_index,
                          [[maybe_unused]] std::size_t offset,
                          [[maybe_unused]] std::size_t copy_amount) {};

    auto mapped_normal = [&](std::size_t page_index, std::size_t offset, std::size_t copy_amount) {
        const DAddr dev_addr_base = (DAddr(page_table[page_index]) << cpu_page_bits) + offset;
        rasterizer->InvalidateRegion(dev_addr_base, copy_amount, which);
    };
    auto mapped_big = [&](std::size_t page_index, std::size_t offset, std::size_t copy_amount) {
        const DAddr dev_addr_base = (DAddr(big_page_table_dev[page_index]) << cpu_page_bits) + offset;
        rasterizer->InvalidateRegion(dev_addr_base, copy_amount, which);
    };
    auto invalidate_short_pages = [&](std::size_t page_index, std::size_t offset, std::size_t copy_amount) {
        GPUVAddr base = (page_index << big_page_bits) + offset;
        MemoryOperation(base, copy_amount, false, mapped_normal, do_nothing, do_nothing);
    };
    MemoryOperation(gpu_addr, size, true, mapped_big, do_nothing, invalidate_short_pages);
}

void MemoryManager::CopyBlock(GPUVAddr gpu_dest_addr, GPUVAddr gpu_src_addr, std::size_t size,
                              VideoCommon::CacheType which) {
    Tegra::Memory::GpuGuestMemoryScoped<u8, GuestMemoryFlags::SafeReadWrite> data(
        *this, gpu_src_addr, size);
    data.SetAddressAndSize(gpu_dest_addr, size);
    FlushRegion(gpu_dest_addr, size, which);
}

bool MemoryManager::IsGranularRange(GPUVAddr gpu_addr, std::size_t size) const {
    if (GetEntry(gpu_addr, true) == EntryType::Mapped) [[likely]] {
        size_t page_index = gpu_addr >> big_page_bits;
        if (IsBigPageContinuous(page_index)) [[likely]] {
            // The offset inside the big page (the page index masked was not one; inherited).
            const std::size_t page{(gpu_addr & big_page_mask) + size};
            return page <= big_page_size;
        }
        const std::size_t page{(gpu_addr & Core::DEVICE_PAGEMASK) + size};
        return page <= Core::DEVICE_PAGESIZE;
    }
    if (GetEntry(gpu_addr, false) != EntryType::Mapped) {
        return false;
    }
    const std::size_t page{(gpu_addr & Core::DEVICE_PAGEMASK) + size};
    return page <= Core::DEVICE_PAGESIZE;
}

bool MemoryManager::IsContinuousRange(GPUVAddr gpu_addr, std::size_t size) const {
    std::optional<DAddr> old_page_addr{};
    bool result{true};
    auto fail = [&]([[maybe_unused]] std::size_t page_index, [[maybe_unused]] std::size_t offset,
                    std::size_t copy_amount) {
        result = false;
        return true;
    };
    auto short_check = [&](std::size_t page_index, std::size_t offset, std::size_t copy_amount) {
        const DAddr dev_addr_base =
            (static_cast<DAddr>(page_table[page_index]) << cpu_page_bits) + offset;
        if (old_page_addr && *old_page_addr != dev_addr_base) {
            result = false;
            return true;
        }
        old_page_addr = {dev_addr_base + copy_amount};
        return false;
    };
    auto big_check = [&](std::size_t page_index, std::size_t offset, std::size_t copy_amount) {
        const DAddr dev_addr_base =
            (static_cast<DAddr>(big_page_table_dev[page_index]) << cpu_page_bits) + offset;
        if (old_page_addr && *old_page_addr != dev_addr_base) {
            result = false;
            return true;
        }
        old_page_addr = {dev_addr_base + copy_amount};
        return false;
    };
    auto check_short_pages = [&](std::size_t page_index, std::size_t offset,
                                 std::size_t copy_amount) {
        GPUVAddr base = (page_index << big_page_bits) + offset;
        MemoryOperation(base, copy_amount, false, short_check, fail, fail);
        return !result;
    };
    MemoryOperation(gpu_addr, size, true, big_check, fail, check_short_pages);
    return result;
}

bool MemoryManager::IsFullyMappedRange(GPUVAddr gpu_addr, std::size_t size) const {
    bool result{true};
    auto fail = [&]([[maybe_unused]] std::size_t page_index, [[maybe_unused]] std::size_t offset,
                    [[maybe_unused]] std::size_t copy_amount) {
        result = false;
        return true;
    };
    auto pass = [&]([[maybe_unused]] std::size_t page_index, [[maybe_unused]] std::size_t offset,
                    [[maybe_unused]] std::size_t copy_amount) { return false; };
    auto check_short_pages = [&](std::size_t page_index, std::size_t offset, std::size_t copy_amount) {
        GPUVAddr base = (page_index << big_page_bits) + offset;
        MemoryOperation(base, copy_amount, false, pass, pass, fail);
        return !result;
    };
    MemoryOperation(gpu_addr, size, true, pass, fail, check_short_pages);
    return result;
}

VideoCommon::ContiguousRun MemoryManager::WalkContiguousRun(GPUVAddr gpu_addr, std::size_t limit) const {
    VideoCommon::ContiguousRun run{.gpu_addr = gpu_addr, .complete = true};
    const std::optional<DAddr> start = GpuToCpuAddress(gpu_addr);
    if (!start) {
        return run;
    }
    run.device_addr = *start;
    std::size_t length = 0;
    while (length < limit) {
        const GPUVAddr current = gpu_addr + length;
        if (!IsWithinGPUAddressRange(current)) {
            break;
        }
        u64 step_bits;
        if (GetEntry(current, true) == EntryType::Mapped) {
            step_bits = big_page_bits;
        } else if (GetEntry(current, false) == EntryType::Mapped) {
            step_bits = page_bits;
        } else {
            break;
        }
        const std::optional<DAddr> device = GpuToCpuAddress(current);
        if (!device || *device != *start + length) {
            break;
        }
        length += Common::AlignDown(current, u64{1} << step_bits) + (u64{1} << step_bits) - current;
    }
    run.complete = length < limit;
    run.size = length;
    return run;
}

std::size_t MemoryManager::DeviceContiguousSize(GPUVAddr gpu_addr, std::size_t max_size) const {
    // docs/speed-round.md V8.3: a kept run serves until a change of the table touches it (protocol in
    // video_core/contiguous_run_cache.h). The walk runs with no lock held: this thread never holds the memo's mutex
    // while it asks for anything else.
    namespace BackStats = VideoCommon::BackStats;
    const auto found = contiguous_runs.Find(gpu_addr, max_size);
    if (found.hit) {
        return static_cast<std::size_t>(found.size);
    }
    // Inventory 7.9.37 (7.9-D23): how many calls still walk the table; decides P5 (per-thread caches).
    if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage, VideoCommon::BackStatsSelection::Level::Medium)) {
        BackStats::Add(BackStats::shared.device_contiguous_walks, 1);
    }
    // Walk past the request so bindings that slide forward through the same run hit the cache.
    const VideoCommon::ContiguousRun run = WalkContiguousRun(gpu_addr, max_size * 2);
    const std::size_t result = static_cast<std::size_t>((std::min<u64>)(run.size, max_size));
    using Store = decltype(contiguous_runs)::StoreResult;
    const Store stored = contiguous_runs.Store(found.ticket, run);
    if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage, VideoCommon::BackStatsSelection::Level::Medium)) {
        if (stored == Store::KeptEvictingValid) {
            BackStats::Add(BackStats::shared.contiguous_valid_evicted, 1);
        } else if (stored == Store::NotKeptChange) {
            BackStats::Add(BackStats::shared.contiguous_walks_not_kept, 1);
        }
    }
    return result;
}

boost::container::small_vector<std::pair<GPUVAddr, std::size_t>, 32>
MemoryManager::GetSubmappedRange(GPUVAddr gpu_addr, std::size_t size) const {
    boost::container::small_vector<std::pair<GPUVAddr, std::size_t>, 32> result{};
    GetSubmappedRangeImpl<true>(gpu_addr, size, result);
    return result;
}

template <bool is_gpu_address>
void MemoryManager::GetSubmappedRangeImpl(GPUVAddr gpu_addr, std::size_t size, boost::container::small_vector<std::pair<std::conditional_t<is_gpu_address, GPUVAddr, DAddr>, std::size_t>, 32>& result)
    const {
    std::optional<std::pair<std::conditional_t<is_gpu_address, GPUVAddr, DAddr>, std::size_t>> last_segment{};
    std::optional<DAddr> old_page_addr{};
    const auto split = [&last_segment, &result]([[maybe_unused]] std::size_t page_index,
                                                [[maybe_unused]] std::size_t offset,
                                                [[maybe_unused]] std::size_t copy_amount) {
        if (last_segment) {
            result.push_back(*last_segment);
            last_segment = std::nullopt;
        }
    };
    const auto extend_size_big = [this, &split, &old_page_addr,
                                  &last_segment](std::size_t page_index, std::size_t offset,
                                                 std::size_t copy_amount) {
        const DAddr dev_addr_base =
            (static_cast<DAddr>(big_page_table_dev[page_index]) << cpu_page_bits) + offset;
        if (old_page_addr) {
            if (*old_page_addr != dev_addr_base) {
                split(0, 0, 0);
            }
        }
        old_page_addr = {dev_addr_base + copy_amount};
        if (!last_segment) {
            if constexpr (is_gpu_address) {
                const GPUVAddr new_base_addr = (page_index << big_page_bits) + offset;
                last_segment = {new_base_addr, copy_amount};
            } else {
                last_segment = {dev_addr_base, copy_amount};
            }
        } else {
            last_segment->second += copy_amount;
        }
    };
    const auto extend_size_short = [this, &split, &old_page_addr,
                                    &last_segment](std::size_t page_index, std::size_t offset,
                                                   std::size_t copy_amount) {
        const DAddr dev_addr_base =
            (static_cast<DAddr>(page_table[page_index]) << cpu_page_bits) + offset;
        if (old_page_addr) {
            if (*old_page_addr != dev_addr_base) {
                split(0, 0, 0);
            }
        }
        old_page_addr = {dev_addr_base + copy_amount};
        if (!last_segment) {
            if constexpr (is_gpu_address) {
                const GPUVAddr new_base_addr = (page_index << page_bits) + offset;
                last_segment = {new_base_addr, copy_amount};
            } else {
                last_segment = {dev_addr_base, copy_amount};
            }
        } else {
            last_segment->second += copy_amount;
        }
    };
    auto do_short_pages = [&](std::size_t page_index, std::size_t offset, std::size_t copy_amount) {
        GPUVAddr base = (page_index << big_page_bits) + offset;
        MemoryOperation(base, copy_amount, false, extend_size_short, split, split);
    };
    MemoryOperation(gpu_addr, size, true, extend_size_big, split, do_short_pages);
    split(0, 0, 0);
}

void MemoryManager::FlushCachingSlow() {
    // Flush from the invalidate accumulator
    boost::container::small_vector<std::pair<DAddr, std::size_t>, 32> page_stash_local;
    if (accumulator.InvalidateAll([this, &page_stash_local](GPUVAddr addr, size_t size) {
        GetSubmappedRangeImpl<false>(addr, size, page_stash_local);
    })) {
        if (FlushBatchProbes()) {
            // V10.3 item 4: the batch's origins, for InnerInvalidation on this same thread to count with its effect.
            VideoCommon::BackStats::flush_batch_origins = std::exchange(flush_origins, u8{0});
        }
        rasterizer->InnerInvalidation(page_stash_local);
    }
}

const u8* MemoryManager::GetSpan(const GPUVAddr src_addr, const std::size_t size) const {
    if (!IsContinuousRange(src_addr, size)) {
        return nullptr;
    }
    auto dev_addr = GpuToCpuAddress(src_addr);
    if (dev_addr) {
        return memory.GetSpan(*dev_addr, size);
    }
    return nullptr;
}

u8* MemoryManager::GetSpan(const GPUVAddr src_addr, const std::size_t size) {
    if (!IsContinuousRange(src_addr, size)) {
        return nullptr;
    }
    auto dev_addr = GpuToCpuAddress(src_addr);
    if (dev_addr) {
        return memory.GetSpan(*dev_addr, size);
    }
    return nullptr;
}

} // namespace Tegra
