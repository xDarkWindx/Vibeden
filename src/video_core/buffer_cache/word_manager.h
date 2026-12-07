// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <atomic>
#include <bit>
#include <limits>
#include <span>
#include <utility>
#include <vector>

#include <boost/container/small_vector.hpp>

#include "common/alignment.h"
#include "common/common_funcs.h"
#include "common/common_types.h"
#include "common/div_ceil.h"
#include "video_core/buffer_cache/buffer_write_states.h"
#include "video_core/buffer_cache/held_write_mirror.h"
#include "video_core/buffer_cache/volatile_pages.h"
#include "video_core/quiet_pages.h"
#include "video_core/host1x/gpu_device_memory_manager.h"

namespace VideoCommon {

/// docs/draw-path-plan.md 32.30 item 2 (BC-G1): the source of the managers' dirty generations. One process-wide counter,
/// so every raise gives a manager a value no manager had: a sum over a fixed set of managers only grows when one of them
/// is raised, and a manager made again never repeats an older value. Relaxed: it orders nothing.
inline std::atomic<u64> next_dirty_generation{1};

constexpr u64 PAGES_PER_WORD = 64;
constexpr u64 BYTES_PER_PAGE = Core::DEVICE_PAGESIZE;
constexpr u64 BYTES_PER_WORD = PAGES_PER_WORD * BYTES_PER_PAGE;

enum class Type {
    CPU,
    GPU,
    CachedCPU,
    Untracked,
    Preflushable,
    Max
};

/// Page untracking a thread applies itself once it drops the buffer cache's lock
/// (RasterizerVulkan::OnCPUWrite): changing a page's host protection is a system call, and every
/// other thread drawing or reading waited for it. Only untracking waits: a page protected a little
/// longer traps a write that then finds it untracked, but a page tracked late lets a write through
/// unseen.
class DeferredPageCaching {
public:
    using Ranges = std::vector<std::pair<VAddr, size_t>>;
    using Apply = void (*)(void* tracker, std::span<const std::pair<VAddr, size_t>>, s32 delta);

    void Add(void* tracker, Apply apply, std::span<const std::pair<VAddr, size_t>> ranges, s32 delta) {
        batches.push_back(Batch{tracker, apply, delta, collected.size(), ranges.size()});
        collected.insert(collected.end(), ranges.begin(), ranges.end());
    }

    void ApplyAll() {
        for (const Batch& batch : batches) {
            batch.apply(batch.tracker,
                        std::span<const std::pair<VAddr, size_t>>(collected).subspan(batch.begin,
                                                                                    batch.count),
                        batch.delta);
        }
        batches.clear();
        collected.clear();
    }

    [[nodiscard]] bool Empty() const {
        return batches.empty();
    }

private:
    struct Batch {
        void* tracker;
        Apply apply;
        s32 delta;
        size_t begin;
        size_t count;
    };
    std::vector<Batch> batches;
    Ranges collected;
};

/// Set while the calling thread collects its page tracking changes instead of applying them.
inline thread_local DeferredPageCaching* t_deferred_page_caching{};

/// docs/critical-path-study.md 10.143 (BW, the fold): while alive, the changes of the protection count that the calling
/// thread's tracker would make for pages leaving tracking (-1, the ones DeferredPageCaching collects) are dropped: the
/// -1 of a folded page was applied by the guest core that claimed it. The thread's collector is restored on exit. A +1
/// is never dropped (a fold makes none: the page is clean, so its write only takes it out of tracking).
class DropPageCountChanges {
public:
    DropPageCountChanges() : saved{t_deferred_page_caching} {
        t_deferred_page_caching = &dropped;
    }
    ~DropPageCountChanges() {
        t_deferred_page_caching = saved;
    }
    DropPageCountChanges(const DropPageCountChanges&) = delete;
    DropPageCountChanges& operator=(const DropPageCountChanges&) = delete;

private:
    DeferredPageCaching* saved;
    DeferredPageCaching dropped;
};

template <class DeviceTracker, size_t stack_words, size_t size_bytes>
struct WordManager {
    using RangeList = boost::container::small_vector<std::pair<VAddr, u64>, 16>;

