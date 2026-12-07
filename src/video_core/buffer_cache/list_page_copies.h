// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// docs/draw-path-plan.md 32.40 part 2 and 32.42 (LW-2, step a): the copies of 4 KiB of the command list pages the GPU
// writes, recorded by the producer (a compute dispatch or a DMA copy) right after it writes, so the front waits for the
// tick of that copy instead of for runtime.Finish(). Pure: no buffer cache, no Vulkan; the staging reference is the
// caller's type. The table says only whether a page's copy is still the page's content; it never reads bytes.
//
// Threads: E only, under the buffer cache mutex (the cache holds the instance). The front reads the copy's bytes with
// E drained, after the wait of the copy's tick (32.42 LW2-B2, exit a); nothing here is atomic.

#include <algorithm>
#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

namespace VideoCommon::ListPageCopies {

inline constexpr std::uint64_t PageSize = 4096;
inline constexpr std::size_t WordsPerPage = PageSize / 4;
using WordSet = std::bitset<WordsPerPage>;

/// Every path that changes the content of a buffer over a list page (32.42 LW2-B1). ProducerCopy is the only one a copy
/// of the producer can follow. CPU writes clear coverage by word, and other writes stale the page.
enum class MutationKind : std::uint8_t { ProducerCopy, Draw, Inline, Clear, Upload, Cpu, Delete };
inline constexpr std::size_t NumMutationKinds = 7;

/// Who reads the bytes of a page through its copy (docs/critical-path-study.md 10.144, HT1). A page may have both: the
/// copy, its staging and the mutation count belong to the page, so a mutation is one for every reader. The list reader is
/// the front's snapshot of the command list pages; the handle table reader is the draw that reads a table of texture
/// handles the GPU wrote (nobody consumes it yet, HT3).
enum class Reader : std::uint8_t { List, HandleTable };
inline constexpr std::size_t NumReaders = 2;

/// Why a page did not serve its bytes from a copy (the fallback counters of LW2-D1 and LW2-D5). FallbackUnregistered:
/// the page was never registered for that reader (only a reader other than List can get it, see CanUseCopy).
enum class Verdict : std::uint8_t { Hit, FallbackNew, FallbackIncomplete, FallbackStale, FallbackUnregistered };

/// The tick of a copy may be waited by the front only when its chunk was already closed and queued (32.40 item 2): a
/// tick the semaphore has not reached as "current" is still an open chunk nobody has flushed.
[[nodiscard]] constexpr bool TickSubmitted(std::uint64_t tick, std::uint64_t current_tick) noexcept {
    return tick < current_tick;
}

// AUD-D2 (docs/draw-path-plan.md 32.52, 32.53): the front keeps a pointer into a copy's staging
// (`list_copy_served`, BufferCache::ServeListPagesFromCopies) while it builds the snapshot. That is valid only because a
// copy retired meanwhile (a DeleteBuffer: Retire) only moves its staging to the retired list; the staging is freed by
// CollectRetireable (BufferCache::FreeListPageCopies, at the frame tick), never here. A retirement that freed at once
// would leave the front reading memory given back to the pool.
template <class Staging>
class Table {
public:
    struct Entry {
        std::uint64_t writes{};          ///< mutations that can invalidate the whole copy
        std::uint64_t producer_writes{}; ///< `writes` as of the last ProducerCopy mutation
        std::uint64_t copy_writes{};     ///< `writes` the copy stands for (the copy was recorded after that mutation)
        std::uint64_t copy_tick{};
        WordSet covered{};               ///< the words of the page the copy holds
        WordSet cpu_cleared_since_producer{};
        bool has_copy{};
        bool cpu_touched_copy{};
        bool complete{};
        bool stale{};
        /// The page is in the pending list (critical-path-study 10.156): membership at constant cost, so a write over many
        /// registered pages does not search the list once per page.
        bool queued{};
        MutationKind stale_kind{MutationKind::Draw};
        std::uint8_t readers{}; ///< the Reader kinds registered on the page, one bit each
        Staging staging{};

        [[nodiscard]] bool HasReader(Reader reader) const noexcept {
            return (readers & (1U << static_cast<unsigned>(reader))) != 0;
        }
    };

    /// What Register did: the pages it newly registered, and those it refused for the limit.
    struct Registered {
        std::uint64_t added{};
        std::uint64_t refused{};
    };

