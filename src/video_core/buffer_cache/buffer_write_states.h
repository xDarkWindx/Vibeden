// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// docs/critical-path-study.md 10.143 (BW), with BW-B1 of 10.147 and 10.176 item 5: the buffer cache's half of a guest CPU
// write without buffer_cache.mutex. BW1 builds the state and the holder that keeps it; nothing consumes it (the guest
// core's protocol, its ring and the fold at the entry of the lock are BW3's, not built).
//
// One 2-bit state per 4 KiB device page, of the owner "buffers". Only a state other than ask asserts anything:
//   ask     (00) nothing is asserted.                                                   Set by any revocation.
//   clean   (01) a buffer is registered over the page; no CPU, GPU or CachedCPU bit; tracked (no Untracked bit); not a
//                list page.                                                             Set at the holder's outermost release.
//   claimed (10) a guest core took the transition: the page's -1 of the protection count is the core's, and the cache
//                does not know yet (BW3).                                               Set by a guest core, from clean.
//   quiet   (11) the write changes nothing in the cache: no buffer over the page, or its CPU and Untracked bits are set
//                already with no CachedCPU bit; and (BW-B1) no live uniform keep may hold the page, which needs an answer
//                to that question (uniform_keep_index=page, or no keep is ever set), and it is not a list page.
//                                                                                       Set at the holder's outermost release.
//
// Transitions: the holder (whoever holds buffer_cache.mutex: BufferWriteStateKeeper) takes any state to ask (Revoke; an
// old claimed is folded AFTER the transition, "CAS first, then apply") and ask to clean or quiet (Put, at its outermost
// release only, from the words of that moment). A guest core takes clean to claimed (Claim, BW3). Every operation on a
// state word is seq_cst, like QuietPages: the guest's store is not atomic, and BW3's test after its store needs the full
// fence of G1 on its side. A revocation skips a word it reads all ask with a relaxed load: no core moves a page out of
// ask, so only this thread could have changed it.
//
// Pure (standard library only): src/tests/video_core/memory_tracker.cpp runs this code with the real tracker
// ([buffer-write-states]).

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "core/hardware_properties.h"

namespace VideoCommon {

class BufferWriteStates {
public:
    enum class State : std::uint8_t { Ask = 0, Clean = 1, Claimed = 2, Quiet = 3 };

    static constexpr std::uint64_t PageBits = 12;
    static constexpr std::uint64_t PageSize = std::uint64_t{1} << PageBits;
    /// The device address space (host1x/gpu_device_memory_manager.h, device_virtual_bits), as the held-write mirror.
    static constexpr std::uint64_t AddressBits = 34;
    static constexpr std::uint64_t Pages = std::uint64_t{1} << (AddressBits - PageBits);
    static constexpr std::uint64_t PagesPerWord = 32;
    static constexpr std::size_t Words = static_cast<std::size_t>(Pages / PagesPerWord);

    BufferWriteStates() : words{std::make_unique<std::atomic<std::uint64_t>[]>(Words)} {}
    BufferWriteStates(const BufferWriteStates&) = delete;
    BufferWriteStates& operator=(const BufferWriteStates&) = delete;

    /// The state of `page` (a page number, not an address). Past the address space: ask.
    [[nodiscard]] State Get(std::uint64_t page) const {
        if (page >= Pages) {
            return State::Ask;
        }
        return Extract(words[Index(page)].load(std::memory_order_seq_cst), page);
    }

    /// A guest core (BW3): clean -> claimed. True when this call made the transition.
    bool Claim(std::uint64_t page) {
        return Exchange(page, State::Clean, State::Claimed);
    }

    /// A producer publishes after making the claim. In verify there are no publishing cores.
    void PublishClaim(std::size_t core, std::uint64_t page) noexcept {
        if (core >= claim_rings.size()) {
            claim_overflow.store(true, std::memory_order_release);
        } else {
            auto& ring = claim_rings[core];
            const auto next = ring.published.load(std::memory_order_relaxed);
            if (next - ring.drained.load(std::memory_order_acquire) >= ring.pages.size()) {
                claim_overflow.store(true, std::memory_order_release);
            } else {
                ring.pages[next % ring.pages.size()] = page;
                ring.published.store(next + 1, std::memory_order_release);
            }
        }
        claimed_epoch.fetch_add(1, std::memory_order_release);
    }

