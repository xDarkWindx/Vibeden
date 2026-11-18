// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "video_core/draw_path_stats.h"
#include "video_core/macro_effects.h"

// Policy macro_on_back (core/policy_registry.h): a native macro call that reads memory with the FIFO DMA read and writes
// only methods the back alone acts on (macro_effects.h Classify, engines/macro_back_writable.h) is queued WHOLE to the
// split's back, which runs it at its place in the stream and reads memory as a drained front read does. The front goes
// on without waiting; the registers the call may write become the back's from that ring position, and the front waits
// (GpuSplit::WaitUntil) only when it needs one of them. Own port of Maxwell3D::FrontRunOnBack, repository
// xDarkWindx/xLichx, commit 9c9a1dfa, src/video_core/engines/maxwell_3d.cpp (FrontRegister, FrontTakeOver,
// WaitForBackMacros, FrontVerify, the back_macros table). What differs:
//  - The ownership, the front's read and write rules, the routing, the code copy and the escape state machine are this
//    pure header, run by a model test against a single-thread executor (src/tests/video_core/macro_on_back.cpp); the
//    reference has them inline in the engine.
//  - Ownership is one ring position per register and per shadow RAM word (0: the front's copy is current), not a
//    position plus flags; the "touched" set feeds verify.
//  - The call carries its write set in the ring entry: the back checks every write against it with no shared table.
//  - The back's code copy is replaced only once every queued back call ran (CodeWaitNeeded), so one copy suffices.
//  - verify is its own mode with an independent dry run on the front (the reference's EDEN_NX2_SPLIT_VERIFY only
//    drains and re-copies every 4096 calls).
// Threads: Ownership, PlanTable and FrontEscapes are the front's. EscapeLog is written by the back (count with release,
// after `starts`) and read by the front: `count` at any time, `starts` only after a full drain.
namespace VideoCommon::MacroOnBack {

enum class Mode : std::uint8_t { Off, On, Verify };

[[nodiscard]] constexpr const char* ModeName(Mode mode) {
    return mode == Mode::Off ? "off" : mode == Mode::On ? "on" : "verify";
}

/// Why the front waited for back-run calls (the drain sites DrainBackMacro*).
enum class WaitReason : std::uint8_t { RegisterRead, ReplayWrite, CodeGeneration, Escape, Count };
inline constexpr std::size_t WaitReasonCount = static_cast<std::size_t>(WaitReason::Count);

[[nodiscard]] constexpr const char* WaitReasonName(WaitReason reason) {
    switch (reason) {
    case WaitReason::RegisterRead: return "register read";
    case WaitReason::ReplayWrite: return "write under shadow replay";
    case WaitReason::CodeGeneration: return "code change";
    case WaitReason::Escape: return "escape";
    case WaitReason::Count: break;
    }
    return "unknown";
}

/// The 3D engine's shadow RAM control (Maxwell3D::Regs::ShadowRamControl): Track 0, TrackWithFilter 1, Passthrough 2,
/// Replay 3. A write under Track keeps its word in the shadow RAM; under Replay the register takes the shadow word.
[[nodiscard]] constexpr bool Tracks(std::uint32_t control) {
    return control == 0 || control == 1;
}
[[nodiscard]] constexpr bool Replays(std::uint32_t control) {
    return control == 3;
}

/// Which copies of the front are the back's, since which ring position.
class Ownership {
public:
    explicit Ownership(std::size_t registers) : reg_until(registers), shadow_until(registers), touched_mark(registers) {}

