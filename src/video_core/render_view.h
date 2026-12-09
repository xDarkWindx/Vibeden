// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <limits>
#include <iterator>
#include <mutex>
#include <optional>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "common/scope_exit.h"
#include "video_core/e2_samples_budget.h"
#include "video_core/map_generation.h"
#include "video_core/mesh_draw.h"
#include "video_core/native_root_table.h"
#include "video_core/query_cache/sample_segments.h"
#include "video_core/render_thread.h"
#include "video_core/shader_build_stats.h"

// docs/draw-path-plan.md 29 (PD-2 E3, policy render_thread=verify): the render thread's own view of the 3D engine's
// registers and dirty flags, fed by per-draw deltas, and the pure rules the run-ahead step (E4) builds on. Own port of step 2
// ("VIEW") of xDarkWindx/xFritchx c36d853 (src/video_core/one_follower.h, PackSpans/ApplySpans/VerifyView/SeedView;
// one_follower_view.cpp), on our structure.
//
// The protocol, between E (the thread that runs the engine) and R (the render thread):
//  - E notes every register word the engine's write funnel writes (WrittenWords; Maxwell3D::ProcessDirtyRegisters and the
//    one direct writer, the constant buffer offset). At a packet, Pack turns the written words into (index, value) pairs and
//    into the dirty flags those writes raised (the engine's own dirty tables, so a write of an unchanged value raises its
//    flags as the engine does), then clears the set. More words than a packet holds: the packet asks for a seed.
//  - R applies the pairs to its view's words and ORs the raised flags it owns into its view's flags. A seed (the first
//    packet, a channel bind, an overflowing delta, a catch-up entry that consumed R's flags on E's engine) copies the engine
//    in full; it is only made while E is parked (a lent packet), so the copy reads a still engine.
//  - Flags have owners (FlagOwner): R's are the ones only the texture side, the render targets and the dynamic state read;
//    E's are the buffer side's and the pipeline lookup's. In E3 every draw is lent and the engine's own flags are the ones
//    consumed; the view is checked against the engine at every lent draw (Compare*: must be 0) and takes the engine's R
//    flags back after the draw (what the lent draw consumed). A word or an R flag that differs means a writer outside the
//    funnel or a consumer of an R flag on E: exactly what would make R's view wrong once draws are posted (E4).
//
// Also here, pure, for E4 (tested now, wired when draws post): the lend reason of a draw (Classify), the rule that ties a
// buffer's or staging region's life to the scheduler tick in which R recorded the packet that used it (PacketTicks), and the
// position a front drain may consider played (PostedEntries, PlayedPosition).
//
// Differences from the reference: written-word tracking at the engine's single write funnel instead of a hook per call site;
// the raised flags derived from the dirty tables on E (the reference forwards set flags and clears them on E, which is E4's
// move, modelled in the tests); the view is words only (no private Maxwell3D in E3: nothing on R reads it yet); deltas live in
// the lent hop on E's parked stack (posted packets will copy them into the ring, E4).
//
// Pure (standard library only), so that the tests run THE code (src/tests/video_core/render_view.cpp, frame-stats harness).
namespace VideoCommon::RenderView {

using Word = std::uint32_t;

/// A set of the engine's dirty flags (Maxwell3D::DirtyState::Flags has 256).
struct FlagMask {
    static constexpr std::size_t kFlags = 256;
    std::array<std::uint64_t, kFlags / 64> bits{};

    constexpr void Set(std::size_t index) {
        bits[index / 64] |= std::uint64_t{1} << (index % 64);
    }
    [[nodiscard]] constexpr bool Test(std::size_t index) const {
        return (bits[index / 64] >> (index % 64)) & 1;
    }
    [[nodiscard]] constexpr FlagMask operator&(const FlagMask& other) const {
        FlagMask out;
        for (std::size_t i = 0; i < bits.size(); ++i) {
            out.bits[i] = bits[i] & other.bits[i];
        }
        return out;
    }
    [[nodiscard]] constexpr FlagMask operator|(const FlagMask& other) const {
        FlagMask out;
        for (std::size_t i = 0; i < bits.size(); ++i) {
            out.bits[i] = bits[i] | other.bits[i];
        }
        return out;
    }
    [[nodiscard]] constexpr FlagMask operator^(const FlagMask& other) const {
        FlagMask out;
        for (std::size_t i = 0; i < bits.size(); ++i) {
            out.bits[i] = bits[i] ^ other.bits[i];
        }
        return out;
    }
    [[nodiscard]] constexpr FlagMask Without(const FlagMask& other) const {
        FlagMask out;
        for (std::size_t i = 0; i < bits.size(); ++i) {
            out.bits[i] = bits[i] & ~other.bits[i];
        }
        return out;
    }
    [[nodiscard]] constexpr bool None() const {
        for (const std::uint64_t word : bits) {
            if (word != 0) {
                return false;
            }
        }
        return true;
    }
    [[nodiscard]] constexpr std::size_t Count() const {
        std::size_t count = 0;
        for (const std::uint64_t word : bits) {
            count += static_cast<std::size_t>(std::popcount(word));
        }
        return count;
    }
    /// The lowest set flag, or kFlags when none.
    [[nodiscard]] constexpr std::size_t First() const {
        for (std::size_t i = 0; i < bits.size(); ++i) {
            if (bits[i] != 0) {
                return i * 64 + static_cast<std::size_t>(std::countr_zero(bits[i]));
            }
        }
        return kFlags;
    }
    friend constexpr bool operator==(const FlagMask&, const FlagMask&) = default;

    /// From any container with `test(index)` (std::bitset).
    template <class Bits>
    [[nodiscard]] static FlagMask From(const Bits& source) {
        FlagMask out;
        for (std::size_t i = 0; i < kFlags; ++i) {
            if (source.test(i)) {
                out.Set(i);
            }
        }
        return out;
    }
};

/// Who consumes (clears) a flag once draws are posted (docs/draw-path-plan.md 29 contracts). E: the buffer side and the
/// pipeline lookup; R: the texture side, render targets and dynamic state; Both: read on both sides (each clears its own copy).
enum class FlagOwner : std::uint8_t { E, R, Both };

/// The flag ownership table, filled by the backend from its enums (the header knows no flag by name).
struct FlagOwnership {
    FlagMask r_only{}; ///< flags only R reads: forwarded, compared by the view checks
    FlagMask both{};   ///< flags both sides read: raised on both

    void Assign(std::size_t index, FlagOwner owner) {
        if (owner == FlagOwner::R) {
            r_only.Set(index);
        } else if (owner == FlagOwner::Both) {
            both.Set(index);
        }
    }
    /// The flags R's view carries.
    [[nodiscard]] FlagMask Forwarded() const {
        return r_only | both;
    }
};

/// The register words the engine's write funnel wrote since the last packet (E only).
template <std::size_t Words>
class WrittenWords {
public:
    static constexpr std::size_t kBitWords = (Words + 63) / 64;
    static constexpr bool kUseSummary = kBitWords <= 64;

    void Note(std::uint32_t index) {
        if (index >= Words) [[unlikely]] {
            ++out_of_range;
            return;
        }
        const std::size_t word_idx = index / 64;
        std::uint64_t& word = bits[word_idx];
        const std::uint64_t bit = std::uint64_t{1} << (index % 64);
        count += (word & bit) == 0 ? 1 : 0;
        word |= bit;
        if constexpr (kUseSummary) {
            summary_mask |= std::uint64_t{1} << word_idx;
        }
    }
    [[nodiscard]] std::size_t Count() const {
        return count;
    }
    [[nodiscard]] bool Test(std::uint32_t index) const {
        return index < Words && ((bits[index / 64] >> (index % 64)) & 1) != 0;
    }
    /// Visits the written indices in increasing order.
    template <class F>
    void ForEach(F&& visit) const {
        if constexpr (kUseSummary) {
            for (std::uint64_t s = summary_mask; s != 0; s &= s - 1) {
                const std::size_t i = static_cast<std::size_t>(std::countr_zero(s));
                for (std::uint64_t word = bits[i]; word != 0; word &= word - 1) {
                    visit(static_cast<std::uint32_t>(i * 64 + static_cast<std::size_t>(std::countr_zero(word))));
                }
            }
        } else {
            for (std::size_t i = 0; i < bits.size(); ++i) {
                for (std::uint64_t word = bits[i]; word != 0; word &= word - 1) {
                    visit(static_cast<std::uint32_t>(i * 64 + static_cast<std::size_t>(std::countr_zero(word))));
                }
            }
        }
    }
    /// Visits the written indices in increasing order and clears the set in a single pass.
    template <class F>
    void TakeEach(F&& visit) {
        if constexpr (kUseSummary) {
            for (std::uint64_t s = summary_mask; s != 0; s &= s - 1) {
                const std::size_t i = static_cast<std::size_t>(std::countr_zero(s));
                std::uint64_t word = bits[i];
                bits[i] = 0;
                const std::uint32_t base = static_cast<std::uint32_t>(i * 64);
                for (; word != 0; word &= word - 1) {
                    visit(base + static_cast<std::uint32_t>(std::countr_zero(word)));
                }
            }
            summary_mask = 0;
        } else {
            for (std::size_t i = 0; i < bits.size(); ++i) {
                std::uint64_t word = bits[i];
                if (word == 0) {
                    continue;
                }
                bits[i] = 0;
                for (; word != 0; word &= word - 1) {
                    visit(static_cast<std::uint32_t>(i * 64 + static_cast<std::size_t>(std::countr_zero(word))));
                }
            }
        }
        count = 0;
    }
    void Clear() {
        if constexpr (kUseSummary) {
            for (std::uint64_t s = summary_mask; s != 0; s &= s - 1) {
                bits[static_cast<std::size_t>(std::countr_zero(s))] = 0;
            }
            summary_mask = 0;
        } else {
            bits = {};
        }
        count = 0;
    }
    /// Notes of an index past the register file (an engine bug; counted by the caller's checks).
    std::uint64_t out_of_range{};

private:
    std::array<std::uint64_t, kBitWords> bits{};
    std::uint64_t summary_mask{};
    std::size_t count{};
};

struct WordPair {
    std::uint32_t index;
    Word value;
};

/// One packet's register delta, by value. `seed`: R must copy the engine in full (first packet, channel bind, overflow,
/// flags consumed on E) and may do it only while E is parked.
template <std::size_t MaxPairs>
struct Delta {
    std::array<WordPair, MaxPairs> pairs{};
    std::uint32_t count{};
    bool seed{};
    bool overflow{}; ///< more words than MaxPairs were written: a seed
    FlagMask raised{};
};

/// L2-compact register delta for the 256-slot posted ring: inline storage covers typical draws (<= InlinePairs)
/// with zero heap allocation, while larger deltas spill into `extra_pairs` without bloating every ring slot.
template <std::size_t InlinePairs, std::size_t MaxPairs>
struct CompactDelta {
    static constexpr std::size_t kInlinePairs = InlinePairs;
    static constexpr std::size_t kMaxPairs = MaxPairs;
    std::array<WordPair, InlinePairs> inline_pairs{};
    std::vector<WordPair> extra_pairs;
    std::uint32_t count{};
    bool seed{};
    bool overflow{};
    FlagMask raised{};

    void Push(WordPair pair) {
        if (count < InlinePairs) [[likely]] {
            inline_pairs[count++] = pair;
        } else {
            extra_pairs.push_back(pair);
            ++count;
        }
    }

    [[nodiscard]] const WordPair& At(std::uint32_t index) const noexcept {
        return index < InlinePairs ? inline_pairs[index] : extra_pairs[index - InlinePairs];
    }
};

/// E: the delta of the words written since the last packet, with the flags their writes raised through the engine's dirty
/// tables (`tables[t][index]` is a flag; 0 is the engine's null entry and raises nothing). Clears `written`. `seed`: the
/// caller asks for a seed (an overflow asks for one too).
template <bool ComputeRaised = true, std::size_t Words, std::size_t MaxPairs, std::size_t Tables, class Table>
void Pack(WrittenWords<Words>& written, const Word* words, const std::array<Table, Tables>& tables, bool seed,
          Delta<MaxPairs>& out) {
    // PD2-SYNC-DIRTY: no written word and no seed asked: nothing to scan or clear (`written` has no bit set).
    if (!seed && written.Count() == 0) {
        out.count = 0;
        out.overflow = false;
        out.seed = false;
        if constexpr (ComputeRaised) {
            out.raised = {};
        }
        return;
    }
    out.count = 0;
    out.overflow = written.Count() > MaxPairs;
    if constexpr (ComputeRaised) {
        out.raised = {};
        written.TakeEach([&](std::uint32_t index) {
            if (!out.overflow) {
                out.pairs[out.count++] = WordPair{index, words[index]};
            }
            for (const Table& table : tables) {
                if (const std::size_t flag = table[index]; flag != 0) {
                    out.raised.Set(flag);
                }
            }
        });
    } else if (out.overflow) {
        written.Clear();
    } else {
        WordPair* dst = out.pairs.data();
        written.TakeEach([&](std::uint32_t index) {
            *dst++ = WordPair{index, words[index]};
        });
        out.count = static_cast<std::uint32_t>(dst - out.pairs.data());
    }
    out.seed = seed || out.overflow;
}

template <bool ComputeRaised = true, std::size_t Words, std::size_t InlinePairs, std::size_t MaxPairs,
          std::size_t Tables, class Table>
void Pack(WrittenWords<Words>& written, const Word* words, const std::array<Table, Tables>& tables, bool seed,
          CompactDelta<InlinePairs, MaxPairs>& out) {
    if (!seed && written.Count() == 0) {
        out.count = 0;
        if (!out.extra_pairs.empty()) [[unlikely]] {
            out.extra_pairs.clear();
        }
        out.overflow = false;
        out.seed = false;
        if constexpr (ComputeRaised) {
            out.raised = {};
        }
        return;
    }
    out.count = 0;
    if (!out.extra_pairs.empty()) [[unlikely]] {
        out.extra_pairs.clear();
    }
    out.overflow = written.Count() > MaxPairs;
    if constexpr (ComputeRaised) {
        out.raised = {};
        written.TakeEach([&](std::uint32_t index) {
            if (!out.overflow) {
                out.Push(WordPair{index, words[index]});
            }
            for (const Table& table : tables) {
                if (const std::size_t flag = table[index]; flag != 0) {
                    out.raised.Set(flag);
                }
            }
        });
    } else if (out.overflow) {
        written.Clear();
    } else if (written.Count() <= InlinePairs) [[likely]] {
        WordPair* dst = out.inline_pairs.data();
        written.TakeEach([&](std::uint32_t index) {
            *dst++ = WordPair{index, words[index]};
        });
        out.count = static_cast<std::uint32_t>(dst - out.inline_pairs.data());
    } else {
        written.TakeEach([&](std::uint32_t index) {
            out.Push(WordPair{index, words[index]});
        });
    }
    out.seed = seed || out.overflow;
}

/// E4's flag move (the reference's rule 1, one_follower.h PacketRenderState), run by E at a posted packet: the forwarded
/// flags set on E's engine (by its write funnel, an invalidation, a channel bind) go to R with the packet as its `raised`,
/// and the R-only ones are cleared on E (R is their only reader); the shared ones stay set for E's own reader. In E4 the
/// move replaces Pack's table-derived raises (E3's prediction of the engine under lent draws): those would replay a raise a
/// catch-up entry consumed after the write.
[[nodiscard]] inline FlagMask MoveForwarded(FlagMask& engine_flags, const FlagOwnership& owners) {
    const FlagMask moved = engine_flags & owners.Forwarded();
    engine_flags = engine_flags.Without(owners.r_only);
    return moved;
}

/// E, at each packet (PD2-E3-B1): the delta, with the words of a producer that writes registers outside the funnel and is
/// still running re-noted first (an HLE program draws several times and assigns its fields directly between the draws: a
/// note made only when it starts would be consumed by its first draw). `note_open_writer(written)` notes that producer's
/// field set; it is called only while `open_writer` holds.
template <bool ComputeRaised = true, std::size_t Words, class DeltaType, std::size_t Tables, class Table,
          class NoteFields>
void PackAtDraw(WrittenWords<Words>& written, const Word* words, const std::array<Table, Tables>& tables, bool seed,
                bool open_writer, NoteFields&& note_open_writer, DeltaType& out) {
    if (open_writer) {
        note_open_writer(written);
    }
    Pack<ComputeRaised>(written, words, tables, seed, out);
}

/// docs/critical-path-study.md 10.145 HD1: what the render thread's view engine takes from the bound engine at a packet, by
/// value (moved out of vk_rasterizer.cpp unchanged; templated on the engine only because the header cannot include
/// maxwell_3d.h, which includes this one). `Engine` is Tegra::Engines::Maxwell3D; the tests use a small stand-in with the same
/// nested types and members. The written register words, the flags moved to the render thread, the constant buffer bindings,
/// the draw state and the condition and HLE hint state. Applied by R at the packet, or by E itself while R is caught up.
template <class Engine>
struct ViewUpdate {
    using Regs = typename Engine::Regs;
    using StageInfo = typename Engine::State::ShaderStageInfo;
    using ConstBuffer = typename decltype(StageInfo::const_buffers)::value_type;
    static constexpr std::size_t kPairs = 512;
    static constexpr std::size_t kInlinePairs = 32;
    static constexpr std::size_t kInlineCbufs = 8;
    struct SeedPayload {
        std::array<Word, Regs::NUM_REGS> words{};
        std::array<StageInfo, Regs::MaxShaderStage> stages{};
    };
    CompactDelta<kInlinePairs, kPairs> delta;
    typename Engine::DirtyState::Flags moved;
    /// XP-3 C2-2 (docs/draw-path-plan.md 32.136, 32.140): `stages` is carried whole only for a seed (the first packet to
    /// a view engine); otherwise only the constant buffer bindings that differ from the last packet to the same view.
    struct CbufChange {
        std::uint8_t stage;
        std::uint8_t index;
        ConstBuffer info;
    };
    static constexpr std::size_t kCbufBindings = Regs::MaxShaderStage * Regs::MaxConstBuffers;
    bool stages_full{true};
    bool execute_on{true};
    bool host_conditional{};
    std::uint32_t cbuf_change_count{};
    std::array<CbufChange, kInlineCbufs> cbuf_inline{};
    std::vector<CbufChange> cbuf_extra;
    struct RootTableChange {
        std::uint8_t bank{};
        std::uint64_t generation{};
        Tegra::NativeRootTables::Table words{};
    };
    std::vector<RootTableChange> root_table_changes;
    /// The plain part of the draw state only (docs/critical-path-study.md 10.145 HD2): the inline index bytes stay on E, a draw
    /// that has them is lent (LendReason::InlineIndex), so a packet never needs them and never copies the vector.
    typename Engine::DrawManager::FlatState draw_state;
    typename Engine::EngineHint engine_state{};
    /// Lazily allocated only on slots that carry a full register/stage seed (~0.05% of packets), keeping
    /// each slot compact enough for the entire 256-slot posted ring to stay inside L2 cache.
    std::unique_ptr<SeedPayload> seed_payload;

    SeedPayload& EnsureSeedPayload() {
        if (!seed_payload) [[unlikely]] {
            seed_payload = std::make_unique<SeedPayload>();
        }
        return *seed_payload;
    }

    void PushCbufChange(const CbufChange& change) {
        if (cbuf_change_count < kInlineCbufs) [[likely]] {
            cbuf_inline[cbuf_change_count++] = change;
        } else {
            cbuf_extra.push_back(change);
            ++cbuf_change_count;
        }
    }

    [[nodiscard]] const CbufChange& CbufAt(std::uint32_t index) const noexcept {
        return index < kInlineCbufs ? cbuf_inline[index] : cbuf_extra[index - kInlineCbufs];
    }
};

template <class Engine>
void ApplyViewUpdate(const ViewUpdate<Engine>& update, Engine& view) {
    if (update.delta.seed) [[unlikely]] {
        view.regs.reg_array = update.seed_payload->words;
    } else {
        const std::uint32_t inline_n =
            (std::min)(update.delta.count, static_cast<std::uint32_t>(ViewUpdate<Engine>::kInlinePairs));
        for (std::uint32_t i = 0; i < inline_n; ++i) {
            view.regs.reg_array[update.delta.inline_pairs[i].index] = update.delta.inline_pairs[i].value;
        }
        if (update.delta.count > ViewUpdate<Engine>::kInlinePairs) [[unlikely]] {
            for (const WordPair& pair : update.delta.extra_pairs) {
                view.regs.reg_array[pair.index] = pair.value;
            }
        }
    }
    view.dirty.flags |= update.moved;
    if (update.stages_full) [[unlikely]] {
        view.state.shader_stages = update.seed_payload->stages;
    } else {
        const std::uint32_t inline_c =
            (std::min)(update.cbuf_change_count, static_cast<std::uint32_t>(ViewUpdate<Engine>::kInlineCbufs));
        for (std::uint32_t i = 0; i < inline_c; ++i) {
            const auto& change = update.cbuf_inline[i];
            view.state.shader_stages[change.stage].const_buffers[change.index] = change.info;
        }
        if (update.cbuf_change_count > ViewUpdate<Engine>::kInlineCbufs) [[unlikely]] {
            for (const auto& change : update.cbuf_extra) {
                view.state.shader_stages[change.stage].const_buffers[change.index] = change.info;
            }
        }
    }
    if constexpr (requires { view.native_root_tables; }) {
        for (const auto& change : update.root_table_changes) {
            view.native_root_tables.SetBank(change.bank, change.words, change.generation);
        }
    }
    // A slice: the view engine never executes a method, its own inline index vector stays as it is (empty).
    static_cast<typename Engine::DrawManager::FlatState&>(view.draw_manager.draw_state) = update.draw_state;
    view.engine_state = update.engine_state;
    view.SetConditionState(update.execute_on, update.host_conditional);
}

/// docs/critical-path-study.md 10.145 HD1, E's half of the update (RenderViewState::Fill and FillStages, moved out of
/// vk_rasterizer.cpp unchanged): the bookkeeping of what E has sent to the view engine. `Stats` is the one thing taken from
/// outside, so the header stays free of the statistics header: `Stats::StagesWhole()` at a whole-stages update (render_thread=on
/// only) and `Stats::StagesDelta(count)` at a delta one, each deciding for itself whether its counter is probed.
template <class Engine, class Stats>
struct ViewFeed {
    using Update = ViewUpdate<Engine>;
    using Regs = typename Engine::Regs;
    using Flags = typename Engine::DirtyState::Flags;
    using Written = WrittenWords<Regs::NUM_REGS>;

    ViewFeed(Written& tracker, bool render_thread_on) : written(tracker), render_thread_on_policy(render_thread_on) {}

    Written& written;
    bool need_seed{true};
    /// The view engine of the bound channel (made at its first bind).
    Engine* engine{};
    /// The ownership as the engine's own bitset type (the move at every packet, E4c).
    Flags r_only_bits;
    Flags forwarded_bits;
    /// The shared ones (FlagOwner::Both): cleared on E after a posted draw's packet (TryPostDraw).
    Flags both_bits;

    /// XP-3 C2-2: the bindings as the view engine `engine` has them after every update filled so far (each filled update is
    /// applied once, in order: by R at its packet or by E at a sync). Compared with the bound engine, whoever wrote it (the
    /// bind funnel, a channel change, an HLE macro), so a binding changed outside the funnel still goes.
    std::array<typename Update::StageInfo, Regs::MaxShaderStage> sent_stages{};
    const Engine* sent_engine{};
    const Engine* sent_bound{};
    std::array<std::uint64_t, Tegra::NativeRootTables::Count> sent_root_generations{};
    const Engine* sent_root_engine{};
    const Engine* sent_root_bound{};
    void FillStages(Update& update, Engine& bound) {
        const auto& stages = bound.state.shader_stages;
        if (update.delta.seed || sent_engine != engine || sent_bound != &bound || !render_thread_on_policy) [[unlikely]] {
            update.stages_full = true;
            update.EnsureSeedPayload().stages = stages;
            sent_stages = stages;
            sent_engine = engine;
            sent_bound = &bound;
            if constexpr (requires {
                              bound.state.dirty_cbuf_stages;
                              bound.state.dirty_cbuf_masks;
                          }) {
                bound.state.dirty_cbuf_stages = 0;
                bound.state.dirty_cbuf_masks = {};
            }
            if (render_thread_on_policy) {
                Stats::StagesWhole(); // the medium XP-3 line (3.38)
            }
            return;
        }
        update.stages_full = false;
        update.cbuf_change_count = 0;
        if (!update.cbuf_extra.empty()) [[unlikely]] {
            update.cbuf_extra.clear();
        }
        if constexpr (requires {
                          bound.state.dirty_cbuf_stages;
                          bound.state.dirty_cbuf_masks;
                      }) {
            std::uint8_t dirty_stages = bound.state.dirty_cbuf_stages;
            if (dirty_stages != 0) {
                bound.state.dirty_cbuf_stages = 0;
                for (; dirty_stages != 0; dirty_stages &= static_cast<std::uint8_t>(dirty_stages - 1)) {
                    const std::uint8_t stage = static_cast<std::uint8_t>(std::countr_zero(dirty_stages));
                    std::uint32_t mask = bound.state.dirty_cbuf_masks[stage];
                    bound.state.dirty_cbuf_masks[stage] = 0;
                    for (; mask != 0; mask &= mask - 1) {
                        const std::uint8_t index = static_cast<std::uint8_t>(std::countr_zero(mask));
                        const auto& now = stages[stage].const_buffers[index];
                        auto& sent = sent_stages[stage].const_buffers[index];
                        if (now.address != sent.address || now.size != sent.size || now.enabled != sent.enabled) {
                            update.PushCbufChange({stage, index, now});
                            sent = now;
                        }
                    }
                }
            }
        } else {
            for (std::uint8_t stage = 0; stage < Regs::MaxShaderStage; ++stage) {
                for (std::uint8_t index = 0; index < Regs::MaxConstBuffers; ++index) {
                    const auto& now = stages[stage].const_buffers[index];
                    auto& sent = sent_stages[stage].const_buffers[index];
                    if (now.address != sent.address || now.size != sent.size || now.enabled != sent.enabled) {
                        update.PushCbufChange({stage, index, now});
                        sent = now;
                    }
                }
            }
        }
        Stats::StagesDelta(update.cbuf_change_count);
    }
    /// XP-3 C2-2 is part of render_thread=on, the only mode that posts packets.
    bool render_thread_on_policy;

