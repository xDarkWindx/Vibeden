// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>

namespace VideoCommon::DrawHandoff {

// docs/draw-path-plan.md 32.193 (policy draw_handoff, experiment, AGENTS.md 4.1). With render_thread=on the back thread
// (E) fills, for every posted packet, the view update R applies to its view engine; part of it is the constant buffer
// bindings that changed since the last packet. Modes:
//   walk   (default) as before: E compares all of them (5 stages x 32 banks) with what the last packet sent.
//   lean   the engine notes each binding ProcessCBBind writes (BindNotes, E only: the engine's executor) and E compares
//          only those; the changes, their order and what R applies are the walk's. Where the notes cannot answer (the
//          first packet after a seed, another bound engine, a bind outside the table) the packet takes the walk and the
//          fallback is counted by reason. The handle capture skips the stages without texture or image descriptors.
//   verify-self (docs/draw-path-plan.md 32.207, a control for verify): as verify, with the walk in place of lean on both
//          sides (the bindings walked twice, the second time on a copy; the handle capture walked twice, so the guest
//          memory is read twice as under verify). A difference it shows comes from the double read, not from lean.
//   verify builds the changes both ways (lean on a copy of what was sent), compares, counts and logs; the packet carries
//          the walk's.
// This header is pure: the notes, the lean comparison, the comparison of two change lists, the counters and the line.

/// How many bindings the walk compares per update (Maxwell3D's 5 stages of 32 banks; checked where the engine is known).
inline constexpr std::size_t kWalkBindings = 5 * 32;

/// The policy's modes, in the order of Core::Policy::DrawHandoff.
enum class Mode : std::uint8_t { Walk = 0, Lean = 1, Verify = 2, VerifySelf = 3 };

[[nodiscard]] constexpr const char* ModeName(Mode mode) noexcept {
    return mode == Mode::Lean ? "lean" : mode == Mode::Verify ? "verify" : mode == Mode::VerifySelf ? "verify-self" : "walk";
}

/// Whether the mode keeps the engine's bind notes (lean, and verify for its lean side). verify-self walks both sides.
[[nodiscard]] constexpr bool UsesNotes(Mode mode) noexcept {
    return mode == Mode::Lean || mode == Mode::Verify;
}

/// The bindings an engine wrote since the render view last took them: bit `stage * Banks + slot`. A bind outside the
/// table (a stage or slot past the arrays) is not dropped: it sets `outside`, and the taker walks every binding.
template <std::size_t Stages, std::size_t Banks>
class BindNotes {
public:
    static constexpr std::size_t kBits = Stages * Banks;

