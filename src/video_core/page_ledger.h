// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// docs/critical-path-study.md 10.140 (U1): the page ledger, the one owner of the per-page structures of an emulation
// session. Before it each structure was created and cleared by a different mechanism (a lazy global in quiet_pages.h, two
// function statics in gpu_written_pages.h, a member of the buffer cache, a member of the rasterizer's posted draws), so a
// later consumer had no single place to ask "who keeps state about this page". U1 only moves ownership: every part is
// the instance of today, with its class, its protocol and its writers unchanged, and the session accessors of today
// (SessionQuietPages, SessionOwnerQuietPages, SessionGpuWrittenPages, SessionGpuReachPages, the render_pages hook, the
// buffer cache's held_write_mirror) answer the ledger's part with the same signature.
// U2 adds the ledger's second part, the pending position (PendingPositions), written next to the render marks it will
// replace as an answer (U4); nothing in the emulator reads it yet.
// U3 adds the mirror owner "live image" (LiveImagePages, LiveImage::Retire): a page with an image registered now, which
// hands the page to the pending position when its last image leaves. The texture cache writes it (LiveImage::Arrive and
// Leave, under its lock); nothing in the emulator reads it yet (the consumers are U4's).
// UB1 (10.145) adds the owner "uniform keep" (UniformKeepPages): the pages of the buffer cache's live uniform keeps, with
// the slots of each, made only when the buffer cache is built with uniform_keep_index other than sweep.
// U4 (10.153) adds the first reader: the policy render_marks (RenderMarks), with which the back's stream-write guard asks
// the live image and the pending position instead of the sticky marks; the owner "active report" (ActiveReportPages, the
// query cache's reports made and not landed, 10.147 U4-B2); the retire epoch (RetireEpoch), the key of the back's render
// target memo; and, under render_marks=verify only, the registration shadow (CreateRegistrationShadow).
//
// One begin per session: SessionLifecycle::Reset (Load, control thread, before the kernel, the GPU or any thread of the
// session exists) calls BeginSession, which clears every part that exists and drops the render marks. The parts whose
// existence depends on the backend, a policy or the device are handed out where they were created before, at the same
// moment, so a reader finds null exactly where it did: the quiet maps when the Vulkan rasterizer is built (PublishQuiet),
// the mirror when the buffer cache is built with held_write_answer=mirror (AttachHeldWriteMirror), the uniform keep owner
// when it is built with uniform_keep_index other than sweep (AttachUniformKeepPages), the render marks when
// the render thread starts (CreateRenderMarks). A part handed out a second time with no BeginSession in between (only
// when Reset was refused: a Load over a running session, a counted violation) is cleared by that hand-out, as its
// creator did before; counted in CreatorClears().
//
// Threads: every member function runs on the control thread while no other thread of the session exists (Reset, the
// renderer's construction); the parts keep their own protocols for the threads that use them. The exceptions are the
// retire position's source (SetRetireSource, RetirePosition) and the retire epoch (RetireEpoch, RetireEpochCounter),
// atomics any thread reads. Pure (standard library and
// the part headers); the tests are src/tests/video_core/page_ledger.cpp (frame-stats-harness).
//
// Include order: gpu_written_pages.h and quiet_pages.h include this header at their END, so that every file that reads
// their session accessors keeps compiling unchanged. This header therefore never includes held_write_mirror.h (reached
// from gpu_written_list.h -> gpu_written_pages.h -> here, it would be read before gpu_written_list.h is complete): the
// ledger holds the mirror by pointer, AttachHeldWriteMirror is a template instantiated only by its caller, which has the
// whole class, and it leaves BeginSession the clear to run.

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <type_traits>
#include <vector>

#include "common/scope_exit.h"
#include "video_core/gpu_written_pages.h"
#include "video_core/quiet_pages.h"
#include "video_core/render_pages.h"
#include "video_core/session_lifecycle.h"

namespace VideoCommon {

class HeldWriteMirror; // video_core/buffer_cache/held_write_mirror.h

/// docs/critical-path-study.md 10.140 (U2): the ledger's second part, the pending position. Per device page of 4 KiB, the
/// newest packet already posted (or about to be: a carried report rides in Posted() + 1) that may read or write the page
/// on R. It only grows, by the serial maximum of render_pages.h (RaiseSerial): a packet number truncated to 32 bits.
///
/// Writers: E at a post, where it marks a pool, a render target, a counter report or a blit surface (the marks stay; U2
/// adds no reader in the emulator: the consumers are U4's). U3 adds R when it takes an image away; the maximum makes the
/// two writers' order irrelevant. Readers: any thread, PendingUpTo, with the reference it waits from (Played()).
///
/// 10.163 (U4): the position does not say which use raised it, so each page also keeps a sticky kind (PendingKind: pool,
/// render target, report, blit, retired image), set in the same step that raises the position. "A pending use of kind
/// K" is kind(P) has K and position(P) after the reference; the kind only over-states (a page that once held a pool and
/// now holds a report waits for both), never frees a page earlier than the position alone. The kind is set before the
/// position, and both are published the same way (the post that follows; for a retire, the live bit's release).
///
/// Memory: 2^22 pages for the 34-bit device space would be 16 MiB of u32. The table is split into chunks of
/// kChunkPages positions and kinds (5 KiB), made the first time a write reaches them: an untouched chunk costs a
/// null pointer (4096 of them, 32 KiB) and reads as no position. A chunk is published by a compare-exchange
/// (acq_rel: its zeroed positions are seen before it) and the loser frees its own; chunks live until the part is freed
/// (BeginSession, when no reader is left).
/// The uses a pending position may stand for (PendingPositions, 10.163 U4), a mask.
namespace PendingKind {
inline constexpr std::uint8_t Pool = 1;         ///< a descriptor pool (TIC or TSC) a posted draw reads, a kept pool's last use
inline constexpr std::uint8_t RenderTarget = 2; ///< a render target a posted draw or clear writes
inline constexpr std::uint8_t Report = 4;       ///< a counter report a posted packet registers and writes
inline constexpr std::uint8_t Blit = 8;         ///< a surface of a posted copy (source or destination)
inline constexpr std::uint8_t Image = 16;       ///< a page whose last image left (the retire position, LiveImage::Retire)
inline constexpr std::uint8_t All = 31;
} // namespace PendingKind

class PendingPositions {
public:
    static constexpr std::size_t kChunkPages = 1024;

    explicit PendingPositions(std::size_t address_bits = RenderPages::kAddressBits)
        : pages{std::size_t{1} << (address_bits - RenderPages::kPageBits)},
          chunks((pages + kChunkPages - 1) / kChunkPages) {}
    PendingPositions(const PendingPositions&) = delete;
    PendingPositions& operator=(const PendingPositions&) = delete;
    ~PendingPositions() {
        for (std::atomic<Chunk*>& chunk : chunks) {
            delete chunk.load(std::memory_order_relaxed);
        }
    }

    /// A writer: every page of [address, address + size) is pending until at least `packet`, for a use of `kinds`
    /// (PendingKind). Pages past the space: none. The kind first (a load, and a fetch_or only for a bit not set yet: the
    /// kinds only grow), then the position.
    void Raise(std::uint64_t address, std::uint64_t size, std::uint64_t packet, std::uint8_t kinds) {
        ForEachChunkRun(address, size, [&](std::size_t chunk_index, std::size_t first, std::size_t last) {
            Chunk* const chunk = TakeChunk(chunk_index);
            for (std::size_t page = first; page <= last; ++page) {
                std::atomic<std::uint8_t>& kind = chunk->kinds[page % kChunkPages];
                if ((kind.load(std::memory_order_relaxed) & kinds) != kinds) {
                    kind.fetch_or(kinds, std::memory_order_relaxed);
                }
                (void)RenderPages::RaiseSerial(chunk->positions[page % kChunkPages], packet);
            }
        });
    }

    /// Any thread: the newest position of the range still after `played` (a packet R has not played yet), or 0 when
    /// none is. A position above Posted() names a packet not posted yet (a carried report): the caller posts before it
    /// waits. `kinds` (10.163 U4): only the pages whose sticky kind has one of them count; All reads every page.
    [[nodiscard]] std::uint64_t PendingUpTo(std::uint64_t address, std::uint64_t size, std::uint64_t played,
                                            std::uint8_t kinds = PendingKind::All) const {
        std::uint64_t newest = 0;
        ForEachChunkRun(address, size, [&](std::size_t chunk_index, std::size_t first, std::size_t last) {
            const Chunk* const chunk = chunks[chunk_index].load(std::memory_order_acquire);
            if (chunk == nullptr) {
                return; // never written: no position
            }
            for (std::size_t page = first; page <= last; ++page) {
                if (kinds != PendingKind::All &&
                    (chunk->kinds[page % kChunkPages].load(std::memory_order_relaxed) & kinds) == 0) {
                    continue; // no use of these kinds ever raised the page
                }
                const std::uint32_t distance =
                    RenderPages::SerialDistance(chunk->positions[page % kChunkPages].load(std::memory_order_relaxed), played);
                if (distance > RenderPages::kSerialWindow) {
                    continue; // before the reference, or dormant from a past turn of the u32
                }
                const std::uint64_t position = played + distance;
                if (position > played && position > newest) {
                    newest = position;
                }
            }
        });
        return newest;
    }

    /// Any thread: whether a page of the range ever took a use of `kinds` (the sticky kind alone, whatever its position).
    [[nodiscard]] bool HasKind(std::uint64_t address, std::uint64_t size, std::uint8_t kinds) const {
        bool found = false;
        ForEachChunkRun(address, size, [&](std::size_t chunk_index, std::size_t first, std::size_t last) {
            const Chunk* const chunk = chunks[chunk_index].load(std::memory_order_acquire);
            for (std::size_t page = first; chunk != nullptr && !found && page <= last; ++page) {
                found = (chunk->kinds[page % kChunkPages].load(std::memory_order_relaxed) & kinds) != 0;
            }
        });
        return found;
    }

    /// Chunks made so far (each 4 KiB of positions and 1 KiB of kinds); what the part occupies past its pointer table.
    [[nodiscard]] std::uint64_t ChunksMade() const noexcept {
        return chunks_made.load(std::memory_order_relaxed);
    }

private:
    struct Chunk {
        std::array<std::atomic<std::uint32_t>, kChunkPages> positions{};
        std::array<std::atomic<std::uint8_t>, kChunkPages> kinds{};
    };

    Chunk* TakeChunk(std::size_t chunk_number) {
        Chunk* chunk = chunks[chunk_number].load(std::memory_order_acquire);
        if (chunk != nullptr) {
            return chunk;
        }
        Chunk* const fresh = new Chunk{};
        if (chunks[chunk_number].compare_exchange_strong(chunk, fresh, std::memory_order_acq_rel, std::memory_order_acquire)) {
            chunks_made.fetch_add(1, std::memory_order_relaxed);
            return fresh;
        }
        delete fresh; // another writer made it first
        return chunk;
    }

    /// Calls `visit(chunk, first_page, last_page)` for each run of the range's pages inside one chunk. Out of the space:
    /// none.
    template <class Visit>
    void ForEachChunkRun(std::uint64_t address, std::uint64_t size, Visit&& visit) const {
        if (size == 0) {
            return;
        }
        const std::uint64_t first = address >> RenderPages::kPageBits;
        if (first >= pages) {
            return;
        }
        const std::uint64_t last = (std::min)((address + size - 1) >> RenderPages::kPageBits, std::uint64_t{pages - 1});
        for (std::uint64_t page = first; page <= last;) {
            const std::uint64_t chunk_index = page / kChunkPages;
            const std::uint64_t run_end = (std::min)(last, (chunk_index + 1) * kChunkPages - 1);
            visit(static_cast<std::size_t>(chunk_index), static_cast<std::size_t>(page), static_cast<std::size_t>(run_end));
            page = run_end + 1;
        }
    }