    /// E4c, E: the update of the view engine since the last packet (MoveForwarded on the engine's bitset: the R-only flags
    /// leave the bound engine, the shared ones stay for E's own reader).
    void Fill(Update& update, Engine& bound) {
        // update.delta.raised is never read on this path (update.moved carries the flags): no table lookups.
        PackAtDraw<false>(
            written, bound.regs.reg_array.data(), bound.dirty.tables, need_seed, bound.hle_writing,
            [&bound](auto&) { bound.NoteHleMacroFields(); }, update.delta);
        need_seed = false;
        if (update.delta.seed) [[unlikely]] {
            update.EnsureSeedPayload().words = bound.regs.reg_array;
        }
        update.moved = bound.dirty.flags & forwarded_bits;
        bound.dirty.flags &= ~r_only_bits;
        FillStages(update, bound);
        if (!update.root_table_changes.empty()) [[unlikely]] {
            update.root_table_changes.clear();
        }
        if constexpr (requires { bound.native_root_tables; }) {
            const bool force_root =
                update.delta.seed || sent_root_engine != engine || sent_root_bound != &bound;
            sent_root_engine = engine;
            sent_root_bound = &bound;
            for (std::uint32_t slot = 0; slot < Tegra::NativeRootTables::Count; ++slot) {
                const std::uint32_t bank = Tegra::NativeRootTables::FirstBank + slot;
                const std::uint64_t gen = bound.native_root_tables.Generation(bank);
                if (force_root || gen != sent_root_generations[slot]) {
                    if (gen != 0 || sent_root_generations[slot] != 0) {
                        update.root_table_changes.push_back(
                            {static_cast<std::uint8_t>(bank), gen, bound.native_root_tables.Data(bank)});
                    }
                    sent_root_generations[slot] = gen;
                }
            }
        }
        // Slices the bound state to its plain part: the inline index vector is not copied (HD2).
        update.draw_state = bound.draw_manager.draw_state;
        update.engine_state = bound.engine_state;
        update.execute_on = bound.ShouldExecute();
        update.host_conditional = bound.HostConditionalRendering();
    }
};

/// PD2-SYNC-DIRTY (docs/draw-path-plan.md 32.65 2.2): whether a catch-up entry must copy the engine into the view
/// (SyncViewEngine). It may be skipped only when every input says nothing moved since the last sync: R was already caught
/// up, the last sync ran at a catch-up entry of this same bound engine and epoch (`same_epoch`: no register write outside
/// `written`'s funnel since), no seed is asked, no HLE producer is writing, no word was written and no forwarded flag
/// is set on the engine.
[[nodiscard]] constexpr bool ShouldSyncView(bool r_was_caught_up, bool synced_at_catchup, bool same_bound,
                                            bool same_epoch, bool need_seed, bool hle_writing,
                                            std::size_t written_count, bool any_forwarded_flag) noexcept {
    return !(r_was_caught_up && synced_at_catchup && same_bound && same_epoch && !need_seed && !hle_writing &&
             written_count == 0 && !any_forwarded_flag);
}

/// Where a view and the engine first differ.
struct WordDiff {
    std::uint32_t count{};
    std::uint32_t first{};
    Word view{};
    Word engine{};
};

/// R's view of the engine's registers and of the flags it owns.
template <std::size_t Words>
class View {
public:
    /// R, E parked: copies the engine's words and its forwarded flags.
    void Seed(const Word* engine_words, const FlagMask& engine_flags, const FlagOwnership& owners) {
        for (std::size_t i = 0; i < Words; ++i) {
            words[i] = engine_words[i];
        }
        flags = engine_flags & owners.Forwarded();
        seeded = true;
        ++seeds;
    }
    /// R, E parked (E4's seed at a channel bind): the words only; the flags keep coming by the move.
    void SeedWords(const Word* engine_words) {
        for (std::size_t i = 0; i < Words; ++i) {
            words[i] = engine_words[i];
        }
        seeded = true;
        ++seeds;
    }
    /// R: applies a delta (a seed is the caller's: Seed first, then Apply is a no-op on the words it already has).
    template <std::size_t MaxPairs>
    void Apply(const Delta<MaxPairs>& delta, const FlagOwnership& owners) {
        for (std::uint32_t i = 0; i < delta.count; ++i) {
            words[delta.pairs[i].index] = delta.pairs[i].value;
        }
        flags = flags | (delta.raised & owners.Forwarded());
        ++packets;
    }
    /// R, E parked: every word against the engine's.
    [[nodiscard]] WordDiff CompareWords(const Word* engine_words) const {
        WordDiff diff;
        for (std::size_t i = 0; i < Words; ++i) {
            if (words[i] != engine_words[i]) {
                if (diff.count++ == 0) {
                    diff = WordDiff{1, static_cast<std::uint32_t>(i), words[i], engine_words[i]};
                }
            }
        }
        return diff;
    }
    /// R, E parked: the R-only flags that differ from the engine's.
    [[nodiscard]] FlagMask CompareFlags(const FlagMask& engine_flags, const FlagOwnership& owners) const {
        return (flags ^ engine_flags) & owners.r_only;
    }
    /// R, after a lent draw (E parked): the view takes what the lent code left in the engine's forwarded flags.
    void TakeFlags(const FlagMask& engine_flags, const FlagOwnership& owners) {
        flags = engine_flags & owners.Forwarded();
    }
    /// The view needs a seed before its next use (channel bind, catch-up entry, tracking restarted).
    void Unseed() {
        seeded = false;
    }
    [[nodiscard]] bool Seeded() const {
        return seeded;
    }
    [[nodiscard]] Word Read(std::uint32_t index) const {
        return words[index];
    }
    [[nodiscard]] const FlagMask& Flags() const {
        return flags;
    }
    /// R's own consumption of one of its flags (E4: the texture side and dynamic state on the view).
    [[nodiscard]] bool Exchange(std::size_t index) {
        const bool was = flags.Test(index);
        flags.bits[index / 64] &= ~(std::uint64_t{1} << (index % 64));
        return was;
    }

    std::uint64_t packets{};
    std::uint64_t seeds{};

private:
    std::array<Word, Words> words{};
    FlagMask flags{};
    bool seeded{};
};

// ---------------------------------------------------------------------------------------------------------------------
// E4's pure rules.

/// Why a draw is lent (E parks) instead of posted, the first that applies in this order. Adapted from the reference's
/// LentReason and UnlendKind (one_follower.h; vk_one_follower_draw.cpp LendReasonOf).
enum class LendReason : std::uint8_t {
    Posted = 0,       ///< none: the draw may be posted
    ModeLent,         ///< the policy does not post (render_thread=lent or verify)
    NotSeeded,        ///< R's view needs a seed (first packet, channel bind, catch-up, overflow)
    Verify,           ///< every Nth draw is lent and compared (render_thread=verify)
    DrawTexture,      ///< DrawTexture: the texture cache resolves its source on E's engine
    Indirect,         ///< DrawIndirect (counts and arguments in GPU memory, the buffer side reads them)
    InlineIndex,      ///< indices in a vector of E's draw manager
    PipelineNotReady, ///< no built pipeline (lookup misses, asynchronous builds, translation)
    Mesh,             ///< a task or mesh pipeline
    TexelBuffers,     ///< texture or image buffer descriptors (the buffer cache fills them while it binds)
    HandleTables,     ///< a handle path E does not capture (an array past 32-bit offsets or over the syncpoint shim, an
                      ///< invalid table root or mapping, a record with an invalid exclusion field)
    HandleTableGpuModified, ///< E4e: a buffer-backed table or record over bytes the GPU wrote (R must not download them)
    IndexConversion,  ///< quads or 8-bit indices without device support: E would run a compute pass (PD2-E4-B1)
    Condition,        ///< conditional rendering E's engine decides (not Always)
    TransformFeedback,///< transform feedback on (the buffer side's state)
    GuestRead,        ///< the texture side would read guest memory E may write ahead (see the E4 note in the plan)
    Diagnostic,       ///< a command list capture, a frame dump or a diagnostic skip reads E's state
    BufferSync,       ///< PD2-E4-B2: GPU fence behavior Accurate: the buffer side waits for buffer writes in E's half
    Count,
};

[[nodiscard]] constexpr const char* LendReasonName(LendReason reason) {
    switch (reason) {
    case LendReason::Posted:
        return "posted";
    case LendReason::ModeLent:
        return "mode";
    case LendReason::NotSeeded:
        return "not seeded";
    case LendReason::Verify:
        return "verify";
    case LendReason::DrawTexture:
        return "draw texture";
    case LendReason::Indirect:
        return "indirect";
    case LendReason::InlineIndex:
        return "inline index";
    case LendReason::PipelineNotReady:
        return "pipeline not ready";
    case LendReason::Mesh:
        return "mesh";
    case LendReason::TexelBuffers:
        return "texel buffers";
    case LendReason::HandleTables:
        return "handle tables";
    case LendReason::HandleTableGpuModified:
        return "handle table GPU-modified";
    case LendReason::IndexConversion:
        return "index conversion";
    case LendReason::Condition:
        return "condition";
    case LendReason::TransformFeedback:
        return "transform feedback";
    case LendReason::GuestRead:
        return "guest read";
    case LendReason::Diagnostic:
        return "diagnostic";
    case LendReason::BufferSync:
        return "accurate buffer sync";
    case LendReason::Count:
        break;
    }
    return "?";
}

enum class DrawKind : std::uint8_t { Direct, Indirect, Texture };

/// What E knows of a draw when it decides (the pipeline facts are the lookup's, on E).
struct DrawFacts {
    bool posting{};       ///< the policy posts draws
    bool view_seeded{};
    bool verify_due{};    ///< this draw is the Nth (verify)
    DrawKind kind{DrawKind::Direct};
    bool inline_index{};
    bool pipeline_ready{};
    bool mesh{};
    bool texel_buffers{};
    bool handle_tables{};
    bool handle_table_gpu_modified{}; ///< E4e: a table or record E could capture but for bytes the GPU wrote
    bool index_conversion{};
    bool buffer_sync{};   ///< PD2-E4-B2: FindBuffer would wait for a buffer's writes (SynchronizeBufferWrites) in E's half
    bool condition{};
    bool transform_feedback{};
    bool guest_read{};
    bool diagnostic{};
};

/// The lend reason of a draw, ignoring the policy (the forecast E3 counts): what E4 would do with it.
[[nodiscard]] constexpr LendReason ClassifyKind(const DrawFacts& f) {
    if (f.diagnostic) {
        return LendReason::Diagnostic;
    }
    if (f.kind == DrawKind::Texture) {
        return LendReason::DrawTexture;
    }
    if (f.kind == DrawKind::Indirect) {
        return LendReason::Indirect;
    }
    if (f.inline_index) {
        return LendReason::InlineIndex;
    }
    if (!f.pipeline_ready) {
        return LendReason::PipelineNotReady;
    }
    if (f.texel_buffers) {
        return LendReason::TexelBuffers;
    }
    if (f.handle_tables) {
        return LendReason::HandleTables;
    }
    if (f.handle_table_gpu_modified) {
        return LendReason::HandleTableGpuModified;
    }
    if (f.index_conversion) {
        return LendReason::IndexConversion;
    }
    if (f.buffer_sync) {
        return LendReason::BufferSync;
    }
    if (f.condition) {
        return LendReason::Condition;
    }
    if (f.transform_feedback) {
        return LendReason::TransformFeedback;
    }
    if (f.guest_read) {
        return LendReason::GuestRead;
    }
    return LendReason::Posted;
}

/// The lend reason with the policy and the view's state: Posted only when everything allows it.
[[nodiscard]] constexpr LendReason Classify(const DrawFacts& f) {
    if (!f.posting) {
        return LendReason::ModeLent;
    }
    if (!f.view_seeded) {
        return LendReason::NotSeeded;
    }
    if (f.verify_due) {
        return LendReason::Verify;
    }
    return ClassifyKind(f);
}

/// RT-M1: vertex index conversion is meaningful only once the pipeline kind is known.
[[nodiscard]] constexpr LendReason ClassifyTwoStage(DrawFacts facts, bool raw_index_conversion,
                                                    bool pipeline_resolved) {
    facts.index_conversion = pipeline_resolved && !facts.mesh && raw_index_conversion;
    return Classify(facts);
}

[[nodiscard]] constexpr LendReason CheckPostedMesh(const MeshDraw::Limits& limits, bool has_task,
                                                   MeshDraw::Launch launch) {
    return MeshDraw::CheckDraw(limits, {.has_task = has_task, .groups = launch.groups}) ==
                   MeshDraw::DrawRefusal::None
               ? LendReason::Posted
               : LendReason::Mesh;
}

/// The life of what a posted packet references (a buffer, a staging region): stamped by E with the packet's number, it may
/// be reused or destroyed only once the scheduler tick in which R recorded that packet has completed on the GPU (the
/// reference's MEMSTAGE_TICKS). Today's rule computes the tick on E, which is right only while R is never behind.
/// R notes, in recording order, the tick each packet was recorded in; any thread asks with the completed tick.
/// Single-threaded here: the emulator guards it with the scheduler's tick publication (E4).
class PacketTicks {
public:
    /// R: packet `packet` (increasing) was recorded in tick `tick` (non-decreasing). Returns false on a broken order
    /// (counted by the caller: must be 0).
    [[nodiscard]] bool NoteRecorded(std::uint64_t packet, std::uint64_t tick) {
        if (packet <= last_packet || tick < last_tick) {
            ++order_errors;
            return false;
        }
        if (!spans.empty() && spans.back().tick == tick) {
            spans.back().last_packet = packet;
        } else {
            spans.push_back(Span{tick, packet});
        }
        last_packet = packet;
        last_tick = tick;
        return true;
    }
    /// The newest packet whose recording tick has completed (0: none). Drops the spans it passes.
    [[nodiscard]] std::uint64_t CompletedPacket(std::uint64_t completed_tick) {
        while (!spans.empty() && spans.front().tick <= completed_tick) {
            completed_packet = spans.front().last_packet;
            spans.pop_front();
        }
        return completed_packet;
    }
    /// Whether a resource stamped with `packet` is free: its packet was recorded and that tick completed. A packet R has not
    /// recorded yet is never free, whatever tick completed.
    [[nodiscard]] bool Free(std::uint64_t packet, std::uint64_t completed_tick) {
        return packet <= CompletedPacket(completed_tick);
    }
    std::uint64_t order_errors{};

private:
    struct Span {
        std::uint64_t tick;
        std::uint64_t last_packet;
    };
    std::deque<Span> spans;
    std::uint64_t last_packet{};
    std::uint64_t last_tick{};
    std::uint64_t completed_packet{};
};

/// The front's drains with posted draws (the reference's GpuSplit `played`): an entry of the split's ring is complete when
/// the back consumed it AND R played every packet the back posted while running it. E notes the entry position of each
/// posted packet (increasing); PlayedPosition answers with R's played packet number.
class PostedEntries {
public:
    /// E: packet `packet` was posted while running the entry at `position` (both increasing).
    void Note(std::uint64_t packet, std::uint64_t position) {
        marks.push_back(Mark{packet, position});
    }
    /// The position every entry before which is complete: min(E's consumed position, the entry of R's oldest unplayed
    /// packet). Drops the marks R played.
    [[nodiscard]] std::uint64_t PlayedPosition(std::uint64_t e_consumed, std::uint64_t r_played) {
        while (!marks.empty() && marks.front().packet <= r_played) {
            marks.pop_front();
        }
        return marks.empty() ? e_consumed : (marks.front().position < e_consumed ? marks.front().position : e_consumed);
    }
    [[nodiscard]] std::size_t Pending() const {
        return marks.size();
    }

private:
    struct Mark {
        std::uint64_t packet;
        std::uint64_t position;
    };
    std::deque<Mark> marks;
};

// ---------------------------------------------------------------------------------------------------------------------
// E4a: the texture handle words of a draw, read by E at its place in the stream and given to R by value (the reference's
// FillGraphicsHandleValues, xDarkWindx/xFritchx c36d853 vk_mem_stage.cpp; keyed by address here, so that R's descriptor walk
// finds each word whatever order it reads them in). E fills it with the words its plain descriptors name (constant buffer
// address, offset, index stride and the secondary bank); R's handle reads look them up. A read with no captured word is a
// miss: under verify counted (must be 0), under posting counted and read from memory (a read ahead of E, declared).

/// docs/draw-path-plan.md 31 (PD-2 E4e): which texture descriptor a block or a record belongs to, the stage and the
/// descriptor's index among that stage's texture descriptors (E and R walk them in the same order).
[[nodiscard]] constexpr std::uint32_t DescriptorKey(std::size_t stage, std::size_t index) {
    return static_cast<std::uint32_t>(stage << 16 | (index & 0xffff));
}

/// Monotonic ID generator for immutable zero-copy SharedBlockBytes snapshots (never 0).
inline std::atomic<std::uint64_t> next_shared_block_id{1};

[[nodiscard]] inline std::uint64_t NextSharedBlockId() noexcept {
    return next_shared_block_id.fetch_add(1, std::memory_order_relaxed);
}

/// E4e: immutable shared byte buffer for zero-copy clean handle-table snapshots (allocated without zero-init).
struct SharedBlockBytes {
    std::unique_ptr<std::uint8_t[]> data;
    std::size_t size{};
    std::uint64_t id{};
};

/// E4e: the bytes R's texture side would read in one block for a descriptor: a constant buffer array (the words, the
/// secondary bank's after the primary's) or a buffer-backed table (the records' span from the validated base).
/// Stored as an offset/size into HandleCapture's contiguous arena (PD2-E5-H1).
struct BlockCapture {
    std::uint32_t key{};
    std::uint64_t base{};             ///< a table: its validated base; an array: 0
    std::uint64_t past_bound_bytes{}; ///< an array: bytes past the bound buffer, read as zero (the statistic)
    std::uint32_t primary_inside_bytes{};
    std::uint32_t secondary_inside_bytes{};
    std::size_t offset{};
    std::size_t size{};
    std::shared_ptr<const SharedBlockBytes> shared_bytes;
    bool has_shared{false};
};

/// E4e: the one record of a one-element descriptor as E resolved it (SingleRecord with the index and its cbuf words).
/// Outcomes and word sources are the integers of buffer_texture_record.h's enums: this header stays pure.
struct RecordCapture {
    std::uint32_t key{};
    std::uint8_t outcome{};
    std::uint32_t tic{};
    std::uint32_t tsc{};
    bool unbound{};
    std::uint32_t unbound_bank{};
    std::uint8_t unbound_source{};
    bool has_index{};
    std::uint32_t index{};
    std::uint64_t base{};
    std::uint64_t size{};

    [[nodiscard]] bool SameResult(const RecordCapture& other) const {
        return outcome == other.outcome && tic == other.tic && tsc == other.tsc && unbound == other.unbound &&
               unbound_bank == other.unbound_bank && unbound_source == other.unbound_source &&
               has_index == other.has_index && index == other.index && base == other.base && size == other.size;
    }
};

/// XP-3 C2-3 (docs/draw-path-plan.md 32.136, 32.140; render_thread=on): the captured words stay in the order E read them
/// (the descriptor order) instead of being sorted by address on E; R reads them in the same order, so its lookup is the
/// next word of the stream, and only a read out of that order sorts a copy, on R, once per draw. Set at the rasterizer's
/// construction from the policy, before any capture; the counters are R's (relaxed).
inline bool capture_stream_order{false};
inline std::atomic<std::uint64_t> capture_stream_hits{}, capture_stream_sorts{};

class HandleCapture {
public:
    ~HandleCapture() {
        FlushStreamHits(true);
    }
    void Clear() {
        if (stream_hits != 0) {
            FlushStreamHits();
        }
        words.clear();
        // Retain block.shared_bytes pointers across draws so steady-state handle-table snapshots reuse the same
        // control block without atomic refcount traffic; unused tail slots are released in Seal().
        for (std::size_t i = 0; i < blocks_used; ++i) {
            blocks[i].has_shared = false;
        }
        blocks_used = 0;
        records_used = 0;
        arena_used = 0;
        sealed = true;
    }
    /// E: a block for descriptor `key`, its bytes empty. The slot's storage and arena are reused between draws (no
    /// allocation or zero-init per draw once the ring's slots have grown to the draws' sizes).
    BlockCapture& AddBlock(std::uint32_t key) {
        if (blocks_used == blocks.size()) {
            blocks.emplace_back();
        }
        BlockCapture& block = blocks[blocks_used++];
        block.key = key;
        block.base = 0;
        block.past_bound_bytes = 0;
        block.primary_inside_bytes = 0;
        block.secondary_inside_bytes = 0;
        block.offset = arena_used;
        block.size = 0;
        block.has_shared = false;
        sealed = false;
        return block;
    }
    void AttachSharedBlockBytes(BlockCapture& block, const std::shared_ptr<const SharedBlockBytes>& bytes) noexcept {
        block.size = bytes ? bytes->size : 0;
        if (block.shared_bytes.get() != bytes.get()) [[unlikely]] {
            block.shared_bytes = bytes;
        }
        block.has_shared = static_cast<bool>(bytes);
        if (blocks_used > retained_shared_blocks) {
            retained_shared_blocks = blocks_used;
        }
    }
    /// E: allocates `size` uninitialized bytes in the contiguous arena for `block`.
    /// Contract (H1-D1): the returned span is invalidated by the next call to AllocateBlockBytes (the arena may grow
    /// and reallocate); the caller must fill `block` before allocating the next one and never retain spans across calls.
    std::span<std::uint8_t> AllocateBlockBytes(BlockCapture& block, std::size_t size) {
        if (size == 0) {
            block.offset = arena_used;
            block.size = 0;
            return {};
        }
        if (size > (std::numeric_limits<std::size_t>::max)() - arena_used) {
            throw std::length_error("HandleCapture arena overflow");
        }
        const std::size_t needed = arena_used + size;
        if (needed > arena_capacity) {
            const std::size_t doubled = arena_capacity <= (std::numeric_limits<std::size_t>::max)() / 2
                                            ? arena_capacity * 2
                                            : (std::numeric_limits<std::size_t>::max)();
            const std::size_t new_cap = (std::max)(needed, doubled);
            auto next = std::make_unique_for_overwrite<std::uint8_t[]>(new_cap);
            if (arena_used > 0) {
                std::memcpy(next.get(), arena.get(), arena_used);
            }
            arena = std::move(next);
            arena_capacity = new_cap;
        }
        block.offset = arena_used;
        block.size = size;
        arena_used = needed;
        return {arena.get() + block.offset, block.size};
    }
    /// R: read-only view of `block`'s bytes in the arena; empty when `block.size == 0`.
    [[nodiscard]] std::span<const std::uint8_t> BlockBytes(const BlockCapture& block) const noexcept {
        if (block.has_shared) {
            return {block.shared_bytes->data.get(), block.shared_bytes->size};
        }
        if (block.size == 0) {
            return {};
        }
        return {arena.get() + block.offset, block.size};
    }
    /// R: monotonic ID of `block`'s immutable zero-copy snapshot, or 0 when copied into the arena.
    [[nodiscard]] std::uint64_t BlockSharedId(const BlockCapture& block) const noexcept {
        return block.has_shared ? block.shared_bytes->id : 0;
    }
    /// R: patch captured CPU bytes with a completed GPU readback before Configure reads the arena.
    void OverlayBlockBytes(std::size_t offset, std::span<const std::uint8_t> bytes) {
        std::memcpy(arena.get() + offset, bytes.data(), bytes.size());
    }

