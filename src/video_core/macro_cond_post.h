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
// register read, so a sandboxed run is a pure function of the parameters and the DMA words. Then each call runs the
// interpreter sandboxed on probe DMA contents (equal words, low word different, high word different; four more on the
// first call of a start and generation): every run must read 6 words once at the same address and emit only 0x556, with
// one value (True or False) for every equal probe and the other for every different one. This is evidence by probing,
// not a proof for every value of the words (a comparison that only some probes tell apart from the 64-bit one passes).
namespace VideoCommon::MacroCondPost {

using Word = std::uint32_t;

/// EDEN_MACRO_COND_POST=1, read once.
[[nodiscard]] inline bool Enabled() {
    static const bool enabled = [] {
        const char* const value = std::getenv("EDEN_MACRO_COND_POST");
        return value != nullptr && value[0] == '1';
    }();
    return enabled;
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

/// Runs the call sandboxed on each probe's 6 DMA words. `interpreter` is not changed (no data RAM use, by the filter).
[[nodiscard]] inline Recognized Probe(Tegra::TuringMacroInterpreter& interpreter,
                                      std::span<const Tegra::TuringMacroInterpreter::Instruction> code, Word start,
                                      std::span<const Word> params, bool extended) {
    // {w0, w1, w2, w3, w4, w5}: words +0..+20; the comparison is (w0, w1) against (w4, w5). Equal probes first.
    static constexpr std::array<std::array<Word, 6>, 7> probes{{
        {0x13579bdfU, 0x2468ace0U, 0xdeadbeefU, 0x0badf00dU, 0x13579bdfU, 0x2468ace0U}, // equal
        {0x13579bdeU, 0x2468ace0U, 0xdeadbeefU, 0x0badf00dU, 0x13579bdfU, 0x2468ace0U}, // low words differ
        {0x13579bdfU, 0xa468ace0U, 0xdeadbeefU, 0x0badf00dU, 0x13579bdfU, 0x2468ace0U}, // high words differ
        {0U, 0U, 0xffffffffU, 0xffffffffU, 0U, 0U},                                     // equal, zero
        {0xffffffffU, 0xffffffffU, 0U, 0U, 0xffffffffU, 0xffffffffU},                   // equal, all ones
        {0U, 5U, 0U, 0U, 1U, 5U},                                                       // low smaller
        {9U, 7U, 9U, 7U, 9U, 6U},                                                       // high larger, +8 equal to +0
    }};
    constexpr std::array<bool, 7> equal{true, false, false, true, true, false, false};
    Recognized out;
    Word equal_value = 0;
    const std::size_t count = extended ? probes.size() : 3;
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

/// The front's cache (front thread only): the filter per start, and the readers of render_enable.mode, per code
/// generation. A macro that may read 0x556 (or whose reads are not known) could see the IfEqual/IfNotEqual value this
/// experiment writes in place of True/False: then every call is refused (step 1's "refuse and read exactly").
struct FrontCache {
    std::uint64_t generation{~std::uint64_t{0}};
    std::unordered_map<Word, Filter> filters;
    std::unordered_map<Word, bool> probed; ///< a start's first call ran the extended probes
    std::uint64_t readers_generation{~std::uint64_t{0}};
    std::uint64_t readers_positions{};
    bool mode_readers{};
    Word mode_reader_start{};
};

/// A cheap hash of the macro start table (FNV-1a), to notice a rebind.
[[nodiscard]] inline std::uint64_t HashPositions(std::span<const Word> positions) {
    std::uint64_t hash = 0xcbf29ce484222325ULL;
    for (const Word position : positions) {
        hash = (hash ^ position) * 0x100000001b3ULL;
    }
    return hash;
}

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
    const std::uint64_t misses = c.target_misses.load(std::memory_order_relaxed);
    return std::string{"; macro_cond_post (EDEN_MACRO_COND_POST"} + (render_thread_on ? "" : ", render_thread not on") +
           "): posted " + rate(take(c.posted)) + ", refused (no predicate, exact read) " +
           rate(take(c.refused_predicate)) + ", refused (recognition) " + rate(take(c.refused_recognition)) +
           ", render pass breaks " + rate(take(c.pass_breaks)) + ", target misses " + std::to_string(misses) +
           (misses != 0 ? " (ALARM)" : "");
}

} // namespace VideoCommon::MacroCondPost