    std::size_t pages;
    std::vector<std::atomic<Chunk*>> chunks;
    std::atomic<std::uint64_t> chunks_made{};
};

/// docs/critical-path-study.md 10.140 (U3): the mirror owner "live image". Per device page of 4 KiB, one bit: an image
/// of the texture cache is registered over the page now. Unlike the sticky image mark of render_pages.h, it goes off when
/// the page's last image leaves, and the page's pending position then holds the guard (LiveImage::Retire).
///
/// Writer: one at a time, whoever holds the texture cache's lock. Readers: any thread (U4's consumers), in this order:
/// the live bit first, then the pending position. A clear is a release and a read an acquire, so a reader that sees a
/// bit gone also sees the position raised before it went (Retire raises first).
///
/// Memory: 2^22 pages of the 34-bit device space, one bit each: 512 KiB, made with the render marks.
class LiveImagePages {
public:
    explicit LiveImagePages(std::size_t address_bits = RenderPages::kAddressBits)
        : pages{std::size_t{1} << (address_bits - RenderPages::kPageBits)}, words(pages / 64 + 1) {}
    LiveImagePages(const LiveImagePages&) = delete;
    LiveImagePages& operator=(const LiveImagePages&) = delete;

    /// The writer: every page of [address, address + size) holds an image now. Pages past the space: none.
    void Set(std::uint64_t address, std::uint64_t size) {
        if (size == 0) {
            return;
        }
        ForEachWord(address >> RenderPages::kPageBits, (address + size - 1) >> RenderPages::kPageBits,
                    [](std::atomic<std::uint64_t>& word, std::uint64_t mask) {
                        word.fetch_or(mask, std::memory_order_relaxed);
                    });
    }
    /// The writer: pages [first_page, last_page] hold no image any more. Release: the position raised before is seen by
    /// a reader that sees the bit gone.
    void ClearPages(std::uint64_t first_page, std::uint64_t last_page) noexcept {
        ForEachWord(first_page, last_page, [](std::atomic<std::uint64_t>& word, std::uint64_t mask) {
            word.fetch_and(~mask, std::memory_order_release);
        });
    }
    /// Any thread: whether a page of [address, address + size) holds an image now.
    [[nodiscard]] bool Any(std::uint64_t address, std::uint64_t size) const {
        if (size == 0) {
            return false;
        }
        bool any = false;
        ForEachWord(address >> RenderPages::kPageBits, (address + size - 1) >> RenderPages::kPageBits,
                    [&any](std::atomic<std::uint64_t>& word, std::uint64_t mask) {
                        any = any || (word.load(std::memory_order_acquire) & mask) != 0;
                    });
        return any;
    }

    /// A memo may skip a pending position only if the whole range is protected by live images.
    [[nodiscard]] bool All(std::uint64_t address, std::uint64_t size) const noexcept {
        const std::uint64_t end = address + size - 1;
        if (size == 0 || end < address || (end >> RenderPages::kPageBits) >= pages) {
            return false;
        }
        bool all = true;
        ForEachWord(address >> RenderPages::kPageBits, end >> RenderPages::kPageBits,
                    [&all](const std::atomic<std::uint64_t>& word, std::uint64_t mask) {
                        all = all && (word.load(std::memory_order_acquire) & mask) == mask;
                    });
        return all;
    }

private:
    /// Calls `visit(word, mask)` for each word of the bits of pages [first, last], clipped to the space.
    template <class Visit>
    void ForEachWord(std::uint64_t first, std::uint64_t last, Visit&& visit) const {
        if (first >= pages || first > last) {
            return;
        }
        last = (std::min)(last, std::uint64_t{pages - 1});
        for (std::uint64_t page = first; page <= last;) {
            const std::uint64_t word_end = (std::min)(last, page | 63);
            const std::uint64_t bits = word_end - page + 1;
            const std::uint64_t mask = (bits == 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << bits) - 1) << (page % 64);
            visit(words[static_cast<std::size_t>(page / 64)], mask);
            page = word_end + 1;
        }
    }

    std::size_t pages;
    mutable std::vector<std::atomic<std::uint64_t>> words; ///< mutable: one walker for the writer and the readers
};

/// docs/critical-path-study.md 10.140 (U3) with 10.142 (U3-B1): the pure decisions of the live image, for the texture
/// cache's register and unregister paths, over a writer (`sink`) the tests replace.
namespace LiveImage {

/// A device range: an image's contiguous range, a sparse segment, a view of the texture cache's table.
struct Range {
    std::uint64_t address{};
    std::uint64_t size{};
};
/// Pages [first, last] of 4 KiB.
struct PageRun {
    std::uint64_t first{};
    std::uint64_t last{};
};

/// The pages a non-empty range touches, partly or wholly.
[[nodiscard]] constexpr PageRun PagesTouched(const Range& range) noexcept {
    return PageRun{range.address >> RenderPages::kPageBits, (range.address + range.size - 1) >> RenderPages::kPageBits};
}

/// The ranges that hold an image's pages: from its device address for a plain image; each segment for a sparse one,
/// whose segments translate one by one to unrelated device pages. 10.140 found the sticky mark taking the contiguous
/// range from the first segment, which leaves every later segment out of the guard.
template <class Visit>
void ForEachImageRange(const Range& contiguous, bool sparse, std::span<const Range> segments, Visit&& visit) {
    if (!sparse) {
        visit(contiguous);
        return;
    }
    for (const Range& segment : segments) {
        visit(segment);
    }
}

/// The decision "this page is left with no image": calls `visit(run)` for each run of pages of `leaving` that no range
/// of `staying` nor of `incoming` touches, ascending within a leaving range. A view that touches any byte of a page
/// covers the page: a write at page granularity reaches that view too. `staying` is every other view the texture
/// cache's table lists in the buckets of the leaving ranges (the table is by 1 MiB, YUZU_PAGEBITS 20: a neighbour in the
/// same bucket and a view listed in two buckets both come in; a duplicate is harmless). `scratch` is reused across calls.
/// Leaving ranges that overlap (a sparse image whose segments alias a page) visit the page once per range: a second
/// raise and clear change nothing.
template <class Visit>
void ForEachUncoveredRun(std::span<const Range> leaving, std::span<const Range> staying, std::span<const Range> incoming,
                         std::vector<PageRun>& scratch, Visit&& visit) {
    scratch.clear();
    for (const Range& range : staying) {
        if (range.size != 0) {
            scratch.push_back(PagesTouched(range));
        }
    }
    for (const Range& range : incoming) {
        if (range.size != 0) {
            scratch.push_back(PagesTouched(range));
        }
    }
    std::sort(scratch.begin(), scratch.end(), [](const PageRun& a, const PageRun& b) { return a.first < b.first; });
    std::size_t merged = 0;
    for (std::size_t i = 0; i < scratch.size(); ++i) {
        if (merged != 0 && scratch[i].first <= scratch[merged - 1].last + 1) {
            scratch[merged - 1].last = (std::max)(scratch[merged - 1].last, scratch[i].last);
        } else {
            scratch[merged++] = scratch[i];
        }
    }
    scratch.resize(merged);
    for (const Range& range : leaving) {
        if (range.size == 0) {
            continue;
        }
        const PageRun pages = PagesTouched(range);
        std::uint64_t cursor = pages.first;
        auto covering = std::lower_bound(scratch.begin(), scratch.end(), pages.first,
                                         [](const PageRun& run, std::uint64_t page) { return run.last < page; });
        for (; covering != scratch.end() && covering->first <= pages.last; ++covering) {
            if (covering->first > cursor) {
                visit(PageRun{cursor, covering->first - 1});
            }
            cursor = (std::max)(cursor, covering->last + 1);
        }
        if (cursor <= pages.last) {
            visit(PageRun{cursor, pages.last});
        }
    }
}

/// The writer's steps when images leave, in this order (the caller holds the texture cache's lock):
///  1. the incoming image's ranges go live (a swap: the image that replaces the leaving ones, not in the cache's table
///     yet), so a reader never finds its pages with no image while the swap runs;
///  2. for each page left with no image (ForEachUncoveredRun; the incoming ranges count as staying), the pending
///     position takes `position` first and the live bit goes off after: a packet already posted may re-create an image
///     there and read the memory, so the guard passes from the bit to the position with no gap. 10.142 U3-B1: the
///     writer takes PostedPublished() + 1, and a waiter clips it to Posted().
/// `sink` has Set(Range), Raise(PageRun) and Clear(PageRun); LedgerWriter is the emulator's.
template <class Sink>
void Retire(Sink& sink, std::span<const Range> leaving, std::span<const Range> staying,
            std::span<const Range> incoming, std::vector<PageRun>& scratch) {
    for (const Range& range : incoming) {
        sink.Set(range);
    }
    SCOPE_EXIT noexcept {
        if constexpr (requires { sink.Finish(); }) {
            sink.Finish();
        }
    };
    ForEachUncoveredRun(leaving, staying, incoming, scratch, [&](const PageRun& run) {
        sink.Raise(run);
        sink.Clear(run);
    });
}

/// The emulator's sink: the ledger's live bits and pending positions (made and dropped together, with the render marks).
/// The position is sampled once after opening an odd epoch. Coverage can be confirmed again only after the writer
/// has handed every successfully retired range from its live bits to its pending position (10.195, 10.199).
template <class ReadPosition>
struct LedgerWriter {
    LiveImagePages& live;
    PendingPositions& pending;
    ReadPosition read_position;
    std::atomic<std::uint64_t>* retire_epoch{};
    bool position_sampled{};
    std::uint64_t position{};
    bool epoch_open{};

    ~LedgerWriter() noexcept {
        Finish();
    }

    void Finish() noexcept {
        if (epoch_open) {
            epoch_open = false;
            retire_epoch->fetch_add(1, std::memory_order_seq_cst);
        }
    }

    void Set(const Range& range) {
        live.Set(range.address, range.size);
    }
    void Raise(const PageRun& run) {
        if (!position_sampled) {
            if (retire_epoch != nullptr) {
                // A post that still saw the old epoch published its predecessor before this sample.
                retire_epoch->fetch_add(1, std::memory_order_seq_cst);
                epoch_open = true;
            }
            position = read_position();
            position_sampled = true;
        }
        if (position == 0) {
            return; // no source (RetirePosition): R played every posted packet, none is left to cover
        }
        pending.Raise(run.first << RenderPages::kPageBits, (run.last - run.first + 1) << RenderPages::kPageBits,
                      position, PendingKind::Image);
    }
    void Clear(const PageRun& run) noexcept {
        live.ClearPages(run.first, run.last);
    }
};

} // namespace LiveImage

/// docs/critical-path-study.md 10.145 (UB1): the owner "uniform keep". Per device page of 4 KiB, whether a live uniform
/// keep of the buffer cache (a staging slice it may bind again without copying) covers a byte of the page, and which keeps
/// do: the page index. A guest write asks the owner first and looks the keeps up by page instead of sweeping every slot;
/// the answer only errs toward sweeping (Doubt). The exact form of EDEN_KEEP_PAGE_FILTER's 64-bit filter (10.128 E1).
/// It answers only for this owner: no composite query (AnyOwner, 10.149) is made or assumed here.
///
/// Writer and readers: the buffer cache, under buffer_cache.mutex, like the keeps themselves (no atomics: none is needed
/// and none is paid). 10.147 BW-B1: the publication of a keep here (Add) is made in the same place as the keep's own
/// (BufferCache::SetUniformKeep, before the lock is let go), so a later query under the lock finds the page owned; a reader
/// without the lock (the BW composite) is BW's contract to settle, not this part's.
///
/// What a slot is, is the caller's: an index below kSlots (the buffer cache: stage * slots per stage + slot). A slot holds
/// one range at a time: Add over a live slot drops its old range first.
///
/// Memory: one bit per page of the 34-bit device space (512 KiB), plus an open-addressed table of kTableEntries pages, each
/// with the mask of its slots. Default `UniformKeepPages` keeps `192` slots (`buffer_cache_base.h` `KEEP_SLOTS`, 3 u64 words/entry)
/// while `UniformPoolPages` uses `512` slots (`P2-A` `UniformPoolState`). Past kMaxPages or the address space, `lost` turns
/// queries to Doubt until Clear.
template <std::size_t Slots>
class UniformKeepPagesBase {
public:
    static_assert(Slots > 0 && (Slots % 64) == 0, "UniformKeepPagesBase slots must be a positive multiple of 64");
    static constexpr std::size_t kSlots = Slots;
    static constexpr std::size_t kMaskWords = kSlots / 64;
    using SlotMask = std::array<std::uint64_t, kMaskWords>;
    static constexpr std::size_t kTableEntries = Slots > 512 ? 8192 : 4096;
    static constexpr std::size_t kMaxPages = kTableEntries / 2; ///< half full at most: probes stay short
    /// None: no page of the range holds a live keep. Some: the slots of the keeps on those pages (a superset of the keeps
    /// whose bytes the range meets). Doubt: the index cannot say (lost or inconsistent); the caller sweeps.
    enum class Answer : std::uint8_t { None, Some, Doubt };

