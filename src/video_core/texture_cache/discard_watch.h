// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <utility>
#include <vector>

#include "common/common_types.h"
#include "common/logging.h"
#include "video_core/texture_cache/discarded_ranges.h"

// The alarms of the discard of contained images (docs/gpu-contract-inventory.md 7.10.18, step 2; a declared
// mitigation, AGENTS.md 4.1). They are not statistics: the counters here always count and the error lines are always
// written, whatever EDEN_BACK_THREAD_STATS says. The record itself is texture_cache/discarded_ranges.h.
namespace VideoCommon::DiscardWatch {

/// The readers of commands outside the texture cache (observation 2). They read the guest memory directly, or through
/// the buffer cache, and never asked the texture cache for anything; a download that the discard took away could
/// still have put other bytes there before they read.
enum class Reader : u32 {
    CommandList,           ///< DmaPusher::Step: a command list about to be processed (its words read now or kept)
    SubmittedWords,        ///< nvhost_gpu SubmitGPFIFOImpl: the words of a list captured at the submission
    DrawIndirectArguments, ///< BufferCache::UpdateDrawIndirect: the argument buffer of an indirect draw
    DrawIndirectCount,     ///< ... and its count buffer
    DispatchIndirect,      ///< The rasterizer's DispatchCompute: the arguments of an indirect dispatch
    Count,
};
[[nodiscard]] constexpr const char* Name(Reader reader) {
    switch (reader) {
    case Reader::CommandList:
        return "command list";
    case Reader::SubmittedWords:
        return "command list captured at submission";
    case Reader::DrawIndirectArguments:
        return "indirect draw arguments";
    case Reader::DrawIndirectCount:
        return "indirect draw count";
    case Reader::DispatchIndirect:
        return "indirect dispatch arguments";
    case Reader::Count:
        break;
    }
    return "unknown";
}

/// Totals since the process started. Written by whoever observes (the texture cache's thread, and for the readers
/// outside it their own threads); read by the report of the back thread statistics when those are on.
struct Counters {
    /// Discards refused because the record of ranges was full: the image was kept, as with contained_images=keep.
    std::atomic<u64> refused_full{};
    /// Observation 1, TextureCache::DownloadMemory: reads through the cache that touch a discarded range and may
    /// hold a byte the discarded image had and the new target's clear did not write (an alarm), and those that do not.
    std::atomic<u64> cover_alarms{};
    std::atomic<u64> harmless_reads{};
    /// Observation 2: reads of a command, by reader, that touch a discarded range. Each is an alarm.
    std::array<std::atomic<u64>, static_cast<size_t>(Reader::Count)> reader_alarms{};
};
inline Counters counters;

/// Whether the n-th occurrence (from 1) of an error is written: the first eight, then each power of two. The line
/// carries n, so the log tells how many there were without the statistics.
[[nodiscard]] constexpr bool ShouldLog(u64 n) {
    return n <= 8 || (n & (n - 1)) == 0;
}

/// The discarded ranges as the readers outside the texture cache see them: guest (device) addresses, sorted, apart
/// from each other; the query is DiscardedRanges::TouchesSorted.
using Ranges = std::vector<std::pair<u64, u64>>;

/// The copy in effect; null when nothing is recorded. The texture cache replaces it, under its lock, whenever its
/// record changes; a reader loads it and holds its own reference until it is done, so a copy replaced meanwhile, or a
/// cache destroyed, takes nothing from under it. A reader loads this and nothing else: no cache and no scheduler.
inline std::atomic<std::shared_ptr<const Ranges>> published;

/// Called by the texture cache, under its lock, after its record changed.
inline void Publish(const DiscardedRanges::Set& set) {
    published.store(set.Empty() ? nullptr : std::make_shared<const Ranges>(set.Ranges()),
                    std::memory_order_release);
}

/// Called when the texture cache goes away: its record went with it.
inline void Unpublish() {
    published.store(nullptr, std::memory_order_release);
}

/// Counts and writes the alarm of a reader whose read touched a discarded range.
inline void Alarm(Reader reader, u64 device_address, u64 size) {
    const u64 n =
        counters.reader_alarms[static_cast<size_t>(reader)].fetch_add(1, std::memory_order_relaxed) + 1;
    if (ShouldLog(n)) {
        LOG_ERROR(HW_GPU,
                  "[ContainedImages] alarm {} ({}): a command was read from guest memory {:#x}..{:#x}, inside a "
                  "range where an image was discarded without being written back. "
                  "EDEN_POLICY=contained_images=keep is the exact behaviour",
                  n, Name(reader), device_address, device_address + size);
    }
}

/// Observation 2 for a reader that has the guest (device) address of what it reads. With nothing recorded: one
/// atomic load and a branch.
inline void ObserveDeviceRead(u64 device_address, u64 size, Reader reader) {
    const std::shared_ptr<const Ranges> ranges = published.load(std::memory_order_acquire);
    if (!ranges) {
        return;
    }
    if (DiscardedRanges::TouchesSorted(*ranges, device_address, device_address + size)) {
        Alarm(reader, device_address, size);
    }
}

/// Observation 2 for a reader that has a GPU virtual address: translated through the address space's own page
/// table (`memory.GpuToCpuAddress`), 4 KiB at a time, which is how the reader's unsafe read finds the bytes too.
/// One alarm per read at most. With nothing recorded: one atomic load and a branch, and no translation.
template <class Memory>
void ObserveGpuRead(const Memory& memory, u64 gpu_address, u64 size, Reader reader) {
    const std::shared_ptr<const Ranges> ranges = published.load(std::memory_order_acquire);
    if (!ranges) {
        return;
    }
    const u64 end = gpu_address + size;
    for (u64 address = gpu_address; address < end;) {
        const u64 next = (std::min)(end, (address | 0xFFF) + 1);
        if (const auto device_address = memory.GpuToCpuAddress(address)) {
            const u64 device = static_cast<u64>(*device_address);
            if (DiscardedRanges::TouchesSorted(*ranges, device, device + (next - address))) {
                Alarm(reader, device, next - address);
                return;
            }
        }
        address = next;
    }
}

} // namespace VideoCommon::DiscardWatch
