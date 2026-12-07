// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <atomic>
#include <cstring>
#include <functional>
#include <memory>
#include <span>
#include <thread>
#include <type_traits>
#include <vector>

#include "common/common_types.h"
#include "video_core/engines/acquire_answer.h"
#include "video_core/macro_read_md.h"
#include "video_core/macro_read_sim.h"
#include "video_core/render_thread.h"
#include "video_core/ring_publish.h"

namespace Core {
class System;
}

namespace Tegra::Engines {
class EngineInterface;
}

namespace VideoCommon {
namespace CmdDiag { struct Observation; }

// Splits the GPU thread in two (ported from Eglantine's gpu_split, NX2_GPU_THREAD_SPLIT.md).
// The GPU thread (the front) takes the CPU's commands, parses command lists and runs the puller;
// engine method calls and everything behind them (register state, draws, dispatches, the
// rasterizer and its caches) run in order on a second thread (the back), fed through a
// single-producer single-consumer ring. Work the front would do on back-owned state is deferred
// into the same ring; the front waits for the back to catch up (Drain) only where it needs a
// result from that state, e.g. a semaphore it acquires or memory a macro reads.
//
// EDEN_GPU_SPLIT=2 (the default) also runs the 3D and compute engines' macros on the front,
// against copies of the registers they read (Maxwell3D and KeplerCompute Front*), and sends the
// writes they make. EDEN_GPU_SPLIT=1 keeps the macros on the back; EDEN_GPU_SPLIT=0 runs
// everything on one thread. Only for Switch 2 channels, Vulkan and a non-accurate GPU.
class GpuSplit {
    friend struct CommandListDiagnosticHarness;
public:
    static GpuSplit& Get() {
        return instance;
    }

    /// A channel with the Switch 2 ABI submitted work: the split may start.
    static void NoteNativeChannel() {
        native_channel_seen.store(true, std::memory_order_relaxed);
    }

    /// Whether the front sends work to the back (front thread only).
    [[nodiscard]] bool Active() const {
        return active;
    }
    /// Whether the front runs the engines' macros (EDEN_GPU_SPLIT=2).
    [[nodiscard]] bool FrontMacros() const {
        return front_macros;
    }

    /// Starts the back thread once the split is wanted and allowed, and stops it when the
    /// settings stop allowing it. Called by the front between commands.
    void MaybeStart(Core::System& system);
    /// Stops the back thread. `session_end`: the emulation session ends (the engines may be gone).
    void Stop(bool session_end = true);
    /// Runs `leave` on the front when the split stops mid-session: an engine whose macros the
    /// front ran takes them back for one thread.
    void OnStop(std::function<void()>&& leave);

    /// An engine method write, executed as DmaPusher would (method sink, ConsumeSink, call).
    /// `segment`: the engine's current_dma_segment for the call, when the engine reads it.
    void Method(Tegra::Engines::EngineInterface* engine, u32 method, u32 argument, bool is_last,
                const GPUVAddr* segment) {
        if (segment == nullptr && BatchWrite(engine, method, argument, false)) {
            return;
        }
        SelectEngine(engine);
        const size_t words = segment != nullptr ? 2 : 1;
        u64* const entry = Reserve(words);
        entry[0] = static_cast<u64>(Kind::Method) | (is_last ? IsLast : 0) |
                   (segment != nullptr ? HasSegment : 0) | (u64{method & 0xffff} << 8) |
                   (u64{argument} << 32);
        if (segment != nullptr) {
            entry[1] = *segment;
        }
        Commit(words);
        NoteOtherEngineEntry(method, &argument, 1);
        NoteCutWriter(RenderThread::CutRingEntry::Method, engine, method);
    }
    void MultiMethod(Tegra::Engines::EngineInterface* engine, u32 method, const u32* words,
                     u32 amount, u32 methods_pending, const GPUVAddr* segment,
                     CmdDiag::Observation* observation = nullptr, size_t word_offset = 0);
    /// A write made by a macro: CallMethod without the method sink, as the engines' macros do. `quiet`
    /// (docs/draw-path-plan.md 23, RR1 item 1; only Maxwell3D sends it): the method executes nothing, so the back may apply
    /// the write with Maxwell3D::ApplyQuietMacroWrite instead of CallMethod (it checks the claim again).
    void MacroWrite(Tegra::Engines::EngineInterface* engine, u32 method, u32 argument, bool quiet = false) {
        if (quiet && BatchWrite(engine, method, argument, true)) {
            return;
        }
        if (!quiet && RunWrite(engine, method, argument)) {
            return;
        }
        SelectEngine(engine);
        u64* const entry = Reserve(1);
        entry[0] = static_cast<u64>(Kind::Method) | IsLast | Direct | (quiet ? Quiet : 0) |
                   (u64{method & 0xffff} << 8) | (u64{argument} << 32);
        Commit(1);
        NoteOtherEngineEntry(method, &argument, 1);
        NoteCutWriter(RenderThread::CutRingEntry::MacroWrite, engine, method);
    }