    [[nodiscard]] const std::uint8_t* ArenaData() const noexcept {
        return arena.get();
    }
    [[nodiscard]] std::size_t ArenaCapacity() const noexcept {
        return arena_capacity;
    }
    /// E: the record of descriptor `key`.
    RecordCapture& AddRecord(std::uint32_t key) {
        if (records_used == records.size()) {
            records.emplace_back();
        }
        RecordCapture& record = records[records_used++];
        record = RecordCapture{};
        record.key = key;
        sealed = false;
        return record;
    }
    /// R: the block of descriptor `key`; null when none (or not sealed).
    [[nodiscard]] const BlockCapture* FindBlock(std::uint32_t key) const {
        if (!sealed) {
            return nullptr;
        }
        for (std::size_t i = 0; i < blocks_used; ++i) {
            if (blocks[i].key == key) {
                return &blocks[i];
            }
        }
        return nullptr;
    }
    /// R: the record of descriptor `key`; null when none (or not sealed).
    [[nodiscard]] const RecordCapture* FindRecord(std::uint32_t key) const {
        if (!sealed) {
            return nullptr;
        }
        for (std::size_t i = 0; i < records_used; ++i) {
            if (records[i].key == key) {
                return &records[i];
            }
        }
        return nullptr;
    }
    [[nodiscard]] std::size_t Blocks() const {
        return blocks_used;
    }
    [[nodiscard]] std::size_t Records() const {
        return records_used;
    }
    /// E: one word at a guest address.
    void Add(std::uint64_t address, std::uint32_t value) {
        words.emplace_back(address, value);
        sealed = false;
    }
    /// E, after the last Add: sorts for the lookups (a duplicate address keeps its first value: the same word read twice).
    void Seal() {
        if (retained_shared_blocks > blocks_used) [[unlikely]] {
            for (std::size_t i = blocks_used; i < retained_shared_blocks; ++i) {
                blocks[i].shared_bytes.reset();
            }
            retained_shared_blocks = blocks_used;
        }
        if (capture_stream_order) {
            cursor = 0;
            sorted_ready = false;
            sealed = true;
            return;
        }
        std::stable_sort(words.begin(), words.end(),
                         [](const auto& a, const auto& b) { return a.first < b.first; });
        words.erase(std::unique(words.begin(), words.end(),
                                [](const auto& a, const auto& b) { return a.first == b.first; }),
                    words.end());
        sealed = true;
    }
    /// R: the captured word at `address`; false when none (or not sealed: counted as a miss by the caller).
    [[nodiscard]] bool Find(std::uint64_t address, std::uint32_t& value) const {
        if (!sealed) {
            return false;
        }
        const std::vector<std::pair<std::uint64_t, std::uint32_t>>* table = &words;
        if (capture_stream_order) {
            if (!sorted_ready) {
                if (cursor < words.size() && words[cursor].first == address) {
                    value = words[cursor++].second;
                    // Batched per-draw to avoid an atomic LOCK XADD on every handle word on R.
                    ++stream_hits;
                    return true;
                }
                // Out of the stream's order: the sorted copy Seal used to make, made here once for this draw.
                sorted = words;
                std::stable_sort(sorted.begin(), sorted.end(),
                                 [](const auto& a, const auto& b) { return a.first < b.first; });
                sorted.erase(std::unique(sorted.begin(), sorted.end(),
                                         [](const auto& a, const auto& b) { return a.first == b.first; }),
                             sorted.end());
                sorted_ready = true;
                capture_stream_sorts.fetch_add(1, std::memory_order_relaxed);
            }
            table = &sorted;
        }
        const auto it = std::lower_bound(table->begin(), table->end(), address,
                                          [](const auto& entry, std::uint64_t key) { return entry.first < key; });
        if (it == table->end() || it->first != address) {
            return false;
        }
        value = it->second;
        return true;
    }
    [[nodiscard]] std::size_t Size() const {
        return words.size();
    }

private:
    std::vector<std::pair<std::uint64_t, std::uint32_t>> words;
    /// C2-3, R only: the position of the next word of the stream, and the sorted copy made at the first read out of order.
    mutable std::size_t cursor{};
    mutable std::uint32_t stream_hits{};
    mutable bool sorted_ready{};
    void FlushStreamHits(bool force = false) const noexcept {
        thread_local std::uint64_t batched_hits = 0;
        if (stream_hits != 0) {
            batched_hits += stream_hits;
            stream_hits = 0;
        }
        if (batched_hits != 0 && (force || batched_hits >= 1024)) {
            capture_stream_hits.fetch_add(batched_hits, std::memory_order_relaxed);
            batched_hits = 0;
        }
    }
    mutable std::vector<std::pair<std::uint64_t, std::uint32_t>> sorted;
    std::vector<BlockCapture> blocks;
    std::vector<RecordCapture> records;
    std::unique_ptr<std::uint8_t[]> arena;
    std::size_t arena_capacity{};
    std::size_t arena_used{};
    std::size_t blocks_used{};
    std::size_t retained_shared_blocks{};
    std::size_t records_used{};
    bool sealed{true};
};

/// How R's handle reads use the capture: compare it with memory (verify, lent draws) or read from it (posted draws).
enum class CaptureUse : std::uint8_t { Compare, Read };

/// What one handle read found (CaptureLookup's result), for the counters.
enum class CaptureResult : std::uint8_t { Hit, Miss, Differs };

/// R's handle read: the word at `address` from the capture or from memory (`read_memory()`), per `use`. Pure: the caller
/// counts the result.
template <class ReadMemory>
[[nodiscard]] std::uint32_t CaptureLookup(const HandleCapture& capture, CaptureUse use, std::uint64_t address,
                                          ReadMemory&& read_memory, CaptureResult& result) {
    std::uint32_t captured{};
    if (!capture.Find(address, captured)) {
        result = CaptureResult::Miss;
        return read_memory();
    }
    if (use == CaptureUse::Read) {
        result = CaptureResult::Hit;
        return captured;
    }
    const std::uint32_t memory = read_memory();
    result = memory == captured ? CaptureResult::Hit : CaptureResult::Differs;
    return memory;
}

/// PD2-E4e-B1 (docs/draw-path-plan.md 31.3): E captures a table's or a record's bytes only through one translation. The
/// page table's generation is read before (`read_generation`); a change in progress lends. `check_clean` proves the
/// bytes clean through that translation (Posted), or answers HandleTables (unmapped, invalid) or HandleTableGpuModified;
/// only a clean range is read (`read`: Posted, or the reason it could not be captured; PD2-E4e-D1: a GPU-modified range
/// is never read). The generation is read again after an acquire fence: any change of the table since the first read
/// lends (a remap of a clean page A to a GPU-modified B between the proof and the copy would post B's stale bytes).
template <class ReadGeneration, class CheckClean, class Read>
[[nodiscard]] LendReason CaptureCleanRange(ReadGeneration&& read_generation, CheckClean&& check_clean, Read&& read) {
    const std::uint64_t before = read_generation();
    if (!MapGeneration::Stable(before)) {
        return LendReason::HandleTables;
    }
    if (const LendReason checked = check_clean(); checked != LendReason::Posted) {
        return checked;
    }
    const LendReason captured = read();
    // The copy's loads before the second read of the generation. GCC's ThreadSanitizer does not model
    // atomic_thread_fence (-Wtsan, an error under -Werror): a seq_cst read-modify-write stands in, as in quiet_pages.h.
#if defined(__SANITIZE_THREAD__)
    thread_local std::atomic<int> fence_stand_in{0};
    fence_stand_in.fetch_add(0, std::memory_order_seq_cst);
#else
    std::atomic_thread_fence(std::memory_order_acquire);
#endif
    if (read_generation() != before) {
        return LendReason::HandleTables;
    }
    return captured;
}

/// E4e: a block R read from memory (verify, lent draws) against the one E captured: a miss without a capture, a
/// difference when the base, the bytes past the bound buffer or any byte differs.
[[nodiscard]] inline CaptureResult CompareBlock(const HandleCapture& capture, const BlockCapture* captured,
                                                std::uint64_t base, std::uint64_t past_bound_bytes,
                                                std::span<const std::uint8_t> bytes) {
    if (captured == nullptr) {
        return CaptureResult::Miss;
    }
    const auto captured_bytes = capture.BlockBytes(*captured);
    const bool same = captured->base == base && captured->past_bound_bytes == past_bound_bytes &&
                      std::equal(bytes.begin(), bytes.end(), captured_bytes.begin(), captured_bytes.end());
    return same ? CaptureResult::Hit : CaptureResult::Differs;
}

/// E4e: a record R resolved (verify, lent draws) against the one E captured.
[[nodiscard]] inline CaptureResult CompareRecord(const RecordCapture* captured, const RecordCapture& resolved) {
    if (captured == nullptr) {
        return CaptureResult::Miss;
    }
    return captured->SameResult(resolved) ? CaptureResult::Hit : CaptureResult::Differs;
}

/// The capture the calling thread's handle reads consult (R, during a draw's texture side); null: none.
struct ActiveCapture {
    const HandleCapture* capture{};
    CaptureUse use{CaptureUse::Compare};
};
inline thread_local ActiveCapture active_capture{};

// ---------------------------------------------------------------------------------------------------------------------
// E5: where E catches R up (docs/draw-path-plan.md 32, step 4a).

/// The rasterizer entry that made E wait for R to play everything it posted. Counted only when R was behind (a real
/// wait), per entry kind, so the line says which entries still stop E's run-ahead.
enum class CatchUpSite : std::uint8_t {
    Clear,
    WaitForIdle,
    Query,           ///< counter reports and resets, conditional rendering
    SignalFence,     ///< fences, sync points, sync operations
    ReleaseFences,   ///< releasing pending fences, asking for their work
    DispatchCompute,
    BlitCopy,        ///< surface copies, DMA, inline-to-memory
    MemoryInvalidate,///< CPU writes, unmaps, GPU cache invalidation, remaps
    MemoryFlush,     ///< flushes and reads of what the GPU wrote (download areas, written lists, held mirrors)
    Submit,          ///< submissions and frame ticks
    BindChannel,     ///< channel initialization, bind and release
    LendDraw,        ///< a draw lent instead of posted
    DescriptorRoom,  ///< PD2-E4-B2: descriptor room before E's half
    StorageScatter,  ///< PD2-E4-B2: the storage scatter after a post
    Other,           ///< pipeline removals, barriers, command list capture, presentation, the cap
    Count,
};

[[nodiscard]] constexpr const char* CatchUpSiteName(CatchUpSite site) {
    switch (site) {
    case CatchUpSite::Clear:
        return "clear";
    case CatchUpSite::WaitForIdle:
        return "wait for idle";
    case CatchUpSite::Query:
        return "query";
    case CatchUpSite::SignalFence:
        return "signal fence";
    case CatchUpSite::ReleaseFences:
        return "release fences";
    case CatchUpSite::DispatchCompute:
        return "dispatch compute";
    case CatchUpSite::BlitCopy:
        return "blit or copy";
    case CatchUpSite::MemoryInvalidate:
        return "memory invalidate";
    case CatchUpSite::MemoryFlush:
        return "memory flush";
    case CatchUpSite::Submit:
        return "submit";
    case CatchUpSite::BindChannel:
        return "bind channel";
    case CatchUpSite::LendDraw:
        return "lend draw";
    case CatchUpSite::DescriptorRoom:
        return "descriptor room";
    case CatchUpSite::StorageScatter:
        return "storage scatter";
    case CatchUpSite::Other:
        return "other";
    case CatchUpSite::Count:
        break;
    }
    return "?";
}

/// E5 (step 4b): what a posted packet plays on R. Every kind shares the ring, the numbering and the view update of draws;
/// R plays them in the order E posted them.
/// Blit (docs/critical-path-study.md 10.129 B1, posted_blit=on): a Fermi2D surface copy whose answer E knows before it runs.
/// BufferOp (docs/critical-path-study.md 10.133 B2, posted_buffer_ops=on): a DMA buffer copy or clear E ran in a detached
/// command scope; R replays its commands.
/// Dispatch (docs/critical-path-study.md 10.153 DC3, posted_dispatch=on): a direct compute dispatch whose buffer half E ran;
/// R replays E's segment before, runs the texture half and the dispatch, then replays the segment after.
/// Fence: posted_fence=post (docs/critical-path-study.md 10.176 item 2, FN2), a sync point or a reference fence R signals.
enum class PacketKind : std::uint8_t { Draw, Clear, Query, ResetCounter, EndConditionalRendering, FragmentBarrier, CarriedOnly, WaitForIdle, Blit, BufferOp, Dispatch, Fence, ListSnapshot };

/// These packets post without filling a view update. An update filled for any other packet must
/// be applied, since filling consumes pending register and binding changes and moves render-owned flags.
[[nodiscard]] constexpr bool PacketCarriesViewUpdate(PacketKind kind) noexcept {
    return kind != PacketKind::CarriedOnly && kind != PacketKind::WaitForIdle && kind != PacketKind::BufferOp &&
           kind != PacketKind::ListSnapshot;
}

/// PD2-CARRY (docs/draw-path-plan.md 32.65 2.4, 32.67): a samples-counter reset or report E accepted for R that rides in the
/// next packet E posts, instead of a packet of its own. R plays them first, in the order E accepted them. The values are the
/// raw ones of the engine's types (this header knows none of them): `type` is VideoCommon::QueryType, `flags`
/// VideoCommon::QueryPropertiesFlags.
enum class CarriedKind : std::uint8_t { ResetCounter, Query };
/// 10.135 Q1-B1: `fences_delayed` is the VideoCommon::FencesDelayed() answer E read when it accepted the report. The report
/// is played later, on R or on E's drain, and acts on that answer instead of reading the accuracy again, so a report accepted
/// to publish at once is not turned into one that waits for a fence by a change of accuracy in between. `type` is narrowed to
/// 16 bits (the engine's report types are below 64) to give the bit a place in the 32 bytes of a CarriedOp (BC1-D5).
struct CarriedQueryArgs {
    std::uint64_t address{};
    std::uint32_t flags{};
    std::uint32_t payload{};
    std::uint32_t subreport{};
    std::uint16_t type{};
    bool fences_delayed{};
};
struct CarriedOp {
    CarriedKind kind{CarriedKind::ResetCounter};
    CarriedQueryArgs query{};
};
static_assert(sizeof(CarriedOp) == 32, "BC1-D5: the carried queue is 8 operations of 32 bytes");

/// The fence decision a carried report runs with wherever it is played: the one E took at the post (10.135 Q1-B1).
[[nodiscard]] constexpr bool CarriedReportFencesDelayed(const CarriedQueryArgs& args) noexcept {
    return args.fences_delayed;
}

/// The carried operations of one packet, or of E's pending list (BC1-D5: 8 of 32 bytes, 256 B plus the count). E's only
/// before it is moved into a slot; R's afterwards (the packet's release order makes the move visible).
template <std::size_t Capacity = 8>
class CarriedQueue {
public:
    [[nodiscard]] bool Empty() const noexcept {
        return count == 0;
    }
    [[nodiscard]] bool Full() const noexcept {
        return count == Capacity;
    }
    [[nodiscard]] std::size_t Size() const noexcept {
        return count;
    }
    [[nodiscard]] bool TryPush(const CarriedOp& op) noexcept {
        if (Full()) {
            return false;
        }
        ops[count++] = op;
        return true;
    }
    [[nodiscard]] const CarriedOp& At(std::size_t index) const noexcept {
        return ops[index];
    }
    /// Moves the operations to `out` (replacing what it held) and empties this queue before returning.
    void TakeAll(CarriedQueue& out) noexcept {
        out.count = count;
        for (std::size_t i = 0; i < count; ++i) {
            out.ops[i] = ops[i];
        }
        count = 0;
    }
    void Clear() noexcept {
        count = 0;
    }
    /// BC1-B2, BC1-TRAP-2: runs every operation in order through `execute(op)`. An operation runs exactly once even when it
    /// re-enters this function (a report's synchronization catches R up, which drains): the whole queue leaves for a local
    /// copy before the first runs, and `draining_guard` makes a nested call return 0 at once (counted in `reentry_counter`).
    /// Returns how many operations this call ran.
    template <class Execute>
    std::size_t Drain(bool& draining_guard, std::atomic<std::uint64_t>& reentry_counter, Execute&& execute) {
        if (draining_guard) {
            reentry_counter.fetch_add(1, std::memory_order_relaxed);
            return 0;
        }
        if (Empty()) {
            return 0;
        }
        struct Guard {
            bool& flag;
            explicit Guard(bool& f) : flag{f} {
                flag = true;
            }
            ~Guard() {
                flag = false;
            }
        } guard{draining_guard};
        CarriedQueue local;
        TakeAll(local);
        for (std::size_t i = 0; i < local.count; ++i) {
            execute(local.ops[i]);
        }
        return local.count;
    }

private:
    std::array<CarriedOp, Capacity> ops{};
    std::size_t count{};
};


/// E keeps the pending signal up until the drain completes or the terminal failure is visible to the front.
template <std::size_t Capacity, class Execute>
std::size_t DrainPendingCarried(CarriedQueue<Capacity>& queue, bool& draining, std::atomic<bool>& pending,
                                std::atomic<std::uint64_t>& reentries, Execute&& execute) {
    struct PendingFlag {
        CarriedQueue<Capacity>& queue;
        bool& draining;
        std::atomic<bool>& pending;
        ~PendingFlag() {
            if (!draining && queue.Empty()) {
                pending.store(false, std::memory_order_release);
            }
        }
    } flag{queue, draining, pending};
    return RenderThread::PublishHaltOnFailure([&] {
        return queue.Drain(draining, reentries, std::forward<Execute>(execute));
    });
}

/// PD2-CARRY (BC1-D2): whether E has work R has not seen: a posted packet R has not played, or a carried operation no packet
/// has yet. Every `caught_up` the samples budget and the stream-write guard are given is `!HasUnplayedWork`.
[[nodiscard]] constexpr bool HasUnplayedWork(bool r_caught_up, bool carried_pending_empty) noexcept {
    return !r_caught_up || !carried_pending_empty;
}

/// PD2-CARRY (BC1-B1): what a catch-up entry of E does with render_thread=on, in order: waits for R when it was behind, then
/// runs the carried operations (whatever R's state was: they are E's, a caught-up R never saw them), then syncs the view,
/// then marks the budget for a re-read. The drain is not inside the wait: with R already caught up and a carried report
/// pending, a caller that skipped it would reserve against a counter the report has not reached.
template <class Wait, class Drain, class Sync, class Mark>
void CatchUpSteps(bool r_was_caught_up, bool carried_pending, Wait&& wait, Drain&& drain, Sync&& sync, Mark&& mark) {
    if (!r_was_caught_up) {
        wait();
    }
    if (carried_pending) {
        drain();
    }
    sync();
    mark();
}

/// E5: whether E posts a counter report to R instead of catching R up. Only the samples counter: its streamer takes no
/// buffer cache lock and publishes no word for the split's front (the Payload streamer publishes acquire answers from E's
/// producer scope, a single-writer table; the transform feedback streamers reach the buffer cache). A fence report only
/// when fences are not delayed: a delayed one signals a real fence, whose commit takes the buffer cache's mutex.
[[nodiscard]] constexpr bool PostsQuery(bool samples_counter, bool is_fence, bool fences_delayed) {
    return samples_counter && !(is_fence && fences_delayed);
}

/// Reports are tracked by device page across posted and legacy admissions until a WFI takes the window.
class WfiSyncPages {
public:
    static constexpr std::uint64_t PageSize = 4096;
    static constexpr std::size_t MaxPages = 256;
    using Range = std::pair<std::uint64_t, std::uint64_t>;

    /// True when this call exceeded the number of distinct pages the window can hold.
    bool Note(std::optional<std::uint64_t> address, std::size_t width) {
        if (uncertain) {
            return false;
        }
        if (!address || *address == 0 || width == 0 || width > 8 ||
            *address > UINT64_MAX - width - PageSize) {
            uncertain = true;
            return false;
        }
        const auto first = *address & ~(PageSize - 1);
        const auto last = (*address + width - 1) & ~(PageSize - 1);
        if (first == last && first == last_page) [[likely]] {
            return false; // the page of the previous call (WFIs repeat a handful of pages)
        }
        for (auto page = first; page <= last; page += PageSize) {
            if (std::find(pages.begin(), pages.begin() + count, page) != pages.begin() + count) {
                continue;
            }
            if (count == MaxPages) {
                uncertain = true;
                return true;
            }
            pages[count++] = page;
        }
        last_page = first;
        return false;
    }
    [[nodiscard]] bool Uncertain() const noexcept { return uncertain; }
    [[nodiscard]] bool Empty() const noexcept { return count == 0; }
    [[nodiscard]] std::size_t Size() const noexcept { return count; }
    [[nodiscard]] std::vector<Range> Coalesce() const {
        std::vector<std::uint64_t> sorted(pages.begin(), pages.begin() + count);
        std::ranges::sort(sorted);
        std::vector<Range> ranges;
        for (const auto page : sorted) {
            if (!ranges.empty() && ranges.back().second == page) {
                ranges.back().second += PageSize;
            } else {
                ranges.emplace_back(page, page + PageSize);
            }
        }
        return ranges;
    }
    void Clear() {
        count = 0;
        last_page = ~std::uint64_t{0};
        uncertain = false;
    }

private:
    // A flat array: a window holds a few pages, and a hash set cost a node and a hash per note.
    std::array<std::uint64_t, MaxPages> pages{};
    std::size_t count{};
    std::uint64_t last_page{~std::uint64_t{0}};
    bool uncertain{};
};

/// WFI obtains pages to copy query values into. Like the legacy query path, it leaves write ownership alone.
template <class Operation>
inline constexpr auto WfiDestinationOperation = Operation::DoNothing;

template <class Handle>
struct WfiSyncTarget {
    std::uint64_t first{}, end{};
    Handle handle{};
    std::uint64_t offset{};
};

template <class Handle>
[[nodiscard]] const WfiSyncTarget<Handle>* FindWfiSyncTarget(
    std::span<const WfiSyncTarget<Handle>> targets, std::uint64_t address, std::uint64_t size) {
    const auto it = std::ranges::upper_bound(targets, address, {}, &WfiSyncTarget<Handle>::first);
    if (it == targets.begin()) {
        return nullptr;
    }
    const auto& target = *std::prev(it);
    return address < target.end && size <= target.end - address ? &target : nullptr;
}

/// E pins prepared destinations and transfers removed buffers. R stamps actual uses after recording.
template <class Handle, class Buffer>
class WfiTargetRetention {
public:
    void Pin(std::span<const WfiSyncTarget<Handle>> targets) {
        std::scoped_lock lock{retention_mutex};
        for (const auto& target : targets) {
            ++entries[target.handle].active_wfi_refs;
        }
        has_entries.store(!entries.empty(), std::memory_order_release);
    }

    template <class IsFree>
    bool Retain(Handle handle, Buffer& buffer, std::uint64_t tick, std::uint64_t packet,
                std::vector<Handle>* joins, IsFree&& is_free) {
        if (!has_entries.load(std::memory_order_acquire)) {
            return false;
        }
        std::scoped_lock lock{retention_mutex};
        const auto it = entries.find(handle);
        if (it == entries.end()) {
            return false;
        }
        auto& entry = it->second;
        if (entry.active_wfi_refs == 0 && entry.pending_delete_packet == 0 && is_free(entry.max_gpu_tick)) {
            entries.erase(it);
            has_entries.store(!entries.empty(), std::memory_order_release);
            return false;
        }
        if (joins) {
            joins->push_back(handle);
        }
        entry.deleted_buffer.emplace(std::move(buffer));
        entry.pending_delete_packet = packet;
        entry.max_gpu_tick = (std::max)(entry.max_gpu_tick, tick);
        return true;
    }

    void RecordedTargets(std::span<const WfiSyncTarget<Handle>> targets, std::uint64_t tick) {
        if (targets.empty()) {
            return;
        }
        std::scoped_lock lock{retention_mutex};
        for (const auto& target : targets) {
            auto& entry = entries.at(target.handle);
            --entry.active_wfi_refs;
            entry.max_gpu_tick = (std::max)(entry.max_gpu_tick, tick);
        }
    }

    void RecordedJoins(std::span<const Handle> joins, std::uint64_t packet, std::uint64_t tick) {
        if (joins.empty()) {
            return;
        }
        std::scoped_lock lock{retention_mutex};
        for (const auto handle : joins) {
            auto& entry = entries.at(handle);
            if (entry.pending_delete_packet == packet) {
                entry.pending_delete_packet = 0;
                entry.max_gpu_tick = (std::max)(entry.max_gpu_tick, tick);
            }
        }
    }

    template <class IsFree>
    void Collect(IsFree&& is_free) {
        if (!has_entries.load(std::memory_order_acquire)) {
            return;
        }
        std::scoped_lock lock{retention_mutex};
        std::erase_if(entries, [&](const auto& pair) {
            const auto& entry = pair.second;
            return entry.active_wfi_refs == 0 && entry.pending_delete_packet == 0 && is_free(entry.max_gpu_tick);
        });
        has_entries.store(!entries.empty(), std::memory_order_release);
    }

private:
    struct Entry {
        std::uint32_t active_wfi_refs{};
        std::uint64_t pending_delete_packet{};
        std::uint64_t max_gpu_tick{};
        std::optional<Buffer> deleted_buffer;
    };
    std::mutex retention_mutex;
    std::unordered_map<Handle, Entry> entries;
    std::atomic<bool> has_entries{};
};

/// A WFI can open or close a render pass while replaying its uploads and synchronizing samples.
class PostedWfiScope {
public:
    PostedWfiScope() noexcept : previous{active} { active = true; }
    ~PostedWfiScope() { active = previous; }
    PostedWfiScope(const PostedWfiScope&) = delete;
    PostedWfiScope& operator=(const PostedWfiScope&) = delete;
    [[nodiscard]] static bool Active() noexcept { return active; }

private:
    bool previous;
    static inline thread_local bool active{};
};

template <class Prepare, class Detach>
void PreparePostedWfi(Prepare&& prepare, Detach&& detach) {
    SCOPE_EXIT { detach(); };
    prepare();
}

template <class Handle, class Miss>
void RequireWfiTarget(std::span<const WfiSyncTarget<Handle>> targets, Samples::Packet& packet,
                      std::uint64_t address, std::size_t width, Miss&& miss) {
    if (!FindWfiSyncTarget(targets, address, width)) {
        packet.sync_missed_pin = true;
        RenderThread::PublishFatalHalt();
        miss();
        RenderThread::ThrowIfFatalHalt();
    }
}

/// The packet cap becomes visible only after the WFI's last command.
template <class Carry, class Replay, class Sync, class Barrier, class Done>
void PlayPostedWfi(Carry&& carry, Replay&& replay, Sync&& sync, Barrier&& barrier, Done&& done) {
    const PostedWfiScope wfi;
    carry();
    replay();
    sync();
    barrier();
    done();
}

/// OtherSync: the transform feedback or a primitives counter has values to synchronize; GuestSync: only the guest (Payload)
/// streamer has, and wfi_guest_sync does not carry them (docs/critical-path-study.md 10.129 W1).
enum class WfiRefusal : std::uint8_t {
    Context,
    Accurate,
    CpuSamples,
    TransformFeedback,
    OtherSync,
    GuestSync,
    Uncertain,
    Budget,
    Count
};

/// wfi_guest_sync (docs/critical-path-study.md 10.129 W1): what a posted WFI does with the values the guest (Payload)
/// streamer has still to copy into the host buffers. Refuse: the WFI is not posted (E catches R up, as before); Carry: E
/// takes them with SyncWrites' filter and the packet carries them, R copies them in NotifyWFISamplesOnly; Verify: refused
/// as with Refuse, the list Carry would take compared with the one SyncWrites writes after the catch-up. The values are
/// core/policy_registry.h WfiGuestSync's.
enum class WfiGuestSyncMode : std::uint8_t { Refuse = 0, Carry = 1, Verify = 2 };

/// `other_sync()`: the transform feedback or a primitives streamer has pending values (always refused); `guest_sync()`:
/// the guest streamer has, asked only when the mode does not carry them.
template <class OtherSync, class GuestSync>
[[nodiscard]] std::optional<WfiRefusal> WfiReason(bool accurate, bool samples_cpu_only, bool tfb_enabled,
                                                 bool tfb_active_since_wfi, bool uncertain, WfiGuestSyncMode guest_mode,
                                                 OtherSync&& other_sync, GuestSync&& guest_sync) {
    if (accurate) {
        return WfiRefusal::Accurate;
    }
    if (samples_cpu_only) {
        return WfiRefusal::CpuSamples;
    }
    if (tfb_enabled || tfb_active_since_wfi) {
        return WfiRefusal::TransformFeedback;
    }
    if (uncertain) {
        return WfiRefusal::Uncertain;
    }
    if (other_sync()) {
        return WfiRefusal::OtherSync;
    }
    if (guest_mode != WfiGuestSyncMode::Carry && guest_sync()) {
        return WfiRefusal::GuestSync;
    }
    return {};
}

/// wfi_guest_sync: one value of the guest streamer, as its SyncWrites writes it (query_cache.h SyncValuesStruct): the
/// device address, the value and its width (8 with a timestamp, 4 otherwise).
struct WfiGuestValue {
    std::uint64_t address{};
    std::uint64_t value{};
    std::uint64_t size{};
    friend bool operator==(const WfiGuestValue&, const WfiGuestValue&) = default;
};

/// wfi_guest_sync=verify: `would_carry` is what carry would have taken before the catch-up, `written` what SyncWrites wrote
/// after it, both in the streamer's order. Only a guest CPU write can change the list in between (it invalidates a
/// report; E runs nothing else on the streamer and R never touches it): `still_syncs(i)` says whether the i-th value of
/// `would_carry` was still to be written after the catch-up; one that was not is left out and counted (changed in the
/// window), not a disagreement. Anything else that differs (a value, an address, a width, the order, one more or one
/// less) is.
struct WfiGuestComparison {
    bool disagree{};
    std::size_t changed_in_window{};
};
template <class StillSyncs>
[[nodiscard]] WfiGuestComparison CompareWfiGuestValues(std::span<const WfiGuestValue> would_carry,
                                                       StillSyncs&& still_syncs, std::span<const WfiGuestValue> written) {
    WfiGuestComparison result;
    std::size_t next = 0;
    for (std::size_t i = 0; i < would_carry.size(); ++i) {
        if (!still_syncs(i)) {
            ++result.changed_in_window;
            continue;
        }
        if (next == written.size() || !(would_carry[i] == written[next])) {
            result.disagree = true;
            return result;
        }
        ++next;
    }
    result.disagree = next != written.size();
    return result;
}

/// PD2-E5-M1 (docs/draw-path-plan.md 32.20 item 3, policy macro_query_reads=stale): armed by Maxwell3D::ReadMacroMemory
/// around its read of guest memory, so that only that read (not a CPU read, the shader cache's or any other flush) may be
/// answered stale. The calling thread's, restored on exit (nests; exception safe).
class MacroQueryReadScope {
public:
    MacroQueryReadScope() noexcept : saved{armed} {
        armed = true;
    }
    ~MacroQueryReadScope() {
        armed = saved;
    }
    MacroQueryReadScope(const MacroQueryReadScope&) = delete;
    MacroQueryReadScope& operator=(const MacroQueryReadScope&) = delete;
    [[nodiscard]] static bool Active() noexcept {
        return armed;
    }

private:
    static inline thread_local bool armed{false};
    bool saved;
};

/// What a flush of a range does for a macro's read of a counter report (the rasterizer's FlushRegion).
enum class MacroQueryReadVerdict : std::uint8_t {
    CatchUp, ///< the exact flush: R caught up, the caches downloaded, the query cache's fences released
    StaleHit ///< nothing is waited for; the read takes the value in memory (reports R has not played yet may lag)
};
struct MacroQueryReadInputs {
    bool render_thread_on{};
    bool stale_policy{};           ///< macro_query_reads=stale
    bool in_macro_read{};          ///< MacroQueryReadScope::Active()
    bool on_lender{};              ///< the thread that runs E's methods (the render thread's lender)
    bool lists_fed{};              ///< gpu_written_lists=cut: the GPU-written page bits are fed, a clean bit says something
    bool rt_marking_uncertain{};   ///< a posted target's pages could not all be named
    bool any_query{};              ///< a page of the range holds a counter report of a posted packet
    bool any_image{};              ///< ... an image of the texture cache
    bool any_pool{};               ///< ... a descriptor pool of a posted draw
    bool any_render_target{};      ///< ... a render target of a posted draw or clear
    bool any_buffer_gpu_written{}; ///< ... bytes the GPU wrote through the buffer cache (SessionGpuWrittenPages)
    bool fatal_halt{false};        ///< a failed carry prevents the read even on an eligible report page
};
/// Stale only for a range that is a report's page and nothing else R or the caches could be writing or holding newer.
[[nodiscard]] constexpr MacroQueryReadVerdict DecideMacroQueryRead(const MacroQueryReadInputs& in) noexcept {
    const bool stale = in.render_thread_on && in.stale_policy && in.in_macro_read && in.on_lender && in.lists_fed &&
                       !in.rt_marking_uncertain && in.any_query && !in.any_image && !in.any_pool &&
                       !in.any_render_target && !in.any_buffer_gpu_written;
    return stale && !in.fatal_halt ? MacroQueryReadVerdict::StaleHit : MacroQueryReadVerdict::CatchUp;
}

/// docs/critical-path-study.md 10.125 P1 (exact_query_flush): per hashed 4-byte word, the number of the packet that
/// carries (or will carry) the newest counter report accepted there; R has run it once its played count reaches that
/// number. A collision only answers "pending" (never "clean"), and so does a range of 64 words or more, which the loop
/// would make too long for a flush's fast path. E's only (the rasterizer's PostedDraws holds one).
class PostedQueryWords {
public:
    static constexpr std::size_t Buckets = 32768;
    static constexpr std::size_t Mask = Buckets - 1;
    static constexpr std::uint64_t WideWords = 64;

    /// A report of `bytes` at `addr` travels in packet `packet_number`.
    void Mark(std::uint64_t addr, std::uint64_t bytes, std::uint64_t packet_number) noexcept {
        for (std::uint64_t w = addr >> 2; bytes != 0 && w <= (addr + bytes - 1) >> 2; ++w) {
            packet[w & Mask] = packet_number;
        }
    }
    /// The report ran on E (a drained carried op): its words no longer wait for R.
    void Clear(std::uint64_t addr, std::uint64_t bytes) noexcept {
        for (std::uint64_t w = addr >> 2; bytes != 0 && w <= (addr + bytes - 1) >> 2; ++w) {
            packet[w & Mask] = 0;
        }
    }
    /// Whether a word of the range may hold a report R has not run yet (`played`: R's played packet count).
    [[nodiscard]] bool HasPending(std::uint64_t addr, std::uint64_t size, std::uint64_t played) const noexcept {
        if (size == 0) {
            return false;
        }
        const std::uint64_t first = addr >> 2;
        const std::uint64_t last = (addr + size - 1) >> 2;
        if (last - first >= WideWords) {
            return true;
        }
        for (std::uint64_t w = first; w <= last; ++w) {
            if (packet[w & Mask] > played) {
                return true;
            }
        }
        return false;
    }

private:
    std::array<std::uint64_t, Buckets> packet{};
};

/// What FlushRegion does with exact_query_flush for a range (the rasterizer's ExactFlushIsClean).
enum class ExactFlushVerdict : std::uint8_t {
    CatchUp,  ///< R or a cache may still write or hold the range: the full flush
    Clean,    ///< clean in every cache asked: no catch-up
    AskBuffer ///< clean so far; the page bits do not rule the buffer cache out: the caller asks it under its mutex
};
/// The first check that refused (the verify mode's counters); None with Clean and AskBuffer.
enum class ExactFlushReason : std::uint8_t { None, Thread, Texture, PostedQuery, ActiveQuery };
struct ExactFlushDecision {
    ExactFlushVerdict verdict{ExactFlushVerdict::CatchUp};
    ExactFlushReason reason{ExactFlushReason::Thread};
};
/// The inputs any thread can read; the others come from the probe, asked in order and only when needed, because they
/// are E's bookkeeping (no other thread may read them) and the flush path is hot.
struct ExactFlushInputs {
    bool render_thread_on{}; ///< render_thread=on and the render thread exists
    bool on_lender{};        ///< the calling thread runs E's methods
    bool on_render{};        ///< the calling thread is R
    bool fatal_halt{};       ///< a failed carry: the full path, which throws
    bool texture{};          ///< the flush asks the texture cache
    bool query{};            ///< ... the query cache
    bool buffer{};           ///< ... the buffer cache
    bool lists_fed{};        ///< gpu_written_lists=cut: a clear GPU-written page bit says the buffer cache is clean
};
/// The checks of the rasterizer's ExactFlushIsClean, in its order: thread and halt; texture cache (uncertain target
/// marking, an image, a render target); query cache (a report R has not run, then one made but not landed); buffer cache
/// (the sticky page bits, lock-free). `probe` answers rt_marking_uncertain(), any_image(), any_render_target(),
/// pending_posted_query(), active_query() and any_gpu_written_page().
template <class Probe>
[[nodiscard]] constexpr ExactFlushDecision DecideExactFlush(const ExactFlushInputs& in, const Probe& probe) {
    if (!in.render_thread_on || !in.on_lender || in.on_render || in.fatal_halt) {
        return {ExactFlushVerdict::CatchUp, ExactFlushReason::Thread};
    }
    if (in.texture && (probe.rt_marking_uncertain() || probe.any_image() || probe.any_render_target())) {
        return {ExactFlushVerdict::CatchUp, ExactFlushReason::Texture};
    }
    if (in.query) {
        if (probe.pending_posted_query()) {
            return {ExactFlushVerdict::CatchUp, ExactFlushReason::PostedQuery};
        }
        if (probe.active_query()) {
            return {ExactFlushVerdict::CatchUp, ExactFlushReason::ActiveQuery};
        }
    }
    if (in.buffer && (!in.lists_fed || probe.any_gpu_written_page())) {
        return {ExactFlushVerdict::AskBuffer, ExactFlushReason::None};
    }
    return {ExactFlushVerdict::Clean, ExactFlushReason::None};
}

/// docs/critical-path-study.md 10.133 P1-B1: the widest range exact_query_flush=verify compares around the catch-up. On
/// skips only what verify can compare, so a run of verify with no mismatch covers every flush the on mode skips.
/// 256 bytes covers 256-byte QMD reads as well as smaller query/macro reads.
inline constexpr std::uint64_t ExactFlushComparedBytes = 256;
/// What FlushRegion does with a range once ExactFlushIsClean answered (`clean`), by mode (`verify`) and size.
enum class ExactFlushRoute : std::uint8_t {
    CatchUp,   ///< not clean: the full flush
    Skip,      ///< on: clean and within the compared bytes, returns without catching R up
    Compare,   ///< verify: clean and within the compared bytes, the full flush with the bytes compared around it
    Uncovered, ///< clean but wider than verify compares: the full flush in either mode, counted
};
[[nodiscard]] constexpr ExactFlushRoute RouteExactFlush(bool clean, bool verify, std::uint64_t size) noexcept {
    if (!clean) {
        return ExactFlushRoute::CatchUp;
    }
    if (size > ExactFlushComparedBytes) {
        return ExactFlushRoute::Uncovered;
    }
    return verify ? ExactFlushRoute::Compare : ExactFlushRoute::Skip;
}
/// exact_query_flush=verify's totals for the process, said in its [ExactQueryFlush] log lines (E's only: the rasterizer
/// holds one). `asked`: ranges past the thread checks; `candidates`: the clean ones, each either compared or uncovered;
/// the refusals by the first check that refused.
struct ExactFlushVerifyCounts {
    std::uint64_t asked{}, candidates{}, compared{}, uncovered{};
    std::uint64_t posted{}, active{}, texture{}, buffer{}, buffer_checked_clean{};

