// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 18.2: the pure decisions and the two statistics lines of video_core/draw_shortcuts.h. Run by
// tools/frame-stats-harness (the [draw-shortcuts] cases) and by the emulator's test target.

#include <algorithm>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include "video_core/draw_shortcuts.h"
#include "video_core/quiet_pages.h"

namespace DS = VideoCommon::DrawShortcuts;

namespace {
DS::PipelineKeyReuse AllClean() {
    return {.pipeline_valid = true, .same_channel = true, .registers_clean = true,
            .shaders_clean = true, .topology_same = true, .settings_same = true};
}
} // namespace

TEST_CASE("draw shortcuts: the pipeline key is skipped only when every input is clean", "[draw-shortcuts]") {
    CHECK(DS::MaySkipPipelineKey(AllClean()));
    auto in = AllClean();
    in.pipeline_valid = false;
    CHECK_FALSE(DS::MaySkipPipelineKey(in));
    in = AllClean();
    in.same_channel = false;
    CHECK_FALSE(DS::MaySkipPipelineKey(in));
    in = AllClean();
    in.registers_clean = false;
    CHECK_FALSE(DS::MaySkipPipelineKey(in));
    in = AllClean();
    in.shaders_clean = false;
    CHECK_FALSE(DS::MaySkipPipelineKey(in));
    in = AllClean();
    in.topology_same = false;
    CHECK_FALSE(DS::MaySkipPipelineKey(in));
    in = AllClean();
    in.settings_same = false;
    CHECK_FALSE(DS::MaySkipPipelineKey(in));
}

TEST_CASE("draw shortcuts: the index bind is skipped only when handle, offset and type repeat", "[draw-shortcuts]") {
    const DS::IndexBind last{.buffer = 0x10, .offset = 64, .type = 1, .known = true};
    CHECK(DS::MaySkipIndexBind(last, last));
    DS::IndexBind other = last;
    other.buffer = 0x11;
    CHECK_FALSE(DS::MaySkipIndexBind(last, other));
    other = last;
    other.offset = 68;
    CHECK_FALSE(DS::MaySkipIndexBind(last, other));
    other = last;
    other.type = 0;
    CHECK_FALSE(DS::MaySkipIndexBind(last, other));
    // A new command buffer: nothing known, so the first bind is recorded even when the values repeat.
    DS::IndexBind fresh = last;
    fresh.known = false;
    CHECK_FALSE(DS::MaySkipIndexBind(fresh, last));
    CHECK_FALSE(DS::MaySkipIndexBind(DS::IndexBind{}, DS::IndexBind{}));
}

TEST_CASE("draw shortcuts: the rescaling push is skipped only when layout and all six words repeat", "[draw-shortcuts]") {
    DS::RescalePush last{.layout = 7, .words = {1, 2, 3, 4, 5, 6}, .known = true};
    CHECK(DS::MaySkipRescalePush(last, last));
    DS::RescalePush other = last;
    other.layout = 8;
    CHECK_FALSE(DS::MaySkipRescalePush(last, other));
    for (std::size_t word = 0; word < DS::RescaleWords; ++word) {
        other = last;
        other.words[word] += 1;
        INFO(word);
        CHECK_FALSE(DS::MaySkipRescalePush(last, other));
    }
    DS::RescalePush fresh = last;
    fresh.known = false;
    CHECK_FALSE(DS::MaySkipRescalePush(fresh, last));
}

TEST_CASE("draw shortcuts: the first cache with something follows the order the caches are applied", "[draw-shortcuts]") {
    using F = DS::FirstChange;
    CHECK(DS::ClassifyQuiet({}) == F::None);
    CHECK(DS::ClassifyQuiet({.image = true}) == F::Image);
    CHECK(DS::ClassifyQuiet({.buffer_armed = true}) == F::BufferArmed);
    CHECK(DS::ClassifyQuiet({.buffer_gpu_modified = true}) == F::BufferGpuModified);
    CHECK(DS::ClassifyQuiet({.shader = true}) == F::Shader);
    CHECK(DS::ClassifyQuiet({.query = true}) == F::Query);
    CHECK(DS::ClassifyQuiet({.image = true, .buffer_armed = true, .shader = true, .query = true}) == F::Image);
    CHECK(DS::ClassifyQuiet({.buffer_armed = true, .buffer_gpu_modified = true, .shader = true}) ==
          F::BufferGpuModified);
    CHECK(DS::ClassifyQuiet({.buffer_armed = true, .shader = true, .query = true}) == F::BufferArmed);
    CHECK(DS::ClassifyQuiet({.shader = true, .query = true}) == F::Shader);
}

