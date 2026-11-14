// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <locale>
#include <sstream>
#include <string>
#include <utility>

#include "video_core/shader_build_stats.h"

// docs/speed-round.md V10.3, statistics only: the measure before the design of a persistent draw and of macro writes
// applied in a block. Nothing here changes what the emulator does; every caller counts only with the statistics on
// (VideoCommon::BackStats::Enabled()). Pure (integers, strings and atomics; no Vulkan, no log, no hash function: the
// callers hash with Common::CityHash64 and hand the hashes in), so that the tests run THE accumulators and THE lines the
// emulator logs (src/tests/video_core/draw_path_stats.cpp, built by tools/frame-stats-harness).
//
// Threads: the draw coherence (item 1), the uniform copies (item 2), the compact table split (item 3) and the ring
// and method costs (items 5 and 6, back side) are the draw thread's own (plain integers; the 4 s report runs on it).
// The macro write runs (item 5, front side) are counted by the split's front in its state and published at the end of
// each macro into relaxed atomics (MacroCounters); the flush batches (item 4) and the uniform memo misses (item 2) are
// relaxed atomics too (FlushCounters, UniformMissCounters), as BackStats::Shared is. The engine registry
// (EngineRegistry) is written by the front when it binds a subchannel and read by the back when the engine of the
// ring changes: relaxed atomics, a lagging entry reads as "unknown".
namespace VideoCommon::DrawPathStats {

using ShaderBuildStats::Fixed;

namespace Detail {
[[nodiscard]] inline double PerSecond(std::uint64_t value, double seconds) {
    return seconds > 0.0 ? static_cast<double>(value) / seconds : 0.0;
}
[[nodiscard]] inline double Percent(std::uint64_t part, std::uint64_t whole) {
    return whole != 0 ? static_cast<double>(part) * 100.0 / static_cast<double>(whole) : 0.0;
}
[[nodiscard]] inline double Ratio(std::uint64_t part, std::uint64_t whole) {
    return whole != 0 ? static_cast<double>(part) / static_cast<double>(whole) : 0.0;
}
inline std::uint64_t Take(std::atomic<std::uint64_t>& counter) {
    return counter.exchange(0, std::memory_order_relaxed);
}
inline void Add(std::atomic<std::uint64_t>& counter, std::uint64_t value) {
    counter.fetch_add(value, std::memory_order_relaxed);
}
inline void Max(std::atomic<std::uint64_t>& counter, std::uint64_t value) {
    std::uint64_t current = counter.load(std::memory_order_relaxed);
    while (value > current && !counter.compare_exchange_weak(current, value, std::memory_order_relaxed)) {
    }
}
} // namespace Detail

// ---------------------------------------------------------------------------------------------------------------------
// Item 1: draw coherence. Each draw is compared with the last draw of the SAME pipeline (the last time that pipeline was
// configured): the fields below equal or not, and which epochs changed between the two. It is the hit rate a draw kept
// as a persistent object could have.

enum class Field : std::size_t {
    Handles,      ///< The handle words the draw read (hash)
    Banks,        ///< The resolved view and sampler ids (hash)
    Uniform,      ///< Uniform bindings: device address and size per stage and slot (hash)
    Storage,      ///< Storage bindings (hash)
    Vertex,       ///< Vertex bindings (hash)
    Index,        ///< Index binding (hash)
    UniformBytes, ///< The bytes the fast uniform path copied (hash)
    Count,
};
inline constexpr std::size_t FieldCount = static_cast<std::size_t>(Field::Count);

enum class Epoch : std::size_t {
    Mapping,  ///< MemoryManager::CommandMapGeneration
    Buffers,  ///< BufferCache binding_epoch
    Textures, ///< TextureCache::BankGeneration
    Count,
};
inline constexpr std::size_t EpochCount = static_cast<std::size_t>(Epoch::Count);

struct Snapshot {
    const void* pipeline{}; ///< nullptr: no use kept (a pipeline not drawn yet)
    std::array<std::uint64_t, FieldCount> fields{};
    std::array<std::uint64_t, EpochCount> epochs{};
};

/// What BufferCache::HashDrawBindings gives: the hashes of the draw's bindings and the cache's binding epoch.
struct BindingHashes {
    std::uint64_t uniform{};
    std::uint64_t storage{};
    std::uint64_t vertex{};
    std::uint64_t index{};
    std::uint64_t epoch{};
};

struct CoherenceCounters {
    std::uint64_t draws{};          ///< Draws noted
    std::uint64_t first_use{};      ///< ... whose pipeline had no use kept (not compared)
    std::uint64_t same_pipeline{};  ///< ... drawn with the pipeline of the draw just before (all draws)
    std::array<std::uint64_t, FieldCount> same{}; ///< Compared draws with the field equal
    std::uint64_t all_same{};             ///< Compared draws with every field equal
    std::uint64_t all_same_consecutive{}; ///< ... and the pipeline of the draw just before
    std::array<std::uint64_t, EpochCount> epoch_changed{}; ///< Compared draws whose epoch moved since that use
    std::uint64_t all_same_no_epoch{};    ///< Every field equal and no epoch moved
};

/// The draw thread's accumulator. `kept` is the pipeline's own snapshot of its last use (a member of the pipeline,
/// written only here, so only with the statistics on).
class Coherence {
public:
    void Note(Snapshot& kept, const Snapshot& now) {
        ++counters.draws;
        const bool consecutive = now.pipeline != nullptr && now.pipeline == last_pipeline;
        if (consecutive) {
            ++counters.same_pipeline;
        }
        last_pipeline = now.pipeline;
        if (kept.pipeline == nullptr) {
            ++counters.first_use;
        } else {
            bool all = true;
            for (std::size_t field = 0; field < FieldCount; ++field) {
                if (kept.fields[field] == now.fields[field]) {
                    ++counters.same[field];
                } else {
                    all = false;
                }
            }
            bool epoch_moved = false;
            for (std::size_t epoch = 0; epoch < EpochCount; ++epoch) {
                if (kept.epochs[epoch] != now.epochs[epoch]) {
                    ++counters.epoch_changed[epoch];
                    epoch_moved = true;
                }
            }
            if (all) {
                ++counters.all_same;
                if (consecutive) {
                    ++counters.all_same_consecutive;
                }
                if (!epoch_moved) {
                    ++counters.all_same_no_epoch;
                }
            }
        }
        kept = now;
    }

