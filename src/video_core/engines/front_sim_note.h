// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>

#include "video_core/engines/front_method_class.h"
#include "video_core/macro_read_md.h"
#include "video_core/macro_read_sim.h"

// docs/draw-path-plan.md 14.1 (MD-0) and 14.3 (MD): what an executable 3D entry the front just sent does to guest
// memory, as far as the front knows, noted after the entry was committed (so that its position is after any snapshot
// taken before it). `words`: the const_buffer.buffer words of the entry; `regs`: the front's registers after the entry.
// The executable 3D methods that write guest memory (read from Maxwell3D::ProcessMethodCall and the draw manager):
//   const_buffer.buffer[0..15]  an upload of `words` words at the buffer address plus the offset before the increment
//   report_semaphore.query      a report: 16 bytes at the report_semaphore address
//   launch_dma, inline_data     an upload to a range the front does not follow: an unranged writer
//   wait_for_idle               a host-level wait (MD drops its snapshots; the MD-0 simulation does not follow it)
//   everything the draw manager handles (draw.begin/end, vertex and index buffers, inline index, instanced draws,
//   draw_texture, clear_surface, topology_override): a draw, which writes render targets, storage and streamout
// The others write no guest memory: fragment_barrier, tiled_cache_barrier, invalidate_texture_data_cache
// (caches only), sync_info (a syncpoint), render_enable.mode (a read), clear_report_value (a query counter),
// bind_groups (a binding), shadow_ram_control, load_mme.*, falcon[4] and the native root table methods.
namespace Tegra::Engines::FrontSimNote {

/// What the notes of an entry are told to (docs/draw-path-plan.md 14.1 and 14.3). The classification below is one body for
/// the statistics simulation and the MD mechanism; a sink decides what each class does to its own state.
///   Upload(address, value, position)  one 4-byte word of upload at a GPU address, with its value
///   Report(address, position)         the 16 bytes of a 3D report
///   Draw(position)                    an entry the draw manager handles
///   Unranged(position)                a writer whose range the front does not follow
///   HostWait(position)                a host-level wait (the 3D wait_for_idle)
template <class Sink>
inline void NoteSent(Sink& sink, const std::uint32_t* regs, std::uint32_t method, const std::uint32_t* values,
                     std::uint32_t words, std::uint64_t position) {
    constexpr std::uint32_t cb_data = MAXWELL3D_REG_INDEX(const_buffer.buffer);
    if (method >= cb_data && method < cb_data + 16) {
        std::uint64_t address = (std::uint64_t{regs[MAXWELL3D_REG_INDEX(const_buffer.address_high)]} << 32) |
                                regs[MAXWELL3D_REG_INDEX(const_buffer.address_low)];
        address += regs[MAXWELL3D_REG_INDEX(const_buffer.offset)] - std::uint64_t{words} * sizeof(std::uint32_t);
        for (std::uint32_t word = 0; word < words; ++word) {
            sink.Upload(address + std::uint64_t{word} * sizeof(std::uint32_t), values != nullptr ? values[word] : 0,
                        position);
        }
    } else if ((FrontMethodClass::Of(method) & FrontMethodClass::OutsideDrawManager) == 0) {
        sink.Draw(position);
    } else if (method == MAXWELL3D_REG_INDEX(report_semaphore.query)) {
        sink.Report((std::uint64_t{regs[MAXWELL3D_REG_INDEX(report_semaphore.address_high)]} << 32) |
                        regs[MAXWELL3D_REG_INDEX(report_semaphore.address_low)],
                    position);
    } else if (method == MAXWELL3D_REG_INDEX(launch_dma) || method == MAXWELL3D_REG_INDEX(inline_data)) {
        sink.Unranged(position);
    } else if (method == MAXWELL3D_REG_INDEX(wait_for_idle)) {
        sink.HostWait(position);
    }
}

/// The statistics simulation (MD-0): it does not follow host waits and does not need the values.
struct SimSink {
    VideoCommon::MacroReadSim::Simulation& sim;
    void Upload(std::uint64_t address, std::uint32_t, std::uint64_t position) { sim.NoteUpload(address, position); }
    void Report(std::uint64_t address, std::uint64_t position) { sim.NoteReport(address, position); }
    void Draw(std::uint64_t position) { sim.NoteDraw(position); }
    void Unranged(std::uint64_t position) { sim.NoteUnranged(position); }
    void HostWait(std::uint64_t) {}
};

inline void NoteSentMethod(VideoCommon::MacroReadSim::Simulation& sim, const std::uint32_t* regs, std::uint32_t method,
                           std::uint32_t words, std::uint64_t position) {
    SimSink sink{sim};
    NoteSent(sink, regs, method, nullptr, words, position);
}

/// The MD mechanism (14.3). `Env`: Generation(), AddressSpace() and DevicePage() of the 3D engine's memory manager.
template <class Env>
struct MdSink {
    VideoCommon::MacroReadMd::Mechanism& mechanism;
    Env& env;
    void Upload(std::uint64_t address, std::uint32_t value, std::uint64_t position) {
        mechanism.NoteUpload(env, address, value, position);
    }
    void Report(std::uint64_t address, std::uint64_t position) { mechanism.NoteWrite(env, address, 16, position); }
    void Draw(std::uint64_t) {} // draws do not drop snapshots (14 item 5)
    void Unranged(std::uint64_t position) {
        mechanism.NoteUnranged(position, VideoCommon::MacroReadSim::Source::Inline3D);
    }
    void HostWait(std::uint64_t) { mechanism.NoteHostWait(VideoCommon::MacroReadSim::Source::HostWait3DIdle); }
};

template <class Env>
inline void NoteSentMethod(VideoCommon::MacroReadMd::Mechanism& mechanism, Env& env, const std::uint32_t* regs,
                           std::uint32_t method, const std::uint32_t* values, std::uint32_t words,
                           std::uint64_t position) {
    MdSink<Env> sink{mechanism, env};
    NoteSent(sink, regs, method, values, words, position);
}

} // namespace Tegra::Engines::FrontSimNote