    static constexpr size_t num_words = Common::DivCeil(size_bytes, BYTES_PER_WORD);

    explicit WordManager(VAddr cpu_addr_, DeviceTracker& tracker_) : tracker{&tracker_}, cpu_addr{cpu_addr_} {
        std::fill_n(heap.data() + size_t(Type::CPU) * num_words, num_words, ~u64{0});
        std::fill_n(heap.data() + size_t(Type::Untracked) * num_words, num_words, ~u64{0});
        // Clean up tailing bits
        u64 const last_word_size = size_bytes % BYTES_PER_WORD;
        u64 const last_local_page = Common::DivCeil(last_word_size, BYTES_PER_PAGE);
        u64 const shift = (PAGES_PER_WORD - last_local_page) % PAGES_PER_WORD;
        u64 const last_word = (~u64{0} << shift) >> shift;
        heap[num_words * size_t(Type::CPU) + num_words - 1] = last_word;
        heap[num_words * size_t(Type::Untracked) + num_words - 1] = last_word;
    }
    explicit WordManager() = default;

    static u64 ExtractBits(u64 word, size_t page_start, size_t page_end) {
        constexpr size_t number_bits = sizeof(u64) * 8;
        const size_t limit_page_end = number_bits - (std::min)(page_end, number_bits);
        u64 bits = (word >> page_start) << page_start;
        bits = (bits << limit_page_end) >> limit_page_end;
        return bits;
    }

    static std::pair<size_t, size_t> GetWordPage(VAddr address) {
        const size_t converted_address = size_t(address);
        const size_t word_number = converted_address / BYTES_PER_WORD;
        const size_t amount_pages = converted_address % BYTES_PER_WORD;
        return std::make_pair(word_number, amount_pages / BYTES_PER_PAGE);
    }

    template <typename Func>
    void IterateWords(size_t offset, size_t size, Func&& func) const {
        using FuncReturn = std::invoke_result_t<Func, std::size_t, u64>;
        const size_t start = size_t(std::max<s64>(s64(offset), 0LL));
        const size_t end = size_t(std::max<s64>(s64(offset + size), 0LL));
        if (!(start >= size_bytes || end <= start)) {
            auto [start_word, start_page] = GetWordPage(start);
            auto [end_word, end_page] = GetWordPage(end + BYTES_PER_PAGE - 1ULL);
            start_word = (std::min)(start_word, num_words);
            end_word = (std::min)(end_word, num_words);
            const size_t diff = end_word - start_word;
            end_word += (end_page + PAGES_PER_WORD - 1ULL) / PAGES_PER_WORD;
            end_word = (std::min)(end_word, num_words);
            end_page += diff * PAGES_PER_WORD;
            constexpr u64 base_mask{~0ULL};
            for (size_t word_index = start_word; word_index < end_word; word_index++) {
                const u64 mask = ExtractBits(base_mask, start_page, end_page);
                start_page = 0;
                end_page -= PAGES_PER_WORD;
                if constexpr (std::is_same_v<FuncReturn, bool>) { // bool return
                    if (func(word_index, mask))
                        return;
                } else {
                    func(word_index, mask);
                }
            }
        }
    }

    template <typename Func>
    void IteratePages(u64 mask, Func&& func) const {
        size_t offset = 0;
        while (mask != 0) {
            const size_t empty_bits = std::countr_zero(mask);
            offset += empty_bits;
            mask = mask >> empty_bits;

            const size_t continuous_bits = std::countr_one(mask);
            func(offset, continuous_bits);
            mask = continuous_bits < PAGES_PER_WORD ? (mask >> continuous_bits) : 0;
            offset += continuous_bits;
        }
    }

