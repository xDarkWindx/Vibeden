// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// C-2 (docs/ocarina-walk-design.md 38 and 41.1): the REAL video_core/engines/front_instance_loop.h against a minimal
// replica of the split's back: the ring entries as gpu_split.cpp Execute runs them, Maxwell3D's shadow RAM, method
// sink and dirty register write, and the draw manager's draw mode state machine. A front replica (FrontWrite,
// FrontCallMultiMethod and the end of FrontRunMacro of maxwell_3d.cpp, wired to the tracker as the .cpp wires it)
// sends random method streams twice, once with the tracker's skips and once without; the back must draw the same
// draws, with the same instance counts, in the same order against the fences, and end in the same draw state. Run by
// tools/cq-harness and by tests.exe.
//
// Copied from the source as of 6b82da15 (lines cited):
//  - gpu_split.cpp GpuSplit::Execute (339): Kind::Method direct (macro) write: ConsumeSink, CallMethod; else a
//    non-executable method goes to the sink; else ConsumeSink, CallMethod. Kind::Multi: ConsumeSink, CallMultiMethod.
//  - maxwell_3d.cpp ProcessShadowRam (320), ConsumeSinkImpl (330), ProcessDirtyRegisters (347, the deferred draw
//    before a write outside the instance loop), ProcessMethodCall (363, shadow_ram_control), CallMethod (466),
//    CallMultiMethod (486, the inline index words outside Replay), ProcessInlineIndexMultiData (732),
//    FinishFrontMacro (1067).
//  - draw_manager.cpp ProcessMethodCall (39), DrawDeferred (98), DrawArrayInstanced (123), SetInlineIndexBuffer
//    (159 and 167), DrawBegin (205), DrawEnd (219), DrawIndexSmall (261). ProcessDraw (318) is a recorded draw.
//  - The front: maxwell_3d.cpp FrontWrite, FrontCallMultiMethod and FrontRunMacro (the deferred FinishFrontMacro),
//    without the macro code, the constant buffer and the macro upload methods, which the streams here never use.

#include <cstdint>
#include <random>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/engines/front_instance_loop.h"
#include "video_core/engines/front_method_class.h"

namespace Tegra::Engines {
namespace {

using Regs = Maxwell3D::Regs;
using Tracker = FrontInstanceLoop::Tracker;

constexpr u32 DrawBegin = MAXWELL3D_REG_INDEX(draw.begin);
constexpr u32 DrawEnd = MAXWELL3D_REG_INDEX(draw.end);
constexpr u32 VbFirst = MAXWELL3D_REG_INDEX(vertex_buffer.first);
constexpr u32 VbCount = MAXWELL3D_REG_INDEX(vertex_buffer.count);
constexpr u32 IbFirst = MAXWELL3D_REG_INDEX(index_buffer.first);
constexpr u32 IbCount = MAXWELL3D_REG_INDEX(index_buffer.count);
constexpr u32 Ib32First = MAXWELL3D_REG_INDEX(index_buffer32_first);
constexpr u32 Ib16Subsequent = MAXWELL3D_REG_INDEX(index_buffer16_subsequent);
constexpr u32 InlineIndex = MAXWELL3D_REG_INDEX(draw_inline_index);
constexpr u32 Inline2x16 = MAXWELL3D_REG_INDEX(inline_index_2x16.even);
constexpr u32 Inline4x8 = MAXWELL3D_REG_INDEX(inline_index_4x8.index0);
constexpr u32 ArrayFirst = MAXWELL3D_REG_INDEX(vertex_array_instance_first);
constexpr u32 ArraySubsequent = MAXWELL3D_REG_INDEX(vertex_array_instance_subsequent);
constexpr u32 ShadowControl = MAXWELL3D_REG_INDEX(shadow_ram_control);
constexpr u32 BaseInstance = MAXWELL3D_REG_INDEX(global_base_instance_index); // not executable; DrawEnd reads it
constexpr u32 BaseVertex = MAXWELL3D_REG_INDEX(global_base_vertex_index);     // not executable; DrawEnd reads it

// Maxwell3D::IsMethodExecutable (maxwell_3d.cpp), for the methods the streams use.
bool Executable(u32 method) {
    switch (method) {
    case DrawBegin: case DrawEnd: case VbFirst: case VbCount: case IbFirst: case IbCount: case Ib32First:
    case Ib16Subsequent: case InlineIndex: case Inline2x16: case Inline4x8: case ArrayFirst: case ArraySubsequent:
    case ShadowControl:
        return true;
    default:
        return false;
    }
}

bool LoopMethod(u32 method) {
    return (FrontMethodClass::Of(method) & FrontMethodClass::InstanceLoop) != 0;
}

/// What the back observably did: a draw, or a fence (a call queued after everything sent before it, e.g. a release
/// the guest waits on), in order.
struct Event {
    bool fence{};
    bool indexed{};
    bool inline_index{};
    u32 instances{};
    u32 topology{};
    u32 first{};
    u32 count{};
    u32 base_instance{};
    u32 base_vertex{};
    bool operator==(const Event&) const = default;
};

enum class Mode { General, Instance, InlineIndex }; // DrawManager::DrawMode

struct Back {
    Regs regs{};
    std::array<u32, Regs::NUM_REGS> shadow{};
    std::vector<std::pair<u32, u32>> sink;
    // DrawManager::draw_state
    Mode mode{Mode::General};
    u32 instance_count{};
    bool draw_indexed{};
    u32 inline_bytes{};
    u32 topology{};
    std::vector<Event> events;
    u32 accumulated{};