    /// Runs `func` on the back after everything sent before it. Must be trivially copyable. For the statistics of
    /// docs/draw-path-plan.md 14.1 (MD-0) it is a deferred call whose effect on guest memory is not classified.
    template <typename Func>
    void Defer(const Func& func) {
        DeferEntry(func);
        if (macro_sim != nullptr) [[unlikely]] {
            macro_sim->NoteDeferred(write_position);
        }
    }
    /// Defer for a function that writes no guest memory, or whose writes the caller noted itself (MD-0 counts it as
    /// nothing; the macro end of the 3D engine: its draw was noted when sent).
    /// Defer for a function that writes guest memory in a range the front does not follow (MD, 14.3: the compute
    /// engine's upload_state.FlushPartial): every snapshot of the macro memory reads is dropped.
    template <typename Func>
    void DeferUnranged(const Func& func) {
        Defer(func);
        NoteExternalQmdWriter(write_position, 5);
        if (macro_md != nullptr) [[unlikely]] {
            macro_md->NoteUnranged(write_position, MacroReadSim::Source::Defer);
        }
    }
    /// Same as DeferUnranged for macro_sim/macro_md, without poisoning external_qmd_writer_pos
    /// (used by KeplerCompute::FrontNoteFlush which already places its exact upload range in FrontQmdView).
    template <typename Func>
    void DeferUnrangedNoQmd(const Func& func) {
        Defer(func);
        if (macro_md != nullptr) [[unlikely]] {
            macro_md->NoteUnranged(write_position, MacroReadSim::Source::Defer);
        }
    }
    template <typename Func>
    void DeferClassified(const Func& func) {
        DeferEntry(func);
    }
    /// The end of a front macro that wrote and issues nothing else: what DeferClassified([engine] { ClearNativeFailures(engine); })
    /// did, as an entry with no callable (header, engine). Same ring position, same MD-0 and MD notes (none: it writes no
    /// guest memory); the back clears the engine's failure flags inline, with no thunk call.
    void MacroEnd(Tegra::Engines::EngineInterface* engine) {
        u64* const entry = Reserve(2);
        entry[0] = static_cast<u64>(Kind::MacroEnd);
        entry[1] = reinterpret_cast<u64>(engine);
        Commit(2);
    }
    /// Runs `thunk(payload)` on the back after everything sent before it; the payload is `head` (trivially copyable) then
    /// the words of `first` and of `second`, packed (policy macro_on_back: a macro call queued whole). Like
    /// DeferClassified, nothing is noted for MD-0 and MD: the caller's call writes no guest memory. The caller bounds
    /// the words so that the entry fits the ring (macro_on_back.h MaxParameters).
    template <typename Head>
    void DeferWords(void (*thunk)(const u64*), const Head& head, std::span<const u32> first,
                    std::span<const u32> second) {
        static_assert(std::is_trivially_copyable_v<Head> && alignof(Head) <= alignof(u64));
        constexpr size_t head_words = (sizeof(Head) + sizeof(u64) - 1) / sizeof(u64);
        const size_t words = first.size() + second.size();
        const size_t payload = head_words + (words + 1) / 2;
        u64* const entry = Reserve(2 + payload);
        entry[0] = static_cast<u64>(Kind::Call) | (u64{payload} << 8);
        entry[1] = reinterpret_cast<u64>(thunk);
        std::memcpy(entry + 2, &head, sizeof(Head));
        u32* const packed = reinterpret_cast<u32*>(entry + 2 + head_words);
        if (!first.empty()) {
            std::memcpy(packed, first.data(), first.size_bytes());
        }
        if (!second.empty()) {
            std::memcpy(packed + first.size(), second.data(), second.size_bytes());
        }
        Commit(2 + payload);
        NoteCutWriter(RenderThread::CutRingEntry::Call, nullptr, 0);
    }
    /// The words DeferWords packed after a `Head`, as the back's thunk reads them.
    template <typename Head>
    [[nodiscard]] static const u32* DeferredWords(const u64* payload) {
        return reinterpret_cast<const u32*>(payload + (sizeof(Head) + sizeof(u64) - 1) / sizeof(u64));
    }
    void DeferFunction(std::function<void()>&& func);
    bool TryCommandCapture(void (*execute)(void*), void* context);


    /// On one GPU thread DmaPusher clears the channel's native failure flags after each method
    /// (HasFailedNativeWork): a failure only skips the draws of the method that failed. The back
    /// does it after each method it executes, and the front's macros at their end.
    static void ClearNativeFailures(Tegra::Engines::EngineInterface* engine);