    [[nodiscard]] std::uint64_t ClaimedEpoch() const noexcept {
        return claimed_epoch.load(std::memory_order_acquire);
    }

    template <class Fold>
    void DrainClaims(Fold&& fold) {
        const auto apply = [&](std::uint64_t page) {
            if (Exchange(page, State::Claimed, State::Ask)) {
                fold(page);
            }
        };
        for (auto& ring : claim_rings) {
            const auto end = ring.published.load(std::memory_order_acquire);
            auto read = ring.drained.load(std::memory_order_relaxed);
            while (read != end) {
                const auto page = ring.pages[read % ring.pages.size()];
                ring.drained.store(++read, std::memory_order_release);
                apply(page);
            }
        }
        if (claim_overflow.exchange(false, std::memory_order_acq_rel)) {
            for (std::size_t index = 0; index < Words; ++index) {
                const auto word = words[index].load(std::memory_order_seq_cst);
                auto claims = (word >> 1) & ~word & 0x5555555555555555ULL;
                while (claims != 0) {
                    apply(index * PagesPerWord + std::countr_zero(claims) / 2);
                    claims &= claims - 1;
                }
            }
        }
    }

    /// The holder: folds every `Claimed` page in [first, last] (`Claimed -> Ask`, then `fold(page)`), leaving `Clean`
    /// and `Quiet` pages untouched. Closes the race where a guest core executed `Claim(page)` before `PublishClaim`
    /// incremented `claimed_epoch`. Returns the number of pages folded.
    template <class Fold>
    std::uint64_t DrainClaimsInRange(std::uint64_t first, std::uint64_t last, Fold&& fold) {
        if (first >= Pages || last < first) {
            return 0;
        }
        last = (std::min)(last, Pages - 1);
        std::uint64_t folded = 0;
        for (std::uint64_t page = first; page <= last;) {
            const std::uint64_t word_end = (std::min)(last, page | (PagesPerWord - 1));
            const std::uint64_t count = word_end - page + 1;
            const std::uint64_t mask = (count == PagesPerWord ? ~std::uint64_t{0} : (std::uint64_t{1} << (2 * count)) - 1)
                                       << (2 * (page % PagesPerWord));
            const std::size_t index = Index(page);
            const std::uint64_t word = words[index].load(std::memory_order_seq_cst);
            std::uint64_t claims = ((word >> 1) & ~word & 0x5555555555555555ULL) & mask;
            while (claims != 0) {
                const std::uint64_t claimed_page =
                    static_cast<std::uint64_t>(index) * PagesPerWord + static_cast<std::uint64_t>(std::countr_zero(claims) / 2);
                claims &= claims - 1;
                if (Exchange(claimed_page, State::Claimed, State::Ask)) {
                    ++folded;
                    fold(claimed_page);
                }
            }
            page = word_end + 1;
        }
        return folded;
    }

    /// The holder: ask -> `state` (clean or quiet only). False when the page was not ask, or `state` is neither.
    bool Put(std::uint64_t page, State state) {
        if (state != State::Clean && state != State::Quiet) {
            return false;
        }
        return Exchange(page, State::Ask, state);
    }

    /// The holder: every page of [first, last] to ask. `visit(page, old)` is called, AFTER the transition, for each page
    /// whose old state was not ask (the caller folds a claimed one). Returns the pages that were not ask.
    template <class Visit>
    std::uint64_t RevokePages(std::uint64_t first, std::uint64_t last, Visit&& visit) {
        if (first >= Pages || last < first) {
            return 0;
        }
        last = (std::min)(last, Pages - 1);
        std::uint64_t revoked = 0;
        for (std::uint64_t page = first; page <= last;) {
            const std::uint64_t word_end = (std::min)(last, page | (PagesPerWord - 1));
            const std::uint64_t count = word_end - page + 1;
            const std::uint64_t mask = (count == PagesPerWord ? ~std::uint64_t{0} : (std::uint64_t{1} << (2 * count)) - 1)
                                       << (2 * (page % PagesPerWord));
            std::atomic<std::uint64_t>& word = words[Index(page)];
            if ((word.load(std::memory_order_relaxed) & mask) != 0) {
                const std::uint64_t old = word.fetch_and(~mask, std::memory_order_seq_cst) & mask;
                for (std::uint64_t at = page; at <= word_end; ++at) {
                    const State state = Extract(old, at);
                    if (state != State::Ask) {
                        ++revoked;
                        visit(at, state);
                    }
                }
            }
            page = word_end + 1;
        }
        return revoked;
    }