TEST_CASE("draw shortcuts: the Draw shortcuts line", "[draw-shortcuts]") {
    DS::Counters counters;
    for (int i = 0; i < 8; ++i) {
        DS::NoteDraw(counters, DS::Item::PipelineKey, false);
    }
    DS::NoteDraw(counters, DS::Item::PipelineKey, true);
    for (int i = 0; i < 4; ++i) {
        DS::NoteDraw(counters, DS::Item::IndexBind, false);
    }
    DS::NoteDraw(counters, DS::Item::RescalePush, false);
    DS::NoteDraw(counters, DS::Item::RescalePush, true);
    DS::NoteDraw(counters, DS::Item::RescalePush, true);
    const auto totals = DS::Take(counters);
    CHECK(totals.taken[0] == 8);
    CHECK(totals.differed[0] == 1);
    CHECK(totals.taken[1] == 4);
    CHECK(totals.differed[1] == 0);
    CHECK(totals.taken[2] == 1);
    CHECK(totals.differed[2] == 2);
    CHECK(DS::Format(totals, 2.0) ==
          "Draw shortcuts (draw-path-plan 18.2): pipeline key 4/s taken, 1 differed; index bind 2/s taken, 0 differed; "
          "rescaling push 0/s taken, 2 differed (a difference is a defect: the old result was used)");
    // Taken empties the counters.
    const auto again = DS::Take(counters);
    CHECK(again.taken[0] == 0);
    CHECK(again.differed[2] == 0);
}

TEST_CASE("draw shortcuts: the Quiet invalidations line", "[draw-shortcuts]") {
    using F = DS::FirstChange;
    using K = DS::QuietKind;
    DS::QuietCounters counters;
    for (int i = 0; i < 6; ++i) {
        DS::NoteQuiet(counters, K::FlushBatch, F::None);
    }
    DS::NoteQuiet(counters, K::FlushBatch, F::Image);
    DS::NoteQuiet(counters, K::FlushBatch, F::BufferArmed);
    DS::NoteQuiet(counters, K::FlushBatch, F::BufferGpuModified);
    DS::NoteQuiet(counters, K::FlushBatch, F::Shader);
    DS::NoteQuiet(counters, K::InlineUpload, F::Query);
    DS::NoteQuiet(counters, K::InlineUpload, F::None);
    const auto totals = DS::TakeQuiet(counters);
    CHECK(totals.Batches(K::FlushBatch) == 10);
    CHECK(totals.Batches(K::InlineUpload) == 2);
    CHECK(DS::FormatQuiet(totals, 1.0) ==
          "Quiet invalidations (ID-0): flush caching batches 10/s, quiet 60.0%; first cache with something: image 1/s, "
          "buffer armed 1/s, buffer GPU-modified 1/s, shader 1/s, query 0/s; inline upload invalidations 2/s, quiet "
          "50.0%; first cache with something: image 0/s, buffer armed 0/s, buffer GPU-modified 0/s, shader 0/s, query 1/s; "
          "quiet bits (draw-path-plan 20.1): off");
    CHECK(DS::FormatQuiet(DS::QuietTotals{}, 1.0).find("quiet 0.0%") != std::string::npos);
}

TEST_CASE("draw shortcuts: the quiet bits part of the Quiet invalidations line and the self-check", "[draw-shortcuts]") {
    using F = DS::FirstChange;
    using K = DS::QuietKind;
    using V = DS::BitsVerdict;
    // The verdict: only a batch the bits called quiet is judged; a classification that found something is a disagreement
    // while the bits still say quiet, and a race with an arming site once they do not.
    CHECK(DS::JudgeQuietBits(false, F::None, false) == V::NotAsked);
    CHECK(DS::JudgeQuietBits(false, F::Image, true) == V::NotAsked);
    CHECK(DS::JudgeQuietBits(true, F::None, true) == V::Agree);
    CHECK(DS::JudgeQuietBits(true, F::None, false) == V::Agree);
    CHECK(DS::JudgeQuietBits(true, F::Query, true) == V::Disagree);
    CHECK(DS::JudgeQuietBits(true, F::Shader, false) == V::Raced);
    for (const F first : {F::Image, F::BufferArmed, F::BufferGpuModified, F::Shader, F::Query}) {
        CHECK(DS::JudgeQuietBits(true, first, true) == V::Disagree);
        CHECK(DS::JudgeQuietBits(true, first, false) == V::Raced);
    }
    CHECK(std::string{DS::FirstChangeName(F::Image)} == "an image");
    CHECK(std::string{DS::FirstChangeName(F::Shader)} == "a shader entry or a pending removal");
    DS::QuietCounters counters;
    DS::NoteBitsVerdict(counters, K::FlushBatch, V::NotAsked);
    for (int i = 0; i < 5; ++i) {
        DS::NoteBitsVerdict(counters, K::FlushBatch, V::Agree);
    }
    DS::NoteBitsVerdict(counters, K::FlushBatch, V::Raced);
    DS::NoteBitsVerdict(counters, K::InlineUpload, V::Agree);
    DS::NoteBitsVerdict(counters, K::InlineUpload, V::Disagree);
    DS::NoteBitsVerdict(counters, K::InlineUpload, V::Disagree);
    auto totals = DS::TakeQuiet(counters);
    CHECK(totals.bits_quiet[0] == 6);
    CHECK(totals.bits_quiet[1] == 3);
    CHECK(totals.disagreed == 2);
    CHECK(totals.raced == 1);
    const auto again = DS::TakeQuiet(counters); // Take empties the counters
    CHECK(again.bits_quiet[0] == 0);
    CHECK(again.disagreed == 0);
    CHECK(again.raced == 0);
    totals.bits_on = true;
    totals.bits_set = 40;
    totals.bits_cleared = 12;
    totals.epoch_conflicts = 2;
    const std::string line = DS::FormatQuiet(totals, 2.0);
    CHECK(line.ends_with("; quiet bits (draw-path-plan 20.1): called quiet by the bits, flush caching 3/s, inline 2/s; bits set "
                         "20/s, cleared by arming 6/s, epoch conflicts 1/s; self-check disagreements 2 (must be 0), raced with "
                         "an arming 1"));
    // The first parts of the line are not touched by the bits part.
    CHECK(line.starts_with("Quiet invalidations (ID-0): flush caching batches 0/s, quiet 0.0%;"));
}

