// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <atomic>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>
#include <utility>

#include "video_core/map_generation.h"

// docs/draw-path-plan.md 32.30 item 2 (BC-G1, geometry_bind_memo, always on since E1-B): exact memos of the geometry bindings of the
// buffer cache, after xFritchx's KeepGeometryBinding and SynchronizeGeometry (buffer_cache.h), our own design: members of
// BufferCache<P> under its mutex, every input of the result in the key.
//  - Update: the binding (device address, size, buffer) UpdateIndexBuffer and UpdateVertexBuffer compute from the
//    registers. Key: the buffer set's epoch (any CreateBuffer or DeleteBuffer moves it), the mapping generation read
//    before the translation and found again after it (C3-B3), the address space, the GPU range and the enable bit.
//  - Sync: the SynchronizeBuffer of a bound range found nothing to upload. Key: the buffer and the epoch, the range and the
//    sum of the dirty generations of its tracker managers (word_manager.h: raised wherever a CPU bit can be set). An equal
//    sum means no CPU bit was set in those managers since: the range is still clean and the sync would upload nothing.
// No Clear (AUD-D4, docs/draw-path-plan.md 32.52): nothing ever empties the memos; every key validates itself (the
// binding epoch, the mapping generation, the dirty sum), so an entry of another state never matches.
// Pure: no buffer cache, no Vulkan.
namespace VideoCommon::GeometryBindingMemo {

/// 32 vertex streams and the index buffer.
inline constexpr std::size_t NumSlots = 33;
inline constexpr std::size_t IndexSlot = 32;

/// BC-S1 (draw-path-plan.md 32.44): the storage bindings of a draw. 5 graphics stages of 32 positions (slot =
/// stage * 32 + index), then the compute positions after them (slot = ComputeStorageSlotBase + index). The buffer cache
/// ties these to NUM_STAGES, NUM_STORAGE_BUFFERS and NUM_COMPUTE_STORAGE_BUFFERS with static_asserts.
inline constexpr std::size_t NumGraphicsStorageStages = 5;
inline constexpr std::size_t GraphicsStorageSlotsPerStage = 32;
inline constexpr std::size_t ComputeStorageSlots = 128;
inline constexpr std::size_t ComputeStorageSlotBase = NumGraphicsStorageStages * GraphicsStorageSlotsPerStage;
inline constexpr std::size_t NumStorageSlots = ComputeStorageSlotBase + ComputeStorageSlots;

struct UpdateKey {
    std::uint64_t binding_epoch{};
    std::uint64_t map_generation{};
    std::uint64_t address_space{};
    std::uint64_t gpu_begin{};
    std::uint64_t gpu_end{};
    std::uint64_t size{}; ///< what the range is cut to before the translation (the draw size of an index buffer)
    bool enable{};
    // Compare the fastest-varying fields first (gpu_begin, size, gpu_end) so misses short-circuit in 1 compare
    // instead of checking binding_epoch/map_generation/address_space which stay constant across a frame.
    bool operator==(const UpdateKey& other) const noexcept {
        return gpu_begin == other.gpu_begin && size == other.size && gpu_end == other.gpu_end &&
               enable == other.enable && binding_epoch == other.binding_epoch &&
               map_generation == other.map_generation && address_space == other.address_space;
    }
};

/// Whether a computation translated between `before` and `after` can be kept or answered from the memo: no mapping
/// change in progress at the first read, and none completed by the second (MapGeneration's reader protocol).
[[nodiscard]] constexpr bool TranslationStable(std::uint64_t before, std::uint64_t after) noexcept {
    return MapGeneration::Stable(before) && after == before;
}

template <class Binding, std::size_t NumBuckets = 512>
class UpdateMemo {
    static_assert((NumBuckets & (NumBuckets - 1)) == 0 && NumBuckets >= 2);
    static constexpr std::size_t Ways = 2;
    static constexpr std::size_t NumSets = NumBuckets / Ways;

public:
    [[nodiscard]] const Binding* Find(std::size_t slot, const UpdateKey& key) const {
        if (slot < NumSlots) [[likely]] {
            const Entry& hot = hot_slots[slot];
            if (hot.valid && hot.key == key) [[likely]] {
                return &hot.binding;
            }
        }
        const std::uint64_t h = Hash(slot, key);
        const std::size_t base = static_cast<std::size_t>((h >> 27) & (NumSets - 1)) * Ways;
        const std::uint16_t tag = Tag(h);
        // Compact 4 KiB L1D-resident tag array avoids fetching 88-byte Entry lines on misses or wrong way.
        if (tags[base] == tag) {
            const Entry& e0 = entries[base];
            if (e0.valid && e0.slot == slot && e0.key == key) {
                if (slot < NumSlots) [[likely]] {
                    hot_slots[slot] = e0;
                }
                return &e0.binding;
            }
        }
        if (tags[base + 1] == tag) {
            const Entry& e1 = entries[base + 1];
            if (e1.valid && e1.slot == slot && e1.key == key) {
                if (slot < NumSlots) [[likely]] {
                    hot_slots[slot] = e1;
                }
                return &e1.binding;
            }
        }
        return nullptr;
    }
    /// Cross-slot lookup: L1 per-slot hot_slots, then slot-agnostic 2-way L2 table keyed purely by UpdateKey.
    [[nodiscard]] const Binding* FindShared(std::size_t slot, const UpdateKey& key) const {
        if (slot < NumSlots) [[likely]] {
            const Entry& hot = hot_slots[slot];
            if (hot.valid && hot.key == key) [[likely]] {
                return &hot.binding;
            }
        }
        const std::uint64_t h = HashShared(key);
        const std::size_t base = static_cast<std::size_t>((h >> 27) & (NumSets - 1)) * Ways;
        const std::uint16_t tag = Tag(h);
        if (tags[base] == tag) {
            const Entry& e0 = entries[base];
            if (e0.valid && e0.key == key) {
                if (slot < NumSlots) [[likely]] {
                    hot_slots[slot] = e0;
                }
                return &e0.binding;
            }
        }
        if (tags[base + 1] == tag) {
            const Entry& e1 = entries[base + 1];
            if (e1.valid && e1.key == key) {
                if (slot < NumSlots) [[likely]] {
                    hot_slots[slot] = e1;
                }
                return &e1.binding;
            }
        }
        return nullptr;
    }
    void StoreShared(std::size_t slot, const UpdateKey& key, const Binding& binding) {
        const Entry stored{key, binding, static_cast<std::uint16_t>(slot), true};
        if (slot < NumSlots) [[likely]] {
            hot_slots[slot] = stored;
        }
        const std::uint64_t h = HashShared(key);
        const std::size_t set_idx = static_cast<std::size_t>((h >> 27) & (NumSets - 1));
        const std::size_t base = set_idx * Ways;
        const std::uint16_t tag = Tag(h);
        if (tags[base] == 0 ||
            (tags[base] == tag && entries[base].key.gpu_begin == key.gpu_begin &&
             entries[base].key.gpu_end == key.gpu_end && entries[base].key.size == key.size)) {
            entries[base] = stored;
            tags[base] = tag;
            next_way[set_idx] = 1;
            return;
        }
        if (tags[base + 1] == 0 ||
            (tags[base + 1] == tag && entries[base + 1].key.gpu_begin == key.gpu_begin &&
             entries[base + 1].key.gpu_end == key.gpu_end && entries[base + 1].key.size == key.size)) {
            entries[base + 1] = stored;
            tags[base + 1] = tag;
            next_way[set_idx] = 0;
            return;
        }
        const std::size_t victim = next_way[set_idx] & 1U;
        next_way[set_idx] = static_cast<std::uint8_t>(victim ^ 1U);
        entries[base + victim] = stored;
        tags[base + victim] = tag;
    }
    void Store(std::size_t slot, const UpdateKey& key, const Binding& binding) {
        const Entry stored{key, binding, static_cast<std::uint16_t>(slot), true};
        if (slot < NumSlots) [[likely]] {
            hot_slots[slot] = stored;
        }
        const std::uint64_t h = Hash(slot, key);
        const std::size_t set_idx = static_cast<std::size_t>((h >> 27) & (NumSets - 1));
        const std::size_t base = set_idx * Ways;
        const std::uint16_t tag = Tag(h);
        if (tags[base] == 0 ||
            (tags[base] == tag && entries[base].slot == slot && entries[base].key.gpu_begin == key.gpu_begin &&
             entries[base].key.gpu_end == key.gpu_end && entries[base].key.size == key.size)) {
            entries[base] = stored;
            tags[base] = tag;
            next_way[set_idx] = 1;
            return;
        }
        if (tags[base + 1] == 0 ||
            (tags[base + 1] == tag && entries[base + 1].slot == slot &&
             entries[base + 1].key.gpu_begin == key.gpu_begin && entries[base + 1].key.gpu_end == key.gpu_end &&
             entries[base + 1].key.size == key.size)) {
            entries[base + 1] = stored;
            tags[base + 1] = tag;
            next_way[set_idx] = 0;
            return;
        }
        const std::size_t victim = next_way[set_idx] & 1U;
        next_way[set_idx] = static_cast<std::uint8_t>(victim ^ 1U);
        entries[base + victim] = stored;
        tags[base + victim] = tag;
    }

private:
    struct Entry {
        UpdateKey key{};
        Binding binding{};
        std::uint16_t slot{};
        bool valid{};
    };
    // Keyed by (slot, gpu_begin, gpu_end, size) so active slots share all 2-way sets while a newer
    // epoch or mapping generation for the same slot range overwrites its previous entry in place.
    [[nodiscard]] static constexpr std::uint64_t HashShared(const UpdateKey& key) noexcept {
        std::uint64_t h = key.gpu_begin ^ (key.gpu_end * 0x9E3779B97F4A7C15ULL) ^
                          (key.size * 0xBF58476D1CE4E5B9ULL);
        h ^= h >> 30;
        h *= 0xBF58476D1CE4E5B9ULL;
        return h;
    }
    [[nodiscard]] static constexpr std::uint64_t Hash(std::size_t slot, const UpdateKey& key) noexcept {
        std::uint64_t h = key.gpu_begin ^ (key.gpu_end * 0x9E3779B97F4A7C15ULL) ^
                          (key.size * 0xBF58476D1CE4E5B9ULL) ^
                          (static_cast<std::uint64_t>(slot) * 0x94D049BB133111EBULL);
        h ^= h >> 30;
        h *= 0xBF58476D1CE4E5B9ULL;
        return h;
    }
    [[nodiscard]] static constexpr std::uint16_t Tag(std::uint64_t h) noexcept {
        const auto t = static_cast<std::uint16_t>(h >> 48);
        return t != 0 ? t : std::uint16_t{1};
    }
    mutable std::array<Entry, NumSlots> hot_slots{};
    std::array<std::uint16_t, NumBuckets> tags{};
    std::array<Entry, NumBuckets> entries{};
    std::array<std::uint8_t, NumSets> next_way{};
};

/// AUD-B1 (docs/draw-path-plan.md 32.52, 32.53 option b, 32.57): FindBuffer is not pure: with the GPU fence behavior
/// Accurate it waits for the found buffer's last GPU write (SynchronizeBufferWrites). A binding answered from the memo
/// does not call FindBuffer, so the answer makes the same wait itself when this holds: Accurate fences and a kept binding
/// that names a buffer. The kept id is live: the key's binding_epoch did not move, and every DeleteBuffer moves it.
[[nodiscard]] constexpr bool NeedsWriteSync(bool accurate_fences, bool has_buffer) noexcept {
    return accurate_fences && has_buffer;
}

struct SyncKey {
    std::uint64_t buffer_id{};
    std::uint64_t binding_epoch{};
    std::uint64_t device_addr{};
    std::uint64_t size{};
    std::uint64_t dirty_sum{};
    bool operator==(const SyncKey& other) const noexcept {
        return device_addr == other.device_addr && size == other.size && dirty_sum == other.dirty_sum &&
               buffer_id == other.buffer_id && binding_epoch == other.binding_epoch;
    }
};

template <std::size_t N = NumSlots, std::size_t NumBuckets = 512>
class SyncMemo {
    static_assert((NumBuckets & (NumBuckets - 1)) == 0 && NumBuckets >= 2);
    static constexpr std::size_t Ways = 2;
    static constexpr std::size_t NumSets = NumBuckets / Ways;

public:
    SyncMemo() {
        slot_epochs.fill(1);
    }

