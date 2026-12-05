// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>

namespace VideoCommon::ConfirmedGpuImages {

/// docs/critical-path-study.md 10.256 (P2-B): pure, lock-free descriptor and seqlock publication table of clean,
/// non-sparse, single-sample GPU-modified images that E may use to prove a !must_accelerate Fermi2D surface copy
/// will stay GPU-accelerated without catching the render thread up.

enum class SurfaceKind : std::uint8_t {
    BlockLinear2D = 0,
    Linear = 1,
    Other = 2,
};

struct SurfaceDescriptor {
    std::uint32_t format{};          ///< VideoCore::Surface::PixelFormat value
    std::uint32_t bytes_per_block{}; ///< VideoCore::Surface::BytesPerBlock(format)
    bool is_color{};                 ///< True when surface format is ColorTexture
    SurfaceKind kind{SurfaceKind::Other};
    std::uint32_t width{};
    std::uint32_t height{};
    std::uint32_t pitch{};        ///< Meaningful when kind == Linear
    std::uint32_t block_width{};  ///< Meaningful when kind == BlockLinear2D
    std::uint32_t block_height{}; ///< Meaningful when kind == BlockLinear2D
    std::uint32_t block_depth{};  ///< Meaningful when kind == BlockLinear2D
};

struct ConfirmedEntry {
    std::uint32_t image_id{};
    std::uint32_t slot_generation{};
    std::uint64_t cpu_addr{};
    std::uint64_t size{};
    std::uint64_t gpu_addr{};
    std::uint64_t as_id{};
    std::uint64_t map_gen{};
    std::uint64_t modification_tick{};
    std::uint64_t confirmed_packet{};
    SurfaceDescriptor surface{};
};

struct ProofMatch {
    bool hit{};
    ConfirmedEntry entry{};
};

enum class ProvenMissReason : std::uint8_t {
    None = 0,
    CpuOnlyMarks,
    NotInTable,
    PendingTarget,
    ConcurrentUpdate,
    MapChanged,
    GeomOrFormat,
    Unnamed,
};

struct BlitProof {
    bool proven{};
    bool matched_src{};
    bool matched_dst{};
    ConfirmedEntry matched_entry{};
    ProvenMissReason miss_reason{ProvenMissReason::None};
};

[[nodiscard]] constexpr bool RangesOverlap(std::uint64_t a_start, std::uint64_t a_size, std::uint64_t b_start,
                                           std::uint64_t b_size) noexcept {
    if (a_size == 0 || b_size == 0) {
        return false;
    }
    const std::uint64_t a_last = a_start + (a_size - 1);
    const std::uint64_t b_last = b_start + (b_size - 1);
    if (a_last < a_start || b_last < b_start) {
        return true;
    }
    return !(a_last < b_start || b_last < a_start);
}

[[nodiscard]] constexpr bool DescriptorsEqual(const SurfaceDescriptor& a, const SurfaceDescriptor& b) noexcept {
    if (a.format != b.format || a.bytes_per_block != b.bytes_per_block || a.is_color != b.is_color ||
        a.kind != b.kind || a.width != b.width || a.height != b.height) {
        return false;
    }
    if (a.kind == SurfaceKind::Linear) {
        return a.pitch == b.pitch;
    }
    if (a.kind == SurfaceKind::BlockLinear2D) {
        return a.block_width == b.block_width && a.block_height == b.block_height && a.block_depth == b.block_depth;
    }
    return a.pitch == b.pitch && a.block_width == b.block_width && a.block_height == b.block_height &&
           a.block_depth == b.block_depth;
}

/// P2-B-B1: Linear lookups in TextureCache::FindImage never apply RelaxedOptions::Format (BytesPerBlock
/// depth/color matching), so Linear entries require an exact PixelFormat match. BlockLinear2D entries allow
/// depth/color BytesPerBlock relaxation only when the copy enables depth blit deduction (src.format == dst.format
/// with point filter).
[[nodiscard]] constexpr bool FormatMatchesForBlitLookup(const SurfaceDescriptor& entry, const SurfaceDescriptor& query,
                                                         bool allow_depth_color_relaxation) noexcept {
    if (entry.bytes_per_block == 0 || entry.bytes_per_block != query.bytes_per_block) {
        return false;
    }
    if (entry.format == query.format) {
        return true;
    }
    if (entry.kind == SurfaceKind::Linear || query.kind == SurfaceKind::Linear) {
        return false;
    }
    return allow_depth_color_relaxation && !entry.is_color && query.is_color;
}

[[nodiscard]] constexpr bool MatchesConfirmedSurface(const SurfaceDescriptor& entry, const SurfaceDescriptor& query,
                                                      bool allow_depth_color_relaxation) noexcept {
    if (entry.kind != query.kind ||
        (entry.kind != SurfaceKind::BlockLinear2D && entry.kind != SurfaceKind::Linear)) {
        return false;
    }
    if (entry.width == 0 || entry.height == 0 || entry.width != query.width || entry.height != query.height) {
        return false;
    }
    if (entry.kind == SurfaceKind::Linear) {
        if (entry.pitch == 0 || entry.pitch != query.pitch) {
            return false;
        }
    } else {
        if (entry.block_width != query.block_width || entry.block_height != query.block_height ||
            entry.block_depth != query.block_depth) {
            return false;
        }
    }
    return FormatMatchesForBlitLookup(entry, query, allow_depth_color_relaxation);
}

/// Single-writer Boehm C++20 DRF atomic seqlock table updated solely under TextureCache::mutex and read lock-free
/// on E. All shared fields in Slot are std::atomic so concurrent readers never incur a C++ data race.
class Table {
public:
    static constexpr std::size_t Capacity = 64;