    /// A call queued whole to the back, whose ring entry ends at `end`, may write `methods` (those past the table are
    /// ignored) under the shadow control `control` (the back's at that point: shadow_ram_control is never back-written).
    void MarkBack(std::span<const std::uint32_t> methods, std::uint32_t control, std::uint64_t end) {
        for (const std::uint32_t method : methods) {
            if (method >= reg_until.size()) {
                continue;
            }
            Set(reg_until[method], end);
            if (Tracks(control)) {
                Set(shadow_until[method], end);
            }
            if (!touched_mark[method]) {
                touched_mark[method] = true;
                touched_list.push_back(method);
            }
        }
        last_end = (std::max)(last_end, end);
    }
    /// The position the back must have consumed before the front may take the register (0: the front's copy is current).
    [[nodiscard]] std::uint64_t RegisterUntil(std::uint32_t method) const {
        return method < reg_until.size() ? reg_until[method] : 0;
    }
    [[nodiscard]] std::uint64_t ShadowUntil(std::uint32_t method) const {
        return method < shadow_until.size() ? shadow_until[method] : 0;
    }
    void TakeRegister(std::uint32_t method) {
        Clear(reg_until[method]);
    }
    void TakeShadow(std::uint32_t method) {
        Clear(shadow_until[method]);
    }
    /// Whether any copy is the back's: the one test the front's paths make while nothing is (one load and a branch).
    [[nodiscard]] bool Any() const {
        return owned != 0;
    }
    /// The end of the last call queued (0: none): once the back consumed it, no queued entry is a back-run call.
    [[nodiscard]] std::uint64_t LastEnd() const {
        return last_end;
    }
    /// Every copy is the front's again (after a full drain that copied them all).
    void Forget() {
        std::fill(reg_until.begin(), reg_until.end(), std::uint64_t{0});
        std::fill(shadow_until.begin(), shadow_until.end(), std::uint64_t{0});
        owned = 0;
    }
    /// Calls `func(method, register_until, shadow_until)` for each register with a back-owned copy.
    template <class Func>
    void ForEachOwned(Func&& func) const {
        if (owned == 0) {
            return;
        }
        for (const std::uint32_t method : touched_list) {
            if (reg_until[method] != 0 || shadow_until[method] != 0) {
                func(method, reg_until[method], shadow_until[method]);
            }
        }
    }
    /// The registers some back-run call may have written since the last ClearTouched (what verify compares).
    [[nodiscard]] std::span<const std::uint32_t> Touched() const {
        return touched_list;
    }
    void ClearTouched() {
        for (const std::uint32_t method : touched_list) {
            if (reg_until[method] == 0 && shadow_until[method] == 0) {
                touched_mark[method] = false;
            }
        }
        std::erase_if(touched_list, [this](std::uint32_t method) { return !touched_mark[method]; });
    }

private:
    void Set(std::uint64_t& slot, std::uint64_t end) {
        owned += slot == 0 ? 1 : 0;
        slot = end;
    }
    void Clear(std::uint64_t& slot) {
        owned -= slot != 0 ? 1 : 0;
        slot = 0;
    }