    /// docs/draw-path-plan.md 11: every change of what IsRegionModified(Type::GPU) answers goes through these two, which
    /// keep the held-write mirror (null: policy held_write_answer=lock, nothing is kept). The answer is the GPU word with
    /// the Untracked word masked out, so it turns off when the GPU word is cleared AND when a CPU enable sets Untracked
    /// bits; it may turn on again when Untracked is cleared, which the mirror does not follow (a clear bit asserts nothing).
    /// `mirror_word` is the word of the mirror (64 pages) that this manager's word `index` stands for: cpu_addr is
    /// aligned to the manager size, a multiple of BYTES_PER_WORD.
    void MirrorGpuModified(size_t index, u64 mask) const {
        static_assert(BYTES_PER_PAGE == HeldWriteMirror::PageSize && PAGES_PER_WORD == HeldWriteMirror::PagesPerWord);
        mirror->NoteGpuModified(MirrorWord(index), mask);
    }
    void MirrorNotGpuModified(size_t index, u64 mask) const {
        mirror->NoteNotGpuModified(MirrorWord(index), mask);
    }
    [[nodiscard]] size_t MirrorWord(size_t index) const {
        return size_t(cpu_addr / BYTES_PER_WORD) + index;
    }

    /// docs/draw-path-plan.md 20.1 (quiet invalidations): the pages of `mask` of word `index` are about to leave the state
    /// "ChangeRegionState(CPU, true) would change nothing" (CPU and Untracked set, CachedCPU clear). Called BEFORE the words
    /// change, with the bits it concerns under the lock of the buffer cache: the quiet bits of those pages go (epoch++ first,
    /// once per call of the site) and so, before any upload of the site reads guest memory, a later invalidation of them
    /// takes the cache lock. `arming` is null with the policy off: one test.
    void ArmQuiet(QuietPages::Arming& arming, size_t index, u64 mask) const {
        static_assert(BYTES_PER_PAGE == QuietPages::PageSize && PAGES_PER_WORD == 64);
        if (!arming.Active()) {
            return;
        }
        const std::span<const u64> cpu_words = Span(Type::CPU);
        const std::span<const u64> cached_words = Span(Type::CachedCPU);
        arming.Word(MirrorWord(index), mask & cpu_words[index] & ~cached_words[index]);
    }

    /// docs/critical-path-study.md 10.143 (BW1): the pages of [address, address + size) that lie in this manager leave
    /// their write state, before the caller changes a word or reads guest memory for them (a claimed page is folded
    /// here, so its write lands in the words first). `write_states` is null unless cpu_write_buffer_notice keeps the
    /// states: one test.
    void RevokeWriteStates(u64 address, u64 size) {
        if (write_states == nullptr) {
            return;
        }
        const u64 begin = (std::max)(address, u64{cpu_addr});
        const u64 end = (std::min)(address + size, u64{cpu_addr} + size_bytes);
        if (size != 0 && end > begin) {
            write_states->Revoke(begin, end - begin);
        }
    }

    /// The tracker's four bits for the page at `offset` from this manager's start (BW1: the facts of a release).
    void PageWordBits(u64 offset, BufferPageFacts& facts) const noexcept {
        const size_t index = size_t(offset / BYTES_PER_WORD);
        if (index >= num_words) {
            return;
        }
        const u64 bit = u64{1} << ((offset % BYTES_PER_WORD) / BYTES_PER_PAGE);
        facts.has_words = true;
        facts.cpu = (Span(Type::CPU)[index] & bit) != 0;
        facts.gpu = (Span(Type::GPU)[index] & bit) != 0;
        facts.cached = (Span(Type::CachedCPU)[index] & bit) != 0;
        facts.untracked = (Span(Type::Untracked)[index] & bit) != 0;
    }

