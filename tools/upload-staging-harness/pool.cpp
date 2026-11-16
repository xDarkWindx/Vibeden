// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Inventory 7.11-B4 (docs/gpu-contract-inventory.md 7.11.14, 7.11.15). The reuse logic of the real
// Vulkan staging pool (extracted unchanged by extract.py) with substitutes for what it needs from the
// device (and, since docs/speed-round.md V3.1 item 3, the sweep ReleaseLevel): a tick clock in place of the scheduler, an entry factory in place of CreateStagingBuffer
// (it stamps the tick the same way), and a stream buffer that is only recognized. The guard the
// texture cache uses (texture_cache/upload_staging.h) is the real header.

#include <algorithm>
#include <array>
#include <climits>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "video_core/draw_sides.h"
#include "video_core/texture_cache/upload_staging.h"

using u32 = std::uint32_t;
using u64 = std::uint64_t;

namespace {
int failed_asserts = 0;
}
// The pool's own ASSERTs are counted; every case requires none.
#define ASSERT(cond) ((cond) ? void() : void(++failed_asserts))
#define ASSERT_MSG(cond, ...) ASSERT(cond)

namespace Common {
template <typename T = u32>
T Log2Ceil(u64 value) {
    T log = 0;
    while ((u64{1} << log) < value) {
        ++log;
    }
    return log;
}
} // namespace Common

namespace Vulkan {

enum class MemoryUsage { DeviceLocal, Upload, Download, Stream };

struct StagingBufferRef {
    u64 index;
    MemoryUsage usage;
    u32 log2_level;
    bool stream;
};

/// The scheduler's clock: CurrentTick is the tick being recorded; IsFree(t) once the GPU finished t.
struct Scheduler {
    u64 current = 1;
    u64 gpu_done = 0;
    [[nodiscard]] u64 CurrentTick() const noexcept {
        return current;
    }
    [[nodiscard]] bool IsFree(u64 tick) const noexcept {
        return tick <= gpu_done;
    }
    void Flush() {
        ++current;
    }
    void Finish() {
        Flush();
        gpu_done = current - 1;
    }
};

class StagingBufferPool {
public:
    explicit StagingBufferPool(Scheduler& scheduler_) : scheduler{scheduler_} {}

    StagingBufferRef Request(size_t size, MemoryUsage usage, bool deferred);
    void FreeDeferred(StagingBufferRef& ref);
    size_t created = 0;

    /// One step of the 64-frame sweep (TickFrame calls ReleaseCache, which calls ReleaseLevel on one level).
    void Sweep(MemoryUsage usage, size_t log2) {
        ReleaseLevel(GetCache(usage), log2);
    }
    /// Buffers the level holds, in use or idle.
    [[nodiscard]] size_t Held(MemoryUsage usage, size_t log2) {
        return GetCache(usage)[log2].entries.size();
    }

private:
    struct StagingBuffer {
        MemoryUsage usage;
        u32 log2_level;
        u64 index;
        u64 tick = 0;
        bool deferred{};
        StagingBufferRef Ref() const noexcept {
            return {.index = index, .usage = usage, .log2_level = log2_level, .stream = false};
        }
    };
    struct StagingBuffers {
        std::vector<StagingBuffer> entries;
        size_t delete_index = 0;
        size_t iterate_index = 0;
    };
    static constexpr size_t NUM_LEVELS = sizeof(size_t) * CHAR_BIT;
    using StagingBuffersCache = std::array<StagingBuffers, NUM_LEVELS>;

    StagingBufferRef GetStreamBuffer(size_t) {
        return {.index = ~u64{0}, .usage = MemoryUsage::Upload, .log2_level = 0, .stream = true};
    }
    StagingBufferRef GetStagingBuffer(size_t size, MemoryUsage usage, bool deferred = false);
    std::optional<StagingBufferRef> TryGetReservedBuffer(size_t size, MemoryUsage usage, bool deferred);
    // Substitute of CreateStagingBuffer: the same tick stamp and cache placement, no Vulkan buffer.
    StagingBufferRef CreateStagingBuffer(size_t size, MemoryUsage usage, bool deferred) {
        const u32 log2_size = Common::Log2Ceil<u32>(u32(size));
        ++created;
        StagingBuffer& entry = GetCache(usage)[log2_size].entries.emplace_back(StagingBuffer{
            .usage = usage,
            .log2_level = log2_size,
            .index = unique_ids++,
            .tick = deferred ? (std::numeric_limits<u64>::max)() : scheduler.CurrentTick(),
            .deferred = deferred,
        });
        return entry.Ref();
    }
    StagingBuffersCache& GetCache(MemoryUsage usage);
    void ReleaseLevel(StagingBuffersCache& cache, size_t log2);