namespace {
// docs/critical-path-study.md 10.133 T2: a texture owner whose quiet answer per range the test scripts, and a log of the
// order of the fence, the tests and the notices.
struct NoticeWorld {
    std::vector<std::string> events;
    std::vector<std::pair<std::uint64_t, std::uint64_t>> told;
    std::vector<std::uint64_t> active; ///< addresses of the ranges whose pages are NOT quiet; every other range is

    bool Quiet(std::uint64_t address, std::uint64_t size) {
        events.push_back("test " + std::to_string(address));
        (void)size;
        for (const std::uint64_t a : active) {
            if (a == address) {
                return false;
            }
        }
        return true;
    }
    DS::TextureNoticeBefore Before(DS::PendingTextureNotices& pending, std::uint64_t address, std::uint64_t size) {
        return DS::NoteTextureNotice(pending, address, size,
                                     [&](std::uint64_t a, std::uint64_t s) { return Quiet(a, s); });
    }
    std::uint32_t After(DS::PendingTextureNotices& pending) {
        return DS::CompleteTextureNotices(
            pending, [&] { events.push_back("fence"); }, [&](std::uint64_t a, std::uint64_t s) { return Quiet(a, s); },
            [&](std::uint64_t a, std::uint64_t s) {
                events.push_back("notify " + std::to_string(a));
                told.emplace_back(a, s);
            });
    }
};
} // namespace

TEST_CASE("texture notice: an owner active before the store is told before it, and nothing waits for after",
          "[draw-shortcuts]") {
    using B = DS::TextureNoticeBefore;
    NoticeWorld world;
    world.active = {0x1000};
    DS::PendingTextureNotices pending;
    CHECK(world.Before(pending, 0x1000, 8) == B::LockNow);
    CHECK(pending.count == 0);
    world.events.clear();
    CHECK(world.After(pending) == 0);
    CHECK(world.events.empty()); // no fence and no test: nothing was noted
    CHECK(world.told.empty());
}

TEST_CASE("texture notice: quiet before and quiet after skips the notice; the after-test fences first",
          "[draw-shortcuts]") {
    using B = DS::TextureNoticeBefore;
    NoticeWorld world;
    DS::PendingTextureNotices pending;
    CHECK(world.Before(pending, 0x2000, 16) == B::Noted);
    REQUIRE(pending.count == 1);
    CHECK(pending.ranges[0].address == 0x2000);
    CHECK(pending.ranges[0].size == 16);
    world.events.clear();
    // ... the store ...
    CHECK(world.After(pending) == 0);
    CHECK(world.events == std::vector<std::string>{"fence", "test 8192"});
    CHECK(world.told.empty());
    CHECK(pending.count == 0);
    // A second completion has nothing left.
    world.events.clear();
    CHECK(world.After(pending) == 0);
    CHECK(world.events.empty());
}

TEST_CASE("texture notice: quiet before and active after (the owner armed in between) is told after the store",
          "[draw-shortcuts]") {
    using B = DS::TextureNoticeBefore;
    NoticeWorld world;
    DS::PendingTextureNotices pending;
    CHECK(world.Before(pending, 0x3000, 4) == B::Noted);
    world.events.clear();
    world.active = {0x3000}; // the owner arms between the before-test and the after-test
    CHECK(world.After(pending) == 1);
    CHECK(world.events == std::vector<std::string>{"fence", "test 12288", "notify 12288"});
    REQUIRE(world.told.size() == 1);
    CHECK(world.told[0] == std::pair<std::uint64_t, std::uint64_t>{0x3000, 4});
    CHECK(pending.count == 0);
}

TEST_CASE("texture notice: an exclusive store that fails runs the same after-test", "[draw-shortcuts]") {
    using B = DS::TextureNoticeBefore;
    // The decision is not told whether a store happened: the same calls and the same answers with and without one.
    for (const bool arm_between : {false, true}) {
        INFO(arm_between);
        NoticeWorld world;
        DS::PendingTextureNotices pending;
        CHECK(world.Before(pending, 0x4000, 8) == B::Noted);
        world.events.clear();
        // ... the compare-and-swap fails: nothing stored ...
        if (arm_between) {
            world.active = {0x4000};
        }
        CHECK(world.After(pending) == (arm_between ? 1u : 0u));
        REQUIRE(world.events.size() >= 2);
        CHECK(world.events[0] == "fence");
        CHECK(world.events[1] == "test 16384");
        CHECK(world.told.size() == (arm_between ? 1u : 0u));
        CHECK(pending.count == 0); // no range stays pending on the thread
    }
}