    /// Every page to ask (a new session, no reader running).
    void Clear() {
        for (std::size_t i = 0; i < Words; ++i) {
            words[i].store(0, std::memory_order_relaxed);
        }
        for (auto& ring : claim_rings) {
            ring.published.store(0, std::memory_order_relaxed);
            ring.drained.store(0, std::memory_order_relaxed);
        }
        claim_overflow.store(false, std::memory_order_relaxed);
        claimed_epoch.store(0, std::memory_order_relaxed);
    }

private:
    [[nodiscard]] static std::size_t Index(std::uint64_t page) noexcept {
        return static_cast<std::size_t>(page / PagesPerWord);
    }
    [[nodiscard]] static State Extract(std::uint64_t word, std::uint64_t page) noexcept {
        return static_cast<State>((word >> (2 * (page % PagesPerWord))) & 3);
    }
    bool Exchange(std::uint64_t page, State from, State to) {
        if (page >= Pages) {
            return false;
        }
        const unsigned shift = static_cast<unsigned>(2 * (page % PagesPerWord));
        const std::uint64_t mask = std::uint64_t{3} << shift;
        std::atomic<std::uint64_t>& word = words[Index(page)];
        std::uint64_t expected = word.load(std::memory_order_seq_cst);
        for (;;) {
            if (((expected & mask) >> shift) != static_cast<std::uint64_t>(from)) {
                return false;
            }
            const std::uint64_t desired = (expected & ~mask) | (static_cast<std::uint64_t>(to) << shift);
            if (word.compare_exchange_weak(expected, desired, std::memory_order_seq_cst)) {
                return true;
            }
        }
    }

    // The core and the cache each write one cursor. The cache drains a snapshot so publishers cannot extend its pass.
    struct ClaimRing {
        alignas(64) std::atomic<std::uint64_t> published{};
        alignas(64) std::atomic<std::uint64_t> drained{};
        std::array<std::uint64_t, 128> pages{};
    };
    std::array<ClaimRing, Core::Hardware::NUM_CPU_CORES> claim_rings{};
    std::atomic<std::uint64_t> claimed_epoch{};
    std::atomic<bool> claim_overflow{};
    std::unique_ptr<std::atomic<std::uint64_t>[]> words; ///< 1 MiB, value-initialized (every page ask)
};

/// What the buffer cache knows of one page under its lock, for the classification of an outermost release.
struct BufferPageFacts {
    bool registered{};           ///< a buffer is registered over the page
    bool listed{};               ///< a known list page (gpu_written_registry)
    bool has_pending_download{}; ///< gpu_modified_ranges, async_downloads, read_downloads, or early_landed overlaps this page
    bool keep_answered{};        ///< the keep question has an answer: uniform_keep_index=page, or no keep is ever set (BW-B1)
    bool keep_may_hold{};        ///< a live uniform keep may hold the page (the ledger's keep owner; true in doubt)
    bool has_words{};            ///< the tracker has a manager over the page (the four bits below are its words)
    bool cpu{};
    bool gpu{}; ///< the raw GPU bit (with Untracked clear it is what IsRegionGpuModified reads)
    bool cached{};
    bool untracked{};
};

/// The state a page may hold now (10.143's table with BW-B1), from the facts of the holder's release. Ask when neither.
[[nodiscard]] inline BufferWriteStates::State ClassifyBufferPage(const BufferPageFacts& facts) noexcept {
    using State = BufferWriteStates::State;
    if (facts.listed || facts.has_pending_download) {
        return State::Ask;
    }
    const bool keep_free = facts.keep_answered && !facts.keep_may_hold;
    if (!facts.registered) {
        // OnCPUWrite with no buffer: the keep sweep and the list retirement only, both excluded above.
        return keep_free ? State::Quiet : State::Ask;
    }
    if (!facts.has_words) {
        return State::Ask;
    }
    if (!facts.cpu && !facts.gpu && !facts.cached && !facts.untracked) {
        return State::Clean;
    }
    if (facts.cpu && facts.untracked && !facts.cached && keep_free) {
        return State::Quiet;
    }
    return State::Ask;
}

/// docs/critical-path-study.md 10.143 (BW2, cpu_write_buffer_notice=verify): what the state of a write's pages would have
/// let a guest core do, compared under the lock with the words of now. The core goes by the lock in any case.
struct WriteComparison {
    enum class Would : std::uint8_t { Ask, Take, Skip };
    Would would{Would::Ask};       ///< Take: every page clean or quiet, one clean at least; Skip: every page quiet
    std::uint32_t disagree{};      ///< pages whose clean or quiet state the words contradict (must be 0)
    std::uint64_t first_disagree{}; ///< the first such page's address
};

/// `classify_now(page_address)` is the release's classification over the facts of now (ClassifyBufferPage). Only pages
/// with a state are classified; an empty range or one past the address space asks.
template <class ClassifyNow>
[[nodiscard]] WriteComparison CompareWriteStates(const BufferWriteStates& states, std::uint64_t address, std::uint64_t size,
                                                 ClassifyNow&& classify_now) {
    using State = BufferWriteStates::State;
    WriteComparison result{};
    const std::uint64_t first = address >> BufferWriteStates::PageBits;
    const std::uint64_t end = address + size - 1;
    if (size == 0 || end < address || (end >> BufferWriteStates::PageBits) >= BufferWriteStates::Pages) {
        return result;
    }
    const std::uint64_t last = end >> BufferWriteStates::PageBits;
    bool any_ask = false;
    bool any_clean = false;
    for (std::uint64_t page = first; page <= last; ++page) {
        const State state = states.Get(page);
        if (state == State::Ask || state == State::Claimed) {
            any_ask = true;
            continue;
        }
        any_clean = any_clean || state == State::Clean;
        if (classify_now(page << BufferWriteStates::PageBits) != state) {
            if (result.disagree++ == 0) {
                result.first_disagree = page << BufferWriteStates::PageBits;
            }
        }
    }
    result.would = any_ask ? WriteComparison::Would::Ask
                           : (any_clean ? WriteComparison::Would::Take : WriteComparison::Would::Skip);
    return result;
}

/// The holder of buffer_cache.mutex: revokes at every site that changes a page's words or needs the page still, folds a
/// claimed page it revokes, and puts clean and quiet at its outermost release over the pages this take reprotected,
/// dirtied or revoked from a state, from the words of that moment. Every member runs under the lock (the lock type,
/// buffer_cache_mutex.h, calls the two hooks); the counters are plain integers guarded by it.
class BufferWriteStateKeeper {
public:
    using State = BufferWriteStates::State;
    /// The state the page of `page_address` may hold now (the caller's ClassifyBufferPage over its facts).
    using ClassifyFn = State (*)(void* context, std::uint64_t page_address);
    /// Applies a claimed page the core took: the cache's WriteMemory over the page with the tracker's count change of
    /// that write dropped (the -1 is the core's, 10.143).
    using FoldFn = void (*)(void* context, std::uint64_t page_address);