    Regs::ShadowRamControl Control() const {
        return static_cast<Regs::ShadowRamControl>(shadow[ShadowControl]);
    }
    u32 ProcessShadowRam(u32 method, u32 argument) {
        const auto c = Control();
        if (c == Regs::ShadowRamControl::Track || c == Regs::ShadowRamControl::TrackWithFilter) {
            return shadow[method] = argument;
        }
        if (c == Regs::ShadowRamControl::Replay) {
            return shadow[method];
        }
        return argument;
    }
    bool HasDeferredDraw() const {
        return mode == Mode::Instance && instance_count != 0;
    }
    void ProcessDirtyRegisters(u32 method, u32 argument) {
        if (HasDeferredDraw() && !LoopMethod(method)) {
            DrawDeferred();
        }
        regs.reg_array[method] = argument;
    }
    void ConsumeSink() {
        const auto c = Control();
        for (const auto& [method, value] : sink) {
            if (c == Regs::ShadowRamControl::Track || c == Regs::ShadowRamControl::TrackWithFilter) {
                shadow[method] = value;
                ProcessDirtyRegisters(method, value);
            } else if (c == Regs::ShadowRamControl::Replay) {
                ProcessDirtyRegisters(method, shadow[method]);
            } else {
                ProcessDirtyRegisters(method, value);
            }
        }
        sink.clear();
    }
    void Draw(bool indexed, bool inline_index, u32 instances, u32 first, u32 count) {
        events.push_back({false, indexed, inline_index, instances, topology, first, count,
                          regs.global_base_instance_index, regs.global_base_vertex_index});
    }
    void DrawEndImpl(u32 instances, bool force) {
        switch (mode) {
        case Mode::Instance:
            if (!force) {
                ++accumulated;
                break;
            }
            [[fallthrough]];
        case Mode::General:
            if (draw_indexed) {
                Draw(true, false, instances, regs.index_buffer.first, regs.index_buffer.count);
            } else {
                Draw(false, false, instances, regs.vertex_buffer.first, regs.vertex_buffer.count);
            }
            draw_indexed = false;
            break;
        case Mode::InlineIndex:
            Draw(true, true, instances, 0, inline_bytes / 4);
            inline_bytes = 0;
            break;
        }
    }
    void DrawDeferred() {
        if (mode != Mode::Instance || instance_count == 0) {
            return;
        }
        DrawEndImpl(instance_count + 1, true);
        instance_count = 0;
    }
    void DrawBeginImpl() {
        if (regs.draw.instance_id == Regs::Draw::InstanceId::First) {
            DrawDeferred();
            instance_count = 0;
            mode = Mode::General;
        } else if (regs.draw.instance_id == Regs::Draw::InstanceId::Subsequent) {
            ++instance_count;
            mode = Mode::Instance;
        }
        topology = static_cast<u32>(regs.draw.topology.Value());
    }
    void SetInline(u32 bytes) {
        inline_bytes += bytes;
        mode = Mode::InlineIndex;
    }
    void DrawIndexSmall(u32 argument) {
        const Regs::IndexBufferSmall small{argument};
        topology = static_cast<u32>(small.topology.Value());
        Draw(true, false, 1, small.first, small.count);
    }
    void DrawArrayInstanced(const Regs::VertexArray& array, bool subsequent) {
        topology = static_cast<u32>(array.topology.Value());
        if (!subsequent) {
            instance_count = 1;
        }
        mode = Mode::Instance;
        ++instance_count;
        Draw(false, false, 1, array.start, array.count);
    }
    void ProcessMethodCall(u32 method, u32 nonshadow_argument, u32 argument) {
        switch (method) {
        case ShadowControl:
            shadow[ShadowControl] = nonshadow_argument;
            return;
        case DrawBegin:
            return DrawBeginImpl();
        case DrawEnd:
            return DrawEndImpl(1, false);
        case IbCount:
            draw_indexed = true;
            return;
        case Ib16Subsequent:
            ++instance_count;
            [[fallthrough]];
        case Ib32First:
            return DrawIndexSmall(argument);
        case InlineIndex:
            return SetInline(4);
        case Inline2x16:
            return SetInline(8);
        case Inline4x8:
            return SetInline(16);
        case ArrayFirst:
            return DrawArrayInstanced(regs.vertex_array_instance_first, false);
        case ArraySubsequent:
            return DrawArrayInstanced(regs.vertex_array_instance_subsequent, true);
        default:
            return; // vertex_buffer.first/count, index_buffer.first and the state registers
        }
    }
    void CallMethod(u32 method, u32 method_argument) {
        const u32 argument = ProcessShadowRam(method, method_argument);
        ProcessDirtyRegisters(method, argument);
        ProcessMethodCall(method, method_argument, argument);
    }
    // gpu_split.cpp Execute
    void MethodEntry(u32 method, u32 argument, bool direct) {
        if (direct) {
            ConsumeSink();
            CallMethod(method, argument);
        } else if (!Executable(method)) {
            sink.emplace_back(method, argument);
        } else {
            ConsumeSink();
            CallMethod(method, argument);
        }
    }
    void MultiEntry(u32 method, const std::vector<u32>& words) {
        ConsumeSink();
        if (HasDeferredDraw() && !LoopMethod(method)) {
            DrawDeferred();
        }
        if ((method == InlineIndex || method == Inline2x16 || method == Inline4x8) &&
            Control() != Regs::ShadowRamControl::Replay) {
            if (words.empty()) {
                return;
            }
            ProcessDirtyRegisters(method, ProcessShadowRam(method, words.back()));
            const u32 per_word = method == InlineIndex ? 4 : method == Inline2x16 ? 8 : 16;
            SetInline(per_word * static_cast<u32>(words.size()));
            return;
        }
        for (const u32 word : words) {
            CallMethod(method, word);
        }
    }
    void FinishFrontMacro() {
        ConsumeSink();
        DrawDeferred();
    }
    void Fence() {
        events.push_back({true});
    }
};

/// The front, as maxwell_3d.cpp wires the tracker. `skip`: the tracker's answer is obeyed (the change) or not.
struct Front {
    Back& back;
    bool skip;
    std::array<u32, Regs::NUM_REGS> regs{};
    std::array<u32, Regs::NUM_REGS> shadow{};
    Regs::ShadowRamControl control{};
    bool draw_pending{true};
    bool instance_pending{true};
    bool macro_wrote{};
    Tracker loop;
    u32 skipped_ends{};
    u32 skipped_vertex{};

