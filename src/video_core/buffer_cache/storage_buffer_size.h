// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <atomic>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include "common/common_types.h"

namespace VideoCommon {

/// Size wanted for a storage binding. An NVN descriptor keeps its length word when plausible and otherwise falls back to
/// min(mapped, 8 MiB) (unchanged). A native pointer has no length: the program may touch anything in the allocation, so
/// the answer is the whole mapped size, and the host limit alone narrows it (FitNativeStorageRange, inventory 7.9.2).
inline u64 StorageBufferSize(u64 mapped_size, u64 following_word, bool native_pointer) {
    // Native global addresses are bare pointers. Adjacent constants may be
    // texture handles or dimensions, rather than an NVN descriptor length.
    if (native_pointer) {
        return mapped_size;
    }
    if (following_word != 0 && following_word <= mapped_size && (following_word >> 32) == 0) {
        return following_word;
    }
    return (std::min)(mapped_size, u64{8 * 1024 * 1024});
}

/// Experiment of inventory 7.9.11 (E1-C), to be deleted after its A/B: a ceiling, per side, on what a native storage
/// binding asks for. Zero is "no ceiling", the state without the keys. With a ceiling the binding is cut again as it was
/// before 7.9.2 (the defect that 7.9 fixed): it exists only to measure which side carries the cost.
struct NativeStorageCaps {
    u64 read_bytes{};
    u64 written_bytes{};
    /// Windows of inventory 7.9.19, in bytes behind the pointer; zero is "no window", the whole bound size as in 7.9.2.
    u64 mark_window_bytes{8 * 1024 * 1024};
    u64 sync_window_bytes{8 * 1024 * 1024};
    /// Inventory 7.9.26: a written binding with a resolved write reach marks that reach, not the mark window. False is
    /// the A/B arm of the experiment key below: the proof is ignored and the mark is the window again.
    bool mark_by_extent{true};
};

/// The text of one key, in MiB: decimal digits only, 1 to 4095. Anything else throws, naming the key: an invalid option
/// must not run as "no ceiling".
inline u64 ParseNativeStorageCapMiB(std::string_view name, std::string_view text) {
    u64 value = 0;
    bool valid = !text.empty() && text.size() <= 4;
    for (const char digit : text) {
        valid = valid && digit >= '0' && digit <= '9';
        value = value * 10 + static_cast<u64>(static_cast<unsigned char>(digit) - '0');
    }
    if (!valid || value < 1 || value > 4095) {
        throw std::invalid_argument(std::string{name} + " accepts only an integer from 1 to 4095 (MiB)");
    }
    return value << 20;
}

inline constexpr std::string_view NATIVE_STORAGE_READ_CAP_NAME = "EDEN_NATIVE_SSBO_READ_CAP_MIB";
inline constexpr std::string_view NATIVE_STORAGE_WRITE_CAP_NAME = "EDEN_NATIVE_SSBO_WRITE_CAP_MIB";

/// Inventory 7.9.19. A native binding plays three roles with what used to be one size: what the shader can address,
/// what is marked as written by the GPU, and what is synchronized on every use. Only the first has to be the whole
/// reach of 7.9.2 (the Ocarina video program writes 15.8 MiB behind its pointer); the other two cost per draw and per
/// guest write on everything they cover, which is what took the FE from ~20 to ~11 FPS. So the binding stays wide and
/// the other two cover a window behind the pointer: 8 MiB, what the parent of 7.9 bound. This is a declared mitigation
/// (user, 2026-11-10), on by default: past the window a GPU write stays in the host buffer for later GPU uses but is
/// not delivered to the guest CPU, and CPU data there reaches the shader with up to one frame of delay. The two keys
/// below set each window in MiB (0 = no window, the exact behaviour of 7.9.2) for the A/B; their destination is an L4
/// policy, or removal once the reach a program really uses is known (7.9.18).
inline constexpr std::string_view NATIVE_STORAGE_MARK_WINDOW_NAME = "EDEN_NATIVE_SSBO_MARK_WINDOW_MIB";
inline constexpr std::string_view NATIVE_STORAGE_SYNC_WINDOW_NAME = "EDEN_NATIVE_SSBO_SYNC_WINDOW_MIB";

/// The text of a window key, in MiB: "0" (no window) or what a ceiling key accepts, 1 to 4095.
inline u64 ParseNativeStorageWindowMiB(std::string_view name, std::string_view text) {
    return text == "0" ? u64{0} : ParseNativeStorageCapMiB(name, text);
}

/// Experiment key of inventory 7.9.26, to be deleted after its A/B: "0" ignores the proven write extent (the mark is
/// the window again), "1" is the state without the key. Not an L4 policy: marking the proven reach is the exact
/// behaviour, not a lasting choice.
inline constexpr std::string_view NATIVE_STORAGE_MARK_EXTENT_NAME = "EDEN_NATIVE_SSBO_MARK_EXTENT";

/// The text of the key above: "0" or "1". Anything else throws, naming the key.
inline bool ParseNativeStorageSwitch(std::string_view name, std::string_view text) {
    if (text != "0" && text != "1") {
        throw std::invalid_argument(std::string{name} + " accepts only 0 or 1");
    }
    return text == "1";
}

/// The keys as the environment gives them; null is "not defined" (no ceiling; the default window; mark by extent).
inline NativeStorageCaps ReadNativeStorageCaps(const char* read_text, const char* written_text,
                                               const char* mark_window_text = nullptr,
                                               const char* sync_window_text = nullptr,
                                               const char* mark_extent_text = nullptr) {
    NativeStorageCaps caps;
    if (read_text != nullptr) {
        caps.read_bytes = ParseNativeStorageCapMiB(NATIVE_STORAGE_READ_CAP_NAME, read_text);
    }
    if (written_text != nullptr) {
        caps.written_bytes = ParseNativeStorageCapMiB(NATIVE_STORAGE_WRITE_CAP_NAME, written_text);
    }
    if (mark_window_text != nullptr) {
        caps.mark_window_bytes = ParseNativeStorageWindowMiB(NATIVE_STORAGE_MARK_WINDOW_NAME, mark_window_text);
    }
    if (sync_window_text != nullptr) {
        caps.sync_window_bytes = ParseNativeStorageWindowMiB(NATIVE_STORAGE_SYNC_WINDOW_NAME, sync_window_text);
    }
    if (mark_extent_text != nullptr) {
        caps.mark_by_extent = ParseNativeStorageSwitch(NATIVE_STORAGE_MARK_EXTENT_NAME, mark_extent_text);
    }
    return caps;
}

/// Size, from the start of a native binding, of its window: the alignment prefix plus `window` bytes behind the
/// pointer, never more than what is bound. A window of zero is the whole bound size.
[[nodiscard]] constexpr u64 NativeStorageWindow(u64 binding_size, u64 prefix, u64 window) {
    if (window == 0) {
        return binding_size;
    }
    return (std::min)(binding_size, prefix + window);
}

/// Inventory 7.9.26: what the dispatch in course knows about how far a native storage binding is written, in bytes
/// from the pointer. Resolved per dispatch from the program's proven write extent and the dispatch's block and grid;
/// never kept between dispatches.
struct NativeWriteReach {
    enum class State : u8 {
        NotApplicable, ///< Not a written binding of a native compute dispatch
        Unproven,      ///< The program has no proven write extent for the descriptor
        Unresolved,    ///< It has, and this dispatch cannot resolve it (indirect grid, zero dimension, overflow)
        Resolved,      ///< `bytes` bounds every store of the dispatch
    };
    State state{State::NotApplicable};
    u64 bytes{};
};

/// What a written native binding marks as written by the GPU, from the start of the binding.
struct NativeStorageMark {
    u64 size{};
    bool by_extent{}; ///< The size is the resolved write reach, not the window
};

/// With a resolved reach: the alignment prefix plus the reach, never more than what is bound (the shader's offset
/// counts from the aligned pointer, so a store ends at most at prefix + reach). Otherwise, or with the experiment key
/// at 0, the mark window of 7.9.19. Nothing is summed before it is known to fit.
[[nodiscard]] constexpr NativeStorageMark PlanNativeStorageMark(u64 binding_size, u64 prefix, const NativeStorageCaps& caps,
                                                                const NativeWriteReach& reach) {
    if (caps.mark_by_extent && reach.state == NativeWriteReach::State::Resolved) {
        const u64 room = binding_size > prefix ? binding_size - prefix : 0;
        return {.size = reach.bytes < room ? prefix + reach.bytes : binding_size, .by_extent = true};
    }
    return {.size = NativeStorageWindow(binding_size, prefix, caps.mark_window_bytes), .by_extent = false};
}

/// The part of a buffer that already had its once-per-frame synchronization: the bytes native bindings bind past
/// their window. Claim says whether [from, to) still has to be synchronized in frame `now`, and records that it was.
/// It answers "no" only for bytes inside a range synchronized whole in this frame, so nothing is ever skipped: two
/// ranges that overlap or touch become their union, and a disjoint one replaces the record (the old range may then be
/// synchronized again in the same frame, which costs a clean walk and loses nothing).
struct FarSyncRecord {
    u64 tick{~u64{0}};
    u64 begin{};
    u64 end{};