    void NoteRoute(ExactFlushRoute route) noexcept {
        candidates += route == ExactFlushRoute::Compare || route == ExactFlushRoute::Uncovered;
        compared += route == ExactFlushRoute::Compare;
        uncovered += route == ExactFlushRoute::Uncovered;
    }
};
[[nodiscard]] inline std::string FormatExactFlushVerify(const ExactFlushVerifyCounts& c) {
    return "asked=" + std::to_string(c.asked) + " candidates=" + std::to_string(c.candidates) +
           " (compared=" + std::to_string(c.compared) + " uncovered=" + std::to_string(c.uncovered) +
           ", wider than " + std::to_string(ExactFlushComparedBytes) + " bytes) blocked(posted=" +
           std::to_string(c.posted) + " active=" + std::to_string(c.active) + " tex=" + std::to_string(c.texture) +
           " buf=" + std::to_string(c.buffer) + ") buf_checked_clean=" + std::to_string(c.buffer_checked_clean);
}

/// payload_query_on_engine (docs/critical-path-study.md 10.125 P1): a Payload report that is not a fence runs on E
/// without catching R up when R cannot still write or read its bytes. The inputs any thread can read; the probe answers
/// E's bookkeeping, asked only when these hold: rt_marking_uncertain(), any_image(), any_pool(), any_render_target(),
/// pending_posted_query() and active_query().
/// 10.129 Q1 (mode fence): a report with a fence is a candidate too, when the fence is not delayed and the coalesced signal
/// does not catch R up (coalesced_signal_wait=none). Then CounterReportAt hands the report to
/// FenceManager::SignalFenceCoalesced, which runs it at once on E and touches nothing of R's (F1); a delayed fence would
/// queue it in the scheduler, and with coalesced_signal_wait=catchup the signal would reach R after all.
struct PayloadOnEngineInputs {
    bool enabled{};                 ///< the policy (or its key) is on
    bool exact_query_flush{};       ///< exact_query_flush is not off: its maps (posted and active reports) are fed
    bool payload{};                 ///< the report is a Payload
    bool fence{};                   ///< ... marked as a fence
    bool fence_on_engine{};         ///< payload_query_on_engine=fence: a report with a fence may run on E (Q1)
    bool fences_delayed{};          ///< VideoCommon::FencesDelayed(), read once for this report and handed on to the fence manager
    bool coalesced_signal_none{};   ///< coalesced_signal_wait=none in effect: the coalesced signal does not reach R
    bool query_ordering_accurate{}; ///< the high-accuracy part QueryOrdering is on
    bool on_lender{};               ///< the calling thread runs E's methods
    bool on_render{};               ///< the calling thread is R
    bool fatal_halt{};              ///< a failed carry
};
/// Whether a report with a fence may run on E (10.129 Q1): the mode, the fence not delayed (its signal then only runs the
/// operation, F1) and the signal not reaching R.
[[nodiscard]] constexpr bool PayloadFenceOnEngine(const PayloadOnEngineInputs& in) noexcept {
    return in.fence_on_engine && !in.fences_delayed && in.coalesced_signal_none;
}
template <class Probe>
[[nodiscard]] constexpr bool DecidePayloadOnEngine(const PayloadOnEngineInputs& in, const Probe& probe) {
    if (!in.enabled || !in.exact_query_flush || !in.payload || (in.fence && !PayloadFenceOnEngine(in)) ||
        in.query_ordering_accurate || !in.on_lender || in.on_render || in.fatal_halt) {
        return false;
    }
    return !(probe.rt_marking_uncertain() || probe.any_image() || probe.any_pool() || probe.any_render_target() ||
             probe.pending_posted_query() || probe.active_query());
}

/// exact_query_flush's modes (core/policy_registry.h ExactQueryFlush, same values); the rasterizer's, in effect.
enum class ExactQueryFlushMode : std::uint8_t { Off = 0, On = 1, Verify = 2 };
/// payload_query_on_engine's modes (core/policy_registry.h PayloadQueryOnEngine, same values; 10.133 P1-B1). Fence (10.129
/// Q1) is on plus the reports with a fence; verify keeps them on the path of before.
enum class PayloadOnEngineMode : std::uint8_t { Off = 0, On = 1, Verify = 2, Fence = 3 };
/// Why a selected payload_query_on_engine acts as off (None: it acts).
enum class PayloadInactive : std::uint8_t {
    None,
    RenderThread, ///< render_thread is not running posted draws
    ExactOff,     ///< exact_query_flush=off: the report maps DecidePayloadOnEngine reads are not fed
    ExactVerify,  ///< exact_query_flush=verify: the control keeps the order of before (10.133 P1-B1)
};
struct PayloadOnEngineEffect {
    PayloadOnEngineMode mode{PayloadOnEngineMode::Off};
    PayloadInactive inactive{PayloadInactive::None};
};
/// The payload_query_on_engine in effect, read once when the rasterizer is created (and by the report line).
[[nodiscard]] constexpr PayloadOnEngineEffect ResolvePayloadOnEngine(PayloadOnEngineMode selected, bool render_thread_on,
                                                                     ExactQueryFlushMode exact) noexcept {
    if (selected == PayloadOnEngineMode::Off) {
        return {};
    }
    if (!render_thread_on) {
        return {PayloadOnEngineMode::Off, PayloadInactive::RenderThread};
    }
    if (exact == ExactQueryFlushMode::Off) {
        return {PayloadOnEngineMode::Off, PayloadInactive::ExactOff};
    }
    // A verify run of the exact flush is the control of the promotion: a Payload report run early on E would publish
    // it in an order the run of before never had, unchecked by the flush comparison.
    if (exact == ExactQueryFlushMode::Verify) {
        return {PayloadOnEngineMode::Off, PayloadInactive::ExactVerify};
    }
    return {selected, PayloadInactive::None};
}
/// What E does with a Payload report DecidePayloadOnEngine answered for (`decided`).
enum class PayloadRoute : std::uint8_t {
    CatchUp,  ///< the path of before: R caught up, then the report
    OnEngine, ///< on: the report at once on E, without the catch-up
    Verify,   ///< verify: the path of before, the report's bytes read before the catch-up compared after it
};
[[nodiscard]] constexpr PayloadRoute RoutePayloadOnEngine(PayloadOnEngineMode mode, bool decided) noexcept {
    if (!decided || mode == PayloadOnEngineMode::Off) {
        return PayloadRoute::CatchUp;
    }
    return mode == PayloadOnEngineMode::Verify ? PayloadRoute::Verify : PayloadRoute::OnEngine;
}
/// The widest Payload report (with a timeout: 16 bytes), what verify reads around the catch-up.
inline constexpr std::uint64_t PayloadReportMaxBytes = 16;

/// docs/critical-path-study.md 10.129 Q1, 10.135 Q1-B1: the answer of FencesDelayed() the caller of a counter report with a
/// fence read once (DecidePayloadOnEngine's for a Payload report on E, the post's for a carried one, the call's for the
/// rest), on its way to the rasterizer's wrapper of FenceManager::SignalFenceCoalesced*. The report reaches the wrapper
/// through CounterReportAt and RasterizerInterface, which carry the answer only as CounterReportAt's parameter, in the same
/// call on the same thread: ReportAt hands it over (Hand) before CounterReportAt, the wrapper takes it (Take) instead of
/// reading the settings, and ReportAt drops what the signal did not take (Drop, counted, must be 0). One per thread; a
/// wrapper reached with nothing handed (a QMD release) reads, as before.
class HandedFenceDecision {
public:
    void Hand(bool fences_delayed) noexcept {
        value = fences_delayed;
        handed = true;
    }
    /// The wrapper: the handed answer, once; else `read()`.
    template <class Read>
    [[nodiscard]] bool Take(Read&& read) {
        if (handed) {
            handed = false;
            return value;
        }
        return read();
    }
    /// After CounterReportAt: whether the answer was left unused. Cleared either way.
    [[nodiscard]] bool Drop() noexcept {
        const bool left = handed;
        handed = false;
        return left;
    }

private:
    bool value{};
    bool handed{};
};

/// posted_blit (docs/critical-path-study.md 10.129 B1): a Fermi2D surface copy whose answer is known before it runs becomes
/// a packet R plays in stream order (PacketKind::Blit), instead of E catching R up and running it. The texture cache's
/// BlitImage declines a copy only when GetBlitImages finds no image and the copy is not must_accelerate; a
/// must_accelerate copy always gets its images, so the engine's software fallback can never be needed for it. The
/// values are core/policy_registry.h PostedBlit's.
enum class PostedBlitMode : std::uint8_t { Off = 0, On = 1, Verify = 2, ProvenVerify = 3, Proven = 4 };
[[nodiscard]] constexpr const char* PostedBlitModeName(PostedBlitMode mode) noexcept {
    switch (mode) {
    case PostedBlitMode::Off:
        return "off";
    case PostedBlitMode::On:
        return "on";
    case PostedBlitMode::Verify:
        return "verify";
    case PostedBlitMode::ProvenVerify:
        return "proven-verify";
    case PostedBlitMode::Proven:
        return "proven";
    }
    return "off";
}
/// What E does with one surface copy.
enum class BlitRoute : std::uint8_t {
    CatchUp, ///< the path of before: R caught up, BlitImage on E, its answer to the engine
    Post,    ///< posted as a packet; the engine is answered true
    Verify,  ///< the path of before, with its answer checked (false is a disagreement)
};
struct PostedBlitInputs {
    PostedBlitMode mode{PostedBlitMode::Off};
    bool must_accelerate{}; ///< the copy's Fermi2D::Config::must_accelerate
    bool can_post{};        ///< E with R's view attached (the test BeginPostedPacket makes)
    bool proven{};          ///< P2-B: !must_accelerate copy proven GPU-accelerated by ConfirmedGpuImages
};
/// `mark_surfaces()` marks the pages of both surfaces as a posted packet's (sticky, so a page marked for a copy that is not
/// posted after all only makes later checks stricter) and answers whether every page was named in a stable mapping
/// generation. It runs only for a copy that would be posted with the mode on/proven, before the post: a page not named
/// would let a stream write or an exact flush miss the packet, so the copy then takes the path of before.
template <class MarkSurfaces>
[[nodiscard]] constexpr BlitRoute DecidePostedBlit(const PostedBlitInputs& in, MarkSurfaces&& mark_surfaces) {
    if (in.mode == PostedBlitMode::Off || !in.can_post) {
        return BlitRoute::CatchUp;
    }
    const bool eligible =
        in.must_accelerate ||
        ((in.mode == PostedBlitMode::Proven || in.mode == PostedBlitMode::ProvenVerify) && in.proven);
    if (!eligible) {
        return BlitRoute::CatchUp;
    }
    if (in.mode == PostedBlitMode::Verify || in.mode == PostedBlitMode::ProvenVerify) {
        return BlitRoute::Verify;
    }
    return mark_surfaces() ? BlitRoute::Post : BlitRoute::CatchUp;
}
/// verify/proven-verify: a copy that would have been posted whose BlitImage answered false. Posted, the engine would not
/// have run its software blit, so the image would differ.
[[nodiscard]] constexpr bool PostedBlitDisagrees(BlitRoute route, bool accelerated) noexcept {
    return route == BlitRoute::Verify && !accelerated;
}

/// posted_blit, the counters of the "Posted blit" line (printed while the mode is not off). Written by E at its surface
/// copies and by R at a played Blit packet (relaxed), taken by the report.
struct PostedBlitCounters {
    std::atomic<std::uint64_t> posted{};                     ///< on/proven: copies posted (E did not catch R up for them)
    std::atomic<std::uint64_t> caught_up{};                  ///< copies that took the path of before, whatever the reason
    std::atomic<std::uint64_t> unnamed{};                    ///< on/proven: ... of them, a candidate with an unnamed page
    std::atomic<std::uint64_t> play_failed{};                ///< on/proven: posted copies declined on R (must be 0)
    std::atomic<std::uint64_t> compared{};                   ///< verify/proven-verify: must_accelerate copies compared
    std::atomic<std::uint64_t> disagree{};                   ///< verify/proven-verify: must_accelerate that answered false
    std::atomic<std::uint64_t> proven_posted{};              ///< proven: !must_accelerate copies proven and posted
    std::atomic<std::uint64_t> proven_hit{};                 ///< proven-verify: !must_accelerate proven copies confirmed true
    std::atomic<std::uint64_t> proven_disagree{};            ///< proven-verify: !must_accelerate proven copies still confirmed yet false
    std::atomic<std::uint64_t> proven_revoked_during_catchup{}; ///< proven-verify: proof evicted/changed while catching up
    std::atomic<std::uint64_t> sw_kept_sync{};               ///< proven*/sw: !must_accelerate copies that declined GPU acceleration
    std::atomic<std::uint64_t> proven_miss_accelerated{};    ///< proven*: unproven !must_accelerate copies that accelerated synchronously
    std::atomic<std::uint64_t> miss_cpu_only_marks{};
    std::atomic<std::uint64_t> miss_not_in_table{};
    std::atomic<std::uint64_t> miss_pending_target{};
    std::atomic<std::uint64_t> miss_concurrent_update{};
    std::atomic<std::uint64_t> miss_map_changed{};
    std::atomic<std::uint64_t> miss_geom_or_format{};
    std::atomic<std::uint64_t> miss_unnamed{};

    struct Snapshot {
        std::uint64_t posted{}, caught_up{}, unnamed{}, play_failed{}, compared{}, disagree{};
        std::uint64_t proven_posted{}, proven_hit{}, proven_disagree{}, proven_revoked_during_catchup{};
        std::uint64_t sw_kept_sync{}, proven_miss_accelerated{};
        std::uint64_t miss_cpu_only_marks{}, miss_not_in_table{}, miss_pending_target{};
        std::uint64_t miss_concurrent_update{}, miss_map_changed{}, miss_geom_or_format{}, miss_unnamed{};
    };
    [[nodiscard]] Snapshot Take() {
        const auto take = [](std::atomic<std::uint64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
        Snapshot s;
        s.posted = take(posted);
        s.caught_up = take(caught_up);
        s.unnamed = take(unnamed);
        s.play_failed = take(play_failed);
        s.compared = take(compared);
        s.disagree = take(disagree);
        s.proven_posted = take(proven_posted);
        s.proven_hit = take(proven_hit);
        s.proven_disagree = take(proven_disagree);
        s.proven_revoked_during_catchup = take(proven_revoked_during_catchup);
        s.sw_kept_sync = take(sw_kept_sync);
        s.proven_miss_accelerated = take(proven_miss_accelerated);
        s.miss_cpu_only_marks = take(miss_cpu_only_marks);
        s.miss_not_in_table = take(miss_not_in_table);
        s.miss_pending_target = take(miss_pending_target);
        s.miss_concurrent_update = take(miss_concurrent_update);
        s.miss_map_changed = take(miss_map_changed);
        s.miss_geom_or_format = take(miss_geom_or_format);
        s.miss_unnamed = take(miss_unnamed);
        return s;
    }
    static void Add(std::atomic<std::uint64_t>& counter, std::uint64_t value) noexcept {
        counter.fetch_add(value, std::memory_order_relaxed);
    }
};
inline PostedBlitCounters posted_blit_counters;

/// The "Posted blit" line: empty with the mode off (nothing is counted then). Its alarm (the caller's) is a play failure
/// or a disagreement.
[[nodiscard]] inline std::string FormatPostedBlit(const PostedBlitCounters::Snapshot& s, PostedBlitMode mode,
                                                  double seconds) {
    if (mode == PostedBlitMode::Off) {
        return {};
    }
    using ShaderBuildStats::Fixed;
    const auto per_s = [seconds](std::uint64_t count) {
        return Fixed(seconds > 0.0 ? static_cast<double>(count) / seconds : 0.0, 0) + "/s";
    };
    const auto miss_breakdown = [&] {
        return " (cpu marks " + per_s(s.miss_cpu_only_marks) + ", not in table " + per_s(s.miss_not_in_table) +
               ", pending target " + per_s(s.miss_pending_target) + ", concurrent " + per_s(s.miss_concurrent_update) +
               ", map changed " + per_s(s.miss_map_changed) + ", geom/format " + per_s(s.miss_geom_or_format) +
               ", unnamed " + per_s(s.miss_unnamed) + ")";
    };
    std::string line = std::string{"Posted blit (docs/critical-path-study.md 10.129 B1, posted_blit="} +
                       PostedBlitModeName(mode) + "): ";
    if (mode == PostedBlitMode::On) {
        line += "posted " + per_s(s.posted) + ", caught up " + per_s(s.caught_up) + " (pages not named " +
                per_s(s.unnamed) + "), declined on the render thread " + per_s(s.play_failed) + " (must be 0)";
    } else if (mode == PostedBlitMode::Verify) {
        line += "caught up " + per_s(s.caught_up) + "; verify: compared " + per_s(s.compared) + ", disagree " +
                per_s(s.disagree) + " (must be 0)";
    } else if (mode == PostedBlitMode::ProvenVerify) {
        line += "caught up " + per_s(s.caught_up) + "; verify: compared " + per_s(s.compared) + ", disagree " +
                per_s(s.disagree) + " (must be 0); proven: hit " + per_s(s.proven_hit) + ", disagree " +
                per_s(s.proven_disagree) + " (must be 0), revoked " + per_s(s.proven_revoked_during_catchup) +
                ", sw kept " + per_s(s.sw_kept_sync) + ", miss accelerated " + per_s(s.proven_miss_accelerated) +
                miss_breakdown();
    } else {
        line += "posted " + per_s(s.posted) + " (proven " + per_s(s.proven_posted) + "), caught up " +
                per_s(s.caught_up) + " (pages not named " + per_s(s.unnamed) +
                "), declined on the render thread " + per_s(s.play_failed) + " (must be 0); sw kept " +
                per_s(s.sw_kept_sync) + ", miss accelerated " + per_s(s.proven_miss_accelerated) +
                miss_breakdown();
    }
    return line;
}

/// wfi_guest_sync, the counters of the "WFI guest sync" line (printed while the mode is not refuse). Written by E at its
/// WFIs (relaxed), taken by the report.
struct WfiGuestSyncCounters {
    std::atomic<std::uint64_t> carried_wfis{};      ///< carry: posted WFIs that carried guest values
    std::atomic<std::uint64_t> carried_values{};    ///< carry: ... the values they carried
    std::atomic<std::uint64_t> compared{};          ///< verify: WFIs refused for the guest values, their lists compared
    std::atomic<std::uint64_t> uncompared{};        ///< verify: WFIs with guest values refused for another reason
    std::atomic<std::uint64_t> changed_in_window{}; ///< verify: values a guest CPU write invalidated during the catch-up
    std::atomic<std::uint64_t> disagree{};          ///< verify: compared lists that differ (must be 0)

    struct Snapshot {
        std::uint64_t carried_wfis{}, carried_values{}, compared{}, uncompared{}, changed_in_window{}, disagree{};
    };
    [[nodiscard]] Snapshot Take() {
        const auto take = [](std::atomic<std::uint64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
        Snapshot s;
        s.carried_wfis = take(carried_wfis);
        s.carried_values = take(carried_values);
        s.compared = take(compared);
        s.uncompared = take(uncompared);
        s.changed_in_window = take(changed_in_window);
        s.disagree = take(disagree);
        return s;
    }
    static void Add(std::atomic<std::uint64_t>& counter, std::uint64_t value) noexcept {
        counter.fetch_add(value, std::memory_order_relaxed);
    }
};
inline WfiGuestSyncCounters wfi_guest_sync_counters;

/// The "WFI guest sync" line: empty with the mode refuse (nothing is counted then; the refusals are in the "Render
/// thread" line, "guest sync"). Its alarm (the caller's) is a disagreement.
[[nodiscard]] inline std::string FormatWfiGuestSync(const WfiGuestSyncCounters::Snapshot& s, WfiGuestSyncMode mode,
                                                    double seconds) {
    if (mode == WfiGuestSyncMode::Refuse) {
        return {};
    }
    using ShaderBuildStats::Fixed;
    const auto per_s = [seconds](std::uint64_t count) {
        return Fixed(seconds > 0.0 ? static_cast<double>(count) / seconds : 0.0, 0) + "/s";
    };
    std::string line = std::string{"WFI guest sync (docs/critical-path-study.md 10.129 W1, wfi_guest_sync="} +
                       (mode == WfiGuestSyncMode::Carry ? "carry" : "verify") + "): ";
    if (mode == WfiGuestSyncMode::Carry) {
        line += "posted WFIs that carried values " + per_s(s.carried_wfis) + ", values carried " +
                per_s(s.carried_values);
    } else {
        line += "compared " + per_s(s.compared) + ", not compared (refused for another reason) " +
                per_s(s.uncompared) + ", values changed in the window " + per_s(s.changed_in_window) +
                ", disagree " + per_s(s.disagree) + " (must be 0)";
    }
    return line;
}

/// coalesced_signal_wait (docs/critical-path-study.md 10.129 F1, 10.133): the rasterizer's wrappers of
/// FenceManager::SignalFenceCoalesced and SignalFenceCoalescedDeferred catch R up before the signal. With the fences not
/// delayed (the relaxed default) SignalFenceCoalesced only runs the operation and sets a mark: it touches neither the
/// scheduler nor anything else R owns, so with none E need not wait for R there. SignalFenceCoalescedDeferred appends to a
/// list that is R's, so it reaches R in every mode (10.151). With the fences delayed the signal is a regular fence (it queues
/// in the scheduler) and R is caught up as always. The values are core/policy_registry.h CoalescedSignalWait's.
enum class CoalescedSignalWaitMode : std::uint8_t { Catchup = 0, None = 1 };
/// Which wrapper the signal came through. Now (SignalFenceCoalesced) runs the operation at once on E and touches nothing of R's;
/// Deferred (SignalFenceCoalescedDeferred) appends it to FenceManager::uncommitted_operations, which is R's (10.135 F1-B1).
enum class CoalescedSignalEntry : std::uint8_t { Now, Deferred };
/// What a wrapper does at one coalesced signal.
enum class CoalescedSignalRoute : std::uint8_t {
    CatchUp,         ///< the path of before: R caught up, then the signal
    Skip,            ///< the signal without reaching R
    CatchUpForOwner, ///< R caught up although none and a fence not delayed would skip: the entry is the queue's (Deferred)
};
/// `fences_delayed` is the answer the wrapper read once (VideoCommon::FencesDelayed()) and also hands to the fence manager:
/// the two must act on the same answer. The skip of none is for the Now entry only: the Deferred entry appends to a list that
/// belongs to R (or to whoever has R parked), so it always reaches R (10.151, the owner check of FN1-B2 counts it otherwise).
[[nodiscard]] constexpr CoalescedSignalRoute DecideCoalescedSignal(bool fences_delayed, CoalescedSignalWaitMode mode,
                                                                    CoalescedSignalEntry entry) noexcept {
    if (mode == CoalescedSignalWaitMode::None && !fences_delayed) {
        return entry == CoalescedSignalEntry::Deferred ? CoalescedSignalRoute::CatchUpForOwner : CoalescedSignalRoute::Skip;
    }
    return CoalescedSignalRoute::CatchUp;
}

/// coalesced_signal_wait, the counters of the "Coalesced signal" line (printed while the mode is not catchup). Written by E
/// at its coalesced signals (relaxed), taken by the report.
struct CoalescedSignalCounters {
    std::atomic<std::uint64_t> skipped{};        ///< none: signals that did not reach R
    std::atomic<std::uint64_t> skipped_behind{}; ///< none: ... of them, with R behind or E's carried operations pending
    std::atomic<std::uint64_t> kept{};           ///< none: signals that reached R as before (the fences were delayed, or the thread is not E)
    /// none: Deferred entries (fence not delayed, on E or R) that reached R because the list they append to is the queue's, and
    /// of them those on E that found R behind (or carried operations pending): the waits that carrying the operation in the next
    /// packet would save, and the only reason to build that.
    std::atomic<std::uint64_t> deferred_reached{};
    std::atomic<std::uint64_t> deferred_behind{};