    /// The counters of the interval; the last pipeline stays (the next draw compares with it).
    [[nodiscard]] CoherenceCounters Take() {
        return std::exchange(counters, CoherenceCounters{});
    }

    /// A new session: nothing of the last game is compared.
    void Reset() {
        counters = {};
        last_pipeline = nullptr;
    }

private:
    CoherenceCounters counters{};
    const void* last_pipeline{};
};

[[nodiscard]] inline std::string FormatCoherence(const CoherenceCounters& c, double seconds) {
    const std::uint64_t compared = c.draws - c.first_use;
    const auto same = [&](Field field) { return Fixed(Detail::Percent(c.same[static_cast<std::size_t>(field)], compared), 1); };
    const auto moved = [&](Epoch epoch) {
        return Fixed(Detail::Percent(c.epoch_changed[static_cast<std::size_t>(epoch)], compared), 1);
    };
    std::string line = "Draw coherence with the last use of the same pipeline (V10.3 item 1): draws ";
    line += Fixed(Detail::PerSecond(c.draws, seconds), 0) + "/s, of which a pipeline's first use ";
    line += Fixed(Detail::PerSecond(c.first_use, seconds), 0) + "/s; the pipeline of the draw just before ";
    line += Fixed(Detail::Percent(c.same_pipeline, c.draws), 1) + "% of the draws. Of the compared draws, equal: handle words ";
    line += same(Field::Handles) + "%, view and sampler ids " + same(Field::Banks) + "%, uniform bindings ";
    line += same(Field::Uniform) + "%, storage bindings " + same(Field::Storage) + "%, vertex bindings ";
    line += same(Field::Vertex) + "%, index binding " + same(Field::Index) + "%, fast uniform bytes ";
    line += same(Field::UniformBytes) + "%; every field ";
    line += Fixed(Detail::Percent(c.all_same, compared), 1) + "% (and the pipeline of the draw just before ";
    line += Fixed(Detail::Percent(c.all_same_consecutive, compared), 1) + "%). Moved since that use: mapping generation ";
    line += moved(Epoch::Mapping) + "%, buffer cache epoch " + moved(Epoch::Buffers) + "%, texture bank generation ";
    line += moved(Epoch::Textures) + "%; every field equal and no epoch moved ";
    line += Fixed(Detail::Percent(c.all_same_no_epoch, compared), 1) + "%";
    return line;
}

// ---------------------------------------------------------------------------------------------------------------------
// Item 2: the fast uniform path (BufferCache::BindHostGraphicsUniformBuffer) and why the uniform bind memo misses.

/// Why a BindGraphicsUniformBuffer looked up in its memo did not hit: the first part of the key that differs from the
/// kept one, in this order, or the binding no longer being the one the memo left.
enum class UniformMiss : std::size_t {
    NoEntry,        ///< Nothing kept (first bind of the slot, cleared by a disable, an unmapped bind or no memo)
    Channel,        ///< Another channel or address space
    Generation,     ///< The mapping generation moved
    Epoch,          ///< The buffer cache binding epoch moved
    Address,        ///< Another GPU address
    Size,           ///< Another size
    BindingChanged, ///< The key is the kept one; the binding was changed since (an update of the buffers)
    Count,
};
inline constexpr std::size_t UniformMissCount = static_cast<std::size_t>(UniformMiss::Count);

/// `stored`: the memo's kept key, nullptr when it keeps nothing. Key: video_core/buffer_cache/binding_memo.h
/// UniformBindMemoKey (a template so that the tests need not include it).
template <typename Key>
[[nodiscard]] UniformMiss ClassifyUniformMiss(const Key* stored, const Key& now) {
    if (stored == nullptr) {
        return UniformMiss::NoEntry;
    }
    if (stored->channel != now.channel || stored->address_space != now.address_space) {
        return UniformMiss::Channel;
    }
    if (stored->generation != now.generation) {
        return UniformMiss::Generation;
    }
    if (stored->epoch != now.epoch) {
        return UniformMiss::Epoch;
    }
    if (stored->gpu_addr != now.gpu_addr) {
        return UniformMiss::Address;
    }
    if (stored->size != now.size) {
        return UniformMiss::Size;
    }
    return UniformMiss::BindingChanged;
}

/// The memo's misses by reason (the engine thread that binds: the back with the split; relaxed atomics).
struct UniformMissCounters {
    std::array<std::atomic<std::uint64_t>, UniformMissCount> misses{};
};

struct UniformTotals {
    std::uint64_t draws{};
    std::uint64_t fast_calls{}, fast_bytes{}; ///< Copies from guest memory into the stream buffer
    std::uint64_t root_calls{}, root_bytes{}; ///< Copies of a native root table
    std::array<std::uint64_t, UniformMissCount> misses{};
};

inline void NoteUniformMiss(UniformMissCounters& counters, UniformMiss reason) {
    Detail::Add(counters.misses[static_cast<std::size_t>(reason)], 1);
}

inline void TakeMisses(UniformMissCounters& counters, UniformTotals& totals) {
    for (std::size_t reason = 0; reason < UniformMissCount; ++reason) {
        totals.misses[reason] = Detail::Take(counters.misses[reason]);
    }
}

[[nodiscard]] inline std::string FormatUniform(const UniformTotals& t) {
    const auto per_draw = [&](std::uint64_t value, int digits) { return Fixed(Detail::Ratio(value, t.draws), digits); };
    const auto miss = [&](UniformMiss reason) { return per_draw(t.misses[static_cast<std::size_t>(reason)], 3); };
    std::string line = "Fast uniform copies (V10.3 item 2), per draw: from guest memory ";
    line += per_draw(t.fast_calls, 2) + " copies of " + per_draw(t.fast_bytes, 0) + " B; native root tables ";
    line += per_draw(t.root_calls, 2) + " copies of " + per_draw(t.root_bytes, 0) + " B. Uniform bind memo misses per draw ";
    line += "by the first difference: nothing kept " + miss(UniformMiss::NoEntry) + ", channel or address space ";
    line += miss(UniformMiss::Channel) + ", mapping generation " + miss(UniformMiss::Generation) + ", buffer cache epoch ";
    line += miss(UniformMiss::Epoch) + ", GPU address " + miss(UniformMiss::Address) + ", size ";
    line += miss(UniformMiss::Size) + ", binding changed since " + miss(UniformMiss::BindingChanged);
    return line;
}

// ---------------------------------------------------------------------------------------------------------------------
// Item 3 (gate G1 of future-optimizations-plan.md): the time of the handles, resolve and push images spans of draws
// with a compact texture table and of draws without one.

enum class TexSpan : std::size_t { Handles, Resolve, PushImages, Count };
inline constexpr std::size_t TexSpanCount = static_cast<std::size_t>(TexSpan::Count);

struct TableSplit {
    std::array<std::uint64_t, 2> draws{}; ///< [0] no compact table, [1] at least one
    std::array<std::array<std::uint64_t, TexSpanCount>, 2> ticks{};
    std::uint64_t unmeasured{}; ///< Draws whose spans went back (a report in between)

