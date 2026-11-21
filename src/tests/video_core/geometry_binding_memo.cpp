// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 32.30 item 2 (BC-G1): video_core/buffer_cache/geometry_binding_memo.h. Run by
// tools/frame-stats-harness and its geometry-binding-memo-mutants.py.

#include <cstdint>
#include <string>
#include <catch2/catch_test_macros.hpp>
#include "video_core/buffer_cache/geometry_binding_memo.h"

namespace {
namespace G = VideoCommon::GeometryBindingMemo;
struct Binding {
    std::uint64_t device_addr{};
    std::uint32_t size{};
    std::uint32_t buffer_id{};
    bool operator==(const Binding&) const = default;
};
G::UpdateKey Key() {
    return {.binding_epoch = 4, .map_generation = 7, .address_space = 1, .gpu_begin = 0x10000, .gpu_end = 0x12000,
            .size = 0x2000, .enable = true};
}
} // namespace

TEST_CASE("geometry binding memo: an update is answered only for an equal key, field by field", "[geometry-memo]") {
    G::UpdateMemo<Binding> memo;
    const Binding binding{0x8000, 0x2000, 3};
    CHECK(memo.Find(0, Key()) == nullptr);
    CHECK(memo.Find(0, G::UpdateKey{}) == nullptr); // an empty entry does not answer even the all-zero key
    memo.Store(0, Key(), binding);
    REQUIRE(memo.Find(0, Key()) != nullptr);
    CHECK(*memo.Find(0, Key()) == binding);
    CHECK(memo.Find(1, Key()) == nullptr);          // per slot
    CHECK(memo.Find(G::IndexSlot, Key()) == nullptr);
    const auto differs = [&](auto change) {
        G::UpdateKey key = Key();
        change(key);
        return memo.Find(0, key) == nullptr;
    };
    CHECK(differs([](G::UpdateKey& k) { ++k.binding_epoch; }));  // a buffer was made or deleted
    CHECK(differs([](G::UpdateKey& k) { k.map_generation += 2; })); // a remap
    CHECK(differs([](G::UpdateKey& k) { ++k.address_space; }));
    CHECK(differs([](G::UpdateKey& k) { k.gpu_begin += 4; }));
    CHECK(differs([](G::UpdateKey& k) { k.gpu_end += 4; }));
    CHECK(differs([](G::UpdateKey& k) { k.size -= 4; }));
    CHECK(differs([](G::UpdateKey& k) { k.enable = false; }));
    // The index slot is its own; a newer store replaces an older one of the slot.
    memo.Store(G::IndexSlot, Key(), Binding{0x9000, 0x100, 4});
    CHECK(memo.Find(G::IndexSlot, Key())->buffer_id == 4);
    CHECK(memo.Find(0, Key())->buffer_id == 3);
    G::UpdateKey newer = Key();
    ++newer.binding_epoch;
    memo.Store(0, newer, Binding{0x8000, 0x2000, 7});
    CHECK(memo.Find(0, Key()) == nullptr);
    CHECK(memo.Find(0, newer)->buffer_id == 7);
}

TEST_CASE("geometry binding memo: a translation is kept only when the mapping generation was stable and did not move",
          "[geometry-memo]") {
    CHECK(G::TranslationStable(7, 7));
    CHECK_FALSE(G::TranslationStable(7, 9)); // a change completed during the computation
    CHECK_FALSE(G::TranslationStable(8, 8)); // a change in progress (an even generation)
}

TEST_CASE("geometry binding memo BC-S1: the storage slots are laid out by stage and compute, and a slot out of range is never clean",
          "[geometry-memo]") {
    CHECK(G::NumStorageSlots == 288);
    CHECK(G::ComputeStorageSlotBase == 160);
    G::SyncMemo<G::NumStorageSlots> memo;
    const G::SyncKey key{.buffer_id = 5, .binding_epoch = 2, .device_addr = 0x4000, .size = 0x100, .dirty_sum = 77};
    const std::size_t last_graphics = 4 * G::GraphicsStorageSlotsPerStage + 31; // stage 4, index 31
    const std::size_t first_compute = G::ComputeStorageSlotBase;
    const std::size_t last_compute = G::ComputeStorageSlotBase + G::ComputeStorageSlots - 1;
    memo.Store(last_graphics, key);
    CHECK(memo.Clean(last_graphics, key));
    CHECK_FALSE(memo.Clean(first_compute, key)); // the neighbour slot is its own
    memo.Store(last_compute, key);
    CHECK(memo.Clean(last_compute, key));
    memo.Forget(last_compute);
    CHECK_FALSE(memo.Clean(last_compute, key));
    CHECK(memo.Clean(last_graphics, key));
    // Out of range: never clean, and no wrapped read. Store and Forget out of range are a bug the static_asserts of
    // buffer_cache_base.h rule out; they assert (AUD-D7), which a Catch2 case cannot assert on.
    CHECK_FALSE(memo.Clean(G::NumStorageSlots, key));
    CHECK_FALSE(memo.Clean(G::NumStorageSlots + 1000, key));
    CHECK_FALSE(memo.Clean(0, key));
    memo.Store(0, key);
    CHECK_FALSE(memo.Clean(G::NumStorageSlots, key));
    CHECK(memo.Clean(last_graphics, key));
    CHECK(memo.Clean(0, key));
}