    /// Makes what was sent visible to the back. Includes uncommitted words in an open batch/run entry so
    /// per-word front notes keep monotonic non-stale positions without breaking Kind::Run coalescing.
    u64 CommandCapturePosition() const { return write_position + PendingWords(); }
    /// Front thread: true when GPUBack has already consumed every word written so far (a DrainBack costs 0 us).
    [[nodiscard]] bool BackIdle() const noexcept {
        return PendingWords() == 0 && consumed.load(std::memory_order_acquire) >= write_position;
    }
    /// docs/draw-path-plan.md 27 (C-3): the ring position the back has executed up to, as it last published it (a lower
    /// bound: it stores it every 4096 words and when it runs dry, always at an entry boundary). The acquire load pairs
    /// with the back's seq_cst store (StoreConsumed), so guest memory the back wrote while running the entries below
    /// it is visible to a read made after this call. Front only (a read of the back's atomic; no state changes).
    [[nodiscard]] u64 ConsumedNow() const {
        return consumed.load(std::memory_order_acquire);
    }
    /// docs/draw-path-plan.md 27 (C-3 relaxed, policy acquire_answer=noted|verify): the releases the front sent, by device
    /// word, null with the policy at drain or while the split is stopped. Front thread only.
    [[nodiscard]] const Tegra::Engines::AcquireAnswer::ReleaseNotes* ReleaseNotes() const {
        return release_notes.get();
    }
    /// C-3 relaxed: a puller semaphore release of `bytes` bytes of `payload` to `device_address` was just sent (noted at
    /// the position after its entry); `translation`: the address space and mapping generation it was translated in
    /// (C3-B2). Nothing without the notes. Front only.
    void NoteRelease(u64 device_address, u32 payload, u64 bytes,
                     Tegra::Engines::AcquireAnswer::Translation translation,
                     Tegra::Engines::AcquireAnswer::Producer producer = Tegra::Engines::AcquireAnswer::Producer::Puller) {
        if (release_notes != nullptr) [[unlikely]] {
            release_notes->NoteRelease(device_address, payload, bytes, write_position, translation, producer);
        }
    }
    /// SL-4 (front_release_notes=all): `bytes` bytes from `device_address` were just written with values the front cannot
    /// tell (ReleaseNotes::NoteUnknown). Front only.
    void NoteUnknownRelease(u64 device_address, u64 bytes, Tegra::Engines::AcquireAnswer::Translation translation,
                            Tegra::Engines::AcquireAnswer::Producer producer) {
        if (release_notes != nullptr) [[unlikely]] {
            release_notes->NoteUnknown(device_address, bytes, write_position, translation, producer);
        }
    }
    /// SL-4: a release the front cannot place at all (no address) was just sent: see ReleaseNotes::NoteBlind. Front only.
    void NoteBlindRelease() {
        if (release_notes != nullptr) [[unlikely]] {
            release_notes->NoteBlind(write_position);
        }
    }
    /// SL-4 (docs/critical-path-study.md 8.6): the notes exist and front_release_notes=all: the front also notes 3D
    /// reports, copy semaphores and PCAS-launched QMD releases. Read at each start. Front only.
    [[nodiscard]] bool AllReleaseNotes() const {
        return all_release_notes;
    }
    /// The number of times the split started (front only): what the front copies of engine registers it keeps outside
    /// the engines (DmaPusher's copy of the copy engine's semaphore) are stamped with, since a stopped split leaves the
    /// engine's registers to the one-thread path.
    [[nodiscard]] u64 Starts() const {
        return starts;
    }
    /// C3-E2: a QMD reduction (add) of `delta` into the word at `device_address` was just sent (see
    /// ReleaseNotes::NoteAdd). Reads what the back published at the word now. Front only.
    void NoteReleaseAdd(u64 device_address, u32 delta, Tegra::Engines::AcquireAnswer::Translation translation) {
        if (release_notes != nullptr) [[unlikely]] {
            release_notes->NoteAdd(device_address, delta, write_position, translation, ConsumedNow(),
                                   Tegra::Engines::AcquireAnswer::SessionPublishedWords().At(device_address));
        }
    }
    /// C-3 relaxed: an acquire was met by a release still queued at `position`: what the front reads after the acquire
    /// (the next command list entry, WaitListCut) waits for the back to run the work sent before that release, as the
    /// drain it replaces did (the reference's NoteSync(release)). The cut epoch and the MD snapshots do not move: the
    /// drain did not move them either. Front only.
    void NoteQueuedRelease(u64 position) {
        ClosePending();
        // A position past what was sent would make WaitListCut wait forever: never more than write_position.
        position = (std::min)(position, write_position);
        if (active && position > cut_target) {
            cut_target = position;
        }
        // docs/critical-path-study.md 10.129 N2, list_cut_target=verify: the target writer would wait for is raised as
        // well (cut_target above is sync's there); nothing reads it in the other modes.
        if (active && position > cut_writer_target) {
            cut_writer_target = position;
        }
    }
    /// C-3 relaxed, statistics only: the position after the last entry sent to a compute engine while the notes exist (0:
    /// none). Front only.
    [[nodiscard]] u64 LastComputeEntry() const {
        return last_compute_entry;
    }
    /// docs/draw-path-plan.md 14.1 (MD-0), statistics only: the front's simulation of the macro memory reads, null while
    /// the line that prints it does not (or the front does not run macros). Front thread only.
    [[nodiscard]] MacroReadSim::Simulation* MacroSim() const { return macro_sim.get(); }
    /// docs/draw-path-plan.md 14.3 (MD), policy macro_memory_reads=verify|snapshot: the front's mechanism, null with the
    /// policy at drain or without front macros (EDEN_GPU_SPLIT other than 2, OpenGL, null backend: the split does not start). Front thread only.
    [[nodiscard]] MacroReadMd::Mechanism* MacroMd() const { return macro_md.get(); }
    /// Whether the 3D engine's entry sites note what they send (the simulation or the mechanism exists): one test per
    /// entry with both off.
    [[nodiscard]] bool FrontNotes() const { return front_notes; }
    /// MD: an entry to a 3D engine that did not go through the front's notes (its macros do not run on the front): a
    /// writer without a range. Called after the entry was sent. Front only.
    void NoteUnnoted3DEntry() {
        NoteExternalQmdWriter(CommandCapturePosition(), 6);
        if (macro_md != nullptr) [[unlikely]] {
            macro_md->NoteUnranged(CommandCapturePosition(), MacroReadSim::Source::Unnoted3D);
        }
    }
    struct ExternalQmdRange {
        u64 device_begin{};
        u64 device_end{};
        u64 position{};
    };
    static constexpr size_t ExternalQmdRangeCap = 64;

