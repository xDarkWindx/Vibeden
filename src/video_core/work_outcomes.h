// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>

namespace VideoCommon::WorkOutcomes {
// These are observations of existing exits, not instructions to execute or retry work.
enum class Event {
    DrawRecorded, DrawTranslating, DrawNotBuilt, DrawReplaced,
    DrawNoPipeline, DrawConfigure, DrawException,
    DispatchRecorded, DispatchNoPipeline, DispatchConfigure, DispatchGridLimit, DispatchException,
};
enum class Bucket : std::size_t {
    DrawRecorded, DrawTranslating, DrawNotBuilt, DrawReplaced,
    DrawNoPipeline, DrawConfigure, DrawException,
    DispatchRecorded, DispatchNoPipeline, DispatchConfigure, DispatchGridLimit, DispatchException,
    Count,
};
constexpr Bucket Classify(Event event) {
    switch (event) {
    case Event::DrawRecorded: return Bucket::DrawRecorded;
    case Event::DrawTranslating: return Bucket::DrawTranslating;
    case Event::DrawNotBuilt: return Bucket::DrawNotBuilt;
    case Event::DrawReplaced: return Bucket::DrawReplaced;
    case Event::DrawNoPipeline: return Bucket::DrawNoPipeline;
    case Event::DrawConfigure: return Bucket::DrawConfigure;
    case Event::DrawException: return Bucket::DrawException;
    case Event::DispatchRecorded: return Bucket::DispatchRecorded;
    case Event::DispatchNoPipeline: return Bucket::DispatchNoPipeline;
    case Event::DispatchConfigure: return Bucket::DispatchConfigure;
    case Event::DispatchGridLimit: return Bucket::DispatchGridLimit;
    case Event::DispatchException: return Bucket::DispatchException;
    }
    // An invalid observation is not an apparent success.
    return Bucket::Count;
}
using Counters = std::array<std::uint64_t, static_cast<std::size_t>(Bucket::Count)>;
/// The alarm of the report line (docs/back-thread-split-plan.md 3.29): a draw or a dispatch rejected in the window, for any
/// reason. It uses the counts, not the rounded rates, so that one rejection in a window that prints "0/s" still counts.
[[nodiscard]] inline bool Alarm(const Counters& counts) {
    for (const Bucket bucket : {Bucket::DrawNoPipeline, Bucket::DrawConfigure, Bucket::DrawException,
                                Bucket::DispatchNoPipeline, Bucket::DispatchConfigure, Bucket::DispatchGridLimit,
                                Bucket::DispatchException}) {
        if (counts[static_cast<std::size_t>(bucket)] != 0) {
            return true;
        }
    }
    return false;
}
inline std::string Report(const Counters& counts, double seconds) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::fixed << std::setprecision(0);
    const auto rate = [&](Bucket bucket) { return counts[static_cast<std::size_t>(bucket)] / seconds; };
    out << "Work outcomes: draws recorded " << rate(Bucket::DrawRecorded)
        << "/s, skipped (async build: translating " << rate(Bucket::DrawTranslating)
        << "/s, not built " << rate(Bucket::DrawNotBuilt)
        << "/s), replaced " << rate(Bucket::DrawReplaced)
        << "/s, rejected (no pipeline " << rate(Bucket::DrawNoPipeline)
        << "/s, configure " << rate(Bucket::DrawConfigure)
        << "/s, exception " << rate(Bucket::DrawException)
        << "/s); dispatches recorded " << rate(Bucket::DispatchRecorded)
        << "/s, rejected (no pipeline " << rate(Bucket::DispatchNoPipeline)
        << "/s, configure " << rate(Bucket::DispatchConfigure)
        << "/s, grid limit " << rate(Bucket::DispatchGridLimit)
        << "/s, exception " << rate(Bucket::DispatchException) << "/s)";
    return out.str();
}
} // namespace VideoCommon::WorkOutcomes