    explicit UniformKeepPagesBase(std::size_t address_bits = RenderPages::kAddressBits)
        : pages{std::size_t{1} << (address_bits - RenderPages::kPageBits)}, bits(pages / 64 + 1), table(kTableEntries) {}
    UniformKeepPagesBase(const UniformKeepPagesBase&) = delete;
    UniformKeepPagesBase& operator=(const UniformKeepPagesBase&) = delete;

    /// A keep is live in `slot` over [address, address + size). A zero-sized keep meets no write and owns no page.
    void Add(std::size_t slot, std::uint64_t address, std::uint64_t size) {
        if (slot >= kSlots) {
            lost = true; // a slot the index cannot name: never answer None for it
            return;
        }
        if (size == 0) {
            Remove(slot);
            return;
        }
        const std::uint64_t first = address >> RenderPages::kPageBits;
        const std::uint64_t end = address + size - 1;
        if (end < address || (end >> RenderPages::kPageBits) >= pages) {
            Remove(slot);
            lost = true; // past the space (or wrapping): the index cannot hold it
            return;
        }
        const std::uint64_t last = end >> RenderPages::kPageBits;
        SlotRange& range = ranges[slot];
        if (!lost && range.live && range.first == first && range.last == last) {
            // Evicting and replacing a uniform within the same 4 KiB page(s) leaves page ownership unchanged.
            return;
        }
        Remove(slot);
        for (std::uint64_t page = first; page <= last; ++page) {
            const std::size_t table_index = FindOrInsert(page);
            if (table_index == kNotFound) {
                lost = true; // the table is full: the pages already indexed stay, and Remove takes them back
                return;
            }
            const std::uint64_t bit = std::uint64_t{1} << (slot % 64);
            std::uint64_t& word = table[table_index].members[slot / 64];
            if ((word & bit) == 0) {
                word |= bit;
                ++table[table_index].member_count;
            }
            bits[page / 64] |= std::uint64_t{1} << (page % 64);
            range = SlotRange{first, page, true};
        }
    }

    /// The keep of `slot` ended (none: nothing).
    void Remove(std::size_t slot) {
        if (slot >= kSlots || !ranges[slot].live) {
            return;
        }
        SlotRange& range = ranges[slot];
        range.live = false;
        for (std::uint64_t page = range.first; page <= range.last; ++page) {
            const std::size_t table_index = Find(page);
            if (table_index == kNotFound) {
                lost = true; // the index lost track of its own page: doubt from now on
                continue;
            }
            SlotMask& members = table[table_index].members;
            const std::uint64_t bit = std::uint64_t{1} << (slot % 64);
            if ((members[slot / 64] & bit) != 0) {
                members[slot / 64] &= ~bit;
                if (--table[table_index].member_count == 0) {
                    Erase(table_index);
                    bits[page / 64] &= ~(std::uint64_t{1} << (page % 64));
                }
            }
        }
    }

    /// Every keep ended (the frame tick, a compute update, a channel change): the pages of the live slots leave the bits,
    /// the table empties by its generation, and a lost index answers again.
    void Clear() {
        for (SlotRange& range : ranges) {
            if (!range.live) {
                continue;
            }
            range.live = false;
            for (std::uint64_t page = range.first; page <= range.last; ++page) {
                bits[page / 64] &= ~(std::uint64_t{1} << (page % 64));
            }
        }
        if (++generation == 0) {
            for (Entry& entry : table) {
                entry.generation = 0;
            }
            generation = 1;
        }
        occupied = 0;
        lost = false;
    }

    /// Fast O(1) single-page membership test before touching any SlotMask on the stack.
    [[nodiscard]] bool MayHoldSinglePage(std::uint64_t page) const noexcept {
        if (lost) [[unlikely]] {
            return true;
        }
        if (page >= pages) [[unlikely]] {
            return false;
        }
        return ((bits[page >> 6] >> (page & 63)) & 1ULL) != 0;
    }

    /// The owner's question: may a page of [address, address + size) hold a live keep? True in doubt.
    [[nodiscard]] bool MayHold(std::uint64_t address, std::uint64_t size) const {
        if (lost) {
            return true;
        }
        bool any = false;
        ForEachWord(address, size, [&any](std::size_t, std::uint64_t word) { any = any || word != 0; });
        return any;
    }

    /// The index's question: the slots of the keeps on the pages of [address, address + size), in `out`.
    /// Leaves `out` untouched when Answer::None (avoids zeroing wide SlotMasks on clean writes).
    [[nodiscard]] Answer Candidates(std::uint64_t address, std::uint64_t size, SlotMask& out) const {
        if (lost) [[unlikely]] {
            out = SlotMask{};
            return Answer::Doubt;
        }
        bool found = false;
        bool broken = false;
        ForEachWord(address, size, [&](std::size_t word_index, std::uint64_t word) {
            for (; word != 0; word &= word - 1) {
                const std::uint64_t page = std::uint64_t{word_index} * 64 + static_cast<std::uint64_t>(std::countr_zero(word));
                const std::size_t table_index = Find(page);
                if (table_index == kNotFound) {
                    broken = true; // a bit with no entry: the index is inconsistent, so it does not answer
                    continue;
                }
                if (!found) {
                    out = table[table_index].members;
                    found = true;
                } else {
                    for (std::size_t i = 0; i < kMaskWords; ++i) {
                        out[i] |= table[table_index].members[i];
                    }
                }
            }
        });
        if (broken) {
            out = SlotMask{};
            return Answer::Doubt;
        }
        return found ? Answer::Some : Answer::None;
    }

    /// Whether the index answers Doubt until the next Clear (the table filled, or a range past the space).
    [[nodiscard]] bool Lost() const noexcept {
        return lost;
    }
    /// Pages in the table now.
    [[nodiscard]] std::size_t Pages() const noexcept {
        return occupied;
    }

private:
    static constexpr std::size_t kNotFound = ~std::size_t{0};
    static constexpr std::size_t kMask = kTableEntries - 1;
    static_assert((kTableEntries & kMask) == 0, "the table's size is a power of two");

    struct SlotRange {
        std::uint64_t first{};
        std::uint64_t last{};
        bool live{};
    };
    struct Entry {
        std::uint64_t page{};
        std::uint32_t generation{}; ///< occupied while it equals the part's generation (0: never)
        std::uint16_t member_count{};
        SlotMask members{}; ///< the slots of the keeps on the page
    };

    [[nodiscard]] static std::size_t Home(std::uint64_t page) noexcept {
        constexpr unsigned shift = 64u - static_cast<unsigned>(std::countr_zero(kTableEntries));
        return static_cast<std::size_t>((page * 0x9E3779B97F4A7C15ULL) >> shift) & kMask;
    }
    [[nodiscard]] bool Occupied(std::size_t table_index) const noexcept {
        return table[table_index].generation == generation;
    }
    [[nodiscard]] std::size_t Find(std::uint64_t page) const noexcept {
        for (std::size_t table_index = Home(page);; table_index = (table_index + 1) & kMask) {
            if (!Occupied(table_index)) {
                return kNotFound;
            }
            if (table[table_index].page == page) {
                return table_index;
            }
        }
    }
    std::size_t FindOrInsert(std::uint64_t page) {
        std::size_t table_index = Home(page);
        for (; Occupied(table_index); table_index = (table_index + 1) & kMask) {
            if (table[table_index].page == page) {
                return table_index;
            }
        }
        if (occupied >= kMaxPages) {
            return kNotFound;
        }
        ++occupied;
        table[table_index] = Entry{page, generation, 0, SlotMask{}};
        return table_index;
    }
    /// Removes an entry and shifts back the ones after it whose home is not cyclically between the hole and them (linear
    /// probing with no tombstones: every entry stays reachable from its home).
    void Erase(std::size_t hole) {
        for (std::size_t next = (hole + 1) & kMask; Occupied(next); next = (next + 1) & kMask) {
            const std::size_t home = Home(table[next].page);
            if (((next - home) & kMask) >= ((next - hole) & kMask)) {
                table[hole] = table[next];
                hole = next;
            }
        }
        table[hole].generation = 0;
        --occupied;
    }
    /// Calls `visit(word_index, word & mask)` for each word of the bits of the range's pages, clipped to the space.
    template <class Visit>
    void ForEachWord(std::uint64_t address, std::uint64_t size, Visit&& visit) const {
        if (size == 0) {
            return;
        }
        const std::uint64_t first = address >> RenderPages::kPageBits;
        if (first >= pages) {
            return;
        }
        const std::uint64_t end = address + size - 1;
        const std::uint64_t last =
            end < address ? std::uint64_t{pages - 1} : (std::min)(end >> RenderPages::kPageBits, std::uint64_t{pages - 1});
        for (std::uint64_t page = first; page <= last;) {
            const std::uint64_t word_end = (std::min)(last, page | 63);
            const std::uint64_t count = word_end - page + 1;
            const std::uint64_t mask = (count == 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << count) - 1) << (page % 64);
            const std::size_t word_index = static_cast<std::size_t>(page / 64);
            visit(word_index, bits[word_index] & mask);
            page = word_end + 1;
        }
    }

    std::size_t pages;
    std::vector<std::uint64_t> bits;
    std::vector<Entry> table;
    std::array<SlotRange, kSlots> ranges{};
    std::uint32_t generation{1};
    std::size_t occupied{};
    bool lost{};
};

/// Compact L2-resident page-to-slot index for wide uniform pools (2048 slots): stores up to 8 slot indices inline
/// per 32-byte hash entry (256 KiB total instead of 2.25 MiB of 256-byte bitsets), spilling to an exact overflow
/// bitset only when a single 4 KiB page holds > 8 live pooled uniforms.
template <std::size_t Slots>
class CompactUniformPoolPagesBase {
public:
    static_assert(Slots > 0 && (Slots % 64) == 0 && Slots <= 65535, "slots must be a positive multiple of 64 <= 65535");
    static constexpr std::size_t kSlots = Slots;
    static constexpr std::size_t kMaskWords = kSlots / 64;
    using SlotMask = std::array<std::uint64_t, kMaskWords>;
    static constexpr std::size_t kTableEntries = Slots > 2048 ? 16384 : 4096;
    static constexpr std::size_t kMaxPages = kTableEntries / 2;
    static constexpr std::size_t kFilterSize = 2048;
    static constexpr std::size_t kFilterMask = kFilterSize - 1;
    static constexpr std::size_t kInlineSlots = 8;
    enum class Answer : std::uint8_t { None, Some, Doubt };

    explicit CompactUniformPoolPagesBase(std::size_t address_bits = RenderPages::kAddressBits)
        : pages{std::size_t{1} << (address_bits - RenderPages::kPageBits)}, table(kTableEntries) {}
    CompactUniformPoolPagesBase(const CompactUniformPoolPagesBase&) = delete;
    CompactUniformPoolPagesBase& operator=(const CompactUniformPoolPagesBase&) = delete;