    struct Counters {
        std::uint64_t takes{};            ///< outermost takes
        std::uint64_t empty_releases{};   ///< outermost releases with no page to classify
        std::uint64_t releases{};         ///< outermost releases that classified pages
        std::uint64_t classified{};       ///< pages classified at a release
        std::uint64_t put_clean{};        ///< pages put clean
        std::uint64_t put_quiet{};        ///< pages put quiet
        std::uint64_t revoked{};          ///< pages revoked from a state other than ask
        std::uint64_t folded{};           ///< claimed pages folded by a revocation
        std::uint64_t release_ns{};       ///< time in the releases that classified (two clock reads each)
    };

    BufferWriteStateKeeper(BufferWriteStates& states_, void* context_, ClassifyFn classify_, FoldFn fold_)
        : states{&states_}, context{context_}, classify{classify_}, fold{fold_} {}

    [[nodiscard]] BufferWriteStates& States() noexcept {
        return *states;
    }

    /// An already-held cache mutex does not prevent a core from publishing a new claim.
    void FoldPendingClaims() {
        const auto target = states->ClaimedEpoch();
        if (target == folded_epoch) [[likely]] {
            return;
        }
        states->DrainClaims([this](std::uint64_t page) {
            AddCandidate(page, page);
            ++counters.folded;
            fold(context, page << BufferWriteStates::PageBits);
        });
        folded_epoch = target;
    }

