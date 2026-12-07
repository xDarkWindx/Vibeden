// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "common/common_types.h"
#include "video_core/native_root_table.h"
#include "video_core/page_ledger.h"

namespace VideoCommon {

/// P2-A (docs/critical-path-study.md 10.245, 10.247, 10.248): pure cross-tick state machine of
/// BufferCacheRuntime::UniformPool (`uniform_keep_reuse=pool|pool-verify`) and NativeRootTables
/// upload caching, kept free of Vulkan types so unit tests exercise the production logic directly.
struct UniformPoolState {
    static constexpr std::size_t NumChunks = 4;
    static constexpr u32 ChunkSize = 8u * 1024u * 1024u;
    static constexpr std::size_t NumSets = 512;
    static constexpr std::size_t Ways = 4;
    static constexpr std::size_t Slots = NumSets * Ways;
    static constexpr std::size_t NumRootTables = Tegra::NativeRootTables::Count;
    static_assert(Slots == UniformPoolPages::kSlots);
    static_assert(NumRootTables == 8);

    struct ChunkState {
        u32 offset{};
        u64 tick{};
        bool allocated{};
    };

    struct Allocation {
        u8 chunk{};
        u32 offset{};
    };

    struct EntryState {
        u64 guest_device_addr{};
        u64 last_used_tick{};
        u32 offset{};
        u32 size{};
        u8 chunk{};
        bool valid{};
    };
    static_assert(sizeof(EntryState) == 32, "both ways of a 2-way set fit in one 64-byte cache line");

    struct RootTableEntry {
        const void* owner{};
        u64 generation{};
        u32 offset{};
        u32 size{};
        u8 chunk{};
        bool valid{};
    };

    std::array<ChunkState, NumChunks> chunks{};
    u8 active_chunk{0};
    alignas(64) std::array<EntryState, Slots> entries{};
    std::array<u8, NumSets> next_way{};
    UniformPoolPages pages;
    u64 live_min_page{~u64{0}};
    u64 live_max_page{0};
    std::array<RootTableEntry, NumRootTables> root_tables{};
    std::unique_ptr<std::array<std::vector<u8>, Slots>> verify_shadows;

    u64 same_tick_hits{};
    u64 cross_tick_hits{};
    u64 hit_bytes{};
    u64 copied_bytes{};
    u64 evictions{};
    u64 chunk_fallbacks{};
    u64 root_hits{};
    u64 root_misses{};
    u64 root_verify_mismatches{};

    [[nodiscard]] static constexpr u64 AlignOffset(u32 value, u32 alignment) noexcept {
        if (alignment <= 1) {
            return value;
        }
        const u64 mask = static_cast<u64>(alignment) - 1;
        return (static_cast<u64>(value) + mask) & ~mask;
    }

    [[nodiscard]] static constexpr std::size_t SetIndex(u64 addr, u32 size) noexcept {
        // UBOs are commonly 256-byte aligned; shifting by 8 spreads 512 consecutive 256 B blocks
        // across all 512 sets with zero collisions while folding low 16 B bits and size for sub-256 B UBOs.
        return static_cast<std::size_t>(
            ((addr >> 8) ^ (addr >> 17) ^ ((addr >> 4) & 0xFULL) ^ (static_cast<u64>(size) >> 4)) &
            (NumSets - 1));
    }

    [[nodiscard]] static constexpr std::size_t SlotIndex(std::size_t set_idx,
                                                         std::size_t way) noexcept {
        return set_idx * Ways + way;
    }

