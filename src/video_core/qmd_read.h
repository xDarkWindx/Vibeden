// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>

namespace VideoCommon::QmdRead {

// QR-1 (qmd_read=inline, always since E1-B; the policy and its flush, direct and verify modes are retired, see
// docs/critical-path-study.md 10.7.3). The compute engine reads the 256-byte QMD it is about to run in
// NativeQmdScheduler::Signal. Two scopes: Inline, the read of the QMD the inline launch (method 0x107) wrote a moment
// before, at the same address, inside that launch; Other, every other read (dependencies, 0xaf/0xb0 signals of QMDs
// written earlier, chained QMDs).
//   Inline is served from the engine's registers (the 64 words the launch just wrote). EXACT by construction: nothing runs
//          on the back between the write and the read, and what the GPU had pending on those bytes was written before the
//          inline copy, which overwrote it.
//   Other  reads through MemoryManager::ReadBlock, which first flushes the GPU-modified regions under it (a download, so a
//          wait for the GPU), as before.
// This header is pure: the choice per scope and the counters.

enum class Scope : std::uint8_t { Inline = 0, Other = 1 };

/// The same 64 words as NativeQmdScheduler::Descriptor.
using Descriptor = std::array<std::uint32_t, 64>;

[[nodiscard]] constexpr const char* ScopeName(Scope scope) noexcept {
    return scope == Scope::Inline ? "inline" : "other";
}

/// The reads of each scope (relaxed).
struct Counters {
    std::array<std::atomic<std::uint64_t>, 2> reads{};
    [[nodiscard]] std::atomic<std::uint64_t>& operator[](Scope s) {
        return reads[static_cast<std::size_t>(s)];
    }
};
struct Totals {
    std::array<std::uint64_t, 2> reads{};
    [[nodiscard]] std::uint64_t operator[](Scope s) const {
        return reads[static_cast<std::size_t>(s)];
    }
};
[[nodiscard]] inline Totals Take(Counters& c) {
    Totals t;
    for (std::size_t i = 0; i < 2; ++i) {
        t.reads[i] = c.reads[i].exchange(0, std::memory_order_relaxed);
    }
    return t;
}

/// Reads one QMD of `scope` into `out`: the Inline scope from the engine's registers, every other read through the flushing
/// read. `registers` and `flush` (each `void(Descriptor&)`) fill a descriptor.
template <class Registers, class Flush>
void Fetch(Scope scope, Descriptor& out, Counters& counters, Registers&& registers, Flush&& flush) {
    counters[scope].fetch_add(1, std::memory_order_relaxed);
    if (scope == Scope::Inline) {
        registers(out);
        return;
    }
    flush(out);
}

[[nodiscard]] inline std::string Format(const Totals& t, double seconds) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::fixed << std::setprecision(0);
    const auto rate = [&](std::uint64_t value) { return seconds > 0 ? static_cast<double>(value) / seconds : 0.0; };
    out << "QMD reads (qmd_read, QR-1): qmd_read=inline; reads inline " << rate(t[Scope::Inline]) << "/s, other "
        << rate(t[Scope::Other]) << "/s";
    return out.str();
}

} // namespace VideoCommon::QmdRead