    struct Snapshot {
        std::uint64_t skipped{}, skipped_behind{}, kept{}, deferred_reached{}, deferred_behind{};
    };
    [[nodiscard]] Snapshot Take() {
        const auto take = [](std::atomic<std::uint64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
        Snapshot s;
        s.skipped = take(skipped);
        s.skipped_behind = take(skipped_behind);
        s.kept = take(kept);
        s.deferred_reached = take(deferred_reached);
        s.deferred_behind = take(deferred_behind);
        return s;
    }
    static void Add(std::atomic<std::uint64_t>& counter, std::uint64_t value) noexcept {
        counter.fetch_add(value, std::memory_order_relaxed);
    }
};
inline CoalescedSignalCounters coalesced_signal_counters;

/// The "Coalesced signal" line: empty with the mode catchup (nothing is counted then). `skipped_behind` is the number of
/// catch-up waits (or drains of carried operations) that no longer happen.
[[nodiscard]] inline std::string FormatCoalescedSignal(const CoalescedSignalCounters::Snapshot& s, CoalescedSignalWaitMode mode,
                                                       double seconds) {
    if (mode == CoalescedSignalWaitMode::Catchup) {
        return {};
    }
    using ShaderBuildStats::Fixed;
    const auto per_s = [seconds](std::uint64_t count) {
        return Fixed(seconds > 0.0 ? static_cast<double>(count) / seconds : 0.0, 0) + "/s";
    };
    return std::string{"Coalesced signal (docs/critical-path-study.md 10.129 F1, coalesced_signal_wait=none): did not reach R "} +
           per_s(s.skipped) + " (R behind or carrying for " + per_s(s.skipped_behind) + "), reached R " + per_s(s.kept) +
           " (fences delayed, or a thread that is not E); deferred entries reached R " + per_s(s.deferred_reached) +
           " (found it behind or carrying " + per_s(s.deferred_behind) + ": the waits a carried operation would save)";
}

/// posted_fence (docs/critical-path-study.md 10.141 FN1, shrunk by 10.147 FN1-B3 to the decision of skipping; 10.142 FN1-B1):
/// no fence is posted. With the mode on, the rasterizer's ReleaseFences(false) is skipped when it could only do nothing:
/// the pending-coalesced mark is off (with the fence thread WaitPendingFences(false) then returns without a fence or a
/// release) and R is caught up (nothing posted that it has not played, nothing carried pending: R may be the one that sets
/// the mark, by touching a report with a fence still in the queue, and E would then read it off). Anything else takes the
/// path of before, R caught up included. The values are core/policy_registry.h PostedFence's.
/// Post (docs/critical-path-study.md 10.176 item 2, FN2, with 10.178 FN2-B1 and FN2-D1): On's skip, and a sync point, a
/// reference fence and a release owed by the coalesced mark are posted as a Fence packet the render thread plays
/// (DecidePostedFence). Acts only with render_thread=on and download_lots=positional; otherwise it acts as On.
enum class PostedFenceMode : std::uint8_t { Off = 0, On = 1, Post = 2 };
/// The rasterizer's entries of the fence manager that still reach R with the mode on, for the counters. ReleaseFences is
/// decided apart (DecideFencePost).
enum class FenceEntry : std::uint8_t {
    SyncPoint,   ///< SignalSyncPoint: a fence with the host increment; it can submit, so it reaches (10.147 FN1-B3)
    Reference,   ///< SignalReference
    PendingWork, ///< PendingFenceWork: the state native_acquire_fences=quiet reads
    SyncOperation,
    Behind, ///< SignalFenceBehind
    Plain,  ///< SignalFence: the other callers (the query cache's sync, ...)
    Count,
};
/// Why a ReleaseFences took the path of before. None: it was skipped (or the mode is off, where nothing is counted).
enum class FenceReachReason : std::uint8_t {
    None,
    RenderOff,        ///< render_thread is not on: there is no R to be caught up, and the decision is E's
    Forced,           ///< ReleaseFences(true): it waits for the fences, and the game reads the answer
    NotBack,          ///< the caller is not E (the front, a service thread)
    CoalescedPending, ///< the mark is on: a fence is owed
    RenderBehind,     ///< R has unplayed work: it may set the mark, and E must not read it off before
    Count,
};
struct FencePostInputs {
    PostedFenceMode mode{};
    bool render_on{};         ///< render_thread=on in effect
    bool forced{};            ///< ReleaseFences(true)
    bool on_back{};           ///< the caller is E (the thread that lends and posts)
    bool coalesced_pending{}; ///< FenceManager's mark
    bool render_behind{};     ///< R has unplayed work: a packet posted and not played, or a carried operation pending
};
enum class FencePostRoute : std::uint8_t { Reach, Skip };
struct FencePostDecision {
    FencePostRoute route{FencePostRoute::Reach};
    FenceReachReason reason{FenceReachReason::None};
};
/// The mark is read by the caller once, and R's state after it is not needed: with R caught up and E (the only poster)
/// here, nothing sets the mark in between. Mode off: the path of before, uncounted (reason None).
[[nodiscard]] constexpr FencePostDecision DecideFencePost(const FencePostInputs& in) noexcept {
    if (in.mode == PostedFenceMode::Off) {
        return {FencePostRoute::Reach, FenceReachReason::None};
    }
    if (!in.render_on) {
        return {FencePostRoute::Reach, FenceReachReason::RenderOff};
    }
    if (in.forced) {
        return {FencePostRoute::Reach, FenceReachReason::Forced};
    }
    if (!in.on_back) {
        return {FencePostRoute::Reach, FenceReachReason::NotBack};
    }
    if (in.coalesced_pending) {
        return {FencePostRoute::Reach, FenceReachReason::CoalescedPending};
    }
    if (in.render_behind) {
        return {FencePostRoute::Reach, FenceReachReason::RenderBehind};
    }
    return {FencePostRoute::Skip, FenceReachReason::None};
}

/// The order of the two reads is part of the contract (docs/critical-path-study.md 10.159 FN1-B4, recurrence of FN1-B1): R is
/// observed caught up first (nothing posted that it has not played, nothing carried pending) and the mark is read after. R
/// sets the mark before it publishes that it played, so a mark read after a "caught up" that was seen sees whatever set it;
/// read before, an old "no mark" met a new "caught up" and the release was skipped with a fence owed. `render_behind` and
/// `coalesced_pending` are called once each, in this order; `render_behind` only with the render thread on (as the inputs).
/// `in` carries the four values that need no order (mode, render_on, forced, on_back).
template <class RenderBehind, class CoalescedPending>
[[nodiscard]] inline FencePostDecision DecideFencePostReading(FencePostInputs in, RenderBehind&& render_behind,
                                                              CoalescedPending&& coalesced_pending) {
    in.render_behind = in.render_on && render_behind();
    in.coalesced_pending = coalesced_pending();
    return DecideFencePost(in);
}

/// posted_fence=post (docs/critical-path-study.md 10.176 item 2, FN2): the entries that may post a fence. A release posts a
/// reference fence, the one WaitPendingFences(false) would create.
enum class FencePostKind : std::uint8_t { SyncPoint, Reference, Release, Count };
/// Why an entry of mode post reaches R instead of posting.
enum class FencePostReach : std::uint8_t {
    RenderOff,     ///< render_thread is not on
    Forced,        ///< ReleaseFences(true)
    NotBack,       ///< the caller is not E
    RenderBehind,  ///< a release with the mark off and R behind (FN1-B1: R may set it)
    NotPositional, ///< download_lots is not positional: the render thread could not commit the lots at the packet's place
    GuestQueries,  ///< FN2-B1 item 2: a streamer of the back has something pending (the back owns it; R must not read it)
    NoSlot,        ///< no packet could be posted (the ring, a fatal halt, a context E cannot post from)
    Count,
};
/// Why a release of mode post did nothing (WaitPendingFences(false) with the fence thread would do nothing either).
enum class FencePostSkip : std::uint8_t {
    MarkOff, ///< the mark off and R caught up (FN1)
    NotDue,  ///< the mark on but not owed yet (fewer than 256 signals and less than 4 ms since the last fence)
    Count,
};
enum class FencePostAction : std::uint8_t { Reach, Skip, Post };
struct PostedFenceDecision {
    FencePostAction action{FencePostAction::Reach};
    FencePostReach reach{FencePostReach::Count}; ///< with Reach
    FencePostSkip skip{FencePostSkip::Count};    ///< with Skip
};
struct PostedFenceInputs {
    FencePostKind kind{};
    bool render_on{};          ///< render_thread=on in effect
    bool lots_positional{};    ///< download_lots=positional in effect (the buffer cache took the seat probe)
    bool forced{};             ///< ReleaseFences(true)
    bool on_back{};            ///< the caller is E
    bool render_behind{};      ///< R has unplayed work (a release reads it first: FN1-B4)
    bool coalesced_pending{};  ///< FenceManager's mark (a release reads it after render_behind)
    bool coalesced_due{};      ///< the mark is owed a fence: CoalescedFenceDue
    bool back_queries_quiet{}; ///< QueryCacheBase::BackStreamersQuiet
    bool can_post{};           ///< E may post a packet now
};

/// WaitPendingFences' rule for the fence the coalesced mark is owed: 256 signals, or 4 ms since the last fence.
inline constexpr std::uint32_t kCoalescedFenceSignals = 256;
[[nodiscard]] constexpr bool CoalescedFenceDue(std::uint32_t signals, bool four_ms_elapsed) noexcept {
    return signals >= kCoalescedFenceSignals || four_ms_elapsed;
}

/// Mode post (FN2). A release decides as On does with the mark off (skip with R caught up, reach with R behind); with the mark
/// on it skips when the fence is not owed (FencePostSkip::NotDue) and is a candidate when it is. A sync point and a reference
/// are candidates. A candidate posts when the lots are positional, the back's streamers are quiet and a packet can be posted;
/// otherwise it reaches R with the first reason, in that order.
[[nodiscard]] constexpr PostedFenceDecision DecidePostedFence(const PostedFenceInputs& in) noexcept {
    const auto reach = [](FencePostReach why) { return PostedFenceDecision{FencePostAction::Reach, why, FencePostSkip::Count}; };
    const auto skip = [](FencePostSkip why) { return PostedFenceDecision{FencePostAction::Skip, FencePostReach::Count, why}; };
    if (!in.render_on) {
        return reach(FencePostReach::RenderOff);
    }
    if (in.kind == FencePostKind::Release && in.forced) {
        return reach(FencePostReach::Forced);
    }
    if (!in.on_back) {
        return reach(FencePostReach::NotBack);
    }
    if (in.kind == FencePostKind::Release) {
        if (!in.coalesced_pending) {
            return in.render_behind ? reach(FencePostReach::RenderBehind) : skip(FencePostSkip::MarkOff);
        }
        if (!in.coalesced_due) {
            return skip(FencePostSkip::NotDue);
        }
    }
    if (!in.lots_positional) {
        return reach(FencePostReach::NotPositional);
    }
    if (!in.back_queries_quiet) {
        return reach(FencePostReach::GuestQueries);
    }
    if (!in.can_post) {
        return reach(FencePostReach::NoSlot);
    }
    return {FencePostAction::Post, FencePostReach::Count, FencePostSkip::Count};
}

/// DecidePostedFence with the reads in their order (FN1-B4 for a release: R's state first, the mark after, then whether it
/// is owed), each read once and only when the decision needs it. `in` carries kind, render_on, lots_positional, forced and
/// on_back.
template <class RenderBehind, class CoalescedPending, class CoalescedDue, class BackQuiet, class CanPost>
[[nodiscard]] inline PostedFenceDecision DecidePostedFenceReading(PostedFenceInputs in, RenderBehind&& render_behind,
                                                                  CoalescedPending&& coalesced_pending,
                                                                  CoalescedDue&& coalesced_due, BackQuiet&& back_quiet,
                                                                  CanPost&& can_post) {
    const bool past_entry = in.render_on && in.on_back && !(in.kind == FencePostKind::Release && in.forced);
    if (past_entry && in.kind == FencePostKind::Release) {
        in.render_behind = render_behind();
        in.coalesced_pending = coalesced_pending();
        in.coalesced_due = in.coalesced_pending && coalesced_due();
    }
    const PostedFenceDecision gate = DecidePostedFence({.kind = in.kind,
                                                        .render_on = in.render_on,
                                                        .lots_positional = in.lots_positional,
                                                        .forced = in.forced,
                                                        .on_back = in.on_back,
                                                        .render_behind = in.render_behind,
                                                        .coalesced_pending = in.coalesced_pending,
                                                        .coalesced_due = in.coalesced_due,
                                                        .back_queries_quiet = true,
                                                        .can_post = true});
    if (gate.action != FencePostAction::Post) {
        return gate;
    }
    in.back_queries_quiet = back_quiet();
    in.can_post = in.back_queries_quiet && can_post();
    return DecidePostedFence(in);
}

/// posted_fence, the counters of the "Fence post" line (printed while the mode is on). Written by E at its entries of the
/// fence manager (relaxed), taken by the report.
struct FencePostCounters {
    std::atomic<std::uint64_t> skipped{}; ///< ReleaseFences(false) skipped
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(FenceReachReason::Count)> release_reached{};
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(FenceEntry::Count)> entries_reached{};
    /// 10.142 FN1-B2 (must be 0): an entry of the fence manager's queue (FenceManager::SetOwnerCheck lists them) on a thread
    /// that is neither R nor one that has R parked. A process total: Take reads it and does not clear it.
    std::atomic<std::uint64_t> owner_outside{};
    /// Mode post (FN2): fences posted by kind, entries of mode post that reached R by reason, releases skipped by reason.
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(FencePostKind::Count)> posted{};
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(FencePostReach::Count)> post_reached{};
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(FencePostSkip::Count)> post_skipped{};
    /// R playing a posted fence: how often it waited for the two cache locks and for how long (ns), and posts whose
    /// InvalidateGPUCache on E reached R through a held write (the reach moves to the "memory invalidate" site).
    std::atomic<std::uint64_t> render_lock_waits{};
    std::atomic<std::uint64_t> render_lock_wait_ns{};
    std::atomic<std::uint64_t> held_write_reached{};

    struct Snapshot {
        std::uint64_t owner_outside{};
        std::uint64_t skipped{};
        std::array<std::uint64_t, static_cast<std::size_t>(FenceReachReason::Count)> release_reached{};
        std::array<std::uint64_t, static_cast<std::size_t>(FenceEntry::Count)> entries_reached{};
        std::array<std::uint64_t, static_cast<std::size_t>(FencePostKind::Count)> posted{};
        std::array<std::uint64_t, static_cast<std::size_t>(FencePostReach::Count)> post_reached{};
        std::array<std::uint64_t, static_cast<std::size_t>(FencePostSkip::Count)> post_skipped{};
        std::uint64_t render_lock_waits{};
        std::uint64_t render_lock_wait_ns{};
        std::uint64_t held_write_reached{};
    };
    [[nodiscard]] Snapshot Take() {
        const auto take = [](std::atomic<std::uint64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
        const auto take_all = [&take](auto& from, auto& to) {
            for (std::size_t i = 0; i < from.size(); ++i) {
                to[i] = take(from[i]);
            }
        };
        Snapshot s;
        s.owner_outside = owner_outside.load(std::memory_order_relaxed);
        s.skipped = take(skipped);
        take_all(release_reached, s.release_reached);
        take_all(entries_reached, s.entries_reached);
        take_all(posted, s.posted);
        take_all(post_reached, s.post_reached);
        take_all(post_skipped, s.post_skipped);
        s.render_lock_waits = take(render_lock_waits);
        s.render_lock_wait_ns = take(render_lock_wait_ns);
        s.held_write_reached = take(held_write_reached);
        return s;
    }
    /// What one entry of mode post decided (FN2).
    void NotePosted(FencePostKind kind, const PostedFenceDecision& decision) noexcept {
        switch (decision.action) {
        case FencePostAction::Post:
            Add(posted[static_cast<std::size_t>(kind)], 1);
            break;
        case FencePostAction::Skip:
            Add(post_skipped[static_cast<std::size_t>(decision.skip)], 1);
            break;
        case FencePostAction::Reach:
            Add(post_reached[static_cast<std::size_t>(decision.reach)], 1);
            break;
        }
    }
    static void Add(std::atomic<std::uint64_t>& counter, std::uint64_t value) noexcept {
        counter.fetch_add(value, std::memory_order_relaxed);
    }
    /// What one ReleaseFences decided: skipped, or reached for its reason (mode off: nothing).
    void NoteRelease(const FencePostDecision& decision) noexcept {
        if (decision.route == FencePostRoute::Skip) {
            Add(skipped, 1);
        } else if (decision.reason != FenceReachReason::None) {
            Add(release_reached[static_cast<std::size_t>(decision.reason)], 1);
        }
    }
    void NoteEntry(FenceEntry entry) noexcept {
        Add(entries_reached[static_cast<std::size_t>(entry)], 1);
    }
    void NoteOwnerOutside() noexcept {
        Add(owner_outside, 1);
    }
};

/// Whether a thread may enter the fence manager's queue (10.142 FN1-B2): R (the thread the queue belongs to), or a thread that
/// has R parked, which is R having played every packet posted before the call. `on_render`: the thread is R. `on_back`: it is
/// E, the only poster, so its own count of posted packets is current and `caught_up_e` (R played all of them) decides.
/// Any other thread (the front after a drain, a service thread) reads the packets posted and published, `caught_up_published`.
[[nodiscard]] constexpr bool FenceOwnerOk(bool on_render, bool on_back, bool caught_up_e, bool caught_up_published) noexcept {
    if (on_render) {
        return true;
    }
    return on_back ? caught_up_e : caught_up_published;
}
inline FencePostCounters fence_post_counters;

/// The part of the "Fence post" line that only mode post has (FN2), appended to the rest.
template <class PerSecond>
[[nodiscard]] inline std::string FormatFencePostMode(const FencePostCounters::Snapshot& s, PerSecond&& per_s) {
    const auto posted = [&s](FencePostKind kind) { return s.posted[static_cast<std::size_t>(kind)]; };
    const auto reached = [&s](FencePostReach why) { return s.post_reached[static_cast<std::size_t>(why)]; };
    const auto skipped = [&s](FencePostSkip why) { return s.post_skipped[static_cast<std::size_t>(why)]; };
    const double wait_ms = static_cast<double>(s.render_lock_wait_ns) / 1e6;
    return "; posted (docs/critical-path-study.md 10.176 FN2): sync point " + per_s(posted(FencePostKind::SyncPoint)) +
           ", reference " + per_s(posted(FencePostKind::Reference)) + ", owed release " +
           per_s(posted(FencePostKind::Release)) + "; releases skipped: mark off " + per_s(skipped(FencePostSkip::MarkOff)) +
           ", not owed " + per_s(skipped(FencePostSkip::NotDue)) + "; reached R: guest queries " +
           per_s(reached(FencePostReach::GuestQueries)) + ", no slot " + per_s(reached(FencePostReach::NoSlot)) +
           ", lots not positional " + per_s(reached(FencePostReach::NotPositional)) + ", R behind " +
           per_s(reached(FencePostReach::RenderBehind)) + ", forced " + per_s(reached(FencePostReach::Forced)) +
           ", off E " + per_s(reached(FencePostReach::NotBack)) + ", without the render thread " +
           per_s(reached(FencePostReach::RenderOff)) + "; R waited for the cache locks " + per_s(s.render_lock_waits) +
           " (" + ShaderBuildStats::Fixed(wait_ms, 2) + " ms in the window); posts whose invalidation reached R by a held "
           "write " + per_s(s.held_write_reached);
}

/// The "Fence post" line: empty with the mode off (nothing is counted then). `skipped` is the number of ReleaseFences(false)
/// that no longer catch R up and ask the fence manager; every other entry still reaches, by entry.
[[nodiscard]] inline std::string FormatFencePost(const FencePostCounters::Snapshot& s, PostedFenceMode mode, double seconds) {
    if (mode == PostedFenceMode::Off) {
        return {};
    }
    using ShaderBuildStats::Fixed;
    const auto per_s = [seconds](std::uint64_t count) {
        return Fixed(seconds > 0.0 ? static_cast<double>(count) / seconds : 0.0, 0) + "/s";
    };
    const auto release = [&s](FenceReachReason reason) { return s.release_reached[static_cast<std::size_t>(reason)]; };
    const auto entry = [&s](FenceEntry kind) { return s.entries_reached[static_cast<std::size_t>(kind)]; };
    return std::string{"Fence post (docs/critical-path-study.md 10.147 FN1, posted_fence="} +
           (mode == PostedFenceMode::Post ? "post" : "on") + "): ReleaseFences(false) skipped " +
           per_s(s.skipped) + ", reached R: forced release " + per_s(release(FenceReachReason::Forced)) +
           ", release with the mark on " + per_s(release(FenceReachReason::CoalescedPending)) + ", release with R behind " +
           per_s(release(FenceReachReason::RenderBehind)) + ", release off E " + per_s(release(FenceReachReason::NotBack)) +
           ", release without the render thread " + per_s(release(FenceReachReason::RenderOff)) + ", sync point " +
           per_s(entry(FenceEntry::SyncPoint)) + ", reference " + per_s(entry(FenceEntry::Reference)) + ", pending work " +
           per_s(entry(FenceEntry::PendingWork)) + ", sync operation " + per_s(entry(FenceEntry::SyncOperation)) +
           ", fence behind " + per_s(entry(FenceEntry::Behind)) + ", other fence " + per_s(entry(FenceEntry::Plain)) +
           "; fence manager entered outside its owner " + std::to_string(s.owner_outside) + " (process, must be 0)" +
           (mode == PostedFenceMode::Post ? FormatFencePostMode(s, per_s) : std::string{});
}

/// posted_buffer_ops (docs/critical-path-study.md 10.133 B2): a DMA buffer copy or clear (AccelerateDMA::BufferCopy and
/// BufferClear) uses only the buffer cache, which is E's; it needs R only because it records into the scheduler. "on" runs
/// it on E inside a detached command scope and posts the commands as a BufferOp packet R replays in stream order; "staged"
/// runs the same scope on E after the catch-up of before and replays it there (same thread: it exercises the detachment).
/// The values are core/policy_registry.h PostedBufferOps'.
/// docs/critical-path-study.md 10.141 IU1 (with 10.147 IU1-B1, 10.153, 10.171 item 4, 10.172 item 4): the third operation,
/// an inline upload (AccelerateInlineToMemory) over pages some cache holds: the guest write and the buffer cache's part
/// (InlineMemory or WriteMemory) on E over the one verified device range, posted like the other two. Only with
/// render_marks=ledger, where the guard's "run ahead" means no live image on the pages (no texture notice is due) and no
/// report made and not landed there (no query invalidation is due); the shader notice stays on E, behind the guard's
/// shader test, as before.
enum class PostedBufferOpsMode : std::uint8_t { Off = 0, Staged = 1, On = 2 };
enum class BufferOpKind : std::uint8_t { Copy, Clear, Inline };
/// The guest range the stream-write guard is asked about: a copy's source, or the destination of either kind.
enum class BufferOpRange : std::uint8_t { Source, Destination };
/// What E does with one buffer operation.
enum class BufferOpRoute : std::uint8_t {
    CatchUp, ///< the path of before: R caught up, the operation recorded on E
    Staged,  ///< staged: R caught up, the operation in a detached scope replayed on E
    Post,    ///< on: the operation in a detached scope, its commands posted to R
};
/// Why an operation took the path of before (counted by reason; None: it did not, or the mode is off). Mapping
/// (docs/critical-path-study.md 10.135 B2-B1): a range is not mapped contiguously in device memory over its whole length,
/// or the mapping generation moved while the operation was prepared. Inline uploads only (IU1): Marks, render_marks is not
/// ledger (the sticky marks do not say whether an image lives on the pages); Unread, the guard read no page because R had
/// nothing to play, so no ledger answer says the pages hold no live image (the path of before costs no wait then).
enum class BufferOpFallback : std::uint8_t { None, Context, Fence, Guard, ListPage, Mapping, Marks, Unread, Count };
inline constexpr std::size_t BufferOpFallbackCount = static_cast<std::size_t>(BufferOpFallback::Count);
struct BufferOpDecision {
    BufferOpRoute route{BufferOpRoute::CatchUp};
    BufferOpFallback fallback{BufferOpFallback::None};
};
/// The stream-write guard's answer for one range of the operation (ProbeStreamWrite).
enum class BufferOpGuard : std::uint8_t {
    RunAhead,    ///< the guard read the pages: none R may still use
    NeedsRender, ///< R must play first (a page with a posted use, a live image, an active report, a shader entry, a remap)
    Unread,      ///< the guard read no page: R had nothing to play (Idle); a copy or clear runs ahead, an inline upload not
};
struct BufferOpInputs {
    PostedBufferOpsMode mode{PostedBufferOpsMode::Off};
    BufferOpKind kind{BufferOpKind::Copy};
    bool ledger{};         ///< render_marks=ledger (asked by an inline upload only)
    bool can_post{};       ///< E with R's view attached and, for on, a packet slot begun
    bool fences_delayed{}; ///< VideoCommon::FencesDelayed(), read once: a delayed fence (Balanced, Accurate) makes the copy
                           ///< Finish the scheduler, which only the path of before may do
};
/// docs/critical-path-study.md 10.135 B2-B1: the device range a DMA buffer operation touches. BufferCache::DMACopy and
/// DMAClear translate only the start of a GPU range and use the linear device range from it, so the guard, the list page
/// test and the stamp must look at that same range; it is that range only when [start, + size) is mapped contiguously.
/// `start`: the translation of the range's first byte (unset: unmapped); `contiguous_size`: how many bytes from it are mapped
/// to one contiguous device range (MemoryManager::DeviceContiguousSize, asked up to `size`).
struct BufferOpDeviceRange {
    std::uint64_t address{};
    std::uint64_t size{};
};
[[nodiscard]] constexpr std::optional<BufferOpDeviceRange> ContiguousBufferOpRange(std::optional<std::uint64_t> start,
                                                                                   std::uint64_t contiguous_size,
                                                                                   std::uint64_t size) noexcept {
    if (!start || contiguous_size < size) {
        return std::nullopt;
    }
    return BufferOpDeviceRange{*start, size};
}
/// B2-B1: the ranges ContiguousBufferOpRange gave still name what the operation touches: the mapping generation read after
/// the preparation (`after`) is the one read before the translations (`before`), with no change in progress
/// (map_generation.h, reader protocol).
[[nodiscard]] constexpr bool BufferOpMappingStable(std::uint64_t before, std::uint64_t after) noexcept {
    return before == after && MapGeneration::Stable(before);
}
/// The conditions of 10.133 with the delta of 10.135 B2-B1, in order of cost. `resolve_ranges()`: reads the mapping
/// generation, then translates the copy's source and the destination (a clear, an inline upload: the destination only) to
/// their device ranges; false when one is not contiguous over its whole length (ContiguousBufferOpRange). `guard(range)`:
/// the stream-write guard's test over that device range (BufferOpGuard). An inline upload (IU1) first needs
/// render_marks=ledger and then a guard that read the destination's pages: the guard's ledger answer is the only one that
/// says no image lives there, which is what lets it skip the texture cache's notice. `lock_for_operation(route)`: takes the cache's lock the operation then runs under, held through
/// it (staged catches R up first, without the lock): the list page test and the mapping test below run in the same take as
/// the operation. `meets_list_page()`: the destination's device range meets a list page (its page copy is recorded only in
/// scheduler order). `mapping_stable()`: the mapping generation is the one `resolve_ranges` read (the ranges still name what
/// the operation touches). `stamp_destination()`: on, before the operation runs ahead of R, the destination's device range is
/// stamped with the packet's number, as the guard stamps a stream write. Staged stamps nothing: R is caught up before it runs.
template <class ResolveRanges, class Guard, class LockForOperation, class MeetsListPage, class MappingStable,
          class StampDestination>
[[nodiscard]] constexpr BufferOpDecision DecidePostedBufferOp(const BufferOpInputs& in, ResolveRanges&& resolve_ranges,
                                                              Guard&& guard,
                                                              LockForOperation&& lock_for_operation,
                                                              MeetsListPage&& meets_list_page,
                                                              MappingStable&& mapping_stable,
                                                              StampDestination&& stamp_destination) {
    if (in.mode == PostedBufferOpsMode::Off) {
        return {};
    }
    if (in.kind == BufferOpKind::Inline && !in.ledger) {
        return {BufferOpRoute::CatchUp, BufferOpFallback::Marks};
    }
    if (!in.can_post) {
        return {BufferOpRoute::CatchUp, BufferOpFallback::Context};
    }
    if (in.fences_delayed) {
        return {BufferOpRoute::CatchUp, BufferOpFallback::Fence};
    }
    if (!resolve_ranges()) {
        return {BufferOpRoute::CatchUp, BufferOpFallback::Mapping};
    }
    if (in.kind == BufferOpKind::Copy && guard(BufferOpRange::Source) == BufferOpGuard::NeedsRender) {
        return {BufferOpRoute::CatchUp, BufferOpFallback::Guard};
    }
    const BufferOpGuard destination = guard(BufferOpRange::Destination);
    if (destination == BufferOpGuard::NeedsRender) {
        return {BufferOpRoute::CatchUp, BufferOpFallback::Guard};
    }
    if (in.kind == BufferOpKind::Inline && destination == BufferOpGuard::Unread) {
        return {BufferOpRoute::CatchUp, BufferOpFallback::Unread};
    }
    const BufferOpRoute route = in.mode == PostedBufferOpsMode::Staged ? BufferOpRoute::Staged : BufferOpRoute::Post;
    lock_for_operation(route);
    if (meets_list_page()) {
        return {BufferOpRoute::CatchUp, BufferOpFallback::ListPage};
    }
    if (!mapping_stable()) {
        return {BufferOpRoute::CatchUp, BufferOpFallback::Mapping};
    }
    if (route == BufferOpRoute::Staged) {
        return {BufferOpRoute::Staged, BufferOpFallback::None};
    }
    stamp_destination();
    return {BufferOpRoute::Post, BufferOpFallback::None};
}

/// posted_buffer_ops, the counters of the "Posted buffer ops" line (printed while the mode is not off). Written by E at its
/// DMA buffer operations (relaxed), taken by the report.
struct PostedBufferOpCounters {
    std::atomic<std::uint64_t> taken{};  ///< on: operations posted; staged: operations replayed from a detached scope on E
    std::atomic<std::uint64_t> copies{}; ///< ... of them, copies
    std::atomic<std::uint64_t> inlines{}; ///< ... of them, inline uploads (IU1; the rest are clears)
    /// operations that took the path of before, by BufferOpFallback (None is never counted)
    std::array<std::atomic<std::uint64_t>, BufferOpFallbackCount> fallbacks{};
    /// taken operations' commands a caller replayed before the scope ended (the runtime's forced replays, counted only
    /// with statistics on); must be 0
    std::atomic<std::uint64_t> replayed_early{};