    /// Reserves `size` bytes aligned to `alignment` in an upload chunk, recycling a full chunk
    /// only when `is_free(chunks[cand].tick)` confirms both the GPU and any render-thread cap
    /// (`scheduler.IsFree`) have retired its last recorded read. Returns nullopt without waiting
    /// when all 4 chunks are still in flight so the caller falls back to `staging_pool.Request`.
    template <class IsFreeFn, class AllocateChunkFn>
    [[nodiscard]] std::optional<Allocation> AllocateSpace(u32 size, u32 alignment, u64 current_tick,
                                                          IsFreeFn&& is_free,
                                                          AllocateChunkFn&& allocate_chunk) {
        if (size == 0 || size > ChunkSize) {
            ++chunk_fallbacks;
            return std::nullopt;
        }
        if (chunks[active_chunk].allocated) {
            const u64 aligned_offset = AlignOffset(chunks[active_chunk].offset, alignment);
            if (aligned_offset + size <= ChunkSize) {
                chunks[active_chunk].offset = static_cast<u32>(aligned_offset + size);
                chunks[active_chunk].tick = current_tick;
                return Allocation{active_chunk, static_cast<u32>(aligned_offset)};
            }
        }
        for (std::size_t step = 0; step < NumChunks; ++step) {
            const auto cand = static_cast<u8>((active_chunk + 1 + step) % NumChunks);
            if (!chunks[cand].allocated) {
                if (!allocate_chunk(cand)) {
                    break;
                }
                chunks[cand].allocated = true;
                chunks[cand].offset = size;
                chunks[cand].tick = current_tick;
                active_chunk = cand;
                return Allocation{cand, 0};
            }
            if (is_free(chunks[cand].tick)) {
                for (std::size_t s = 0; s < Slots; ++s) {
                    if (entries[s].valid && entries[s].chunk == cand) {
                        entries[s].valid = false;
                        pages.Remove(s);
                    }
                }
                for (std::size_t r = 0; r < NumRootTables; ++r) {
                    if (root_tables[r].valid && root_tables[r].chunk == cand) {
                        root_tables[r].valid = false;
                    }
                }
                chunks[cand].offset = size;
                chunks[cand].tick = current_tick;
                active_chunk = cand;
                return Allocation{cand, 0};
            }
        }
        ++chunk_fallbacks;
        return std::nullopt;
    }

    /// Looks up a live pooled UBO across ticks, checking a caller-held L1D slot hint first to avoid
    /// hashing and scanning 2 cache lines on repeated per-stage UBO bindings.
    [[nodiscard]] EntryState* FindUniformWithHint(u16& slot_hint, u64 addr, u32 size,
                                                  u64 current_tick) noexcept {
        if (slot_hint < Slots) [[likely]] {
            EntryState& hinted = entries[slot_hint];
            if (hinted.valid && hinted.guest_device_addr == addr && hinted.size == size) [[likely]] {
                if (hinted.last_used_tick == current_tick) [[likely]] {
                    ++same_tick_hits;
                } else {
                    ++cross_tick_hits;
                    hinted.last_used_tick = current_tick;
                    chunks[hinted.chunk].tick = current_tick;
                }
                hit_bytes += size;
                return &hinted;
            }
        }
        EntryState* const found = FindUniform(addr, size, current_tick);
        if (found != nullptr) {
            slot_hint = static_cast<u16>(found - entries.data());
        }
        return found;
    }

    /// Looks up a live pooled UBO across ticks and extends its backing chunk's GPU lifetime tick
    /// to `current_tick` so a subsequent recycle never overwrites a re-bound chunk in flight.
    [[nodiscard]] EntryState* FindUniform(u64 addr, u32 size, u64 current_tick) noexcept {
        const std::size_t set_idx = SetIndex(addr, size);
        EntryState* const set_base = &entries[set_idx * Ways];
        for (std::size_t way = 0; way < Ways; ++way) {
            EntryState& entry = set_base[way];
            if (entry.valid && entry.guest_device_addr == addr && entry.size == size) {
                if (entry.last_used_tick == current_tick) [[likely]] {
                    ++same_tick_hits;
                } else {
                    ++cross_tick_hits;
                    entry.last_used_tick = current_tick;
                    chunks[entry.chunk].tick = current_tick;
                }
                hit_bytes += size;
                if (next_way[set_idx] == way) {
                    next_way[set_idx] = static_cast<u8>((way + 1) & (Ways - 1));
                }
                return &entry;
            }
        }
        return nullptr;
    }

    /// Inserts or replaces an entry in the set and registers its pages in `pages`.
    std::size_t InsertUniform(u64 addr, u32 size, u8 chunk, u32 chunk_offset, u64 current_tick) {
        const std::size_t set_idx = SetIndex(addr, size);
        EntryState* const set_base = &entries[set_idx * Ways];
        std::size_t chosen_way = next_way[set_idx];
        std::size_t empty_way = Ways;
        for (std::size_t way = 0; way < Ways; ++way) {
            const EntryState& cand = set_base[way];
            if (!cand.valid) {
                if (empty_way == Ways) {
                    empty_way = way;
                }
            } else if (cand.guest_device_addr == addr && cand.size == size) {
                chosen_way = way;
                empty_way = Ways;
                break;
            }
        }
        if (empty_way != Ways) {
            chosen_way = empty_way;
        }
        const std::size_t slot = set_idx * Ways + chosen_way;
        EntryState& entry = entries[slot];
        if (entry.valid && (entry.guest_device_addr != addr || entry.size != size)) {
            ++evictions;
        }
        entry.guest_device_addr = addr;
        entry.offset = chunk_offset;
        entry.size = size;
        entry.chunk = chunk;
        entry.last_used_tick = current_tick;
        entry.valid = true;
        if (verify_shadows) [[unlikely]] {
            (*verify_shadows)[slot].clear();
        }
        // pages.Add updates slot ownership in place (no-op when the replacement stays on the same page span).
        pages.Add(slot, addr, size);
        if (size != 0) {
            const u64 first_page = addr >> RenderPages::kPageBits;
            const u64 last_page = (addr + size - 1) >> RenderPages::kPageBits;
            if (first_page < live_min_page) {
                live_min_page = first_page;
            }
            if (last_page > live_max_page) {
                live_max_page = last_page;
            }
        }
        next_way[set_idx] = static_cast<u8>((chosen_way + 1) & (Ways - 1));
        return slot;
    }

