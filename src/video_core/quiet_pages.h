// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// docs/draw-path-plan.md 20.1 (ID, quiet_invalidations, always on since E1-B): one bit per 4 KiB device page, "an invalidation of this
// page changes nothing in any cache" (the QUIET bit), and one ARM EPOCH. The pure part: the bitmap, the set / clear / test
// of ranges and the epoch protocol, with no cache in it, so that src/tests/video_core/quiet_pages.cpp runs THE code the
// emulator runs. Size and address space follow video_core/buffer_cache/held_write_mirror.h (34 bits, 4 KiB pages: 512 KiB).
//
// Three roles, three kinds of thread:
//   READER  (RasterizerVulkan::InnerInvalidation and AccelerateInlineToMemory, no lock): AllQuiet. All pages of every
//           range of the batch carry the bit: the caches are not told, no lock is taken. Otherwise the path of today.
//   SETTER  (the same functions, only after the path of today ran and with the locks held): e0 = Epoch(), classify the
//           pages under each cache's lock, then SetBatch(e0, ranges). SetBatch sets FIRST and compares the epoch AFTER; if
//           the epoch moved it clears what it set. Order is part of the contract.
//   ARMING SITE (every point where a cache changes state so that a later invalidation of a page would do something, under
//           the lock of that cache, in the same critical section as the change and BEFORE the cache reads guest memory for
//           its own copy): Arm / Arming. Epoch++ FIRST, then the bits of the pages are cleared.
//
// Why it is sound. A writer stores to guest memory and then tests the bit; an arming site clears the bit and then loads
// guest memory (or, for a change that reads nothing, the change is ordered by the bit: a writer that saw the bit set is
// ordered before the clear, hence before the change). Every bit and epoch operation here is std::memory_order_seq_cst and
// the reader issues a full fence before its first test: the guest store is NOT an atomic operation, and on x86 a store
// followed by a seq_cst load may still be reordered (Dekker), so without the fence both sides could miss each other. Do
// not weaken any of this. The setter's race with an arming site: Arm does epoch++ and then clears; SetBatch sets and then
// reads the epoch. Either SetBatch's read comes after the epoch++ (it sees the move and clears its own bits) or before
// it, and then the clear comes after the set (the bits go). Arm may skip a word whose bits it finds clear for the same
// reason: a set that comes after that load also comes after the epoch++, so its epoch read sees the move.
//
// Threads: the reader is any thread that invalidates, no lock; the setter and the arming sites run under the lock of
// the cache they speak for. Counters are relaxed atomics (statistics only, never read to decide).

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace VideoCommon {

class QuietPages {
public:
    static constexpr std::uint64_t PageBits = 12;
    static constexpr std::uint64_t PageSize = std::uint64_t{1} << PageBits;
    /// The device address space (host1x/gpu_device_memory_manager.h, device_virtual_bits), as held_write_mirror.h.
    static constexpr std::uint64_t AddressBits = 34;
    static constexpr std::uint64_t Pages = std::uint64_t{1} << (AddressBits - PageBits);
    static constexpr std::size_t Words = static_cast<std::size_t>(Pages / 64);

    using Range = std::pair<std::uint64_t, std::size_t>;

    /// The default seam of SetBatch and Arm: nothing.
    struct NoBetween {
        void operator()() const noexcept {}
    };

    /// What the counters held since the last Take (statistics).
    struct Stats {
        std::uint64_t bits_set{};     ///< pages whose bit SetBatch kept
        std::uint64_t bits_cleared{}; ///< bits that were set and an arming site cleared
        std::uint64_t conflicts{};    ///< SetBatch calls that found the epoch moved and took their bits back
    };

    // -----------------------------------------------------------------------------------------------------------------
    // Reader

    /// True only when EVERY page of [address, address + size) has its bit. Empty, wrapping and out-of-space ranges answer
    /// false. Any thread, no lock.
    [[nodiscard]] bool AllQuiet(std::uint64_t address, std::uint64_t size) const {
        FullFence();
        return AllQuietNoFence(address, size);
    }

    /// True only when EVERY page of EVERY range has its bit; an empty batch answers false. One fence for the batch.
    [[nodiscard]] bool AllQuiet(std::span<const Range> ranges) const {
        if (ranges.empty()) {
            return false;
        }
        FullFence();
        for (const Range& range : ranges) {
            if (!AllQuietNoFence(range.first, range.second)) {
                return false;
            }
        }
        return true;
    }

    /// AllQuiet without the fence, for a caller that issued Fence() itself (one fence for several tests), or whose stale
    /// "quiet" is caught by a later fenced test (the before-test of the texture notice, draw_shortcuts.h NoteTextureNotice).
    [[nodiscard]] bool AllQuietUnfenced(std::uint64_t address, std::uint64_t size) const {
        return AllQuietNoFence(address, size);
    }

    /// The full barrier a reader issues between its guest-memory store and its first bit test (see the file comment).
    static void Fence() noexcept {
        FullFence();
    }

    // -----------------------------------------------------------------------------------------------------------------
    // Setter

    /// The epoch to read BEFORE classifying the pages.
    [[nodiscard]] std::uint64_t Epoch() const {
        return epoch.load(std::memory_order_seq_cst);
    }

    /// Sets the bits of the pages of every range (pages found quiet by the classification that started at epoch `e0`),
    /// then compares the epoch; if it moved the bits just set are cleared. Returns true when they stay. Ranges that are
    /// empty, wrap or leave the address space set nothing. `between` runs after the bits are set and before the compare
    /// (a seam for the tests; nothing in the emulator passes one).
    template <class Between = NoBetween>
    bool SetBatch(std::uint64_t e0, std::span<const Range> ranges, Between&& between = Between{}) {
        std::uint64_t set = 0;
        for (const Range& range : ranges) {
            set += Mark(range.first, range.second);
        }
        between();
        if (epoch.load(std::memory_order_seq_cst) != e0) {
            for (const Range& range : ranges) {
                Unmark(range.first, range.second);
            }
            Add(conflicts, 1);
            return false;
        }
        Add(bits_set, set);
        return true;
    }

    // -----------------------------------------------------------------------------------------------------------------
    // Arming sites

    /// The pages [address, address + size) touches stop being quiet: epoch++ first, then their bits are cleared (past the
    /// address space the pages up to its end). `between` runs after the epoch++ and before the clear (a seam for the
    /// tests).
    template <class Between = NoBetween>
    void Arm(std::uint64_t address, std::uint64_t size, Between&& between = Between{}) {
        epoch.fetch_add(1, std::memory_order_seq_cst);
        between();
        Add(bits_cleared, Unmark(address, size));
    }

    /// Several clears under one epoch++, for a site that walks words (the tracker). Word(index, mask) is Arm for the
    /// pages of `mask` of word `index` (64 pages, aligned like the bitmap); the epoch moves once, before the first clear.
    /// A null map is an inactive site (the policy is off): every call is one test.
    class Arming {
    public:
        explicit Arming(QuietPages* pages_) : pages{pages_} {}
        [[nodiscard]] bool Active() const {
            return pages != nullptr;
        }
        void Word(std::size_t index, std::uint64_t mask) {
            if (pages == nullptr || mask == 0 || index >= Words) {
                return;
            }
            if (!bumped) {
                pages->epoch.fetch_add(1, std::memory_order_seq_cst);
                bumped = true;
            }
            Add(pages->bits_cleared, pages->UnmarkWord(index, mask));
        }

    private:
        QuietPages* pages;
        bool bumped{false};
    };

    // -----------------------------------------------------------------------------------------------------------------

    [[nodiscard]] Stats Take() {
        return {bits_set.exchange(0, std::memory_order_relaxed), bits_cleared.exchange(0, std::memory_order_relaxed),
                conflicts.exchange(0, std::memory_order_relaxed)};
    }

    /// A new emulation session, with no thread using the map.
    void Clear() {
        for (auto& word : words) {
            word.store(0, std::memory_order_seq_cst);
        }
        epoch.fetch_add(1, std::memory_order_seq_cst);
        (void)Take();
    }

    /// For tests.
    [[nodiscard]] bool Test(std::uint64_t address) const {
        const std::uint64_t page = address >> PageBits;
        return page < Pages && ((words[static_cast<std::size_t>(page / 64)].load(std::memory_order_seq_cst) >> (page % 64)) & 1) != 0;
    }
    [[nodiscard]] std::uint64_t Word(std::size_t index) const {
        return words[index].load(std::memory_order_seq_cst);
    }
    [[nodiscard]] bool AnySet(std::uint64_t address, std::uint64_t size) const {
        if (size == 0) {
            return false;
        }
        const std::uint64_t last = (std::min)((address + size - 1) >> PageBits, Pages - 1);
        for (std::uint64_t page = address >> PageBits; page <= last && page < Pages; ++page) {
            if (Test(page << PageBits)) {
                return true;
            }
        }
        return false;
    }

private:
    static void Add(std::atomic<std::uint64_t>& counter, std::uint64_t value) {
        if (value != 0) {
            counter.fetch_add(value, std::memory_order_relaxed);
        }
    }

    /// The full barrier between the guest-memory store and the first bit test. GCC's ThreadSanitizer does not model
    /// atomic_thread_fence (-Wtsan, an error under -Werror): under it a seq_cst read-modify-write stands in.
    static void FullFence() noexcept {
#if defined(__SANITIZE_THREAD__)
        thread_local std::atomic<int> stand_in{0};
        stand_in.fetch_add(0, std::memory_order_seq_cst);
#else
        std::atomic_thread_fence(std::memory_order_seq_cst);
#endif
    }

    /// `bits` pages from `first_bit` inside one word.
    static constexpr std::uint64_t RunMask(std::uint64_t first_bit, std::uint64_t bits) {
        return (~std::uint64_t{0} >> (64 - bits)) << first_bit; // bits is 1..64
    }

    [[nodiscard]] bool AllQuietNoFence(std::uint64_t address, std::uint64_t size) const {
        if (size == 0) {
            return false;
        }
        const std::uint64_t first = address >> PageBits;
        const std::uint64_t end = address + size - 1;
        if (end < address) {
            return false;
        }
        const std::uint64_t last = end >> PageBits;
        if (last >= Pages) {
            return false;
        }
        std::uint64_t page = first;
        while (page <= last) {
            const std::uint64_t first_bit = page % 64;
            const std::uint64_t bits = (std::min)(64 - first_bit, last - page + 1);
            const std::uint64_t mask = RunMask(first_bit, bits);
            if ((words[static_cast<std::size_t>(page / 64)].load(std::memory_order_seq_cst) & mask) != mask) {
                return false;
            }
            page += bits;
        }
        return true;
    }

    /// Sets every page of the range; returns the pages set. Nothing for an empty, wrapping or out-of-space range.
    std::uint64_t Mark(std::uint64_t address, std::uint64_t size) {
        if (size == 0) {
            return 0;
        }
        const std::uint64_t first = address >> PageBits;
        const std::uint64_t end = address + size - 1;
        if (end < address || (end >> PageBits) >= Pages) {
            return 0;
        }
        const std::uint64_t last = end >> PageBits;
        std::uint64_t set = 0;
        for (std::uint64_t page = first; page <= last;) {
            const std::uint64_t first_bit = page % 64;
            const std::uint64_t bits = (std::min)(64 - first_bit, last - page + 1);
            const std::uint64_t mask = RunMask(first_bit, bits);
            words[static_cast<std::size_t>(page / 64)].fetch_or(mask, std::memory_order_seq_cst);
            set += bits;
            page += bits;
        }
        return set;
    }

    /// Clears every page the range touches (clamped to the address space); returns the bits that were set.
    std::uint64_t Unmark(std::uint64_t address, std::uint64_t size) {
        if (size == 0) {
            return 0;
        }
        const std::uint64_t first = address >> PageBits;
        if (first >= Pages) {
            return 0;
        }
        const std::uint64_t end = address + size - 1;
        const std::uint64_t last = (std::min)(end < address ? ~std::uint64_t{0} >> PageBits : end >> PageBits, Pages - 1);
        std::uint64_t cleared = 0;
        for (std::uint64_t page = first; page <= last;) {
            const std::uint64_t first_bit = page % 64;
            const std::uint64_t bits = (std::min)(64 - first_bit, last - page + 1);
            cleared += UnmarkWord(static_cast<std::size_t>(page / 64), RunMask(first_bit, bits));
            page += bits;
        }
        return cleared;
    }

    /// The word is loaded first: a clear word needs no read-modify-write (see the file comment for why that is sound).
    std::uint64_t UnmarkWord(std::size_t index, std::uint64_t mask) {
        if ((words[index].load(std::memory_order_seq_cst) & mask) == 0) {
            return 0;
        }
        const std::uint64_t before = words[index].fetch_and(~mask, std::memory_order_seq_cst);
        return static_cast<std::uint64_t>(std::popcount(before & mask));
    }

    std::array<std::atomic<std::uint64_t>, Words> words{};
    /// Alone on its cache line: the arming sites bump it, the setters read it, the readers never touch it.
    alignas(64) std::atomic<std::uint64_t> epoch{0};
    std::atomic<std::uint64_t> bits_set{0};
    std::atomic<std::uint64_t> bits_cleared{0};
    std::atomic<std::uint64_t> conflicts{0};
};

/// docs/critical-path-study.md 10.126 (G1, "owners per page"): besides the general map, one QuietPages per owner whose
/// bit a later reader asks alone. Same class, same protocol, same tests; each owner map is armed by exactly the sites that
/// arm the general map for that owner, in the same call (ArmOwnerPages). The texture map is read and set by the texture
/// half of a guest write with cpu_write_texture_notice=map or verify (critical-path-study.md 10.133 T2: the reader is
/// RasterizerVulkan::OnCPUWrite and CompleteCPUWrite, the setter its locked path under the texture cache lock); the shader
/// map has no reader yet (10.130 T-B1: the shader entry arms after it reads the code).
enum class QuietOwner : std::size_t {
    Texture, ///< TextureCache: ArmQuietPages and the two Arm of RegisterImage
    Shader,  ///< ShaderCache::Register
    Count,
};
inline constexpr std::size_t QuietOwnerCount = static_cast<std::size_t>(QuietOwner::Count);

/// Arms the general map and one owner map together (either may be null: no Vulkan rasterizer). The general map first,
/// then the owner's; both run before the caller reads guest memory, which is all the protocol asks of an arming site.
inline void ArmOwnerPages(QuietPages* general, QuietPages* owner, std::uint64_t address, std::uint64_t size) {
    if (general != nullptr) {
        general->Arm(address, size);
    }
    if (owner != nullptr) {
        owner->Arm(address, size);
    }
}

/// The map of this emulation session, or null until a Vulkan rasterizer creates it (the other backends never do, and every
/// hook is one test of this pointer). Created by BeginSessionQuietPages when the rasterizer is built, before any other
/// thread can use it; never freed (512 KiB, once per process).
inline std::atomic<QuietPages*> session_quiet_pages{nullptr};

/// The index of owners: one map per QuietOwner, created and cleared with the general map (512 KiB each, never freed).
inline std::array<std::atomic<QuietPages*>, QuietOwnerCount> session_owner_quiet_pages{};

[[nodiscard]] inline QuietPages* SessionQuietPages() noexcept {
    return session_quiet_pages.load(std::memory_order_relaxed);
}

[[nodiscard]] inline QuietPages* SessionOwnerQuietPages(QuietOwner owner) noexcept {
    return session_owner_quiet_pages[static_cast<std::size_t>(owner)].load(std::memory_order_relaxed);
}

/// The arming sites of an owner: the general map and that owner's map, one call.
inline void ArmSessionQuietPages(QuietOwner owner, std::uint64_t address, std::uint64_t size) {
    ArmOwnerPages(SessionQuietPages(), SessionOwnerQuietPages(owner), address, size);
}

inline void BeginSessionQuietPages() {
    // The owner maps first, so a site that finds the general map finds its owner map too (both precede other threads).
    for (std::atomic<QuietPages*>& slot : session_owner_quiet_pages) {
        QuietPages* const owner = slot.load(std::memory_order_relaxed);
        if (owner == nullptr) {
            slot.store(new QuietPages(), std::memory_order_release);
        } else {
            owner->Clear();
        }
    }
    QuietPages* pages = session_quiet_pages.load(std::memory_order_relaxed);
    if (pages == nullptr) {
        pages = new QuietPages();
        session_quiet_pages.store(pages, std::memory_order_release);
    } else {
        pages->Clear();
    }
}

} // namespace VideoCommon