TEST_CASE("texture notice: several ranges (device aliases) get one decision each", "[draw-shortcuts]") {
    using B = DS::TextureNoticeBefore;
    NoticeWorld world;
    world.active = {0x6000};
    DS::PendingTextureNotices pending;
    CHECK(world.Before(pending, 0x5000, 8) == B::Noted);
    CHECK(world.Before(pending, 0x6000, 8) == B::LockNow);
    CHECK(world.Before(pending, 0x7000, 8) == B::Noted);
    CHECK(world.Before(pending, 0x8000, 8) == B::Noted);
    CHECK(pending.count == 3);
    world.events.clear();
    world.active = {0x7000}; // armed in between: only this one is told after
    CHECK(world.After(pending) == 1);
    CHECK(world.events == std::vector<std::string>{"fence", "test 20480", "test 28672", "notify 28672", "test 32768"});
    REQUIRE(world.told.size() == 1);
    CHECK(world.told[0].first == 0x7000);
}

TEST_CASE("texture notice: a range that does not fit the note is told before the store", "[draw-shortcuts]") {
    using B = DS::TextureNoticeBefore;
    NoticeWorld world;
    DS::PendingTextureNotices pending;
    for (std::uint32_t slot = 0; slot < DS::PendingTextureNotices::Slots; ++slot) {
        CHECK(world.Before(pending, 0x10000 + slot * 0x1000, 8) == B::Noted);
    }
    CHECK(pending.count == DS::PendingTextureNotices::Slots);
    // Past the slots: told now; the noted ones are untouched.
    CHECK(world.Before(pending, 0x20000, 8) == B::Overflow);
    CHECK(pending.count == DS::PendingTextureNotices::Slots);
    CHECK(pending.ranges[DS::PendingTextureNotices::Slots - 1].address == 0x13000);
    // A size past 32 bits never fits a slot, even with slots free.
    DS::PendingTextureNotices fresh;
    CHECK(world.Before(fresh, 0x30000, std::uint64_t{1} << 32) == B::Unfit);
    CHECK(fresh.count == 0);
    CHECK(world.Before(fresh, 0x30000, (std::uint64_t{1} << 32) - 1) == B::Noted);
    CHECK(fresh.ranges[0].size == 0xffffffffu);
    // An active range is LockNow whatever the slots say.
    world.active = {0x20000};
    CHECK(world.Before(pending, 0x20000, 8) == B::LockNow);
    // The thread's own pending set starts empty.
    CHECK(DS::ThreadTextureNotices().count == 0);
}

TEST_CASE("texture notice: the counters and the CPU write texture notice line", "[draw-shortcuts]") {
    using B = DS::TextureNoticeBefore;
    using V = DS::BitsVerdict;
    DS::TextureNoticeCounters counters;
    for (int i = 0; i < 6; ++i) {
        DS::NoteTextureBefore(counters, B::Noted);
    }
    for (int i = 0; i < 4; ++i) {
        DS::NoteTextureBefore(counters, B::LockNow);
    }
    DS::NoteTextureBefore(counters, B::Overflow);
    DS::NoteTextureBefore(counters, B::Overflow);
    DS::NoteTextureBefore(counters, B::Unfit);
    DS::NoteTextureAfter(counters, 4, 1);
    DS::NoteTextureAfter(counters, 2, 0);
    DS::NoteTextureVerify(counters, V::NotAsked);
    DS::NoteTextureVerify(counters, V::NotAsked);
    DS::NoteTextureVerify(counters, V::NotAsked);
    DS::NoteTextureVerify(counters, V::Agree);
    DS::NoteTextureVerify(counters, V::Disagree);
    DS::NoteTextureVerify(counters, V::Raced);
    DS::NoteTextureVerify(counters, V::Raced);
    const DS::TextureNoticeTotals t = DS::TakeTextureNotice(counters);
    CHECK(t.noted == 6);
    CHECK(t.locked_before == 4);
    CHECK(t.overflow == 2);
    CHECK(t.unfit == 1);
    CHECK(t.quiet_after == 5);
    CHECK(t.told_after == 1);
    CHECK(t.not_compared == 3);
    CHECK(t.compared == 4); // agree, disagree and the two races
    CHECK(t.disagree == 1);
    CHECK(t.raced == 2);
    const DS::TextureNoticeTotals again = DS::TakeTextureNotice(counters); // Take empties the counters
    CHECK(again.noted == 0);
    CHECK(again.quiet_after == 0);
    CHECK(again.compared == 0);
    CHECK(again.disagree == 0);
    CHECK(DS::FormatTextureNotice(t, false, 1.0) ==
          "CPU write texture notice (critical-path-study 10.133 T2): map: told before the store (owner active) 4/s, "
          "noted 6/s (quiet after the store 5/s, told after it 1/s); told before the store past the slots 2/s, too "
          "large to note 1/s");
    CHECK(DS::FormatTextureNotice(t, true, 1.0) ==
          "CPU write texture notice (critical-path-study 10.133 T2): verify: compared 4/s, not compared (bits not "
          "quiet) 3/s, past the slots 2/s, too large 1/s; pages armed during the write 0/s; disagree 1 (must be 0), "
          "raced with an arming 2");
    // The rate is per second of the window.
    CHECK(DS::FormatTextureNotice(t, false, 2.0).find("noted 3/s") != std::string::npos);
}