    /// @brief Mark pages CPU-modified for a GPU engine write while leaving Untracked untouched so tracked host pages
    /// avoid an unprotect/reprotect VirtualProtect + TLB-shootdown pair on every write/draw cycle.
    /// Caller guarantees no visible GPU-modified bits overlap the range.
    void MarkWrittenTracked(u64 dirty_addr, u64 size) noexcept {
        RevokeWriteStates(dirty_addr, size);
        std::span<u64> cpu_words = Span(Type::CPU);
        std::span<u64> cached_words = Span(Type::CachedCPU);
        cpu_hint = true;
        RaiseDirtyGeneration();
        IterateWords(dirty_addr - cpu_addr, size, [&](size_t index, u64 mask) {
            cpu_words[index] |= mask;
            cached_words[index] &= ~mask;
        });
    }

    /// @brief Change the state of a range of pages
    /// @param type          Type of the page
    /// @param enable        If enabling or disabling
    /// @param dirty_addr    Base address to mark or unmark as modified
    /// @param size          Size in bytes to mark or unmark as modified
    void ChangeRegionState(Type type, bool enable, u64 dirty_addr, u64 size) noexcept {
        RevokeWriteStates(dirty_addr, size); // BW1: before any word of the pages changes
        std::span<u64> state_words = Span(type);
        [[maybe_unused]] std::span<u64> untracked_words = Span(Type::Untracked);
        [[maybe_unused]] std::span<u64> cached_words = Span(Type::CachedCPU);
        // These are the two types whose enable sets bits in the CPU or Untracked words (see cpu_hint).
        if (enable && type == Type::CPU) {
            cpu_hint = true;
            RaiseDirtyGeneration();
        }
        if (enable && type == Type::CachedCPU) {
            cpu_hint = true;
            RaiseDirtyGeneration();
        }
        RangeList ranges;
        // Quiet pages leave their state when CPU is disabled or a cached write is enabled or disabled (CachedCPU enable sets
        // the cached bit, its disable clears Untracked). Enabling CPU only makes pages quieter.
        QuietPages::Arming arming{(type == Type::CPU && !enable) || type == Type::CachedCPU ? SessionQuietPages() : nullptr};
        IterateWords(dirty_addr - cpu_addr, size, [&](size_t index, u64 mask) {
            ArmQuiet(arming, index, mask);
            if (type == Type::CPU || type == Type::CachedCPU) {
                CollectChangedRanges(!enable, index, untracked_words[index], mask, ranges);
            }
            if (mirror) {
                if (type == Type::GPU) {
                    // The GPU word is read through the Untracked word: only pages not untracked become GPU-modified.
                    if (enable) {
                        MirrorGpuModified(index, mask & ~untracked_words[index]);
                    } else {
                        MirrorNotGpuModified(index, mask);
                    }
                } else if (enable && (type == Type::CPU || type == Type::CachedCPU)) {
                    // Untracked bits are set below: those pages stop being GPU-modified.
                    MirrorNotGpuModified(index, mask);
                }
            }
            if (enable) {
                state_words[index] |= mask;
                if (type == Type::CPU || type == Type::CachedCPU)
                    untracked_words[index] |= mask;
                if (type == Type::CPU)
                    cached_words[index] &= ~mask;
            } else {
                if (type == Type::CPU)
                    cached_words[index] &= ~(state_words[index] & mask);
                state_words[index] &= ~mask;
                if (type == Type::CPU || type == Type::CachedCPU)
                    untracked_words[index] &= ~mask;
            }
        });
        if (!ranges.empty()) {
            ApplyCollectedRanges(ranges, (!enable) ? 1 : -1);
        }
    }