    Scheduler& scheduler;
    StagingBuffersCache device_local_cache;
    StagingBuffersCache upload_cache;
    StagingBuffersCache download_cache;
    size_t region_size = 16ULL << 20; // the stream region of the normal configuration
    u64 unique_ids = 0;
};

#include "extracted.inc"

/// The two runtime calls the texture cache makes (vk_texture_cache.cpp, UploadStagingBuffer and
/// FreeDeferredStagingBuffer), forwarded to the pool as there.
struct Runtime {
    StagingBufferPool& pool;
    StagingBufferRef UploadStagingBuffer(size_t size, bool deferred = false) {
        return pool.Request(size, MemoryUsage::Upload, deferred);
    }
    void FreeDeferredStagingBuffer(StagingBufferRef& ref) {
        pool.FreeDeferred(ref);
    }
};

} // namespace Vulkan

namespace {
using namespace Vulkan;
constexpr size_t Big = 32ULL << 20; // above the stream region: from the pool's size cache

struct Fixture {
    Scheduler scheduler;
    StagingBufferPool pool{scheduler};
    Runtime runtime{pool};
    Fixture() {
        failed_asserts = 0;
    }
};

// RefreshContents as it holds its input (texture_cache.h): the guard, a guest read that waits for the
// GPU (a buffer download ends in Finish), then the upload recorded in the tick after it and a Flush
// (the accelerated paths end in one). Returns the buffer it used and the tick of that use.
std::pair<u64, u64> Refresh(Fixture& f, size_t size) {
    VideoCommon::DeferredUploadStaging<Runtime> staging{f.runtime, size};
    const u64 used = staging.Get().index;
    f.scheduler.Finish(); // the guest read: the tick the buffer was handed out in completes
    const u64 use_tick = f.scheduler.CurrentTick(); // the decoder reads the staging buffer here
    f.scheduler.Flush();
    return {used, use_tick};
}
} // namespace

TEST_CASE("Upload staging is not reused while the upload that read it after a GPU wait is pending",
          "[upload-staging]") {
    Fixture f;
    const auto [first, use_tick] = Refresh(f, Big);
    REQUIRE(!f.scheduler.IsFree(use_tick)); // the decoder of the first upload is still pending
    // The next upload of the same size comes before that: it must get another buffer.
    const StagingBufferRef next = f.runtime.UploadStagingBuffer(Big, false);
    CHECK(next.index != first);
    CHECK(f.pool.created == 2);
    // Once the GPU passes the first upload's use, its buffer is offered again.
    f.scheduler.Finish();
    REQUIRE(f.scheduler.IsFree(use_tick));
    f.scheduler.Finish();
    // Both buffers come back, the first one included: two requests, no new buffer.
    const u64 a = f.runtime.UploadStagingBuffer(Big, false).index;
    const u64 b = f.runtime.UploadStagingBuffer(Big, false).index;
    CHECK(std::minmax(a, b) == std::minmax(first, next.index));
    CHECK(f.pool.created == 2);
    CHECK(failed_asserts == 0);
}

TEST_CASE("Upload staging is given back on an exception and reused only after its tick",
          "[upload-staging]") {
    Fixture f;
    u64 held = ~u64{0};
    try {
        VideoCommon::DeferredUploadStaging<Runtime> staging{f.runtime, Big};
        held = staging.Get().index;
        f.scheduler.Finish();
        throw std::runtime_error("upload failed");
    } catch (const std::runtime_error&) {
    }
    // Given back, stamped with the tick current at the give-back, which has not completed.
    const StagingBufferRef other = f.runtime.UploadStagingBuffer(Big, false);
    CHECK(other.index != held);
    f.scheduler.Finish();
    f.scheduler.Finish();
    // Given back on the exception path: offered again once its tick is done (no new buffer made).
    const u64 a = f.runtime.UploadStagingBuffer(Big, false).index;
    const u64 b = f.runtime.UploadStagingBuffer(Big, false).index;
    CHECK(std::minmax(a, b) == std::minmax(held, other.index));
    CHECK(f.pool.created == 2);
    CHECK(failed_asserts == 0);
}