    /// `before` and `after`: the three spans' totals at the start and at the end of the draw's configure.
    void Note(bool with_table, const std::array<std::uint64_t, TexSpanCount>& before,
              const std::array<std::uint64_t, TexSpanCount>& after) {
        for (std::size_t span = 0; span < TexSpanCount; ++span) {
            if (after[span] < before[span]) {
                ++unmeasured;
                return;
            }
        }
        const std::size_t row = with_table ? 1 : 0;
        ++draws[row];
        for (std::size_t span = 0; span < TexSpanCount; ++span) {
            ticks[row][span] += after[span] - before[span];
        }
    }
};

[[nodiscard]] inline std::string FormatTableSplit(const TableSplit& s, double ticks_per_us, double seconds) {
    const auto us = [&](std::size_t row, std::size_t span) {
        return Fixed(ticks_per_us > 0.0 && s.draws[row] != 0
                         ? static_cast<double>(s.ticks[row][span]) / ticks_per_us / static_cast<double>(s.draws[row])
                         : 0.0,
                     2);
    };
    std::uint64_t with_ticks = 0, all_ticks = 0;
    for (std::size_t span = 0; span < TexSpanCount; ++span) {
        with_ticks += s.ticks[1][span];
        all_ticks += s.ticks[0][span] + s.ticks[1][span];
    }
    std::string line = "Texture spans by compact table (V10.3 item 3, gate G1): draws with a compact table ";
    line += Fixed(Detail::PerSecond(s.draws[1], seconds), 0) + "/s, us per draw handles " + us(1, 0) + ", resolve ";
    line += us(1, 1) + ", push images " + us(1, 2) + "; draws without ";
    line += Fixed(Detail::PerSecond(s.draws[0], seconds), 0) + "/s, us per draw handles " + us(0, 0) + ", resolve ";
    line += us(0, 1) + ", push images " + us(0, 2) + "; share of the three spans in draws with a table ";
    line += Fixed(Detail::Percent(with_ticks, all_ticks), 1) + "%; draws not measured " + std::to_string(s.unmeasured);
    return line;
}

// ---------------------------------------------------------------------------------------------------------------------
// Item 4: the batches FlushCaching hands to the caches (RasterizerVulkan::InnerInvalidation), by what put ranges in the
// accumulator since the last one, and whether they changed something.

/// Bits of what added ranges to a memory manager's accumulator (MemoryManager::WriteBlockCached, a constant buffer
/// upload of one word or of several; AccumulateInvalidation, a deferred inline upload).
enum OriginBit : std::uint8_t {
    OriginCbufOneWord = 1,
    OriginCbufWords = 2,
    OriginInline = 4,
};

enum class BatchOrigin : std::size_t {
    CbufOneWord, ///< Only constant buffer uploads of one word
    CbufWords,   ///< Only constant buffer uploads of several words
    CbufBoth,    ///< Constant buffer uploads of both kinds, nothing else
    Inline,      ///< Only deferred inline uploads
    Mixed,       ///< Constant buffer uploads and deferred inline uploads
    Unknown,     ///< No origin noted
    Count,
};
inline constexpr std::size_t BatchOriginCount = static_cast<std::size_t>(BatchOrigin::Count);

[[nodiscard]] constexpr BatchOrigin ClassifyBatch(std::uint8_t origins) {
    const bool one = (origins & OriginCbufOneWord) != 0;
    const bool words = (origins & OriginCbufWords) != 0;
    const bool inline_upload = (origins & OriginInline) != 0;
    if (inline_upload) {
        return one || words ? BatchOrigin::Mixed : BatchOrigin::Inline;
    }
    if (one && words) {
        return BatchOrigin::CbufBoth;
    }
    if (one) {
        return BatchOrigin::CbufOneWord;
    }
    if (words) {
        return BatchOrigin::CbufWords;
    }
    return BatchOrigin::Unknown;
}

struct FlushCounters {
    std::atomic<std::uint64_t> cbuf_one_word{}, cbuf_words{}, inline_writes{}; ///< Additions to an accumulator
    std::atomic<std::uint64_t> batches{};
    std::array<std::atomic<std::uint64_t>, BatchOriginCount> by_origin{};
    std::atomic<std::uint64_t> texture_changed{}; ///< Batches that marked an image (the texture bank generation moved)
    std::atomic<std::uint64_t> buffer_touched{};  ///< Batches with a range on a registered buffer
    std::atomic<std::uint64_t> neither{};         ///< Batches with neither
};

struct FlushTotals {
    std::uint64_t cbuf_one_word{}, cbuf_words{}, inline_writes{};
    std::uint64_t batches{};
    std::array<std::uint64_t, BatchOriginCount> by_origin{};
    std::uint64_t texture_changed{}, buffer_touched{}, neither{};
};

/// One accumulator addition (the thread of the memory manager's engine: the back with the split).
[[nodiscard]] constexpr std::uint8_t CbufOrigin(std::size_t bytes) {
    return bytes <= 4 ? OriginCbufOneWord : OriginCbufWords;
}

inline void NoteAddition(FlushCounters& counters, std::uint8_t origin) {
    Detail::Add(origin == OriginCbufOneWord ? counters.cbuf_one_word
                : origin == OriginCbufWords ? counters.cbuf_words
                                            : counters.inline_writes,
                1);
}

inline void NoteBatch(FlushCounters& counters, std::uint8_t origins, bool texture_changed, bool buffer_touched) {
    Detail::Add(counters.batches, 1);
    Detail::Add(counters.by_origin[static_cast<std::size_t>(ClassifyBatch(origins))], 1);
    if (texture_changed) {
        Detail::Add(counters.texture_changed, 1);
    }
    if (buffer_touched) {
        Detail::Add(counters.buffer_touched, 1);
    }
    if (!texture_changed && !buffer_touched) {
        Detail::Add(counters.neither, 1);
    }
}

[[nodiscard]] inline FlushTotals TakeFlush(FlushCounters& counters) {
    FlushTotals totals;
    totals.cbuf_one_word = Detail::Take(counters.cbuf_one_word);
    totals.cbuf_words = Detail::Take(counters.cbuf_words);
    totals.inline_writes = Detail::Take(counters.inline_writes);
    totals.batches = Detail::Take(counters.batches);
    for (std::size_t origin = 0; origin < BatchOriginCount; ++origin) {
        totals.by_origin[origin] = Detail::Take(counters.by_origin[origin]);
    }
    totals.texture_changed = Detail::Take(counters.texture_changed);
    totals.buffer_touched = Detail::Take(counters.buffer_touched);
    totals.neither = Detail::Take(counters.neither);
    return totals;
}

[[nodiscard]] inline std::string FormatFlush(const FlushTotals& t, double seconds) {
    const auto rate = [&](std::uint64_t value) { return Fixed(Detail::PerSecond(value, seconds), 0) + "/s"; };
    const auto origin = [&](BatchOrigin o) { return rate(t.by_origin[static_cast<std::size_t>(o)]); };
    std::string line = "Flush caching batches by origin (V10.3 item 4): ";
    line += rate(t.batches) + "; only constant buffer uploads of one word " + origin(BatchOrigin::CbufOneWord);
    line += ", only of several words " + origin(BatchOrigin::CbufWords) + ", of both " + origin(BatchOrigin::CbufBoth);
    line += ", only deferred inline uploads " + origin(BatchOrigin::Inline) + ", constant buffer and inline ";
    line += origin(BatchOrigin::Mixed) + ", no origin noted " + origin(BatchOrigin::Unknown);
    line += "; additions: constant buffer uploads of one word " + rate(t.cbuf_one_word) + ", of several words ";
    line += rate(t.cbuf_words) + ", deferred inline uploads " + rate(t.inline_writes);
    line += "; batches that marked an image " + rate(t.texture_changed) + ", with a range on a registered buffer ";
    line += rate(t.buffer_touched) + ", neither " + rate(t.neither) + " (the shader cache is not asked)";
    return line;
}

// ---------------------------------------------------------------------------------------------------------------------
// Item 5, front side: the writes of the 3D engine's macros as the split's front sends them (Maxwell3D::FrontWrite).

/// What the front did with one write (the value FrontWrite returns; statistics only).
enum class WriteOutcome : std::uint8_t {
    NotExecutableSent,   ///< Outside the execution mask, sent to the back
    NotExecutableRepeat, ///< Outside the execution mask, left out: it repeats the register and the shadow
    ExecutableSent,      ///< In the execution mask, sent
    ExecutableLeftOut,   ///< In the execution mask, left out by the instance loop (C-2)
    OutsideRegisters,    ///< Past the register file, ignored
    Count,
};
inline constexpr std::size_t WriteOutcomeCount = static_cast<std::size_t>(WriteOutcome::Count);

/// Run lengths: 1, 2-3, 4-7, 8-15, 16-31, 32 and more.
inline constexpr std::size_t RunBuckets = 6;
[[nodiscard]] constexpr std::size_t RunBucket(std::uint64_t length) {
    std::size_t bucket = 0;
    while (bucket + 1 < RunBuckets && length >= (std::uint64_t{2} << bucket)) {
        ++bucket;
    }
    return bucket;
}

struct MacroTotals {
    std::uint64_t invocations{};
    std::array<std::uint64_t, WriteOutcomeCount> writes{}; ///< Macro writes by outcome
    std::uint64_t direct_repeats{};                        ///< Writes of the command stream left out as repeats
    std::uint64_t runs{};      ///< Runs of consecutive not-executable writes sent (P-4's blocks)
    std::uint64_t run_writes{};
    std::array<std::uint64_t, RunBuckets> runs_by_length{}, writes_by_length{};
    std::uint64_t longest_run{};
};

/// The front's accumulator: a run is the not-executable writes a macro sends one after the other; an executable write
/// it sends ends it, and so does the end of the macro. Writes that are not sent (repeats, C-2, past the registers)
/// put nothing in the ring and neither extend nor end a run.
class MacroRuns {
public:
    void Note(WriteOutcome outcome) {
        ++totals.writes[static_cast<std::size_t>(outcome)];
        if (outcome == WriteOutcome::NotExecutableSent) {
            ++current;
        } else if (outcome == WriteOutcome::ExecutableSent) {
            EndRun();
        }
    }
    void NoteDirectRepeat() {
        ++totals.direct_repeats;
    }
    void EndMacro() {
        EndRun();
        ++totals.invocations;
    }
    [[nodiscard]] const MacroTotals& Totals() const {
        return totals;
    }
    /// Hands the totals over and starts again (an open run stays open).
    [[nodiscard]] MacroTotals Take() {
        return std::exchange(totals, MacroTotals{});
    }

private:
    void EndRun() {
        if (current == 0) {
            return;
        }
        const std::size_t bucket = RunBucket(current);
        ++totals.runs;
        totals.run_writes += current;
        ++totals.runs_by_length[bucket];
        totals.writes_by_length[bucket] += current;
        totals.longest_run = (std::max)(totals.longest_run, current);
        current = 0;
    }