    /// Position of the newest unranged non-compute entry that may have written guest memory outside
    /// the compute QMD view (unmapped/block-linear DMA/2D/inline uploads, unnoted 3D entries, etc.). Front only.
    [[nodiscard]] u64 LastExternalQmdWriterPos() const noexcept {
        return last_external_qmd_writer_pos;
    }
    [[nodiscard]] u8 LastExternalQmdWriterSrc() const noexcept {
        return last_external_qmd_writer_src;
    }
    [[nodiscard]] u64 ExternalQmdRangeSeq() const noexcept {
        return external_qmd_range_seq;
    }
    [[nodiscard]] std::span<const ExternalQmdRange> ExternalQmdRanges() const noexcept {
        return external_qmd_ranges;
    }
    /// Marks that a non-compute entry just sent may write arbitrary guest memory (for FrontQmdView).
    void NoteExternalQmdWriter(u64 pos = 0, u8 src = 0) noexcept {
        const u64 p = pos != 0 ? pos : CommandCapturePosition();
        if (p > last_external_qmd_writer_pos) {
            last_external_qmd_writer_pos = p;
            last_external_qmd_writer_src = src;
        }
    }
    /// Marks that a non-compute entry just sent writes only the known device range [dev_begin, dev_end).
    void NoteExternalQmdWriteRange(u64 dev_begin, u64 dev_end, u64 pos = 0) noexcept {
        if (dev_end <= dev_begin) {
            return;
        }
        const u64 p = pos != 0 ? pos : CommandCapturePosition();
        external_qmd_ranges[external_qmd_range_seq % ExternalQmdRangeCap] = {dev_begin, dev_end, p};
        ++external_qmd_range_seq;
    }
    /// MD: a host-level wait on the front (the puller's WaitForIdle, a list cut): the snapshots taken before it are
    /// dropped. `source`: who, for the statistics.
    void NoteHostWait(MacroReadSim::Source source) {
        if (macro_md != nullptr) [[unlikely]] {
            macro_md->NoteHostWait(source);
        }
    }
    void Publish();
    /// Waits until the back executed everything sent so far. `site`: the caller, for statistics
    /// (VideoCommon::BackStats::DrainSite). Returns whether it found the back with work (it waited); false when the split
    /// is off or the back had run everything already (docs/gpu-produced-data-plan.md 15.51 (b), only for statistics).
    bool Drain(u32 site = 0);
    /// Waits until the back consumed every entry before `position` (a CommandCapturePosition taken earlier): narrower
    /// than Drain, which waits for everything sent. Entries sent after `position` may still be queued or running, so the
    /// front may only use back state that no entry after `position` changes (policy macro_on_back: a register whose last
    /// writer before the wait is a back-run macro at or before `position`). The acquire load of `consumed` pairs with the
    /// back's seq_cst store: what the back did running those entries is visible after the call. `site`: the caller
    /// (VideoCommon::BackStats::DrainSite), counted with its time like Drain's sites. Returns whether it waited; sets
    /// LastDrainTicks then (statistics on). A position past what was sent is a caller's error: logged, and it waits for
    /// everything sent. Front only; the front holds no cache lock here.
    bool WaitUntil(u64 position, u32 site);
    /// Statistics only: the Stamp() ticks the last Drain (or WaitUntil) that returned true waited; set only while BackStats::Enabled()
    /// (stale otherwise: read it only right after such a Drain with the statistics on). Front only.
    [[nodiscard]] u64 LastDrainTicks() const {
        return last_drain_ticks;
    }

