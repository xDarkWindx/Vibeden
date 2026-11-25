// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

#include "video_core/engines/acquire_answer.h"

// docs/critical-path-study.md 8.3 to 8.6 (SL-4; policy front_release_notes, default all since docs/draw-path-plan.md
// 32.215, inline before): the releases the split's
// front notes for acquire_answer besides the puller's and the eligible inline QMDs'. With "all", the 3D engine's reports
// (Maxwell3D::FrontWrite, from the front's copy of report_semaphore, which no back-run macro writes) and the copy engine's
// semaphores (DmaPusher, from a copy of the semaphore registers it keeps while the split runs) are noted when they are
// sent: a known payload when the registers hold it, unknown otherwise (a later acquire then drains instead of trusting
// a stale published value). Own port of the mechanism of xDarkWindx/xLichx 1d471c6 (maxwell_3d.cpp FrontNoteReport,
// dma_pusher.cpp NoteEngineWrites). The releases of compute QMDs launched by PCAS signals are predicted by the front's
// QMD view (video_core/front_qmd.h, KeplerCompute::FrontNoteEntry); this header keeps the counters of the line.
// Pure: no engine, no ring, no log.
namespace Tegra::Engines::FrontReleaseNotes {

/// What MaxwellDMA::ReleaseSemaphore writes at a launch with the launch word `launch`: semaphore_type in bits 3..4,
/// 1 one word (the payload), 2 four words (the payload as 64 bits, then a timestamp), else nothing.
struct CopyRelease {
    bool writes{};
    std::uint32_t bytes{};
};
[[nodiscard]] constexpr CopyRelease ClassifyCopyLaunch(std::uint32_t launch) {
    const std::uint32_t type = (launch >> 3) & 3;
    if (type == 1) {
        return {true, 4};
    }
    if (type == 2) {
        return {true, 16};
    }
    return {};
}

/// The front's copy of the copy engine's semaphore registers (MaxwellDMA::Regs::semaphore, 0x240 to 0x242), written as
/// the methods are sent to the back. A word counts only if it was written to the same engine during the same start of
/// the split (`stamp`, GpuSplit::Starts): a stopped split writes the engine's registers on the one-thread path, which
/// this copy does not see. Front thread only (the DmaPusher of the channel).
class CopySemaphoreCopy {
public:
    static constexpr std::uint32_t FirstMethod = 0x240; ///< semaphore.address.upper
    static constexpr std::uint32_t Words = 3;           ///< upper, lower, payload
    static constexpr std::uint32_t LaunchMethod = 0x300; ///< launch_dma

