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

#include "video_core/gpu_written_pages.h"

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

/// docs/gpu-produced-data-plan.md 15.13 step 3 with 15.25 item 3 and 15.27 (CL-D9): what the bits say of an entry.
struct EntryPages {
    /// A page of the entry has its GPU-written bit: the entry is positive.
    bool written{};
    /// Only when no page is written: the first device page a written binding reaches past its mark. Such an entry is
    /// counted and logged, not consumed. An entry with a written page is not looked at for this (CL-D9).
    std::optional<std::uint64_t> reach_page;
};

/// Classifies [address, + size) page by page; `translate(address)` answers the device address of `address` (nullopt:
/// not mapped). Stops at the first written page.
template <typename Translate>
EntryPages ClassifyEntry(std::uint64_t address, std::uint64_t size, Translate&& translate, const GpuWrittenPages& written,
                         const GpuWrittenPages& reach) {
    EntryPages result;
    const std::uint64_t end = address + size;
    for (std::uint64_t at = address; at < end;) {
        const std::uint64_t page_end = (at & ~(PageSize - 1)) + PageSize;
        const std::uint64_t piece = (std::min)(end, page_end) - at;
        if (const std::optional<std::uint64_t> device = translate(at)) {
            if (written.Any(*device, piece)) {
                return {true, std::nullopt};
            }
            if (!result.reach_page && reach.Any(*device, piece)) {
                result.reach_page = *device & ~(PageSize - 1);
            }
        }
        at += piece;
    }
    return result;
}

/// docs/gpu-produced-data-plan.md 15.25 item 7 (CL-B7): the consumer runs only when the policy asks for it and the
/// renderer has it. A renderer without it makes cut an effective off, said in a warning line, with no cut wait and no
/// registry.
[[nodiscard]] constexpr bool ConsumerOn(bool policy_cut, bool renderer_has_consumer) {
    return policy_cut && renderer_has_consumer;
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
    /// Bytes the download before the composition copied back from the GPU (0: no GPU-modified range was still to
    /// download in the entry; 15.51 (a)).
    std::uint64_t downloaded_bytes{};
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