    /// docs/gpu-produced-data-plan.md 15.13 step 1: a command list entry with the sync bit is a host-level wait. The
    /// work sent before it is the cut: the version a later entry in a page the GPU wrote consumes. Front only.
    void NoteListCut() {
        if (active) {
            ClosePending();
            // docs/critical-path-study.md 10.129 N2 (list_cut_target): with sync, everything sent, as before.
            cut_target = note_writers ? NoteCutTargets() : write_position;
            ++list_cut_epoch;
            NoteHostWait(MacroReadSim::Source::HostWaitListCut); // MD: a host-level wait makes the GPU's writes visible
        }
    }
    /// docs/gpu-produced-data-plan.md 15.59 (LW-1): the cut epoch, the number of cuts noted (and of starts and stops of
    /// the split, which forget every cut), what the DmaPusher's snapshot of the list pages is checked against. Owner:
    /// this front, the only writer and reader (NoteListCut, Start and Stop run on it); never reset, so that no snapshot
    /// taken before a stop matches after a start.
    [[nodiscard]] u64 ListCutEpoch() const { return list_cut_epoch; }
    /// Whether any MaxwellDMA (copy engine) write is still queued ahead of the back's consumed position.
    [[nodiscard]] bool CopyWritersPendingAtCut() noexcept {
        if (last_dma_write_pos == 0 || last_dma_write_pos <= consumed_cache) {
            return false;
        }
        const u64 now = consumed.load(std::memory_order_acquire);
        if (now > consumed_cache) {
            consumed_cache = now;
        }
        return last_dma_write_pos > consumed_cache;
    }
    enum class DmaOverlapStatus : u8 {
        None,
        Disjoint,
        Overlap,
        Unranged,
    };
    /// Marks that a MaxwellDMA launch writes only the known device range [dev_begin, dev_end). Front only.
    void NoteDmaWriteRange(u64 dev_begin, u64 dev_end, u64 pos = 0) noexcept {
        if (dev_end <= dev_begin) {
            return;
        }
        const u64 p = pos != 0 ? pos : CommandCapturePosition();
        if (p > last_dma_write_pos) {
            last_dma_write_pos = p;
        }
        auto& slot = dma_write_ranges[dma_write_range_seq % DmaWriteRangeCap];
        if (slot.position > consumed_cache) {
            const u64 now = consumed.load(std::memory_order_acquire);
            if (now > consumed_cache) {
                consumed_cache = now;
            }
            if (slot.position > consumed_cache && slot.position > dma_unranged_write_pos) {
                dma_unranged_write_pos = slot.position;
            }
        }
        slot = {dev_begin, dev_end, p};
        ++dma_write_range_seq;
    }
    /// Marks that a MaxwellDMA launch writes an unmapped or untracked guest range. Front only.
    void NoteDmaUnrangedWrite(u64 pos = 0) noexcept {
        const u64 p = pos != 0 ? pos : CommandCapturePosition();
        if (p > last_dma_write_pos) {
            last_dma_write_pos = p;
        }
        if (p > dma_unranged_write_pos) {
            dma_unranged_write_pos = p;
        }
    }
    /// Checks whether any unconsumed MaxwellDMA launch may overlap [dev_begin, dev_end). Front only.
    [[nodiscard]] DmaOverlapStatus CheckDmaWriteRangeOverlap(u64 dev_begin, u64 dev_end) noexcept {
        if (!CopyWritersPendingAtCut()) {
            return DmaOverlapStatus::None;
        }
        if (dma_unranged_write_pos > consumed_cache) {
            return DmaOverlapStatus::Unranged;
        }
        const size_t count =
            dma_write_range_seq < DmaWriteRangeCap ? static_cast<size_t>(dma_write_range_seq) : DmaWriteRangeCap;
        for (size_t i = 0; i < count; ++i) {
            const auto& r = dma_write_ranges[i];
            if (r.position > consumed_cache && r.device_begin < dev_end && dev_begin < r.device_end) {
                return DmaOverlapStatus::Overlap;
            }
        }
        return DmaOverlapStatus::Disjoint;
    }
    /// Before the front decides an entry: waits until the back ran everything up to the last cut (site DrainListCut).
    /// At most one wait per cut; nothing to wait for without the split or once the back passed it. The front holds no
    /// cache lock here.
    /// docs/critical-path-study.md 10.129 N1, list_cut_render_wait=verify: a summary of the guest words of the entry the
    /// front reads after the cut, taken after the mark's wait and again after the full one. False: none (the words cannot
    /// be read: no coverage, counted).
    /// docs/critical-path-study.md 10.129 N2, list_cut_target=verify: `classify` sums up the entry's page classification
    /// (the same context), taken once the back passed the writer's target and again at the sync one. False: none.
    using EntryDigest = bool (*)(void* context, u64* digest);
    [[nodiscard]] bool HasPendingListCut() const noexcept {
        return cut_target > consumed_cache;
    }
    void WaitListCut(EntryDigest digest = nullptr, void* digest_context = nullptr, EntryDigest classify = nullptr) {
        if (cut_target > consumed_cache) [[unlikely]] {
            WaitListCutSlow(digest, digest_context, classify);
        } else {
            RenderThread::ThrowIfFatalHalt();
        }
    }

private:
    enum class Kind : u64 {
        Wrap,     ///< The rest of the ring is unused: continue at its start
        Engine,   ///< The engine the next methods go to: word 1
        Method,   ///< Bits 8-23 method, 32-63 argument; flags IsLast, HasSegment (word 1), Direct, Quiet
        Multi,    ///< Bits 8-23 method, 32-63 amount; word 1 methods pending, [segment], words
        Call,     ///< Bits 8-31 payload size in words; word 1 thunk, then the payload
        MacroEnd, ///< Word 1 the engine whose native failure flags clear (ClearNativeFailures), as a Call of it would
        Regs,     ///< Bits 8-31 count (flag Direct: macro quiet writes); then 1 word/write: bits 32-47 method, 0-31 value
        Run,      ///< Bits 8-23 method, 32-63 count; then packed 32-bit words (two per entry word, zero-padded)
    };
    static constexpr u64 IsLast = 1 << 4;
    static constexpr u64 HasSegment = 1 << 5;
    static constexpr u64 Direct = 1 << 6; ///< Method/Regs: macro quiet or executable writes
    static constexpr u64 Quiet = 1 << 7;  ///< Method, with Direct: the 3D engine's method executes nothing (RR1 item 1)