namespace {
// docs/critical-path-study.md 10.135 T2-B1: the component of draw_shortcuts.h (TextureNoticeBeforeStore and
// TextureNoticeAfterStore) driven with the real QuietPages behind a stand-in that logs every fence and bit test, a guest
// memory of one page seen at one or more device addresses (aliases), and a fake texture owner that arms and reads that
// memory at a chosen point of the write. The owner's image is CPU-modified while its bits are quiet (that is what the
// bits mean), so it uploads again at its next use; a notice makes it CPU-modified again.
struct LoggedOwnerMap {
    static constexpr std::uint64_t PageBits = VideoCommon::QuietPages::PageBits;
    static inline thread_local std::vector<std::string>* log = nullptr;
    std::unique_ptr<VideoCommon::QuietPages> pages = std::make_unique<VideoCommon::QuietPages>();

    static void Fence() noexcept {
        if (log != nullptr) {
            log->push_back("fence");
        }
        VideoCommon::QuietPages::Fence();
    }
    [[nodiscard]] bool AllQuietUnfenced(std::uint64_t address, std::uint64_t size) const {
        if (log != nullptr) {
            log->push_back("test " + std::to_string(address));
        }
        return pages->AllQuietUnfenced(address, size);
    }
};

/// Where the fake owner arms and reads, relative to the write.
enum class ArmPoint { Never, BeforeFirstTest, BetweenTestAndStore, BetweenStoreAndCompletion };

struct OwnerWorld {
    static constexpr std::uint64_t Page = VideoCommon::QuietPages::PageSize;
    std::vector<std::string> events;
    LoggedOwnerMap map;
    std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(Page, 0x11); ///< one guest page
    std::vector<std::uint64_t> device;     ///< the device addresses of that page (aliases)
    std::uint64_t image_device{};          ///< the device address the owner's image uses
    std::vector<std::uint8_t> image_bytes; ///< the owner's copy
    bool image_cpu_modified = true;
    std::uint32_t notices = 0;
    std::uint32_t image_notices = 0; ///< notices over the owner's image
    DS::PendingTextureNotices pending;
    DS::TextureNoticeCounters counters;
    DS::TextureNoticeMode mode;
    DS::TextureNoticeCompletion completion; ///< of the last write

    OwnerWorld(std::vector<std::uint64_t> device_, std::uint64_t image_device_,
               DS::TextureNoticeMode mode_ = DS::TextureNoticeMode::Map)
        : device{std::move(device_)}, image_device{image_device_}, image_bytes{memory}, mode{mode_} {
        LoggedOwnerMap::log = &events;
        for (const std::uint64_t address : device) {
            const VideoCommon::QuietPages::Range range{address, static_cast<std::size_t>(Page)};
            REQUIRE(map.pages->SetBatch(map.pages->Epoch(), std::span{&range, 1}));
        }
    }
    ~OwnerWorld() {
        LoggedOwnerMap::log = nullptr;
    }
    OwnerWorld(const OwnerWorld&) = delete;
    OwnerWorld& operator=(const OwnerWorld&) = delete;

    /// The owner arms its pages (the bit first, as every arming site) and then reads guest memory into its image.
    void OwnerArmsAndReads() {
        events.push_back("owner arms and reads");
        map.pages->Arm(image_device, Page);
        image_bytes = memory;
        image_cpu_modified = false;
    }
    /// The notice with the texture cache lock: the owner's image over the range becomes CPU-modified. Returns what the
    /// classification answers: an image the write marks (one not CPU-modified yet).
    bool Notify(std::uint64_t address, std::uint64_t size) {
        events.push_back("notify " + std::to_string(address));
        ++notices;
        const bool hits = address < image_device + Page && image_device < address + size;
        const bool marks = hits && !image_cpu_modified;
        if (hits) {
            image_cpu_modified = true;
            ++image_notices;
        }
        return marks;
    }
    void Before(std::uint64_t address, std::uint64_t size) {
        DS::TextureNoticeBeforeStore(
            mode, static_cast<const LoggedOwnerMap*>(&map), pending, address, size,
            [this](std::uint64_t a, std::uint64_t s) { return Notify(a, s); }, counters, true);
    }
    std::uint32_t After() {
        events.push_back("complete");
        completion = DS::TextureNoticeAfterStore(
            mode, static_cast<const LoggedOwnerMap*>(&map), pending,
            [this](std::uint64_t a, std::uint64_t s) { return Notify(a, s); }, counters, true);
        return completion.told;
    }
    /// One guest write of `bytes` at `offset` of the page, told at every device address of the page; `stored` false is
    /// an exclusive store that fails. The owner arms and reads at `point`.
    void Write(std::uint64_t offset, const std::vector<std::uint8_t>& bytes, ArmPoint point, bool stored = true) {
        if (point == ArmPoint::BeforeFirstTest) {
            OwnerArmsAndReads();
        }
        for (const std::uint64_t address : device) {
            Before(address + offset, bytes.size());
        }
        if (point == ArmPoint::BetweenTestAndStore) {
            OwnerArmsAndReads();
        }
        if (stored) {
            events.push_back("store");
            std::copy(bytes.begin(), bytes.end(), memory.begin() + static_cast<std::ptrdiff_t>(offset));
        }
        if (point == ArmPoint::BetweenStoreAndCompletion) {
            OwnerArmsAndReads();
        }
        (void)After();
    }
    /// The owner's next use: an image CPU-modified uploads again from guest memory.
    void OwnerUses() {
        if (image_cpu_modified) {
            image_bytes = memory;
            image_cpu_modified = false;
        }
    }
};

const char* ArmPointName(ArmPoint point) {
    switch (point) {
    case ArmPoint::Never:
        return "never";
    case ArmPoint::BeforeFirstTest:
        return "before the first test";
    case ArmPoint::BetweenTestAndStore:
        return "between the first test and the store";
    case ArmPoint::BetweenStoreAndCompletion:
        return "between the store and the completion";
    }
    return "?";
}

constexpr ArmPoint AllArmPoints[] = {ArmPoint::Never, ArmPoint::BeforeFirstTest, ArmPoint::BetweenTestAndStore,
                                     ArmPoint::BetweenStoreAndCompletion};
} // namespace

