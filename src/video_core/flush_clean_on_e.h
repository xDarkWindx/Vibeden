// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// docs/critical-path-study.md 10.60 (ONEF_FLUSH_E as the experiment flush_clean_on_e): the pure parts of the policy, a
// declared performance experiment of the posted path (render_thread=on). E answers a flush it tests clean by itself,
// before CatchUpRender(MemoryFlush), instead of waiting for R. Port of xDarkWindx/xFritchx (OneFollowerFlushClean,
// vk_rasterizer.cpp, and OneFollower::FlushOnEngine, one_follower.h), as a policy and with the three filters this tree has:
//  - buffer half: no page of the range is in SessionGpuWrittenPages (video_core/gpu_written_pages.h). E marks it when it
//    fills the draw's, compute's or DMA's buffer side, before the packet that writes the page (or R does, inside a draw
//    lent to it with E parked), so a page never marked has nothing to download at R's place or anywhere.
//  - query half: no page of the range holds a counter report: E's marks of posted reports (render_pages.h MarkQuery, at
//    the post) and the query cache's own page filter (every registered report, QueryCacheBase::EnableReportPages).
//  - texture half: only with R caught up (an image is registered when R plays the draw that renders to it) and no page of
//    the range ever held an image (render_pages.h MarkImage).
// No Vulkan, no engine type: the rasterizer calls Decide with the real filters; src/tests/video_core/flush_clean_on_e.cpp
// (tools/policy-harness, tools/frame-stats-harness) runs this header.

#include <atomic>
#include <cstdint>
#include <string>

#include "video_core/shader_build_stats.h"

namespace VideoCommon::FlushCleanOnE {

/// In the order of the policy's modes (core/policy_registry.h, kFlushCleanOnEModes).
enum class Mode : unsigned char { Off = 0, On = 1 };

/// The mode as the policy spells it, for the log and the statistics line.
[[nodiscard]] constexpr const char* Name(Mode mode) noexcept {
    return mode == Mode::On ? "on" : "off";
}

/// What E's test said about one flush.
enum class Verdict : unsigned char {
    NotTested,         ///< off, not on E, address or size 0, or no half asked: the flush takes the path of before
    Skip,              ///< every asked half is clean: the flush does nothing at R's place
    HeldBuffer,        ///< a page of the range was written by the GPU
    HeldQuery,         ///< a page of the range holds a counter report
    HeldTextureBehind, ///< the texture half is asked and R has not played everything E posted
    HeldTextureImage,  ///< the texture half is asked, R is caught up, and a page of the range holds or held an image
};

/// Which halves of the flush are asked, from the `which` of the call. A half the original answers without looking at
/// (MustFlushRegion never looks at queries, nor at textures with the TextureFlush part off) is not asked here either.
struct Halves {
    bool buffer{};
    bool query{};
    bool texture{};
    [[nodiscard]] constexpr bool Any() const noexcept {
        return buffer || query || texture;
    }
};

/// The test, lazily: each filter is asked only if the halves before it were clean, in the order buffer, query, texture
/// (the cheapest first, and the reason a flush is held is the first one that holds it).
/// `on_engine`: the calling thread is E (the lender, not R): the filters are E's own. `written(addr, size)`: a page of
/// the range is in SessionGpuWrittenPages. `report(addr, size)`: a page holds a counter report. `behind()`: R has not
/// played everything E posted (and nothing E carried is pending). `image(addr, size)`: a page ever held an image.
template <class Written, class Report, class Behind, class Image>
[[nodiscard]] constexpr Verdict Decide(Mode mode, bool on_engine, std::uint64_t addr, std::uint64_t size, Halves halves,
                                       Written&& written, Report&& report, Behind&& behind, Image&& image) {
    if (mode == Mode::Off || !on_engine || addr == 0 || size == 0 || !halves.Any()) {
        return Verdict::NotTested;
    }
    if (halves.buffer && written(addr, size)) {
        return Verdict::HeldBuffer;
    }
    if (halves.query && report(addr, size)) {
        return Verdict::HeldQuery;
    }
    if (halves.texture) {
        if (behind()) {
            return Verdict::HeldTextureBehind;
        }
        if (image(addr, size)) {
            return Verdict::HeldTextureImage;
        }
    }
    return Verdict::Skip;
}

/// The window counts of the policy's line (relaxed; taken by the statistics report).
struct Snapshot {
    std::uint64_t tested{};               ///< flushes E tested (FlushRegion and MustFlushRegion, on E)
    std::uint64_t skipped{};              ///< ... that were clean: answered without catching R up
    std::uint64_t held_buffer{};          ///< ... held by the buffer half
    std::uint64_t held_query{};           ///< ... held by the query half
    std::uint64_t held_texture_behind{};  ///< ... held by the texture half with R behind
    std::uint64_t held_texture_image{};   ///< ... held by the texture half with an image page (R caught up)
    std::uint64_t other_thread{};         ///< flushes that reached the rasterizer off E (R, or any other thread): not tested
};

struct Counters {
    std::atomic<std::uint64_t> tested{}, skipped{}, held_buffer{}, held_query{}, held_texture_behind{},
        held_texture_image{}, other_thread{};

    static void Add(std::atomic<std::uint64_t>& counter, std::uint64_t value) noexcept {
        counter.fetch_add(value, std::memory_order_relaxed);
    }
    /// Counts one verdict (NotTested counts nothing).
    void Note(Verdict verdict) noexcept {
        if (verdict == Verdict::NotTested) {
            return;
        }
        Add(tested, 1);
        switch (verdict) {
        case Verdict::Skip:
            Add(skipped, 1);
            break;
        case Verdict::HeldBuffer:
            Add(held_buffer, 1);
            break;
        case Verdict::HeldQuery:
            Add(held_query, 1);
            break;
        case Verdict::HeldTextureBehind:
            Add(held_texture_behind, 1);
            break;
        case Verdict::HeldTextureImage:
            Add(held_texture_image, 1);
            break;
        case Verdict::NotTested:
            break;
        }
    }
    [[nodiscard]] Snapshot Take() noexcept {
        const auto take = [](std::atomic<std::uint64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
        Snapshot s;
        s.tested = take(tested);
        s.skipped = take(skipped);
        s.held_buffer = take(held_buffer);
        s.held_query = take(held_query);
        s.held_texture_behind = take(held_texture_behind);
        s.held_texture_image = take(held_texture_image);
        s.other_thread = take(other_thread);
        return s;
    }
};
/// The emulator's (one rasterizer).
inline Counters counters;

/// The policy's line: said with the policy on only (zeros included), per second of the window.
[[nodiscard]] inline std::string FormatLine(const Snapshot& c, double seconds, Mode mode) {
    using ShaderBuildStats::Fixed;
    const auto per_second = [&](std::uint64_t value) {
        return Fixed(seconds > 0.0 ? static_cast<double>(value) / seconds : 0.0, 0) + "/s";
    };
    return std::string{"Flush clean on E (flush_clean_on_e="} + Name(mode) + "; 10.60): tested " + per_second(c.tested) +
           ", skipped " + per_second(c.skipped) + "; held by buffer " + per_second(c.held_buffer) + ", query " +
           per_second(c.held_query) + ", texture with R behind " + per_second(c.held_texture_behind) +
           ", texture with an image page " + per_second(c.held_texture_image) + "; not tested off E " +
           per_second(c.other_thread);
}

} // namespace VideoCommon::FlushCleanOnE