    /// Looks up a cached NativeRootTables bank keyed by `{owner, bank, generation, size}` so two
    /// channels at `generation == 0` never alias, stamping the backing chunk's tick on a hit.
    [[nodiscard]] RootTableEntry* FindRootTable(const void* owner, u32 bank, u64 generation,
                                                u32 size, u64 current_tick) noexcept {
        if (owner == nullptr || !Tegra::NativeRootTables::IsBank(bank)) {
            return nullptr;
        }
        RootTableEntry& rt = root_tables[bank - Tegra::NativeRootTables::FirstBank];
        if (!rt.valid || rt.owner != owner || rt.generation != generation || rt.size != size) {
            return nullptr;
        }
        chunks[rt.chunk].tick = current_tick;
        ++root_hits;
        return &rt;
    }

    void InsertRootTable(const void* owner, u32 bank, u64 generation, u32 size, u8 chunk,
                         u32 chunk_offset) noexcept {
        if (owner == nullptr || !Tegra::NativeRootTables::IsBank(bank)) {
            return;
        }
        RootTableEntry& rt = root_tables[bank - Tegra::NativeRootTables::FirstBank];
        rt.owner = owner;
        rt.generation = generation;
        rt.offset = chunk_offset;
        rt.size = size;
        rt.chunk = chunk;
        rt.valid = true;
    }

    /// Invalidates all pooled UBO entries overlapping `[addr, end)`.
    void InvalidateRange(u64 addr, u64 end) {
        if (end <= addr || (pages.Pages() == 0 && !pages.Lost())) {
            return;
        }
        // Single-page and bounding-box fast reject: ~95%+ of writes touch pages with no live pooled UBO.
        const u64 first_page = addr >> RenderPages::kPageBits;
        const u64 last_page = (end - 1) >> RenderPages::kPageBits;
        if (last_page < live_min_page || first_page > live_max_page) [[likely]] {
            return;
        }
        if (first_page == last_page && !pages.MayHoldSinglePage(first_page)) [[likely]] {
            return;
        }
        const auto remove = [&](std::size_t slot) {
            auto& entry = entries[slot];
            if (!entry.valid) {
                return;
            }
            const u64 entry_end = entry.size > ~u64{0} - entry.guest_device_addr
                                      ? ~u64{0}
                                      : entry.guest_device_addr + entry.size;
            if (entry.guest_device_addr < end && addr < entry_end) {
                // Drop only the lookup. The chunk retains the upload until its GPU tick completes.
                entry.valid = false;
                pages.Remove(slot);
            }
        };
        const auto answer = pages.ForEachCandidate(addr, end - addr, remove);
        if (answer == UniformPoolPages::Answer::Doubt) [[unlikely]] {
            for (std::size_t slot = 0; slot < entries.size(); ++slot) {
                remove(slot);
            }
        }
    }

    /// Drops only guest-RAM uniform entries (`entries`, `pages`) while leaving `root_tables`
    /// (CPU-side command-stream constants keyed by owner/generation) and chunks untouched.
    void ClearUniformEntries() {
        for (auto& entry : entries) {
            entry.valid = false;
        }
        pages.Clear();
        live_min_page = ~u64{0};
        live_max_page = 0;
    }

    /// Recomputes a 64-bit page filter mask over the currently live uniform entries so stale
    /// bits from evicted/invalidated entries can be scrubbed without clearing the pool.
    template <class PageMaskFn>
    [[nodiscard]] u64 LivePageFilterMask(PageMaskFn&& page_mask) const noexcept {
        u64 mask = 0;
        for (const auto& entry : entries) {
            if (entry.valid) {
                mask |= page_mask(entry.guest_device_addr, entry.size);
            }
        }
        return mask;
    }