TEST_CASE("texture notice component: an owner that arms and reads at any point of the write ends with the new bytes",
          "[draw-shortcuts]") {
    for (const ArmPoint point : AllArmPoints) {
        INFO(ArmPointName(point));
        OwnerWorld world{{0x40000}, 0x40000};
        world.Write(0x10, {0xa1, 0xa2, 0xa3, 0xa4}, point);
        world.OwnerUses();
        CHECK(world.image_bytes == world.memory);
        CHECK(world.image_bytes[0x10] == 0xa1);
        CHECK(world.pending.count == 0);
        // The owner that read the old bytes is the one the notice must reach.
        if (point == ArmPoint::BeforeFirstTest || point == ArmPoint::BetweenTestAndStore) {
            CHECK(world.notices == 1);
        }
    }
}

TEST_CASE("texture notice component: the owner that armed in between is told after the store, behind the barrier",
          "[draw-shortcuts]") {
    OwnerWorld world{{0x40000}, 0x40000};
    world.Write(0x20, {0x5a}, ArmPoint::BetweenTestAndStore);
    CHECK(world.events == std::vector<std::string>{"test 262176", "owner arms and reads", "store", "complete", "fence",
                                                   "test 262176", "notify 262176"});
    const DS::TextureNoticeTotals t = DS::TakeTextureNotice(world.counters);
    CHECK(t.noted == 1);
    CHECK(t.told_after == 1);
    CHECK(t.quiet_after == 0);
    // Quiet throughout: one test before, the barrier and one test after, no notice.
    OwnerWorld quiet{{0x40000}, 0x40000};
    quiet.Write(0x20, {0x5a}, ArmPoint::Never);
    CHECK(quiet.events == std::vector<std::string>{"test 262176", "store", "complete", "fence", "test 262176"});
    CHECK(quiet.notices == 0);
    CHECK(DS::TakeTextureNotice(quiet.counters).quiet_after == 1);
}

TEST_CASE("texture notice component: an exclusive store that fails ends with the owner holding guest memory",
          "[draw-shortcuts]") {
    for (const ArmPoint point : AllArmPoints) {
        INFO(ArmPointName(point));
        OwnerWorld world{{0x40000}, 0x40000};
        world.Write(0x30, {0xee, 0xef}, point, false);
        world.OwnerUses();
        CHECK(world.image_bytes == world.memory);
        CHECK(world.memory[0x30] == 0x11); // nothing stored
        CHECK(world.pending.count == 0);   // no range stays pending on the thread
        if (point == ArmPoint::BetweenTestAndStore || point == ArmPoint::BetweenStoreAndCompletion) {
            // The same after-test as with a store: the owner that armed in between is told.
            CHECK(world.notices == 1);
        }
    }
}