    /// @brief Loop over each page in the given range.
    /// Turn off those bits and notify the tracker if needed. Call the given function on each turned off range.
    /// @param type            Type of the address
    /// @param clear           Whetever to clear
    /// @param query_cpu_range Base CPU address to loop over
    /// @param size            Size in bytes of the CPU range to loop over
    /// @param func            Function to call for each turned off region
    template <typename Func>
    void ForEachModifiedRange(Type type, bool clear, VAddr query_cpu_range, s64 size, Func&& func) {
        //static_assert(type != Type::Untracked);
        // A binding can span hundreds of MiB that nobody wrote: with no CPU and no Untracked bit in the whole manager
        // the body below changes no word, emits no range and calls no tracker, so the answer is the same without the walk.
        if (clear && write_states != nullptr) {
            write_states->FoldPendingAndRange(static_cast<u64>(query_cpu_range),
                                              size > 0 ? static_cast<u64>(size) : 0);
        }
        if (clear && type == Type::CPU && !cpu_hint) {
            return;
        }
        std::span<u64> state_words = Span(type);
        std::span<u64> untracked_words = Span(Type::Untracked);
        std::span<u64> cached_words = Span(Type::CachedCPU);
        size_t const offset = query_cpu_range - cpu_addr;
        bool pending = false;
        size_t pending_offset{};
        size_t pending_pointer{};
        const auto release = [&]() {
            func(cpu_addr + pending_offset * BYTES_PER_PAGE,
                 (pending_pointer - pending_offset) * BYTES_PER_PAGE);
        };
        RangeList ranges;
        // docs/draw-path-plan.md 20.1: clearing CPU or CachedCPU takes pages out of the quiet state, and `func` below reads
        // guest memory for them: the arming of a word comes before any call of `func` for its pages.
        QuietPages::Arming arming{clear && (type == Type::CPU || type == Type::CachedCPU) ? SessionQuietPages() : nullptr};
        // EDEN_VOLATILE_PAGES=1 (critical-path-study.md 10.113, experiment; null with the key off): the volatile pages of
        // an upload are uploaded but keep their CPU and Untracked bits, so they are never tracked (protected) again here.
        VolatilePages* const volatile_pages = clear && type == Type::CPU ? SessionVolatilePages() : nullptr;
        std::int64_t volatile_now = 0;
        bool kept_any = false;
        IterateWords(offset, size, [&](size_t index, u64 mask) {
            if (type == Type::GPU)
                mask &= ~untracked_words[index];
            ArmQuiet(arming, index, mask);
            const u64 word = state_words[index] & mask;
            if (clear) {
                if (mirror && type == Type::GPU) {
                    MirrorNotGpuModified(index, mask);
                }
                // A page whose raw GPU bit is set (the GPU wrote it since it became volatile, masked by Untracked) is
                // cleared as before, which makes that GPU bit visible again.
                const u64 keep = volatile_pages != nullptr
                                     ? volatile_pages->KeepMask(MirrorWord(index) * PAGES_PER_WORD,
                                                                word & ~Span(Type::GPU)[index], volatile_now)
                                     : 0;
                kept_any |= keep != 0;
                const u64 clear_mask = mask & ~keep;
                if (write_states != nullptr) {
                    const u64 untracked = (type == Type::CPU || type == Type::CachedCPU)
                                              ? untracked_words[index] & clear_mask
                                              : 0;
                    const u64 changed = (word & ~keep) | untracked;
                    IteratePages(changed, [&](size_t page, size_t count) {
                        RevokeWriteStates(cpu_addr + (index * PAGES_PER_WORD + page) * BYTES_PER_PAGE,
                                          count * BYTES_PER_PAGE);
                    });
                }
                if (type == Type::CPU || type == Type::CachedCPU) {
                    CollectChangedRanges(true, index, untracked_words[index], clear_mask, ranges);
                }
                state_words[index] &= ~clear_mask;
                if (type == Type::CPU || type == Type::CachedCPU)
                    untracked_words[index] &= ~clear_mask;
                if (type == Type::CPU)
                    cached_words[index] &= ~(word & ~keep);
            }
            const size_t base_offset = index * PAGES_PER_WORD;
            IteratePages(word, [&](size_t pages_offset, size_t pages_size) {
                if (!pending) {
                    pending_offset = base_offset + pages_offset;
                    pending_pointer = base_offset + pages_offset + pages_size;
                    pending = true;
                } else if (pending_pointer == base_offset + pages_offset) {
                    pending_pointer += pages_size;
                } else {
                    func(cpu_addr + pending_offset * BYTES_PER_PAGE, (pending_pointer - pending_offset) * BYTES_PER_PAGE);
                    pending_offset = base_offset + pages_offset;
                    pending_pointer = base_offset + pages_offset + pages_size;
                }
            });
        });
        if (pending) {
            release();
        }
        if (!ranges.empty()) {
            ApplyCollectedRanges(ranges, 1);
        }
        if (kept_any) {
            // BC-G1: a sync memo stores "clean" only when the generation did not move during the sync; the kept pages are
            // still CPU-modified and the guest rewrites them unseen, so the memo must never take this range as clean.
            RaiseDirtyGeneration();
            volatile_pages->MaybeReport(volatile_now);
        }
        if (clear && type == Type::CPU) {
            // The only place the hint is lowered. Every word of the manager, not only the queried ones: the hint
            // speaks for the whole manager.
            u64 any = 0;
            for (size_t index = 0; index < num_words; ++index) {
                any |= state_words[index];
                any |= untracked_words[index];
            }
            cpu_hint = any != 0;
        }
    }