    /// Registers [address, address + size) as pages `reader` reads through copies: the pages get an entry (the mutations
    /// the caller notes for that reader reach it from now on) and `on_new(page)` is told each page newly registered. At
    /// most `limit` pages are registered for the reader: past it the page is refused and counted, never registered.
    template <class OnNew>
    Registered Register(std::uint64_t address, std::uint64_t size, Reader reader, std::uint64_t limit, OnNew&& on_new) {
        Registered result;
        if (size == 0) {
            return result;
        }
        const std::uint64_t first = address / PageSize;
        const std::uint64_t last = (address + size - 1) / PageSize;
        for (std::uint64_t page = first; page <= last; ++page) {
            const auto it = entries.find(page);
            if (it != entries.end() && it->second.HasReader(reader)) {
                continue;
            }
            if (registered[static_cast<std::size_t>(reader)] >= limit) {
                ++result.refused;
                continue;
            }
            Mark(entries[page], reader);
            ++result.added;
            on_new(page);
        }
        return result;
    }

    /// The pages registered for `reader` (by Register, or by a mutation noted for it).
    [[nodiscard]] std::uint64_t RegisteredCount(Reader reader) const noexcept {
        return registered[static_cast<std::size_t>(reader)];
    }

    /// A mutation of [address, address + size) of a page registered for `reader` (the list pages of the registry for List,
    /// the pages of Register for HandleTable): the caller notes it once per reader whose pages it meets.
    void NoteMutation(std::uint64_t address, std::uint64_t size, MutationKind kind, Reader reader = Reader::List) {
        if (size == 0) {
            return;
        }
        const std::uint64_t first = address / PageSize;
        const std::uint64_t last_byte = address + size - 1;
        const std::uint64_t last = last_byte / PageSize;
        for (std::uint64_t page = first; page <= last; ++page) {
            Entry& entry = entries[page];
            Mark(entry, reader);
            if (kind == MutationKind::Cpu) {
                const auto from = page == first ? address % PageSize : 0;
                const auto to = page == last ? last_byte % PageSize + 1 : PageSize;
                const auto word_from = from / 4;
                const auto word_to = (to + 3) / 4;
                if (entry.has_copy) {
                    entry.cpu_touched_copy = true;
                    for (auto word = word_from; word < word_to; ++word) {
                        entry.covered.reset(word);
                    }
                }
                if (entry.producer_writes > entry.copy_writes) {
                    for (auto word = word_from; word < word_to; ++word) {
                        entry.cpu_cleared_since_producer.set(word);
                    }
                }
                continue;
            }
            ++entry.writes;
            if (kind == MutationKind::ProducerCopy) {
                entry.producer_writes = entry.writes;
                entry.cpu_cleared_since_producer.reset();
                if (!entry.queued) {
                    entry.queued = true;
                    pending.push_back(page);
                }
            } else {
                entry.stale = true;
                entry.stale_kind = kind;
                if (kind == MutationKind::Delete && entry.has_copy) {
                    Retire(entry);
                }
            }
        }
    }

    /// Whether a page waits for RecordCopy (docs/critical-path-study.md 10.168 item 2: a posted dispatch's catch-up).
    [[nodiscard]] bool HasPending() const noexcept {
        return !pending.empty();
    }
    /// The pages waiting for RecordCopy, in the order they were first written; empties the list.
    [[nodiscard]] std::vector<std::uint64_t> TakePending() {
        std::vector<std::uint64_t> taken;
        taken.swap(pending);
        for (const std::uint64_t page : taken) {
            // A pending page always has its entry (NoteMutation made it); only Clear removes entries, and it empties the list.
            if (const auto it = entries.find(page); it != entries.end()) {
                it->second.queued = false;
            }
        }
        return taken;
    }

    /// The copy of `page` was recorded at `tick` (after the last ProducerCopy mutation). The copy stands for that
    /// mutation: a change after it shows as copy_writes != writes. A page nobody wrote as a producer has no copy to
    /// take (returns false). The previous staging, if any, goes to the retired list with its own tick.
    [[nodiscard]] bool RecordCopy(std::uint64_t page, std::uint64_t tick, const WordSet& covered, bool complete,
                                  Staging staging) {
        const auto it = entries.find(page);
        if (it == entries.end() || it->second.producer_writes == 0) {
            return false;
        }
        Entry& entry = it->second;
        if (entry.has_copy) {
            Retire(entry);
        }
        entry.staging = std::move(staging);
        entry.copy_tick = tick;
        entry.covered = covered & ~entry.cpu_cleared_since_producer;
        entry.cpu_touched_copy = entry.cpu_cleared_since_producer.any();
        entry.cpu_cleared_since_producer.reset();
        entry.complete = complete;
        if (!entry.has_copy) {
            entry.has_copy = true;
            ++copy_count;
        }
        entry.copy_writes = entry.producer_writes;
        entry.stale = false; // a mutation after the producer shows as copy_writes != writes
        return true;
    }

