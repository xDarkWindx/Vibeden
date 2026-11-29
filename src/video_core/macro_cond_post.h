// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <string>
#include <unordered_map>

#include "video_core/macro_effects.h"
#include "video_core/macro_turing.h"

// docs/critical-path-study.md 10.76, steps 1 and 2: a cheap performance experiment (AGENTS.md 4.1) behind
// EDEN_MACRO_COND_POST=1, off by default. A native 3D macro whose FIFO DMA read only feeds the 64-bit comparison of the
// report words at +0 and +16, and whose only effect is render_enable.mode (True or False by that comparison), is not run
// on the split's front: the front sends render_enable = IfEqual/IfNotEqual at the read address instead, and the back posts
// the comparison to the render thread (vk_rasterizer.cpp TryPostMacroCondCompare), which resolves it on the GPU into the
// host conditional rendering predicate. No read goes back to the CPU. Off: nothing here runs.
//
// Recognition, by effect, never by title: the effects analysis (macro_effects.h) is the filter, cached per start and code
// generation: methods known and only 0x154, 0x155, 0x158 (the DMA) and 0x556 (render_enable.mode); no data RAM and no
// register read, so a sandboxed run is a pure function of the parameters and the DMA words. Each call runs the
// interpreter once, sandboxed, on equal DMA words: that run replaces the macro's own run and gives the address and the
// value set when the words are equal (the parameters choose both). The comparison itself is proven once per start, code
// generation and that value, by seven probe contents (equal, low word different, high word different, ...): every run
// must read 6 words once at the same address and emit only 0x556, one value for every equal probe and the other for every
// different one. This is evidence by probing, not a proof for every value of the words.
// A macro that reads render_enable.mode while a posted comparison is the register's value gets the exact True/False
// instead (Maxwell3D::FrontRunMacro's register read; counted as materialized).
namespace VideoCommon::MacroCondPost {

using Word = std::uint32_t;

/// EDEN_MACRO_COND_POST, read once: 0 off; 1 the comparison posted to the render thread (10.76, the predicate resolved
/// on the GPU); 2 (10.81) no post: the back draws when the report has not landed (the read would be stale) and reads
/// it exactly otherwise.
[[nodiscard]] inline int Mode() {
    static const int mode = [] {
        const char* const value = std::getenv("EDEN_MACRO_COND_POST");
        return value != nullptr && (value[0] == '1' || value[0] == '2') ? value[0] - '0' : 0;
    }();
    return mode;
}
[[nodiscard]] inline bool Enabled() {
    return Mode() != 0;
}

inline constexpr Word RenderEnableHigh = 0x554;
inline constexpr Word RenderEnableLow = 0x555;
inline constexpr Word RenderEnableMode = 0x556;
inline constexpr Word ModeFalse = 0, ModeTrue = 1, ModeIfEqual = 3, ModeIfNotEqual = 4;

/// Window counters for the "Render thread" line (relaxed; written only with the experiment on).
struct Counters {
    std::atomic<std::uint64_t> posted{};             ///< back: comparisons posted to the render thread
    std::atomic<std::uint64_t> refused_predicate{};  ///< back: no predicate could be installed; the call read exactly
    std::atomic<std::uint64_t> refused_recognition{}; ///< front: a DMA-reading macro call not recognized (ran as before)
    std::atomic<std::uint64_t> pass_breaks{};        ///< render thread: a posted comparison found a render pass open
    std::atomic<std::uint64_t> target_misses{};      ///< render thread alarm: the report words had no WFI target
    std::atomic<std::uint64_t> mode_reads_materialized{}; ///< front: a macro read render_enable.mode over a posted one
    std::atomic<std::uint64_t> recognized{};     ///< front (mode 2): calls recognized and sent as the comparison
    std::atomic<std::uint64_t> drawn{};          ///< back (mode 2): drawn, the report not landed (stale verdict)
    std::atomic<std::uint64_t> ran{};            ///< back (mode 2): read exactly, the report landed (or not decidable)
};
inline Counters counters;

/// From the split's front (one producer) to its back (one consumer): the comparison writes the front sent in place of a
/// recognized macro, in stream order. The back takes the head only when its write matches it (address and mode), so a
/// guest's own IfEqual/IfNotEqual write processed meanwhile keeps the path it always had; one with the same address and
/// mode is the same comparison. Full (the back never matched the head): the front refuses, counted.
class PostQueue {
public:
    static constexpr std::uint32_t Capacity = 64;
    [[nodiscard]] bool Push(std::uint64_t address, bool if_equal) {
        const std::uint32_t tail = tail_.load(std::memory_order_relaxed);
        if (tail - head_.load(std::memory_order_acquire) >= Capacity) {
            return false;
        }
        entries[tail % Capacity] = Key(address, if_equal);
        tail_.store(tail + 1, std::memory_order_release);
        return true;
    }
    [[nodiscard]] bool Take(std::uint64_t address, bool if_equal) {
        const std::uint32_t head = head_.load(std::memory_order_relaxed);
        if (head == tail_.load(std::memory_order_acquire) || entries[head % Capacity] != Key(address, if_equal)) {
            return false;
        }
        head_.store(head + 1, std::memory_order_release);
        return true;
    }

private:
    [[nodiscard]] static constexpr std::uint64_t Key(std::uint64_t address, bool if_equal) {
        return address | (std::uint64_t{if_equal} << 63);
    }
    std::array<std::uint64_t, Capacity> entries{};
    std::atomic<std::uint32_t> head_{0}, tail_{0};
};

/// The static filter's answer for one start and code generation.
enum class Filter : std::uint8_t {
    NoDma,     ///< the macro never emits 0x158: not a candidate (not counted)
    Candidate, ///< passes the filter; each call is probed
    Refused,   ///< reads memory (or its methods are not known) and does more than the comparison (counted per call)
};

[[nodiscard]] inline Filter Classify(const Tegra::MacroEffects::Effects& effects, const char*& reason) {
    bool dma = false, mode = false;
    for (const Word method : effects.methods) {
        dma |= method == Tegra::MacroEffects::MmeDmaReadFifoed;
        mode |= method == RenderEnableMode;
    }
    if (!dma && effects.methods_known) {
        return Filter::NoDma;
    }
    reason = nullptr;
    if (!effects.complete || !effects.methods_known) {
        reason = "methods not known";
    } else if (effects.data_ram) {
        reason = "uses the data RAM";
    } else if (!effects.register_reads_known || !effects.register_reads.empty()) {
        reason = "reads registers";
    } else if (!mode) {
        reason = "does not write render_enable.mode";
    } else {
        for (const Word method : effects.methods) {
            if (method != 0x154 && method != 0x155 && method != Tegra::MacroEffects::MmeDmaReadFifoed &&
                method != RenderEnableMode) {
                reason = "writes other methods";
                break;
            }
        }
    }
    return reason == nullptr ? Filter::Candidate : Filter::Refused;
}

struct Recognized {
    bool ok{};
    const char* reason{"not probed"};
    std::uint64_t address{}; ///< the DMA read's GPU address
    bool if_equal{};         ///< the macro sets True when the two words are equal (IfEqual), else IfNotEqual
};

inline constexpr std::size_t ProbeCount = 7;

/// Runs the call sandboxed on the first `count` probes' 6 DMA words (1: the shape, the address and the equal value only;
/// ProbeCount: also the comparison). `interpreter` is not changed (no data RAM use, by the filter).
[[nodiscard]] inline Recognized Probe(Tegra::TuringMacroInterpreter& interpreter,
                                      std::span<const Tegra::TuringMacroInterpreter::Instruction> code, Word start,
                                      std::span<const Word> params, std::size_t count) {
    // {w0, w1, w2, w3, w4, w5}: words +0..+20; the comparison is (w0, w1) against (w4, w5). Equal probes first.
    static constexpr std::array<std::array<Word, 6>, ProbeCount> probes{{
        {0x13579bdfU, 0x2468ace0U, 0xdeadbeefU, 0x0badf00dU, 0x13579bdfU, 0x2468ace0U}, // equal
        {0x13579bdeU, 0x2468ace0U, 0xdeadbeefU, 0x0badf00dU, 0x13579bdfU, 0x2468ace0U}, // low words differ
        {0x13579bdfU, 0xa468ace0U, 0xdeadbeefU, 0x0badf00dU, 0x13579bdfU, 0x2468ace0U}, // high words differ
        {0U, 0U, 0xffffffffU, 0xffffffffU, 0U, 0U},                                     // equal, zero
        {0xffffffffU, 0xffffffffU, 0U, 0U, 0xffffffffU, 0xffffffffU},                   // equal, all ones
        {0U, 5U, 0U, 0U, 1U, 5U},                                                       // low smaller
        {9U, 7U, 9U, 7U, 9U, 6U},                                                       // high larger, +8 equal to +0
    }};
    constexpr std::array<bool, ProbeCount> equal{true, false, false, true, true, false, false};
    Recognized out;
    Word equal_value = 0;
    count = count < ProbeCount ? count : ProbeCount;
    for (std::size_t p = 0; p < count; ++p) {
        std::uint32_t reads = 0, emits = 0;
        std::uint64_t address = 0;
        Word value = ~0U;
        bool bad_read = false, bad_emit = false;
        const auto read = [](Word) -> Word { return 0; }; // the filter rules register reads out
        const auto emit = [&](Word method, Word argument) {
            if (method == RenderEnableMode && emits == 0) {
                value = argument;
            } else {
                bad_emit = true;
            }
            ++emits;
            return true;
        };
        const auto memory_read_fn = [&](std::uint64_t at, std::span<Word> words) {
            ++reads;
            address = at;
            if (words.size() != 6) {
                bad_read = true;
                return false;
            }
            for (std::size_t i = 0; i < 6; ++i) {
                words[i] = probes[p][i];
            }
            return true;
        };
        const Tegra::MemoryReadView memory_read{memory_read_fn};
        const auto result = interpreter.ExecuteDecoded(code, start, params, read, emit, memory_read);
        if (bad_read) {
            out.reason = "the DMA read is not 6 words";
            return out;
        }
        if (!result.success) {
            out.reason = "a probe run failed";
            return out;
        }
        if (reads != 1) {
            out.reason = "not exactly one DMA read";
            return out;
        }
        if (bad_emit || emits != 1) {
            out.reason = "emits other than one render_enable.mode";
            return out;
        }
        if (value != ModeTrue && value != ModeFalse) {
            out.reason = "render_enable.mode other than True or False";
            return out;
        }
        if (p == 0) {
            out.address = address;
            equal_value = value;
        } else if (address != out.address) {
            out.reason = "the DMA address depends on the words read";
            return out;
        } else if ((value == equal_value) != equal[p]) {
            out.reason = "the mode is not the 64-bit comparison of +0 and +16";
            return out;
        }
    }
    out.ok = true;
    out.reason = nullptr;
    out.if_equal = equal_value == ModeTrue;
    return out;
}

/// A start's verdict for one code generation (front thread only).
struct Entry {
    Filter filter{Filter::NoDma};
    std::uint8_t proven{};  ///< bit v: the comparison was proven for calls that set v on equal words (v = 0 or 1)
    std::uint8_t refused{}; ///< bit v: the proof failed for v (every such call is refused without probing again)
};

/// The front's state (front thread only): the verdicts of the current code generation, and the comparison last sent
/// while render_enable.mode still holds what it sent (`written`), for a macro that reads the register.
struct FrontCache {
    std::uint64_t generation{~std::uint64_t{0}};
    std::unordered_map<Word, Entry> entries;
    bool pending{};
    std::uint64_t pending_address{};
    bool pending_if_equal{};
    Word pending_written{};
    bool materialized{};       ///< a read already answered: later reads take `materialized_value` with no drain
    Word materialized_value{};
};

/// The part of the "Render thread" line; empty with the experiment off.
[[nodiscard]] inline std::string FormatLine(Counters& c, double seconds, bool render_thread_on) {
    if (!Enabled()) {
        return {};
    }
    const auto take = [](std::atomic<std::uint64_t>& v) { return v.exchange(0, std::memory_order_relaxed); };
    const auto rate = [&](std::uint64_t value) {
        return std::to_string(seconds > 0.0 ? static_cast<std::uint64_t>(static_cast<double>(value) / seconds + 0.5)
                                            : 0) +
               "/s";
    };
    if (Mode() == 2) {
        return std::string{"; macro_cond_post (EDEN_MACRO_COND_POST=2"} +
               (render_thread_on ? "" : ", render_thread not on") + "): recognized " + rate(take(c.recognized)) +
               ", refused (recognition) " + rate(take(c.refused_recognition)) + ", drawn (report not landed) " +
               rate(take(c.drawn)) + ", ran (report landed) " + rate(take(c.ran)) + ", mode reads materialized " +
               rate(take(c.mode_reads_materialized));
    }
    const std::uint64_t misses = c.target_misses.load(std::memory_order_relaxed);
    return std::string{"; macro_cond_post (EDEN_MACRO_COND_POST"} + (render_thread_on ? "" : ", render_thread not on") +
           "): posted " + rate(take(c.posted)) + ", refused (no predicate, exact read) " +
           rate(take(c.refused_predicate)) + ", refused (recognition) " + rate(take(c.refused_recognition)) +
           ", render pass breaks " + rate(take(c.pass_breaks)) + ", mode reads materialized " +
           rate(take(c.mode_reads_materialized)) + ", target misses " + std::to_string(misses) +
           (misses != 0 ? " (ALARM)" : "");
}

} // namespace VideoCommon::MacroCondPost