    /// @brief Returns true when a region has been modified
    /// @param type   Type of region
    /// @param offset Offset in bytes from the start of the buffer
    /// @param size   Size in bytes of the region to query for modifications
    [[nodiscard]] bool IsRegionModified(Type type, u64 offset, u64 size) const noexcept {
        //static_assert(type != Type::Untracked);
        const std::span<const u64> state_words = Span(type);
        const std::span<const u64> untracked_words = Span(Type::Untracked);
        bool result = false;
        IterateWords(offset, size, [&](size_t index, u64 mask) {
            if (type == Type::GPU)
                mask &= ~untracked_words[index];
            return (state_words[index] & mask) != 0 ? (result = true) : false;
        });
        return result;
    }

    /// @brief Exact O(1) check that ForEachModifiedRange(Type::CPU, true, ...) over [offset, offset + size) is a
    /// complete no-op (no CPU and no Untracked bits set on any covered page).
    [[nodiscard]] bool IsRangeCpuClean(u64 offset, u64 size) const noexcept {
        if (!cpu_hint) [[likely]] {
            return true;
        }
        const std::span<const u64> cpu_words = Span(Type::CPU);
        const std::span<const u64> untracked_words = Span(Type::Untracked);
        bool clean = true;
        IterateWords(offset, size, [&](size_t index, u64 mask) {
            if (((cpu_words[index] | untracked_words[index]) & mask) != 0) {
                clean = false;
                return true;
            }
            return false;
        });
        return clean;
    }

    /// @brief True when ChangeRegionState(CPU, true, ...) over the region would change nothing: every page already has
    /// its CPU and Untracked bits set and no CachedCPU bit (docs/draw-path-plan.md 18.2 item 5, statistics only).
    [[nodiscard]] bool IsCpuWriteQuiet(u64 offset, u64 size) const noexcept {
        const std::span<const u64> cpu_words = Span(Type::CPU);
        const std::span<const u64> untracked_words = Span(Type::Untracked);
        const std::span<const u64> cached_words = Span(Type::CachedCPU);
        bool quiet = true;
        IterateWords(offset, size, [&](size_t index, u64 mask) {
            if ((cpu_words[index] & mask) != mask || (untracked_words[index] & mask) != mask ||
                (cached_words[index] & mask) != 0) {
                quiet = false;
            }
            return !quiet;
        });
        return quiet;
    }

    /// @brief True when an engine write via MarkWrittenTracked would change nothing: CPU set, CachedCPU clear.
    [[nodiscard]] bool IsEngineWriteQuiet(u64 offset, u64 size) const noexcept {
        const std::span<const u64> cpu_words = Span(Type::CPU);
        const std::span<const u64> cached_words = Span(Type::CachedCPU);
        bool quiet = true;
        IterateWords(offset, size, [&](size_t index, u64 mask) {
            if ((cpu_words[index] & mask) != mask || (cached_words[index] & mask) != 0) {
                quiet = false;
            }
            return !quiet;
        });
        return quiet;
    }

