// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <locale>
#include <optional>
#include <sstream>
#include <string>

#include "video_core/map_generation.h"

// docs/draw-path-plan.md 32.207 (experiment, policy uniform_page_memo): two exact cuts in the bind of a graphics uniform
// buffer (BufferCache::BindGraphicsUniformBuffer) for a game that slides its constant buffer pointer through a ring, where
// the exact-address memo of inventory 7.9.37 (P4) misses: every bind then translates the address again and leaves the
// binding without a buffer, and UpdateUniformBuffers runs FindBuffer for it at the draw.
//  - Translation per page, after xFritchx's TranslationMemo (memory_manager.h GpuToCpuAddressMemo, fritchii-v6 c36d853a): the
//    slot keeps the device address of the first byte of the last translated page of the GPU address space (the page of
//    the page table's finest grain, inside which the translation is linear). The same page in the same address space
//    while the mapping generation has not moved translates to that base plus the offset. Our generation (MapGeneration's
//    reader protocol) in place of map_serial: read before the walk, kept only when stable and unmoved after it.
//  - The buffer of the slot (ours; the reference keeps no buffer for a uniform bind): the buffer UpdateUniformBuffers
//    resolved for the slot's last binding, kept with the channel and the cache's binding_epoch after the resolution. A
//    new binding of the slot whose device range lies inside that buffer, while the epoch has not moved (no buffer made or
//    deleted since: the buffer is alive and the page table is the same), resolves to that buffer: FindBuffer returns the
//    buffer of the range's first page when the range is inside it, and cache buffers never overlap (CreateBuffer joins
//    them). Not with accurate GPU fences (FindBuffer waits there), as the 7.9.37 memos.
// Pure: no buffer cache, no page table.
namespace VideoCommon::UniformPageMemo {

/// The policy's modes, in the order of Core::Policy::UniformPageMemo.
enum class Mode : std::uint8_t { Off = 0, On = 1, Verify = 2 };

[[nodiscard]] constexpr const char* ModeName(Mode mode) noexcept {
    return mode == Mode::On ? "on" : mode == Mode::Verify ? "verify" : "off";
}

/// The key of a kept translation: the address space, the generation read before the walk and the page.
struct PageKey {
    std::uint64_t address_space{};
    std::uint64_t generation{};
    std::uint64_t page{}; ///< gpu_addr >> grain bits
    bool operator==(const PageKey&) const = default;
};

[[nodiscard]] constexpr PageKey MakeKey(std::uint64_t address_space, std::uint64_t generation, std::uint64_t gpu_addr,
                                        unsigned grain_bits) noexcept {
    return {.address_space = address_space, .generation = generation, .page = gpu_addr >> grain_bits};
}

[[nodiscard]] constexpr std::uint64_t PageOffset(std::uint64_t gpu_addr, unsigned grain_bits) noexcept {
    return gpu_addr & ((std::uint64_t{1} << grain_bits) - 1);
}

/// Whether the reason for not keeping a buffer allowed the reuse, and which input refused it.
enum class Reuse : std::uint8_t {
    Kept,
    NoRecord,     ///< the slot has no resolved buffer kept (first bind, or the binding had none)
    OtherChannel, ///< the kept buffer was resolved for another channel's binding
    EpochMoved,   ///< a buffer was made or deleted since the resolution
    OtherBuffer,  ///< the binding no longer holds the kept buffer (deleted, disabled, rebound)
    OutOfBounds,  ///< the new device range is not inside the kept buffer
    Count,
};

[[nodiscard]] constexpr const char* Name(Reuse reuse) noexcept {
    switch (reuse) {
    case Reuse::Kept:
        return "kept";
    case Reuse::NoRecord:
        return "no record";
    case Reuse::OtherChannel:
        return "other channel";
    case Reuse::EpochMoved:
        return "epoch moved";
    case Reuse::OtherBuffer:
        return "other buffer";
    case Reuse::OutOfBounds:
        return "out of bounds";
    case Reuse::Count:
        break;
    }
    return "unknown";
}

/// What a slot keeps: its last kept translation and the buffer last resolved for its binding.
struct Slot {
    PageKey key{};
    std::uint64_t device_page{};
    bool translation_valid{};
    const void* channel{};
    std::uint64_t epoch{};
    std::uint32_t buffer_index{};
    bool record_valid{};