    /// Whether the copy of `page` is the page's content for the words `reader` reads (`gpu_words`: for the list reader the
    /// words the GPU wrote, for the handle table the words of the table it reads). A page `reader` never registered has no
    /// copy to use for it: FallbackNew for the list reader (its pages are known by the registry, not here), and
    /// FallbackUnregistered for the others, so a page registered for one reader never answers for another.
    [[nodiscard]] Verdict CanUseCopy(std::uint64_t page, const WordSet& gpu_words, Reader reader = Reader::List) const {
        const auto it = entries.find(page);
        const bool registered_for_reader = it != entries.end() && it->second.HasReader(reader);
        if (!registered_for_reader) {
            return reader == Reader::List ? Verdict::FallbackNew : Verdict::FallbackUnregistered;
        }
        const Entry& entry = it->second;
        if (entry.stale || (entry.has_copy && entry.copy_writes != entry.writes)) {
            return Verdict::FallbackStale; // a mutation since the producer (the kind is StaleKind)
        }
        if (!entry.has_copy) {
            return Verdict::FallbackNew;
        }
        if (!entry.complete || (gpu_words & ~entry.covered).any()) {
            return Verdict::FallbackIncomplete;
        }
        return Verdict::Hit;
    }

    /// The kind of the mutation that made the page stale (meaningful after FallbackStale).
    [[nodiscard]] MutationKind StaleKind(std::uint64_t page) const {
        const auto it = entries.find(page);
        return it == entries.end() ? MutationKind::Delete : it->second.stale_kind;
    }

    [[nodiscard]] const Entry* Find(std::uint64_t page) const {
        const auto it = entries.find(page);
        return it == entries.end() ? nullptr : &it->second;
    }

    /// The staging references whose tick `is_free(tick)` says the GPU is done with; removed from the retired list.
    template <class IsFree>
    [[nodiscard]] std::vector<Staging> CollectRetireable(IsFree&& is_free) {
        std::vector<Staging> freed;
        std::size_t kept = 0;
        for (std::size_t i = 0; i < retired.size(); ++i) {
            if (is_free(retired[i].first)) {
                freed.push_back(std::move(retired[i].second));
            } else {
                if (kept != i) {
                    retired[kept] = std::move(retired[i]);
                }
                ++kept;
            }
        }
        retired.resize(kept);
        return freed;
    }

    /// Everything goes (the buffer cache's Clear, the session's end): every copy retires with its own tick and the
    /// table empties, so the stagings are freed only when their ticks are (CollectRetireable) or at the destructor.
    void Clear() {
        for (auto& [page, entry] : entries) {
            if (entry.has_copy) {
                Retire(entry);
            }
        }
        entries.clear();
        pending.clear();
        registered.fill(0);
        copy_count = 0;
    }

    [[nodiscard]] std::size_t PageCount() const noexcept {
        return entries.size();
    }
    [[nodiscard]] std::size_t CopyCount() const noexcept {
        return copy_count;
    }
    [[nodiscard]] std::size_t RetiredCount() const noexcept {
        return retired.size();
    }

private:
    void Mark(Entry& entry, Reader reader) {
        if (!entry.HasReader(reader)) {
            entry.readers = static_cast<std::uint8_t>(entry.readers | (1U << static_cast<unsigned>(reader)));
            ++registered[static_cast<std::size_t>(reader)];
        }
    }

    void Retire(Entry& entry) {
        if (entry.has_copy) {
            --copy_count;
        }
        retired.emplace_back(entry.copy_tick, std::move(entry.staging));
        entry.staging = Staging{};
        entry.has_copy = false;
        entry.complete = false;
        entry.covered.reset();
    }

    std::unordered_map<std::uint64_t, Entry> entries;
    std::vector<std::uint64_t> pending;
    std::vector<std::pair<std::uint64_t, Staging>> retired;
    std::array<std::uint64_t, NumReaders> registered{};
    std::size_t copy_count{};
};

} // namespace VideoCommon::ListPageCopies
