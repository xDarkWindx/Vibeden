// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// docs/gpu-produced-data-plan.md 15.13 step 5(c) with 15.15 step 3: the words a command list entry in a page the GPU
// wrote is executed with. The version decided in 15.12: the copy taken at submission, with the bytes the GPU wrote
// (by work before the last host-level wait, which the front waited for) taken from memory after the flush. Where the
// GPU wrote is the provenance the back keeps (`gpu_written_words`, 15.15): sticky for the session, never erased by a
// download or a CPU write. An entry without a copy from its submission (resumed after an acquire, deferred) is read
// whole from memory after the flush (15.13 step 6(ii)).
//
// The entry is split by page and each piece translated on its own: the pages of one GPU range need not be contiguous
// in the device space. A page with no translation has no device bytes; its piece keeps the copy (or zero without one).
// Pure: the caller gives the translation, the provenance and the memory reader.

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>

#include <boost/container/small_vector.hpp>

namespace VideoCommon::GpuWrittenList {

/// One piece of an entry inside one page: where it starts in the entry, its device address (nullopt: not mapped), its
/// size in bytes.
struct Chunk {
    std::uint64_t offset{};
    std::optional<std::uint64_t> device;
    std::uint64_t size{};
};

using Chunks = boost::container::small_vector<Chunk, 4>;

inline constexpr std::uint64_t PageSize = 0x1000;

/// Splits [address, address + size) at the page borders and translates each piece with `translate(page_address)`,
/// which answers the device address of the start of that page (or nullopt).
template <typename Translate>
Chunks SplitByPage(std::uint64_t address, std::uint64_t size, Translate&& translate) {
    Chunks chunks;
    std::uint64_t offset = 0;
    while (offset < size) {
        const std::uint64_t at = address + offset;
        const std::uint64_t page = at & ~(PageSize - 1);
        const std::uint64_t piece = (std::min)(size - offset, page + PageSize - at);
        const std::optional<std::uint64_t> base = translate(page);
        chunks.push_back(Chunk{offset, base ? std::optional<std::uint64_t>{*base + (at - page)} : std::nullopt, piece});
        offset += piece;
    }
    return chunks;
}

struct Composed {
    /// Bytes taken from memory because the provenance says the GPU wrote them (with a copy from the submission).
    std::uint64_t gpu_bytes{};
    /// Bytes taken from memory because there was no copy from the submission (resumed or deferred entry).
    std::uint64_t memory_bytes{};
};

/// What reading a positive entry did (the buffer cache's ReadGpuWrittenList), for the counters and the log.
struct EntryRead {
    Composed composed;
    /// Pages that became list pages with this entry.
    std::uint32_t new_list_pages{};
    /// New list pages with bytes past a storage window (15.13 step 6(i)); the first of them.
    std::uint32_t past_window_pages{};
    std::uint64_t first_past_window_page{};
};

/// Fills `out` with the entry's bytes. `submitted`: the copy from the submission, the same size as `out`, or empty when
/// there is none. `for_each_gpu_written(device, size, func)` calls `func(start, end)` for every provenance range that
/// cuts [device, device + size), clipped or not (this clips). `read(device, destination, size)` reads memory after the
/// flush.
template <typename ForEachGpuWritten, typename Read>
Composed Compose(std::span<std::uint8_t> out, std::span<const std::uint8_t> submitted, std::span<const Chunk> chunks,
                 ForEachGpuWritten&& for_each_gpu_written, Read&& read) {
    Composed result;
    if (submitted.empty()) {
        // No copy: memory after the flush, the whole entry.
        std::memset(out.data(), 0, out.size());
        for (const Chunk& chunk : chunks) {
            if (chunk.device) {
                read(*chunk.device, out.data() + chunk.offset, chunk.size);
                result.memory_bytes += chunk.size;
            }
        }
        return result;
    }
    std::memcpy(out.data(), submitted.data(), out.size());
    for (const Chunk& chunk : chunks) {
        if (!chunk.device) {
            continue;
        }
        const std::uint64_t begin = *chunk.device;
        const std::uint64_t end = begin + chunk.size;
        for_each_gpu_written(begin, chunk.size, [&](std::uint64_t start, std::uint64_t stop) {
            const std::uint64_t from = (std::max)(start, begin);
            const std::uint64_t to = (std::min)(stop, end);
            if (from >= to) {
                return;
            }
            read(from, out.data() + chunk.offset + (from - begin), to - from);
            result.gpu_bytes += to - from;
        });
    }
    return result;
}

} // namespace VideoCommon::GpuWrittenList