    /// The kept translation of `gpu_addr`, or nothing when the key differs.
    [[nodiscard]] std::optional<std::uint64_t> Translate(const PageKey& now, std::uint64_t gpu_addr,
                                                         unsigned grain_bits) const noexcept {
        if (!translation_valid || key != now) {
            return std::nullopt;
        }
        return device_page + PageOffset(gpu_addr, grain_bits);
    }
    /// Keeps a walk's answer when the generation read before it (`key.generation`) was stable and is still `after`.
    /// Returns whether it was kept; a walk overlapped by a change forgets the translation.
    bool Keep(const PageKey& walked, std::uint64_t device_addr, std::uint64_t gpu_addr, unsigned grain_bits,
              std::uint64_t after) noexcept {
        if (!MapGeneration::Stable(walked.generation) || after != walked.generation) {
            translation_valid = false;
            return false;
        }
        key = walked;
        device_page = device_addr - PageOffset(gpu_addr, grain_bits);
        translation_valid = true;
        return true;
    }
    /// After UpdateUniformBuffers resolved the slot's binding to `buffer_index` (epoch read after the lookup).
    void Record(const void* channel_now, std::uint64_t epoch_now, std::uint32_t buffer_index_now) noexcept {
        channel = channel_now;
        epoch = epoch_now;
        buffer_index = buffer_index_now;
        record_valid = true;
    }
    /// Whether the slot's kept buffer serves a new binding. `has_buffer`: the binding being replaced holds a real buffer
    /// (not none, not the null buffer), `held_index` its index; `in_bounds`: the new device range lies inside the kept
    /// buffer (asked by the caller only when the rest holds, through `bounds`).
    template <class InBounds>
    [[nodiscard]] Reuse Decide(const void* channel_now, std::uint64_t epoch_now, bool has_buffer, std::uint32_t held_index,
                               InBounds&& bounds) const {
        if (!record_valid || !has_buffer) {
            return Reuse::NoRecord;
        }
        if (channel != channel_now) {
            return Reuse::OtherChannel;
        }
        if (epoch != epoch_now) {
            return Reuse::EpochMoved;
        }
        if (held_index != buffer_index) {
            return Reuse::OtherBuffer;
        }
        return bounds() ? Reuse::Kept : Reuse::OutOfBounds;
    }
};

/// The counters of the "Uniform page memo" line (relaxed; the binding thread writes them, the report takes them).
struct Counters {
    std::atomic<std::uint64_t> translations_kept{}, translations_walked{}, walks_not_kept{};
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(Reuse::Count)> reuse{};
    std::atomic<std::uint64_t> verify_compared{}, verify_mismatches{};
};
struct Totals {
    std::uint64_t translations_kept{}, translations_walked{}, walks_not_kept{};
    std::array<std::uint64_t, static_cast<std::size_t>(Reuse::Count)> reuse{};
    std::uint64_t verify_compared{}, verify_mismatches{};
};

inline void Add(std::atomic<std::uint64_t>& counter, std::uint64_t value = 1) noexcept {
    counter.fetch_add(value, std::memory_order_relaxed);
}
inline void Note(Counters& c, Reuse reuse) noexcept {
    Add(c.reuse[static_cast<std::size_t>(reuse)]);
}

[[nodiscard]] inline Totals Take(Counters& c) {
    const auto take = [](std::atomic<std::uint64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
    Totals t;
    t.translations_kept = take(c.translations_kept);
    t.translations_walked = take(c.translations_walked);
    t.walks_not_kept = take(c.walks_not_kept);
    for (std::size_t i = 0; i < t.reuse.size(); ++i) {
        t.reuse[i] = take(c.reuse[i]);
    }
    t.verify_compared = take(c.verify_compared);
    t.verify_mismatches = take(c.verify_mismatches);
    return t;
}

/// The line, while the policy is not off. Under verify the kept translations and buffers are what on would have kept.
[[nodiscard]] inline std::string Format(const Totals& t, double seconds, Mode mode) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::fixed << std::setprecision(0);
    const auto rate = [&](std::uint64_t value) { return seconds > 0 ? static_cast<double>(value) / seconds : 0.0; };
    out << "Uniform page memo (draw-path-plan 32.207): uniform_page_memo=" << ModeName(mode)
        << "; translations from the page kept " << rate(t.translations_kept) << "/s, walked " << rate(t.translations_walked)
        << "/s (not kept: a mapping change overlapped " << rate(t.walks_not_kept) << "/s); buffers kept "
        << rate(t.reuse[static_cast<std::size_t>(Reuse::Kept)]) << "/s, left to FindBuffer (";
    for (std::size_t i = 1; i < t.reuse.size(); ++i) {
        out << (i == 1 ? "" : ", ") << Name(static_cast<Reuse>(i)) << ' ' << rate(t.reuse[i]) << "/s";
    }
    out << "); verify compared " << rate(t.verify_compared) << "/s, mismatches (must be 0) " << t.verify_mismatches
        << " in the window";
    return out.str();
}

} // namespace VideoCommon::UniformPageMemo