    void Note(std::size_t stage, std::size_t slot) noexcept {
        if (stage >= Stages || slot >= Banks) [[unlikely]] {
            outside = true;
            return;
        }
        const std::size_t bit = stage * Banks + slot;
        bits[bit / 64] |= std::uint64_t{1} << (bit % 64);
    }
    [[nodiscard]] bool Outside() const noexcept {
        return outside;
    }
    [[nodiscard]] std::size_t Count() const noexcept {
        std::size_t count = 0;
        for (const std::uint64_t word : bits) {
            count += static_cast<std::size_t>(std::popcount(word));
        }
        return count;
    }
    /// Visits the noted (stage, slot) pairs in increasing order of stage, then slot: the walk's order.
    template <class F>
    void ForEach(F&& visit) const {
        for (std::size_t i = 0; i < bits.size(); ++i) {
            for (std::uint64_t word = bits[i]; word != 0; word &= word - 1) {
                const std::size_t bit = i * 64 + static_cast<std::size_t>(std::countr_zero(word));
                visit(static_cast<std::uint8_t>(bit / Banks), static_cast<std::uint8_t>(bit % Banks));
            }
        }
    }
    void Clear() noexcept {
        bits = {};
        outside = false;
    }

private:
    std::array<std::uint64_t, (kBits + 63) / 64> bits{};
    bool outside{};
};

/// Whether two constant buffer bindings differ, as the walk compares them (address, size, enabled).
template <class Info>
[[nodiscard]] constexpr bool BindingDiffers(const Info& now, const Info& sent) noexcept {
    return now.address != sent.address || now.size != sent.size || now.enabled != sent.enabled;
}

/// Lean: of the noted bindings, those that differ from `sent`, emitted in the walk's order (`emit(stage, slot, info)`),
/// each copied into `sent`. Returns how many were emitted. `now` and `sent` are arrays of stages with `const_buffers`.
template <class Stages, class Notes, class Emit>
std::uint32_t NotedChanges(const Stages& now, Stages& sent, const Notes& notes, Emit&& emit) {
    std::uint32_t count = 0;
    notes.ForEach([&](std::uint8_t stage, std::uint8_t slot) {
        const auto& binding = now[stage].const_buffers[slot];
        auto& last = sent[stage].const_buffers[slot];
        if (BindingDiffers(binding, last)) {
            emit(stage, slot, binding);
            last = binding;
            ++count;
        }
    });
    return count;
}

/// The walk (the render view's FillStages loop), for the tests: every binding of every stage against `sent`.
template <class Stages, class Emit>
std::uint32_t WalkChanges(const Stages& now, Stages& sent, Emit&& emit) {
    std::uint32_t count = 0;
    for (std::size_t stage = 0; stage < now.size(); ++stage) {
        for (std::size_t slot = 0; slot < now[stage].const_buffers.size(); ++slot) {
            const auto& binding = now[stage].const_buffers[slot];
            auto& last = sent[stage].const_buffers[slot];
            if (BindingDiffers(binding, last)) {
                emit(static_cast<std::uint8_t>(stage), static_cast<std::uint8_t>(slot), binding);
                last = binding;
                ++count;
            }
        }
    }
    return count;
}

/// Verify: whether two change lists are the same (count, order, stage, slot and binding). `Change` has `stage`, `index`
/// and `info`.
template <class Change>
[[nodiscard]] bool SameChanges(const Change* a, std::uint32_t a_count, const Change* b, std::uint32_t b_count) {
    if (a_count != b_count) {
        return false;
    }
    for (std::uint32_t i = 0; i < a_count; ++i) {
        if (a[i].stage != b[i].stage || a[i].index != b[i].index || BindingDiffers(a[i].info, b[i].info)) {
            return false;
        }
    }
    return true;
}

/// Verify: whether two arrays of stages hold the same bindings (what the view would have after each way).
template <class Stages>
[[nodiscard]] bool SameBindings(const Stages& a, const Stages& b) {
    for (std::size_t stage = 0; stage < a.size(); ++stage) {
        for (std::size_t slot = 0; slot < a[stage].const_buffers.size(); ++slot) {
            if (BindingDiffers(a[stage].const_buffers[slot], b[stage].const_buffers[slot])) {
                return false;
            }
        }
    }
    return true;
}

/// Why a lean packet took the walk.
enum class Fallback : std::uint8_t {
    StagesWhole = 0,  ///< a seed or another view engine: the bindings go whole, as in walk (the notes are reset)
    BoundChanged = 1, ///< the bound engine is not the one the last packet mirrored
    NotNoted = 2,     ///< the bound engine was not noting its binds yet (its first lean packet)
    BindOutside = 3,  ///< a bind outside the table was noted
};
inline constexpr std::size_t kFallbacks = 4;
inline constexpr std::array<const char*, kFallbacks> kFallbackNames{"stages whole", "bound engine changed",
                                                                    "not noted yet", "bind outside the table"};

/// The differences verify logs one by one (then counted only).
inline constexpr std::uint64_t kLoggedDifferences = 16;

/// The counters (relaxed). Only touched with the policy off "walk"; the per-packet ones under the statistics' medium
/// Split probe, the verify ones always (verify is the slow mode).
struct Counters {
    std::atomic<std::uint64_t> draws{};            ///< draws posted with lean or verify
    std::atomic<std::uint64_t> updates{};          ///< view updates filled (draws and other packets, syncs)
    std::atomic<std::uint64_t> bindings_looked{};  ///< bindings compared by the lean way (the walk compares kWalkBindings)
    std::atomic<std::uint64_t> view_bytes{};       ///< bytes of view state the updates carry (see the line)
    std::atomic<std::uint64_t> capture_stages_skipped{};
    std::array<std::atomic<std::uint64_t>, kFallbacks> fallbacks{};
    std::atomic<std::uint64_t> verify_compared{};  ///< verify: packets built both ways
    std::atomic<std::uint64_t> verify_mismatches{};
    std::atomic<std::uint64_t> verify_capture_mismatches{}; ///< 32.207: of verify_mismatches, those of the handle capture
    std::atomic<std::uint64_t> verify_mismatches_total{}; ///< since the process started (never taken)
};
inline Counters counters;

struct Totals {
    std::uint64_t draws{}, updates{}, bindings_looked{}, view_bytes{}, capture_stages_skipped{};
    std::array<std::uint64_t, kFallbacks> fallbacks{};
    std::uint64_t verify_compared{}, verify_mismatches{}, verify_capture_mismatches{}, verify_mismatches_total{};
};

[[nodiscard]] inline Totals Take(Counters& c) {
    const auto take = [](std::atomic<std::uint64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
    Totals t;
    t.draws = take(c.draws);
    t.updates = take(c.updates);
    t.bindings_looked = take(c.bindings_looked);
    t.view_bytes = take(c.view_bytes);
    t.capture_stages_skipped = take(c.capture_stages_skipped);
    for (std::size_t i = 0; i < kFallbacks; ++i) {
        t.fallbacks[i] = take(c.fallbacks[i]);
    }
    t.verify_compared = take(c.verify_compared);
    t.verify_mismatches = take(c.verify_mismatches);
    t.verify_capture_mismatches = take(c.verify_capture_mismatches);
    t.verify_mismatches_total = c.verify_mismatches_total.load(std::memory_order_relaxed);
    return t;
}

/// Counts one verify difference; true for the first kLoggedDifferences of the process (the caller logs those).
[[nodiscard]] inline bool CountMismatch(Counters& c) {
    c.verify_mismatches.fetch_add(1, std::memory_order_relaxed);
    return c.verify_mismatches_total.fetch_add(1, std::memory_order_relaxed) < kLoggedDifferences;
}

/// The statistics line (Split, medium; its alarm is a verify difference in the window).
[[nodiscard]] inline std::string Line(Mode mode, const Totals& t, double seconds) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::fixed << std::setprecision(0);
    const auto per_s = [seconds](std::uint64_t value) {
        return seconds > 0.0 ? static_cast<double>(value) / seconds : 0.0;
    };
    const auto per = [](std::uint64_t value, std::uint64_t count) {
        return count != 0 ? static_cast<double>(value) / static_cast<double>(count) : 0.0;
    };
    out << "Draw hand-off (draw_handoff=" << ModeName(mode) << ", draw-path-plan 32.193): draws " << per_s(t.draws)
        << "/s, view updates " << per_s(t.updates) << "/s; per update: bindings compared " << std::setprecision(1)
        << per(t.bindings_looked, t.updates) << " (the walk compares " << kWalkBindings << "), view state carried "
        << per(t.view_bytes, t.updates) << " B; capture stages skipped " << per(t.capture_stages_skipped, t.draws)
        << " per draw" << std::setprecision(0) << "; walked instead:";
    for (std::size_t i = 0; i < kFallbacks; ++i) {
        out << (i == 0 ? " " : ", ") << kFallbackNames[i] << ' ' << per_s(t.fallbacks[i]) << "/s";
    }
    out << "; verify: packets compared " << per_s(t.verify_compared) << "/s, different " << per_s(t.verify_mismatches)
        << "/s (must be 0; in the handle capture " << per_s(t.verify_capture_mismatches) << "/s), "
        << t.verify_mismatches_total << " so far";
    return out.str();
}

} // namespace VideoCommon::DrawHandoff
