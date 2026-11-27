// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// docs/critical-path-study.md 10.48 (E2-3): the pure parts of the policy e2_buffer_handoff, a declared performance
// experiment of the posted draw path (render_thread=on). E's half of a posted draw writes its buffer descriptors and its
// index and vertex binds into a flat record of the slot instead of the guest descriptor queue and the slot's command
// packet; the render thread, the one writer of that queue while draws post, writes them from the record. A buffer the
// cache deletes while a slot may still cite it is kept until the render thread played every packet that could and the
// GPU completed the tick it was recorded in. No Vulkan, no engine type: the buffer cache runtime instantiates these with
// its own handles and buffers, src/tests/video_core/e2_buffer_handoff.cpp (tools/frame-stats-harness) with models.

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "video_core/shader_build_stats.h"

namespace VideoCommon::E2BufferHandoff {

/// In the order of the policy's modes (core/policy_registry.h, kE2BufferHandoffModes).
enum class Mode : unsigned char { Off = 0, On = 1 };

/// The policy acts only on the posted path: with render_thread not on every draw runs as with off.
[[nodiscard]] constexpr bool Active(Mode mode, bool render_thread_on) noexcept {
    return mode == Mode::On && render_thread_on;
}

/// The mode as the policy spells it, for the log and the statistics line.
[[nodiscard]] constexpr const char* Name(Mode mode) noexcept {
    switch (mode) {
    case Mode::Off:
        return "off";
    case Mode::On:
        return "on";
    }
    return "off";
}

/// The part of a draw ConfigureSplitImpl runs (Vulkan::RenderHalves::Phase has the same order): the whole draw (every
/// draw but a posted one), E's half or R's half of a posted draw.
enum class Half : unsigned char { Whole = 0, E = 1, R = 2 };

/// E's half writes the buffer side into the slot's record, never into the guest descriptor queue. `slot_handoff`: the
/// slot was filled with the policy in effect (a posted draw); false for every other draw.
[[nodiscard]] constexpr bool RecordsOnE(Half half, bool slot_handoff) noexcept {
    return half == Half::E && slot_handoff;
}
/// R's half acquires the queue and writes the record's descriptors and geometry binds.
[[nodiscard]] constexpr bool WritesOnR(Half half, bool slot_handoff) noexcept {
    return half == Half::R && slot_handoff;
}
/// Whether this half acquires the guest descriptor queue (and closes the draw's ranges in it): with the record only R's
/// half; otherwise every half that runs the buffer side (the whole draw, E's half), as before.
[[nodiscard]] constexpr bool AcquiresQueue(Half half, bool slot_handoff) noexcept {
    return slot_handoff ? half == Half::R : half != Half::R;
}
/// E reads the queue's room before its half (PD2-E4-B2's catch-up for a slice overflow) only when its half acquires the
/// queue: with the policy in effect R owns it during posted draws and E must not read its cursor.
[[nodiscard]] constexpr bool EChecksQueueRoom(bool handoff) noexcept {
    return !handoff;
}

/// The vertex bindings a draw can bind (NUM_VERTEX_BUFFERS of the buffer cache).
inline constexpr std::size_t kVertexBindings = 32;

/// What E's half of one posted draw leaves for the render thread's half, by value, in the slot (one per ring place,
/// reused: Clear keeps the descriptors' capacity, so after the first draws of a session nothing is allocated). Handles
/// are the integer values of the API's handles. Written by E between Clear and the post, read by R after it took the
/// packet (the ring's publication orders the two); never both at once.
template <std::size_t Stages>
class BufferDrawRecord {
public:
    /// One buffer descriptor (uniform or storage), as UpdateDescriptorQueue::AddBuffer(handle, address, offset, size)
    /// takes it: the queue's own mode (descriptor buffer or not) decides its form when R writes it.
    struct Descriptor {
        std::uint64_t handle{};
        std::uint64_t address{};
        std::uint64_t offset{};
        std::uint64_t size{};
    };
    /// The descriptors one stage bound, in bind order: [begin, begin + count) of the record's descriptors.
    struct StageRange {
        std::uint32_t begin{};
        std::uint32_t count{};
    };
    struct IndexBind {
        bool valid{};
        std::uint64_t handle{};
        std::uint64_t offset{};
        std::uint32_t type{};
    };
    /// One vertex bind call: `count` bindings from binding `first`; their values at [at, at + count) of the arrays.
    struct VertexRun {
        std::uint32_t first{};
        std::uint32_t count{};
        std::uint32_t at{};
    };