    /// O(1) fast-path check when no manager's dirty_gen changed anywhere since this slot was last proved clean.
    [[nodiscard]] bool FastClean(std::size_t slot, std::uint64_t buffer_id, std::uint64_t binding_epoch,
                                 std::uint64_t device_addr, std::uint64_t size,
                                 std::uint64_t global_dirty_gen) const noexcept {
        if (slot >= N) [[unlikely]] {
            return false;
        }
        const Entry& hot = hot_slots[slot];
        return hot.key.device_addr == device_addr && hot.key.size == size &&
               hot.global_dirty_gen == global_dirty_gen && hot.slot_epoch == slot_epochs[slot] &&
               hot.key.buffer_id == buffer_id && hot.key.binding_epoch == binding_epoch;
    }

    /// Whether the range was left clean at this key (the sync can be skipped).
    [[nodiscard]] bool Clean(std::size_t slot, const SyncKey& key, std::uint64_t global_dirty_gen = 0) const {
        if (slot >= N) [[unlikely]] {
            return false; // a slot out of range is never clean
        }
        const std::uint64_t epoch = slot_epochs[slot];
        Entry& hot = hot_slots[slot];
        if (hot.slot_epoch == epoch && hot.key == key) [[likely]] {
            if (global_dirty_gen != 0) {
                hot.global_dirty_gen = global_dirty_gen;
            }
            return true;
        }
        const std::uint64_t h = Hash(slot, key);
        const std::size_t base = static_cast<std::size_t>((h >> 27) & (NumSets - 1)) * Ways;
        const std::uint16_t tag = Tag(h);
        if (tags[base] == tag) {
            const Entry& e0 = entries[base];
            if (e0.slot_epoch == epoch && e0.slot == slot && e0.key == key) {
                hot = e0;
                if (global_dirty_gen != 0) {
                    hot.global_dirty_gen = global_dirty_gen;
                }
                return true;
            }
        }
        if (tags[base + 1] == tag) {
            const Entry& e1 = entries[base + 1];
            if (e1.slot_epoch == epoch && e1.slot == slot && e1.key == key) {
                hot = e1;
                if (global_dirty_gen != 0) {
                    hot.global_dirty_gen = global_dirty_gen;
                }
                return true;
            }
        }
        return false;
    }
    /// Cross-slot clean check: L1 per-slot hot_slots, then slot-agnostic L2 keyed purely by SyncKey
    /// (cleanliness of (buffer_id, binding_epoch, device_addr, size, dirty_sum) is independent of binding slot).
    [[nodiscard]] bool CleanShared(std::size_t slot, const SyncKey& key, std::uint64_t global_dirty_gen = 0) const {
        if (slot >= N) [[unlikely]] {
            return false;
        }
        const std::uint64_t epoch = slot_epochs[slot];
        Entry& hot = hot_slots[slot];
        if (hot.slot_epoch == epoch && hot.key == key) [[likely]] {
            if (global_dirty_gen != 0) {
                hot.global_dirty_gen = global_dirty_gen;
            }
            return true;
        }
        const std::uint64_t h = HashShared(key);
        const std::size_t base = static_cast<std::size_t>((h >> 27) & (NumSets - 1)) * Ways;
        const std::uint16_t tag = Tag(h);
        if (tags[base] == tag) {
            const Entry& e0 = entries[base];
            if (e0.key == key) {
                hot = Entry{e0.key, epoch, global_dirty_gen != 0 ? global_dirty_gen : e0.global_dirty_gen,
                            static_cast<std::uint16_t>(slot)};
                return true;
            }
        }
        if (tags[base + 1] == tag) {
            const Entry& e1 = entries[base + 1];
            if (e1.key == key) {
                hot = Entry{e1.key, epoch, global_dirty_gen != 0 ? global_dirty_gen : e1.global_dirty_gen,
                            static_cast<std::uint16_t>(slot)};
                return true;
            }
        }
        return false;
    }
    void StoreShared(std::size_t slot, const SyncKey& key, std::uint64_t global_dirty_gen = 0) {
        assert(slot < N && "SyncMemo slot out of range");
        const std::uint64_t epoch = slot_epochs[slot];
        const Entry stored{key, epoch, global_dirty_gen, static_cast<std::uint16_t>(slot)};
        hot_slots[slot] = stored;
        const std::uint64_t h = HashShared(key);
        const std::size_t set_idx = static_cast<std::size_t>((h >> 27) & (NumSets - 1));
        const std::size_t base = set_idx * Ways;
        const std::uint16_t tag = Tag(h);
        if (tags[base] == 0 ||
            (tags[base] == tag && entries[base].key.device_addr == key.device_addr &&
             entries[base].key.size == key.size && entries[base].key.buffer_id == key.buffer_id)) {
            entries[base] = stored;
            tags[base] = tag;
            next_way[set_idx] = 1;
            return;
        }
        if (tags[base + 1] == 0 ||
            (tags[base + 1] == tag && entries[base + 1].key.device_addr == key.device_addr &&
             entries[base + 1].key.size == key.size && entries[base + 1].key.buffer_id == key.buffer_id)) {
            entries[base + 1] = stored;
            tags[base + 1] = tag;
            next_way[set_idx] = 0;
            return;
        }
        const std::size_t victim = next_way[set_idx] & 1U;
        next_way[set_idx] = static_cast<std::uint8_t>(victim ^ 1U);
        entries[base + victim] = stored;
        tags[base + victim] = tag;
    }
    void Store(std::size_t slot, const SyncKey& key, std::uint64_t global_dirty_gen = 0) {
        // AUD-D7: the slot layout is tied to N by the static_asserts of buffer_cache_base.h; out of range is a bug.
        assert(slot < N && "SyncMemo slot out of range");
        const std::uint64_t epoch = slot_epochs[slot];
        const Entry stored{key, epoch, global_dirty_gen, static_cast<std::uint16_t>(slot)};
        hot_slots[slot] = stored;
        const std::uint64_t h = Hash(slot, key);
        const std::size_t set_idx = static_cast<std::size_t>((h >> 27) & (NumSets - 1));
        const std::size_t base = set_idx * Ways;
        const std::uint16_t tag = Tag(h);
        if (tags[base] == 0 ||
            (tags[base] == tag && entries[base].slot == slot &&
             (entries[base].slot_epoch != epoch ||
              (entries[base].key.device_addr == key.device_addr && entries[base].key.size == key.size &&
               entries[base].key.buffer_id == key.buffer_id)))) {
            entries[base] = stored;
            tags[base] = tag;
            next_way[set_idx] = 1;
            return;
        }
        if (tags[base + 1] == 0 ||
            (tags[base + 1] == tag && entries[base + 1].slot == slot &&
             (entries[base + 1].slot_epoch != epoch ||
              (entries[base + 1].key.device_addr == key.device_addr && entries[base + 1].key.size == key.size &&
               entries[base + 1].key.buffer_id == key.buffer_id)))) {
            entries[base + 1] = stored;
            tags[base + 1] = tag;
            next_way[set_idx] = 0;
            return;
        }
        const std::size_t victim = next_way[set_idx] & 1U;
        next_way[set_idx] = static_cast<std::uint8_t>(victim ^ 1U);
        entries[base + victim] = stored;
        tags[base + victim] = tag;
    }
    void Forget(std::size_t slot) {
        assert(slot < N && "SyncMemo slot out of range");
        // Bumping the per-slot epoch invalidates all entries for this slot in O(1) without affecting others.
        if (++slot_epochs[slot] == 0) [[unlikely]] {
            slot_epochs[slot] = 1;
            hot_slots[slot].slot_epoch = 0;
            for (std::size_t i = 0; i < entries.size(); ++i) {
                if (entries[i].slot == slot) {
                    entries[i].slot_epoch = 0;
                    tags[i] = 0;
                }
            }
        }
    }

private:
    struct Entry {
        SyncKey key{};
        std::uint64_t slot_epoch{};
        std::uint64_t global_dirty_gen{};
        std::uint16_t slot{};
    };
    [[nodiscard]] static constexpr std::uint64_t HashShared(const SyncKey& key) noexcept {
        std::uint64_t h = key.device_addr ^ (key.size * 0x9E3779B97F4A7C15ULL) ^
                          (key.buffer_id * 0xBF58476D1CE4E5B9ULL);
        h ^= h >> 30;
        h *= 0xBF58476D1CE4E5B9ULL;
        return h;
    }
    [[nodiscard]] static constexpr std::uint64_t Hash(std::size_t slot, const SyncKey& key) noexcept {
        std::uint64_t h = key.device_addr ^ (key.size * 0x9E3779B97F4A7C15ULL) ^
                          (key.buffer_id * 0xBF58476D1CE4E5B9ULL) ^
                          (static_cast<std::uint64_t>(slot) * 0x94D049BB133111EBULL);
        h ^= h >> 30;
        h *= 0xBF58476D1CE4E5B9ULL;
        return h;
    }
    [[nodiscard]] static constexpr std::uint16_t Tag(std::uint64_t h) noexcept {
        const auto t = static_cast<std::uint16_t>(h >> 48);
        return t != 0 ? t : std::uint16_t{1};
    }
    mutable std::array<Entry, N> hot_slots{};
    std::array<std::uint16_t, NumBuckets> tags{};
    std::array<Entry, NumBuckets> entries{};
    std::array<std::uint8_t, NumSets> next_way{};
    std::array<std::uint64_t, N> slot_epochs{};
};

/// What a sync does with the memo: skip it (Hit), run it and store the key when the sum did not move during it (Store),
/// or run it and keep nothing (Run).
enum class SyncStep : std::uint8_t { Hit, Store, Run };
/// `have_before`: the sum could be taken before the sync; `have_after`, `after`: after it.
[[nodiscard]] constexpr SyncStep AfterSync(bool have_before, std::uint64_t before, bool have_after,
                                           std::uint64_t after) noexcept {
    return have_before && have_after && before == after ? SyncStep::Store : SyncStep::Run;
}

struct Totals {
    std::uint64_t update_hits{}, update_misses{}, sync_hits{}, sync_misses{};
    std::uint64_t storage_sync_hits{}, storage_sync_misses{};
};
/// The counters of the "Geometry bind memo" line (relaxed; the binding threads write under the buffer cache mutex).
struct Counters {
    std::atomic<std::uint64_t> update_hits{}, update_misses{}, sync_hits{}, sync_misses{};
    /// BC-S1: the storage bindings' syncs, apart from the geometry ones.
    std::atomic<std::uint64_t> storage_sync_hits{}, storage_sync_misses{};
    Totals last_taken{};
};
[[nodiscard]] inline Totals Take(Counters& c) {
    const auto take_mono = [](const std::atomic<std::uint64_t>& value, std::uint64_t& prev) noexcept {
        const std::uint64_t now = value.load(std::memory_order_relaxed);
        const std::uint64_t delta = now >= prev ? now - prev : now;
        prev = now;
        return delta;
    };
    return {take_mono(c.update_hits, c.last_taken.update_hits),
            take_mono(c.update_misses, c.last_taken.update_misses),
            take_mono(c.sync_hits, c.last_taken.sync_hits),
            take_mono(c.sync_misses, c.last_taken.sync_misses),
            take_mono(c.storage_sync_hits, c.last_taken.storage_sync_hits),
            take_mono(c.storage_sync_misses, c.last_taken.storage_sync_misses)};
}
[[nodiscard]] inline std::string Format(const Totals& t, double seconds) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::fixed << std::setprecision(0);
    const auto rate = [&](std::uint64_t value) { return seconds > 0 ? static_cast<double>(value) / seconds : 0.0; };
    out << "Geometry bind memo (BC-G1, draw-path-plan 32.30): geometry_bind_memo=on; bindings kept " << rate(t.update_hits)
        << "/s, computed " << rate(t.update_misses) << "/s; syncs skipped " << rate(t.sync_hits) << "/s, run "
        << rate(t.sync_misses) << "/s; storage syncs skipped " << rate(t.storage_sync_hits) << "/s, run "
        << rate(t.storage_sync_misses) << "/s";
    return out.str();
}

} // namespace VideoCommon::GeometryBindingMemo