    bool Tracked() const {
        return control == Regs::ShadowRamControl::Track || control == Regs::ShadowRamControl::TrackWithFilter;
    }

    // FrontWrite
    void Write(u32 method, u32 argument, bool from_macro) {
        u32 value = argument;
        bool shadow_kept = true;
        if (Tracked()) {
            shadow_kept = shadow[method] == argument;
            shadow[method] = argument;
        } else if (control == Regs::ShadowRamControl::Replay) {
            value = shadow[method];
        }
        const bool loop_method = LoopMethod(method);
        if (!Executable(method)) {
            if (regs[method] == value && shadow_kept && !instance_pending) {
                return;
            }
            regs[method] = value;
            if (!loop_method) {
                instance_pending = false;
            }
            loop.NoteNonExecutableSent(from_macro);
        } else {
            if (loop.SkipExecutable(method, value, regs[method], shadow_kept) && skip) {
                (method == DrawEnd ? skipped_ends : skipped_vertex) += 1;
                macro_wrote |= from_macro;
                return;
            }
            instance_pending = loop_method;
            regs[method] = value;
            if (method == ShadowControl) {
                control = static_cast<Regs::ShadowRamControl>(argument);
                shadow[method] = argument;
            } else if ((FrontMethodClass::Of(method) & FrontMethodClass::OutsideDrawManager) == 0) {
                draw_pending = true;
            }
        }
        if (from_macro) {
            macro_wrote = true;
        }
        back.MethodEntry(method, argument, from_macro);
    }