    void Reserve(std::size_t entries) {
        descriptors.reserve(entries);
    }
    /// E, before its half: nothing of the slot's previous draw stays (the descriptors' memory does).
    void Clear() noexcept {
        descriptors.clear();
        stages.fill({});
        index = {};
        run_count = 0;
        vertex_used = 0;
        vertex_ext = false;
    }

    /// E: the descriptors of `stage` start here (BindHostStageBuffers of that stage follows); EndStage closes the range.
    void BeginStage(std::size_t stage) noexcept {
        stages[stage].begin = static_cast<std::uint32_t>(descriptors.size());
        stages[stage].count = 0;
    }
    void EndStage(std::size_t stage) noexcept {
        stages[stage].count = static_cast<std::uint32_t>(descriptors.size()) - stages[stage].begin;
    }
    void AddDescriptor(std::uint64_t handle, std::uint64_t address, std::uint64_t offset, std::uint64_t size) {
        descriptors.push_back({handle, address, offset, size});
    }

    /// E: the draw's index buffer (the last bind of the draw is the one the draw uses, as in the command buffer).
    void BindIndex(std::uint64_t handle, std::uint64_t offset, std::uint32_t type) noexcept {
        index = {true, handle, offset, type};
    }
    /// E: one vertex bind call, kept in call order. `ext`: the call binds sizes and strides too (extended dynamic state;
    /// a device property, the same for every call). False, with nothing kept, when the draw's vertex bindings would pass
    /// the record's room (more than kVertexBindings in one draw): the caller refuses the draw, never truncates it.
    [[nodiscard]] bool BindVertexRun(std::uint32_t first, std::span<const std::uint64_t> handles,
                                     std::span<const std::uint64_t> offsets, std::span<const std::uint64_t> sizes,
                                     std::span<const std::uint64_t> strides, bool ext) noexcept {
        const std::size_t count = handles.size();
        if (count == 0 || offsets.size() != count || (ext && (sizes.size() != count || strides.size() != count)) ||
            vertex_used + count > kVertexBindings || run_count == runs.size()) {
            return count == 0;
        }
        const auto at = static_cast<std::uint32_t>(vertex_used);
        for (std::size_t i = 0; i < count; ++i) {
            vertex_handles[at + i] = handles[i];
            vertex_offsets[at + i] = offsets[i];
            vertex_sizes[at + i] = ext ? sizes[i] : 0;
            vertex_strides[at + i] = ext ? strides[i] : 0;
        }
        runs[run_count++] = {first, static_cast<std::uint32_t>(count), at};
        vertex_used += count;
        vertex_ext = ext;
        return true;
    }

    [[nodiscard]] const StageRange& Stage(std::size_t stage) const noexcept {
        return stages[stage];
    }
    [[nodiscard]] std::size_t DescriptorCount() const noexcept {
        return descriptors.size();
    }
    [[nodiscard]] std::size_t DescriptorCapacity() const noexcept {
        return descriptors.capacity();
    }
    [[nodiscard]] const IndexBind& Index() const noexcept {
        return index;
    }
    [[nodiscard]] std::uint32_t RunCount() const noexcept {
        return run_count;
    }

    /// R: `add(handle, address, offset, size)` for each descriptor of `stage`, in E's order. Returns how many.
    template <class Add>
    std::uint32_t EmitStage(std::size_t stage, Add&& add) const {
        const StageRange range = stages[stage];
        for (std::uint32_t i = 0; i < range.count; ++i) {
            const Descriptor& entry = descriptors[range.begin + i];
            add(entry.handle, entry.address, entry.offset, entry.size);
        }
        return range.count;
    }