TEST_CASE("geometry binding memo: a sync is skipped only for the same buffer, epoch, range and dirty sum",
          "[geometry-memo]") {
    G::SyncMemo<> memo;
    const G::SyncKey key{.buffer_id = 5, .binding_epoch = 2, .device_addr = 0x4000, .size = 0x100, .dirty_sum = 77};
    CHECK_FALSE(memo.Clean(3, key));
    memo.Store(3, key);
    CHECK(memo.Clean(3, key));
    CHECK_FALSE(memo.Clean(4, key));
    auto other = key;
    other.dirty_sum = 78; // a CPU bit could have been set
    CHECK_FALSE(memo.Clean(3, other));
    other = key;
    other.buffer_id = 6;
    CHECK_FALSE(memo.Clean(3, other));
    other = key;
    other.binding_epoch = 3;
    CHECK_FALSE(memo.Clean(3, other));
    other = key;
    other.device_addr = 0x4100;
    CHECK_FALSE(memo.Clean(3, other));
    other = key;
    other.size = 0x80;
    CHECK_FALSE(memo.Clean(3, other));
    memo.Forget(3);
    CHECK_FALSE(memo.Clean(3, key));
    memo.Store(3, key);
    memo.Store(G::IndexSlot, key);
    memo.Forget(3); // one slot forgotten, the other kept
    CHECK_FALSE(memo.Clean(3, key));
    CHECK(memo.Clean(G::IndexSlot, key));
    // Stored only when both sums were taken and did not move during the sync.
    CHECK(G::AfterSync(true, 5, true, 5) == G::SyncStep::Store);
    CHECK(G::AfterSync(true, 5, true, 6) == G::SyncStep::Run);
    CHECK(G::AfterSync(false, 5, true, 5) == G::SyncStep::Run);
    CHECK(G::AfterSync(true, 5, false, 5) == G::SyncStep::Run);
}

TEST_CASE("geometry binding memo counters: taken per window and said per second", "[geometry-memo]") {
    G::Counters counters;
    counters.update_hits = 20;
    counters.update_misses = 4;
    counters.sync_hits = 10;
    counters.sync_misses = 6;
    counters.verify_mismatches = 1;
    counters.storage_sync_hits = 8;
    counters.storage_sync_misses = 2;
    const G::Totals t = G::Take(counters);
    CHECK(t.update_hits == 20);
    CHECK(t.update_misses == 4);
    CHECK(t.sync_hits == 10);
    CHECK(t.sync_misses == 6);
    CHECK(t.verify_mismatches == 1);
    CHECK(t.storage_sync_hits == 8);
    CHECK(t.storage_sync_misses == 2);
    CHECK(G::Take(counters).update_hits == 0);
    CHECK(G::Format(t, 2.0, G::Mode::On) ==
          "Geometry bind memo (BC-G1, draw-path-plan 32.30): geometry_bind_memo=on; bindings kept 10/s, computed 2/s; "
          "syncs skipped 5/s, run 3/s; storage syncs skipped 4/s, run 1/s; verify mismatches (must be 0) 1 in the window");
    CHECK(G::Format(t, 2.0, G::Mode::Verify).find("geometry_bind_memo=verify") != std::string::npos);
}

TEST_CASE("geometry binding memo: a kept binding waits for the buffer's writes as FindBuffer does with Accurate fences "
          "(AUD-B1)",
          "[geometry-memo]") {
    CHECK(G::NeedsWriteSync(true, true));   // Accurate, a buffer: the wait FindBuffer would make
    CHECK_FALSE(G::NeedsWriteSync(false, true)); // other fence behaviors: FindBuffer does not wait either
    CHECK_FALSE(G::NeedsWriteSync(true, false)); // the null binding: FindBuffer is not reached
    CHECK_FALSE(G::NeedsWriteSync(false, false));
}