    /// @brief Returns a begin end pair with the inclusive modified region
    /// @param offset Offset in bytes from the start of the buffer
    /// @param size   Size in bytes of the region to query for modifications
    [[nodiscard]] std::pair<u64, u64> ModifiedRegion(Type type, u64 offset, u64 size) const noexcept {
        //static_assert(type != Type::Untracked);
        const std::span<const u64> state_words = Span(type);
        const std::span<const u64> untracked_words = Span(Type::Untracked);
        u64 begin = (std::numeric_limits<u64>::max)(), end = 0;
        IterateWords(offset, size, [&](size_t index, u64 mask) {
            if (type == Type::GPU)
                mask &= ~untracked_words[index];
            const u64 word = state_words[index] & mask;
            if (word != 0) {
                const u64 local_page_begin = std::countr_zero(word);
                const u64 local_page_end = PAGES_PER_WORD - std::countl_zero(word);
                const u64 page_index = index * PAGES_PER_WORD;
                begin = (std::min)(begin, page_index + local_page_begin);
                end = page_index + local_page_end;
            }
        });
        return begin < end ? std::make_pair<u64, u64>(begin * BYTES_PER_PAGE, end * BYTES_PER_PAGE)
            : std::make_pair<u64, u64>(0, 0);
    }

    void FlushCachedWrites() noexcept {
        RevokeWriteStates(cpu_addr, size_bytes); // BW1: the whole manager, before its cached bits move
        cpu_hint = true; // the cached bits move into the CPU and Untracked words below
        RaiseDirtyGeneration();
        auto const cached_words = Span(Type::CachedCPU);
        auto const untracked_words = Span(Type::Untracked);
        auto const cpu_words = Span(Type::CPU);
        RangeList ranges;
        for (u64 word_index = 0; word_index < num_words; ++word_index) {
            const u64 cached_bits = cached_words[word_index];
            if (mirror) {
                // The cached bits join Untracked below: those pages stop being GPU-modified.
                MirrorNotGpuModified(word_index, cached_bits);
            }
            CollectChangedRanges(false, word_index, untracked_words[word_index], cached_bits, ranges);
            untracked_words[word_index] |= cached_bits;
            cpu_words[word_index] |= cached_bits;
            cached_words[word_index] = 0;
        }
        if (!ranges.empty()) {
            ApplyCollectedRanges(ranges, -1);
        }
    }

    /// @brief Notify tracker about changes in the CPU tracking state of a word in the buffer
    /// @param add_to_tracker If add to tracker (selects changed bits)
    /// @param word_index     Index to the word to notify to the tracker
    /// @param current_bits   Current state of the word
    /// @param new_bits       New state of the word
    /// @tparam add_to_tracker True when the tracker should start tracking the new pages
    void CollectChangedRanges(bool add_to_tracker, u64 word_index, u64 current_bits, u64 new_bits, RangeList& out_ranges) const {
        u64 changed_bits = (add_to_tracker ? current_bits : ~current_bits) & new_bits;
        VAddr addr = cpu_addr + word_index * BYTES_PER_WORD;
        IteratePages(changed_bits, [&](size_t offset, size_t size) {
            out_ranges.emplace_back(addr + offset * BYTES_PER_PAGE, size * BYTES_PER_PAGE);
        });
    }