    /// R: the index bind, then each vertex bind call in E's order, as the buffer cache runtime's command sink takes
    /// them (IndexBind, VertexBuffers, VertexBuffersExt).
    template <class Sink>
    void EmitGeometry(Sink& sink) const {
        if (index.valid) {
            sink.IndexBind(index.handle, index.offset, index.type);
        }
        for (std::uint32_t i = 0; i < run_count; ++i) {
            const VertexRun& run = runs[i];
            const std::span<const std::uint64_t> handles{vertex_handles.data() + run.at, run.count};
            const std::span<const std::uint64_t> offsets{vertex_offsets.data() + run.at, run.count};
            if (vertex_ext) {
                sink.VertexBuffersExt(run.first, handles, offsets,
                                      std::span<const std::uint64_t>{vertex_sizes.data() + run.at, run.count},
                                      std::span<const std::uint64_t>{vertex_strides.data() + run.at, run.count});
            } else {
                sink.VertexBuffers(run.first, handles, offsets);
            }
        }
    }

private:
    std::vector<Descriptor> descriptors;
    std::array<StageRange, Stages> stages{};
    IndexBind index{};
    std::array<std::uint64_t, kVertexBindings> vertex_handles{};
    std::array<std::uint64_t, kVertexBindings> vertex_offsets{};
    std::array<std::uint64_t, kVertexBindings> vertex_sizes{};
    std::array<std::uint64_t, kVertexBindings> vertex_strides{};
    std::array<VertexRun, kVertexBindings> runs{};
    std::uint32_t run_count{};
    std::size_t vertex_used{};
    bool vertex_ext{};
};

/// The buffers the cache deleted while e2_buffer_handoff is in effect, kept until no posted packet and no GPU work can
/// use them (critical-path-study.md 10.48 item 2; never the delayed destruction ring, which frees after a number of
/// frames without asking the GPU). Two states:
///   WaitingRender: a packet up to `retire_packet` may cite it and R has not played it yet;
///   WaitingGpu:    R played every such packet; it was recorded in a tick <= `gpu_tick`, destroyed once that is free.
/// The GPU tick is always read after R's progress was seen (`played` before `tick`): R records packet P into the open
/// tick before it publishes P played, so a tick read after seeing P played is >= the tick P was recorded in.
/// Owner: the buffer cache runtime, under the buffer cache's mutex (E, or R in a lent body with E parked).
template <class Buffer>
class RenderBufferRetention {
public:
    enum class State : unsigned char { WaitingRender, WaitingGpu };

    struct Collected {
        std::size_t to_gpu{};    ///< WaitingRender -> WaitingGpu in this pass
        std::size_t destroyed{}; ///< WaitingGpu entries whose tick was free
    };

    /// At a deletion: `retire_packet` is the last packet that may cite the buffer (the posted one, or the draw E is
    /// preparing when the deletion happens inside its half); `played()` R's progress, `tick()` the open GPU tick.
    template <class Played, class Tick>
    void Retain(Buffer&& buffer, std::uint64_t retire_packet, Played&& played, Tick&& tick) {
        if (played() >= retire_packet) {
            entries.push_back({State::WaitingGpu, retire_packet, tick(), std::move(buffer)});
        } else {
            entries.push_back({State::WaitingRender, retire_packet, 0, std::move(buffer)});
        }
    }

    /// At the frame end (after the catch-up and the semaphore refresh) and at each retention: the entries R passed go
    /// to the GPU wait, the ones whose tick is free are destroyed. `is_free(tick)`: the scheduler's completion.
    template <class Played, class Tick, class IsFree>
    Collected Collect(Played&& played, Tick&& tick, IsFree&& is_free) {
        Collected result;
        if (entries.empty()) {
            return result;
        }
        const std::uint64_t played_now = played();
        std::optional<std::uint64_t> tick_now; // read once, and only after `played_now`
        for (std::size_t at = 0; at < entries.size();) {
            Entry& entry = entries[at];
            if (entry.state == State::WaitingRender && played_now >= entry.retire_packet) {
                if (!tick_now) {
                    tick_now = tick();
                }
                entry.state = State::WaitingGpu;
                entry.gpu_tick = *tick_now;
                ++result.to_gpu;
            }
            if (entry.state == State::WaitingGpu && is_free(entry.gpu_tick)) {
                if (at + 1 != entries.size()) {
                    entries[at] = std::move(entries.back());
                }
                entries.pop_back();
                ++result.destroyed;
                continue;
            }
            ++at;
        }
        return result;
    }