    std::vector<std::uint64_t> reg_until;
    std::vector<std::uint64_t> shadow_until;
    std::vector<bool> touched_mark;
    std::vector<std::uint32_t> touched_list;
    std::size_t owned{};
    std::uint64_t last_end{};
};

/// What the front's rules below need from the split and the back (a test gives a model).
///   void Wait(std::uint64_t position, WaitReason)  GpuSplit::WaitUntil: the back consumed every entry before it
///   std::uint32_t BackRegister(std::uint32_t)      the back's register (read after Wait only)
///   std::uint32_t BackShadow(std::uint32_t)        the back's shadow RAM word (read after Wait only)
/// After Wait(p) the back may have run entries past p too: the rules only read a copy whose last writer before the front's
/// own write is a back-run call ending at or before p, and nothing after p writes it (a front write takes it over).

/// The front needs register `method` (a front macro's MME_READ): its copy, after taking it over from the back.
template <class Env>
[[nodiscard]] std::uint32_t ReadRegister(Ownership& owner, Env& env, std::span<std::uint32_t> regs,
                                         std::uint32_t method) {
    if (const std::uint64_t until = owner.RegisterUntil(method); until != 0) {
        env.Wait(until, WaitReason::RegisterRead);
        regs[method] = env.BackRegister(method);
        owner.TakeRegister(method);
    }
    return regs[method];
}

/// Before the front applies one write of `method` under the shadow control `control` (a write it will send or leave out
/// as unchanged): makes the copies the write reads current and takes over the ones it writes. Under Replay the register
/// takes the shadow word: a back-owned one is waited for and copied. Under Track the write sets both; otherwise only the
/// register. Returns true when a copy the front compares to decide "unchanged" (the register, and the shadow word under
/// Track) was the back's: the write must then be sent whatever the comparison says.
template <class Env>
[[nodiscard]] bool PrepareWrite(Ownership& owner, Env& env, std::span<std::uint32_t> shadow, std::uint32_t method,
                                std::uint32_t control) {
    const std::uint64_t reg = owner.RegisterUntil(method);
    const std::uint64_t word = owner.ShadowUntil(method);
    if ((reg | word) == 0) {
        return false;
    }
    bool stale_compare = reg != 0;
    if (Replays(control)) {
        if (word != 0) {
            env.Wait(word, WaitReason::ReplayWrite);
            shadow[method] = env.BackShadow(method);
            owner.TakeShadow(method);
        }
    } else if (Tracks(control)) {
        stale_compare |= word != 0;
        owner.TakeShadow(method); // the write sets it
    }
    owner.TakeRegister(method); // the write sets it
    return stale_compare;
}

/// Larger calls stay on the front (counted): the ring entry carries every parameter.
inline constexpr std::size_t MaxParameters = 0x1000;

/// What the front decided for one macro start of one code generation.
struct Plan {
    Tegra::MacroEffects::Eligibility eligibility{Tegra::MacroEffects::Eligibility::NoFifoRead};
    Tegra::MacroEffects::Word refused{}; ///< NotBackWritable: the first refused method
    /// The methods a call may write that reach the engine, ascending: the analysed methods below `registers`, without the
    /// FIFO DMA read's 0x154, 0x155 and 0x158 (the interpreter consumes them).
    std::vector<std::uint32_t> writes;
};

[[nodiscard]] inline Plan MakePlan(const Tegra::MacroEffects::Effects& effects,
                                   const Tegra::MacroEffects::Verdict& verdict, std::uint32_t registers) {
    Plan plan;
    plan.eligibility = verdict.eligibility;
    plan.refused = verdict.method;
    if (verdict.eligibility == Tegra::MacroEffects::Eligibility::Eligible) {
        for (const std::uint32_t method : effects.methods) {
            if (method < registers && method != 0x154 && method != 0x155 && method != 0x158) {
                plan.writes.push_back(method);
            }
        }
    }
    return plan;
}

/// The plans of the current code generation, by start, and the starts demoted for good (they survive a code change).
class PlanTable {
public:
    /// The plan of `start` under `generation`, made by `make()` once per start and generation.
    template <class Make>
    [[nodiscard]] const Plan& Find(std::uint32_t start, std::uint64_t generation, Make&& make) {
        if (generation != plans_generation) {
            plans.clear();
            plans_generation = generation;
        }
        if (const auto it = plans.find(start); it != plans.end()) {
            return it->second;
        }
        return plans.emplace(start, make()).first->second;
    }
    void Demote(std::uint32_t start) {
        demoted.insert(start);
    }
    [[nodiscard]] bool Demoted(std::uint32_t start) const {
        return !demoted.empty() && demoted.contains(start);
    }
    [[nodiscard]] std::size_t DemotedCount() const {
        return demoted.size();
    }

private:
    std::unordered_map<std::uint32_t, Plan> plans;
    std::uint64_t plans_generation{~std::uint64_t{0}};
    std::unordered_set<std::uint32_t> demoted;
};

enum class Route : std::uint8_t {
    Front,             ///< the front runs it (policy off, not eligible, or demoted)
    Back,              ///< queued whole to the back
    TooManyParameters, ///< eligible, but more than MaxParameters words: the front runs it, counted
};

[[nodiscard]] inline Route Decide(Mode mode, const Plan& plan, bool demoted, std::size_t parameters) {
    if (mode == Mode::Off || plan.eligibility != Tegra::MacroEffects::Eligibility::Eligible || demoted) {
        return Route::Front;
    }
    return parameters > MaxParameters ? Route::TooManyParameters : Route::Back;
}

/// Whether the back's code copy must be replaced before a call is queued: none yet, or another generation. The front then
/// waits for LastEnd() first (WaitReason::CodeGeneration), so that no queued call runs on the copy it replaces.
[[nodiscard]] constexpr bool CodeCopyNeeded(bool copy_valid, std::uint64_t copy_generation, std::uint64_t generation) {
    return !copy_valid || copy_generation != generation;
}

/// The back's check of a back-run call: whether a write is in its analysed set (ascending).
[[nodiscard]] inline bool InWriteSet(std::span<const std::uint32_t> writes, std::uint32_t method) {
    return std::binary_search(writes.begin(), writes.end(), method);
}

/// What the back tells the front about calls that wrote outside their set (an unsound analysis: never expected).
struct EscapeLog {
    std::atomic<std::uint64_t> count{}; ///< back: fetch_add(release) after pushing to `starts`; front: load(acquire)
    std::vector<std::uint32_t> starts;  ///< back-written; the front reads it only after a full drain
    /// Back: at the end of a call that escaped.
    void Note(std::uint32_t start) {
        starts.push_back(start);
        count.fetch_add(1, std::memory_order_release);
    }
};

/// The front's side of the escape state machine: seen -> (back reports more) -> drain, copy every register back,
/// forget ownership, demote the starts for good -> seen.
struct FrontEscapes {
    std::uint64_t seen{};
    std::size_t starts_read{};

