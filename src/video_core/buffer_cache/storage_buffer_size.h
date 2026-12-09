// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include "common/common_types.h"
#include "video_core/health.h"

namespace VideoCommon {

/// The size an NVN descriptor without a plausible length word is bound with: the mapped size up to this ceiling.
inline constexpr u64 NVN_STORAGE_FALLBACK_CEILING = u64{8 * 1024 * 1024};

/// Size wanted for a storage binding. An NVN descriptor keeps its length word when plausible and otherwise falls back to
/// min(mapped, 8 MiB) (unchanged). A native pointer has no length: the program may touch anything in the allocation, so
/// the answer is the whole mapped size, and the host limit alone narrows it (FitNativeStorageRange, inventory 7.9.2).
/// R5 (docs/architecture-plan.md 12.6.6, S16.16 M-5): `on_fallback(mapped_size)` is called only in the NVN fallback
/// branch, so its health sign costs nothing on the descriptors that have their length word.
template <typename OnFallback>
inline u64 StorageBufferSize(u64 mapped_size, u64 following_word, bool native_pointer, OnFallback&& on_fallback) {
    // Native global addresses are bare pointers. Adjacent constants may be
    // texture handles or dimensions, rather than an NVN descriptor length.
    if (native_pointer) {
        return mapped_size;
    }
    if (following_word != 0 && following_word <= mapped_size && (following_word >> 32) == 0) {
        return following_word;
    }
    on_fallback(mapped_size);
    return (std::min)(mapped_size, NVN_STORAGE_FALLBACK_CEILING);
}

/// The form without a fallback note (native pointers, tests).
inline u64 StorageBufferSize(u64 mapped_size, u64 following_word, bool native_pointer) {
    return StorageBufferSize(mapped_size, following_word, native_pointer, [](u64) {});
}

/// R5: the health sign of the NVN fallback. Every fallback is a descriptor without a size word; past the ceiling the
/// binding is also cut, the sign that weighs.
inline void NoteNvnStorageFallback(u64 mapped_size) {
    NoteHealth(HealthSign::NvnNoSizeWord);
    if (mapped_size > NVN_STORAGE_FALLBACK_CEILING) {
        NoteHealth(HealthSign::NvnClippedAtCeiling);
    }
}

/// The windows of a native storage binding (inventory 7.9.19), read once from the environment.
struct NativeStorageCaps {
    /// Windows of inventory 7.9.19, in bytes behind the pointer; zero is "no window", the whole bound size as in 7.9.2.
    u64 mark_window_bytes{8 * 1024 * 1024};
    u64 sync_window_bytes{8 * 1024 * 1024};
};

/// The text of one key, in MiB: decimal digits only, 1 to 4095. Anything else throws, naming the key: an invalid option
/// must not run as a default.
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

/// The text of a window key, in MiB: "0" (no window) or what `ParseNativeStorageCapMiB` accepts, 1 to 4095.
inline u64 ParseNativeStorageWindowMiB(std::string_view name, std::string_view text) {
    return text == "0" ? u64{0} : ParseNativeStorageCapMiB(name, text);
}

/// The keys as the environment gives them; null is "not defined" (the default window).
inline NativeStorageCaps ReadNativeStorageCaps(const char* mark_window_text = nullptr,
                                               const char* sync_window_text = nullptr) {
    NativeStorageCaps caps;
    if (mark_window_text != nullptr) {
        caps.mark_window_bytes = ParseNativeStorageWindowMiB(NATIVE_STORAGE_MARK_WINDOW_NAME, mark_window_text);
    }
    if (sync_window_text != nullptr) {
        caps.sync_window_bytes = ParseNativeStorageWindowMiB(NATIVE_STORAGE_SYNC_WINDOW_NAME, sync_window_text);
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
/// counts from the aligned pointer, so a store ends at most at prefix + reach). Otherwise the mark window of 7.9.19.
/// Nothing is summed before it is known to fit.
[[nodiscard]] constexpr NativeStorageMark PlanNativeStorageMark(u64 binding_size, u64 prefix, const NativeStorageCaps& caps,
                                                                const NativeWriteReach& reach) {
    if (reach.state == NativeWriteReach::State::Resolved) {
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
/// tested without the cache; the Claim on `far_sync` is the only state it changes. `written`: a written binding
/// synchronizes at least its mark on every use (docs/gpu-produced-data-plan.md 15.25 item 2, CL-B6): every byte the
/// cache will download as written by the GPU holds the CPU's latest bytes on the host first, so a download never puts
/// older bytes than the CPU's in guest memory. With the mark window key at 0 the mark is the whole binding, and so is
/// the synchronization.
struct NativeStorageUse {
    u32 mark{};           ///< Bytes a written binding marks as written by the GPU
    u32 used{};           ///< Bytes MarkUsage records: the whole binding, whatever the windows
    u32 sync_now{};       ///< Bytes synchronized on this use
    u32 sync_rest_size{}; ///< Bytes from `sync_now` also synchronized, as their first use in the frame; 0 = none
    u32 sync_for_mark{};  ///< Bytes `sync_now` holds past the synchronization window because the binding marks them
};

[[nodiscard]] constexpr NativeStorageUse PlanNativeStorageUse(u32 size, u32 mark_size, u32 sync_size, u64 offset,
                                                              u64 frame_tick, FarSyncRecord& far_sync, bool written) {
    NativeStorageUse use;
    use.mark = mark_size != 0 ? (std::min)(mark_size, size) : size;
    use.used = size;
    use.sync_now = sync_size != 0 ? (std::min)(sync_size, size) : size;
    if (written && use.mark > use.sync_now) {
        use.sync_for_mark = use.mark - use.sync_now;
        use.sync_now = use.mark;
    }
    if (use.sync_now != size && far_sync.Claim(frame_tick, offset + use.sync_now, offset + size)) {
        use.sync_rest_size = size - use.sync_now;
    }
    return use;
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

/// Smell-D2 (docs/history/code-smells-2026-11-12.md 6): why a native storage binding became the null binding. The
/// shader then reads zeros and its writes go nowhere, so each one is counted and logged with a limit.
enum class NativeStorageNull : u8 {
    Unmapped,        ///< the (aligned) pointer has no device address
    NoContiguousRun, ///< nothing device-contiguous from the pointer (or nothing mapped there)
    EmptyRange,      ///< the range left after the host limit and the alignment is empty
    // Inventory 7.9.42: a buffer pointer read from a table the constant buffer points to (table_entry.h).
    TableHolderNull,    ///< the constant buffer word that points to the table is null
    TableEntryUnmapped, ///< the table entry (holder + indirect offset) is not mapped
    TableEntryNull,     ///< the table entry is a null pointer
    // Inventory 7.9.59: the constant buffer word of the slot is not mapped (table_entry.h, ResolveSlotWord). Last, so
    // the reasons before it keep their place in the report line and in its parsers.
    SlotUnmapped, ///< the constant buffer word of the storage slot is not mapped
    Count,
};

[[nodiscard]] constexpr std::string_view Name(NativeStorageNull reason) {
    switch (reason) {
    case NativeStorageNull::Unmapped:
        return "unmapped";
    case NativeStorageNull::NoContiguousRun:
        return "no contiguous run";
    case NativeStorageNull::EmptyRange:
        return "empty range";
    case NativeStorageNull::TableHolderNull:
        return "table holder null";
    case NativeStorageNull::TableEntryUnmapped:
        return "table entry unmapped";
    case NativeStorageNull::TableEntryNull:
        return "table entry null";
    case NativeStorageNull::SlotUnmapped:
        return "slot unmapped";
    case NativeStorageNull::Count:
        break;
    }
    return "unknown";
}

/// R5: the health sign of each reason (in the [Health] block of the session, besides the process totals below).
[[nodiscard]] constexpr HealthSign HealthSignOf(NativeStorageNull reason) {
    switch (reason) {
    case NativeStorageNull::Unmapped:
        return HealthSign::NativeNullUnmapped;
    case NativeStorageNull::NoContiguousRun:
        return HealthSign::NativeNullNoContiguousRun;
    case NativeStorageNull::EmptyRange:
        return HealthSign::NativeNullEmptyRange;
    case NativeStorageNull::TableHolderNull:
        return HealthSign::NativeNullTableHolderNull;
    case NativeStorageNull::TableEntryUnmapped:
        return HealthSign::NativeNullTableEntryUnmapped;
    case NativeStorageNull::TableEntryNull:
        return HealthSign::NativeNullTableEntryNull;
    case NativeStorageNull::SlotUnmapped:
        return HealthSign::NativeNullSlotUnmapped;
    case NativeStorageNull::Count:
        break;
    }
    // Count is not a reason; the null binding is still counted, under the last reason, rather than not at all.
    return HealthSign::NativeNullSlotUnmapped;
}

/// Process totals of null native bindings, by reason (shown with the clips in the "Native storage bindings" line).
inline std::array<std::atomic<u64>, static_cast<size_t>(NativeStorageNull::Count)> native_storage_null{};

/// Counts one null native binding in `totals` and returns the running total for its reason and whether to log it: the
/// first 16 of each reason, then every power of two (the line carries the total).
struct NullNote {
    u64 total;
    bool log;
};
[[nodiscard]] inline NullNote NoteNativeStorageNull(
    std::array<std::atomic<u64>, static_cast<size_t>(NativeStorageNull::Count)>& totals, NativeStorageNull reason) {
    const u64 total = ++totals[static_cast<size_t>(reason)];
    return {total, total <= 16 || (total & (total - 1)) == 0};
}

/// Inventory 7.9.26: written storage descriptors of native programs translated in this process, with and without a
/// proven write extent. Translation runs on worker threads too, hence atomic.
inline std::atomic<u64> native_storage_extent_proven{};
inline std::atomic<u64> native_storage_extent_unproven{};

/// The first 8 unproven descriptors and then every power of two are logged: one line per program filled the default
/// log while shaders load (383 lines in a Bananza session), and the totals in each line say how many were not shown.
[[nodiscard]] constexpr bool ShouldLogNativeStorageUnproven(u64 total) {
    return total <= 8 || (total & (total - 1)) == 0;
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
