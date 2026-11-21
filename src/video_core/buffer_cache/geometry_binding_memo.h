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

#include "video_core/map_generation.h"

// docs/draw-path-plan.md 32.30 item 2 (BC-G1, policy geometry_bind_memo): exact memos of the geometry bindings of the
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

/// The policy's modes, in the order of Core::Policy::GeometryBindMemo.
enum class Mode : std::uint8_t { Off = 0, On = 1, Verify = 2 };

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
    bool operator==(const UpdateKey&) const = default;
};

/// Whether a computation translated between `before` and `after` can be kept or answered from the memo: no mapping
/// change in progress at the first read, and none completed by the second (MapGeneration's reader protocol).
[[nodiscard]] constexpr bool TranslationStable(std::uint64_t before, std::uint64_t after) noexcept {
    return MapGeneration::Stable(before) && after == before;
}

template <class Binding>
class UpdateMemo {
public:
    [[nodiscard]] const Binding* Find(std::size_t slot, const UpdateKey& key) const {
        const Entry& entry = entries[slot];
        return entry.valid && entry.key == key ? &entry.binding : nullptr;
    }
    void Store(std::size_t slot, const UpdateKey& key, const Binding& binding) {
        entries[slot] = {key, binding, true};
    }

private:
    struct Entry {
        UpdateKey key{};
        Binding binding{};
        bool valid{};
    };
    std::array<Entry, NumSlots> entries{};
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
    bool operator==(const SyncKey&) const = default;
};

template <std::size_t N = NumSlots>
class SyncMemo {
public:
    /// Whether the range was left clean at this key (the sync can be skipped).
    [[nodiscard]] bool Clean(std::size_t slot, const SyncKey& key) const {
        return slot < N && valid[slot] && keys[slot] == key; // a slot out of range is never clean
    }
    void Store(std::size_t slot, const SyncKey& key) {
        // AUD-D7: the slot layout is tied to N by the static_asserts of buffer_cache_base.h; out of range is a bug.
        assert(slot < N && "SyncMemo slot out of range");
        keys[slot] = key;
        valid[slot] = true;
    }
    void Forget(std::size_t slot) {
        assert(slot < N && "SyncMemo slot out of range");
        valid[slot] = false;
    }

private:
    std::array<SyncKey, N> keys{};
    std::array<bool, N> valid{};
};

/// What a sync does with the memo: skip it (Hit), run it and store the key when the sum did not move during it (Store),
/// or run it and keep nothing (Run).
enum class SyncStep : std::uint8_t { Hit, Store, Run };
/// `have_before`: the sum could be taken before the sync; `have_after`, `after`: after it.
[[nodiscard]] constexpr SyncStep AfterSync(bool have_before, std::uint64_t before, bool have_after,
                                           std::uint64_t after) noexcept {
    return have_before && have_after && before == after ? SyncStep::Store : SyncStep::Run;
}

/// The counters of the "Geometry bind memo" line (relaxed; the binding threads write under the buffer cache mutex).
struct Counters {
    std::atomic<std::uint64_t> update_hits{}, update_misses{}, sync_hits{}, sync_misses{}, verify_mismatches{};
    /// BC-S1: the storage bindings' syncs, apart from the geometry ones (verify mismatches of both are in one count).
    std::atomic<std::uint64_t> storage_sync_hits{}, storage_sync_misses{};
};
struct Totals {
    std::uint64_t update_hits{}, update_misses{}, sync_hits{}, sync_misses{}, verify_mismatches{};
    std::uint64_t storage_sync_hits{}, storage_sync_misses{};
};
[[nodiscard]] inline Totals Take(Counters& c) {
    const auto take = [](std::atomic<std::uint64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
    return {take(c.update_hits), take(c.update_misses), take(c.sync_hits), take(c.sync_misses),
            take(c.verify_mismatches), take(c.storage_sync_hits), take(c.storage_sync_misses)};
}
[[nodiscard]] inline std::string Format(const Totals& t, double seconds, Mode mode) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::fixed << std::setprecision(0);
    const auto rate = [&](std::uint64_t value) { return seconds > 0 ? static_cast<double>(value) / seconds : 0.0; };
    out << "Geometry bind memo (BC-G1, draw-path-plan 32.30): geometry_bind_memo="
        << (mode == Mode::Verify ? "verify" : mode == Mode::On ? "on" : "off") << "; bindings kept " << rate(t.update_hits)
        << "/s, computed " << rate(t.update_misses) << "/s; syncs skipped " << rate(t.sync_hits) << "/s, run "
        << rate(t.sync_misses) << "/s; storage syncs skipped " << rate(t.storage_sync_hits) << "/s, run "
        << rate(t.storage_sync_misses) << "/s; verify mismatches (must be 0) " << t.verify_mismatches << " in the window";
    return out.str();
}

} // namespace VideoCommon::GeometryBindingMemo