    void Add(std::size_t slot, std::uint64_t address, std::uint64_t size) {
        if (slot >= kSlots) {
            lost = true;
            return;
        }
        if (size == 0) {
            Remove(slot);
            return;
        }
        const std::uint64_t first = address >> RenderPages::kPageBits;
        const std::uint64_t end = address + size - 1;
        if (end < address || (end >> RenderPages::kPageBits) >= pages) {
            Remove(slot);
            lost = true;
            return;
        }
        const std::uint64_t last = end >> RenderPages::kPageBits;
        const std::uint64_t span64 = last - first + 1;
        if (span64 > ~std::uint32_t{0}) [[unlikely]] {
            Remove(slot);
            lost = true;
            return;
        }
        const std::uint32_t span = static_cast<std::uint32_t>(span64);
        SlotRange& range = ranges[slot];
        if (range.span != 0) {
            if (!lost && range.first == first && range.span == span) {
                return;
            }
            Remove(slot);
        }
        // After Remove(slot) above (or when range was not live), `slot` is guaranteed absent from every page entry
        // unless `lost` was already set (in which case queries conservatively sweep anyway).
        for (std::uint64_t page = first; page <= last; ++page) {
            const std::size_t table_index = FindOrInsert(page);
            if (table_index == kNotFound) [[unlikely]] {
                lost = true;
                return;
            }
            Entry& e = table[table_index];
            if (e.overflow_idx == 0) [[likely]] {
                if (e.count < kInlineSlots) [[likely]] {
                    e.inline_ids[e.count++] = static_cast<std::uint16_t>(slot);
                } else {
                    if (overflow_masks.size() >= 65534) [[unlikely]] {
                        lost = true;
                        return;
                    }
                    overflow_masks.emplace_back();
                    SlotMask& mask = overflow_masks.back();
                    for (std::size_t i = 0; i < kInlineSlots; ++i) {
                        const std::size_t s = e.inline_ids[i];
                        mask[s >> 6] |= std::uint64_t{1} << (s & 63);
                    }
                    mask[slot >> 6] |= std::uint64_t{1} << (slot & 63);
                    e.overflow_idx = static_cast<std::uint16_t>(overflow_masks.size());
                    ++e.count;
                }
            } else {
                SlotMask& mask = overflow_masks[e.overflow_idx - 1];
                const std::uint64_t bit = std::uint64_t{1} << (slot & 63);
                if ((mask[slot >> 6] & bit) == 0) {
                    mask[slot >> 6] |= bit;
                    ++e.count;
                }
            }
            range = SlotRange{first, static_cast<std::uint32_t>(page - first + 1), 0};
        }
    }

    void Remove(std::size_t slot) {
        if (slot >= kSlots || ranges[slot].span == 0) {
            return;
        }
        SlotRange& range = ranges[slot];
        const std::uint64_t first = range.first;
        const std::uint64_t last = first + range.span - 1;
        range.span = 0;
        for (std::uint64_t page = first; page <= last; ++page) {
            const std::size_t table_index = Find(page);
            if (table_index == kNotFound) {
                lost = true;
                continue;
            }
            Entry& e = table[table_index];
            bool removed = false;
            if (e.overflow_idx == 0) {
                for (std::size_t i = 0; i < e.count; ++i) {
                    if (e.inline_ids[i] == slot) {
                        e.inline_ids[i] = e.inline_ids[--e.count];
                        removed = true;
                        break;
                    }
                }
            } else {
                SlotMask& mask = overflow_masks[e.overflow_idx - 1];
                const std::uint64_t bit = std::uint64_t{1} << (slot & 63);
                if ((mask[slot >> 6] & bit) != 0) {
                    mask[slot >> 6] &= ~bit;
                    --e.count;
                    removed = true;
                }
            }
            if (removed && e.count == 0) {
                Erase(table_index);
            }
        }
    }

    void Clear() {
        for (SlotRange& range : ranges) {
            range.span = 0;
        }
        page_filter.fill(0);
        if (++generation == 0) {
            for (Entry& entry : table) {
                entry.generation = 0;
            }
            generation = 1;
        }
        overflow_masks.clear();
        occupied = 0;
        lost = false;
    }

    [[nodiscard]] bool MayHoldSinglePage(std::uint64_t page) const noexcept {
        if (lost) [[unlikely]] {
            return true;
        }
        if (page >= pages) [[unlikely]] {
            return false;
        }
        return page_filter[FilterIndex(page)] != 0;
    }

    [[nodiscard]] bool MayHold(std::uint64_t address, std::uint64_t size) const {
        if (lost) [[unlikely]] {
            return true;
        }
        if (size == 0 || occupied == 0) {
            return false;
        }
        const std::uint64_t first = address >> RenderPages::kPageBits;
        if (first >= pages) [[unlikely]] {
            return false;
        }
        const std::uint64_t end = address + size - 1;
        const std::uint64_t last =
            end < address ? std::uint64_t{pages - 1} : (std::min)(end >> RenderPages::kPageBits, std::uint64_t{pages - 1});
        if (last - first < occupied && last - first < kFilterSize) {
            for (std::uint64_t page = first; page <= last; ++page) {
                if (page_filter[FilterIndex(page)] != 0 && Find(page) != kNotFound) {
                    return true;
                }
            }
            return false;
        }
        for (std::size_t i = 0; i < occupied; ++i) {
            const std::uint64_t p = live_pages[i];
            if (p >= first && p <= last) {
                return true;
            }
        }
        return false;
    }

    /// Visits every candidate slot on pages of [address, address + size) without allocating a wide SlotMask on stack.
    /// Safe when `visit(slot)` mutates this index (e.g. calls `Remove(slot)`). Note: a multi-page slot may be visited
    /// more than once across pages; callers must treat `visit` as idempotent.
    template <class Visit>
    [[nodiscard]] Answer ForEachCandidate(std::uint64_t address, std::uint64_t size, Visit&& visit) const {
        if (lost) [[unlikely]] {
            return Answer::Doubt;
        }
        if (size == 0 || occupied == 0) {
            return Answer::None;
        }
        const std::uint64_t first = address >> RenderPages::kPageBits;
        if (first >= pages) [[unlikely]] {
            return Answer::None;
        }
        const std::uint64_t end = address + size - 1;
        const std::uint64_t last =
            end < address ? std::uint64_t{pages - 1} : (std::min)(end >> RenderPages::kPageBits, std::uint64_t{pages - 1});
        // Single-page fast path (~98% of invalidations): 4 KiB L1D folded filter + 16 B inline snapshot.
        if (first == last) [[likely]] {
            if (page_filter[FilterIndex(first)] == 0) [[likely]] {
                return Answer::None;
            }
            const std::size_t ti = Find(first);
            if (ti == kNotFound) [[likely]] {
                return Answer::None;
            }
            const Entry& e = table[ti];
            if (e.overflow_idx == 0) [[likely]] {
                const std::array<std::uint16_t, kInlineSlots> snap = e.inline_ids;
                const std::uint16_t n = e.count;
                for (std::uint16_t i = 0; i < n; ++i) {
                    visit(static_cast<std::size_t>(snap[i]));
                }
            } else {
                const SlotMask snap = overflow_masks[e.overflow_idx - 1];
                for (std::size_t w = 0; w < kMaskWords; ++w) {
                    for (std::uint64_t m = snap[w]; m != 0; m &= m - 1) {
                        visit(w * 64 + static_cast<std::size_t>(std::countr_zero(m)));
                    }
                }
            }
            return Answer::Some;
        }
        // Multi-page range: collect snapshot before invoking visit so Remove() cannot perturb probing.
        std::array<std::uint16_t, 64> inline_buf{};
        std::size_t inline_n = 0;
        std::vector<std::uint16_t> extra_buf;
        bool found = false;
        const auto push_slot = [&](std::uint16_t s) {
            if (inline_n < inline_buf.size()) {
                inline_buf[inline_n++] = s;
            } else {
                extra_buf.push_back(s);
            }
        };
        const auto collect_entry = [&](const Entry& e) {
            found = true;
            if (e.overflow_idx == 0) {
                for (std::uint16_t i = 0; i < e.count; ++i) {
                    push_slot(e.inline_ids[i]);
                }
            } else {
                const SlotMask& mask = overflow_masks[e.overflow_idx - 1];
                for (std::size_t w = 0; w < kMaskWords; ++w) {
                    for (std::uint64_t m = mask[w]; m != 0; m &= m - 1) {
                        push_slot(static_cast<std::uint16_t>(w * 64 + static_cast<std::size_t>(std::countr_zero(m))));
                    }
                }
            }
        };
        if (last - first < occupied && last - first < kFilterSize) {
            for (std::uint64_t page = first; page <= last; ++page) {
                if (page_filter[FilterIndex(page)] == 0) {
                    continue;
                }
                const std::size_t ti = Find(page);
                if (ti != kNotFound) {
                    collect_entry(table[ti]);
                }
            }
        } else {
            for (std::size_t i = 0; i < occupied; ++i) {
                const std::uint64_t p = live_pages[i];
                if (p >= first && p <= last) [[unlikely]] {
                    const std::size_t ti = Find(p);
                    if (ti != kNotFound) [[likely]] {
                        collect_entry(table[ti]);
                    }
                }
            }
        }
        if (!found) {
            return Answer::None;
        }
        for (std::size_t i = 0; i < inline_n; ++i) {
            visit(static_cast<std::size_t>(inline_buf[i]));
        }
        for (const std::uint16_t s : extra_buf) {
            visit(static_cast<std::size_t>(s));
        }
        return Answer::Some;
    }

    [[nodiscard]] Answer Candidates(std::uint64_t address, std::uint64_t size, SlotMask& out) const {
        if (lost) [[unlikely]] {
            out = SlotMask{};
            return Answer::Doubt;
        }
        if (size == 0 || occupied == 0) {
            return Answer::None;
        }
        const std::uint64_t first = address >> RenderPages::kPageBits;
        if (first >= pages) [[unlikely]] {
            return Answer::None;
        }
        const std::uint64_t end = address + size - 1;
        const std::uint64_t last =
            end < address ? std::uint64_t{pages - 1} : (std::min)(end >> RenderPages::kPageBits, std::uint64_t{pages - 1});
        bool found = false;
        const auto collect_entry = [&](const Entry& e) {
            if (!found) {
                out = SlotMask{};
                found = true;
            }
            if (e.overflow_idx == 0) {
                for (std::uint16_t i = 0; i < e.count; ++i) {
                    const std::size_t s = e.inline_ids[i];
                    out[s >> 6] |= std::uint64_t{1} << (s & 63);
                }
            } else {
                const SlotMask& mask = overflow_masks[e.overflow_idx - 1];
                for (std::size_t i = 0; i < kMaskWords; ++i) {
                    out[i] |= mask[i];
                }
            }
        };
        if (last - first < occupied && last - first < kFilterSize) {
            for (std::uint64_t page = first; page <= last; ++page) {
                if (page_filter[FilterIndex(page)] == 0) {
                    continue;
                }
                const std::size_t ti = Find(page);
                if (ti != kNotFound) {
                    collect_entry(table[ti]);
                }
            }
        } else {
            for (std::size_t i = 0; i < occupied; ++i) {
                const std::uint64_t p = live_pages[i];
                if (p >= first && p <= last) [[unlikely]] {
                    const std::size_t ti = Find(p);
                    if (ti != kNotFound) [[likely]] {
                        collect_entry(table[ti]);
                    }
                }
            }
        }
        return found ? Answer::Some : Answer::None;
    }

    [[nodiscard]] bool Lost() const noexcept {
        return lost;
    }
    [[nodiscard]] std::size_t Pages() const noexcept {
        return occupied;
    }

private:
    static constexpr std::size_t kNotFound = ~std::size_t{0};
    static constexpr std::size_t kMask = kTableEntries - 1;
    static_assert((kTableEntries & kMask) == 0, "the table's size is a power of two");
    static_assert((kFilterSize & kFilterMask) == 0, "the filter size is a power of two");

    struct SlotRange {
        std::uint64_t first{};
        std::uint32_t span{};
        std::uint32_t pad{};
    };
    static_assert(sizeof(SlotRange) == 16);
    struct Entry {
        std::uint64_t page{};
        std::uint32_t generation{};
        std::uint16_t count{};
        std::uint16_t overflow_idx{};
        std::array<std::uint16_t, kInlineSlots> inline_ids{};
    };
    static_assert(sizeof(Entry) == 32, "CompactUniformPoolPagesBase::Entry fits in half a cache line");