    struct Snapshot {
        std::uint64_t taken{}, copies{}, inlines{}, replayed_early{};
        std::array<std::uint64_t, BufferOpFallbackCount> fallbacks{};
    };
    [[nodiscard]] Snapshot Take() {
        const auto take = [](std::atomic<std::uint64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
        Snapshot s;
        s.taken = take(taken);
        s.copies = take(copies);
        s.inlines = take(inlines);
        for (std::size_t i = 0; i < BufferOpFallbackCount; ++i) {
            s.fallbacks[i] = take(fallbacks[i]);
        }
        s.replayed_early = take(replayed_early);
        return s;
    }
    static void Add(std::atomic<std::uint64_t>& counter, std::uint64_t value) noexcept {
        counter.fetch_add(value, std::memory_order_relaxed);
    }
};
inline PostedBufferOpCounters posted_buffer_op_counters;

/// The "Posted buffer ops" line: empty with the mode off (nothing is counted then). Its alarm (the caller's) is an early
/// replay.
[[nodiscard]] inline std::string FormatPostedBufferOps(const PostedBufferOpCounters::Snapshot& s, PostedBufferOpsMode mode,
                                                       double seconds) {
    if (mode == PostedBufferOpsMode::Off) {
        return {};
    }
    using ShaderBuildStats::Fixed;
    const auto per_s = [seconds](std::uint64_t count) {
        return Fixed(seconds > 0.0 ? static_cast<double>(count) / seconds : 0.0, 0) + "/s";
    };
    const auto fallback = [&](BufferOpFallback reason) { return per_s(s.fallbacks[static_cast<std::size_t>(reason)]); };
    const bool on = mode == PostedBufferOpsMode::On;
    return std::string{"Posted buffer ops (docs/critical-path-study.md 10.133 B2, posted_buffer_ops="} +
           (on ? "on): posted " : "staged): staged ") + per_s(s.taken) + " (copies " + per_s(s.copies) +
           ", inline uploads " + per_s(s.inlines) + "); path of before: fence " + fallback(BufferOpFallback::Fence) +
           ", guard " + fallback(BufferOpFallback::Guard) + ", list page " + fallback(BufferOpFallback::ListPage) +
           ", mapping " + fallback(BufferOpFallback::Mapping) + ", context " + fallback(BufferOpFallback::Context) +
           "; inline uploads only: render marks not ledger " + fallback(BufferOpFallback::Marks) + ", guard unread " +
           fallback(BufferOpFallback::Unread) +
           "; replayed early by caller " + per_s(s.replayed_early) + " (must be 0)";
}

/// docs/critical-path-study.md 10.141 DC1 (policy compute_sides; Core::Policy::ComputeSides has the same values): the order
/// of the parts of a compute dispatch's configuration (Vulkan ComputePipeline::Configure), all on the thread of before.
enum class ComputeSidesMode : std::uint8_t { Joint = 0, Split = 1 };

/// The parts of the configuration. The buffer side: BindBuffers (uniform state, storage binds), BindTexelBuffers (their
/// unbind, and the binds of texel buffers, whose views come from ResolveTextures), UpdateBuffers (UpdateComputeBuffers,
/// BindHostComputeBuffers, the barrier after copies). The texture side: SyncTables (the compute TIC and TSC),
/// ResolveTextures (views and samplers of the captured words, FillImageViews), PushTextures (the image descriptors, after
/// the buffer descriptors in the queue). CaptureHandles reads the handle words from guest memory, before both sides.
enum class ComputeStep : std::uint8_t {
    CaptureHandles,
    BindBuffers,
    SyncTables,
    ResolveTextures,
    BindTexelBuffers,
    UpdateBuffers,
    PushTextures,
};
inline constexpr std::size_t ComputeStepCount = 7;
using ComputeSteps = std::array<ComputeStep, ComputeStepCount>;

/// Joint, the order of before: the texture side's resolution between the buffer side's binds and its update.
inline constexpr ComputeSteps kJointComputeSteps{
    ComputeStep::BindBuffers,      ComputeStep::SyncTables,    ComputeStep::CaptureHandles, ComputeStep::ResolveTextures,
    ComputeStep::BindTexelBuffers, ComputeStep::UpdateBuffers, ComputeStep::PushTextures,
};
/// Split: the capture, then the buffer side whole, then the texture side, as a posted draw (E's half, then R's): the order
/// DC3 posts in, with the texture side on the render thread.
inline constexpr ComputeSteps kSplitComputeSteps{
    ComputeStep::CaptureHandles, ComputeStep::BindBuffers,     ComputeStep::BindTexelBuffers, ComputeStep::UpdateBuffers,
    ComputeStep::SyncTables,     ComputeStep::ResolveTextures, ComputeStep::PushTextures,
};

/// Why a dispatch takes the order it takes. Split: none.
enum class ComputeSidesReason : std::uint8_t {
    Split = 0,    ///< the split order
    Policy,       ///< compute_sides=joint
    TexelBuffers, ///< split asked, the pipeline has texel buffers: their binds need the texture side's views first
    Count,
};

struct ComputeSidesPlan {
    ComputeSidesMode mode{ComputeSidesMode::Joint};
    ComputeSidesReason reason{ComputeSidesReason::Policy};

    [[nodiscard]] constexpr const ComputeSteps& Steps() const noexcept {
        return mode == ComputeSidesMode::Split ? kSplitComputeSteps : kJointComputeSteps;
    }
};

/// The order of one dispatch: the policy's, except that a pipeline with texel buffers stays joint.
[[nodiscard]] constexpr ComputeSidesPlan DecideComputeSides(ComputeSidesMode policy, bool texel_buffers) noexcept {
    if (policy == ComputeSidesMode::Joint) {
        return {ComputeSidesMode::Joint, ComputeSidesReason::Policy};
    }
    if (texel_buffers) {
        return {ComputeSidesMode::Joint, ComputeSidesReason::TexelBuffers};
    }
    return {ComputeSidesMode::Split, ComputeSidesReason::Split};
}

/// docs/critical-path-study.md 10.141 DC2: the compute TIC and TSC as the texture cache synchronizes them, read from the
/// engine by the caller so that the cache reads no compute engine state (DC3 carries them in the posted dispatch).
struct ComputeTables {
    std::uint64_t tic_address{};
    std::uint32_t tic_limit{};
    std::uint64_t tsc_address{};
    std::uint32_t tsc_limit{};

    [[nodiscard]] constexpr bool operator==(const ComputeTables&) const noexcept = default;
};

/// The tables of a compute engine (Tegra::Engines::KeplerCompute, or a test's stand-in with the same fields). With
/// linked_tsc the samplers are indexed through the header index, so the TSC takes the TIC's limit; its address stays
/// the TSC register's, as the cache read it before DC2.
template <class Engine>
[[nodiscard]] ComputeTables ReadComputeTables(const Engine& engine) {
    const bool linked_tsc = engine.launch_description.linked_tsc != 0;
    const std::uint32_t tic_limit = engine.regs.tic.limit;
    return ComputeTables{
        .tic_address = engine.regs.tic.Address(),
        .tic_limit = tic_limit,
        .tsc_address = engine.regs.tsc.Address(),
        .tsc_limit = linked_tsc ? tic_limit : static_cast<std::uint32_t>(engine.regs.tsc.limit),
    };
}

/// docs/critical-path-study.md 10.141 DC1, the census of DC3: the reasons a direct dispatch would take the path of today
/// once dispatches are posted (10.141 DC3 with the delta DC3-B3 of 10.142). Counted by E with compute_sides=split.
/// Not counted here: "TIC of a written image unreadable or without a mapping" (the read DC3 adds).
enum class DispatchRefusal : std::uint8_t {
    TexelBuffers,     ///< texture or image buffer descriptors
    Indirect,         ///< the grid in GPU memory: an indirect address or a list slot
    ListPage,         ///< the dispatch's writes left list page copies (RecordListedPageCopies recorded some)
    EarlyDownload,    ///< early downloads pending after the dispatch (trap-early; recorded or dropped by the bound)
    PipelineNotBuilt, ///< the asynchronous build had not finished at the configuration
    BufferSync,       ///< GPU fence behavior Accurate (the buffer side would wait for buffer writes)
    Diagnostic,       ///< the posted draw's diagnostic set (diag_skip, command diagnostics, sides, full texture stats)
    RenderView,       ///< no render thread, or its view has no seed
    Count,
};
inline constexpr std::size_t DispatchRefusalCount = static_cast<std::size_t>(DispatchRefusal::Count);
inline constexpr std::array<const char*, DispatchRefusalCount> DispatchRefusalNames{
    "texel buffers", "indirect", "list page", "early download", "pipeline not built", "buffer sync", "diagnostic",
    "render view",
};

/// What E knows of one recorded dispatch, for the census.
struct DispatchCensusFacts {
    bool texel_buffers{};
    bool indirect{};
    bool list_page{};
    bool early_download{};
    bool pipeline_not_built{};
    bool buffer_sync{};
    bool diagnostic{};
    bool render_view_missing{};
};

/// Every refusal that applies, one bit per DispatchRefusal (none: DC3 would post it).
[[nodiscard]] constexpr std::uint32_t DispatchRefusals(const DispatchCensusFacts& f) noexcept {
    const auto bit = [](bool on, DispatchRefusal reason) {
        return on ? std::uint32_t{1} << static_cast<unsigned>(reason) : std::uint32_t{0};
    };
    return bit(f.texel_buffers, DispatchRefusal::TexelBuffers) | bit(f.indirect, DispatchRefusal::Indirect) |
           bit(f.list_page, DispatchRefusal::ListPage) | bit(f.early_download, DispatchRefusal::EarlyDownload) |
           bit(f.pipeline_not_built, DispatchRefusal::PipelineNotBuilt) |
           bit(f.buffer_sync, DispatchRefusal::BufferSync) | bit(f.diagnostic, DispatchRefusal::Diagnostic) |
           bit(f.render_view_missing, DispatchRefusal::RenderView);
}

/// compute_sides=split, the counters of the "Compute sides" line. Written by E at its dispatches (relaxed), taken by the
/// report every window.
struct ComputeSidesCounters {
    std::atomic<std::uint64_t> split{};         ///< configurations in the split order
    std::atomic<std::uint64_t> joint_texel{};   ///< ... kept joint by texel buffers
    std::atomic<std::uint64_t> dispatches{};    ///< recorded dispatches the census saw
    std::atomic<std::uint64_t> would_post{};    ///< ... with no refusal
    /// ... with each refusal, whatever the others (any), and with it as the only one (alone: what removing it frees)
    std::array<std::atomic<std::uint64_t>, DispatchRefusalCount> any{};
    std::array<std::atomic<std::uint64_t>, DispatchRefusalCount> alone{};