    /// Whether the back reported escapes the front has not handled. One acquire load.
    [[nodiscard]] bool Pending(const EscapeLog& log) const {
        return log.count.load(std::memory_order_acquire) != seen;
    }
    /// Handles them: `drain_and_copy()` waits for everything sent (Drain, WaitReason::Escape) and copies every register
    /// and shadow word from the back; then ownership is forgotten and the new starts are demoted. Returns the starts
    /// demoted now (each once, for the caller's error line).
    template <class DrainAndCopy>
    std::vector<std::uint32_t> Handle(EscapeLog& log, Ownership& owner, PlanTable& plans, DrainAndCopy&& drain_and_copy) {
        drain_and_copy();
        owner.Forget();
        seen = log.count.load(std::memory_order_acquire);
        std::vector<std::uint32_t> demoted_now;
        for (; starts_read < log.starts.size(); ++starts_read) {
            const std::uint32_t start = log.starts[starts_read];
            if (!plans.Demoted(start)) {
                plans.Demote(start);
                demoted_now.push_back(start);
            }
        }
        return demoted_now;
    }
};

/// verify: the front's dry run of a call over its register copies, with the shadow RAM rules of the back
/// (Maxwell3D::ProcessShadowRam), and what it observed.
class DryRun {
public:
    DryRun(std::span<const std::uint32_t> regs_, std::span<const std::uint32_t> shadow_, std::uint32_t control_)
        : regs{regs_}, shadow{shadow_}, control{control_} {}
    /// The macro's MME_READ.
    [[nodiscard]] std::uint32_t Read(std::uint32_t method) const {
        if (const auto it = reg_overlay.find(method); it != reg_overlay.end()) {
            return it->second;
        }
        return method < regs.size() ? regs[method] : 0;
    }
    /// The macro's write: noted, and applied to the overlay as the back applies it.
    void Write(std::uint32_t method, std::uint32_t value) {
        writes.emplace_back(method, value);
        if (method >= regs.size()) {
            return;
        }
        if (Tracks(control)) {
            shadow_overlay[method] = value;
        } else if (Replays(control)) {
            value = Shadow(method);
        }
        reg_overlay[method] = value;
    }
    [[nodiscard]] std::uint32_t Shadow(std::uint32_t method) const {
        if (const auto it = shadow_overlay.find(method); it != shadow_overlay.end()) {
            return it->second;
        }
        return method < shadow.size() ? shadow[method] : 0;
    }
    [[nodiscard]] std::uint32_t Register(std::uint32_t method) const {
        return Read(method);
    }

