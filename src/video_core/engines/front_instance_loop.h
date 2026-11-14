// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>

#include "video_core/engines/maxwell_3d.h"

// C-2 (docs/ocarina-walk-design.md 38 and 41.1): what the split's front (Maxwell3D::FrontWrite) knows of the back's
// draw manager, to leave out three instance loop writes the back would do nothing with. Own port of Frizti/Fritchii
// bd27dc7 (itself from zortos293/Lichii#178): the same rule, plus the guards of 41.1 and the method sink below.
//
// A write is left out only when the back would change nothing by running it (gpu_split.cpp Execute, Kind::Method,
// then Maxwell3D::CallMethod):
//  - the register already holds the value and the shadow RAM keeps its word (ProcessShadowRam, ProcessDirtyRegisters);
//  - the three methods are instance loop methods, so ProcessDirtyRegisters issues no deferred draw for them;
//  - the draw manager ignores vertex_buffer.first and .count (DrawManager::ProcessMethodCall, `break`; DrawEnd reads
//    the registers), and draw.end in DrawMode::Instance only counts statistics (DrawManager::DrawEnd, !force_draw);
//  - no dirty flag table has an entry for the three registers (dirty_flags.cpp, vk_state_tracker.cpp,
//    gl_state_tracker.cpp);
//  - the back's method sink of the engine is empty: a sent executable write consumes it first, which can issue a
//    deferred draw (ConsumeSinkImpl -> ProcessDirtyRegisters -> DrawDeferred), so a write is never left out while
//    a non-executable write may still wait there.
// The unsafe error is the front believing the back is in an instance loop when it is not: a real draw.end would be
// dropped. So instance_loop becomes true only through a draw.begin with instance id Subsequent that the front itself
// interpreted and sent, and anything the front does not interpret word by word calls Reset().
namespace Tegra::Engines::FrontInstanceLoop {

class Tracker {
public:
    /// An executable write the front interpreted, before it is sent. `value` is the word the back applies (after the
    /// shadow RAM), `current` the register's value the back holds before it, `shadow_kept` that the shadow RAM keeps
    /// its word. Returns true when the write must not be sent.
    [[nodiscard]] bool SkipExecutable(std::uint32_t method, std::uint32_t value, std::uint32_t current,
                                      bool shadow_kept) noexcept {
        NoteDrawMode(method, value);
        if (skipping && Skips(method, value, current, shadow_kept)) {
            return true;
        }
        sink_pending = false; // Sent: the back consumes the engine's sink before it runs the method
        return false;
    }

    /// A non-executable write the front sends: the back queues it in the method sink, unless a macro wrote it (a
    /// macro's write consumes the sink and runs at once, gpu_split.cpp Execute, Direct).
    void NoteNonExecutableSent(bool from_macro) noexcept {
        sink_pending = !from_macro;
    }

    /// A multi-method entry the front sends: the back consumes the sink first and runs its words without it.
    void NoteMultiSent() noexcept {
        sink_pending = false;
    }

    /// A call the front queues that consumes the sink on the back (FinishFrontMacro, the failed macro's call).
    void NoteSinkConsumed() noexcept {
        sink_pending = false;
    }

    /// The draw mode one word leaves the back's draw manager in, `value` as the back applies it. DrawBegin: instance
    /// id First leaves an instance loop (DrawMode::General), Subsequent enters one, the other ids keep the mode;
    /// SetInlineIndexBuffer: DrawMode::InlineIndex. DrawArrayInstanced also enters DrawMode::Instance, but the front
    /// keeps its belief there: only a draw.begin it read sets the loop (the error is on the safe side).
    void NoteDrawMode(std::uint32_t method, std::uint32_t value) noexcept {
        switch (method) {
        case MAXWELL3D_REG_INDEX(draw.begin): {
            Maxwell3D::Regs::Draw draw{};
            draw.begin = value;
            if (draw.instance_id == Maxwell3D::Regs::Draw::InstanceId::First) {
                instance_loop = false;
            } else if (draw.instance_id == Maxwell3D::Regs::Draw::InstanceId::Subsequent) {
                instance_loop = true;
            }
            break;
        }
        case MAXWELL3D_REG_INDEX(draw_inline_index):
        case MAXWELL3D_REG_INDEX(inline_index_2x16.even):
        case MAXWELL3D_REG_INDEX(inline_index_4x8.index0):
            instance_loop = false;
            break;
        default:
            break;
        }
    }

    /// Policy front_instance_loop (docs/native-shader-gaps.md S16.37), set when the front's state is created: with
    /// false nothing is left out and every write is sent, as before C-2 (84c9e69c). The beliefs are still followed;
    /// they decide nothing then. Reset does not change it.
    void SetSkipping(bool enabled) noexcept {
        skipping = enabled;
    }

    /// The front lost track of the back: something reached the back without the front interpreting it word by word,
    /// or the front's state starts over. Assume the worst of both.
    void Reset() noexcept {
        instance_loop = false;
        sink_pending = true;
    }

    [[nodiscard]] bool InInstanceLoop() const noexcept {
        return instance_loop;
    }
    [[nodiscard]] bool SinkPending() const noexcept {
        return sink_pending;
    }

private:
    [[nodiscard]] bool Skips(std::uint32_t method, std::uint32_t value, std::uint32_t current,
                             bool shadow_kept) const noexcept {
        switch (method) {
        case MAXWELL3D_REG_INDEX(draw.end):
            if (!instance_loop) {
                return false; // Outside the loop DrawEnd draws
            }
            break;
        case MAXWELL3D_REG_INDEX(vertex_buffer.first):
        case MAXWELL3D_REG_INDEX(vertex_buffer.count):
            break;
        default:
            return false;
        }
        return shadow_kept && current == value && !sink_pending;
    }

    /// The back's draw manager is in DrawMode::Instance.
    bool instance_loop{};
    /// The back's method sink of this engine may hold writes. True at the start: the front assumes the worst.
    bool sink_pending{true};
    /// Policy front_instance_loop=on (the default).
    bool skipping{true};
};

} // namespace Tegra::Engines::FrontInstanceLoop