    [[nodiscard]] static std::size_t FilterIndex(std::uint64_t page) noexcept {
        return static_cast<std::size_t>(page) & kFilterMask;
    }
    [[nodiscard]] static std::size_t Home(std::uint64_t page) noexcept {
        constexpr unsigned shift = 64u - static_cast<unsigned>(std::countr_zero(kTableEntries));
        return static_cast<std::size_t>((page * 0x9E3779B97F4A7C15ULL) >> shift) & kMask;
    }
    [[nodiscard]] bool Occupied(std::size_t table_index) const noexcept {
        return table[table_index].generation == generation;
    }
    [[nodiscard]] std::size_t Find(std::uint64_t page) const noexcept {
        for (std::size_t table_index = Home(page);; table_index = (table_index + 1) & kMask) {
            if (!Occupied(table_index)) {
                return kNotFound;
            }
            if (table[table_index].page == page) {
                return table_index;
            }
        }
    }
    std::size_t FindOrInsert(std::uint64_t page) {
        std::size_t table_index = Home(page);
        for (; Occupied(table_index); table_index = (table_index + 1) & kMask) {
            if (table[table_index].page == page) {
                return table_index;
            }
        }
        if (occupied >= kMaxPages) {
            return kNotFound;
        }
        dense_pos[table_index] = static_cast<std::uint16_t>(occupied);
        live_pages[occupied] = page;
        ++occupied;
        ++page_filter[FilterIndex(page)];
        table[table_index] = Entry{page, generation, 0, 0, {}};
        return table_index;
    }
    void Erase(std::size_t hole) {
        const std::uint64_t erased_page = table[hole].page;
        const std::uint16_t dp = dense_pos[hole];
        const std::size_t last_dp = --occupied;
        if (dp != last_dp) {
            const std::uint64_t moved_page = live_pages[last_dp];
            live_pages[dp] = moved_page;
            const std::size_t moved_ti = Find(moved_page);
            if (moved_ti != kNotFound) [[likely]] {
                dense_pos[moved_ti] = dp;
            }
        }
        for (std::size_t next = (hole + 1) & kMask; Occupied(next); next = (next + 1) & kMask) {
            const std::size_t home = Home(table[next].page);
            if (((next - home) & kMask) >= ((next - hole) & kMask)) {
                table[hole] = table[next];
                dense_pos[hole] = dense_pos[next];
                hole = next;
            }
        }
        table[hole].generation = 0;
        --page_filter[FilterIndex(erased_page)];
    }

    std::size_t pages;
    std::array<std::uint16_t, kFilterSize> page_filter{};
    std::array<std::uint64_t, kMaxPages> live_pages{};
    std::array<std::uint16_t, kTableEntries> dense_pos{};
    std::vector<Entry> table;
    std::vector<SlotMask> overflow_masks;
    std::array<SlotRange, kSlots> ranges{};
    std::uint32_t generation{1};
    std::size_t occupied{};
    bool lost{};
};

/// The default buffer-cache keep owner (3 stages × 64 slots = 192 slots) and the compact P2-A pool owner (2048 slots).
using UniformKeepPages = UniformKeepPagesBase<192>;
using UniformPoolPages = CompactUniformPoolPagesBase<2048>;

/// docs/critical-path-study.md 10.145 (UB1): the decision of policy uniform_keep_index for one guest write, pure, over the
/// owner above and the caller's keeps (`overlaps(slot)`: the slot's keep is live and its bytes meet the write). The caller
/// ends the keeps of `ended` and takes them out of the owner.
namespace UniformKeepIndex {

/// The modes of uniform_keep_index (core/policy_registry.h UniformKeepIndex has the same values). Sweep: every slot is
/// tested, the path of before. Page: the owner answers and only the slots it names are tested; in doubt, every slot.
/// Verify: every slot is tested and decides, and the set page would have ended is compared with it (a difference is a
/// disagreement: the index lost a keep or named a wrong one).
enum class Mode : std::uint8_t { Sweep = 0, Page = 1, Verify = 2 };

using SlotMask = UniformKeepPages::SlotMask;

struct Decision {
    SlotMask ended{};                  ///< the slots whose keep the write ends
    UniformKeepPages::Answer answer{}; ///< what the owner answered (Sweep: not asked, None)
    bool swept{};                      ///< every slot was tested (Sweep, Verify, or Page in doubt)
    bool compared{};                   ///< Verify, with an owner that answered (not in doubt)
    bool disagree{};                   ///< ... and the set by the index differed from the sweep's
};

/// The slots below `slot_count` whose keep `overlaps`.
template <class Overlaps>
[[nodiscard]] SlotMask SweepSlots(std::size_t slot_count, Overlaps&& overlaps) {
    SlotMask ended{};
    for (std::size_t slot = 0; slot < slot_count && slot < UniformKeepPages::kSlots; ++slot) {
        if (overlaps(slot)) {
            ended[slot / 64] |= std::uint64_t{1} << (slot % 64);
        }
    }
    return ended;
}

/// The slots of `candidates` below `slot_count` whose keep `overlaps`: a candidate on a page of the write whose bytes the
/// write misses stays live, as the sweep leaves it.
template <class Overlaps>
[[nodiscard]] SlotMask FilterSlots(const SlotMask& candidates, std::size_t slot_count, Overlaps&& overlaps) {
    SlotMask ended{};
    for (std::size_t word = 0; word < candidates.size(); ++word) {
        for (std::uint64_t bits = candidates[word]; bits != 0; bits &= bits - 1) {
            const std::size_t slot = word * 64 + static_cast<std::size_t>(std::countr_zero(bits));
            if (slot < slot_count && overlaps(slot)) {
                ended[word] |= std::uint64_t{1} << (slot % 64);
            }
        }
    }
    return ended;
}

/// The write [address, address + size) under `mode`.
template <class Overlaps>
[[nodiscard]] Decision Decide(Mode mode, const UniformKeepPages& pages, std::uint64_t address, std::uint64_t size,
                              std::size_t slot_count, Overlaps&& overlaps) {
    Decision decision;
    if (mode == Mode::Sweep) {
        decision.ended = SweepSlots(slot_count, overlaps);
        decision.swept = true;
        return decision;
    }
    SlotMask candidates{};
    decision.answer = pages.Candidates(address, size, candidates);
    if (decision.answer == UniformKeepPages::Answer::Doubt) {
        decision.ended = SweepSlots(slot_count, overlaps);
        decision.swept = true;
        return decision;
    }
    const SlotMask by_index = FilterSlots(candidates, slot_count, overlaps);
    if (mode == Mode::Verify) {
        decision.ended = SweepSlots(slot_count, overlaps);
        decision.swept = true;
        decision.compared = true;
        decision.disagree = by_index != decision.ended;
        return decision;
    }
    decision.ended = by_index;
    return decision;
}

/// Calls `visit(slot)` for each slot of `mask`, ascending.
template <std::size_t Words, class Visit>
void ForEachSlot(const std::array<std::uint64_t, Words>& mask, Visit&& visit) {
    for (std::size_t word = 0; word < mask.size(); ++word) {
        for (std::uint64_t bits = mask[word]; bits != 0; bits &= bits - 1) {
            visit(word * 64 + static_cast<std::size_t>(std::countr_zero(bits)));
        }
    }
}

} // namespace UniformKeepIndex

/// docs/critical-path-study.md 10.147 (U4-B2) with 10.153: the owner "active report". Per device page of 4 KiB, how many
/// counter report operations of the query cache were made over the page and have not finished (landed, or dropped as
/// invalidated). A report R already played may still land later, when its fence lets it: the pending position frees the
/// page once R played the packet, this owner holds it until the value is in memory.
///
/// Writers: the query cache, where it counts the same operation in its index by word (QueryCacheBase NoteActiveQuery:
/// made on whichever thread runs the report, finished on whichever runs its operation). Readers: any thread. A count,
/// not a bit, because two reports may share a page and the first to land must not free the second; hashed by page into
/// kBuckets counters, so a collision only answers "active" (on the side of waiting). Release on a change and acquire on
/// a read, as the index by word.
/// 10.163 U4-B3: the count goes up when a report's words become active and down when it lands or is cancelled (its
/// operation runs either way); a report across a page counts on both pages.
///
/// Memory: kBuckets u32 (128 KiB), made with the render marks.
class ActiveReportPages {
public:
    static constexpr std::size_t kBuckets = 32768;
    static constexpr std::size_t kMask = kBuckets - 1;

    ActiveReportPages() : counts(kBuckets) {}
    ActiveReportPages(const ActiveReportPages&) = delete;
    ActiveReportPages& operator=(const ActiveReportPages&) = delete;

    /// A report operation of `bytes` at `address` was made.
    void Add(std::uint64_t address, std::uint64_t bytes) {
        ForEachBucket(address, bytes, [](std::atomic<std::uint32_t>& count) {
            count.fetch_add(1, std::memory_order_release);
            return false;
        });
    }
    /// ... finished (landed or dropped).
    void Remove(std::uint64_t address, std::uint64_t bytes) {
        ForEachBucket(address, bytes, [](std::atomic<std::uint32_t>& count) {
            count.fetch_sub(1, std::memory_order_release);
            return false;
        });
    }
    /// Any thread: whether a page of [address, address + size) may hold a report made and not finished.
    [[nodiscard]] bool Any(std::uint64_t address, std::uint64_t size) const {
        return ForEachBucket(address, size, [](std::atomic<std::uint32_t>& count) {
            return count.load(std::memory_order_acquire) != 0;
        });
    }

private:
    /// Calls `visit(count)` for the bucket of each page of the range until it answers true (every bucket once at most:
    /// a range of kBuckets pages or more visits all of them).
    template <class Visit>
    bool ForEachBucket(std::uint64_t address, std::uint64_t size, Visit&& visit) const {
        if (size == 0) {
            return false;
        }
        const std::uint64_t first = address >> RenderPages::kPageBits;
        const std::uint64_t end = address + size - 1;
        const std::uint64_t last =
            end < address ? ~std::uint64_t{0} >> RenderPages::kPageBits : end >> RenderPages::kPageBits;
        const std::uint64_t pages = (std::min)(last - first, std::uint64_t{kBuckets - 1}) + 1;
        for (std::uint64_t i = 0; i < pages; ++i) {
            if (visit(counts[static_cast<std::size_t>((first + i) & kMask)])) {
                return true;
            }
        }
        return false;
    }

    mutable std::vector<std::atomic<std::uint32_t>> counts; ///< mutable: one walker for the writers and the readers
};

class PageLedger {
public:
    constexpr PageLedger() = default;
    PageLedger(const PageLedger&) = delete;
    PageLedger& operator=(const PageLedger&) = delete;

    // ---- Owners, quiet class (protocol: quiet_pages.h) ---------------------------------------------------------------

    /// The Vulkan rasterizer, when it is built: creates the general map and the owner maps the first time and publishes
    /// them in quiet_pages.h's slots (what SessionQuietPages and SessionOwnerQuietPages read). They stay published for the
    /// process, as before; the other backends never call this and the slots stay null. The owner maps first, so a site
    /// that finds the general map finds its owner map too.
    void PublishQuiet() {
        if (quiet == nullptr) {
            for (QuietPages*& owner : quiet_owners) {
                owner = new QuietPages();
            }
            quiet = new QuietPages();
        } else if (!quiet_fresh) {
            ClearQuiet();
            ++creator_clears;
        }
        quiet_fresh = false;
        for (std::size_t i = 0; i < QuietOwnerCount; ++i) {
            session_owner_quiet_pages[i].store(quiet_owners[i], std::memory_order_release);
        }
        session_quiet_pages.store(quiet, std::memory_order_release);
    }
    /// The ledger's general map (null before the first PublishQuiet).
    [[nodiscard]] QuietPages* Quiet() const noexcept {
        return quiet;
    }
    [[nodiscard]] QuietPages* OwnerQuiet(QuietOwner owner) const noexcept {
        return quiet_owners[static_cast<std::size_t>(owner)];
    }

    // ---- Owners, mirror class (protocol: held_write_mirror.h) ---------------------------------------------------------