    /// Drops all lookup entries (`entries`, `root_tables`, `pages`) while leaving every chunk's
    /// `offset`, `tick`, and `allocated` state untouched so in-flight GPU reads remain intact.
    void ClearLookup() {
        for (auto& entry : entries) {
            entry.valid = false;
        }
        for (auto& rt : root_tables) {
            rt.valid = false;
        }
        pages.Clear();
        live_min_page = ~u64{0};
        live_max_page = 0;
    }

    void SetShadowBytes(std::size_t slot, std::span<const u8> bytes) {
        if (slot >= Slots) {
            return;
        }
        if (!verify_shadows) {
            verify_shadows = std::make_unique<std::array<std::vector<u8>, Slots>>();
        }
        (*verify_shadows)[slot].assign(bytes.begin(), bytes.end());
    }

    [[nodiscard]] std::span<const u8> ShadowBytes(std::size_t slot) const noexcept {
        if (!verify_shadows || slot >= Slots) {
            return {};
        }
        return (*verify_shadows)[slot];
    }

    /// Pure PoolVerify check shared between `BufferCacheRuntime::VerifyPooledUniform` and unit tests
    /// (`10.255 P2-A-D2`): checks both `shadow_bytes` and `chunk_mapped[entry.offset..+size]`.
    [[nodiscard]] static bool VerifyEntryBytes(const EntryState& entry,
                                               std::span<const u8> shadow_bytes,
                                               std::span<const u8> chunk_mapped,
                                               std::span<const u8> guest_bytes,
                                               bool& comparable) noexcept {
        comparable = true;
        if (shadow_bytes.size() != guest_bytes.size()) {
            return false;
        }
        if (static_cast<std::size_t>(entry.offset) > chunk_mapped.size() ||
            guest_bytes.size() > chunk_mapped.size() - static_cast<std::size_t>(entry.offset)) {
            return false;
        }
        if (guest_bytes.empty()) {
            return true;
        }
        return std::memcmp(shadow_bytes.data(), guest_bytes.data(), guest_bytes.size()) == 0 &&
               std::memcmp(chunk_mapped.data() + entry.offset, guest_bytes.data(),
                           guest_bytes.size()) == 0;
    }
};

/// Fast-path gate at the top of `BindHostGraphicsUniformBuffer` (10.247 item 2).
[[nodiscard]] constexpr bool CanTryUniformPoolFastPath(bool uniform_pool_enabled, bool is_pool_mode,
                                                       u64 device_addr, u32 size,
                                                       bool has_host_buffer,
                                                       bool descriptors_full_probe,
                                                       bool unified_memory_probe) noexcept {
    return uniform_pool_enabled && is_pool_mode && device_addr != 0 && size != 0 &&
           has_host_buffer && !descriptors_full_probe && !unified_memory_probe;
}

/// Fast-stream vs cached-GPU-buffer decision in `BindHostGraphicsUniformBuffer` (10.247 item 2).
/// Overload taking a callable preserves short-circuit evaluation (`10.255 P2-A-D1`): misaligned Vulkan
/// bindings return `true` without invoking `maybe_gpu_modified`.
template <class MaybeGpuModifiedFn>
    requires std::invocable<MaybeGpuModifiedFn&>
[[nodiscard]] constexpr bool ShouldUseFastUniformBuffer(
    bool has_host_buffer, u32 offset, u32 alignment, u32 size, u32 skip_cache_size,
    MaybeGpuModifiedFn&& maybe_gpu_modified, bool is_opengl = false) {
    const bool needs_alignment_stream =
        !is_opengl && has_host_buffer && alignment > 1 && (offset % alignment) != 0;
    if (needs_alignment_stream) {
        return true;
    }
    if (!has_host_buffer || size > skip_cache_size) {
        return false;
    }
    return !maybe_gpu_modified();
}

[[nodiscard]] constexpr bool ShouldUseFastUniformBuffer(bool has_host_buffer, u32 offset,
                                                        u32 alignment, u32 size,
                                                        u32 skip_cache_size,
                                                        bool maybe_gpu_modified,
                                                        bool is_opengl = false) noexcept {
    const bool needs_alignment_stream =
        !is_opengl && has_host_buffer && alignment > 1 && (offset % alignment) != 0;
    return needs_alignment_stream ||
           (has_host_buffer && size <= skip_cache_size && !maybe_gpu_modified);
}

} // namespace VideoCommon
