// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>

namespace VideoCommon::InlineUploadRuns {

// Policy inline_upload_runs (docs/draw-path-plan.md 32.199; run is the default since 32.215). With the GPU thread split, a
// compute macro the front runs sends each word it writes to the upload's data port as a ring entry of its own
// (GpuSplit::MacroWrite), and the back calls it as a last call: an upload that flushes as it goes (native channels, a
// linear upload of one line: Upload::State::DefersPartialFlush) writes that one word at once, a whole
// AccelerateInlineToMemory (the render thread's catch-up, the caches' locks, an in-place buffer upload) per 4 bytes.
// Modes:
//   word  as before.
//   run   the back calls such a word as a non-last call when the next ring entry, already published, is the same
//         engine's macro write of the same port (NextContinues) and the upload may hold it (MayHold): the word stays in
//         the upload's buffer and the flush of a later word writes them together, one inline upload per run. A run never
//         leaves the 4 KiB page of its first byte (the caches classify a write by page) nor passes the upload's end.
// The same bytes reach the same addresses, and only consecutive ring entries of the port are joined: any other entry
// comes after the run's flush, as it came after each word's. This header is pure: the two decisions, the page test, the
// counters and the line.

/// The modes (the policy inline_upload_runs is retired: Run is always on).
enum class Mode : std::uint8_t { Word = 0, Run = 1 };

inline constexpr std::uint64_t kPageSize = 0x1000;

/// What the engine answers for a macro write of `method` whose next ring entry continues it.
enum class Hold : std::uint8_t {
    NotPort,   ///< not the data port of an upload that flushes as it goes: called as before
    Hold,      ///< the word stays in the upload's buffer (a non-last call)
    PageOrEnd, ///< the next word would leave the run's page or the upload: this word flushes the run, as before
};

/// The ring entry after a macro write, as GpuSplit::Execute decodes it.
struct NextEntry {
    bool published;     ///< inside what the front published (the back runs it next, nothing in between)
    bool method;        ///< a one-method entry (not a wrap, an engine switch, a multi-word method or a call)
    bool direct;        ///< a macro's write
    bool quiet;         ///< marked as executing nothing (the 3D engine only)
    std::uint32_t index; ///< its method
};

/// Whether the entry after a macro write of `method` is the same engine's macro write of the same method (the engine
/// cannot change without an engine entry in between).
[[nodiscard]] constexpr bool NextContinues(std::uint32_t method, const NextEntry& next) noexcept {
    return next.published && next.method && next.direct && !next.quiet && next.index == method;
}

/// Upload::State, before the data word that lands at `write_offset` is taken: whether it may be held. Only an upload
/// that flushes as it goes (`flushes_as_it_goes`), only when this word and the next one write inside the upload, and
/// only when the range the next word's flush would write, from `flushed_offset` to the end of the next word, stays in
/// the 4 KiB page of its first byte (`dest` is the upload's destination).
[[nodiscard]] constexpr bool MayHold(bool flushes_as_it_goes, std::uint64_t dest, std::uint32_t flushed_offset,
                                     std::uint32_t write_offset, std::uint32_t copy_size) noexcept {
    if (!flushes_as_it_goes || flushed_offset > write_offset || write_offset >= copy_size) {
        return false; // (write_offset never passes copy_size: Upload::State::ProcessData stops at it)
    }
    const std::uint32_t after = write_offset + (std::min)(4U, copy_size - write_offset);
    if (after == copy_size) {
        return false; // this word is the upload's last: the next one writes nothing
    }
    const std::uint32_t next_end = after + (std::min)(4U, copy_size - after);
    return (dest + flushed_offset) / kPageSize == (dest + next_end - 1) / kPageSize;
}

/// Whether [address, address + size) touches more than one 4 KiB page.
[[nodiscard]] constexpr bool CrossesPage(std::uint64_t address, std::uint64_t size) noexcept {
    return size != 0 && address / kPageSize != (address + size - 1) / kPageSize;
}

/// How many crossed runs and dropped holds are logged one by one.
inline constexpr std::uint64_t kLoggedAlarms = 16;

/// The counters (relaxed). Only touched with the policy on "run": the rates with the line's statistics level, the
/// must-be-0 counts and alarms_total always.
struct Counters {
    std::atomic<std::uint64_t> uploads{};     ///< inline uploads made (AccelerateInlineToMemory), any source
    std::atomic<std::uint64_t> bytes{};       ///< their bytes
    std::atomic<std::uint64_t> held{};        ///< words held: inline uploads not made
    std::atomic<std::uint64_t> runs{};        ///< flushes that wrote held words
    std::atomic<std::uint64_t> page_or_end{}; ///< continued words not held (the next left the page or the upload)
    std::atomic<std::uint64_t> crossed{};     ///< runs whose flush touched two pages (must be 0)
    std::atomic<std::uint64_t> dropped{};     ///< held words a new upload found unflushed (must be 0)
    std::atomic<std::uint64_t> alarms_total{}; ///< crossed and dropped since the process started (never taken)
};
struct Totals {
    std::uint64_t uploads{}, bytes{}, held{}, runs{}, page_or_end{}, crossed{}, dropped{}, alarms_total{};
    /// A must-be-0 count moved in the window (the alarm of the line).
    [[nodiscard]] bool Alarm() const noexcept {
        return crossed != 0 || dropped != 0;
    }
};
[[nodiscard]] inline Totals Take(Counters& c) {
    const auto take = [](std::atomic<std::uint64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
    Totals t;
    t.uploads = take(c.uploads);
    t.bytes = take(c.bytes);
    t.held = take(c.held);
    t.runs = take(c.runs);
    t.page_or_end = take(c.page_or_end);
    t.crossed = take(c.crossed);
    t.dropped = take(c.dropped);
    t.alarms_total = c.alarms_total.load(std::memory_order_relaxed);
    return t;
}

/// Upload::State at a flush that wrote `held` held words with the range [address, address + size): counts the run (with
/// `rates`, the statistics level of the line) and checks its page (always). Whether to log it (a crossing among the
/// first kLoggedAlarms).
[[nodiscard]] inline bool NoteFlush(Counters& c, std::uint32_t held, std::uint64_t address, std::uint64_t size,
                                    bool rates) {
    if (held == 0) {
        return false;
    }
    if (rates) {
        c.runs.fetch_add(1, std::memory_order_relaxed);
    }
    if (!CrossesPage(address, size)) {
        return false;
    }
    c.crossed.fetch_add(1, std::memory_order_relaxed);
    return c.alarms_total.fetch_add(1, std::memory_order_relaxed) < kLoggedAlarms;
}

/// Upload::State at a new upload that finds `held` words not flushed. Whether to log it.
[[nodiscard]] inline bool NoteDropped(Counters& c, std::uint32_t held) {
    if (held == 0) {
        return false;
    }
    c.dropped.fetch_add(held, std::memory_order_relaxed);
    return c.alarms_total.fetch_add(1, std::memory_order_relaxed) < kLoggedAlarms;
}

[[nodiscard]] constexpr const char* ModeName(Mode mode) noexcept {
    return mode == Mode::Run ? "run" : "word";
}

[[nodiscard]] inline std::string Format(const Totals& t, double seconds, Mode mode) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::fixed;
    const auto rate = [&](std::uint64_t value) { return seconds > 0 ? static_cast<double>(value) / seconds : 0.0; };
    out << std::setprecision(0) << "Inline upload runs (inline_upload_runs=" << ModeName(mode) << "): inline uploads "
        << rate(t.uploads) << "/s, " << rate(t.bytes) << " bytes/s; macro words held " << rate(t.held)
        << "/s (uploads not made), runs " << rate(t.runs) << "/s (";
    out << std::setprecision(2) << (t.runs != 0 ? static_cast<double>(t.held + t.runs) / static_cast<double>(t.runs) : 0.0);
    out << std::setprecision(0) << " words per run), not held at a page or upload end " << rate(t.page_or_end)
        << "/s; runs over two pages (must be 0) " << t.crossed << ", held words dropped (must be 0) " << t.dropped
        << " in the window, " << t.alarms_total << " in total";
    return out.str();
}

} // namespace VideoCommon::InlineUploadRuns