    MacroTotals totals{};
    std::uint64_t current{};
};

struct MacroCounters {
    std::atomic<std::uint64_t> invocations{};
    std::array<std::atomic<std::uint64_t>, WriteOutcomeCount> writes{};
    std::atomic<std::uint64_t> direct_repeats{}, runs{}, run_writes{};
    std::array<std::atomic<std::uint64_t>, RunBuckets> runs_by_length{}, writes_by_length{};
    std::atomic<std::uint64_t> longest_run{};
};

/// The front, at the end of a macro: what the runs counted since the last publish goes to the shared counters.
inline void Publish(MacroRuns& runs, MacroCounters& counters) {
    const MacroTotals t = runs.Take();
    Detail::Add(counters.invocations, t.invocations);
    for (std::size_t outcome = 0; outcome < WriteOutcomeCount; ++outcome) {
        Detail::Add(counters.writes[outcome], t.writes[outcome]);
    }
    Detail::Add(counters.direct_repeats, t.direct_repeats);
    Detail::Add(counters.runs, t.runs);
    Detail::Add(counters.run_writes, t.run_writes);
    for (std::size_t bucket = 0; bucket < RunBuckets; ++bucket) {
        Detail::Add(counters.runs_by_length[bucket], t.runs_by_length[bucket]);
        Detail::Add(counters.writes_by_length[bucket], t.writes_by_length[bucket]);
    }
    Detail::Max(counters.longest_run, t.longest_run);
}

[[nodiscard]] inline MacroTotals TakeMacro(MacroCounters& counters) {
    MacroTotals t;
    t.invocations = Detail::Take(counters.invocations);
    for (std::size_t outcome = 0; outcome < WriteOutcomeCount; ++outcome) {
        t.writes[outcome] = Detail::Take(counters.writes[outcome]);
    }
    t.direct_repeats = Detail::Take(counters.direct_repeats);
    t.runs = Detail::Take(counters.runs);
    t.run_writes = Detail::Take(counters.run_writes);
    for (std::size_t bucket = 0; bucket < RunBuckets; ++bucket) {
        t.runs_by_length[bucket] = Detail::Take(counters.runs_by_length[bucket]);
        t.writes_by_length[bucket] = Detail::Take(counters.writes_by_length[bucket]);
    }
    t.longest_run = Detail::Take(counters.longest_run);
    return t;
}

[[nodiscard]] inline std::string FormatMacroWrites(const MacroTotals& t, double seconds) {
    std::uint64_t macro_writes = 0;
    for (const std::uint64_t value : t.writes) {
        macro_writes += value;
    }
    const auto rate = [&](std::uint64_t value) { return Fixed(Detail::PerSecond(value, seconds), 0) + "/s"; };
    const auto outcome = [&](WriteOutcome o) { return rate(t.writes[static_cast<std::size_t>(o)]); };
    static constexpr std::array<const char*, RunBuckets> names{"1", "2-3", "4-7", "8-15", "16-31", "32+"};
    std::string by_length;
    for (std::size_t bucket = 0; bucket < RunBuckets; ++bucket) {
        by_length += std::string{bucket != 0 ? ", " : ""} + names[bucket] + ": " + rate(t.runs_by_length[bucket]) +
                     " (" + Fixed(Detail::Percent(t.writes_by_length[bucket], t.run_writes), 1) + "% of the writes)";
    }
    std::string line = "Front macro writes, 3D engine (V10.3 item 5): macros ";
    line += rate(t.invocations) + ", " + Fixed(Detail::Ratio(macro_writes, t.invocations), 1) + " writes each; ";
    line += "not executable sent " + outcome(WriteOutcome::NotExecutableSent) + ", not executable left out as repeats ";
    line += outcome(WriteOutcome::NotExecutableRepeat) + ", executable sent " + outcome(WriteOutcome::ExecutableSent);
    line += ", executable left out by the instance loop " + outcome(WriteOutcome::ExecutableLeftOut);
    line += ", past the registers " + outcome(WriteOutcome::OutsideRegisters);
    line += "; runs of not-executable writes sent " + rate(t.runs) + ", ";
    line += Fixed(Detail::Ratio(t.run_writes, t.runs), 2) + " writes each, longest " + std::to_string(t.longest_run);
    line += "; by length " + by_length + "; command stream writes left out as repeats " + rate(t.direct_repeats);
    return line;
}

// ---------------------------------------------------------------------------------------------------------------------
// Items 5 and 6, back side: the ring's entries by engine, and the time of the 3D engine's methods without what they
// trigger.

enum class EngineClass : std::size_t { Maxwell3D, Compute, Dma, TwoD, Other, Unknown, Count };
inline constexpr std::size_t EngineClassCount = static_cast<std::size_t>(EngineClass::Count);

/// Engine pointers by class, from the subchannel binds the front sees (Tegra::DmaPusher::BindSubchannel).
template <std::size_t Slots>
class EngineRegistry {
public:
    void Note(const void* engine, EngineClass engine_class) {
        const auto address = reinterpret_cast<std::uintptr_t>(engine);
        for (std::size_t slot = 0; slot < Slots; ++slot) {
            std::uintptr_t seen = engines[slot].load(std::memory_order_relaxed);
            if (seen == 0 && engines[slot].compare_exchange_strong(seen, address, std::memory_order_relaxed)) {
                seen = address;
            }
            if (seen == address) {
                classes[slot].store(static_cast<std::uint8_t>(engine_class), std::memory_order_relaxed);
                return;
            }
        }
        full.store(true, std::memory_order_relaxed);
    }
    [[nodiscard]] EngineClass Find(const void* engine) const {
        const auto address = reinterpret_cast<std::uintptr_t>(engine);
        for (std::size_t slot = 0; slot < Slots; ++slot) {
            const std::uintptr_t seen = engines[slot].load(std::memory_order_relaxed);
            if (seen == 0) {
                break;
            }
            if (seen == address) {
                const auto value = classes[slot].load(std::memory_order_relaxed);
                return value < EngineClassCount ? static_cast<EngineClass>(value) : EngineClass::Unknown;
            }
        }
        return EngineClass::Unknown;
    }
    [[nodiscard]] bool Full() const {
        return full.load(std::memory_order_relaxed);
    }
    /// A new session (no producer runs): the last game's engines are forgotten.
    void Reset() {
        for (std::size_t slot = 0; slot < Slots; ++slot) {
            engines[slot].store(0, std::memory_order_relaxed);
            classes[slot].store(0, std::memory_order_relaxed);
        }
        full.store(false, std::memory_order_relaxed);
    }

private:
    std::array<std::atomic<std::uintptr_t>, Slots> engines{};
    std::array<std::atomic<std::uint8_t>, Slots> classes{};
    std::atomic<bool> full{};
};

/// The ring's method entries by engine class ([0] method, [1] macro write, [2] multi-word), and their wall time.
struct RingByEngine {
    std::array<std::array<std::uint64_t, 3>, EngineClassCount> entries{};
    std::array<std::uint64_t, EngineClassCount> ticks{};