    struct Snapshot {
        std::uint64_t split{}, joint_texel{}, dispatches{}, would_post{};
        std::array<std::uint64_t, DispatchRefusalCount> any{}, alone{};
    };
    [[nodiscard]] Snapshot Take() {
        const auto take = [](std::atomic<std::uint64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
        Snapshot s;
        s.split = take(split);
        s.joint_texel = take(joint_texel);
        s.dispatches = take(dispatches);
        s.would_post = take(would_post);
        for (std::size_t i = 0; i < DispatchRefusalCount; ++i) {
            s.any[i] = take(any[i]);
            s.alone[i] = take(alone[i]);
        }
        return s;
    }
    void NotePlan(ComputeSidesReason reason) noexcept {
        if (reason == ComputeSidesReason::Split) {
            split.fetch_add(1, std::memory_order_relaxed);
        } else if (reason == ComputeSidesReason::TexelBuffers) {
            joint_texel.fetch_add(1, std::memory_order_relaxed);
        }
    }
    void NoteDispatch(std::uint32_t refusals) noexcept {
        dispatches.fetch_add(1, std::memory_order_relaxed);
        if (refusals == 0) {
            would_post.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        const bool single = std::has_single_bit(refusals);
        for (std::size_t i = 0; i < DispatchRefusalCount; ++i) {
            if ((refusals >> i & 1u) != 0) {
                any[i].fetch_add(1, std::memory_order_relaxed);
                if (single) {
                    alone[i].fetch_add(1, std::memory_order_relaxed);
                }
            }
        }
    }
};
inline ComputeSidesCounters compute_sides_counters;

/// The "Compute sides" line (printed while compute_sides=split).
[[nodiscard]] inline std::string FormatComputeSides(const ComputeSidesCounters::Snapshot& s, double seconds) {
    using ShaderBuildStats::Fixed;
    const auto per_s = [seconds](std::uint64_t count) {
        return Fixed(seconds > 0.0 ? static_cast<double>(count) / seconds : 0.0, 0) + "/s";
    };
    std::string line = "Compute sides (docs/critical-path-study.md 10.141 DC1, compute_sides=split): split " +
                       per_s(s.split) + ", joint for texel buffers " + per_s(s.joint_texel) +
                       "; DC3 census: dispatches " + per_s(s.dispatches) + ", would post " + per_s(s.would_post) +
                       "; refused by (any / alone):";
    for (std::size_t i = 0; i < DispatchRefusalCount; ++i) {
        line += std::string{i == 0 ? " " : ", "} + DispatchRefusalNames[i] + " " + per_s(s.any[i]) + " / " +
                per_s(s.alone[i]);
    }
    return line + "; not counted: a written image's TIC unreadable";
}

/// docs/critical-path-study.md 10.153 DC3 (policy posted_dispatch; Core::Policy::PostedDispatch has the same values): a
/// direct compute dispatch posted to the render thread (render_thread=on, compute_sides=split). E keeps the capture of the
/// handle words, the buffer half (its commands detached in two segments, before and after the dispatch) and the marks; R
/// plays the segment before, the texture half, the bind and the dispatch, then the segment after.
enum class PostedDispatchMode : std::uint8_t { Off = 0, On = 1 };

/// Why a dispatch takes the path of before (R caught up at the entry, everything recorded on E), in the order asked.
enum class DispatchPostRefusal : std::uint8_t {
    Posted = 0,        ///< none: posted
    Policy,            ///< posted_dispatch=off
    Sides,             ///< compute_sides is not split
    RenderView,        ///< not E with the render thread on, or no view engine attached
    Diagnostic,        ///< the posted draw's diagnostic set
    BufferSync,        ///< GPU fence behavior Accurate (the buffer half would wait for buffer writes)
    Indirect,          ///< the grid in GPU memory: an indirect address or a list slot (DC4)
    PipelineNotBuilt,  ///< no pipeline, or its asynchronous build not finished
    TexelBuffers,      ///< texture or image buffer descriptors (their binds take the texture half's views; DC4)
    GridLimit,         ///< the grid past the device's limits (the path of before counts it and records nothing)
    WrittenImageTable, ///< a written image's TIC entry past the pool, unreadable, or its pages not named in a stable map
    Count,
};
inline constexpr std::size_t DispatchPostRefusalCount = static_cast<std::size_t>(DispatchPostRefusal::Count);
inline constexpr std::array<const char*, DispatchPostRefusalCount> DispatchPostRefusalNames{
    "posted", "policy", "sides", "render view", "diagnostic", "buffer sync", "indirect", "pipeline not built",
    "texel buffers", "grid limit", "written image table",
};

/// What E knows of a dispatch before it posts it. A fact not known yet (before the pipeline lookup) keeps its default, the
/// answer that does not refuse; the whole set is asked again once it is known.
struct DispatchPostFacts {
    PostedDispatchMode mode{PostedDispatchMode::Off};
    bool split_sides{};
    bool view_ready{};
    bool diagnostic{};
    bool buffer_sync{};
    bool indirect{};
    bool pipeline_ready{true};
    bool texel_buffers{};
    bool grid_in_limits{true};
    bool written_images_named{true};
};

[[nodiscard]] constexpr DispatchPostRefusal DecideDispatchPost(const DispatchPostFacts& f) noexcept {
    if (f.mode != PostedDispatchMode::On) {
        return DispatchPostRefusal::Policy;
    }
    if (!f.split_sides) {
        return DispatchPostRefusal::Sides;
    }
    if (!f.view_ready) {
        return DispatchPostRefusal::RenderView;
    }
    if (f.diagnostic) {
        return DispatchPostRefusal::Diagnostic;
    }
    if (f.buffer_sync) {
        return DispatchPostRefusal::BufferSync;
    }
    if (f.indirect) {
        return DispatchPostRefusal::Indirect;
    }
    if (!f.pipeline_ready) {
        return DispatchPostRefusal::PipelineNotBuilt;
    }
    if (f.texel_buffers) {
        return DispatchPostRefusal::TexelBuffers;
    }
    if (!f.grid_in_limits) {
        return DispatchPostRefusal::GridLimit;
    }
    if (!f.written_images_named) {
        return DispatchPostRefusal::WrittenImageTable;
    }
    return DispatchPostRefusal::Posted;
}

/// DC3: the address of TIC entry `index` in the compute tables, or none past the pool's limit (the texture cache binds the
/// null view there, so the image cannot be named and the dispatch takes the path of before). Entries are 32 bytes.
[[nodiscard]] constexpr std::optional<std::uint64_t> ComputeTicEntryAddress(const ComputeTables& tables,
                                                                            std::uint32_t index) noexcept {
    if (index > tables.tic_limit) {
        return std::nullopt;
    }
    return tables.tic_address + std::uint64_t{index} * 32;
}

/// DC3-F1 (docs/critical-path-study.md 10.172 item 1): the pages of `page_bits` a range spans, partial ones included (the
/// size of a posted dispatch's marking: each written image's range is marked page by page). An empty range spans none.
[[nodiscard]] constexpr std::uint64_t PagesSpanned(std::uint64_t address, std::uint64_t size,
                                                   std::uint64_t page_bits) noexcept {
    if (size == 0) {
        return 0;
    }
    return ((address + size - 1) >> page_bits) - (address >> page_bits) + 1;
}

/// DC3-B4 (10.147): the pools a posted dispatch reads on R, TIC then TSC, each as the texture cache synchronizes it (the TSC
/// with the TIC's limit under linked_tsc, as ComputeTables carries it): `note(address, limit)` for each, at the post, so
/// that the pages join the guarded pools (the 3D's pools.Note) with this packet as their last use.
template <class Note>
void ForEachComputePool(const ComputeTables& tables, Note&& note) {
    note(tables.tic_address, tables.tic_limit);
    note(tables.tsc_address, tables.tsc_limit);
}

/// docs/critical-path-study.md 10.168 item 2 (option A): what E still records once a posted dispatch is posted. The copies
/// of the list pages its storage wrote and the early downloads pending after its buffer half must enter the scheduler after
/// the dispatch's commands, so E catches R up (no lock held) and records them as the path of before does. Goes when SB2 and
/// SB3 carry the download lots by position (10.152).
enum class DispatchCatchUp : std::uint8_t { None = 0, ListCopies, EarlyDownloads, Both };

[[nodiscard]] constexpr DispatchCatchUp DecideDispatchCatchUp(bool list_copies_pending, bool early_pending) noexcept {
    if (list_copies_pending && early_pending) {
        return DispatchCatchUp::Both;
    }
    if (list_copies_pending) {
        return DispatchCatchUp::ListCopies;
    }
    if (early_pending) {
        return DispatchCatchUp::EarlyDownloads;
    }
    return DispatchCatchUp::None;
}

/// DC3-B2 (10.142): E's two segments of a posted dispatch, each in a command scope of its own detached into the slot, both
/// inside the caller's prepare gate and SetDeferRetireWaits (so that one tick limit covers the life of every VkBuffer the
/// commands name). `before`: the buffer half; `after`: the scatter of written grouped storage. Each segment is detached even
/// when it throws (its scope's commands belong to the packet); the second does not run after a throw.
template <class Before, class DetachBefore, class After, class DetachAfter>
void PreparePostedDispatch(Before&& before, DetachBefore&& detach_before, After&& after, DetachAfter&& detach_after) {
    {
        SCOPE_EXIT {
            detach_before();
        };
        before();
    }
    {
        SCOPE_EXIT {
            detach_after();
        };
        after();
    }
}

/// R's play of a posted dispatch, in this order (10.141 DC3): the carried operations, E's segment before, the texture half
/// (false: the dispatch is not recorded, `failed` counts it), the barrier and the dispatch, E's segment after (the scatter
/// copies the dispatch's writes back; recorded whatever the texture half answered, since E's runtime already counts on it),
/// and only then the packet's cap.
template <class Carry, class Before, class Textures, class Dispatch, class Failed, class After, class Done>
void PlayPostedDispatch(Carry&& carry, Before&& before, Textures&& textures, Dispatch&& dispatch, Failed&& failed,
                        After&& after, Done&& done) {
    carry();
    before();
    if (textures()) {
        dispatch();
    } else {
        failed();
    }
    after();
    done();
}

/// posted_dispatch=on, the counters of the "Posted dispatch" line. Written by E (decisions, catch-ups, waits, marks) and by R
/// (play failures), relaxed; taken by the report every window.
struct PostedDispatchCounters {
    std::array<std::atomic<std::uint64_t>, DispatchPostRefusalCount> decided{}; ///< by answer (Posted: posted)
    std::atomic<std::uint64_t> catch_up_list{};   ///< option A: posted, then R caught up for list page copies only
    std::atomic<std::uint64_t> catch_up_early{};  ///< ... for early downloads only
    std::atomic<std::uint64_t> catch_up_both{};   ///< ... for both
    std::atomic<std::uint64_t> slot_waits{};      ///< E waited for a free slot (R had not played it: a real wait)
    std::atomic<std::uint64_t> room_catch_ups{};  ///< E caught R up for descriptor room before the half
    std::atomic<std::uint64_t> written_images{};  ///< written images whose pages E marked at a post
    std::atomic<std::uint64_t> null_entries{};    ///< written image entries the cache binds the null view for: not marked
    std::atomic<std::uint64_t> marked_pages{};    ///< device pages of the written images' ranges E marked (DC3-F1)
    std::atomic<std::uint64_t> marking_ticks{};   ///< Stamp ticks E spent reading entries and marking (statistics on)
    std::atomic<std::uint64_t> e_half_failed{};   ///< E's half threw (posted with its commands only, then rethrown)
    std::atomic<std::uint64_t> play_failed{};     ///< R's texture half failed: the dispatch was not recorded
    std::atomic<std::uint64_t> native_failures{}; ///< ... of them in native mode (handed to E through native_failures)
    std::atomic<std::uint64_t> replayed_early{};  ///< forced replays inside E's half (must be 0: nothing records direct)

    struct Snapshot {
        std::array<std::uint64_t, DispatchPostRefusalCount> decided{};
        std::uint64_t catch_up_list{}, catch_up_early{}, catch_up_both{}, slot_waits{}, room_catch_ups{},
            written_images{}, null_entries{}, marked_pages{}, marking_ticks{}, e_half_failed{}, play_failed{}, native_failures{}, replayed_early{};
    };
    [[nodiscard]] Snapshot Take() {
        const auto take = [](std::atomic<std::uint64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
        Snapshot s;
        for (std::size_t i = 0; i < DispatchPostRefusalCount; ++i) {
            s.decided[i] = take(decided[i]);
        }
        s.catch_up_list = take(catch_up_list);
        s.catch_up_early = take(catch_up_early);
        s.catch_up_both = take(catch_up_both);
        s.slot_waits = take(slot_waits);
        s.room_catch_ups = take(room_catch_ups);
        s.written_images = take(written_images);
        s.null_entries = take(null_entries);
        s.marked_pages = take(marked_pages);
        s.marking_ticks = take(marking_ticks);
        s.e_half_failed = take(e_half_failed);
        s.play_failed = take(play_failed);
        s.native_failures = take(native_failures);
        s.replayed_early = take(replayed_early);
        return s;
    }
    static void Add(std::atomic<std::uint64_t>& counter, std::uint64_t value) noexcept {
        counter.fetch_add(value, std::memory_order_relaxed);
    }
    void NoteDecision(DispatchPostRefusal answer) noexcept {
        Add(decided[static_cast<std::size_t>(answer)], 1);
    }
    void NoteCatchUp(DispatchCatchUp reason) noexcept {
        switch (reason) {
        case DispatchCatchUp::None:
            break;
        case DispatchCatchUp::ListCopies:
            Add(catch_up_list, 1);
            break;
        case DispatchCatchUp::EarlyDownloads:
            Add(catch_up_early, 1);
            break;
        case DispatchCatchUp::Both:
            Add(catch_up_both, 1);
            break;
        }
    }
};
inline PostedDispatchCounters posted_dispatch_counters;

/// The "Posted dispatch" line (printed while posted_dispatch=on). `dispatch_images`: the images R registered while it
/// played posted dispatches (process; the declared leftover of 10.147 DC3-B4, render_pages.h). Its alarm (the caller's) is
/// a forced replay inside E's half. `ticks_per_us`: Stamp's calibration (0: the marking time reads 0).
[[nodiscard]] inline std::string FormatPostedDispatch(const PostedDispatchCounters::Snapshot& s,
                                                      std::uint64_t dispatch_images, double seconds,
                                                      double ticks_per_us) {
    using ShaderBuildStats::Fixed;
    const auto per_s = [seconds](std::uint64_t count) {
        return Fixed(seconds > 0.0 ? static_cast<double>(count) / seconds : 0.0, 0) + "/s";
    };
    const auto ms_per_s = [seconds, ticks_per_us](std::uint64_t ticks) {
        return Fixed(seconds > 0.0 && ticks_per_us > 0.0 ? static_cast<double>(ticks) / ticks_per_us / 1000.0 / seconds
                                                         : 0.0,
                     2) +
               " ms/s";
    };
    std::string line = "Posted dispatch (docs/critical-path-study.md 10.153 DC3, posted_dispatch=on): posted " +
                       per_s(s.decided[static_cast<std::size_t>(DispatchPostRefusal::Posted)]) + "; path of before by:";
    for (std::size_t i = 1; i < DispatchPostRefusalCount; ++i) {
        line += std::string{i == 1 ? " " : ", "} + DispatchPostRefusalNames[i] + " " + per_s(s.decided[i]);
    }
    return line + "; caught up after the post (option A): list copies " + per_s(s.catch_up_list) +
           ", early downloads " + per_s(s.catch_up_early) + ", both " + per_s(s.catch_up_both) + "; slot waits " +
           per_s(s.slot_waits) + ", descriptor room catch-ups " + per_s(s.room_catch_ups) + "; written images marked " +
           per_s(s.written_images) + " (null view entries, not marked, " + per_s(s.null_entries) +
           "), pages marked " + per_s(s.marked_pages) + ", marking " +
           ms_per_s(s.marking_ticks) + "; E half failed " + per_s(s.e_half_failed) + ", render half failed " +
           per_s(s.play_failed) + " (native " + per_s(s.native_failures) + "); replayed early " +
           per_s(s.replayed_early) + " (must be 0); images registered on the render thread in a dispatch (process) " +
           std::to_string(dispatch_images);
}

/// PD2-E5-D1 (docs/draw-path-plan.md 32.20 item 5), statistics only: whether a draw is an OCCL_LEAN candidate, a draw that
/// writes no color and whose fragment stage has no other effect (the pipeline's IsFragmentOcclLeanEligible): an occlusion
/// pass. `rt_active[i]`: target i is bound and has a format; `color_masks[i]`: its R, G, B, A write bits (bit 0..3); with
/// `color_mask_common` target 0's mask applies to all. No alpha-to-coverage and no alpha test, which read the shader's
/// alpha. Counted to decide whether a lean variant is worth building; no behavior depends on it.
[[nodiscard]] constexpr bool IsOcclLeanDraw(bool fragment_eligible, bool alpha_to_coverage, bool alpha_test,
                                            bool color_mask_common, std::uint32_t rt_count,
                                            const std::array<bool, 8>& rt_active,
                                            const std::array<std::uint8_t, 8>& color_masks) noexcept {
    if (!fragment_eligible || alpha_to_coverage || alpha_test) {
        return false;
    }
    const std::uint32_t count = rt_count < 8 ? rt_count : 8;
    for (std::uint32_t i = 0; i < count; ++i) {
        if (!rt_active[i]) {
            continue;
        }
        if ((color_mask_common ? color_masks[0] : color_masks[i]) != 0) {
            return false;
        }
    }
    return true;
}

/// PD2-E5-B2 (docs/draw-path-plan.md 32.3): the samples counter's room as E saw it with R caught up (the Vulkan query
/// cache's SamplesStreamer: its ledger and its banks). Its Drain signals a fence, which commits on the buffer cache: that
/// stays E's, with R stopped. Room left before each limit the counter drains at.
/// L4-1 (docs/draw-path-plan.md 32.49, 32.53): the guest region a report's value is written to.
struct SampleRegion {
    std::uint64_t address{};
    std::uint64_t width{};
};
inline constexpr std::size_t MaxSampleRegions = 64;
struct SamplesPressure {
    std::size_t packets{};   ///< packets the ring can still seal (MaxPackets - in flight, retired ones not counted)
    std::size_t slices{};    ///< steps the open tail can still take (MaxSlices - its steps)
    std::size_t reports{};   ///< reports the open tail can still register (MaxReports - its reports)
    std::size_t bank_slots{};///< query slots before a bank that is not free yet (the drain of PrepareCounter)
    /// L4-1: the regions of the open tail's reports (the first MaxSampleRegions), when asked for (`regions_known`);
    /// `regions_overflow`: the tail had more.
    std::array<SampleRegion, MaxSampleRegions> regions{};
    std::size_t region_count{};
    bool regions_known{};
    bool regions_overflow{};
    /// EDEN_SAMPLES_UNIFORM_ALIGN (experiment): every region of the tail (all of them, past MaxSampleRegions too) is
    /// naturally aligned to one power-of-two width. Such intervals are either identical or disjoint, so none crosses.
    /// `uniform_from_notes`: computed by NoteRegion over the whole tail; otherwise Refresh derives it from `regions`.
    bool uniform_from_notes{};
    bool uniform_aligned{true};
    std::uint64_t uniform_width{};
    /// PD2-SYNC-DIRTY (BC1-TRAP-4): the open tail holds a report / its last step is a zeroing (the Ledger's own answers), so
    /// a reset's outcome (Discard, AlreadyZero, Zeroed) is predicted exactly.
    bool tail_has_report{};
    bool last_is_zeroing{};
    /// PD2-SYNC-DIRTY (BC1-B3, 32.67): the streamer's count of ledger mutations made outside a posted packet, as read when
    /// this room was taken. A different count later means something moved the ledger behind the budget's back.
    std::uint64_t unbudgeted_mutations{};

    [[nodiscard]] static constexpr bool NaturallyAligned(std::uint64_t address, std::uint64_t width) noexcept {
        return width != 0 && std::has_single_bit(width) && (address & (width - 1)) == 0 &&
               address <= (std::numeric_limits<std::uint64_t>::max)() - width;
    }
    /// Adds [address, address + width) to the superset once (L4-D15) and keeps the uniform alignment facts.
    void NoteRegion(std::uint64_t address, std::uint64_t width) noexcept {
        if (uniform_aligned) {
            if (!NaturallyAligned(address, width)) {
                uniform_aligned = false;
            } else if (uniform_width == 0) {
                uniform_width = width;
            } else if (width != uniform_width) {
                uniform_aligned = false;
            }
        }
        if (regions_overflow) {
            return; // the kept regions are already a partial list: nothing to add
        }
        for (std::size_t i = 0; i < region_count; ++i) {
            if (regions[i].address == address && regions[i].width == width) {
                return;
            }
        }
        if (region_count < MaxSampleRegions) {
            regions[region_count++] = {address, width};
        } else {
            regions_overflow = true;
        }
    }
};

/// PD2-E5-B2/B3/B4': what E may still post that reaches the samples counter on R without it ever draining or sealing
/// there. Refreshed at each catch-up (R stopped: the counter's real room); every packet posted after takes its worst case
/// off it. A posted draw or clear takes one step and one slot (it may start a slice); a report one packet (a seal when
/// the tail crosses or is full) and one report; a reset one step (its zeroing). Every kind is posted only with strict
/// room (more than Margin left of each thing it takes, a draw and a clear also of packets): R's PrepareCounter then
/// never drains for a full ring and never seals for a full tail, so no draw or clear spends a packet a report reserved.
/// Otherwise false and the caller catches R up and runs it on E (a draw is lent). Conservative: retirements and seals
/// while R plays are not given back until the next refresh.
///
/// L4-1 (docs/draw-path-plan.md 32.49, 32.53, 32.57): the invariant of 32.7 stays (slices, reports and bank slots are
/// spent and refused as before, so draw, clear and reset never seal on R and the tail never fills there). What changes is
/// when a report spends a packet: only when it may cross, without being identical, a region of the SUPERSET of the tail
/// (the regions of the tail at the refresh plus every report posted since; nothing is taken out at a seal). Crossing the
/// real tail implies crossing the superset, so every real seal was paid for. Regions not known (a refresh without them),
/// or more than MaxSampleRegions: every report spends a packet, as before. And the room is refreshed whenever R is caught
/// up (RefreshIfCaughtUp), not only at a catch-up.
class SamplesPostBudget {
public:
    static constexpr std::size_t Margin = 1;

    void Refresh(const SamplesPressure& pressure) {
        // Copy scalars and only the active prefix of `regions` (often 0 entries under uniform alignment).
        room.packets = pressure.packets;
        room.slices = pressure.slices;
        room.reports = pressure.reports;
        room.bank_slots = pressure.bank_slots;
        room.region_count = pressure.region_count;
        for (std::size_t i = 0; i < pressure.region_count; ++i) {
            room.regions[i] = pressure.regions[i];
        }
        room.regions_known = pressure.regions_known;
        room.regions_overflow = pressure.regions_overflow;
        room.uniform_from_notes = pressure.uniform_from_notes;
        room.uniform_aligned = pressure.uniform_aligned;
        room.uniform_width = pressure.uniform_width;
        room.tail_has_report = pressure.tail_has_report;
        room.last_is_zeroing = pressure.last_is_zeroing;
        room.unbudgeted_mutations = pressure.unbudgeted_mutations;
        FinalizeRefresh();
    }
    template <class Pressure>
    void RefreshFrom(Pressure&& pressure) {
        if constexpr (requires { pressure(room, true); }) {
            // Fill `room` directly in place to avoid zero-initializing and copying the 1 KiB `regions` array.
            pressure(room, true);
            FinalizeRefresh();
        } else {
            Refresh(pressure(true));
        }
    }
    void FinalizeRefresh() noexcept {
        if (!room.uniform_from_notes) {
            // A room built without NoteRegion (tests, older callers): derive the facts from the kept regions; with an
            // overflow the unkept ones are unknown, so no uniformity is claimed.
            room.uniform_aligned = room.regions_known && !room.regions_overflow;
            room.uniform_width = 0;
            for (std::size_t i = 0; i < room.region_count && room.uniform_aligned; ++i) {
                const SampleRegion& region = room.regions[i];
                if (!SamplesPressure::NaturallyAligned(region.address, region.width) ||
                    (room.uniform_width != 0 && region.width != room.uniform_width)) {
                    room.uniform_aligned = false;
                } else {
                    room.uniform_width = region.width;
                }
            }
        }
        valid = true;
        needs_refresh = false;
    }
    /// PD2-SYNC-DIRTY: R was just caught up (a catch-up entry, a carried drain): the next reservation re-reads the counter.
    void MarkCaughtUp() noexcept {
        valid = true;
        needs_refresh = true;
    }
    [[nodiscard]] bool NeedsRefresh() const noexcept {
        return needs_refresh;
    }
    /// PD2-SYNC-DIRTY (BC1-TRAP-3, BC1-B3, BC1-D9): the one place the room is re-read. Only when the budget is valid (a
    /// startup or a bind keeps it invalid until a catch-up). With R caught up: when a catch-up asked for it, or when the
    /// streamer's count of ledger mutations made outside a posted packet is not the one the room was taken with (the front's
    /// fence, a drain on E, a lent body: nothing the budget paid for). With R behind that second case cannot be read: it
    /// raises `needs_refresh`, so every reservation refuses (conservatively) until the next catch-up. `pressure(true)`
    /// reads the counter with R idle and with the regions.
    template <class Pressure>
    void RefreshIfNeeded(bool caught_up, std::uint64_t unbudgeted_mutations, Pressure&& pressure) {
        if (!valid) {
            return;
        }
        const bool foreign = unbudgeted_mutations != room.unbudgeted_mutations;
        if (!caught_up) {
            needs_refresh = needs_refresh || foreign;
            return;
        }
        if (needs_refresh || foreign) {
            RefreshFrom(pressure);
        }
    }
    /// The forms the rasterizer uses. The room is re-read only on demand (RefreshIfNeeded), or when the reservation would
    /// fail (a limit R retired may have given back) or, for a report, would spend a packet: `room` stays a strict lower
    /// bound of the Ledger's real room because every mutation the budget did not pay for raises the count above.
    template <class Pressure>
    [[nodiscard]] bool TryReserveClear(bool caught_up, std::uint64_t unbudgeted_mutations, Pressure&& pressure) {
        return TryReserveStepWith(caught_up, unbudgeted_mutations, pressure);
    }
    template <class Pressure>
    [[nodiscard]] bool TryReserveDraw(bool caught_up, std::uint64_t unbudgeted_mutations, Pressure&& pressure) {
        return TryReserveStepWith(caught_up, unbudgeted_mutations, pressure);
    }
    /// BC1-TRAP-4, BC1-D8: a reset is predicted by what the Ledger will do with it (ResetTail): `!tail_has_report` discards
    /// the tail (slices back to 0, so `room.slices` goes UP to MaxSlices: the only place a limit grows, exact because
    /// `tail_has_report` is a superset of the real one while the unbudgeted count holds), `last_is_zeroing` is a no-op and
    /// costs no step, anything else takes one step. `last_is_zeroing` falls to false at a report and a step in the room
    /// while the real one does not at a report (Ledger::AddReport leaves it): conservative, the next refresh corrects it.
    template <class Pressure>
    [[nodiscard]] bool TryReserveReset(bool caught_up, std::uint64_t unbudgeted_mutations, Pressure&& pressure) {
        RefreshIfNeeded(caught_up, unbudgeted_mutations, pressure);
        if (ResetWouldFail() && valid && caught_up) {
            RefreshFrom(pressure);
        }
        return TryReserveReset();
    }
    template <class Pressure>
    [[nodiscard]] bool TryReserveQuery(std::uint64_t address, std::uint64_t width, bool caught_up,
                                       std::uint64_t unbudgeted_mutations, Pressure&& pressure) {
        RefreshIfNeeded(caught_up, unbudgeted_mutations, pressure);
        if ((QueryWouldFail() || MaySeal(address, width)) && valid && caught_up) {
            RefreshFrom(pressure);
        }
        return TryReserveQuery(address, width);
    }
    template <class Pressure>
    [[nodiscard]] bool TryReserveWfi(bool caught_up, std::uint64_t unbudgeted_mutations, Pressure&& pressure) {
        RefreshIfNeeded(caught_up, unbudgeted_mutations, pressure);
        if (!TryReserveWfi() && valid && caught_up) {
            RefreshFrom(pressure);
        }
        return TryReserveWfi();
    }

    [[nodiscard]] bool TryReserveWfi() const noexcept {
        return valid && !needs_refresh && room.packets > Margin;
    }

    /// Debt from this WFI is visible to later admissions only after its slot is published.
    void CommitWfi() noexcept {
        if (room.tail_has_report) {
            --room.packets;
            room.tail_has_report = false;
        }
    }

    /// A path that cannot see the counter (startup, a channel bind): nothing is posted until the next refresh.
    void Invalidate() {
        valid = false;
    }
    /// docs/critical-path-study.md 10.37.2 item 2 (E2-2b, e2_samples_budget=e2-2, never with EDEN_QUERY_SEGMENT_VALUES=1):
    /// at a tail's limit of steps (a step or a reset's zeroing) or of reports, instead of refusing, the budget pays one
    /// packet and gives the limit back whole; R then seals there (SealOnRenderIsDefect lets slices, reset and full). It
    /// keeps the reports, the regions and `tail_has_report` (a superset). The real tail seals one step (one report) after
    /// the budget paid at the latest, and each later one at most every MaxSlices (MaxReports) while the budget pays every
    /// MaxSlices - 1 (MaxReports - 1): the seals on R never outnumber the packets paid, so the ring keeps a free slot and
    /// R never drains. Set once, before anything is posted. Off: every limit refuses as before.
    void SetRecharge(bool on) noexcept {
        recharge = on;
    }
    /// EDEN_SAMPLES_UNIFORM_ALIGN (experiment): a naturally aligned report of the tail's one power-of-two width never
    /// seals, even past MaxSampleRegions. Set once, before anything is posted.
    void SetUniformAlign(bool on) noexcept {
        uniform_align = on;
    }
    [[nodiscard]] bool Recharging() const noexcept {
        return recharge;
    }
    /// The packets paid by a recharge so far (E's; the statistics count them in E2SamplesBudget::counters).
    [[nodiscard]] std::uint64_t RechargedSlices() const noexcept {
        return recharged_slices;
    }
    [[nodiscard]] std::uint64_t RechargedReports() const noexcept {
        return recharged_reports;
    }
    [[nodiscard]] bool TryReserveClear() {
        return TryReserveStep();
    }
    /// A draw's PrepareCounter on R (PD2-E5-B3/B4'): same room as a clear.
    [[nodiscard]] bool TryReserveDraw() {
        return TryReserveStep();
    }
    /// A report of [address, address + width): a packet only when it may seal (it may cross the superset, or the regions
    /// are not known); one report always. The region is added to the superset once (L4-D15).
    [[nodiscard]] bool TryReserveQuery(std::uint64_t address, std::uint64_t width) {
        RechargeReports();
        if (QueryWouldFail()) {
            return false;
        }
        last_query_spent_packet = MaySeal(address, width);
        if (last_query_spent_packet) {
            --room.packets;
        }
        --room.reports;
        room.tail_has_report = true;
        room.last_is_zeroing = false;
        room.NoteRegion(address, width);
        return true;
    }
    [[nodiscard]] bool TryReserveReset() {
        if (!valid || needs_refresh || room.packets <= Margin) {
            return false;
        }
        if (!room.tail_has_report) {
            room.slices = Samples::MaxSlices; // Discard: the Ledger starts its tail again
            room.last_is_zeroing = false;
            return true;
        }
        if (room.last_is_zeroing) {
            return true; // AlreadyZero: no step
        }
        RechargeSlices(); // E2-2b: a zeroing on a full tail seals it on R (ResetTail), paid here
        if (room.slices <= Margin) {
            return false;
        }
        --room.slices;
        room.last_is_zeroing = true;
        return true;
    }
    [[nodiscard]] const SamplesPressure& Room() const {
        return room;
    }
    /// Whether the last accepted report spent a packet (it may seal); counted otherwise as `samples_reports_no_packet`.
    [[nodiscard]] bool LastQuerySpentPacket() const noexcept {
        return last_query_spent_packet;
    }

private:
    [[nodiscard]] bool HasStepRoom() const {
        return valid && !needs_refresh && room.packets > Margin && room.slices > Margin && room.bank_slots > Margin;
    }
    [[nodiscard]] bool ResetWouldFail() const {
        return !valid || needs_refresh || room.packets <= Margin ||
               (room.tail_has_report && !room.last_is_zeroing && room.slices <= Margin);
    }
    [[nodiscard]] bool QueryWouldFail() const {
        return !valid || needs_refresh || room.packets <= Margin || room.reports <= Margin;
    }
    /// Whether a report here may seal the tail: regions unknown, more than kept, or one that crosses without being
    /// identical (the superset).
    [[nodiscard]] bool MaySeal(std::uint64_t address, std::uint64_t width) const {
        if (!room.regions_known) {
            return true;
        }
        if (uniform_align && room.uniform_aligned && (room.uniform_width == 0 || room.uniform_width == width) &&
            SamplesPressure::NaturallyAligned(address, width)) {
            return false; // naturally aligned intervals of one power-of-two width are identical or disjoint
        }
        return room.regions_overflow || MayCross(address, width);
    }
    [[nodiscard]] bool HasRegion(std::uint64_t address, std::uint64_t width) const {
        for (std::size_t i = 0; i < room.region_count; ++i) {
            if (room.regions[i].address == address && room.regions[i].width == width) {
                return true;
            }
        }
        return false;
    }
    [[nodiscard]] bool MayCross(std::uint64_t address, std::uint64_t width) const {
        for (std::size_t i = 0; i < room.region_count; ++i) {
            const SampleRegion& region = room.regions[i];
            const bool overlaps = region.address < address + width && address < region.address + region.width;
            const bool same = region.address == address && region.width == width;
            if (overlaps && !same) {
                return true;
            }
        }
        return false;
    }
    template <class Pressure>
    [[nodiscard]] bool TryReserveStepWith(bool caught_up, std::uint64_t unbudgeted_mutations, Pressure&& pressure) {
        RefreshIfNeeded(caught_up, unbudgeted_mutations, pressure);
        if (!HasStepRoom() && valid && caught_up) {
            RefreshFrom(pressure); // R retired packets or banks since: the limit may have grown back
        }
        return TryReserveStep();
    }
    [[nodiscard]] bool TryReserveStep() {
        RechargeSlices();
        if (!HasStepRoom()) {
            return false;
        }
        --room.slices;
        --room.bank_slots;
        room.last_is_zeroing = false;
        return true;
    }
    /// E2-2b: one packet for a whole tail of steps, with strict room left for the step itself (more than Margin packets
    /// after the payment) and a bank slot for it.
    void RechargeSlices() {
        if (!recharge || !valid || needs_refresh || room.slices > Margin || room.packets <= Margin + 1 ||
            room.bank_slots <= Margin) {
            return;
        }
        --room.packets;
        room.slices = Samples::MaxSlices;
        ++recharged_slices;
        E2SamplesBudget::Counters::Add(E2SamplesBudget::counters.recharged_slices, 1);
    }
    /// E2-2b: one packet for a whole tail of reports (a report takes no bank slot); the report may still spend its own
    /// packet for a crossing after it.
    void RechargeReports() {
        if (!recharge || !valid || needs_refresh || room.reports > Margin || room.packets <= Margin + 1) {
            return;
        }
        --room.packets;
        room.reports = Samples::MaxReports;
        ++recharged_reports;
        E2SamplesBudget::Counters::Add(E2SamplesBudget::counters.recharged_reports, 1);
    }
    SamplesPressure room{};
    bool valid{};
    bool needs_refresh{};
    bool last_query_spent_packet{true};
    bool recharge{};
    bool uniform_align{};
    std::uint64_t recharged_slices{};
    std::uint64_t recharged_reports{};
};

// ---------------------------------------------------------------------------------------------------------------------
// Conditional rendering (docs/draw-path-plan.md 32.11, PD2-E5-A1/A2).

/// What the render-enable registers ask of AccelerateConditionalRendering. The raw register values (Maxwell3D's
/// RenderEnable::Override, and Mode / the query cache's ComparisonMode): this header knows no engine.
enum class AcrKind : std::uint8_t { Override, True, False, Conditional, CompareValues, Unknown };

inline constexpr std::uint32_t AcrUseRenderEnable = 0; ///< RenderEnable::Override::UseRenderEnable
inline constexpr std::uint32_t AcrModeFalse = 0;
inline constexpr std::uint32_t AcrModeTrue = 1;
inline constexpr std::uint32_t AcrModeConditional = 2;
inline constexpr std::uint32_t AcrModeIfEqual = 3;
inline constexpr std::uint32_t AcrModeIfNotEqual = 4;

[[nodiscard]] constexpr AcrKind ClassifyAcrKind(std::uint32_t override_mode, std::uint32_t render_mode) {
    if (override_mode != AcrUseRenderEnable) {
        return AcrKind::Override;
    }
    switch (render_mode) {
    case AcrModeTrue:
        return AcrKind::True;
    case AcrModeFalse:
        return AcrKind::False;
    case AcrModeConditional:
        return AcrKind::Conditional;
    case AcrModeIfEqual:
    case AcrModeIfNotEqual:
        return AcrKind::CompareValues;
    default:
        return AcrKind::Unknown;
    }
}

/// PD2-E5-A2: how AccelerateConditionalRendering answers. A register state that is not conditional (an override, or the
/// True and False modes) only ends a conditional-rendering region the host may have open and answers false: it reads no
/// query and no guest memory, so E need not wait for R. SlowCatchUp: the conditional modes and any mode this header does
/// not know (the slow path's own default answers false without ending, so `hcr_may_be_active` stays set for it).
/// FastSkipNoOp: nothing can be open, return false at once. FastPostEnd: an open region is possible, post its End to R in
/// stream order (hcr_may_be_active can be true with nothing open: the End is then harmless).
enum class AcrPath : std::uint8_t { SlowCatchUp, FastSkipNoOp, FastPostEnd };

[[nodiscard]] constexpr AcrPath ClassifyAcr(std::uint32_t override_mode, std::uint32_t render_mode,
                                            bool hcr_may_be_active) {
    switch (ClassifyAcrKind(override_mode, render_mode)) {
    case AcrKind::Override:
    case AcrKind::True:
    case AcrKind::False:
        return hcr_may_be_active ? AcrPath::FastPostEnd : AcrPath::FastSkipNoOp;
    case AcrKind::Conditional:
    case AcrKind::CompareValues:
    case AcrKind::Unknown:
        break;
    }
    return AcrPath::SlowCatchUp;
}

/// The conservative `hcr_may_be_active` after the slow path ran: what it answered, or an unknown mode (which answers false
/// without ending a region that may be open).
[[nodiscard]] constexpr bool HcrMayBeActiveAfterSlow(std::uint32_t override_mode, std::uint32_t render_mode,
                                                     bool answered_active) {
    return answered_active || ClassifyAcrKind(override_mode, render_mode) == AcrKind::Unknown;
}

/// L4-1 (docs/draw-path-plan.md 32.53, 32.57 L4-D10): why the samples counter sealed its tail (the streamer's Checkpoint
/// sites): a report crossing a region of the tail, the tail's reports full, its steps full (PrepareCounter), a reset with
/// a full tail, and the rest (a synchronization's Presync, a bank's seal). On R, only `cross` is possible; the others are
/// 0 by the budget's contract and are logged when they happen.
enum class SealCause : std::uint8_t { Cross, Full, Slices, Reset, Other, Sync, Count };
inline constexpr std::array<const char*, 6> SealCauseNames{"cross", "full", "slices", "reset", "other", "sync"};
static_assert(SealCauseNames.size() == static_cast<std::size_t>(SealCause::Count));
/// Whether a seal of this cause inside a posted packet breaks the contract (it is logged). `seals_paid`: E2-2b in effect
/// (E2SamplesBudget::seals_paid, docs/critical-path-study.md 10.37.2): a seal at a tail's limit of steps (a step or a
/// reset) or of reports was paid by the budget; any other cause still breaks it.
[[nodiscard]] constexpr bool SealOnRenderIsDefect(SealCause cause, bool posted_wfi = false,
                                                  bool seals_paid = false) noexcept {
    if (seals_paid && (cause == SealCause::Slices || cause == SealCause::Reset || cause == SealCause::Full)) {
        return false;
    }
    return cause != SealCause::Cross && !(posted_wfi && cause == SealCause::Sync);
}
/// L4-0 (docs/draw-path-plan.md 32.49 item 2, 32.53): the places E waits for R besides a catch-up entry.
enum class OtherWait : std::uint8_t {
    PacketSlot,   ///< BeginPostedPacket: a free slot of the packet ring
    DrawSlot,     ///< TryPostDraw: a free slot for the draw's packet
    EngineGate,   ///< GateOnEngine: E reached the scheduler with R behind
    StreamGuard,  ///< GuardStreamWrite: a write over a page R may still use, or a remap during the check
    LentBody,     ///< LendDraw: parked while R runs the lent body (the body's time included)
    Count,
};
inline constexpr std::array<const char*, 5> OtherWaitNames{"packet slot", "draw slot", "engine gate", "stream guard",
                                                           "parked for lent body"};
static_assert(OtherWaitNames.size() == static_cast<std::size_t>(OtherWait::Count));

// ---------------------------------------------------------------------------------------------------------------------
// Statistics (render_thread=verify).

/// The view checks and the E4 forecast, as the "Render thread" line prints them.
struct CheckSnapshot {
    // Must be 0 (process totals).
    std::uint64_t word_diffs{};      ///< lent draws whose view words differed from the engine
    std::uint64_t flag_diffs{};      ///< lent draws whose R-only flags differed
    std::uint64_t behind_at_entry{}; ///< E entered an R-owned entry with R behind (nothing is posted in E3)
    std::uint64_t out_of_range{};    ///< written-word notes past the register file
    std::uint64_t handle_misses{};   ///< E4a: handle reads of a captured draw with no captured word (verify: must be 0)
    std::uint64_t handle_diffs{};    ///< E4a: captured words that differ from memory at the lent draw (must be 0)
    // Counts (window).
    std::uint64_t compared{};        ///< lent draws compared
    std::uint64_t seeds{};           ///< seeds (first packet, channel bind, overflow)
    std::uint64_t resyncs{};         ///< draws whose flags were taken from the engine (a catch-up entry ran before)
    std::uint64_t pairs{};           ///< word pairs sent
    std::uint64_t handle_words{};    ///< E4a: handle words captured
    std::array<std::uint64_t, static_cast<std::size_t>(LendReason::Count)> forecast{}; ///< ClassifyKind per draw
    // E4d (render_thread=on), window counts.
    std::uint64_t posted{};          ///< draws posted
    std::array<std::uint64_t, static_cast<std::size_t>(LendReason::Count)> lends{}; ///< draws lent, by reason
    std::uint64_t played_failed{};   ///< posted draws R could not configure (not drawn; logged)
    std::uint64_t flushes_held{};    ///< R's periodic submissions held while E prepared or R was behind
    std::uint64_t e_wait_holding_lock{}; ///< PD2-E4-B2 alarm: E waited for R holding a cache lock (CacheLockMark)
    std::uint64_t room_catch_ups{};      ///< PD2-E4-B2: E caught R up before its half for descriptor room
    std::uint64_t scatter_catch_ups{};   ///< PD2-E4-B2: E caught R up, unlocked, before a storage scatter
    std::uint64_t waits_without_cap{};   ///< PD2-E4-B3 alarm: a wait past the cap that could not move it (process)
    std::uint64_t retire_deferred{};     ///< PD2-E4-B3: multi-range retirements at the limit deferred in E's half
    std::uint64_t guard_remap_retries{}; ///< PD2-E4-B5: guarded writes that caught R up after a remap during the check
    std::uint64_t front_catch_ups{};     ///< the split's front waited for R at a rasterizer entry (R still playing)
    std::array<std::uint64_t, static_cast<std::size_t>(CatchUpSite::Count)> catch_up_sites{}; ///< E5: E waited for R, by entry
    std::uint64_t posted_clears{};       ///< E5: clears posted
    std::uint64_t posted_queries{};      ///< E5: counter reports posted
    std::uint64_t posted_resets{};       ///< E5: counter resets posted
    std::uint64_t posted_fragment_barriers{}; ///< PD2-E5-B5: fragment barriers posted instead of catching R up
    /// PD2-E5-D1 (only with BackStats::Enabled()): ticks E slept inside the catch-up that `catch_up_sites` counts, by entry,
    /// and inside the wait for a free packet slot.
    std::array<std::uint64_t, static_cast<std::size_t>(CatchUpSite::Count)> catch_up_sleep_ticks{};
    std::uint64_t slot_wait_sleep_ticks{};
    /// L4-0 (docs/draw-path-plan.md 32.49, 32.53): ticks E spent waiting for R, spin and sleep, by catch-up entry and by
    /// the other places E waits (only with BackStats::Enabled()).
    std::array<std::uint64_t, static_cast<std::size_t>(CatchUpSite::Count)> catch_up_wait_ticks{};
    std::array<std::uint64_t, static_cast<std::size_t>(OtherWait::Count)> other_wait_ticks{}; ///< by OtherWait
    /// L4-1 (32.53, L4-D10): the samples counter sealed inside a posted packet (on R), by SealCause. Only `cross` may
    /// be above 0; the others are 0 by contract.
    std::array<std::uint64_t, static_cast<std::size_t>(SealCause::Count)> samples_seals_posted{};
    std::uint64_t samples_budget_refused{}; ///< PD2-E5-B2: clears, reports and resets run on E for lack of room
    std::uint64_t samples_drains_posted{};  ///< PD2-E5-B2 alarm: the samples counter drained in a posted packet (process)
    // PD2-E5-A1: AccelerateConditionalRendering by what the registers asked (window counts; only with BackStats::Enabled()).
    std::uint64_t acr_override{}, acr_true{}, acr_false{}, acr_conditional{}, acr_compare_values{};
    std::uint64_t acr_fast_posted{};  ///< PD2-E5-A2: an End posted instead of catching R up
    std::uint64_t acr_fast_skipped{}; ///< PD2-E5-A2: nothing to end, returned at once
    // PD2-E5-M1 (macro_query_reads=stale; window counts, only with BackStats::Enabled()).
    std::uint64_t macro_query_reads_stale{}; ///< macro reads of a counter report answered without catching R up
    std::uint64_t rt_mark_calls{};           ///< render target markings run (a changed target or generation)
    std::uint64_t rt_mark_segments{};        ///< contiguous device segments translated by those markings
    std::uint64_t rt_mark_uncertain{};       ///< markings that could not name every page (macro reads then catch R up)
    std::uint64_t rt_mark_range_hits{};      ///< PD2-RT-MEMO: target ranges already marked in this generation (not translated again)
    std::uint64_t rt_mark_range_collisions{}; ///< PD2-RT-MEMO: ranges whose cache slot held another range (calibrates the 64 entries)
    std::uint64_t rt_mark_range_gen_resets{}; ///< PD2-RT-MEMO: the cache dropped its entries for a new mapping generation
    /// PD2-CARRY (only with BackStats::Enabled(), except the drains and the alone packets): the carried operations by where they
    /// went (the draw, the clear, any other packet that took them; a packet of their own; run on E by a drain), and the
    /// drains a catch-up skipped because one was running.
    std::uint64_t posted_wfis{}, wfi_sync_pages{}, wfi_page_budget_exceeded{}, wfi_seals_charged{};
    std::uint64_t wfi_sync_target_misses{}; ///< process alarm
    std::array<std::uint64_t, static_cast<std::size_t>(WfiRefusal::Count)> wfi_refusals{};
    std::uint64_t mesh_posted_after_index_lookup{}, vertex_lent_after_index_lookup{};
    std::uint64_t carried_in_draws{}, carried_in_clears{}, carried_in_other{}, carried_alone{}, carried_drained_on_e{},
        carried_drain_reentries{};
    std::array<std::uint64_t, static_cast<std::size_t>(RenderThread::CarriedFlush::Count)> carried_packets{};
    std::uint64_t sync_view_skipped{};       ///< PD2-SYNC-DIRTY: catch-up entries that skipped SyncViewEngine (nothing moved)
    std::uint64_t samples_reports_no_packet{}; ///< PD2-SYNC-DIRTY: counter reports posted without spending a packet
    // docs/critical-path-study.md 10.125 P1 (window counts, only with BackStats::Enabled()).
    std::uint64_t exact_flush_clean{};    ///< exact_query_flush=on: flushes that returned without catching R up
    /// 10.133 P1-B1: clean ranges wider than ExactFlushComparedBytes, caught up in either mode (neither skipped nor
    /// compared), and, with verify, the clean ranges compared.
    std::uint64_t exact_flush_uncovered{}, exact_flush_compared{};
    /// payload_query_on_engine=verify (10.133 P1-B1; counted in that diagnostic mode whatever the level): reports
    /// compared around the catch-up, and those whose bytes R changed in between (must be 0).
    std::uint64_t payload_verify_compared{}, payload_verify_disagree{};
    std::uint64_t payload_reports_on_e{}; ///< payload_query_on_engine=on: Payload reports run on E without a catch-up
    /// 10.129 Q1 (mode fence): of those, the ones with a fence; and the decisions the signal did not take (must be 0)
    std::uint64_t payload_fence_reports_on_e{}, payload_fence_unhanded{};
};

/// The emulator's counters: E and R both write them (serialized by the lend in E3), the statistics report reads them.
struct CheckCounters {
    std::atomic<std::uint64_t> word_diffs{}, flag_diffs{}, behind_at_entry{}, out_of_range{}, handle_misses{},
        handle_diffs{};
    std::atomic<std::uint64_t> compared{}, seeds{}, resyncs{}, pairs{}, handle_words{};
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(LendReason::Count)> forecast{};
    std::atomic<std::uint64_t> posted{}, played_failed{}, e_wait_holding_lock{}, room_catch_ups{},
        scatter_catch_ups{}, waits_without_cap{}, retire_deferred{}, guard_remap_retries{},
        front_catch_ups{};
    /// Separate cache line for R-only hot counter so R's MaybeSubmitAfterPlay never false-shares with E's posted draws.
    alignas(64) std::atomic<std::uint64_t> flushes_held{};
    alignas(64) std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(LendReason::Count)> lends{};
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(CatchUpSite::Count)> catch_up_sites{};
    std::atomic<std::uint64_t> posted_clears{}, posted_queries{}, posted_resets{}, posted_fragment_barriers{}, samples_budget_refused{},
        samples_drains_posted{};
    std::atomic<std::uint64_t> acr_override{}, acr_true{}, acr_false{}, acr_conditional{}, acr_compare_values{},
        acr_fast_posted{}, acr_fast_skipped{};
    std::atomic<std::uint64_t> macro_query_reads_stale{}, rt_mark_calls{}, rt_mark_segments{}, rt_mark_uncertain{};
    std::atomic<std::uint64_t> sync_view_skipped{}, samples_reports_no_packet{};
    std::atomic<std::uint64_t> exact_flush_clean{}, payload_reports_on_e{};
    std::atomic<std::uint64_t> payload_fence_reports_on_e{}, payload_fence_unhanded{};
    std::atomic<std::uint64_t> exact_flush_uncovered{}, exact_flush_compared{};
    std::atomic<std::uint64_t> payload_verify_compared{}, payload_verify_disagree{};
    std::atomic<std::uint64_t> posted_wfis{}, wfi_sync_pages{}, wfi_page_budget_exceeded{}, wfi_seals_charged{};
    std::atomic<std::uint64_t> wfi_sync_target_misses{};
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(WfiRefusal::Count)> wfi_refusals{};
    std::atomic<std::uint64_t> mesh_posted_after_index_lookup{}, vertex_lent_after_index_lookup{};
    std::atomic<std::uint64_t> carried_in_draws{}, carried_in_clears{}, carried_in_other{}, carried_alone{},
        carried_drained_on_e{}, carried_drain_reentries{};
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(RenderThread::CarriedFlush::Count)> carried_packets{};
    std::atomic<std::uint64_t> rt_mark_range_hits{}, rt_mark_range_collisions{}, rt_mark_range_gen_resets{};
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(CatchUpSite::Count)> catch_up_sleep_ticks{};
    std::atomic<std::uint64_t> slot_wait_sleep_ticks{};
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(CatchUpSite::Count)> catch_up_wait_ticks{};
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(OtherWait::Count)> other_wait_ticks{};
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(SealCause::Count)> samples_seals_posted{};

    static void Add(std::atomic<std::uint64_t>& counter, std::uint64_t value) {
        counter.fetch_add(value, std::memory_order_relaxed);
    }
    /// Single-writer monotonic increment: compiles to plain load+add+store (no LOCK XADD) while staying
    /// data-race-free with Take()'s monotonic delta read (works identically alongside Add()).
    static void AddSingleWriter(std::atomic<std::uint64_t>& counter, std::uint64_t value) noexcept {
        counter.store(counter.load(std::memory_order_relaxed) + value, std::memory_order_relaxed);
    }
    CheckSnapshot last_taken{};
    /// The window's values (the must-be-0 totals are not taken).
    [[nodiscard]] CheckSnapshot Take() {
        const auto take = [](std::atomic<std::uint64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
        const auto take_mono = [](const std::atomic<std::uint64_t>& value, std::uint64_t& prev) noexcept {
            const std::uint64_t now = value.load(std::memory_order_relaxed);
            const std::uint64_t delta = now >= prev ? now - prev : now;
            prev = now;
            return delta;
        };
        CheckSnapshot s;
        s.word_diffs = word_diffs.load(std::memory_order_relaxed);
        s.flag_diffs = flag_diffs.load(std::memory_order_relaxed);
        s.behind_at_entry = behind_at_entry.load(std::memory_order_relaxed);
        s.out_of_range = out_of_range.load(std::memory_order_relaxed);
        s.handle_misses = handle_misses.load(std::memory_order_relaxed);
        s.handle_diffs = handle_diffs.load(std::memory_order_relaxed);
        s.compared = take(compared);
        s.seeds = take(seeds);
        s.resyncs = take(resyncs);
        s.pairs = take(pairs);
        s.handle_words = take_mono(handle_words, last_taken.handle_words);
        for (std::size_t i = 0; i < forecast.size(); ++i) {
            s.forecast[i] = take(forecast[i]);
            s.lends[i] = take(lends[i]);
        }
        s.posted = take_mono(posted, last_taken.posted);
        s.played_failed = take(played_failed);
        s.flushes_held = take_mono(flushes_held, last_taken.flushes_held);
        s.e_wait_holding_lock = e_wait_holding_lock.load(std::memory_order_relaxed);
        s.room_catch_ups = take(room_catch_ups);
        s.scatter_catch_ups = take(scatter_catch_ups);
        s.waits_without_cap = waits_without_cap.load(std::memory_order_relaxed);
        s.retire_deferred = take(retire_deferred);
        s.guard_remap_retries = take(guard_remap_retries);
        s.front_catch_ups = take(front_catch_ups);
        for (std::size_t i = 0; i < catch_up_sites.size(); ++i) {
            s.catch_up_sites[i] = take(catch_up_sites[i]);
        }
        s.posted_clears = take_mono(posted_clears, last_taken.posted_clears);
        s.posted_queries = take_mono(posted_queries, last_taken.posted_queries);
        s.posted_resets = take_mono(posted_resets, last_taken.posted_resets);
        s.posted_fragment_barriers = take(posted_fragment_barriers);
        s.samples_budget_refused = take(samples_budget_refused);
        s.samples_drains_posted = samples_drains_posted.load(std::memory_order_relaxed);
        s.acr_override = take_mono(acr_override, last_taken.acr_override);
        s.acr_true = take_mono(acr_true, last_taken.acr_true);
        s.acr_false = take_mono(acr_false, last_taken.acr_false);
        s.acr_conditional = take_mono(acr_conditional, last_taken.acr_conditional);
        s.acr_compare_values = take_mono(acr_compare_values, last_taken.acr_compare_values);
        s.acr_fast_posted = take_mono(acr_fast_posted, last_taken.acr_fast_posted);
        s.acr_fast_skipped = take_mono(acr_fast_skipped, last_taken.acr_fast_skipped);
        for (std::size_t i = 0; i < catch_up_sleep_ticks.size(); ++i) {
            s.catch_up_sleep_ticks[i] = take(catch_up_sleep_ticks[i]);
        }
        s.slot_wait_sleep_ticks = take(slot_wait_sleep_ticks);
        for (std::size_t i = 0; i < catch_up_wait_ticks.size(); ++i) {
            s.catch_up_wait_ticks[i] = take(catch_up_wait_ticks[i]);
        }
        for (std::size_t i = 0; i < other_wait_ticks.size(); ++i) {
            s.other_wait_ticks[i] = take(other_wait_ticks[i]);
        }
        for (std::size_t i = 0; i < samples_seals_posted.size(); ++i) {
            s.samples_seals_posted[i] = take(samples_seals_posted[i]);
        }
        s.macro_query_reads_stale = take(macro_query_reads_stale);
        s.rt_mark_calls = take(rt_mark_calls);
        s.rt_mark_segments = take(rt_mark_segments);
        s.rt_mark_uncertain = take(rt_mark_uncertain);
        s.rt_mark_range_hits = take(rt_mark_range_hits);
        s.rt_mark_range_collisions = take(rt_mark_range_collisions);
        s.rt_mark_range_gen_resets = take(rt_mark_range_gen_resets);
        s.posted_wfis = take(posted_wfis);
        for (std::size_t i = 0; i < wfi_refusals.size(); ++i) {
            s.wfi_refusals[i] = take(wfi_refusals[i]);
        }
        s.wfi_page_budget_exceeded = take(wfi_page_budget_exceeded);
        s.wfi_sync_pages = take(wfi_sync_pages);
        s.wfi_seals_charged = take(wfi_seals_charged);
        s.wfi_sync_target_misses = wfi_sync_target_misses.load(std::memory_order_relaxed);
        s.mesh_posted_after_index_lookup = take(mesh_posted_after_index_lookup);
        s.vertex_lent_after_index_lookup = take(vertex_lent_after_index_lookup);
        s.carried_in_draws = take_mono(carried_in_draws, last_taken.carried_in_draws);
        s.carried_in_clears = take(carried_in_clears);
        s.carried_in_other = take(carried_in_other);
        s.carried_alone = take(carried_alone);
        for (std::size_t i = 0; i < carried_packets.size(); ++i) {
            s.carried_packets[i] = take(carried_packets[i]);
        }
        s.carried_drained_on_e = take(carried_drained_on_e);
        s.carried_drain_reentries = take(carried_drain_reentries);
        s.sync_view_skipped = take(sync_view_skipped);
        s.samples_reports_no_packet = take_mono(samples_reports_no_packet, last_taken.samples_reports_no_packet);
        s.exact_flush_clean = take_mono(exact_flush_clean, last_taken.exact_flush_clean);
        s.exact_flush_uncovered = take(exact_flush_uncovered);
        s.exact_flush_compared = take(exact_flush_compared);
        s.payload_verify_compared = take(payload_verify_compared);
        s.payload_verify_disagree = take(payload_verify_disagree);
        s.payload_reports_on_e = take(payload_reports_on_e);
        s.payload_fence_reports_on_e = take(payload_fence_reports_on_e);
        s.payload_fence_unhanded = take(payload_fence_unhanded);
        return s;
    }
};
/// The emulator's (one rasterizer; the view runs only with render_thread=verify).
inline CheckCounters checks;

/// The verify part of the "Render thread" line.
[[nodiscard]] inline std::string FormatChecks(const CheckSnapshot& c, double seconds) {
    using ShaderBuildStats::Fixed;
    const auto per_second = [&](std::uint64_t value) {
        return Fixed(seconds > 0.0 ? static_cast<double>(value) / seconds : 0.0, 0) + "/s";
    };
    std::string line = "; view (E3): compared " + per_second(c.compared) + ", seeds " + per_second(c.seeds) +
                       ", flags taken after an entry " + per_second(c.resyncs) + ", pairs per draw " +
                       Fixed(c.compared != 0 ? static_cast<double>(c.pairs) / static_cast<double>(c.compared) : 0.0, 1) +
                       "; view checks (must be 0, process): words " + std::to_string(c.word_diffs) + ", R flags " +
                       std::to_string(c.flag_diffs) + ", R behind at an entry " + std::to_string(c.behind_at_entry) +
                       ", notes out of range " + std::to_string(c.out_of_range) + ", handle misses " +
                       std::to_string(c.handle_misses) + ", handle words differing " + std::to_string(c.handle_diffs) +
                       "; handle words captured " + per_second(c.handle_words) + "; E4 forecast per second:";
    for (std::size_t i = 0; i < c.forecast.size(); ++i) {
        if (c.forecast[i] != 0 || i == 0) {
            line += std::string{" "} + LendReasonName(static_cast<LendReason>(i)) + " " + per_second(c.forecast[i]);
        }
    }
    return line;
}

/// The render_thread=on part of the "Render thread" line (E4d): posted and lent draws, the guard and the leftover.
[[nodiscard]] inline std::string FormatPosting(const CheckSnapshot& c, std::uint64_t guard_catch_ups,
                                               std::uint64_t run_ahead_writes, std::uint64_t read_ahead,
                                               std::uint64_t pool_unmapped, std::uint64_t pool_evicted,
                                               double seconds, double ticks_per_us = 0.0) {
    using ShaderBuildStats::Fixed;
    const auto per_second = [&](std::uint64_t value) {
        return Fixed(seconds > 0.0 ? static_cast<double>(value) / seconds : 0.0, 0) + "/s";
    };
    const auto carried_packets = [&](RenderThread::CarriedFlush reason) {
        return per_second(c.carried_packets[static_cast<std::size_t>(reason)]);
    };
    std::string line = "; posting (E4): draws posted " + per_second(c.posted) + ", clears posted " +
                       per_second(c.posted_clears) + ", counter reports posted " + per_second(c.posted_queries) +
                       ", counter resets posted " + per_second(c.posted_resets) + ", fragment barriers posted " +
                       per_second(c.posted_fragment_barriers) + ", run on E for samples room " +
                       per_second(c.samples_budget_refused) + ", sync view skipped " + per_second(c.sync_view_skipped) +
                       ", carried ops in draws " + per_second(c.carried_in_draws) + ", in clears " +
                       per_second(c.carried_in_clears) + ", in other packets " + per_second(c.carried_in_other) +
                       ", alone " + per_second(c.carried_alone) + ", run on E " + per_second(c.carried_drained_on_e) +
                       ", drain re-entries " + per_second(c.carried_drain_reentries) +
                       ", CarriedOnly packets full " + carried_packets(RenderThread::CarriedFlush::Full) +
                       ", idle " + carried_packets(RenderThread::CarriedFlush::Idle) +
                       ", drain " + carried_packets(RenderThread::CarriedFlush::Drain) +
                       ", samples drains in a posted packet (must be 0, process) " +
                       std::to_string(c.samples_drains_posted) + ", lent by reason:";
    bool any = false;
    for (std::size_t i = 0; i < c.lends.size(); ++i) {
        if (c.lends[i] != 0) {
            line += std::string{any ? ", " : " "} + LendReasonName(static_cast<LendReason>(i)) + " " +
                    per_second(c.lends[i]);
            any = true;
        }
    }
    if (!any) {
        line += " none";
    }
    line += "; E caught R up by entry:";
    any = false;
    for (std::size_t i = 0; i < c.catch_up_sites.size(); ++i) {
        if (c.catch_up_sites[i] != 0) {
            line += std::string{any ? ", " : " "} + CatchUpSiteName(static_cast<CatchUpSite>(i)) + " " +
                    per_second(c.catch_up_sites[i]);
            any = true;
        }
    }
    if (!any) {
        line += " none";
    }
    // PD2-E5-D1: where E slept inside those waits (only sites with a sleep; empty without the statistics clock).
    {
        const auto ms_per_second = [&](std::uint64_t ticks) {
            return Fixed(ticks_per_us > 0.0 && seconds > 0.0 ? static_cast<double>(ticks) / ticks_per_us / 1000.0 / seconds
                                                             : 0.0,
                         1);
        };
        line += "; E park sleep by site (ms/s):";
        any = false;
        for (std::size_t i = 0; i < c.catch_up_sleep_ticks.size(); ++i) {
            if (c.catch_up_sleep_ticks[i] != 0) {
                line += std::string{any ? ", " : " "} + CatchUpSiteName(static_cast<CatchUpSite>(i)) + " " +
                        ms_per_second(c.catch_up_sleep_ticks[i]);
                any = true;
            }
        }
        if (c.slot_wait_sleep_ticks != 0) {
            line += std::string{any ? ", " : " "} + "slot wait " + ms_per_second(c.slot_wait_sleep_ticks);
            any = true;
        }
        if (!any) {
            line += " none";
        }
    }
    line += "; stream writes: caught R up " + per_second(guard_catch_ups) + ", ahead of R " + per_second(run_ahead_writes) +
            ", guard retried after a remap " + per_second(c.guard_remap_retries) +
            "; front caught R up at an entry " + per_second(c.front_catch_ups) +
            "; R submissions held " + per_second(c.flushes_held) + "; caught R up for descriptor room " +
            per_second(c.room_catch_ups) + ", for a storage scatter " + per_second(c.scatter_catch_ups) +
            "; E waited for R holding a cache lock (must be 0, process) " +
            std::to_string(c.e_wait_holding_lock) + ", waits that could not move the cap (process) " +
            std::to_string(c.waits_without_cap) + "; storage retirements deferred " + per_second(c.retire_deferred) +
            "; posted draws not drawn " +
            per_second(c.played_failed) + "; read ahead (declared leftover, process) " + std::to_string(read_ahead) +
            ", pool pages unmapped when guarded (process) " + std::to_string(pool_unmapped) + ", pools dropped (process) " +
            std::to_string(pool_evicted) + "; handle misses " +
            std::to_string(c.handle_misses);
    if (c.mesh_posted_after_index_lookup != 0 || c.vertex_lent_after_index_lookup != 0) {
        line += "; index conversion candidates after lookup: mesh posted " +
                per_second(c.mesh_posted_after_index_lookup) + ", vertex lent " +
                per_second(c.vertex_lent_after_index_lookup);
    }
    if (c.posted_wfis != 0 || c.wfi_page_budget_exceeded != 0 || c.wfi_sync_target_misses != 0 ||
        std::ranges::any_of(c.wfi_refusals, [](auto count) { return count != 0; })) {
        static constexpr std::array names{"context",    "accurate",   "CPU samples", "TFB",
                                          "other sync", "guest sync", "uncertain",   "budget"};
        static_assert(names.size() == static_cast<std::size_t>(WfiRefusal::Count));
        line += "; WFI posted " + per_second(c.posted_wfis) + ", refused";
        for (std::size_t i = 0; i < names.size(); ++i) {
            line += std::string{" "} + names[i] + " " + per_second(c.wfi_refusals[i]) + ",";
        }
        line += " distinct pages " + per_second(c.wfi_sync_pages) + ", page budget exceeded " +
                per_second(c.wfi_page_budget_exceeded) + ", seals charged " + per_second(c.wfi_seals_charged) +
                ", seals recorded " + per_second(c.samples_seals_posted[static_cast<std::size_t>(SealCause::Sync)]) +
                ", target misses (must be 0, process) " + std::to_string(c.wfi_sync_target_misses);
    }
    return line;
}

/// PD2-E5-M1: the macro_query_reads part of the "Render thread" line, only while the policy is stale (a missing segment is
/// then never read as none; with render_thread other than on it only says it is inactive): reads answered without catching R up, and the render target markings behind them.
[[nodiscard]] inline std::string FormatMacroQueryReads(const CheckSnapshot& c, double seconds, bool stale,
                                                       bool render_thread_on) {
    if (!stale) {
        return {};
    }
    if (!render_thread_on) {
        return "; macro_query_reads=stale: inactive (render_thread is not on)";
    }
    using ShaderBuildStats::Fixed;
    const auto per_second = [&](std::uint64_t value) {
        return Fixed(seconds > 0.0 ? static_cast<double>(value) / seconds : 0.0, 0) + "/s";
    };
    return "; macro_query_reads=stale: reads answered without catching R up " + per_second(c.macro_query_reads_stale) +
           ", render target markings " + per_second(c.rt_mark_calls) + " (segments translated " +
           per_second(c.rt_mark_segments) + ", uncertain " + per_second(c.rt_mark_uncertain) + "; ranges already marked " +
           per_second(c.rt_mark_range_hits) + ", cache collisions " + per_second(c.rt_mark_range_collisions) +
           ", generation resets " + per_second(c.rt_mark_range_gen_resets) + ")";
}

/// docs/critical-path-study.md 10.125 P1: the exact_query_flush and payload_query_on_engine part of the "Render thread"
/// line, per second. Empty with both off; each says when it is inactive (render_thread not on; the payload without the
/// exact flush's report maps). The verify mode's process totals stay in its [ExactQueryFlush] log lines; here its
/// candidates per second, compared or uncovered (10.133 P1-B1), and the on mode's uncovered ranges. Mode fence (10.129 Q1)
/// adds the reports with a fence, or says they keep the catch-up while coalesced_signal_wait is not none (`coalesced_none`).
[[nodiscard]] inline std::string FormatQueryFlush(const CheckSnapshot& c, double seconds, bool exact_on, bool exact_verify,
                                                  PayloadOnEngineMode payload, bool render_thread_on,
                                                  bool coalesced_none = true) {
    using ShaderBuildStats::Fixed;
    const auto per_second = [&](std::uint64_t value) {
        return Fixed(seconds > 0.0 ? static_cast<double>(value) / seconds : 0.0, 0) + "/s";
    };
    std::string line;
    const bool exact_any = exact_on || exact_verify;
    if (exact_any) {
        line = std::string{"; exact_query_flush="} + (exact_verify ? "verify" : "on");
        if (!render_thread_on) {
            line += ": inactive (render_thread is not on)";
        } else if (exact_verify) {
            line += ": full flushes, candidates " + per_second(c.exact_flush_compared + c.exact_flush_uncovered) +
                    " (compared " + per_second(c.exact_flush_compared) + ", uncovered " +
                    per_second(c.exact_flush_uncovered) + "), mismatches in the log";
        } else {
            line += ": exact flush clean " + per_second(c.exact_flush_clean) + ", uncovered " +
                    per_second(c.exact_flush_uncovered);
        }
    }
    const PayloadOnEngineEffect effect = ResolvePayloadOnEngine(
        payload, render_thread_on,
        exact_verify ? ExactQueryFlushMode::Verify : exact_on ? ExactQueryFlushMode::On : ExactQueryFlushMode::Off);
    const char* const payload_name = payload == PayloadOnEngineMode::Verify  ? "verify"
                                     : payload == PayloadOnEngineMode::Fence ? "fence"
                                                                             : "on";
    switch (effect.inactive) {
    case PayloadInactive::RenderThread:
        line += std::string{"; payload_query_on_engine="} + payload_name + ": inactive (render_thread is not on)";
        break;
    case PayloadInactive::ExactOff:
        line += std::string{"; payload_query_on_engine="} + payload_name + ": inactive (exact_query_flush=off)";
        break;
    case PayloadInactive::ExactVerify:
        line += std::string{"; payload_query_on_engine="} + payload_name +
                ": inactive (exact_query_flush=verify keeps the order of before)";
        break;
    case PayloadInactive::None:
        if (effect.mode == PayloadOnEngineMode::On) {
            line += ", payload reports on E " + per_second(c.payload_reports_on_e);
        } else if (effect.mode == PayloadOnEngineMode::Fence) {
            line += ", payload reports on E " + per_second(c.payload_reports_on_e);
            if (coalesced_none) {
                line += " (with a fence " + per_second(c.payload_fence_reports_on_e) + ", decision not taken by the signal " +
                        std::to_string(c.payload_fence_unhanded) + ", must be 0)";
            } else {
                line += " (payload_query_on_engine=fence: the reports with a fence catch up, coalesced_signal_wait is not none)";
            }
        } else if (effect.mode == PayloadOnEngineMode::Verify) {
            line += "; payload_query_on_engine=verify: reports compared " + per_second(c.payload_verify_compared) +
                    ", disagree " + std::to_string(c.payload_verify_disagree) + " (must be 0)";
        }
        break;
    }
    return line;
}

/// The samples seals part of the "Render thread" line: cross per second, the others as counts (must be 0). Empty with
/// none in the window and the policy not on.
/// `seals_paid` (E2-2b in effect): full, slices and reset are said as paid, and only other must be 0.
[[nodiscard]] inline std::string FormatSamplesSeals(const CheckSnapshot& c, double seconds, bool always,
                                                    bool seals_paid = false) {
    std::uint64_t total = c.samples_reports_no_packet;
    for (const std::uint64_t value : c.samples_seals_posted) {
        total += value;
    }
    if (total == 0 && !always) {
        return {};
    }
    using ShaderBuildStats::Fixed;
    const auto at = [&](SealCause cause) { return c.samples_seals_posted[static_cast<std::size_t>(cause)]; };
    if (seals_paid) {
        return "; samples seals in a posted packet: cross " +
               Fixed(seconds > 0.0 ? static_cast<double>(at(SealCause::Cross)) / seconds : 0.0, 0) +
               "/s; paid by e2_samples_budget: full " + std::to_string(at(SealCause::Full)) + ", slices " +
               std::to_string(at(SealCause::Slices)) + ", reset " + std::to_string(at(SealCause::Reset)) +
               "; must be 0: other " + std::to_string(at(SealCause::Other)) + "; reports without packet " +
               Fixed(seconds > 0.0 ? static_cast<double>(c.samples_reports_no_packet) / seconds : 0.0, 0) + "/s";
    }
    return "; samples seals in a posted packet: cross " +
           Fixed(seconds > 0.0 ? static_cast<double>(at(SealCause::Cross)) / seconds : 0.0, 0) +
           "/s; must be 0: full " + std::to_string(at(SealCause::Full)) + ", slices " +
           std::to_string(at(SealCause::Slices)) + ", reset " + std::to_string(at(SealCause::Reset)) + ", other " +
           std::to_string(at(SealCause::Other)) + "; reports without packet " +
           Fixed(seconds > 0.0 ? static_cast<double>(c.samples_reports_no_packet) / seconds : 0.0, 0) + "/s";
}

/// L4-0: one wait of E for R, timed spin and sleep included, into `counter` (null: statistics off, no stamp taken).
/// Interference: two clock reads per wait, only with the statistics.
template <class Clock>
class WaitSpan {
public:
    WaitSpan(std::atomic<std::uint64_t>* counter_, Clock clock_) : counter{counter_}, clock{clock_} {
        if (counter != nullptr) {
            start = clock();
        }
    }
    ~WaitSpan() {
        if (counter != nullptr) {
            const std::uint64_t end = clock();
            counter->fetch_add(end > start ? end - start : 0, std::memory_order_relaxed);
        }
    }
    WaitSpan(const WaitSpan&) = delete;
    WaitSpan& operator=(const WaitSpan&) = delete;

private:
    std::atomic<std::uint64_t>* counter;
    Clock clock;
    std::uint64_t start{};
};

/// L4-0: the waits of E for R, spin and sleep, in ms per second: by catch-up entry and by the other places, with the total.
/// Empty with no wait in the window and the policy not on.
[[nodiscard]] inline std::string FormatWaits(const CheckSnapshot& c, double seconds, double ticks_per_us, bool always) {
    std::uint64_t total = 0;
    for (const std::uint64_t ticks : c.catch_up_wait_ticks) {
        total += ticks;
    }
    for (const std::uint64_t ticks : c.other_wait_ticks) {
        total += ticks;
    }
    if (total == 0 && !always) {
        return {};
    }
    using ShaderBuildStats::Fixed;
    const auto ms_per_second = [&](std::uint64_t ticks) {
        return Fixed(ticks_per_us > 0.0 && seconds > 0.0 ? static_cast<double>(ticks) / ticks_per_us / 1000.0 / seconds
                                                         : 0.0,
                     1);
    };
    std::string line = "; E waited for R (spin + sleep, ms/s) by site:";
    bool any = false;
    for (std::size_t i = 0; i < c.catch_up_wait_ticks.size(); ++i) {
        if (c.catch_up_wait_ticks[i] != 0) {
            line += std::string{any ? ", " : " "} + CatchUpSiteName(static_cast<CatchUpSite>(i)) + " " +
                    ms_per_second(c.catch_up_wait_ticks[i]);
            any = true;
        }
    }
    for (std::size_t i = 0; i < c.other_wait_ticks.size(); ++i) {
        if (c.other_wait_ticks[i] != 0) {
            line += std::string{any ? ", " : " "} + OtherWaitNames[i] + " " + ms_per_second(c.other_wait_ticks[i]);
            any = true;
        }
    }
    if (!any) {
        line += " none";
    }
    line += "; total " + ms_per_second(total) +
            " (two clock reads per wait; a wait inside a posted draw's entry counts in the post entry span too)";
    return line;
}

/// PD2-E5-A1: the conditional-rendering part of the "Render thread" line. Empty when nothing was asked in the window and
/// the policy is not `on`; with `on` it always says (zeros included), so a missing segment is never read as "none".
[[nodiscard]] inline std::string FormatAcr(const CheckSnapshot& c, double seconds, bool always) {
    const std::uint64_t total = c.acr_override + c.acr_true + c.acr_false + c.acr_conditional + c.acr_compare_values;
    if (total == 0 && !always) {
        return {};
    }
    using ShaderBuildStats::Fixed;
    const auto per_second = [&](std::uint64_t value) {
        return Fixed(seconds > 0.0 ? static_cast<double>(value) / seconds : 0.0, 0) + "/s";
    };
    return "; conditional rendering asked: override " + per_second(c.acr_override) + ", true " + per_second(c.acr_true) +
           ", false " + per_second(c.acr_false) + ", conditional " + per_second(c.acr_conditional) +
           ", compare values " + per_second(c.acr_compare_values) + ", fast end posted " +
           per_second(c.acr_fast_posted) + ", fast skipped " + per_second(c.acr_fast_skipped);
}

} // namespace VideoCommon::RenderView