    /// A write of `value` to `method` of `engine` was sent.
    void Write(const void* engine, std::uint32_t method, std::uint32_t value, std::uint64_t stamp) {
        if (method - FirstMethod >= Words) {
            return;
        }
        if (engine != owner) {
            *this = {};
            owner = engine;
        }
        words[method - FirstMethod] = value;
        stamps[method - FirstMethod] = stamp;
    }
    struct Release {
        bool address_known{};
        bool payload_known{};
        std::uint64_t address{}; ///< the GPU address, as PackedGPUVAddr gives it
        std::uint32_t payload{};
    };
    /// What the registers say at a launch of `engine` during the start `stamp` (0 is never a stamp).
    [[nodiscard]] Release At(const void* engine, std::uint64_t stamp) const {
        if (engine != owner || stamp == 0) {
            return {};
        }
        Release out;
        out.address_known = stamps[0] == stamp && stamps[1] == stamp;
        out.payload_known = stamps[2] == stamp;
        out.address = (std::uint64_t{words[0] & 0xff} << 32) | words[1];
        out.payload = words[2];
        return out;
    }

private:
    const void* owner{};
    std::array<std::uint32_t, Words> words{};
    std::array<std::uint64_t, Words> stamps{};
};

/// The counters of the "Front release notes (SL-4)" line, written with relaxed atomics while the statistics run.
struct Counters {
    std::atomic<std::uint64_t> report_known{};   ///< 3D reports noted with their payload
    std::atomic<std::uint64_t> report_unknown{}; ///< 3D reports noted unknown (a counter, a report-only write)
    std::atomic<std::uint64_t> copy_known{};     ///< copy semaphores noted with their payload
    std::atomic<std::uint64_t> copy_unknown{};   ///< copy semaphores whose payload register the front has not seen
    std::atomic<std::uint64_t> copy_blind{};     ///< copy semaphores whose address the front has not seen (NoteBlind)
    // Part B: the QMD signals (a PCAS method, an inline QMD's launch) the front valued on its own table (front_qmd.h).
    std::atomic<std::uint64_t> qmd_valued{};
    /// The signals not valued, by VideoCommon::FrontQmdView::Result (QmdUnvaluedNames): each is a blind write.
    std::array<std::atomic<std::uint64_t>, 8> qmd_unvalued{};
    std::atomic<std::uint64_t> qmd_retakes{};         ///< the back's table taken over again
    std::atomic<std::uint64_t> qmd_release_known{};   ///< releases of valued signals noted with their payload (or add)
    std::atomic<std::uint64_t> qmd_release_unknown{}; ///< releases noted unknown (unaligned, shim, GPU-written, unbound)
    /// The back released otherwise than the front predicted (another address or payload, another number): an error.
    std::atomic<std::uint64_t> qmd_mispredicted{};
};
/// The names of FrontQmdView::Result past Valued, in order (kepler_compute.cpp checks the order).
inline constexpr std::array<const char*, 6> QmdUnvaluedNames{"waited for an unrun write", "behind (table not the back's)",
                                                             "lost: page GPU-written", "lost: released into a QMD read",
                                                             "lost: mappings", "lost: signalled by another engine"};
[[nodiscard]] inline Counters& SessionCounters() {
    static Counters counters;
    return counters;
}
inline void Count(std::atomic<std::uint64_t>& counter) {
    counter.fetch_add(1, std::memory_order_relaxed);
}

/// The line (Split group, medium level), from the counters, taken; `seconds`: the window.
[[nodiscard]] inline std::string Format(bool all, double seconds) {
    Counters& c = SessionCounters();
    const auto rate = [seconds](std::atomic<std::uint64_t>& counter) {
        const std::uint64_t value = counter.exchange(0, std::memory_order_relaxed);
        const double per_second = seconds > 0 ? static_cast<double>(value) / seconds : 0.0;
        return std::to_string(static_cast<std::uint64_t>(per_second + 0.5)) + "/s";
    };
    const auto queued = [&](AcquireAnswer::Producer producer) {
        return rate(AcquireAnswer::met_by_queued_producer[static_cast<std::size_t>(producer)]);
    };
    std::string line = "Front release notes (SL-4, front_release_notes=";
    line += all ? "all" : "inline";
    line += "): 3D reports noted known " + rate(c.report_known) + ", unknown " + rate(c.report_unknown) +
            "; copy semaphores noted known " + rate(c.copy_known) + ", unknown " + rate(c.copy_unknown) +
            ", without an address " + rate(c.copy_blind);
    line += "; QMD signals valued " + rate(c.qmd_valued) + ", not valued:";
    for (std::size_t i = 0; i < QmdUnvaluedNames.size(); ++i) {
        line += std::string(i == 0 ? " " : ", ") + QmdUnvaluedNames[i] + " " + rate(c.qmd_unvalued[i + 1]);
    }
    line += "; table retakes " + rate(c.qmd_retakes) + "; QMD releases noted known " + rate(c.qmd_release_known) +
            ", unknown " + rate(c.qmd_release_unknown);
    line += "; acquires met by a queued release, by producer: puller " + queued(AcquireAnswer::Producer::Puller) +
            ", QMD " + queued(AcquireAnswer::Producer::Qmd) + ", QMD add " + queued(AcquireAnswer::Producer::QmdAdd) +
            ", 3D report " + queued(AcquireAnswer::Producer::Report3D) + ", DMA " +
            queued(AcquireAnswer::Producer::Dma) + ", other " + queued(AcquireAnswer::Producer::Other);
    line += "; QMD releases mispredicted (an error) " +
            std::to_string(c.qmd_mispredicted.exchange(0, std::memory_order_relaxed)) + " in the window";
    return line;
}

} // namespace Tegra::Engines::FrontReleaseNotes