    static constexpr size_t RingWords = size_t{1} << 20; // 8 MiB
    static constexpr size_t RingMask = RingWords - 1;
    /// Multi-word runs go whole up to this size: engines treat a run that ends before
    /// methods_pending as continued, which inline uploads (non-linear ones, Maxwell3D inline_data)
    /// do not handle. Larger runs (over 1 MiB of data) go in pieces so they fit the ring.
    static constexpr u32 MaxMultiWords = static_cast<u32>(RingWords / 4);
    static constexpr u32 MaxBatch = 64;
    static constexpr u32 MaxRun = 128;
    static constexpr size_t PublishEvery = 256;
    static constexpr u64 ConsumedEarlyStep = 256; ///< EDEN_CONSUMED_EARLY's step (the default step is 4096)

    bool BatchWrite(Tegra::Engines::EngineInterface* engine, u32 method, u32 argument, bool direct);
    bool RunWrite(Tegra::Engines::EngineInterface* engine, u32 method, u32 argument);

    void CloseBatch() {
        if (!batch_open) {
            return;
        }
        batch_open = false;
        const u32 count = batch_count;
        const bool direct = batch_direct;
        Tegra::Engines::EngineInterface* const engine = batch_engine;
        batch_count = 0;
        batch_entry[0] = static_cast<u64>(Kind::Regs) | (direct ? Direct : 0) | (u64{count} << 8);
        Commit(1 + count);
        if (direct) {
            NoteCutWriter(RenderThread::CutRingEntry::MacroWrite, engine, 0);
        }
    }

    void CloseRun() {
        if (!run_open) {
            return;
        }
        run_open = false;
        const u32 count = run_count;
        const u32 method = run_method;
        Tegra::Engines::EngineInterface* const engine = run_engine;
        u64* const entry = run_entry;
        run_count = 0;
        if ((count & 1U) != 0) {
            std::memset(reinterpret_cast<u8*>(entry + 1) + size_t{count} * sizeof(u32), 0, sizeof(u32));
        }
        entry[0] = static_cast<u64>(Kind::Run) | (u64{method & 0xffff} << 8) | (u64{count} << 32);
        Commit(1 + (count + 1) / 2);
        NoteOtherEngineEntry(method, reinterpret_cast<const u32*>(entry + 1), count);
        NoteCutWriter(RenderThread::CutRingEntry::MacroWrite, engine, method);
    }

    [[nodiscard]] u64 PendingWords() const {
        if (batch_open) {
            return 1 + u64{batch_count};
        }
        if (run_open) {
            return 1 + u64{(run_count + 1) / 2};
        }
        return 0;
    }

    void ClosePending() {
        CloseRun();
        CloseBatch();
    }

    template <typename Func>
    void DeferEntry(const Func& func) {
        static_assert(std::is_trivially_copyable_v<Func> && alignof(Func) <= alignof(u64));
        constexpr size_t payload = (sizeof(Func) + sizeof(u64) - 1) / sizeof(u64);
        u64* const entry = Reserve(2 + payload);
        entry[0] = static_cast<u64>(Kind::Call) | (u64{payload} << 8);
        entry[1] = reinterpret_cast<u64>(&CallThunk<Func>);
        std::memcpy(entry + 2, &func, sizeof(Func));
        Commit(2 + payload);
        NoteCutWriter(RenderThread::CutRingEntry::Call, nullptr, 0);
    }

    /// MD-0: an entry to an engine that is not the 3D one (compute: a dispatch; the others: a writer whose range the
    /// front does not know), noted after it was committed. One pointer read per entry with the line off. `method` and
    /// its `count` words: only for the statistics of the MD what-if (the class of a compute entry).
    void NoteOtherEngineEntry(u32 method, const u32* words, u32 count) {
        if (other_engine_noted) [[unlikely]] {
            if (release_notes != nullptr && other_engine_is_compute) {
                last_compute_entry = write_position;
            }
            if (macro_sim != nullptr) {
                if (other_engine_is_compute) {
                    macro_sim->NoteDispatch(write_position);
                } else {
                    macro_sim->NoteUnranged(write_position);
                }
            }
            if (macro_md != nullptr) {
                MacroReadMd::NoteEngineEntry(*macro_md, other_engine_class, write_position);
                if (macro_md->Publishes() && other_engine_is_compute) [[unlikely]] {
                    NoteComputeEntryClass(method, words, count);
                }
            }
        }
    }
    /// Statistics only (MD what-if): the class of the compute entry just noted (VideoCommon::ComputeEntryClass).
    void NoteComputeEntryClass(u32 method, const u32* words, u32 count);
    void NoteEngineSwitch(Tegra::Engines::EngineInterface* engine);
    /// docs/critical-path-study.md 10.129 N2 (list_cut_target other than sync): the entry just committed moves
    /// last_writer_position when it may write guest memory through the GPU (RenderThread::CutWriterEntry). `engine` and
    /// `method`: the method's entry (null and 0 for a call). One test per entry with sync.
    void NoteCutWriter(RenderThread::CutRingEntry kind, const Tegra::Engines::EngineInterface* engine, u32 method) {
        if (note_writers) [[unlikely]] {
            NoteCutWriterSlow(kind, engine, method);
        }
    }
    void NoteCutWriterSlow(RenderThread::CutRingEntry kind, const Tegra::Engines::EngineInterface* engine, u32 method);
    /// N2, a cut with list_cut_target other than sync: the target it waits for (RenderThread::PlanCutTarget), and with
    /// verify the writer's target too (cut_writer_target).
    u64 NoteCutTargets();

