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
//
// One begin per session: SessionLifecycle::Reset (Load, control thread, before the kernel, the GPU or any thread of the
// session exists) calls BeginSession, which clears every part that exists and drops the render marks. The parts whose
// existence depends on the backend, a policy or the device are handed out where they were created before, at the same
// moment, so a reader finds null exactly where it did: the quiet maps when the Vulkan rasterizer is built (PublishQuiet),
// the mirror when the buffer cache is built with held_write_answer=mirror (AttachHeldWriteMirror), the render marks when
// the render thread starts (CreateRenderMarks). A part handed out a second time with no BeginSession in between (only
// when Reset was refused: a Load over a running session, a counted violation) is cleared by that hand-out, as its
// creator did before; counted in CreatorClears().
//
// Threads: every member function runs on the control thread while no other thread of the session exists (Reset, the
// renderer's construction); the parts keep their own protocols for the threads that use them. Pure (standard library and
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
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <vector>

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
/// Memory: 2^22 pages for the 34-bit device space would be 16 MiB of u32. The table is split into chunks of
/// kChunkPages positions (4 KiB, one host page), made the first time a write reaches them: an untouched chunk costs a
/// null pointer (4096 of them, 32 KiB) and reads as no position. A chunk is published by a compare-exchange
/// (acq_rel: its zeroed positions are seen before it) and the loser frees its own; chunks live until the part is freed
/// (BeginSession, when no reader is left).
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
            delete[] chunk.load(std::memory_order_relaxed);
        }
    }

    /// A writer: every page of [address, address + size) is pending until at least `packet`. Pages past the space: none.
    void Raise(std::uint64_t address, std::uint64_t size, std::uint64_t packet) {
        ForEachChunkRun(address, size, [&](std::size_t chunk_index, std::size_t first, std::size_t last) {
            Chunk* const chunk = TakeChunk(chunk_index);
            for (std::size_t page = first; page <= last; ++page) {
                (void)RenderPages::RaiseSerial(chunk[page % kChunkPages], packet);
            }
        });
    }

    /// Any thread: the newest position of the range still after `played` (a packet R has not played yet), or 0 when
    /// none is. A position above Posted() names a packet not posted yet (a carried report): the caller posts before it
    /// waits.
    [[nodiscard]] std::uint64_t PendingUpTo(std::uint64_t address, std::uint64_t size, std::uint64_t played) const {
        std::uint64_t newest = 0;
        ForEachChunkRun(address, size, [&](std::size_t chunk_index, std::size_t first, std::size_t last) {
            const Chunk* const chunk = chunks[chunk_index].load(std::memory_order_acquire);
            if (chunk == nullptr) {
                return; // never written: no position
            }
            for (std::size_t page = first; page <= last; ++page) {
                const std::uint32_t distance =
                    RenderPages::SerialDistance(chunk[page % kChunkPages].load(std::memory_order_relaxed), played);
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

    /// Chunks made so far (each 4 KiB of positions); what the part occupies past its pointer table.
    [[nodiscard]] std::uint64_t ChunksMade() const noexcept {
        return chunks_made.load(std::memory_order_relaxed);
    }

private:
    using Chunk = std::atomic<std::uint32_t>;

    Chunk* TakeChunk(std::size_t index) {
        Chunk* chunk = chunks[index].load(std::memory_order_acquire);
        if (chunk != nullptr) {
            return chunk;
        }
        Chunk* const fresh = new Chunk[kChunkPages]{};
        if (chunks[index].compare_exchange_strong(chunk, fresh, std::memory_order_acq_rel, std::memory_order_acquire)) {
            chunks_made.fetch_add(1, std::memory_order_relaxed);
            return fresh;
        }
        delete[] fresh; // another writer made it first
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
    /// and the same life, so one hand-out). Kept until the next BeginSession.
    [[nodiscard]] RenderPages::Marks& CreateRenderMarks() {
        if (marks != nullptr) {
            delete marks;
            ++creator_clears;
        }
        delete pending;
        marks = new RenderPages::Marks();
        pending = new PendingPositions();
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

    // ---- The session ------------------------------------------------------------------------------------------------

    /// SessionLifecycle::Reset, with no thread of the session alive: every part that exists is cleared (the quiet maps
    /// and the mirror, as their creator cleared or renewed them before; the sticky pages, as core.cpp did) and the render
    /// marks and the pending positions are dropped. What is published stays published.
    void BeginSession() {
        ClearQuietIfAny();
        if (mirror != nullptr) {
            clear_mirror(*mirror);
            mirror_fresh = true;
        }
        gpu_written.Clear();
        gpu_reach.Clear();
        delete marks;
        marks = nullptr;
        delete pending;
        pending = nullptr;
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
    // render marks and the pending positions are freed at the next BeginSession, when no reader of them is left.
    QuietPages* quiet{};
    std::array<QuietPages*, QuietOwnerCount> quiet_owners{};
    HeldWriteMirror* mirror{};
    void (*clear_mirror)(HeldWriteMirror&){}; ///< HeldWriteMirror::Clear, set with the mirror
    RenderPages::Marks* marks{};
    PendingPositions* pending{};
    GpuWrittenPages gpu_written;
    GpuWrittenPages gpu_reach;
    bool quiet_fresh{};
    bool mirror_fresh{};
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

/// The emulator, before the first Reset (core.cpp): Reset begins this ledger from then on.
inline void AttachSessionPageLedger(SessionLifecycle& lifecycle) {
    lifecycle.SetPageLedger(&session_page_ledger, [](PageLedger& ledger) { ledger.BeginSession(); });
}

} // namespace VideoCommon