TEST_CASE("texture notice component: device aliases of one page get one decision each, past the slots told before",
          "[draw-shortcuts]") {
    for (const ArmPoint point : AllArmPoints) {
        INFO(ArmPointName(point));
        // Three aliases; the owner's image is on the second.
        OwnerWorld world{{0x40000, 0x80000, 0xc0000}, 0x80000};
        world.Write(0x40, {0x77, 0x78}, point);
        world.OwnerUses();
        CHECK(world.image_bytes == world.memory);
        CHECK(world.image_bytes[0x40] == 0x77);
        if (point == ArmPoint::BetweenTestAndStore) {
            // Only the armed alias is told, after the store.
            CHECK(world.notices == 1);
            CHECK(std::find(world.events.begin(), world.events.end(), "notify " + std::to_string(0x80040)) !=
                  world.events.end());
        }
    }
    // More aliases than slots: the one past the slots is told before the store, in the order of locked. Its owner either
    // ends with the new bytes or got the notice; an owner that reads between that notice and the store keeps the old
    // bytes, the window of locked itself (10.133 T-B2 keeps it for every range told before the store).
    for (const ArmPoint point : AllArmPoints) {
        INFO(ArmPointName(point));
        std::vector<std::uint64_t> aliases;
        for (std::uint32_t index = 0; index <= DS::PendingTextureNotices::Slots; ++index) {
            aliases.push_back(0x100000 + std::uint64_t{index} * 0x40000);
        }
        OwnerWorld world{aliases, aliases.back()};
        world.Write(0x8, {0x99}, point);
        world.OwnerUses();
        CHECK((world.image_bytes == world.memory || world.image_notices != 0));
        CHECK(world.image_notices == 1); // past the slots: told before the store whatever the bits say
        CHECK(DS::TakeTextureNotice(world.counters).overflow == (point == ArmPoint::BeforeFirstTest ? 0u : 1u));
    }
    // Past the slots, the alias with the owner's image noted: the owner that armed in between is told after the store.
    OwnerWorld first{{0x100000, 0x140000, 0x180000, 0x1c0000, 0x200000}, 0x100000};
    first.Write(0x8, {0x99}, ArmPoint::BetweenTestAndStore);
    first.OwnerUses();
    CHECK(first.image_bytes == first.memory);
    CHECK(first.image_notices == 1);
}

TEST_CASE("texture notice component: no owner map tells every range, none dropped", "[draw-shortcuts]") {
    std::vector<std::string> events;
    DS::PendingTextureNotices pending;
    DS::TextureNoticeCounters counters;
    const auto notify = [&](std::uint64_t address, std::uint64_t) {
        events.push_back("notify " + std::to_string(address));
        return false;
    };
    for (const DS::TextureNoticeMode mode : {DS::TextureNoticeMode::Map, DS::TextureNoticeMode::Verify}) {
        INFO(static_cast<int>(mode));
        events.clear();
        DS::TextureNoticeBeforeStore(mode, static_cast<const LoggedOwnerMap*>(nullptr), pending, 0x1000, 8, notify,
                                     counters, true);
        CHECK(events == std::vector<std::string>{"notify 4096"});
        CHECK(pending.count == 0);
    }
    // A range noted while a map existed and completed without one is told by map, not dropped.
    pending.ranges[0] = {0x2000, 8};
    pending.count = 1;
    events.clear();
    CHECK(DS::TextureNoticeAfterStore(DS::TextureNoticeMode::Map, static_cast<const LoggedOwnerMap*>(nullptr), pending,
                                      notify, counters, true)
              .told == 1);
    CHECK(events == std::vector<std::string>{"notify 8192"});
    CHECK(pending.count == 0);
    // Verify had told it before the store: not judged, not told again.
    (void)DS::TakeTextureNotice(counters);
    pending.ranges[0] = {0x2000, 8, true};
    pending.count = 1;
    events.clear();
    CHECK(DS::TextureNoticeAfterStore(DS::TextureNoticeMode::Verify, static_cast<const LoggedOwnerMap*>(nullptr),
                                      pending, notify, counters, true)
              .disagree == 0);
    CHECK(events.empty());
    CHECK(pending.count == 0);
    CHECK(DS::TakeTextureNotice(counters).not_compared == 1);
}

TEST_CASE("texture notice component, verify: the shadow runs after the store, behind the barrier, and never tells",
          "[draw-shortcuts]") {
    for (const ArmPoint point : AllArmPoints) {
        INFO(ArmPointName(point));
        OwnerWorld world{{0x40000}, 0x40000, DS::TextureNoticeMode::Verify};
        world.Write(0x10, {0xa1, 0xa2}, point);
        // Every range told before the store (the path of locked); after it, the barrier and the tests alone.
        const auto complete = std::find(world.events.begin(), world.events.end(), "complete");
        REQUIRE(complete != world.events.end());
        CHECK(std::count_if(world.events.begin(), complete,
                            [](const std::string& event) { return event.rfind("notify", 0) == 0; }) == 1);
        const std::vector<std::string> after(complete + 1, world.events.end());
        const DS::TextureNoticeTotals t = DS::TakeTextureNotice(world.counters);
        CHECK(t.disagree == 0);
        CHECK(t.quiet_after == 0); // map's counters stay out of verify
        CHECK(t.told_after == 0);
        if (point == ArmPoint::BeforeFirstTest) {
            // The bits were not quiet before the store: nothing noted, nothing to judge.
            CHECK(after.empty());
            CHECK(t.not_compared == 1);
            CHECK(t.compared == 0);
            continue;
        }
        CHECK(t.compared == 1);
        CHECK(t.not_compared == 0);
        // The fenced before-test logs a fence first; the shadow's own barrier comes before its test.
        REQUIRE(after.size() >= 2);
        CHECK(after[0] == "fence");
        CHECK(after[1] == "test 262160");
        CHECK(std::none_of(after.begin(), after.end(),
                           [](const std::string& event) { return event.rfind("notify", 0) == 0; }));
        // An owner that armed during the write is what map would have told after the store: its page is counted.
        const bool armed_during = point == ArmPoint::BetweenTestAndStore || point == ArmPoint::BetweenStoreAndCompletion;
        CHECK(t.armed_pages == (armed_during ? 1u : 0u));
    }
}