    template <typename Func>
    static void CallThunk(const u64* payload) {
        (*reinterpret_cast<const Func*>(payload))();
    }

    /// Room for an entry of `words` at the write position (never across the ring's end).
    u64* Reserve(size_t words) {
        ClosePending();
        const size_t index = write_position & RingMask;
        if (index + words <= RingWords && write_position + words - consumed_cache <= RingWords)
            [[likely]] {
            return &ring[index];
        }
        return ReserveSlow(words);
    }
    u64* ReserveSlow(size_t words);
    void Commit(size_t words) {
        // PD2-E4-B8: sending new work ends the front's full-drain interval before the back can observe it.
        RenderThread::LeaveFrontDrain();
        write_position += words;
        if (front_engine_is_dma && !all_release_notes) [[unlikely]] {
            last_dma_write_pos = write_position;
            dma_unranged_write_pos = write_position;
        }
        if (front_engine_is_external_qmd_writer) [[unlikely]] {
            last_external_qmd_writer_pos = write_position;
            last_external_qmd_writer_src = 7;
        }
        // publish_check is publish_every with front_publish=batch; with back-idle it is RingPublish::AfterIdle (or
        // less), so only a commit that holds that many words loads the back's back_idle_at (PublishAfterCommit).
        if (write_position - published_local >= publish_check) {
            PublishAfterCommit();
        }
    }
    /// The rule of front_publish (ring_publish.h) after a commit; publishes when it says so.
    void PublishAfterCommit() {
        const RingPublish::Cause cause =
            RingPublish::AfterCommit(publish_mode, write_position, published_local, publish_every,
                                     [this] { return back_idle_at.load(std::memory_order_relaxed); });
        if (cause != RingPublish::Cause::None) {
            PublishFor(cause);
        }
    }
    /// Publish, counted under `cause` (None: an explicit Publish).
    void PublishFor(RingPublish::Cause cause);
    /// publish_every and the threshold Commit compares with.
    void SetPublishEvery(size_t words) {
        publish_every = words;
        publish_check = RingPublish::CheckFrom(publish_mode, words);
    }
    void WaitForSpace(size_t words);
    void WaitListCutSlow(EntryDigest digest, void* digest_context, EntryDigest classify);
    /// N2, verify: the entry classified again after the wait of sync, against `before` (taken at the writer's target).
    void CompareCutClass(EntryDigest classify, void* context, bool covered, u64 before);
    /// Front: the wait of Drain and WaitUntil, counted under `site`. `target`: the consumed position that ends it.
    void WaitForPosition(u64 target, u32 site);
    /// Front: spins up to spin_limit pauses, then sleeps until the back moves `consumed`, until
    /// done() (which reads consumed_cache) holds.
    template <typename Done>
    void WaitForBack(u32 spin_limit, std::atomic<bool>& waiting, Done&& done);
    /// Back: publishes its read position and wakes the front if it sleeps on it.
    void StoreConsumed(u64 position);
    void SelectEngine(Tegra::Engines::EngineInterface* engine) {
        if (engine != front_engine) [[unlikely]] {
            SwitchEngine(engine);
        }
    }
    void SwitchEngine(Tegra::Engines::EngineInterface* engine);

    void BackLoop(std::stop_token stop_token);
    template<bool Diagnostic> void BackLoopImpl(std::stop_token stop_token);
    /// `next`: inline_upload_runs=run only, the word after a one-word entry when the front published it (else null).
    size_t Execute(const u64* entry, const u64* next = nullptr, bool held_full = false, bool engine_full = false);
    size_t ExecuteSlow(const u64* entry, u64 head);
    /// inline_upload_runs=run: whether the macro write of `method` the back is about to call is held by its engine's upload
    /// (the entry after it, `next_head`, writes the same port: InlineUploadRuns::NextContinues).
    bool HoldMacroWord(Tegra::Engines::EngineInterface* engine, u32 method, u64 next_head);

    Core::System* system{};
    std::vector<std::function<void()>> on_stop;
    bool active{};
    bool front_macros{};
    std::unique_ptr<u64[]> ring;