    void Note(EngineClass engine_class, std::size_t kind, std::uint64_t entry_ticks) {
        const auto row = static_cast<std::size_t>(engine_class);
        ++entries[row][kind];
        ticks[row] += entry_ticks;
    }
};

/// The 3D engine's single-word entries (method and macro write) by method: count, and the time each took minus what
/// it triggered (prepared draws, clears, compute, DMA, inline uploads, the method sink it consumed).
class MethodCosts {
public:
    static constexpr std::size_t Methods = 0x1000; ///< Above Maxwell3D's register count (0xE00)
    static constexpr std::size_t TopCount = 8;

    struct Entry {
        std::uint32_t method;
        std::uint64_t count;
        std::uint64_t net_ticks;
        std::uint64_t triggered;
    };
    using Top = std::array<Entry, TopCount>;

    /// `ticks`: the entry's wall time; `triggered`: the work it set off in the same time.
    void Note(std::uint32_t method, std::uint64_t ticks, std::uint64_t triggered) {
        const std::uint64_t net = ticks > triggered ? ticks - triggered : 0;
        ++entries;
        net_ticks += net;
        if (triggered != 0) {
            ++entries_triggering;
        }
        if (method >= Methods) {
            ++outside;
            return;
        }
        auto& row = rows[method];
        ++row.count;
        row.net_ticks += net;
        if (triggered != 0) {
            ++row.triggered;
        }
    }
    /// An entry whose triggered work could not be told (a report in between reset the totals).
    void NoteUnmeasured() {
        ++unmeasured;
    }