    /// The buffer cache, when it is built with held_write_answer=mirror on a backend that reads it: the session's mirror,
    /// empty. Created the first time; the buffer cache keeps the pointer and never frees it. A template only so that
    /// this header needs no complete HeldWriteMirror (see the file comment); `Mirror` is always HeldWriteMirror.
    template <class Mirror = HeldWriteMirror>
    [[nodiscard]] Mirror* AttachHeldWriteMirror() {
        static_assert(std::is_same_v<Mirror, HeldWriteMirror>);
        if (mirror == nullptr) {
            mirror = new Mirror();
            clear_mirror = [](HeldWriteMirror& part) { static_cast<Mirror&>(part).Clear(); };
        } else if (!mirror_fresh) {
            clear_mirror(*mirror);
            ++creator_clears;
        }
        mirror_fresh = false;
        return mirror;
    }
    /// The ledger's mirror (null before the first AttachHeldWriteMirror).
    [[nodiscard]] HeldWriteMirror* HeldMirror() const noexcept {
        return mirror;
    }

    // ---- Owners: the uniform keep (protocol: UniformKeepPages above) ------------------------------------------------

    /// The buffer cache, when it is built with uniform_keep_index other than sweep: the session's owner, empty. Created
    /// the first time (as the mirror); the buffer cache keeps the pointer and never frees it.
    [[nodiscard]] UniformKeepPages* AttachUniformKeepPages() {
        if (uniform_keeps == nullptr) {
            uniform_keeps = new UniformKeepPages();
        } else if (!uniform_keeps_fresh) {
            uniform_keeps->Clear();
            ++creator_clears;
        }
        uniform_keeps_fresh = false;
        return uniform_keeps;
    }
    /// The ledger's uniform keep owner (null before the first AttachUniformKeepPages).
    [[nodiscard]] UniformKeepPages* UniformKeeps() const noexcept {
        return uniform_keeps;
    }

    // ---- Owners, sticky class (protocol: gpu_written_pages.h) ---------------------------------------------------------

    /// "The GPU already wrote here" (the back writes, the front reads); always present.
    [[nodiscard]] GpuWrittenPages& GpuWritten() noexcept {
        return gpu_written;
    }
    /// The reach of the written bindings (observed only); always present.
    [[nodiscard]] GpuWrittenPages& GpuReach() noexcept {
        return gpu_reach;
    }

    // ---- Render marks (protocol: render_pages.h) ----------------------------------------------------------------------

    /// The rasterizer under render_thread=on, before it arms the render_pages hook: this session's marks, new (the class
    /// has no clear, and a session starts with none marked), and with them the pending positions (U2: the same writer
    /// and the same life, so one hand-out) and the live image bits (U3: they hand a page to the pending position, so
    /// they live and die with it). Kept until the next BeginSession.
    /// U4-B2 (10.147): and the active report owner, fed whenever the render thread runs. A registration shadow made
    /// before is dropped (render_marks=verify makes it again after this, CreateRegistrationShadow).
    [[nodiscard]] RenderPages::Marks& CreateRenderMarks() {
        if (marks != nullptr) {
            delete marks;
            ++creator_clears;
        }
        delete pending;
        delete live_images;
        delete active_reports;
        delete registrations;
        registrations = nullptr;
        marks = new RenderPages::Marks();
        pending = new PendingPositions();
        live_images = new LiveImagePages();
        active_reports = new ActiveReportPages();
        return *marks;
    }
    /// The ledger's render marks (null before CreateRenderMarks in this session).
    [[nodiscard]] RenderPages::Marks* RenderMarks() const noexcept {
        return marks;
    }

    // ---- Pending position (protocol: PendingPositions above) ----------------------------------------------------------

    /// The ledger's pending positions, made with the render marks (null before CreateRenderMarks in this session).
    [[nodiscard]] PendingPositions* Pending() const noexcept {
        return pending;
    }

    // ---- Owners, mirror class: the live image (protocol: LiveImagePages above) ---------------------------------------

    /// The ledger's live image bits, made with the render marks (null before CreateRenderMarks in this session).
    [[nodiscard]] LiveImagePages* LiveImages() const noexcept {
        return live_images;
    }

    // ---- Owners: the active report (protocol: ActiveReportPages above) -----------------------------------------------

    /// The ledger's active report owner, made with the render marks (null before CreateRenderMarks in this session).
    [[nodiscard]] ActiveReportPages* ActiveReports() const noexcept {
        return active_reports;
    }

    // ---- The registration shadow (10.153 U4, render_marks=verify only) -----------------------------------------------

    /// The rasterizer under render_marks=verify, after CreateRenderMarks: per page, the newest packet R registered an
    /// image over while playing it (a PendingPositions: the serial maximum, read against a reference). R writes it at
    /// each registration (LiveImage::Arrive); E reads it after a guard wait that the ledger alone would have shortened,
    /// to count the images that would have taken E's later bytes (RenderMarks::shadow_read_ahead). Dropped with the
    /// render marks.
    PendingPositions& CreateRegistrationShadow() {
        delete registrations;
        registrations = new PendingPositions();
        return *registrations;
    }
    /// Null unless render_marks=verify made it in this session.
    [[nodiscard]] PendingPositions* RegistrationShadow() const noexcept {
        return registrations;
    }

    // ---- The retire epoch (10.153 U4: the key of the back's render target memo) --------------------------------------

    /// Any thread: moved by each Retire that takes a page off (LedgerWriter), before the position is raised. The back
    /// keys its render target memo by it, so a target whose image left is marked (and its position raised) again at the
    /// next post instead of being skipped as already marked.
    [[nodiscard]] std::uint64_t RetireEpoch() const noexcept {
        return retire_epoch.load(std::memory_order_seq_cst);
    }
    [[nodiscard]] static constexpr bool RetireEpochSettled(std::uint64_t epoch) noexcept {
        return (epoch & 1) == 0;
    }
    /// The counter LedgerWriter moves (LiveImage::Leave).
    [[nodiscard]] std::atomic<std::uint64_t>* RetireEpochCounter() noexcept {
        return &retire_epoch;
    }

    // ---- The retire position (10.151, U3: the live image's writer reads it) -------------------------------------------

    /// The rasterizer, where it creates the render marks (render_thread=on): `posted_published` is the render channel's
    /// counter of the last packet posted, published for any thread (RenderThread::Channel::PostedPublished). Null: the
    /// rasterizer stops the render thread (StopThreads, after the join and before the channel is freed with it).
    /// Release: a reader that finds the pointer finds the counter built.
    void SetRetireSource(const std::atomic<std::uint64_t>* posted_published) noexcept {
        retire_source.store(posted_published, std::memory_order_release);
    }
    /// Any thread (the live image's writer, whoever holds the texture cache's lock: the render thread, the back when it
    /// lends, a CPU core in UnmapMemory, the control thread at shutdown): the position a page takes when its last image
    /// leaves, PostedPublished() + 1. 10.142 U3-B1: the back may be building the packet after the last one published,
    /// which can re-create the image and read the memory; a waiter clips the position to Posted(). 0 with no source
    /// (render thread off or stopped): no posted packet is left to cover.
    [[nodiscard]] std::uint64_t RetirePosition() const noexcept {
        const std::atomic<std::uint64_t>* const source = retire_source.load(std::memory_order_acquire);
        return source != nullptr ? source->load(std::memory_order_seq_cst) + 1 : 0;
    }

    // ---- The session ------------------------------------------------------------------------------------------------

    /// SessionLifecycle::Reset, with no thread of the session alive: every part that exists is cleared (the quiet maps,
    /// the mirror and the uniform keep owner, as their creator cleared or renewed them before; the sticky pages, as
    /// core.cpp did) and the render marks, the pending positions and the live image bits are dropped. What is
    /// published stays published.
    void BeginSession() {
        ClearQuietIfAny();
        if (mirror != nullptr) {
            clear_mirror(*mirror);
            mirror_fresh = true;
        }
        if (uniform_keeps != nullptr) {
            uniform_keeps->Clear();
            uniform_keeps_fresh = true;
        }
        gpu_written.Clear();
        gpu_reach.Clear();
        delete marks;
        marks = nullptr;
        delete pending;
        pending = nullptr;
        delete live_images;
        live_images = nullptr;
        delete active_reports;
        active_reports = nullptr;
        delete registrations;
        registrations = nullptr;
        retire_source.store(nullptr, std::memory_order_release); // the last session's channel is gone
        if (!RetireEpochSettled(RetireEpoch())) {
            retire_epoch.fetch_add(1, std::memory_order_seq_cst);
        }
        ++sessions;
    }

    /// The quiet maps emptied, if they exist, and counted as fresh for the next PublishQuiet (BeginSession's part).
    void ClearQuietIfAny() {
        if (quiet != nullptr) {
            ClearQuiet();
            quiet_fresh = true;
        }
    }

    /// Sessions begun.
    [[nodiscard]] std::uint64_t Sessions() const noexcept {
        return sessions;
    }
    /// Parts cleared or renewed by a hand-out because no BeginSession ran since the last one (see the file comment).
    [[nodiscard]] std::uint64_t CreatorClears() const noexcept {
        return creator_clears;
    }

private:
    void ClearQuiet() {
        for (QuietPages* const owner : quiet_owners) {
            owner->Clear();
        }
        quiet->Clear();
    }

    // Owned, never freed (as the quiet maps always were): a reader that kept a pointer never sees freed memory. The
    // render marks, the pending positions and the live image bits are freed at the next BeginSession, when no reader of
    // them is left.
    QuietPages* quiet{};
    std::array<QuietPages*, QuietOwnerCount> quiet_owners{};
    HeldWriteMirror* mirror{};
    void (*clear_mirror)(HeldWriteMirror&){}; ///< HeldWriteMirror::Clear, set with the mirror
    UniformKeepPages* uniform_keeps{};
    RenderPages::Marks* marks{};
    PendingPositions* pending{};
    LiveImagePages* live_images{};
    ActiveReportPages* active_reports{};
    PendingPositions* registrations{}; ///< render_marks=verify only (CreateRegistrationShadow)
    /// RetireEpoch: moved by the live image's writer, read by the back.
    alignas(64) std::atomic<std::uint64_t> retire_epoch{};
    /// The render channel's published post counter (SetRetireSource); null with no render thread running.
    std::atomic<const std::atomic<std::uint64_t>*> retire_source{};
    GpuWrittenPages gpu_written;
    GpuWrittenPages gpu_reach;
    bool quiet_fresh{};
    bool mirror_fresh{};
    bool uniform_keeps_fresh{};
    std::uint64_t sessions{};
    std::uint64_t creator_clears{};
};

/// The process's ledger; constant-initialised (no guard on the accessors, like the function statics it replaces).
inline constinit PageLedger session_page_ledger{};

/// The bits of this emulation session. Written by the back (BufferCache), read by the front (DmaPusher).
[[nodiscard]] inline GpuWrittenPages& SessionGpuWrittenPages() {
    return session_page_ledger.GpuWritten();
}

/// docs/gpu-produced-data-plan.md 15.25 item 3: the pages the whole reach of a written binding covers, past its mark
/// too. Only to observe the limit the user accepted (GPU bytes past a binding's mark never reach a command list): an
/// entry with no page in the set above and a page here is counted and logged, never consumed. Same owner, publication
/// and session reset as the set above.
[[nodiscard]] inline GpuWrittenPages& SessionGpuReachPages() {
    return session_page_ledger.GpuReach();
}

/// The session maps published and empty: the quiet part of BeginSession, then PublishQuiet. For a caller with no
/// lifecycle (the tests); the rasterizer calls PublishQuiet and the lifecycle clears.
inline void BeginSessionQuietPages() {
    session_page_ledger.ClearQuietIfAny();
    session_page_ledger.PublishQuiet();
}