    [[nodiscard]] bool ContainsLive(std::uint32_t image_id) const noexcept {
        std::uint64_t m = live_mask_;
        while (m != 0) {
            const std::size_t idx = static_cast<std::size_t>(std::countr_zero(m));
            m &= (m - 1);
            if (shadow_[idx].image_id == image_id) {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] bool StillConfirmed(std::uint32_t image_id, std::uint32_t slot_generation) const noexcept {
        if (slot_generation == 0) {
            return false;
        }
        std::uint64_t m = live_mask_;
        while (m != 0) {
            const std::size_t idx = static_cast<std::size_t>(std::countr_zero(m));
            m &= (m - 1);
            if (shadow_[idx].image_id == image_id && shadow_[idx].slot_generation == slot_generation) {
                return true;
            }
        }
        return false;
    }

    void Publish(const ConfirmedEntry& entry) noexcept {
        std::size_t target = Capacity;
        std::uint64_t m = live_mask_;
        while (m != 0) {
            const std::size_t idx = static_cast<std::size_t>(std::countr_zero(m));
            m &= (m - 1);
            if (shadow_[idx].image_id == entry.image_id) {
                target = idx;
                break;
            }
        }
        bool keep_generation = false;
        std::uint32_t existing_gen = 0;
        if (target != Capacity) {
            const ConfirmedEntry& prev = shadow_[target];
            if (prev.cpu_addr == entry.cpu_addr && prev.size == entry.size && prev.gpu_addr == entry.gpu_addr &&
                prev.as_id == entry.as_id && DescriptorsEqual(prev.surface, entry.surface)) {
                keep_generation = true;
                existing_gen = prev.slot_generation;
            }
        } else if (~live_mask_ != 0ULL) {
            target = static_cast<std::size_t>(std::countr_zero(~live_mask_));
        } else {
            target = 0;
            for (std::size_t i = 1; i < Capacity; ++i) {
                if (shadow_[i].modification_tick < shadow_[target].modification_tick) {
                    target = i;
                }
            }
        }
        ConfirmedEntry stored = entry;
        if (keep_generation && existing_gen != 0) {
            stored.slot_generation = existing_gen;
        } else if (stored.slot_generation == 0) {
            stored.slot_generation = NextGeneration();
        }
        WriteSlot(target, true, stored);
    }

    bool TryRefreshLive(std::uint32_t image_id, std::uint64_t as_id, std::uint64_t map_gen, std::uint64_t packet,
                        std::uint64_t modification_tick) noexcept {
        std::uint64_t m = live_mask_;
        while (m != 0) {
            const std::size_t idx = static_cast<std::size_t>(std::countr_zero(m));
            m &= (m - 1);
            ConfirmedEntry& cur = shadow_[idx];
            if (cur.image_id == image_id && cur.as_id == as_id) {
                cur.modification_tick = modification_tick;
                if (cur.confirmed_packet != packet || cur.map_gen != map_gen) {
                    ConfirmedEntry updated = cur;
                    updated.confirmed_packet = packet;
                    updated.map_gen = map_gen;
                    WriteSlot(idx, true, updated);
                }
                return true;
            }
        }
        return false;
    }

    void EvictImage(std::uint32_t image_id) noexcept {
        std::uint64_t m = live_mask_;
        while (m != 0) {
            const std::size_t idx = static_cast<std::size_t>(std::countr_zero(m));
            m &= (m - 1);
            if (shadow_[idx].image_id == image_id) {
                WriteSlot(idx, false, {});
            }
        }
    }

    void EvictRange(std::uint64_t cpu_addr, std::uint64_t size) noexcept {
        if (size == 0) {
            return;
        }
        std::uint64_t m = live_mask_;
        while (m != 0) {
            const std::size_t idx = static_cast<std::size_t>(std::countr_zero(m));
            m &= (m - 1);
            if (RangesOverlap(shadow_[idx].cpu_addr, shadow_[idx].size, cpu_addr, size)) {
                WriteSlot(idx, false, {});
            }
        }
    }

    void EvictGpuRange(std::uint64_t as_id, std::uint64_t gpu_addr, std::uint64_t size) noexcept {
        if (size == 0) {
            return;
        }
        std::uint64_t m = live_mask_;
        while (m != 0) {
            const std::size_t idx = static_cast<std::size_t>(std::countr_zero(m));
            m &= (m - 1);
            if (shadow_[idx].as_id == as_id && RangesOverlap(shadow_[idx].gpu_addr, shadow_[idx].size, gpu_addr, size)) {
                WriteSlot(idx, false, {});
            }
        }
    }

    void EvictAll() noexcept {
        std::uint64_t m = live_mask_;
        while (m != 0) {
            const std::size_t idx = static_cast<std::size_t>(std::countr_zero(m));
            m &= (m - 1);
            WriteSlot(idx, false, {});
        }
    }

    /// Test helper: opens an odd seqlock sequence on slot `preferred_idx` matching WriteSlot's Boehm fence protocol.
    [[nodiscard]] std::size_t BeginSlotWriteForTest(std::size_t preferred_idx) noexcept {
        const std::size_t idx = preferred_idx < Capacity ? preferred_idx : 0;
        Slot& s = slots_[idx];
        const std::uint64_t seq = s.seq.load(std::memory_order_relaxed);
        s.seq.store(seq + 1, std::memory_order_relaxed);
        ReleaseFence();
        live_mask_ |= (std::uint64_t{1} << idx);
        published_mask_.store(live_mask_, std::memory_order_release);
        return idx;
    }

    /// Test helper: finishes an in-progress slot write started by BeginSlotWriteForTest and returns seq to even.
    void EndSlotWriteForTest(std::size_t idx, bool is_valid, const ConfirmedEntry& entry) noexcept {
        if (idx >= Capacity) {
            return;
        }
        Slot& s = slots_[idx];
        if (is_valid) {
            ConfirmedEntry stored = entry;
            if (stored.slot_generation == 0) {
                stored.slot_generation = NextGeneration();
            }
            StorePayload(s, stored);
            s.valid.store(true, std::memory_order_relaxed);
            shadow_[idx] = stored;
            live_mask_ |= (std::uint64_t{1} << idx);
        } else {
            s.valid.store(false, std::memory_order_relaxed);
            shadow_[idx] = {};
            live_mask_ &= ~(std::uint64_t{1} << idx);
        }
        const std::uint64_t seq = s.seq.load(std::memory_order_relaxed);
        s.seq.store(seq + 1, std::memory_order_release);
        published_mask_.store(live_mask_, std::memory_order_release);
    }

    [[nodiscard]] ProofMatch ProbeSurface(std::uint64_t as_id, std::uint64_t gpu_addr, std::uint64_t cpu_addr,
                                          std::uint64_t size, std::uint64_t map_gen, const SurfaceDescriptor& query,
                                          bool allow_depth_color_relaxation,
                                          ProvenMissReason& miss_reason) const noexcept {
        miss_reason = ProvenMissReason::NotInTable;
        if (size == 0) {
            miss_reason = ProvenMissReason::GeomOrFormat;
            return {};
        }
        bool saw_concurrent = false;
        bool saw_map_changed = false;
        bool saw_geom_or_format = false;
        std::uint64_t m = published_mask_.load(std::memory_order_acquire);
        while (m != 0) {
            const std::size_t idx = static_cast<std::size_t>(std::countr_zero(m));
            m &= (m - 1);
            ConfirmedEntry cand;
            const ReadStatus status = TryReadSlot(idx, cand);
            if (status == ReadStatus::ConcurrentUpdate) {
                saw_concurrent = true;
                continue;
            }
            if (status != ReadStatus::Ok) {
                continue;
            }
            const bool same_location =
                cand.as_id == as_id && cand.gpu_addr == gpu_addr && cand.cpu_addr == cpu_addr && cand.size == size;
            if (same_location && MatchesConfirmedSurface(cand.surface, query, allow_depth_color_relaxation)) {
                if (cand.map_gen == map_gen) {
                    miss_reason = ProvenMissReason::None;
                    return ProofMatch{true, cand};
                }
                saw_map_changed = true;
                continue;
            }
            const bool overlaps_cpu = RangesOverlap(cand.cpu_addr, cand.size, cpu_addr, size);
            const bool overlaps_gpu = cand.as_id == as_id && RangesOverlap(cand.gpu_addr, cand.size, gpu_addr, size);
            if (same_location || overlaps_cpu || overlaps_gpu) {
                saw_geom_or_format = true;
            }
        }
        if (saw_concurrent) {
            miss_reason = ProvenMissReason::ConcurrentUpdate;
        } else if (saw_map_changed) {
            miss_reason = ProvenMissReason::MapChanged;
        } else if (saw_geom_or_format) {
            miss_reason = ProvenMissReason::GeomOrFormat;
        }
        return {};
    }

private:
    struct alignas(64) Slot {
        std::atomic<std::uint64_t> seq{0};
        std::atomic<bool> valid{false};
        std::atomic<std::uint32_t> image_id{0};
        std::atomic<std::uint32_t> slot_generation{0};
        std::atomic<std::uint64_t> cpu_addr{0};
        std::atomic<std::uint64_t> size{0};
        std::atomic<std::uint64_t> gpu_addr{0};
        std::atomic<std::uint64_t> as_id{0};
        std::atomic<std::uint64_t> map_gen{0};
        std::atomic<std::uint64_t> modification_tick{0};
        std::atomic<std::uint64_t> confirmed_packet{0};
        std::atomic<std::uint32_t> format{0};
        std::atomic<std::uint32_t> bytes_per_block{0};
        std::atomic<bool> is_color{false};
        std::atomic<SurfaceKind> kind{SurfaceKind::Other};
        std::atomic<std::uint32_t> width{0};
        std::atomic<std::uint32_t> height{0};
        std::atomic<std::uint32_t> pitch{0};
        std::atomic<std::uint32_t> block_width{0};
        std::atomic<std::uint32_t> block_height{0};
        std::atomic<std::uint32_t> block_depth{0};
    };

    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    static_assert(std::atomic<std::uint32_t>::is_always_lock_free);
    static_assert(std::atomic<bool>::is_always_lock_free);
    static_assert(std::atomic<SurfaceKind>::is_always_lock_free);

    enum class ReadStatus : std::uint8_t {
        Empty,
        Ok,
        ConcurrentUpdate,
    };

    [[nodiscard]] std::uint32_t NextGeneration() noexcept {
        const std::uint32_t gen = next_generation_++;
        if (next_generation_ == 0) {
            next_generation_ = 1;
        }
        return gen;
    }

    static void StorePayload(Slot& s, const ConfirmedEntry& entry) noexcept {
        s.image_id.store(entry.image_id, std::memory_order_relaxed);
        s.slot_generation.store(entry.slot_generation, std::memory_order_relaxed);
        s.cpu_addr.store(entry.cpu_addr, std::memory_order_relaxed);
        s.size.store(entry.size, std::memory_order_relaxed);
        s.gpu_addr.store(entry.gpu_addr, std::memory_order_relaxed);
        s.as_id.store(entry.as_id, std::memory_order_relaxed);
        s.map_gen.store(entry.map_gen, std::memory_order_relaxed);
        s.modification_tick.store(entry.modification_tick, std::memory_order_relaxed);
        s.confirmed_packet.store(entry.confirmed_packet, std::memory_order_relaxed);
        s.format.store(entry.surface.format, std::memory_order_relaxed);
        s.bytes_per_block.store(entry.surface.bytes_per_block, std::memory_order_relaxed);
        s.is_color.store(entry.surface.is_color, std::memory_order_relaxed);
        s.kind.store(entry.surface.kind, std::memory_order_relaxed);
        s.width.store(entry.surface.width, std::memory_order_relaxed);
        s.height.store(entry.surface.height, std::memory_order_relaxed);
        s.pitch.store(entry.surface.pitch, std::memory_order_relaxed);
        s.block_width.store(entry.surface.block_width, std::memory_order_relaxed);
        s.block_height.store(entry.surface.block_height, std::memory_order_relaxed);
        s.block_depth.store(entry.surface.block_depth, std::memory_order_relaxed);
    }

    static void ReleaseFence() noexcept {
#if defined(__SANITIZE_THREAD__)
        thread_local std::atomic<int> fence_stand_in{0};
        fence_stand_in.fetch_add(0, std::memory_order_seq_cst);
#else
        std::atomic_thread_fence(std::memory_order_release);
#endif
    }

    static void AcquireFence() noexcept {
#if defined(__SANITIZE_THREAD__)
        thread_local std::atomic<int> fence_stand_in{0};
        fence_stand_in.fetch_add(0, std::memory_order_seq_cst);
#else
        std::atomic_thread_fence(std::memory_order_acquire);
#endif
    }

    void WriteSlot(std::size_t idx, bool is_valid, const ConfirmedEntry& entry) noexcept {
        Slot& s = slots_[idx];
        const std::uint64_t seq = s.seq.load(std::memory_order_relaxed);
        s.seq.store(seq + 1, std::memory_order_relaxed);
        ReleaseFence();
        s.valid.store(is_valid, std::memory_order_relaxed);
        if (is_valid) {
            StorePayload(s, entry);
            shadow_[idx] = entry;
            live_mask_ |= (std::uint64_t{1} << idx);
        } else {
            shadow_[idx] = {};
            live_mask_ &= ~(std::uint64_t{1} << idx);
        }
        s.seq.store(seq + 2, std::memory_order_release);
        published_mask_.store(live_mask_, std::memory_order_release);
    }

    [[nodiscard]] ReadStatus TryReadSlot(std::size_t idx, ConfirmedEntry& out) const noexcept {
        const Slot& s = slots_[idx];
        const std::uint64_t s1 = s.seq.load(std::memory_order_acquire);
        if ((s1 & 1ULL) != 0ULL) {
            return ReadStatus::ConcurrentUpdate;
        }
        const bool is_valid = s.valid.load(std::memory_order_relaxed);
        if (is_valid) {
            out.image_id = s.image_id.load(std::memory_order_relaxed);
            out.slot_generation = s.slot_generation.load(std::memory_order_relaxed);
            out.cpu_addr = s.cpu_addr.load(std::memory_order_relaxed);
            out.size = s.size.load(std::memory_order_relaxed);
            out.gpu_addr = s.gpu_addr.load(std::memory_order_relaxed);
            out.as_id = s.as_id.load(std::memory_order_relaxed);
            out.map_gen = s.map_gen.load(std::memory_order_relaxed);
            out.modification_tick = s.modification_tick.load(std::memory_order_relaxed);
            out.confirmed_packet = s.confirmed_packet.load(std::memory_order_relaxed);
            out.surface.format = s.format.load(std::memory_order_relaxed);
            out.surface.bytes_per_block = s.bytes_per_block.load(std::memory_order_relaxed);
            out.surface.is_color = s.is_color.load(std::memory_order_relaxed);
            out.surface.kind = s.kind.load(std::memory_order_relaxed);
            out.surface.width = s.width.load(std::memory_order_relaxed);
            out.surface.height = s.height.load(std::memory_order_relaxed);
            out.surface.pitch = s.pitch.load(std::memory_order_relaxed);
            out.surface.block_width = s.block_width.load(std::memory_order_relaxed);
            out.surface.block_height = s.block_height.load(std::memory_order_relaxed);
            out.surface.block_depth = s.block_depth.load(std::memory_order_relaxed);
        }
        AcquireFence();
        const std::uint64_t s2 = s.seq.load(std::memory_order_relaxed);
        if (s1 != s2) {
            return ReadStatus::ConcurrentUpdate;
        }
        return is_valid ? ReadStatus::Ok : ReadStatus::Empty;
    }

    std::array<Slot, Capacity> slots_{};
    std::atomic<std::uint64_t> published_mask_{0};
    std::uint64_t live_mask_{0};
    std::uint32_t next_generation_{1};
    std::array<ConfirmedEntry, Capacity> shadow_{};
};

/// E-owned ring/window of targets written by posted packets `(played .. posted]` not yet observed finished at
/// `played`. Guards E against trusting stale entries when a posted draw, clear, blit, or compute dispatch overlaps or
/// could reinterpret/replace an entry before our copy's packet plays.
class PendingTargetExclusions {
public:
    static constexpr std::size_t Capacity = 64;

    void Clear() noexcept {
        count_ = 0;
        wildcard_barrier_packet_ = 0;
    }

    void Prune(std::uint64_t played) noexcept {
        std::size_t write = 0;
        for (std::size_t i = 0; i < count_; ++i) {
            if (records_[i].packet > played) {
                records_[write++] = records_[i];
            }
        }
        count_ = write;
        if (wildcard_barrier_packet_ <= played) {
            wildcard_barrier_packet_ = 0;
        }
    }

    void RecordWildcard(std::uint64_t packet) noexcept {
        wildcard_barrier_packet_ = (std::max)(wildcard_barrier_packet_, packet);
    }

    void RecordExactTarget(std::uint64_t packet, std::uint64_t as_id, std::uint64_t gpu_addr, std::uint64_t cpu_addr,
                           std::uint64_t size, const SurfaceDescriptor& surface) noexcept {
        if (packet == 0 || size == 0) {
            return;
        }
        Record(RecordEntry{packet, as_id, gpu_addr, cpu_addr, size, true, surface});
    }

    void RecordOpaqueRange(std::uint64_t packet, std::uint64_t as_id, std::uint64_t gpu_addr, std::uint64_t cpu_addr,
                           std::uint64_t size) noexcept {
        if (packet == 0 || size == 0) {
            return;
        }
        Record(RecordEntry{packet, as_id, gpu_addr, cpu_addr, size, false, {}});
    }

    [[nodiscard]] bool HasWildcardConflict(std::uint64_t played) const noexcept {
        return played < wildcard_barrier_packet_;
    }

    [[nodiscard]] bool HasConflict(const ConfirmedEntry& entry, std::uint64_t played) const noexcept {
        if (entry.confirmed_packet > played) {
            return true;
        }
        if (HasWildcardConflict(played)) {
            return true;
        }
        for (std::size_t i = 0; i < count_; ++i) {
            const RecordEntry& rec = records_[i];
            if (rec.packet <= played) {
                continue;
            }
            const bool cpu_overlap = RangesOverlap(rec.cpu_addr, rec.size, entry.cpu_addr, entry.size);
            const bool gpu_overlap =
                rec.as_id == entry.as_id && RangesOverlap(rec.gpu_addr, rec.size, entry.gpu_addr, entry.size);
            if (!cpu_overlap && !gpu_overlap) {
                continue;
            }
            if (!rec.has_descriptor || rec.as_id != entry.as_id) {
                return true;
            }
            if (rec.gpu_addr != entry.gpu_addr || rec.cpu_addr != entry.cpu_addr || rec.size != entry.size ||
                !DescriptorsEqual(rec.surface, entry.surface)) {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] std::size_t Count() const noexcept {
        return count_;
    }
    [[nodiscard]] std::uint64_t WildcardBarrierPacket() const noexcept {
        return wildcard_barrier_packet_;
    }

private:
    struct RecordEntry {
        std::uint64_t packet{};
        std::uint64_t as_id{};
        std::uint64_t gpu_addr{};
        std::uint64_t cpu_addr{};
        std::uint64_t size{};
        bool has_descriptor{};
        SurfaceDescriptor surface{};
    };

    void Record(const RecordEntry& incoming) noexcept {
        for (std::size_t i = 0; i < count_; ++i) {
            RecordEntry& rec = records_[i];
            if (rec.as_id == incoming.as_id && rec.gpu_addr == incoming.gpu_addr &&
                rec.cpu_addr == incoming.cpu_addr && rec.size == incoming.size &&
                rec.has_descriptor == incoming.has_descriptor &&
                (!rec.has_descriptor || DescriptorsEqual(rec.surface, incoming.surface))) {
                rec.packet = (std::max)(rec.packet, incoming.packet);
                return;
            }
        }
        if (count_ >= Capacity) {
            RecordWildcard(incoming.packet);
            return;
        }
        records_[count_++] = incoming;
    }

    std::array<RecordEntry, Capacity> records_{};
    std::size_t count_{0};
    std::uint64_t wildcard_barrier_packet_{0};
};

struct SurfaceQuery {
    std::uint64_t as_id{};
    std::uint64_t gpu_addr{};
    std::uint64_t cpu_addr{};
    std::uint64_t size{};
    SurfaceDescriptor surface{};
};

[[nodiscard]] inline BlitProof ProveBlitFromConfirmed(const Table& table, const PendingTargetExclusions& exclusions,
                                                      std::uint64_t played, std::uint64_t map_gen,
                                                      const SurfaceQuery& src, const SurfaceQuery& dst,
                                                      bool allow_depth_color_relaxation) noexcept {
    ProvenMissReason src_reason = ProvenMissReason::NotInTable;
    const ProofMatch src_match = table.ProbeSurface(src.as_id, src.gpu_addr, src.cpu_addr, src.size, map_gen,
                                                    src.surface, allow_depth_color_relaxation, src_reason);
    bool saw_pending_conflict = false;
    if (src_match.hit) {
        if (!exclusions.HasConflict(src_match.entry, played)) {
            return BlitProof{true, true, false, src_match.entry, ProvenMissReason::None};
        }
        saw_pending_conflict = true;
        src_reason = ProvenMissReason::PendingTarget;
    }

    ProvenMissReason dst_reason = ProvenMissReason::NotInTable;
    const ProofMatch dst_match = table.ProbeSurface(dst.as_id, dst.gpu_addr, dst.cpu_addr, dst.size, map_gen,
                                                    dst.surface, allow_depth_color_relaxation, dst_reason);
    if (dst_match.hit) {
        if (!exclusions.HasConflict(dst_match.entry, played)) {
            return BlitProof{true, false, true, dst_match.entry, ProvenMissReason::None};
        }
        saw_pending_conflict = true;
        dst_reason = ProvenMissReason::PendingTarget;
    }

    BlitProof result;
    result.proven = false;
    if (saw_pending_conflict) {
        result.miss_reason = ProvenMissReason::PendingTarget;
    } else if (src_reason == ProvenMissReason::ConcurrentUpdate || dst_reason == ProvenMissReason::ConcurrentUpdate) {
        result.miss_reason = ProvenMissReason::ConcurrentUpdate;
    } else if (src_reason == ProvenMissReason::MapChanged || dst_reason == ProvenMissReason::MapChanged) {
        result.miss_reason = ProvenMissReason::MapChanged;
    } else if (src_reason == ProvenMissReason::GeomOrFormat || dst_reason == ProvenMissReason::GeomOrFormat) {
        result.miss_reason = ProvenMissReason::GeomOrFormat;
    } else {
        result.miss_reason = ProvenMissReason::NotInTable;
    }
    return result;
}

} // namespace VideoCommon::ConfirmedGpuImages