    /// The methods with the most time without what they trigger, most first, ties by the lower method.
    [[nodiscard]] Top Dearest() const {
        Top top{};
        for (std::uint32_t method = 0; method < Methods; ++method) {
            const Row& row = rows[method];
            if (row.count == 0 || row.net_ticks <= top.back().net_ticks) {
                continue;
            }
            auto slot = top.end() - 1;
            *slot = {method, row.count, row.net_ticks, row.triggered};
            while (slot != top.begin() && (slot - 1)->net_ticks < slot->net_ticks) {
                std::iter_swap(slot - 1, slot);
                --slot;
            }
        }
        return top;
    }
    [[nodiscard]] std::uint64_t Entries() const {
        return entries;
    }
    [[nodiscard]] std::uint64_t NetTicks() const {
        return net_ticks;
    }
    [[nodiscard]] std::uint64_t EntriesTriggering() const {
        return entries_triggering;
    }
    [[nodiscard]] std::uint64_t Outside() const {
        return outside;
    }
    [[nodiscard]] std::uint64_t Unmeasured() const {
        return unmeasured;
    }
    void Reset() {
        rows.fill(Row{});
        entries = net_ticks = entries_triggering = outside = unmeasured = 0;
    }

private:
    struct Row {
        std::uint64_t count{};
        std::uint64_t net_ticks{};
        std::uint64_t triggered{};
    };
    std::array<Row, Methods> rows{};
    std::uint64_t entries{}, net_ticks{}, entries_triggering{}, outside{}, unmeasured{};
};

[[nodiscard]] inline std::string FormatRing(const RingByEngine& ring, const MethodCosts& costs, double ticks_per_us,
                                            double wall_ticks, double seconds) {
    static constexpr std::array<const char*, EngineClassCount> names{"3D", "compute", "DMA", "2D", "other engines",
                                                                     "engine not known"};
    const auto rate = [&](std::uint64_t value) { return Fixed(Detail::PerSecond(value, seconds), 0) + "/s"; };
    const auto ns = [&](std::uint64_t ticks, std::uint64_t count) {
        return Fixed(ticks_per_us > 0.0 && count != 0
                         ? static_cast<double>(ticks) * 1000.0 / ticks_per_us / static_cast<double>(count)
                         : 0.0,
                     0);
    };
    std::string line = "Back thread ring by engine (V10.3 items 5 and 6), method / macro write / multi-word entries and "
                       "% of wall time: ";
    for (std::size_t row = 0; row < EngineClassCount; ++row) {
        line += std::string{row != 0 ? "; " : ""} + names[row] + " " + rate(ring.entries[row][0]) + " / " +
                rate(ring.entries[row][1]) + " / " + rate(ring.entries[row][2]) + " " +
                Fixed(wall_ticks > 0.0 ? static_cast<double>(ring.ticks[row]) * 100.0 / wall_ticks : 0.0, 1) + "%";
    }
    line += ". 3D single-word entries without what they trigger (draws, clears, compute, DMA, inline uploads, the "
            "method sink): " +
            rate(costs.Entries()) + ", " + ns(costs.NetTicks(), costs.Entries()) + " ns each, " +
            Fixed(Detail::Percent(costs.EntriesTriggering(), costs.Entries()), 1) + "% triggered work, not measured " +
            std::to_string(costs.Unmeasured()) + "; most time, method: entries, ns each, % triggering: ";
    std::string top_text;
    for (const auto& entry : costs.Dearest()) {
        if (entry.count == 0) {
            break;
        }
        std::ostringstream method;
        method.imbue(std::locale::classic());
        method << "0x" << std::hex << entry.method;
        top_text += std::string{top_text.empty() ? "" : ", "} + method.str() + ": " + rate(entry.count) + ", " +
                    ns(entry.net_ticks, entry.count) + ", " + Fixed(Detail::Percent(entry.triggered, entry.count), 1) +
                    "%";
    }
    line += top_text.empty() ? std::string{"none"} : top_text;
    if (costs.Outside() != 0) {
        line += " (and " + std::to_string(costs.Outside()) + " past the table)";
    }
    return line;
}

} // namespace VideoCommon::DrawPathStats
