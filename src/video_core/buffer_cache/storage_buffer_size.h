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

/// The two keys as the environment gives them; null is "not defined".
inline NativeStorageCaps ReadNativeStorageCaps(const char* read_text, const char* written_text) {
    NativeStorageCaps caps;
    if (read_text != nullptr) {
        caps.read_bytes = ParseNativeStorageCapMiB(NATIVE_STORAGE_READ_CAP_NAME, read_text);
    }
    if (written_text != nullptr) {
        caps.written_bytes = ParseNativeStorageCapMiB(NATIVE_STORAGE_WRITE_CAP_NAME, written_text);
    }
    return caps;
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

} // namespace VideoCommon