    /// Folds any `Claimed` page in [address, address + size) (`Claimed -> Ask`, then `fold`), closing the race where a
    /// guest core executed `Claim(page)` before `PublishClaim` incremented `claimed_epoch`. Returns the folded count.
    std::uint64_t FoldClaimsInRange(std::uint64_t address, std::uint64_t size) {
        if (size == 0) {
            return 0;
        }
        const std::uint64_t first = address >> BufferWriteStates::PageBits;
        if (first >= BufferWriteStates::Pages) {
            return 0;
        }
        const std::uint64_t end = address + size - 1;
        const std::uint64_t last = end < address ? BufferWriteStates::Pages - 1
                                                 : (std::min)(end >> BufferWriteStates::PageBits,
                                                              BufferWriteStates::Pages - 1);
        return states->DrainClaimsInRange(first, last, [this](std::uint64_t page) {
            AddCandidate(page, page);
            ++counters.folded;
            fold(context, page << BufferWriteStates::PageBits);
        });
    }

    void OnOutermostTake() noexcept {
        ++counters.takes;
        FoldPendingClaims();
    }

    /// The lock's outermost release, before the mutex is let go: the candidates of this take are classified and put.
    void OnOutermostRelease() {
        if (candidates.empty()) {
            ++counters.empty_releases;
            return;
        }
        const auto start = std::chrono::steady_clock::now();
        ++counters.releases;
        for (const PageRun& run : candidates) {
            for (std::uint64_t page = run.first; page <= run.last; ++page) {
                if (states->Get(page) != State::Ask) {
                    continue; // already put by an earlier run of this release
                }
                ++counters.classified;
                const State state = classify(context, page << BufferWriteStates::PageBits);
                if (states->Put(page, state)) {
                    ++(state == State::Clean ? counters.put_clean : counters.put_quiet);
                }
            }
        }
        candidates.clear();
        counters.release_ns += static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count());
    }

    /// A site is about to change the words of [address, address + size) or needs those pages still (before its sync
    /// step and before it reads guest memory): every page to ask, a claimed one folded after its transition. The pages
    /// that held a state are classified again at the outermost release. Returns the count of claimed pages folded.
    std::uint64_t Revoke(std::uint64_t address, std::uint64_t size) {
        if (size == 0) {
            return 0;
        }
        const std::uint64_t first = address >> BufferWriteStates::PageBits;
        const std::uint64_t end = address + size - 1;
        const std::uint64_t last = end < address ? BufferWriteStates::Pages - 1 : end >> BufferWriteStates::PageBits;
        std::uint64_t folded = 0;
        counters.revoked += states->RevokePages(first, last, [this, &folded](std::uint64_t page, State old) {
            AddCandidate(page, page);
            if (old == State::Claimed) {
                ++counters.folded;
                ++folded;
                fold(context, page << BufferWriteStates::PageBits);
            }
        });
        return folded;
    }

    /// The pages of [address, address + size) changed protection in this take (reprotected or dirtied: the tracker's
    /// count moved), or a write just applied over them: classified at the outermost release.
    void NoteChanged(std::uint64_t address, std::uint64_t size) {
        if (size == 0 || (address >> BufferWriteStates::PageBits) >= BufferWriteStates::Pages) {
            return;
        }
        const std::uint64_t end = address + size - 1;
        const std::uint64_t last = end < address ? BufferWriteStates::Pages - 1
                                                 : (std::min)(end >> BufferWriteStates::PageBits,
                                                              BufferWriteStates::Pages - 1);
        AddCandidate(address >> BufferWriteStates::PageBits, last);
    }

    /// The counters since the last call, and zero.
    [[nodiscard]] Counters TakeCounters() noexcept {
        const Counters taken = counters;
        counters = {};
        return taken;
    }
    [[nodiscard]] const Counters& PeekCounters() const noexcept {
        return counters;
    }
    [[nodiscard]] std::size_t CandidateRuns() const noexcept {
        return candidates.size();
    }

private:
    struct PageRun {
        std::uint64_t first;
        std::uint64_t last;
    };
    void AddCandidate(std::uint64_t first, std::uint64_t last) {
        if (!candidates.empty()) {
            PageRun& back = candidates.back();
            if (first <= back.last + 1 && last + 1 >= back.first) {
                back.first = (std::min)(back.first, first);
                back.last = (std::max)(back.last, last);
                return;
            }
        }
        candidates.push_back(PageRun{first, last});
    }

    BufferWriteStates* states;
    void* context;
    ClassifyFn classify;
    FoldFn fold;
    std::vector<PageRun> candidates; ///< this take's pages to classify (runs may overlap; Put only moves an ask page)
    Counters counters{};
    std::uint64_t folded_epoch{};
};

} // namespace VideoCommon