    // FrontCallMultiMethod
    void Multi(u32 method, const std::vector<u32>& words) {
        loop.NoteMultiSent();
        instance_pending = LoopMethod(method);
        if ((method == InlineIndex || method == Inline2x16 || method == Inline4x8) &&
            control != Regs::ShadowRamControl::Replay) {
            if (!words.empty()) {
                if (Tracked()) {
                    shadow[method] = words.back();
                }
                regs[method] = words.back();
                loop.NoteDrawMode(method, words.back());
            }
            draw_pending = true;
        } else {
            for (const u32 argument : words) {
                u32 value = argument;
                if (Tracked()) {
                    shadow[method] = argument;
                } else if (control == Regs::ShadowRamControl::Replay) {
                    value = shadow[method];
                }
                regs[method] = value;
                loop.NoteDrawMode(method, value);
                if (!Executable(method)) {
                    continue;
                }
                if (method == ShadowControl) {
                    control = static_cast<Regs::ShadowRamControl>(argument);
                    shadow[method] = argument;
                } else {
                    draw_pending = true;
                }
            }
        }
        back.MultiEntry(method, words);
    }

    // The end of FrontRunMacro, for a macro that succeeded.
    void MacroEnd() {
        if (draw_pending) {
            draw_pending = false;
            instance_pending = false;
            macro_wrote = false;
            loop.NoteSinkConsumed();
            back.FinishFrontMacro();
        } else if (macro_wrote) {
            macro_wrote = false; // ClearNativeFailures only
        }
    }

    // A bind (SetNativeTuringMacroMode -> ResetFrontInstanceLoop): the methods in between reach the back without the
    // front (DmaPusher, FrontRunsMacros false). Only methods that leave the three skipped registers and the shadow
    // RAM alone here (Passthrough), as the front's register and shadow copies do not follow them either.
    void Bypass(u32 method, u32 argument) {
        loop.Reset();
        back.MethodEntry(method, argument, false);
        loop.Reset();
    }
};

u32 BeginWord(u32 instance_id, u32 topology) {
    Regs::Draw draw{};
    draw.begin = 0;
    draw.instance_id.Assign(static_cast<Regs::Draw::InstanceId>(instance_id));
    draw.topology.Assign(static_cast<Regs::PrimitiveTopology>(topology));
    return draw.begin;
}

/// Both fronts check, after each operation, that the tracker's beliefs hold on the back.
void CheckBeliefs(const Front& front) {
    if (front.loop.InInstanceLoop()) {
        REQUIRE(front.back.mode == Mode::Instance);
    }
    if (!front.loop.SinkPending()) {
        REQUIRE(front.back.sink.empty());
    }
}

struct Pair {
    Back full_back;
    Back skip_back;
    Front full{full_back, false, {}, {}, {}, true, true, false, {}, 0, 0};
    Front skipped{skip_back, true, {}, {}, {}, true, true, false, {}, 0, 0};

