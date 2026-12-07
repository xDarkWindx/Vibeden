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
#include <span>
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

    /// Relaxed state lookup for the mutex holder (which is the sole Ask -> Clean/Quiet writer).
    [[nodiscard]] State GetRelaxed(std::uint64_t page) const noexcept {
        if (page >= Pages) {
            return State::Ask;
        }
        return Extract(words[Index(page)].load(std::memory_order_relaxed), page);
    }

    static constexpr std::uint64_t kNoInFlightPage = ~std::uint64_t{0};

    /// Brackets Claim(page) + PublishClaim(core, page) so GPUBack can inspect only the exact in-flight
    /// per-core page(s) instead of scanning multi-megabyte ranges in DrainClaimsInRange.
    void BeginClaimWindow() noexcept {
        overflow_in_flight.fetch_add(1, std::memory_order_seq_cst);
        in_claim_window.fetch_add(1, std::memory_order_seq_cst);
    }

    void EndClaimWindow() noexcept {
        in_claim_window.fetch_sub(1, std::memory_order_release);
        overflow_in_flight.fetch_sub(1, std::memory_order_release);
    }

    void BeginClaimWindow(std::size_t core, std::uint64_t page) noexcept {
        if (core < claim_rings.size()) [[likely]] {
            claim_rings[core].in_flight_page.store(page, std::memory_order_seq_cst);
        } else {
            overflow_in_flight.fetch_add(1, std::memory_order_seq_cst);
        }
        in_claim_window.fetch_add(1, std::memory_order_seq_cst);
    }

    void EndClaimWindow(std::size_t core) noexcept {
        in_claim_window.fetch_sub(1, std::memory_order_release);
        if (core < claim_rings.size()) [[likely]] {
            claim_rings[core].in_flight_page.store(kNoInFlightPage, std::memory_order_release);
        } else {
            overflow_in_flight.fetch_sub(1, std::memory_order_release);
        }
    }

    [[nodiscard]] bool HasInFlightClaims() const noexcept {
        return (in_claim_window.load(std::memory_order_acquire) | unbracketed_claims.load(std::memory_order_acquire)) !=
               0;
    }

    /// O(NUM_CPU_CORES) check for in-flight claims overlapping [first, last], falling back to the full
    /// range scan only if an unindexed caller used the legacy BeginClaimWindow() or unbracketed Claim().
    template <class Fold>
    std::uint64_t DrainInFlightClaimsInRange(std::uint64_t first, std::uint64_t last, Fold&& fold) {
        if (first >= Pages || last < first) {
            return 0;
        }
        last = (std::min)(last, Pages - 1);
        if ((overflow_in_flight.load(std::memory_order_acquire) |
             unbracketed_claims.load(std::memory_order_acquire)) != 0) [[unlikely]] {
            return DrainClaimsInRange(first, last, std::forward<Fold>(fold));
        }
        std::uint64_t folded = 0;
        for (const auto& ring : claim_rings) {
            const std::uint64_t page = ring.in_flight_page.load(std::memory_order_acquire);
            if (page >= first && page <= last) {
                if (Exchange(page, State::Claimed, State::Ask)) {
                    ++folded;
                    fold(page);
                }
            }
        }
        return folded;
    }

    /// A guest core inside BeginClaimWindow(core, page) .. EndClaimWindow(core): clean -> claimed.
    bool ClaimInWindow(std::uint64_t page) {
        return Exchange(page, State::Clean, State::Claimed);
    }

    /// A guest core (BW3): clean -> claimed without a BeginClaimWindow bracket (legacy/test path).
    bool Claim(std::uint64_t page) {
        unbracketed_claims.fetch_add(1, std::memory_order_seq_cst);
        if (!Exchange(page, State::Clean, State::Claimed)) {
            unbracketed_claims.fetch_sub(1, std::memory_order_release);
            return false;
        }
        return true;
    }

    static constexpr std::size_t ClaimRingPages = 512;

    /// A producer publishes after making the claim. In verify there are no publishing cores.
    void PublishClaim(std::size_t core, std::uint64_t page) noexcept {
        if (core >= claim_rings.size()) {
            claim_overflow.store(true, std::memory_order_release);
            claim_overflow_count.fetch_add(1, std::memory_order_relaxed);
        } else {
            auto& ring = claim_rings[core];
            const auto next = ring.published.load(std::memory_order_relaxed);
            if (next - ring.drained.load(std::memory_order_acquire) >= ring.pages.size()) {
                claim_overflow.store(true, std::memory_order_release);
                claim_overflow_count.fetch_add(1, std::memory_order_relaxed);
            } else {
                ring.pages[next % ring.pages.size()] = page;
                ring.published.store(next + 1, std::memory_order_release);
            }
        }
        claimed_epoch.fetch_add(1, std::memory_order_release);
    }

    [[nodiscard]] std::uint64_t TakeClaimOverflows() noexcept {
        return claim_overflow_count.exchange(0, std::memory_order_relaxed);
    }

    [[nodiscard]] std::uint64_t PeekClaimOverflows() const noexcept {
        return claim_overflow_count.load(std::memory_order_relaxed);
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
            const std::uint64_t word = words[index].load(std::memory_order_acquire);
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
            ring.in_flight_page.store(kNoInFlightPage, std::memory_order_relaxed);
        }
        claim_overflow.store(false, std::memory_order_relaxed);
        claim_overflow_count.store(0, std::memory_order_relaxed);
        claimed_epoch.store(0, std::memory_order_relaxed);
        in_claim_window.store(0, std::memory_order_relaxed);
        overflow_in_flight.store(0, std::memory_order_relaxed);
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

    // The core and the cache each write one cursor (1-to-1 exclusive SPSC per guest CPU core 0..5, 10.246 [D]).
    struct ClaimRing {
        alignas(64) std::atomic<std::uint64_t> published{};
        alignas(64) std::atomic<std::uint64_t> drained{};
        alignas(64) std::atomic<std::uint64_t> in_flight_page{kNoInFlightPage};
        std::array<std::uint64_t, ClaimRingPages> pages{};
    };
    std::array<ClaimRing, Core::Hardware::NUM_CPU_CORES> claim_rings{};
    alignas(64) std::atomic<std::uint64_t> claimed_epoch{};
    alignas(64) std::atomic<std::uint64_t> in_claim_window{};
    std::atomic<std::uint64_t> overflow_in_flight{};
    std::atomic<std::uint64_t> unbracketed_claims{};
    alignas(64) std::atomic<bool> claim_overflow{};
    std::atomic<std::uint64_t> claim_overflow_count{};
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
    [[nodiscard]] bool HasInFlightClaims() const noexcept {
        return states->HasInFlightClaims();
    }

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

    /// Hot-path helper for SynchronizeMemoized: folds all published claims and checks only the exact
    /// per-core in-flight page slots when a guest core is inside the Claim -> PublishClaim window.
    void FoldPendingAndRange(std::uint64_t address, std::uint64_t size) {
        const bool in_flight = states->HasInFlightClaims();
        FoldPendingClaims();
        if (in_flight && size != 0) [[unlikely]] {
            const std::uint64_t first = address >> BufferWriteStates::PageBits;
            if (first < BufferWriteStates::Pages) {
                const std::uint64_t end = address + size - 1;
                const std::uint64_t last = end < address ? BufferWriteStates::Pages - 1
                                                         : (std::min)(end >> BufferWriteStates::PageBits,
                                                                      BufferWriteStates::Pages - 1);
                states->DrainInFlightClaimsInRange(first, last, [this](std::uint64_t page) {
                    AddCandidate(page, page);
                    ++counters.folded;
                    fold(context, page << BufferWriteStates::PageBits);
                });
            }
        }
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
        ++counters.releases;
        for (const PageRun& run : candidates) {
            for (std::uint64_t page = run.first; page <= run.last; ++page) {
                if (states->GetRelaxed(page) != State::Ask) {
                    continue; // already put by an earlier run of this release
                }
                ++counters.classified;
                const State state = classify(context, page << BufferWriteStates::PageBits);
                if (state != State::Ask && states->Put(page, state)) {
                    ++(state == State::Clean ? counters.put_clean : counters.put_quiet);
                    ++put_epoch;
                }
            }
        }
        candidates.clear();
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
    [[nodiscard]] std::uint64_t PutEpoch() const noexcept {
        return put_epoch;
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
    std::uint64_t put_epoch{};
};

// ---------------------------------------------------------------------------------------------------------------------
// BW3 (docs/critical-path-study.md 10.232, 10.235, 10.238, 10.240, 10.243, 10.246; cpu_write_buffer_notice=self):
// pure two-phase guest CPU write protocol and GPUBack same-list fallback consumer boundary.

struct Bw3Range {
    std::uint64_t address{};
    std::uint64_t size{};
};

/// Per-thread ranges noted before the guest RAM store (Phase 1) for completion after the store (Phase 2A).
struct PendingBufferNotices {
    static constexpr std::size_t Capacity = 16;
    static constexpr std::uint64_t MaxPagesPerWrite = 8;
    std::array<Bw3Range, Capacity> ranges{};
    std::uint32_t count{};
    std::uint32_t core{Core::Hardware::NUM_CPU_CORES};

    constexpr void Clear() noexcept {
        count = 0;
        core = Core::Hardware::NUM_CPU_CORES;
    }
};

/// Per-thread work produced by Phase 2A inside LandingWriteGate and drained by Phase 2B in CompleteCPUWrite.
struct PendingBufferPhase2B {
    static constexpr std::size_t MaxPages = PendingBufferNotices::Capacity * PendingBufferNotices::MaxPagesPerWrite;
    static constexpr std::size_t MaxFallbacks = MaxPages;
    std::array<std::uint64_t, MaxPages> claimed_pages{};
    std::uint32_t claimed_count{};
    std::array<Bw3Range, MaxFallbacks> fallback_ranges{};
    std::uint32_t fallback_count{};

    [[nodiscard]] constexpr bool Empty() const noexcept {
        return claimed_count == 0 && fallback_count == 0;
    }

    constexpr void Clear() noexcept {
        claimed_count = 0;
        fallback_count = 0;
    }
};

[[nodiscard]] inline PendingBufferNotices& ThreadBufferNotices() noexcept {
    thread_local PendingBufferNotices pending;
    return pending;
}

[[nodiscard]] inline PendingBufferPhase2B& ThreadBufferPhase2B() noexcept {
    thread_local PendingBufferPhase2B pending;
    return pending;
}

inline thread_local std::size_t t_bw3_caller_core{Core::Hardware::NUM_CPU_CORES};

[[nodiscard]] inline std::size_t CurrentBw3CallerCore() noexcept {
    return t_bw3_caller_core;
}

struct ScopedBw3CallerCore {
    std::size_t previous;
    explicit ScopedBw3CallerCore(std::size_t core) noexcept : previous{t_bw3_caller_core} {
        t_bw3_caller_core = core;
    }
    ~ScopedBw3CallerCore() noexcept {
        t_bw3_caller_core = previous;
    }
    ScopedBw3CallerCore(const ScopedBw3CallerCore&) = delete;
    ScopedBw3CallerCore& operator=(const ScopedBw3CallerCore&) = delete;
};

struct Bw3SelfCounters {
    struct alignas(64) CoreSlot {
        std::atomic<std::uint64_t> self_take{};
        std::atomic<std::uint64_t> self_skip{};
        std::atomic<std::uint64_t> phase2a_fallbacks{};
        std::atomic<std::uint64_t> locked_ask{};
    };
    std::array<CoreSlot, Core::Hardware::NUM_CPU_CORES> per_core{};
    alignas(64) std::atomic<std::uint64_t> fallback_metadata_locks{};
    std::atomic<std::uint64_t> same_list_fallback_drains{};
    std::atomic<std::uint64_t> render_thread_flush_violations{};

    void Clear() noexcept {
        for (auto& slot : per_core) {
            slot.self_take.store(0, std::memory_order_relaxed);
            slot.self_skip.store(0, std::memory_order_relaxed);
            slot.phase2a_fallbacks.store(0, std::memory_order_relaxed);
            slot.locked_ask.store(0, std::memory_order_relaxed);
        }
        fallback_metadata_locks.store(0, std::memory_order_relaxed);
        same_list_fallback_drains.store(0, std::memory_order_relaxed);
        render_thread_flush_violations.store(0, std::memory_order_relaxed);
    }
};

struct Bw3SelfTotals {
    std::uint64_t self_take{};
    std::uint64_t self_skip{};
    std::uint64_t phase2a_fallbacks{};
    std::uint64_t fallback_metadata_locks{};
    std::uint64_t same_list_fallback_drains{};
    std::uint64_t locked_ask{};
    std::uint64_t render_thread_flush_violations{};
};

[[nodiscard]] inline Bw3SelfTotals TakeBw3SelfCounters(Bw3SelfCounters& counters) noexcept {
    Bw3SelfTotals totals{};
    for (auto& slot : counters.per_core) {
        totals.self_take += slot.self_take.exchange(0, std::memory_order_relaxed);
        totals.self_skip += slot.self_skip.exchange(0, std::memory_order_relaxed);
        totals.phase2a_fallbacks += slot.phase2a_fallbacks.exchange(0, std::memory_order_relaxed);
        totals.locked_ask += slot.locked_ask.exchange(0, std::memory_order_relaxed);
    }
    totals.fallback_metadata_locks = counters.fallback_metadata_locks.exchange(0, std::memory_order_relaxed);
    totals.same_list_fallback_drains = counters.same_list_fallback_drains.exchange(0, std::memory_order_relaxed);
    totals.render_thread_flush_violations =
        counters.render_thread_flush_violations.exchange(0, std::memory_order_relaxed);
    return totals;
}

inline std::atomic<BufferWriteStates*> session_buffer_write_states{nullptr};
inline std::atomic<std::uint64_t> session_bw3_fallback_published{0};
inline std::atomic<bool> session_bw3_self_active{false};
inline Bw3SelfCounters session_bw3_self_counters{};

[[nodiscard]] inline BufferWriteStates* SessionBufferWriteStates() noexcept {
    return session_buffer_write_states.load(std::memory_order_acquire);
}

[[nodiscard]] inline std::atomic<std::uint64_t>& SessionBw3FallbackPublished() noexcept {
    return session_bw3_fallback_published;
}

[[nodiscard]] inline bool SessionBw3SelfActive() noexcept {
    return session_bw3_self_active.load(std::memory_order_acquire);
}

[[nodiscard]] inline Bw3SelfCounters& SessionBw3SelfCounters() noexcept {
    return session_bw3_self_counters;
}

/// Allocates the session BufferWriteStates once (never freed, so lock-free guest-core readers never touch freed
/// memory) and clears states, fallback epoch, and counters before any guest thread of the session runs.
[[nodiscard]] inline BufferWriteStates& BeginSessionBufferWriteStates(bool self_active = false) {
    static BufferWriteStates* const instance = new BufferWriteStates();
    instance->Clear();
    session_bw3_fallback_published.store(0, std::memory_order_release);
    session_bw3_self_counters.Clear();
    session_bw3_self_active.store(self_active, std::memory_order_release);
    session_buffer_write_states.store(instance, std::memory_order_release);
    return *instance;
}

inline void EndSessionBufferWriteStates() noexcept {
    session_bw3_self_active.store(false, std::memory_order_release);
    session_buffer_write_states.store(nullptr, std::memory_order_release);
    session_bw3_fallback_published.store(0, std::memory_order_release);
}

/// Phase 1 (before guest RAM store): checks whether an eligible guest-core write sees every 4 KiB page in Clean or
/// Quiet. When true, records `{address, size}` on `pending` without acquiring `buffer_cache.mutex`.
[[nodiscard]] inline bool Bw3TryDeferBeforeStore(bool self_active, const BufferWriteStates* write_states,
                                                 std::size_t caller_core, bool on_gpu_thread, bool probes_prevent,
                                                 PendingBufferNotices& pending, std::uint64_t address,
                                                 std::uint64_t size, Bw3SelfCounters& counters) noexcept {
    if (!self_active || write_states == nullptr || caller_core >= Core::Hardware::NUM_CPU_CORES || on_gpu_thread ||
        probes_prevent || size == 0) {
        return false;
    }
    const std::uint64_t end = address + size - 1;
    if (end < address) {
        return false;
    }
    const std::uint64_t first_page = address >> BufferWriteStates::PageBits;
    const std::uint64_t last_page = end >> BufferWriteStates::PageBits;
    if (last_page >= BufferWriteStates::Pages ||
        (last_page - first_page + 1) > PendingBufferNotices::MaxPagesPerWrite ||
        pending.count >= PendingBufferNotices::Capacity) {
        return false;
    }
    using State = BufferWriteStates::State;
    for (std::uint64_t page = first_page; page <= last_page; ++page) {
        const State state = write_states->Get(page);
        if (state != State::Clean && state != State::Quiet) {
            counters.per_core[caller_core].locked_ask.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
    }
    pending.ranges[pending.count++] = {address, size};
    pending.core = static_cast<std::uint32_t>(caller_core);
    return true;
}

/// Phase 2A (after guest RAM store, BEFORE releasing LandingWriteGate, zero rasterizer/cache locks): splits each
/// noted range by 4 KiB page, claims Clean pages or skips Quiet pages, and publishes any revoked/contested subrange
/// via `collect_fallback(core, sub_addr, sub_size)` before bumping `fallback_published`.
template <class CollectFallbackFn>
inline bool Bw3CompletePhase2A(BufferWriteStates* write_states, PendingBufferNotices& notices,
                               PendingBufferPhase2B& phase2b, CollectFallbackFn&& collect_fallback,
                               std::atomic<std::uint64_t>& fallback_published, Bw3SelfCounters& counters) {
    const std::uint32_t count = notices.count;
    if (count == 0) {
        return false;
    }
    const std::size_t core = notices.core;
    notices.Clear();
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wtsan"
#endif
    // Order the non-atomic guest RAM store before Get(page) reads State::Quiet.
    std::atomic_thread_fence(std::memory_order_seq_cst);
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif
    using State = BufferWriteStates::State;
    bool any_fallback = false;
    for (std::uint32_t i = 0; i < count; ++i) {
        std::uint64_t cur = notices.ranges[i].address;
        std::uint64_t rem = notices.ranges[i].size;
        while (rem != 0) {
            const std::uint64_t page = cur >> BufferWriteStates::PageBits;
            const std::uint64_t page_offset = cur & (BufferWriteStates::PageSize - 1);
            const std::uint64_t sub_size = (std::min)(rem, BufferWriteStates::PageSize - page_offset);
            const std::uint64_t sub_addr = cur;
            cur += sub_size;
            rem -= sub_size;

            const State state = write_states != nullptr ? write_states->Get(page) : State::Ask;
            if (state == State::Quiet) {
                if (core < counters.per_core.size()) {
                    counters.per_core[core].self_skip.fetch_add(1, std::memory_order_relaxed);
                }
            } else if (state == State::Clean && phase2b.claimed_count < PendingBufferPhase2B::MaxPages) {
                write_states->BeginClaimWindow(core, page);
                const bool claimed = write_states->ClaimInWindow(page);
                if (claimed) {
                    write_states->PublishClaim(core, page);
                }
                write_states->EndClaimWindow(core);
                if (claimed) {
                    if (core < counters.per_core.size()) {
                        counters.per_core[core].self_take.fetch_add(1, std::memory_order_relaxed);
                    }
                    phase2b.claimed_pages[phase2b.claimed_count++] = page;
                } else {
                    if (core < counters.per_core.size()) {
                        counters.per_core[core].phase2a_fallbacks.fetch_add(1, std::memory_order_relaxed);
                    }
                    collect_fallback(core, sub_addr, sub_size);
                    if (phase2b.fallback_count < PendingBufferPhase2B::MaxFallbacks) {
                        phase2b.fallback_ranges[phase2b.fallback_count++] = {sub_addr, sub_size};
                    }
                    any_fallback = true;
                }
            } else {
                if (core < counters.per_core.size()) {
                    counters.per_core[core].phase2a_fallbacks.fetch_add(1, std::memory_order_relaxed);
                }
                collect_fallback(core, sub_addr, sub_size);
                if (phase2b.fallback_count < PendingBufferPhase2B::MaxFallbacks) {
                    phase2b.fallback_ranges[phase2b.fallback_count++] = {sub_addr, sub_size};
                }
                any_fallback = true;
            }
        }
    }
    if (any_fallback) {
        fallback_published.fetch_add(1, std::memory_order_release);
    }
    return any_fallback;
}

/// Phase 2B (in CompleteCPUWrite, outside LandingWriteGate): uncaches claimed pages outside buffer_cache.mutex and
/// passes fallback subranges to a single locked metadata-finalization batch.
template <class UncachePageFn, class ApplyFallbacksLockedFn>
inline void Bw3DrainPhase2B(PendingBufferPhase2B& phase2b, UncachePageFn&& uncache_page,
                            ApplyFallbacksLockedFn&& apply_fallbacks_locked) {
    if (phase2b.Empty()) {
        return;
    }
    const std::uint32_t claimed_count = phase2b.claimed_count;
    const std::uint32_t fallback_count = phase2b.fallback_count;
    phase2b.Clear();
    for (std::uint32_t i = 0; i < claimed_count; ++i) {
        uncache_page(phase2b.claimed_pages[i]);
    }
    if (fallback_count != 0) {
        apply_fallbacks_locked(std::span<const Bw3Range>{phase2b.fallback_ranges.data(), fallback_count});
    }
}

/// Batched variant of Bw3DrainPhase2B: delivers all claimed pages in one span so callers can coalesce
/// contiguous 4 KiB pages into a single UpdatePagesCachedBatch call.
template <class UncachePagesFn, class ApplyFallbacksLockedFn>
inline void Bw3DrainPhase2BBatched(PendingBufferPhase2B& phase2b, UncachePagesFn&& uncache_pages,
                                   ApplyFallbacksLockedFn&& apply_fallbacks_locked) {
    if (phase2b.Empty()) {
        return;
    }
    const std::uint32_t claimed_count = phase2b.claimed_count;
    const std::uint32_t fallback_count = phase2b.fallback_count;
    phase2b.Clear();
    if (claimed_count != 0) {
        uncache_pages(std::span<const std::uint64_t>{phase2b.claimed_pages.data(), claimed_count});
    }
    if (fallback_count != 0) {
        apply_fallbacks_locked(std::span<const Bw3Range>{phase2b.fallback_ranges.data(), fallback_count});
    }
}

/// GPUBack (Thread E) same-list fallback consumer tracking (10.238, 10.240, 10.243).
struct Bw3ConsumerState {
    std::atomic<std::uint64_t> applied_epoch{0};

    void Clear() noexcept {
        applied_epoch.store(0, std::memory_order_relaxed);
    }

    [[nodiscard]] std::uint64_t AppliedEpoch() const noexcept {
        return applied_epoch.load(std::memory_order_relaxed);
    }

    void RaiseApplied(std::uint64_t target) noexcept {
        std::uint64_t cur = applied_epoch.load(std::memory_order_relaxed);
        while (target > cur && !applied_epoch.compare_exchange_weak(cur, target, std::memory_order_relaxed)) {
        }
    }

    /// Called by GPU::Impl::InvalidateGPUCache() with the epoch read BEFORE GatherGPUDirtyMemory.
    /// Never updates on Thread R.
    void NoteFallbacksApplied(std::uint64_t published_before_gather, bool on_render) noexcept {
        if (on_render) {
            return;
        }
        RaiseApplied(published_before_gather);
    }

    /// Public GPUBack entry check before choosing to post, lend, or run locally.
    template <class OnRenderViolation, class DrainFn>
    bool FlushPending(bool self_active, bool on_render, const std::atomic<std::uint64_t>& fallback_published,
                      Bw3SelfCounters& counters, OnRenderViolation&& on_render_violation, DrainFn&& drain) {
        if (!self_active) [[likely]] {
            return false;
        }
        if (on_render) [[unlikely]] {
            counters.render_thread_flush_violations.fetch_add(1, std::memory_order_relaxed);
            on_render_violation();
            return false;
        }
        const std::uint64_t published = fallback_published.load(std::memory_order_acquire);
        if (published == applied_epoch.load(std::memory_order_relaxed)) [[likely]] {
            return false;
        }
        counters.same_list_fallback_drains.fetch_add(1, std::memory_order_relaxed);
        drain();
        // Advance monotonically to `published` without re-reading fallback_published after the drain (10.188).
        RaiseApplied(published);
        return true;
    }
};

/// Guard for public entries that re-enter on Thread R inside LendDraw (DrawIndirect, DrawTexture, and
/// AccelerateInlineToMemory during terrain reset inside a lent Draw; 10.240 and 10.243).
template <class FlushFn>
inline void Bw3EnterReenteringConsumer(bool on_render, FlushFn&& flush) {
    if (!on_render) {
        flush();
    }
}

} // namespace VideoCommon