    // Front side. Its own cache lines: the front writes write_position at every Commit, and the back reads `system` and
    // `ring` above at every entry (Execute's indirect calls make it reload them); sharing a line with the back's fields
    // made every entry move the line between the two cores (false sharing, 3-4x per entry in a cloud microbenchmark).
    alignas(64) u64 write_position{};
    u64 published_local{};
    u64 consumed_cache{};
    /// 15.13 step 1: write_position at the last entry with the sync bit (0: none). Positions start at 0 with each
    /// back thread (Stop), and so does this.
    u64 cut_target{};
    /// 15.59: see ListCutEpoch.
    u64 list_cut_epoch{};
    /// docs/critical-path-study.md 10.129 N1, policy list_cut_render_wait: how far a list cut waits for the render
    /// thread (WaitListCutSlow). Read at each start; all (the wait before N1) until the first.
    RenderThread::CutRenderWait cut_render_wait{RenderThread::CutRenderWait::All};
    /// docs/critical-path-study.md 10.129 N2, policy list_cut_target: the mode, read at each start (sync until the
    /// first), and whether the entries note the last writer (any mode but sync).
    RenderThread::CutTarget cut_target_mode{RenderThread::CutTarget::Sync};
    bool note_writers{};
    /// N2: the engine the front sends to is not the 3D one (an unknown one counts as another), set at each switch while
    /// note_writers holds.
    bool front_engine_other{true};
    /// True while front_engine is a MaxwellDMA copy engine (tracks ranged DMA launches for between-methods cut skips).
    static constexpr size_t DmaWriteRangeCap = 64;
    bool front_engine_is_dma{};
    u64 last_dma_write_pos{};
    u64 dma_unranged_write_pos{};
    u64 dma_write_range_seq{};
    std::array<ExternalQmdRange, DmaWriteRangeCap> dma_write_ranges{};
    /// True while front_engine is an untracked external guest-memory writer (KeplerMemory/unknown;
    /// Maxwell3D, KeplerCompute, MaxwellDMA, and Fermi2D report their own ranged writes explicitly).
    bool front_engine_is_external_qmd_writer{};
    u64 last_external_qmd_writer_pos{};
    u8 last_external_qmd_writer_src{};
    u64 external_qmd_range_seq{};
    std::array<ExternalQmdRange, ExternalQmdRangeCap> external_qmd_ranges{};
    /// N2: the position after the last entry that may write guest memory through the GPU (0: none since the start).
    u64 last_writer_position{};
    /// N2, verify: the target writer would wait for (cut_target is sync's then).
    u64 cut_writer_target{};
    /// Words between publishes: small right after a drain, while the back has nothing to do.
    size_t publish_every{PublishEvery};
    /// front_publish (ring_publish.h): the mode, read at each start, and the threshold Commit compares with.
    RingPublish::Mode publish_mode{RingPublish::Mode::Batch};
    u64 publish_check{PublishEvery};
    Tegra::Engines::EngineInterface* front_engine{};
    bool batch_open{};
    bool batch_direct{};
    u32 batch_count{};
    u64* batch_entry{};
    Tegra::Engines::EngineInterface* batch_engine{};
    bool run_open{};
    u32 run_count{};
    u32 run_method{};
    u64* run_entry{};
    Tegra::Engines::EngineInterface* run_engine{};
    /// MD-0 (statistics only, front only): the simulation while the line prints and the front runs macros; the same
    /// pointer in other_engine_sim while the engine entries go to is not the 3D one.
    std::unique_ptr<MacroReadSim::Simulation> macro_sim;
    /// MD (14.3, front only): the mechanism of the policy macro_memory_reads=verify|snapshot (snapshot is the default). Null at drain.
    std::unique_ptr<MacroReadMd::Mechanism> macro_md;
    /// C-3 relaxed (front only): see ReleaseNotes. Created at each start with acquire_answer other than drain.
    std::unique_ptr<Tegra::Engines::AcquireAnswer::ReleaseNotes> release_notes;
    u64 last_compute_entry{}; ///< see LastComputeEntry
    bool all_release_notes{}; ///< see AllReleaseNotes
    u64 starts{};             ///< see Starts
    bool front_notes{};         ///< macro_sim or macro_md exists
    bool other_engine_noted{};  ///< the engine entries go to is not the 3D one and something is noted
    bool other_engine_is_compute{};
    DrawPathStats::EngineClass other_engine_class{DrawPathStats::EngineClass::Unknown};

    // Back side, on a line of its own: the back writes upload_word_held at every entry.
    alignas(64) Tegra::Engines::EngineInterface* back_engine{};
    /// inline_upload_runs=run: the entry just run held its word (the read position is not handed back between it and
    /// the entry that writes it).
    bool upload_word_held{};

    static GpuSplit instance;
    static inline std::atomic<bool> native_channel_seen{};

    alignas(64) std::atomic<u64> published{};
    alignas(64) std::atomic<u64> consumed{};
    alignas(64) std::atomic<bool> back_waiting{};
    /// front_publish=back-idle: the position the back last found nothing at (RingPublish::NotIdle before it first
    /// waits). Back stores it (relaxed) when it runs dry; the front loads it (relaxed) only in PublishAfterCommit. A
    /// hint for when to publish: the wake-up protocol is Publish's and the back's, unchanged (ring_publish.h).
    alignas(64) std::atomic<u64> back_idle_at{RingPublish::NotIdle};
    // Both wait on `consumed`; only a position wait needs E's carried operations.
    alignas(64) std::atomic<bool> front_waiting{};
    std::atomic<bool> front_waiting_drain{};
    // Statistics (EDEN_BACK_THREAD_STATS): when each side last called the other awake.
    std::atomic<u64> consumed_notify_stamp{};
    std::atomic<u64> publish_notify_stamp{};
    u64 drained_stamp{}; ///< Front: when the last drain ended, until the next publish
    u64 last_drain_ticks{}; ///< Front, statistics only: LastDrainTicks
    u64 front_sleeps{};  ///< Front: sleeps in WaitForBack (statistics)
    std::atomic<u32> wake{};
    /// EDEN_CONSUMED_EARLY (experiment): the front waits for a list cut; the back reads it per entry, so a line of its own.
    alignas(64) std::atomic<bool> front_wants_cut{};
    std::jthread back_thread;
};

} // namespace VideoCommon