/// docs/critical-path-study.md 10.140 (U3) with 10.151: the texture cache's calls, under its lock (the writer of the
/// live image is whoever holds it). Each is a no-op while the ledger has no live image bits (render_thread off).
///
/// `Cache` is the cache's view of its own registration (TextureCache::LiveImageTable), with `Id` its image id:
///   bool Sparse(Id); Range Contiguous(Id): the device range, written only by ImageBase's constructor;
///   ForEachRecordedSegment(Id, visit(Range)): a registered sparse image's segments as its register mapped them
///     (sparse_views); a later GPU remap only marks the image Remapped, so these stay the pages it holds;
///   ForEachSegmentNow(Id, visit(Range)): the GPU mapping now (ForEachSparseSegment), only for an image not registered
///     yet (the image JoinImages makes, live before the overlaps leave);
///   ForEachViewInBuckets(Range, visit(Range, Id)): every view the cache's table (by 1 MiB) lists in the range's buckets.
namespace LiveImage {

/// The buffers the calls reuse, one per texture cache, under its lock.
struct Scratch {
    std::vector<Range> segments;
    std::vector<Range> leaving;
    std::vector<Range> staying;
    std::vector<PageRun> runs;
};

/// The device ranges that hold the image's pages (ForEachImageRange): the recorded segments of a registered sparse
/// image, the mapping now for one not registered yet. `out` is cleared first.
template <class Cache, class Id>
void CollectRanges(const Cache& cache, Id id, bool registered, Scratch& scratch, std::vector<Range>& out) {
    out.clear();
    scratch.segments.clear();
    const bool sparse = cache.Sparse(id);
    if (sparse) {
        const auto keep = [&scratch](const Range& segment) { scratch.segments.push_back(segment); };
        if (registered) {
            cache.ForEachRecordedSegment(id, keep);
        } else {
            cache.ForEachSegmentNow(id, keep);
        }
    }
    ForEachImageRange(cache.Contiguous(id), sparse, scratch.segments, [&out](const Range& range) { out.push_back(range); });
}

/// RegisterImage (registered: after it recorded the segments), and JoinImages for the image it makes, before the first
/// overlap leaves (not registered: `out` then is the `incoming` of each Leave). The image's ranges go live; `out` keeps
/// them.
template <class Cache, class Id>
void Arrive(PageLedger& ledger, const Cache& cache, Id id, bool registered, Scratch& scratch, std::vector<Range>& out) {
    LiveImagePages* const live = ledger.LiveImages();
    if (live == nullptr) {
        out.clear();
        return;
    }
    CollectRanges(cache, id, registered, scratch, out);
    // 10.153 U4 (render_marks=verify): the packet R registers the image for, by the same ranges; read by E after a guard
    // wait (RenderMarks::ShadowReadAhead). Only inside a posted packet (R): a lent draw or E's own registration is E's,
    // in order with its writes.
    PendingPositions* const registrations = ledger.RegistrationShadow();
    const std::uint64_t packet = RenderPages::playing_packet;
    for (const Range& range : out) {
        if (registrations != nullptr && packet != 0) {
            registrations->Raise(range.address, range.size, packet, PendingKind::Image);
        }
        live->Set(range.address, range.size);
    }
}

/// UnregisterImage, before the cache's table forgets the image: each page of the image that no other registered view
/// (nor `incoming`) touches takes the retire position first and goes off after (Retire).
template <class Cache, class Id>
void Leave(PageLedger& ledger, const Cache& cache, Id id, std::span<const Range> incoming, Scratch& scratch) {
    LiveImagePages* const live = ledger.LiveImages();
    PendingPositions* const pending = ledger.Pending();
    if (live == nullptr || pending == nullptr) {
        return;
    }
    CollectRanges(cache, id, true, scratch, scratch.leaving);
    scratch.staying.clear();
    for (const Range& range : scratch.leaving) {
        cache.ForEachViewInBuckets(range, [&scratch, id](const Range& view, Id owner) {
            if (owner != id) {
                scratch.staying.push_back(view);
            }
        });
    }
    LedgerWriter sink{*live, *pending, [&ledger] { return ledger.RetirePosition(); }, ledger.RetireEpochCounter()};
    Retire(sink, scratch.leaving, scratch.staying, incoming, scratch.runs);
}

/// JoinImages, after RegisterImage of the image it made (10.159 [D] of U3, adopted in 10.163): the sparse image went live
/// before its overlaps left by its GPU mapping then (`preliminary`, Arrive not registered), and RegisterImage translated
/// it again. A remap in between leaves preliminary pages that no registered view holds; each of them takes the retire
/// position and goes off (Retire), as if a view left. A page the image's recorded segments (or any other view) touch
/// stays. With the same mapping both times nothing changes (no position, no epoch).
template <class Cache>
void DropLeftover(PageLedger& ledger, const Cache& cache, std::span<const Range> preliminary, Scratch& scratch) {
    LiveImagePages* const live = ledger.LiveImages();
    PendingPositions* const pending = ledger.Pending();
    if (live == nullptr || pending == nullptr || preliminary.empty()) {
        return;
    }
    scratch.staying.clear();
    for (const Range& range : preliminary) {
        cache.ForEachViewInBuckets(range, [&scratch](const Range& view, const auto&) { scratch.staying.push_back(view); });
    }
    LedgerWriter sink{*live, *pending, [&ledger] { return ledger.RetirePosition(); }, ledger.RetireEpochCounter()};
    Retire(sink, preliminary, scratch.staying, {}, scratch.runs);
}

} // namespace LiveImage

/// docs/critical-path-study.md 10.140 (U4) with 10.142, 10.147 and 10.153: the policy render_marks, what the back's
/// stream-write guard asks before a write while R has packets to play. The pure decisions; the rasterizer reads the parts
/// and acts (ProbeStreamWrite, GuardStreamWrite).
namespace RenderMarks {

/// The modes of render_marks (core/policy_registry.h RenderMarks has the same values). Sticky: the render marks of before
/// decide (a page that ever held an image, a pool or a report: R plays everything first). Ledger: the ledger decides
/// (DecideStreamWrite). Verify: sticky decides and the ledger's answer is compared with it (Compare).
enum class Mode : std::uint8_t { Sticky = 0, Ledger = 1, Verify = 2 };

/// What the ledger holds about a range, read in the order of 10.153: the live image first (acquire), then the pending
/// position. A retire raises the position before it takes the bit off (release), so a reader that finds the bit gone
/// finds the position raised; read the other way round, a retire in between would show neither.
struct LedgerRead {
    bool live_image{};        ///< a page of the range holds a registered image now
    std::uint64_t position{}; ///< the newest pending position after `played`, 0 when none (not read with a live image)
};
/// `Live` has Any(address, size); `Pending` has PendingUpTo(address, size, played): LiveImagePages and PendingPositions.
template <class Live, class Pending>
[[nodiscard]] LedgerRead ReadRange(const Live& live, const Pending& pending, std::uint64_t address, std::uint64_t size,
                                   std::uint64_t played) {
    LedgerRead ledger_read;
    ledger_read.live_image = live.Any(address, size);
    if (ledger_read.live_image) {
        return ledger_read; // everything posted is waited for: the position adds nothing
    }
    ledger_read.position = pending.PendingUpTo(address, size, played);
    return ledger_read;
}

/// A hit with unconfirmed coverage must publish this packet in the pending positions. Recheck the epoch
/// after the bitmap scan so a retire cannot leave a confirmed entry based on bits it is about to clear.
template <class EpochReader>
[[nodiscard]] bool ConfirmImageCoverage(RenderPages::MarkedRangeCache::Surface& surface, const LiveImagePages& live,
                                        std::uint64_t epoch, EpochReader&& read_epoch) {
    if (!PageLedger::RetireEpochSettled(epoch)) {
        return false;
    }
    if (surface.confirmed && surface.confirmed_epoch == epoch) {
        return true;
    }
    surface.confirmed = !surface.ranges.empty() &&
                        std::ranges::all_of(surface.ranges, [&](const auto& range) {
                            return live.All(range.address, range.size);
                        }) &&
                        read_epoch() == epoch;
    if (surface.confirmed) {
        surface.confirmed_epoch = epoch;
    }
    return surface.confirmed;
}

/// What the guard waits for before the write lands.
enum class Wait : std::uint8_t {
    None,  ///< R may play on: the write runs ahead (stamped)
    UpTo,  ///< R plays up to `up_to`, a packet before the last posted; the write then runs ahead of the rest (stamped)
    All,   ///< R plays every posted packet (and E drains its carried reports), as the sticky guard does
};
struct StreamInputs {
    bool live_image{};        ///< ReadRange: an image registered now (any posted packet may sample it)
    bool shader{};            ///< a shader entry on the pages (the pipeline cache's question, as before)
    bool active_report{};     ///< a report made and not finished on a page (U4-B2), or the active index not fed
    std::uint64_t position{}; ///< the newest pending position after `played` of the pages and the kept pools, 0 none
    std::uint64_t played{};   ///< R's played count, read before the position
    std::uint64_t posted{};   ///< the last packet posted (E's: only E posts)
};
struct StreamDecision {
    Wait wait{Wait::None};
    std::uint64_t up_to{}; ///< the packet R must have played (UpTo, All: Posted())
};
/// The ledger's answer (render_marks=ledger decides by it; verify compares it). 10.142 U3-B1: a position may name the
/// packet after the last posted (a retire's PostedPublished() + 1, a carried report's Posted() + 1): it is clipped to
/// `posted`, which waits for everything posted (and the caller then drains what is carried, as the sticky guard does).
[[nodiscard]] constexpr StreamDecision DecideStreamWrite(const StreamInputs& in) noexcept {
    if (in.live_image || in.shader || in.active_report) {
        return {Wait::All, in.posted};
    }
    if (in.position > in.played) {
        const std::uint64_t up_to = (std::min)(in.position, in.posted);
        return {up_to >= in.posted ? Wait::All : Wait::UpTo, up_to};
    }
    return {Wait::None, in.played};
}

/// Why the ledger lets a write go (or waits less) where the sticky marks make R play everything (verify, by reason).
enum class Freed : std::uint8_t {
    ImageGone, ///< the sticky image mark holds a page whose image left (no live bit, no position after played)
    Played,    ///< every packet that marked the pages was played already
    Limited,   ///< the ledger waits, but only up to a packet before the last posted
    Count,
};
/// Why the ledger waits where the sticky guard runs ahead, on a page some sticky mark still holds (verify, apart from
/// disagree): the ledger asks what the sticky guard never asked.
enum class Stricter : std::uint8_t {
    RenderTarget,  ///< a render target position: the sticky guard does not ask the render target mark (AnyPostedUse)
    ActiveReport,  ///< a report made and not finished that no posted packet carries (made on E): no sticky mark
    Count,
};
/// render_marks=verify: the ledger's answer against the sticky one, for one write.
struct Comparison {
    bool disagree{};          ///< the ledger waits where no sticky mark holds a page (must never happen)
    bool freed{};             ///< the sticky guard waits for everything and the ledger less (counted by `reason`)
    Freed reason{Freed::Count};
    bool stricter{};          ///< the ledger waits where the sticky guard runs ahead (counted by `stricter_reason`)
    Stricter stricter_reason{Stricter::Count};
};
/// `sticky_waits`: the sticky guard's answer (AnyPostedUse: an image, pool or report mark; or a shader entry).
/// `sticky_target`: the sticky render target mark, which the guard does not ask but which is written next to every
/// render target position. `sticky_image`: the sticky image mark alone, for the reason.
[[nodiscard]] constexpr Comparison Compare(bool sticky_waits, bool sticky_target, bool sticky_image,
                                           const StreamInputs& in, const StreamDecision& ledger) noexcept {
    Comparison c;
    if (!sticky_waits) {
        if (ledger.wait != Wait::None) {
            if (sticky_target && !in.live_image && !in.shader && !in.active_report) {
                c.stricter = true;
                c.stricter_reason = Stricter::RenderTarget;
            } else if (in.active_report && !in.live_image && !in.shader && in.position <= in.played) {
                c.stricter = true;
                c.stricter_reason = Stricter::ActiveReport;
            } else {
                c.disagree = true;
            }
        }
        return c;
    }
    if (ledger.wait == Wait::All) {
        return c;
    }
    c.freed = true;
    if (ledger.wait == Wait::UpTo) {
        c.reason = Freed::Limited;
    } else {
        c.reason = sticky_image && !in.live_image ? Freed::ImageGone : Freed::Played;
    }
    return c;
}

/// render_marks=verify, E after the sticky wait (R played every packet up to `posted` at the probe): whether R registered
/// an image over the range for a packet the ledger would not have waited for, (ledger.up_to, posted]. Under the ledger
/// that image would have taken E's later bytes: the shadow of the declared read_ahead leftover (10.142 U3-B2).
/// `registrations` is the ledger's registration shadow (PendingUpTo answers a packet after `ledger.up_to`, or 0).
template <class Registrations>
[[nodiscard]] bool ShadowReadAhead(const Registrations& registrations, std::uint64_t address, std::uint64_t size,
                                   const StreamDecision& ledger) {
    const std::uint64_t registered = registrations.PendingUpTo(address, size, ledger.up_to);
    return registered != 0;
}

/// render_marks=verify, R running a counter report while it plays `packet`: the report's page must be covered, its
/// pending position at `packet` or later (the back raised it when it posted or carried the report). False: uncovered.
template <class Pending>
[[nodiscard]] bool ReportCovered(const Pending& pending, std::uint64_t address, std::uint64_t bytes,
                                 std::uint64_t packet) {
    return packet == 0 || pending.PendingUpTo(address, bytes, packet - 1) != 0;
}

/// 10.163 (U4): the sticky marks' questions of the other three consumers (the rasterizer's DecideExactFlush,
/// DecidePayloadOnEngine and MacroQueryReadIsStale), answered by the ledger: the live image first, then the positions by
/// their sticky kind ("a pending use of kind K": kind K and a position after `played`). Each answer is at most the sticky
/// mark's (the kinds are written next to those marks, the live bit next to the image mark), so the ledger only frees.
/// An image: one registered now, a page whose last image left for a packet R has not played, or a posted copy's surface.
template <class Live, class Pending>
[[nodiscard]] bool LedgerImage(const Live& live, const Pending& pending, std::uint64_t address, std::uint64_t size,
                               std::uint64_t played) {
    return live.Any(address, size) ||
           pending.PendingUpTo(address, size, played, PendingKind::Image | PendingKind::Blit) != 0;
}
/// A render target of a posted draw or clear, or a posted copy's surface, that R has not played.
template <class Pending>
[[nodiscard]] bool LedgerRenderTarget(const Pending& pending, std::uint64_t address, std::uint64_t size,
                                      std::uint64_t played) {
    return pending.PendingUpTo(address, size, played, PendingKind::RenderTarget | PendingKind::Blit) != 0;
}
/// A descriptor pool of a posted draw R has not played (the caller adds the kept pools' last uses, which are E's).
template <class Pending>
[[nodiscard]] bool LedgerPool(const Pending& pending, std::uint64_t address, std::uint64_t size, std::uint64_t played) {
    return pending.PendingUpTo(address, size, played, PendingKind::Pool) != 0;
}
/// "A report's page" (the macro read's qualifier, a classification and not a pending use): a page that ever took a
/// posted report, as the sticky report mark, which is written in the same places.
template <class Pending>
[[nodiscard]] bool LedgerReportPage(const Pending& pending, std::uint64_t address, std::uint64_t size) {
    return pending.HasKind(address, size, PendingKind::Report);
}

/// The consumers render_marks moves to the ledger besides the stream-write guard (10.163).
enum class Consumer : std::uint8_t {
    ExactFlush,      ///< FlushRegion's exact_query_flush (DecideExactFlush)
    PayloadOnEngine, ///< a Payload report run on E (DecidePayloadOnEngine)
    MacroRead,       ///< a macro's stale read of a report page (MacroQueryReadIsStale)
    Count,
};
/// render_marks=verify, one consumer's decision: `sticky_free` and `ledger_free` say whether each answer lets E go on
/// without catching R up. The ledger catching up where the sticky marks go on is a disagreement (must never happen).
struct ConsumerComparison {
    bool disagree{};
    bool freed{}; ///< the sticky marks catch up and the ledger goes on (what the ledger mode would gain)
};
[[nodiscard]] constexpr ConsumerComparison CompareConsumer(bool sticky_free, bool ledger_free) noexcept {
    return {sticky_free && !ledger_free, !sticky_free && ledger_free};
}

/// The counters of render_marks (relaxed; the "Render marks" line). Rates are taken every window; the alarms (disagree,
/// shadow_read_ahead, uncovered: each must be 0) are process totals.
struct Counters {
    std::atomic<std::uint64_t> waits_all{};      ///< guard waits for everything posted (ledger)
    std::atomic<std::uint64_t> waits_up_to{};    ///< guard waits limited to a position (ledger)
    std::atomic<std::uint64_t> runs_ahead{};     ///< writes the ledger lets run ahead with R behind (ledger)
    std::atomic<std::uint64_t> compared{};       ///< writes compared (verify)
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(Freed::Count)> freed{}; ///< verify, by reason
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(Stricter::Count)> stricter{}; ///< verify, by reason
    std::atomic<std::uint64_t> pool_uses{};      ///< kept pool last uses written at a post (not sticky)
    std::atomic<std::uint64_t> memo_hits{}, memo_confirmed{}, memo_raised{}, memo_allocations{};
    std::atomic<std::uint64_t> rt_remarks{};     ///< render target markings the retire epoch forced (not sticky)
    std::atomic<std::uint64_t> report_feeds{};   ///< reports fed to the active index with exact_query_flush off
    std::atomic<std::uint64_t> disagree{};          ///< process: the ledger waits where sticky runs ahead
    std::atomic<std::uint64_t> shadow_read_ahead{}; ///< process: images the ledger would have let read later bytes
    std::atomic<std::uint64_t> uncovered{};         ///< process: reports R ran over a page with no position
    /// verify, by Consumer: decisions compared, and those the ledger would have let go on (rates).
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(Consumer::Count)> consumer_compared{};
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(Consumer::Count)> consumer_freed{};
    /// process, by Consumer: the ledger catches up where the sticky marks go on (each must be 0)
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(Consumer::Count)> consumer_disagree{};