    void ApplyCollectedRanges(RangeList& ranges, int delta) const {
        if (ranges.empty())
            return;
        const auto by_address = [](const auto& a, const auto& b) { return a.first < b.first; };
        if (!std::is_sorted(ranges.begin(), ranges.end(), by_address)) {
            std::sort(ranges.begin(), ranges.end(), by_address);
        }
        // Coalesce adjacent/contiguous ranges
        boost::container::small_vector<std::pair<VAddr, size_t>, 16> coalesced;
        VAddr cur_addr = ranges[0].first;
        size_t cur_size = static_cast<size_t>(ranges[0].second);
        for (size_t i = 1; i < ranges.size(); ++i) {
            if (cur_addr + cur_size == ranges[i].first) {
                cur_size += static_cast<size_t>(ranges[i].second);
            } else {
                coalesced.emplace_back(cur_addr, cur_size);
                cur_addr = ranges[i].first;
                cur_size = static_cast<size_t>(ranges[i].second);
            }
        }
        coalesced.emplace_back(cur_addr, cur_size);
        if (write_states != nullptr) {
            // BW1: pages reprotected (+1) or dirtied (-1) in this take are classified at the lock's outermost release.
            for (const auto& [changed_addr, changed_size] : coalesced) {
                write_states->NoteChanged(changed_addr, changed_size);
            }
        }
        const std::span<const std::pair<VAddr, size_t>> coalesced_span(coalesced.data(), coalesced.size());
        if (t_deferred_page_caching != nullptr && delta < 0) {
            t_deferred_page_caching->Add(
                tracker,
                [](void* t, std::span<const std::pair<VAddr, size_t>> batch, s32 d) {
                    static_cast<DeviceTracker*>(t)->UpdatePagesCachedBatch(batch, d);
                },
                coalesced_span, delta);
        } else {
            // Use batch API to reduce lock acquisitions and contention.
            tracker->UpdatePagesCachedBatch(coalesced_span, delta);
        }
        ranges.clear();
    }

    /// @brief Notify tracker about changes in the CPU tracking state of a word in the buffer
    /// @param add_to_tracker True when the tracker should start tracking the new pages
    /// @param word_index   Index to the word to notify to the tracker
    /// @param current_bits Current state of the word
    /// @param new_bits     New state of the word
    void NotifyRasterizer(bool add_to_tracker, u64 word_index, u64 current_bits, u64 new_bits) const {
        u64 changed_bits = (add_to_tracker ? current_bits : ~current_bits) & new_bits;
        VAddr addr = cpu_addr + word_index * BYTES_PER_WORD;
        IteratePages(changed_bits, [&](size_t offset, size_t size) {
            tracker->UpdatePagesCachedCount(addr + offset * BYTES_PER_PAGE, size * BYTES_PER_PAGE, add_to_tracker ? 1 : -1);
        });
    }

    std::span<u64> Span(Type type) noexcept {
        return std::span<u64>(heap.data() + num_words * size_t(type), num_words);
    }

    std::span<const u64> Span(Type type) const noexcept {
        return std::span<const u64>(heap.data() + num_words * size_t(type), num_words);
    }

    std::array<u64, size_t(Type::Max) * num_words> heap = {};
    DeviceTracker* tracker = nullptr;
    VAddr cpu_addr = 0;
    /// False only when every CPU word and every Untracked word of this manager is zero; true promises nothing.
    /// Raised wherever a bit of those words can be set (ChangeRegionState enabling CPU or CachedCPU,
    /// FlushCachedWrites), lowered only at the end of ForEachModifiedRange(CPU, clear), which is also its only reader.
    /// Same synchronisation as the words. docs/gpu-contract-inventory.md, 7.9.11 (E1-A).
    bool cpu_hint = true;
    /// BC-G1: raised (from next_dirty_generation) at the three sites that raise cpu_hint, i.e. wherever a CPU or Untracked
    /// bit can be set; never lowered. Equal values at two moments mean no such bit was set between them.
    u64 dirty_gen = next_dirty_generation.fetch_add(1, std::memory_order_relaxed);
    void RaiseDirtyGeneration() noexcept {
        dirty_gen = next_dirty_generation.fetch_add(1, std::memory_order_relaxed);
    }
    /// The held-write mirror (docs/draw-path-plan.md 11), or null. Set by MemoryTrackerBase::SetHeldMirror; written
    /// under the same synchronisation as the words.
    HeldWriteMirror* mirror = nullptr;
    /// docs/critical-path-study.md 10.143 (BW1): the holder of the write states, or null (nothing is kept). Set by
    /// MemoryTrackerBase::SetWriteStateKeeper; used under the same synchronisation as the words.
    BufferWriteStateKeeper* write_states = nullptr;
};

} // namespace VideoCommon