    [[nodiscard]] constexpr bool Claim(u64 now, u64 from, u64 to) {
        if (from >= to) {
            return false;
        }
        if (tick == now && from >= begin && to <= end) {
            return false;
        }
        const bool joins = tick == now && from <= end && to >= begin;
        begin = joins ? (std::min)(begin, from) : from;
        end = joins ? (std::max)(end, to) : to;
        tick = now;
        return true;
    }
};

/// What one use of a storage binding does with its windows (inventory 7.9.19, 7.9.25). `size`, `mark_size` and
/// `sync_size` are the fields of the Binding (zero window = the whole size) and `offset` is the binding's offset in its buffer.
/// All ranges start at the binding's own start. Pure, so the decision that the two BindHost*StorageBuffers share is
/// tested without the cache; the Claim on `far_sync` is the only state it changes.
struct NativeStorageUse {
    u32 mark{};           ///< Bytes a written binding marks as written by the GPU
    u32 used{};           ///< Bytes MarkUsage records: the whole binding, whatever the windows
    u32 sync_now{};       ///< Bytes synchronized on this use
    u32 sync_rest_size{}; ///< Bytes from `sync_now` also synchronized, as their first use in the frame; 0 = none
};

[[nodiscard]] constexpr NativeStorageUse PlanNativeStorageUse(u32 size, u32 mark_size, u32 sync_size, u64 offset,
                                                              u64 frame_tick, FarSyncRecord& far_sync) {
    NativeStorageUse use;
    use.mark = mark_size != 0 ? (std::min)(mark_size, size) : size;
    use.used = size;
    use.sync_now = sync_size != 0 ? (std::min)(sync_size, size) : size;
    if (use.sync_now != size && far_sync.Claim(frame_tick, offset + use.sync_now, offset + size)) {
        use.sync_rest_size = size - use.sync_now;
    }
    return use;
}

/// What a native binding asks for under the ceiling of its side.
inline u64 CapNativeStorageSize(u64 wanted, const NativeStorageCaps& caps, bool is_written) {
    const u64 cap = is_written ? caps.written_bytes : caps.read_bytes;
    return cap != 0 ? (std::min)(wanted, cap) : wanted;
}

/// The descriptor and the cache allocation must both fit u32. Cache creation rounds BOTH ends to cache pages;
/// reserve the worst prefix and suffix before fitting the native descriptor (inventory 7.9.5 C1).
/// A page of one is useful when only the descriptor representation is being queried.
inline u64 EffectiveStorageRangeLimit(u64 max_storage_buffer_range, u64 cache_page = 1) {
    const u64 padding = 2 * (cache_page - 1);
    const u64 cache_limit = u64{(std::numeric_limits<u32>::max)()} - padding;
    return (std::min)(max_storage_buffer_range, cache_limit);
}

struct NativeStorageRange {
    u64 size{};         ///< Bytes from the pointer that stay inside the bound range
    u64 binding_size{}; ///< Final descriptor size: prefix + size, and on a read the end rounded up to the page
    bool clipped{};     ///< The host cannot represent the contiguous reach the program may use
};

/// Fits a native storage binding into the host limit. Everything is u64; nothing is summed in u32 before comparing.
/// `size` is the device-contiguous size from the pointer, `reach_exceeds_request` says the walk that produced it was cut at
/// the request (more was mapped). `gpu_prefix` is pointer - aligned pointer (what a written binding adds), `device_prefix`
/// the same in device addresses (what a read binding adds, as the end is rounded to `page` from `device_addr`).
/// A range that does not fit is reduced so the FINAL size fits, and flagged: the caller must not claim an exact binding.
inline NativeStorageRange FitNativeStorageRange(u64 size, bool reach_exceeds_request, u64 gpu_prefix, u64 device_prefix,
                                                u64 device_addr, u64 page, bool is_written, u64 limit) {
    NativeStorageRange range{.size = size, .clipped = reach_exceeds_request};
    const auto align_up = [page](u64 value) { return (value + page - 1) / page * page; };
    const auto final_size = [&](u64 bytes) -> u64 {
        if (bytes == 0) return 0;
        return is_written ? gpu_prefix + bytes : device_prefix + align_up(device_addr + bytes) - device_addr;
    };
    if (final_size(range.size) > limit) {
        range.clipped = true;
        const u64 prefix = is_written ? gpu_prefix : device_prefix;
        if (limit <= prefix) {
            range.size = 0;
        } else if (is_written) {
            range.size = limit - prefix;
        } else {
            // Largest size whose rounded end still fits: dev + size <= AlignDown(limit - prefix + dev, page).
            const u64 top = (limit - prefix + device_addr) / page * page;
            range.size = top > device_addr ? top - device_addr : 0;
        }
        range.size = (std::min)(range.size, size);
    }
    range.binding_size = final_size(range.size);
    return range;
}

/// Total of native storage bindings the host could not represent (the log below is limited by it, with fixed memory).
inline std::atomic<u64> native_storage_range_clipped{};

/// The first 16 clips and then one in 4096 are logged (with the running total).
inline bool ShouldLogNativeStorageClip(u64 total) {
    return total <= 16 || total % 4096 == 0;
}

/// Inventory 7.9.26: written storage descriptors of native programs translated in this process, with and without a
/// proven write extent. Translation runs on worker threads too, hence atomic.
inline std::atomic<u64> native_storage_extent_proven{};
inline std::atomic<u64> native_storage_extent_unproven{};

/// The first 512 unproven descriptors and then one in 1024 are logged: the budget has to last until the hot programs
/// of a game are translated, and the totals in each line say how many were not shown.
[[nodiscard]] constexpr bool ShouldLogNativeStorageUnproven(u64 total) {
    return total <= 512 || total % 1024 == 0;
}

/// Counts the written descriptors of one native program and calls `log(descriptor, unproven_total, proven_total)` for
/// each one without a proven write extent that the limiter lets through. A template so this header does not depend on
/// the shader recompiler; the descriptors are Shader::StorageBufferDescriptor.
template <typename Descriptors, typename Log>
void NoteNativeStorageWriteProofs(const Descriptors& descriptors, Log&& log) {
    for (const auto& descriptor : descriptors) {
        if (!descriptor.is_written) {
            continue;
        }
        if (descriptor.write_extent.bounded) {
            native_storage_extent_proven.fetch_add(1, std::memory_order_relaxed);
            continue;
        }
        const u64 total = native_storage_extent_unproven.fetch_add(1, std::memory_order_relaxed) + 1;
        if (ShouldLogNativeStorageUnproven(total)) {
            log(descriptor, total, native_storage_extent_proven.load(std::memory_order_relaxed));
        }
    }
}

} // namespace VideoCommon