TEST_CASE("Upload staging below the stream region leaves the stream when held deferred", "[upload-staging]") {
    // The declared cost of 7.11.15: small uploads now come from the size cache, not the stream.
    // Checked on the pool's routing the guard relies on; a stream buffer is never given back, as the
    // real FreeDeferred would not find it in the size cache.
    Fixture f;
    CHECK(f.runtime.UploadStagingBuffer(1 << 20, false).stream);
    StagingBufferRef held = f.runtime.UploadStagingBuffer(1 << 20, true);
    CHECK(!held.stream);
    if (!held.stream) {
        f.runtime.FreeDeferredStagingBuffer(held);
    }
    CHECK(f.pool.created == 1);
    CHECK(failed_asserts == 0);
}

namespace {
constexpr size_t Level32 = 25; // log2 of 32 MiB, the largest upload level that keeps idle buffers
constexpr size_t Level64 = 26;

// Hands out `count` buffers of `size` at once (none given back), then lets the GPU pass all of them.
void MakeIdle(Fixture& f, size_t size, MemoryUsage usage, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        (void)f.pool.Request(size, usage, false);
    }
    f.scheduler.Finish();
    f.scheduler.Finish();
}
} // namespace

TEST_CASE("Upload staging sweep keeps two idle buffers per level up to 32 MiB, and they are reused",
          "[upload-staging]") {
    // docs/speed-round.md V3.1 item 3 (Fritchii 7d75f913 bit 1).
    Fixture f;
    MakeIdle(f, Big, MemoryUsage::Upload, 4);
    REQUIRE(f.pool.created == 4);
    REQUIRE(f.pool.Held(MemoryUsage::Upload, Level32) == 4);
    f.pool.Sweep(MemoryUsage::Upload, Level32);
    CHECK(f.pool.Held(MemoryUsage::Upload, Level32) == 2);
    // A second sweep keeps them: only idle buffers past the second are deleted.
    f.pool.Sweep(MemoryUsage::Upload, Level32);
    CHECK(f.pool.Held(MemoryUsage::Upload, Level32) == 2);
    // After the pause, the next uploads of that size get the kept buffers, not new allocations.
    (void)f.pool.Request(Big, MemoryUsage::Upload, false);
    (void)f.pool.Request(Big, MemoryUsage::Upload, false);
    CHECK(f.pool.created == 4);
    (void)f.pool.Request(Big, MemoryUsage::Upload, false);
    CHECK(f.pool.created == 5);
    CHECK(failed_asserts == 0);
}

TEST_CASE("Upload staging sweep never deletes buffers in use or held deferred", "[upload-staging]") {
    Fixture f;
    MakeIdle(f, Big, MemoryUsage::Upload, 6);
    // Two in use (the GPU has not passed them) and one held deferred (tick at the maximum), all reusing idle ones.
    (void)f.pool.Request(Big, MemoryUsage::Upload, false);
    (void)f.pool.Request(Big, MemoryUsage::Upload, false);
    StagingBufferRef held = f.pool.Request(Big, MemoryUsage::Upload, true);
    REQUIRE(f.pool.created == 6);
    // Three idle left: one goes, the two in use, the deferred one and two idle stay.
    f.pool.Sweep(MemoryUsage::Upload, Level32);
    CHECK(f.pool.Held(MemoryUsage::Upload, Level32) == 5);
    // Given back and passed by the GPU: five idle, two stay.
    f.pool.FreeDeferred(held);
    f.scheduler.Finish();
    f.scheduler.Finish();
    f.pool.Sweep(MemoryUsage::Upload, Level32);
    CHECK(f.pool.Held(MemoryUsage::Upload, Level32) == 2);
    CHECK(failed_asserts == 0);
}

TEST_CASE("Staging sweep frees every idle buffer above 32 MiB and outside the upload cache", "[upload-staging]") {
    Fixture f;
    MakeIdle(f, 2 * Big, MemoryUsage::Upload, 3);
    REQUIRE(f.pool.Held(MemoryUsage::Upload, Level64) == 3);
    f.pool.Sweep(MemoryUsage::Upload, Level64);
    CHECK(f.pool.Held(MemoryUsage::Upload, Level64) == 0);
    MakeIdle(f, Big, MemoryUsage::Download, 3);
    REQUIRE(f.pool.Held(MemoryUsage::Download, Level32) == 3);
    f.pool.Sweep(MemoryUsage::Download, Level32);
    CHECK(f.pool.Held(MemoryUsage::Download, Level32) == 0);
    CHECK(failed_asserts == 0);
}