TEST_CASE("texture notice component, verify: an image to mark with the bits quiet after the store is a disagreement",
          "[draw-shortcuts]") {
    // A stale bit (the fault verify is there to find): the owner's image is not CPU-modified while its page is quiet.
    {
        OwnerWorld world{{0x40000}, 0x40000, DS::TextureNoticeMode::Verify};
        world.image_cpu_modified = false;
        world.Write(0x10, {0xa1}, ArmPoint::Never);
        CHECK(world.completion.disagree == 1);
        CHECK(world.completion.first_disagree.address == 0x40010);
        CHECK(world.completion.first_disagree.size == 1);
        const DS::TextureNoticeTotals t = DS::TakeTextureNotice(world.counters);
        CHECK(t.compared == 1);
        CHECK(t.disagree == 1);
        CHECK(t.raced == 0);
        CHECK(t.armed_pages == 0);
    }
    // The same stale bit, but the owner arms during the write: map would have told it after the store (raced).
    for (const ArmPoint point : {ArmPoint::BetweenTestAndStore, ArmPoint::BetweenStoreAndCompletion}) {
        INFO(ArmPointName(point));
        OwnerWorld world{{0x40000}, 0x40000, DS::TextureNoticeMode::Verify};
        world.image_cpu_modified = false;
        world.Write(0x10, {0xa1}, point);
        CHECK(world.completion.disagree == 0);
        const DS::TextureNoticeTotals t = DS::TakeTextureNotice(world.counters);
        CHECK(t.disagree == 0);
        CHECK(t.raced == 1);
        CHECK(t.armed_pages == 1);
    }
    // An exclusive store that fails runs the same shadow.
    {
        OwnerWorld world{{0x40000}, 0x40000, DS::TextureNoticeMode::Verify};
        world.image_cpu_modified = false;
        world.Write(0x10, {0xa1}, ArmPoint::Never, false);
        CHECK(world.completion.disagree == 1);
        CHECK(world.pending.count == 0);
    }
}

TEST_CASE("texture notice component, verify: aliases are judged one by one, past the slots not judged",
          "[draw-shortcuts]") {
    // Three aliases; the owner's image (stale bit) is on the second; the first range is the one reported.
    OwnerWorld world{{0x40000, 0x80000, 0xc0000}, 0x80000, DS::TextureNoticeMode::Verify};
    world.image_cpu_modified = false;
    world.Write(0x40, {0x77}, ArmPoint::Never);
    CHECK(world.completion.disagree == 1);
    CHECK(world.completion.first_disagree.address == 0x80040);
    DS::TextureNoticeTotals t = DS::TakeTextureNotice(world.counters);
    CHECK(t.compared == 3);
    CHECK(t.disagree == 1);
    // More aliases than slots: the one past the slots is told before the store by map too, so it is not judged.
    std::vector<std::uint64_t> aliases;
    for (std::uint32_t index = 0; index <= DS::PendingTextureNotices::Slots; ++index) {
        aliases.push_back(0x100000 + std::uint64_t{index} * 0x40000);
    }
    OwnerWorld many{aliases, aliases.back(), DS::TextureNoticeMode::Verify};
    many.image_cpu_modified = false;
    many.Write(0x8, {0x99}, ArmPoint::Never);
    CHECK(many.completion.disagree == 0);
    t = DS::TakeTextureNotice(many.counters);
    CHECK(t.compared == DS::PendingTextureNotices::Slots);
    CHECK(t.overflow == 1);
    CHECK(t.disagree == 0);
}

TEST_CASE("texture notice component, verify: the pages armed during the write are counted page by page",
          "[draw-shortcuts]") {
    std::vector<std::string> events;
    LoggedOwnerMap map;
    const VideoCommon::QuietPages::Range pages{0x40000, 4 * VideoCommon::QuietPages::PageSize};
    REQUIRE(map.pages->SetBatch(map.pages->Epoch(), std::span{&pages, 1}));
    DS::PendingTextureNotices pending;
    DS::TextureNoticeCounters counters;
    const auto notify = [](std::uint64_t, std::uint64_t) { return false; };
    // Three pages written; two of them armed in between.
    DS::TextureNoticeBeforeStore(DS::TextureNoticeMode::Verify, static_cast<const LoggedOwnerMap*>(&map), pending,
                                 0x40800, 2 * VideoCommon::QuietPages::PageSize, notify, counters, false);
    map.pages->Arm(0x41000, 1);
    map.pages->Arm(0x42000, 1);
    (void)DS::TextureNoticeAfterStore(DS::TextureNoticeMode::Verify, static_cast<const LoggedOwnerMap*>(&map), pending,
                                      notify, counters, false);
    const DS::TextureNoticeTotals t = DS::TakeTextureNotice(counters);
    CHECK(t.armed_pages == 2);
    CHECK(t.compared == 1);
    CHECK(t.disagree == 0);
}