    /// Shutdown only, after the render thread stopped (every packet played) and the device idled (every tick done):
    /// destroys what is left. Returns how many.
    std::size_t ClearAfterIdle() {
        const std::size_t count = entries.size();
        entries.clear();
        return count;
    }

    [[nodiscard]] std::size_t Count(State state) const noexcept {
        std::size_t count = 0;
        for (const Entry& entry : entries) {
            count += entry.state == state ? 1 : 0;
        }
        return count;
    }
    [[nodiscard]] std::size_t Size() const noexcept {
        return entries.size();
    }

private:
    struct Entry {
        State state;
        std::uint64_t retire_packet;
        std::uint64_t gpu_tick;
        Buffer buffer;
    };
    std::vector<Entry> entries;
};

/// The window counts of the "Render thread" line's e2_buffer_handoff part (relaxed; taken by the statistics report).
struct Snapshot {
    std::uint64_t records{};      ///< posted draws whose buffer side went through the slot's record (statistics on)
    std::uint64_t descriptors{};  ///< buffer descriptors R wrote from records (statistics on)
    std::uint64_t refused{};      ///< binds a record cannot hold, or stage ranges R found it did not fill: must be 0
    std::uint64_t retained{};     ///< deleted buffers that entered the retention
    std::uint64_t to_gpu{};       ///< of those, passed by R (to the GPU wait)
    std::uint64_t destroyed{};    ///< destroyed with their tick free
    std::uint64_t cleared{};      ///< destroyed at shutdown after the device idled
};

struct Counters {
    std::atomic<std::uint64_t> records{}, descriptors{}, refused{}, retained{}, to_gpu{}, destroyed{}, cleared{};
    /// Gauges, stored at each collection: entries waiting for R, waiting for the GPU.
    std::atomic<std::uint64_t> waiting_render{}, waiting_gpu{};

    static void Add(std::atomic<std::uint64_t>& counter, std::uint64_t value) noexcept {
        counter.fetch_add(value, std::memory_order_relaxed);
    }
    [[nodiscard]] Snapshot Take() noexcept {
        const auto take = [](std::atomic<std::uint64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
        Snapshot s;
        s.records = take(records);
        s.descriptors = take(descriptors);
        s.refused = take(refused);
        s.retained = take(retained);
        s.to_gpu = take(to_gpu);
        s.destroyed = take(destroyed);
        s.cleared = take(cleared);
        return s;
    }
};
/// The emulator's (one rasterizer).
inline Counters counters;

/// The e2_buffer_handoff part of the "Render thread" line: empty with the policy off; with it on, always said (zeros
/// included). `render_thread_on`: the policy acts only on the posted path.
[[nodiscard]] inline std::string FormatLine(const Snapshot& c, double seconds, Mode mode, bool render_thread_on,
                                            std::uint64_t waiting_render, std::uint64_t waiting_gpu) {
    if (mode == Mode::Off) {
        return {};
    }
    std::string line = std::string{"; e2_buffer_handoff="} + Name(mode);
    if (!render_thread_on) {
        return line + ": inactive (render_thread is not on)";
    }
    using ShaderBuildStats::Fixed;
    const auto per_second = [&](std::uint64_t value) {
        return Fixed(seconds > 0.0 ? static_cast<double>(value) / seconds : 0.0, 0) + "/s";
    };
    line += ": draws with a buffer record " + per_second(c.records) + " (descriptors written by R " +
            per_second(c.descriptors) + "), record faults (must be 0) " + std::to_string(c.refused) +
            "; deleted buffers retained " + per_second(c.retained) + ", passed by R " + per_second(c.to_gpu) +
            ", destroyed with their tick free " + per_second(c.destroyed) + ", waiting now for R " +
            std::to_string(waiting_render) + ", for the GPU " + std::to_string(waiting_gpu);
    if (c.cleared != 0) {
        line += ", cleared after the device idled " + std::to_string(c.cleared);
    }
    return line;
}

} // namespace VideoCommon::E2BufferHandoff