    /// Single-writer increment (E only, taken on E by MaybeReport): avoids a LOCK XADD per draw.
    static void AddSingleWriter(std::atomic<std::uint64_t>& counter, std::uint64_t value) noexcept {
        counter.store(counter.load(std::memory_order_relaxed) + value, std::memory_order_relaxed);
    }
};
inline Counters counters;

struct Snapshot {
    std::uint64_t memo_hits{}, memo_confirmed{}, memo_raised{}, memo_allocations{};
    std::uint64_t waits_all{}, waits_up_to{}, runs_ahead{}, compared{}, pool_uses{}, rt_remarks{}, report_feeds{};
    std::array<std::uint64_t, static_cast<std::size_t>(Freed::Count)> freed{};
    std::array<std::uint64_t, static_cast<std::size_t>(Stricter::Count)> stricter{};
    std::uint64_t disagree{}, shadow_read_ahead{}, uncovered{};
    std::array<std::uint64_t, static_cast<std::size_t>(Consumer::Count)> consumer_compared{}, consumer_freed{},
        consumer_disagree{};
    [[nodiscard]] bool Alarm() const noexcept {
        std::uint64_t consumers = 0;
        for (const std::uint64_t value : consumer_disagree) {
            consumers += value;
        }
        return disagree + shadow_read_ahead + uncovered + consumers != 0;
    }
};
[[nodiscard]] inline Snapshot Take(Counters& c = counters) {
    const auto take = [](std::atomic<std::uint64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
    Snapshot s;
    s.waits_all = take(c.waits_all);
    s.waits_up_to = take(c.waits_up_to);
    s.runs_ahead = take(c.runs_ahead);
    s.compared = take(c.compared);
    s.pool_uses = take(c.pool_uses);
    s.memo_hits = take(c.memo_hits);
    s.memo_confirmed = take(c.memo_confirmed);
    s.memo_raised = take(c.memo_raised);
    s.memo_allocations = take(c.memo_allocations);
    s.rt_remarks = take(c.rt_remarks);
    s.report_feeds = take(c.report_feeds);
    for (std::size_t i = 0; i < s.freed.size(); ++i) {
        s.freed[i] = take(c.freed[i]);
    }
    for (std::size_t i = 0; i < s.stricter.size(); ++i) {
        s.stricter[i] = take(c.stricter[i]);
    }
    s.disagree = c.disagree.load(std::memory_order_relaxed);
    s.shadow_read_ahead = c.shadow_read_ahead.load(std::memory_order_relaxed);
    s.uncovered = c.uncovered.load(std::memory_order_relaxed);
    for (std::size_t i = 0; i < s.consumer_compared.size(); ++i) {
        s.consumer_compared[i] = take(c.consumer_compared[i]);
        s.consumer_freed[i] = take(c.consumer_freed[i]);
        s.consumer_disagree[i] = c.consumer_disagree[i].load(std::memory_order_relaxed);
    }
    return s;
}
/// The "Render marks" line (rates per second of the window, alarms as process totals).
[[nodiscard]] inline std::string FormatLine(const Snapshot& s, Mode mode, double seconds) {
    const auto rate = [seconds](std::uint64_t value) {
        return std::to_string(seconds > 0 ? static_cast<std::uint64_t>(static_cast<double>(value) / seconds + 0.5)
                                          : value) +
               "/s";
    };
    std::string line = "Render marks: mode=";
    line += mode == Mode::Ledger ? "ledger" : mode == Mode::Verify ? "verify" : "sticky";
    if (mode == Mode::Ledger) {
        line += "; guard waits all " + rate(s.waits_all) + ", up to a position " + rate(s.waits_up_to) +
                ", runs ahead " + rate(s.runs_ahead);
    }
    if (mode == Mode::Verify) {
        line += "; compared " + rate(s.compared) + ", freed (image gone " +
                rate(s.freed[static_cast<std::size_t>(Freed::ImageGone)]) + ", played " +
                rate(s.freed[static_cast<std::size_t>(Freed::Played)]) + ", limited " +
                rate(s.freed[static_cast<std::size_t>(Freed::Limited)]) + "), stricter (render target " +
                rate(s.stricter[static_cast<std::size_t>(Stricter::RenderTarget)]) + ", active report " +
                rate(s.stricter[static_cast<std::size_t>(Stricter::ActiveReport)]) + "); disagree " +
                std::to_string(s.disagree) + ", shadow_read_ahead " +
                std::to_string(s.shadow_read_ahead) + ", uncovered " + std::to_string(s.uncovered) +
                " (process; each must be 0)";
        const auto by_consumer = [&rate](const std::array<std::uint64_t, static_cast<std::size_t>(Consumer::Count)>& values,
                                         bool as_rate) {
            static constexpr const char* names[] = {"flush ", ", payload ", ", macro "};
            std::string out;
            for (std::size_t i = 0; i < values.size(); ++i) {
                out += names[i];
                out += as_rate ? rate(values[i]) : std::to_string(values[i]);
            }
            return out;
        };
        line += "; consumers compared (" + by_consumer(s.consumer_compared, true) + "), freed (" +
                by_consumer(s.consumer_freed, true) + "), disagree (" + by_consumer(s.consumer_disagree, false) +
                "; process, each must be 0)";
    }
    if (mode != Mode::Sticky) {
        line += "; marking: pool last uses " + rate(s.pool_uses) + ", targets marked again after a retire " +
                rate(s.rt_remarks);
    }
    line += "; reports fed to the active index with exact_query_flush off " + rate(s.report_feeds);
    if (s.memo_hits || s.memo_confirmed || s.memo_raised || s.memo_allocations) {
        line += "; image memo (hits " + rate(s.memo_hits) + ", confirmed " + rate(s.memo_confirmed) +
                ", raised " + rate(s.memo_raised) + ", allocations " + rate(s.memo_allocations) + ")";
    }
    return line;
}

} // namespace RenderMarks

/// The emulator, before the first Reset (core.cpp): Reset begins this ledger from then on.
inline void AttachSessionPageLedger(SessionLifecycle& lifecycle) {
    lifecycle.SetPageLedger(&session_page_ledger, [](PageLedger& ledger) { ledger.BeginSession(); });
}

} // namespace VideoCommon