    std::vector<std::pair<std::uint32_t, std::uint32_t>> writes;
    std::vector<std::uint32_t> words; ///< every word the FIFO DMA reads returned, in order

private:
    std::span<const std::uint32_t> regs;
    std::span<const std::uint32_t> shadow;
    std::uint32_t control;
    std::unordered_map<std::uint32_t, std::uint32_t> reg_overlay;
    std::unordered_map<std::uint32_t, std::uint32_t> shadow_overlay;
};

/// What a verified call differs in, first found in this order.
enum class Difference : std::uint8_t {
    None,
    Outcome, ///< one run failed and the other did not
    Words,   ///< the words the back's FIFO DMA reads returned differ from the front's drained reads
    Writes,  ///< the methods or values written differ
    Escape,  ///< the dry run wrote outside the analysed set
    Value,   ///< a register or shadow word the call wrote differs from the dry run's
    View,    ///< a register a back-run call wrote earlier differs between the front's copy and the back
    Count,
};
inline constexpr std::size_t DifferenceCount = static_cast<std::size_t>(Difference::Count);

[[nodiscard]] constexpr const char* DifferenceName(Difference difference) {
    switch (difference) {
    case Difference::None: return "none";
    case Difference::Outcome: return "outcome";
    case Difference::Words: return "read words";
    case Difference::Writes: return "writes";
    case Difference::Escape: return "dry-run escape";
    case Difference::Value: return "written values";
    case Difference::View: return "front view";
    case Difference::Count: break;
    }
    return "unknown";
}

/// What the back recorded of a verified call (back-written, read by the front after a full drain).
struct BackRecord {
    bool success{};
    std::vector<std::uint32_t> words;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> writes;
    void Clear() {
        success = false;
        words.clear();
        writes.clear();
    }
};

/// Compares a verified call: the back's record and its registers after it (`back_reg`, `back_shadow`: functions of the
/// method) against the front's dry run over the same pre-call copies.
template <class BackReg, class BackShadow>
[[nodiscard]] Difference CompareCall(const BackRecord& back, bool front_success, const DryRun& front,
                                     std::span<const std::uint32_t> writes, std::uint32_t control, BackReg&& back_reg,
                                     BackShadow&& back_shadow) {
    if (back.success != front_success) {
        return Difference::Outcome;
    }
    if (back.words != front.words) {
        return Difference::Words;
    }
    if (back.writes != front.writes) {
        return Difference::Writes;
    }
    for (const auto& [method, value] : front.writes) {
        if (!InWriteSet(writes, method)) {
            return Difference::Escape;
        }
    }
    for (const std::uint32_t method : writes) {
        if (back_reg(method) != front.Register(method)) {
            return Difference::Value;
        }
        if (Tracks(control) && back_shadow(method) != front.Shadow(method)) {
            return Difference::Value;
        }
    }
    return Difference::None;
}

/// Statistics (EDEN_BACK_THREAD_STATS, full level of group engine, printed while the policy is not off).
struct Counters {
    std::atomic<std::uint64_t> calls{};       ///< front: calls queued to the back
    std::atomic<std::uint64_t> refused{};     ///< front: eligible calls kept on the front for their parameter count
    std::atomic<std::uint64_t> reads{};       ///< back: FIFO DMA reads of back-run calls
    std::atomic<std::uint64_t> words{};       ///< back: their words
    std::atomic<std::uint64_t> back_ticks{};  ///< back: Stamp() ticks in back-run calls
    std::atomic<std::uint64_t> failures{};    ///< back: back-run calls the interpreter failed
    std::array<std::atomic<std::uint64_t>, WaitReasonCount> waits{};      ///< front: waits that found the back behind
    std::array<std::atomic<std::uint64_t>, WaitReasonCount> wait_ticks{}; ///< front: their Stamp() ticks
    std::atomic<std::uint64_t> code_copies{}; ///< front: code copies for the back
    std::atomic<std::uint64_t> checks{};      ///< front, verify: calls checked
    std::array<std::atomic<std::uint64_t>, DifferenceCount> differences{}; ///< front, verify: by the first difference
    std::atomic<std::uint8_t> mode{};         ///< the policy while a front state runs (Off: the line is not printed)
    // Process totals, never taken: the alarm compares them with what the last report saw.
    std::atomic<std::uint64_t> escapes_total{};
    std::atomic<std::uint64_t> demotions_total{};
    std::atomic<std::uint64_t> differences_total{};
};

struct Totals {
    std::uint64_t calls{}, refused{}, reads{}, words{}, back_ticks{}, failures{};
    std::array<std::uint64_t, WaitReasonCount> waits{}, wait_ticks{};
    std::uint64_t code_copies{}, checks{};
    std::array<std::uint64_t, DifferenceCount> differences{};
    std::uint64_t escapes_total{}, demotions_total{}, differences_total{};
    Mode mode{Mode::Off};
};

[[nodiscard]] inline Totals TakeCounters(Counters& c) {
    const auto take = [](std::atomic<std::uint64_t>& counter) { return counter.exchange(0, std::memory_order_relaxed); };
    Totals t;
    t.calls = take(c.calls);
    t.refused = take(c.refused);
    t.reads = take(c.reads);
    t.words = take(c.words);
    t.back_ticks = take(c.back_ticks);
    t.failures = take(c.failures);
    for (std::size_t i = 0; i < WaitReasonCount; ++i) {
        t.waits[i] = take(c.waits[i]);
        t.wait_ticks[i] = take(c.wait_ticks[i]);
    }
    t.code_copies = take(c.code_copies);
    t.checks = take(c.checks);
    for (std::size_t i = 0; i < DifferenceCount; ++i) {
        t.differences[i] = take(c.differences[i]);
    }
    t.escapes_total = c.escapes_total.load(std::memory_order_relaxed);
    t.demotions_total = c.demotions_total.load(std::memory_order_relaxed);
    t.differences_total = c.differences_total.load(std::memory_order_relaxed);
    t.mode = static_cast<Mode>(c.mode.load(std::memory_order_relaxed));
    return t;
}

/// The line, next to the macro memory read lines. `ticks_per_us`: Stamp() ticks per microsecond.
[[nodiscard]] inline std::string FormatMacroOnBack(const Totals& t, double ticks_per_us, double seconds) {
    using DrawPathStats::Fixed;
    namespace Detail = DrawPathStats::Detail;
    const auto rate = [&](std::uint64_t value) { return Fixed(Detail::PerSecond(value, seconds), 0); };
    const auto us = [&](std::uint64_t ticks) {
        return Fixed(ticks_per_us > 0.0 && seconds > 0.0 ? static_cast<double>(ticks) / ticks_per_us / seconds : 0.0, 0);
    };
    std::string line = std::string{"Macros run on the back (macro_on_back="} + ModeName(t.mode) +
                       "): calls " + rate(t.calls) + "/s, their memory reads " + rate(t.reads) + "/s (" +
                       rate(t.words) + " words/s), back time " + us(t.back_ticks) + " us/s, failed " +
                       rate(t.failures) + "/s; kept on the front for their parameter count " + rate(t.refused) +
                       "/s; front waits for them (count/s, us/s): ";
    for (std::size_t i = 0; i < WaitReasonCount; ++i) {
        line += (i == 0 ? "" : ", ") + std::string{WaitReasonName(static_cast<WaitReason>(i))} + " " +
                rate(t.waits[i]) + " " + us(t.wait_ticks[i]);
    }
    line += "; code copies " + rate(t.code_copies) + "/s; escapes so far " + std::to_string(t.escapes_total) +
            ", demotions so far " + std::to_string(t.demotions_total) + " (both must be 0)";
    if (t.mode == Mode::Verify) {
        line += "; verify: checked " + rate(t.checks) + "/s, differences";
        for (std::size_t i = 1; i < DifferenceCount; ++i) {
            line += (i == 1 ? " " : ", ") + std::string{DifferenceName(static_cast<Difference>(i))} + " " +
                    std::to_string(t.differences[i]);
        }
        line += " (so far " + std::to_string(t.differences_total) + ", must be 0)";
    }
    return line;
}

} // namespace VideoCommon::MacroOnBack