    template <typename F>
    void Do(F&& op) {
        op(full);
        op(skipped);
        CheckBeliefs(skipped);
    }
    void Write(u32 method, u32 argument, bool from_macro = false) {
        Do([&](Front& f) { f.Write(method, argument, from_macro); });
    }
    void Multi(u32 method, std::vector<u32> words) {
        Do([&](Front& f) { f.Multi(method, words); });
    }
    void MacroEnd() {
        Do([](Front& f) { f.MacroEnd(); });
    }
    void Fence() {
        Do([](Front& f) { f.back.Fence(); });
    }
    void Bypass(u32 method, u32 argument) {
        Do([&](Front& f) { f.Bypass(method, argument); });
    }
    /// Same draws, same order against the fences, same final draw state and registers.
    void CheckSame() {
        // End of a submission: a macro end flushes what is pending on both.
        Do([](Front& f) { f.back.FinishFrontMacro(); });
        REQUIRE(skip_back.events == full_back.events);
        REQUIRE(skip_back.mode == full_back.mode);
        REQUIRE(skip_back.instance_count == full_back.instance_count);
        REQUIRE(skip_back.draw_indexed == full_back.draw_indexed);
        REQUIRE(skip_back.inline_bytes == full_back.inline_bytes);
        REQUIRE(skip_back.topology == full_back.topology);
        REQUIRE(skip_back.shadow == full_back.shadow);
        for (u32 m = 0; m < Regs::NUM_REGS; ++m) {
            REQUIRE(skip_back.regs.reg_array[m] == full_back.regs.reg_array[m]);
        }
        // Every draw.end left out was one the back would only have accumulated.
        REQUIRE(skip_back.accumulated + skipped.skipped_ends == full_back.accumulated);
    }
};

constexpr u32 Subsequent = 1;
constexpr u32 First = 0;
constexpr u32 Unchanged = 2;

} // Anonymous namespace

TEST_CASE("Instance loop: draw.end inside the loop is not sent, the draw keeps its instances",
          "[front-instance-loop]") {
    Pair p;
    p.Write(VbCount, 6);
    p.Write(DrawBegin, BeginWord(First, 4));
    p.Write(DrawEnd, 0);
    for (int i = 0; i < 5; ++i) {
        p.Write(DrawBegin, BeginWord(Subsequent, 4));
        p.Write(VbCount, 6);
        p.Write(DrawEnd, 0);
    }
    p.Fence();
    p.Write(DrawBegin, BeginWord(First, 4)); // issues the deferred draw: 6 instances
    p.Write(DrawEnd, 0);                     // outside the loop: drawn, always sent
    p.CheckSame();
    CHECK(p.skipped.skipped_ends == 5);
    CHECK(p.skipped.skipped_vertex == 5);
    REQUIRE(p.skip_back.events.size() == 4);
    CHECK(p.skip_back.events[1].fence);
    CHECK(p.skip_back.events[2].instances == 6);
}

TEST_CASE("Instance loop: First, inline index and a different value are always sent", "[front-instance-loop]") {
    Pair p;
    p.Write(DrawBegin, BeginWord(First, 4));
    p.Write(DrawEnd, 0); // not in the loop
    p.Write(DrawBegin, BeginWord(Subsequent, 4));
    p.Write(DrawEnd, 7); // a different value
    p.Write(DrawBegin, BeginWord(Subsequent, 4));
    p.Write(InlineIndex, 0x03020100); // DrawMode::InlineIndex: draw.end draws
    p.Write(DrawEnd, 7);
    p.Write(DrawBegin, BeginWord(Unchanged, 4)); // keeps the mode (InlineIndex)
    p.Write(InlineIndex, 0x03020100);
    p.Write(DrawEnd, 7);
    p.CheckSame();
    CHECK(p.skipped.skipped_ends == 0);
}

TEST_CASE("Instance loop: a multi-word draw.begin is followed word by word", "[front-instance-loop]") {
    Pair p;
    p.Write(DrawBegin, BeginWord(First, 4));
    p.Write(DrawEnd, 0);
    p.Multi(DrawBegin, {BeginWord(Subsequent, 4), BeginWord(First, 4)}); // ends out of the loop
    p.Write(DrawEnd, 0);
    p.Multi(DrawBegin, {BeginWord(First, 4), BeginWord(Subsequent, 4)}); // ends in it
    p.Write(DrawEnd, 0);
    p.CheckSame();
    CHECK(p.skipped.skipped_ends == 1);
}

TEST_CASE("Instance loop: Replay applies the shadow word, which decides the loop", "[front-instance-loop]") {
    Pair p;
    p.Write(DrawBegin, BeginWord(First, 4)); // Track (0): the shadow keeps First
    p.Write(DrawEnd, 0);
    p.Write(ShadowControl, static_cast<u32>(Regs::ShadowRamControl::Replay));
    p.Write(DrawBegin, BeginWord(Subsequent, 4)); // the back applies the shadow's First
    p.Write(DrawEnd, 0);
    p.Write(ShadowControl, static_cast<u32>(Regs::ShadowRamControl::Track));
    p.Write(DrawBegin, BeginWord(Subsequent, 4));
    p.Write(ShadowControl, static_cast<u32>(Regs::ShadowRamControl::Replay));
    p.Write(DrawBegin, BeginWord(First, 4)); // the back applies the shadow's Subsequent
    p.Write(DrawEnd, 0);
    p.CheckSame();
    CHECK(p.skipped.skipped_ends == 1);
}

TEST_CASE("Instance loop: a write waiting in the method sink keeps the write that consumes it",
          "[front-instance-loop]") {
    Pair p;
    p.Write(DrawBegin, BeginWord(First, 4));
    p.Write(DrawEnd, 0);
    p.Write(DrawBegin, BeginWord(Subsequent, 4));
    p.Write(BaseInstance, 3); // waits in the sink; its ProcessDirtyRegisters issues the deferred draw
    p.Write(DrawEnd, 0);      // consumes it: sent
    p.Fence();                // so the draw comes before the fence
    p.CheckSame();
    CHECK(p.skipped.skipped_ends == 0);
}

TEST_CASE("Instance loop: methods the front does not read leave it out of the loop", "[front-instance-loop]") {
    Pair p;
    p.Write(DrawBegin, BeginWord(First, 4));
    p.Write(DrawEnd, 0);
    p.Write(DrawBegin, BeginWord(Subsequent, 4));
    p.Bypass(DrawBegin, BeginWord(First, 4)); // the back leaves the loop without the front seeing it
    p.Write(DrawEnd, 0);                      // must reach the back: it draws
    p.CheckSame();
    CHECK(p.skipped.skipped_ends == 0);
}

TEST_CASE("Instance loop: random streams draw the same with and without the skipped writes",
          "[front-instance-loop]") {
    const std::uint32_t seeds = 400;
    u32 total_ends = 0;
    u32 total_vertex = 0;
    for (std::uint32_t seed = 1; seed <= seeds; ++seed) {
        std::mt19937 rng(seed);
        const auto pick = [&rng](u32 n) { return static_cast<u32>(rng() % n); };
        Pair p;
        const auto begin_word = [&] {
            const u32 id = pick(8) < 5 ? Subsequent : pick(3); // mostly loops; First, Subsequent, Unchanged
            return BeginWord(id == 3 ? Unchanged : id, 1 + pick(2));
        };
        bool in_macro = false;
        for (int step = 0; step < 300; ++step) {
            const bool macro = in_macro;
            switch (pick(22)) {
            case 0: case 1: case 2: case 3:
                p.Write(DrawBegin, begin_word(), macro);
                break;
            case 4: case 5: case 6: case 7:
                p.Write(DrawEnd, pick(5) == 0 ? 1 : 0, macro);
                break;
            case 8: case 9:
                p.Write(pick(2) ? VbFirst : VbCount, pick(3), macro);
                break;
            case 10:
                p.Write(pick(2) ? IbCount : IbFirst, pick(3), macro);
                break;
            case 11: {
                const u32 methods[] = {InlineIndex, Inline2x16, Inline4x8, Ib32First, Ib16Subsequent, ArrayFirst,
                                       ArraySubsequent};
                p.Write(methods[pick(7)], static_cast<u32>(rng()), macro);
                break;
            }
            case 12: case 13:
                p.Write(pick(2) ? BaseInstance : BaseVertex, pick(3), macro);
                break;
            case 14:
                p.Write(ShadowControl, pick(4), macro);
                break;
            case 15: {
                if (in_macro) break; // a macro's writes are single words
                std::vector<u32> words(pick(4));
                for (auto& w : words) w = begin_word();
                p.Multi(DrawBegin, words);
                break;
            }
            case 16: {
                if (in_macro) break;
                const u32 methods[] = {DrawEnd, VbCount, InlineIndex, Inline2x16, Inline4x8, BaseInstance};
                std::vector<u32> words(pick(3));
                for (auto& w : words) w = pick(2);
                p.Multi(methods[pick(6)], words);
                break;
            }
            case 17:
                if (in_macro) p.MacroEnd();
                in_macro = !in_macro;
                break;
            case 18:
                if (!in_macro) p.Fence();
                break;
            case 19:
                if (!in_macro && p.skip_back.Control() == Regs::ShadowRamControl::Passthrough) {
                    const u32 methods[] = {DrawBegin, InlineIndex, Ib32First, ArrayFirst};
                    const u32 method = methods[pick(4)];
                    p.Bypass(method, method == DrawBegin ? begin_word() : static_cast<u32>(rng()));
                }
                break;
            default:
                // The pattern C-2 is about: an instance loop of draw.begin Subsequent and draw.end.
                p.Write(DrawBegin, BeginWord(Subsequent, 1), macro);
                p.Write(VbCount, 3, macro);
                p.Write(DrawEnd, 0, macro);
                break;
            }
        }
        if (in_macro) p.MacroEnd();
        p.CheckSame();
        total_ends += p.skipped.skipped_ends;
        total_vertex += p.skipped.skipped_vertex;
    }
    // The streams exercise the skips (a tracker that never skips would pass the comparisons above).
    CHECK(total_ends > 1000);
    CHECK(total_vertex > 1000);
}

TEST_CASE("Instance loop: with the policy off nothing is left out, as before C-2", "[front-instance-loop]") {
    // docs/native-shader-gaps.md S16.37: front_instance_loop=off. The same front as the skipping one, its tracker set
    // as Maxwell3D::Front sets it from the policy: every write reaches the back.
    Pair p;
    p.skipped.loop.SetSkipping(false);
    p.Write(VbCount, 6);
    p.Write(DrawBegin, BeginWord(First, 4));
    p.Write(DrawEnd, 0);
    for (int i = 0; i < 5; ++i) {
        p.Write(DrawBegin, BeginWord(Subsequent, 4));
        p.Write(VbCount, 6);
        p.Write(DrawEnd, 0);
    }
    p.Fence();
    p.Write(DrawBegin, BeginWord(First, 4));
    p.Write(DrawEnd, 0);
    p.CheckSame();
    CHECK(p.skipped.skipped_ends == 0);
    CHECK(p.skipped.skipped_vertex == 0);
    CHECK(p.skip_back.accumulated == p.full_back.accumulated);
    // The beliefs are still followed, and a Reset keeps the policy.
    CHECK(p.skipped.loop.InInstanceLoop() == false);
    p.Write(DrawBegin, BeginWord(Subsequent, 4));
    CHECK(p.skipped.loop.InInstanceLoop());
    p.skipped.loop.Reset();
    p.Write(DrawBegin, BeginWord(Subsequent, 4));
    p.Write(DrawEnd, 0);
    CHECK(p.skipped.skipped_ends == 0);
}

} // namespace Tegra::Engines
