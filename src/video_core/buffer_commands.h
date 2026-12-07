// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <initializer_list>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "video_core/shader_build_stats.h"

// docs/draw-path-plan.md 29, step E1 (policy buffer_commands): the buffer side of a draw by value. What the Vulkan buffer
// cache runtime records into the scheduler (index, vertex and transform feedback binds; copies, barriers, clears, the null
// buffer fill) is written as commands into a packet while a draw scope is open, and replayed into the same scheduler calls
// in the same order. Shape after xDarkWindx/xFritchx c36d853 vk_mem_stage.h (MemStage, Cmd, DrawPacket): own design here
// (fixed records and one payload area, a gate in the scheduler instead of an SPSC ring, a verify mode).
//
// The interface every party implements (the packet encodes, the Vulkan executor records, the Describer writes a canonical
// log for verify and the tests); handles are opaque 64-bit words (VkBuffer by value), offsets and sizes as Vulkan takes them:
//     OutsideRenderPass()                                    RequestOutsideRenderPassOperationContext
//     CopyInOrder(src, dst, barrier, copies)                 vkCmdCopyBuffer between the in-order barriers (UploadFlow)
//     CopyReordered(src, dst, copies)                        the same copy into the upload command buffer
//     PreCopyBarrier(), PostCopyBarrier()                    the copy barriers
//     ClearBuffer(dst, offset, size, value)                  barrier, vkCmdFillBuffer, barrier
//     FillWhole(buffer)                                      vkCmdFillBuffer of a whole buffer (the null buffer)
//     IndexBind(buffer, offset, type)                        the draw path's index bind (draw_shortcuts decide at replay)
//     IndexBindForget(buffer, offset, type)                  an index bind the scheduler does not remember (quads, null)
//     VertexBuffer(index, buffer, offset)                    vkCmdBindVertexBuffers, one binding
//     VertexBufferExt(index, buffer, offset, size, stride)   vkCmdBindVertexBuffers2EXT, one binding
//     VertexBuffers(first, buffers, offsets)                 vkCmdBindVertexBuffers, a range
//     VertexBuffersExt(first, buffers, offsets, sizes, strides)
//     TransformFeedback(index, buffer, offset, size)         vkCmdBindTransformFeedbackBuffersEXT, one binding
//     TransformFeedbacks(buffers, offsets, sizes)            the same from binding 0
//
// Order (the proof the Vulkan side relies on): the packet is replayed (a) at the end of the draw scope, before anything that
// reads the recorded order (the descriptor push, render targets, the draw), and (b) before any scheduler entry that records
// or reads recording state, by a gate in that entry (FlushReason): whatever a caller outside the packet records lands after
// the commands staged before it, as in the direct order. Ticks are not changed by staging: only Flush/Finish advance the
// tick, and both are gated, so the staging buffers and buffer stamps taken while staging name the command buffer the
// replay records into.
//
// Lifetime: in E1 the replay is immediate (same thread, same draw), so a handle in the packet is alive at the replay as it
// was in the direct order. A later cross-thread replay (E2) needs what is NOT here: every buffer and staging buffer a packet
// names must stay alive until the scheduler tick that recorded the packet completes (the reference stamps buffers with a
// "packet tick" and frees a stamp only when that tick is done), the tick must be the render thread's, and the draw_shortcuts
// index state must move with the scheduler (it is read at replay already, IndexBind).
//
// Pure (standard library only), so the tests run THE encoder, replay, comparator and stager the emulator runs
// (src/tests/video_core/buffer_commands.cpp, built by tools/frame-stats-harness). One thread: nothing here is atomic.
namespace VideoCommon::BufferCommands {

enum class Kind : std::uint8_t {
    OutsideRenderPass,
    CopyInOrder,
    CopyReordered,
    PreCopyBarrier,
    PostCopyBarrier,
    ClearBuffer,
    FillWhole,
    IndexBind,
    IndexBindForget,
    VertexBuffer,
    VertexBufferExt,
    VertexBuffers,
    VertexBuffersExt,
    TransformFeedback,
    TransformFeedbacks,
    Count,
};
inline constexpr std::size_t KindCount = static_cast<std::size_t>(Kind::Count);

[[nodiscard]] constexpr const char* KindName(Kind kind) {
    constexpr std::array<const char*, KindCount> names{
        "outside render pass", "copy in order", "copy reordered", "pre-copy barrier", "post-copy barrier",
        "clear buffer",        "fill whole",    "index bind",     "index bind (forget)", "vertex buffer",
        "vertex buffer ext",   "vertex buffers", "vertex buffers ext", "transform feedback", "transform feedbacks"};
    const auto index = static_cast<std::size_t>(kind);
    return index < KindCount ? names[index] : "?";
}

/// One buffer copy, as VkBufferCopy holds it.
struct Copy {
    std::uint64_t src_offset;
    std::uint64_t dst_offset;
    std::uint64_t size;
    friend bool operator==(const Copy&, const Copy&) = default;
};

/// One command: a fixed record. Arrays (copies, vertex and transform feedback bindings) live in the packet's payload area,
/// `count` elements from word `payload`. Field use by kind: see the encoder below.
struct Command {
    Kind kind{Kind::Count};
    std::uint8_t flag{};  ///< CopyInOrder: the barrier
    std::uint16_t unused0{};
    std::uint32_t index{}; ///< binding index or first binding
    std::uint32_t word{};  ///< index type, stride or clear value
    std::uint32_t count{}; ///< elements in the payload
    std::uint32_t payload{};
    std::uint32_t unused1{};
    std::uint64_t handle{};
    std::uint64_t offset{};
    std::uint64_t size{};
};
static_assert(sizeof(Command) == 48);

/// When the stager replays a pending packet before an append (capacity policy, below).
inline constexpr std::size_t kFlushCommands = 1024;
inline constexpr std::size_t kFlushPayloadWords = 64 * 1024;

/// The packet of one draw: append-only records and payload words. Capacity is kept across draws (Clear keeps it), so a warm
/// packet allocates nothing; a vector that grows is counted (Grows). The stager replays a packet that reached kFlushCommands
/// or kFlushPayloadWords before the next append (counted as FlushReason::Full), so a packet never grows past one draw's worth
/// plus one command.
class Packet {
public:
    void OutsideRenderPass() {
        Push({.kind = Kind::OutsideRenderPass});
    }
    void CopyInOrder(std::uint64_t src, std::uint64_t dst, bool barrier, std::span<const Copy> copies) {
        Command command{.kind = Kind::CopyInOrder, .flag = static_cast<std::uint8_t>(barrier ? 1 : 0), .handle = src,
                        .offset = dst};
        PutCopies(command, copies);
        Push(command);
    }
    void CopyReordered(std::uint64_t src, std::uint64_t dst, std::span<const Copy> copies) {
        Command command{.kind = Kind::CopyReordered, .handle = src, .offset = dst};
        PutCopies(command, copies);
        Push(command);
    }
    void PreCopyBarrier() {
        Push({.kind = Kind::PreCopyBarrier});
    }
    void PostCopyBarrier() {
        Push({.kind = Kind::PostCopyBarrier});
    }
    void ClearBuffer(std::uint64_t dst, std::uint32_t offset, std::uint64_t size, std::uint32_t value) {
        Push({.kind = Kind::ClearBuffer, .word = value, .handle = dst, .offset = offset, .size = size});
    }
    void FillWhole(std::uint64_t buffer) {
        Push({.kind = Kind::FillWhole, .handle = buffer});
    }
    void IndexBind(std::uint64_t buffer, std::uint64_t offset, std::uint32_t type) {
        Push({.kind = Kind::IndexBind, .word = type, .handle = buffer, .offset = offset});
    }
    void IndexBindForget(std::uint64_t buffer, std::uint64_t offset, std::uint32_t type) {
        Push({.kind = Kind::IndexBindForget, .word = type, .handle = buffer, .offset = offset});
    }
    void VertexBuffer(std::uint32_t index, std::uint64_t buffer, std::uint32_t offset) {
        Push({.kind = Kind::VertexBuffer, .index = index, .handle = buffer, .offset = offset});
    }
    void VertexBufferExt(std::uint32_t index, std::uint64_t buffer, std::uint32_t offset, std::uint32_t size,
                         std::uint32_t stride) {
        Push({.kind = Kind::VertexBufferExt, .index = index, .word = stride, .handle = buffer, .offset = offset, .size = size});
    }
    void VertexBuffers(std::uint32_t first, std::span<const std::uint64_t> buffers, std::span<const std::uint64_t> offsets) {
        Command command{.kind = Kind::VertexBuffers, .index = first};
        PutArrays(command, buffers, {offsets});
        Push(command);
    }
    void VertexBuffersExt(std::uint32_t first, std::span<const std::uint64_t> buffers, std::span<const std::uint64_t> offsets,
                          std::span<const std::uint64_t> sizes, std::span<const std::uint64_t> strides) {
        Command command{.kind = Kind::VertexBuffersExt, .index = first};
        PutArrays(command, buffers, {offsets, sizes, strides});
        Push(command);
    }
    void TransformFeedback(std::uint32_t index, std::uint64_t buffer, std::uint32_t offset, std::uint32_t size) {
        Push({.kind = Kind::TransformFeedback, .index = index, .handle = buffer, .offset = offset, .size = size});
    }
    void TransformFeedbacks(std::span<const std::uint64_t> buffers, std::span<const std::uint64_t> offsets,
                            std::span<const std::uint64_t> sizes) {
        Command command{.kind = Kind::TransformFeedbacks};
        PutArrays(command, buffers, {offsets, sizes});
        Push(command);
    }

    [[nodiscard]] bool Empty() const noexcept {
        return commands.empty();
    }
    [[nodiscard]] std::span<const Command> Commands() const noexcept {
        return commands;
    }
    [[nodiscard]] std::span<const std::uint64_t> Payload() const noexcept {
        return payload;
    }
    /// The bytes the packet holds (records and payload).
    [[nodiscard]] std::size_t Bytes() const noexcept {
        return commands.size() * sizeof(Command) + payload.size() * sizeof(std::uint64_t);
    }
    /// Whether the stager must replay this packet before appending (capacity policy).
    [[nodiscard]] bool Full() const noexcept {
        return commands.size() >= kFlushCommands || payload.size() >= kFlushPayloadWords;
    }
    /// Empties the packet and keeps its capacity.
    void Clear() noexcept {
        commands.clear();
        payload.clear();
    }
    /// Times a vector of the packet had to grow (a warm packet does not).
    [[nodiscard]] std::uint64_t Grows() const noexcept {
        return grows;
    }

private:
    void Push(const Command& command) {
        if (commands.size() == commands.capacity()) {
            ++grows;
        }
        commands.push_back(command);
    }
    void ReservePayload(std::size_t words) {
        if (payload.size() + words > payload.capacity()) [[unlikely]] {
            ++grows;
            const std::size_t doubled = payload.capacity() * 2;
            const std::size_t needed = payload.size() + words;
            payload.reserve(doubled > needed ? doubled : needed);
        }
    }
    void PutCopies(Command& command, std::span<const Copy> copies) {
        command.count = static_cast<std::uint32_t>(copies.size());
        const std::size_t base = payload.size();
        command.payload = static_cast<std::uint32_t>(base);
        const std::size_t words = copies.size() * 3;
        if (words == 0) {
            return;
        }
        ReservePayload(words);
        payload.resize(base + words);
        std::uint64_t* dst = payload.data() + base;
        for (const Copy& copy : copies) {
            *dst++ = copy.src_offset;
            *dst++ = copy.dst_offset;
            *dst++ = copy.size;
        }
    }
    void PutArrays(Command& command, std::span<const std::uint64_t> buffers,
                   std::initializer_list<std::span<const std::uint64_t>> rest) {
        for (const auto& array : rest) {
            if (array.size() != buffers.size()) [[unlikely]] {
                // A binding without its offset (or size, stride) would replay garbage: refuse, loudly.
                throw std::invalid_argument("BufferCommands: binding arrays of different lengths");
            }
        }
        const std::size_t count = buffers.size();
        command.count = static_cast<std::uint32_t>(count);
        const std::size_t base = payload.size();
        command.payload = static_cast<std::uint32_t>(base);
        if (count == 0) {
            return;
        }
        const std::size_t total = count * (1 + rest.size());
        ReservePayload(total);
        payload.resize(base + total);
        std::uint64_t* dst = payload.data() + base;
        std::memcpy(dst, buffers.data(), count * sizeof(std::uint64_t));
        dst += count;
        for (const auto& array : rest) {
            std::memcpy(dst, array.data(), count * sizeof(std::uint64_t));
            dst += count;
        }
    }

    std::vector<Command> commands;
    std::vector<std::uint64_t> payload;
    std::uint64_t grows{};
};

/// Calls `sink` with the packet's commands, in order. Copies are handed as a span of decoded copies in a thread-local scratch
/// kept across replays (no allocation once warm); bindings as spans into the payload.
template <class Sink>
void Replay(const Packet& packet, Sink& sink) {
    const std::span<const std::uint64_t> words = packet.Payload();
    thread_local std::vector<Copy> copies;
    const auto take_copies = [&](const Command& command) -> std::span<const Copy> {
        copies.resize(command.count);
        for (std::uint32_t i = 0; i < command.count; ++i) {
            const std::size_t at = command.payload + std::size_t{i} * 3;
            copies[i] = Copy{words[at], words[at + 1], words[at + 2]};
        }
        return copies;
    };
    const auto array = [&](const Command& command, std::size_t which) {
        return words.subspan(command.payload + which * command.count, command.count);
    };
    for (const Command& command : packet.Commands()) {
        switch (command.kind) {
        case Kind::OutsideRenderPass:
            sink.OutsideRenderPass();
            break;
        case Kind::CopyInOrder:
            sink.CopyInOrder(command.handle, command.offset, command.flag != 0, take_copies(command));
            break;
        case Kind::CopyReordered:
            sink.CopyReordered(command.handle, command.offset, take_copies(command));
            break;
        case Kind::PreCopyBarrier:
            sink.PreCopyBarrier();
            break;
        case Kind::PostCopyBarrier:
            sink.PostCopyBarrier();
            break;
        case Kind::ClearBuffer:
            sink.ClearBuffer(command.handle, static_cast<std::uint32_t>(command.offset), command.size, command.word);
            break;
        case Kind::FillWhole:
            sink.FillWhole(command.handle);
            break;
        case Kind::IndexBind:
            sink.IndexBind(command.handle, command.offset, command.word);
            break;
        case Kind::IndexBindForget:
            sink.IndexBindForget(command.handle, command.offset, command.word);
            break;
        case Kind::VertexBuffer:
            sink.VertexBuffer(command.index, command.handle, static_cast<std::uint32_t>(command.offset));
            break;
        case Kind::VertexBufferExt:
            sink.VertexBufferExt(command.index, command.handle, static_cast<std::uint32_t>(command.offset),
                                 static_cast<std::uint32_t>(command.size), command.word);
            break;
        case Kind::VertexBuffers:
            sink.VertexBuffers(command.index, array(command, 0), array(command, 1));
            break;
        case Kind::VertexBuffersExt:
            sink.VertexBuffersExt(command.index, array(command, 0), array(command, 1), array(command, 2), array(command, 3));
            break;
        case Kind::TransformFeedback:
            sink.TransformFeedback(command.index, command.handle, static_cast<std::uint32_t>(command.offset),
                                   static_cast<std::uint32_t>(command.size));
            break;
        case Kind::TransformFeedbacks:
            sink.TransformFeedbacks(array(command, 0), array(command, 1), array(command, 2));
            break;
        case Kind::Count:
            throw std::logic_error("BufferCommands: a command of no kind in a packet");
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// The canonical log (verify and the tests).

/// Writes each call as [kind | words << 8, words...] into one vector kept across draws: every argument in the order of the
/// interface, arrays after their length. Written from the call's own arguments, by code that shares nothing with the packet's
/// encoder or decoder, so that comparing the log of the direct calls with the log of the replayed packet catches a wrong
/// encoding.
class Describer {
public:
    void OutsideRenderPass() {
        Put(Kind::OutsideRenderPass, {});
    }
    void CopyInOrder(std::uint64_t src, std::uint64_t dst, bool barrier, std::span<const Copy> copies) {
        PutCopies(Kind::CopyInOrder, {src, dst, barrier ? 1u : 0u}, copies);
    }
    void CopyReordered(std::uint64_t src, std::uint64_t dst, std::span<const Copy> copies) {
        PutCopies(Kind::CopyReordered, {src, dst}, copies);
    }
    void PreCopyBarrier() {
        Put(Kind::PreCopyBarrier, {});
    }
    void PostCopyBarrier() {
        Put(Kind::PostCopyBarrier, {});
    }
    void ClearBuffer(std::uint64_t dst, std::uint32_t offset, std::uint64_t size, std::uint32_t value) {
        Put(Kind::ClearBuffer, {dst, offset, size, value});
    }
    void FillWhole(std::uint64_t buffer) {
        Put(Kind::FillWhole, {buffer});
    }
    void IndexBind(std::uint64_t buffer, std::uint64_t offset, std::uint32_t type) {
        Put(Kind::IndexBind, {buffer, offset, type});
    }
    void IndexBindForget(std::uint64_t buffer, std::uint64_t offset, std::uint32_t type) {
        Put(Kind::IndexBindForget, {buffer, offset, type});
    }
    void VertexBuffer(std::uint32_t index, std::uint64_t buffer, std::uint32_t offset) {
        Put(Kind::VertexBuffer, {index, buffer, offset});
    }
    void VertexBufferExt(std::uint32_t index, std::uint64_t buffer, std::uint32_t offset, std::uint32_t size,
                         std::uint32_t stride) {
        Put(Kind::VertexBufferExt, {index, buffer, offset, size, stride});
    }
    void VertexBuffers(std::uint32_t first, std::span<const std::uint64_t> buffers, std::span<const std::uint64_t> offsets) {
        PutArrays(Kind::VertexBuffers, first, true, {buffers, offsets});
    }
    void VertexBuffersExt(std::uint32_t first, std::span<const std::uint64_t> buffers, std::span<const std::uint64_t> offsets,
                          std::span<const std::uint64_t> sizes, std::span<const std::uint64_t> strides) {
        PutArrays(Kind::VertexBuffersExt, first, true, {buffers, offsets, sizes, strides});
    }
    void TransformFeedback(std::uint32_t index, std::uint64_t buffer, std::uint32_t offset, std::uint32_t size) {
        Put(Kind::TransformFeedback, {index, buffer, offset, size});
    }
    void TransformFeedbacks(std::span<const std::uint64_t> buffers, std::span<const std::uint64_t> offsets,
                            std::span<const std::uint64_t> sizes) {
        PutArrays(Kind::TransformFeedbacks, 0, false, {buffers, offsets, sizes});
    }

    [[nodiscard]] std::span<const std::uint64_t> Log() const noexcept {
        return log;
    }
    [[nodiscard]] bool Empty() const noexcept {
        return log.empty();
    }
    void Clear() noexcept {
        log.clear();
    }

private:
    void Head(Kind kind, std::size_t words) {
        log.push_back(static_cast<std::uint64_t>(kind) | (static_cast<std::uint64_t>(words) << 8));
    }
    void Put(Kind kind, std::initializer_list<std::uint64_t> words) {
        Head(kind, words.size());
        log.insert(log.end(), words.begin(), words.end());
    }
    void PutCopies(Kind kind, std::initializer_list<std::uint64_t> words, std::span<const Copy> copies) {
        Head(kind, words.size() + 1 + copies.size() * 3);
        log.insert(log.end(), words.begin(), words.end());
        log.push_back(copies.size());
        for (const Copy& copy : copies) {
            log.insert(log.end(), {copy.src_offset, copy.dst_offset, copy.size});
        }
    }
    void PutArrays(Kind kind, std::uint32_t first, bool with_first,
                   std::initializer_list<std::span<const std::uint64_t>> arrays) {
        std::size_t words = (with_first ? 1 : 0) + 1;
        for (const auto& array : arrays) {
            words += array.size();
        }
        Head(kind, words);
        if (with_first) {
            log.push_back(first);
        }
        log.push_back(arrays.begin()->size());
        for (const auto& array : arrays) {
            log.insert(log.end(), array.begin(), array.end());
        }
    }

    std::vector<std::uint64_t> log;
};

/// Calls `sink` with the commands of a Describer log, in its order (verify records the direct result from it when the packet
/// differs). A log that does not parse throws: it is never written by anything but Describer.
template <class Sink>
void ReplayLog(std::span<const std::uint64_t> log, Sink& sink) {
    thread_local std::vector<Copy> copies;
    std::size_t at = 0;
    while (at < log.size()) {
        const auto kind = static_cast<Kind>(log[at] & 0xff);
        const std::size_t words = static_cast<std::size_t>(log[at] >> 8);
        if (at + 1 + words > log.size()) {
            throw std::logic_error("BufferCommands: a truncated describer log");
        }
        const std::span<const std::uint64_t> w = log.subspan(at + 1, words);
        at += 1 + words;
        const auto u32 = [&](std::size_t i) { return static_cast<std::uint32_t>(w[i]); };
        const auto take_copies = [&](std::size_t from) -> std::span<const Copy> {
            copies.resize(static_cast<std::size_t>(w[from]));
            for (std::size_t i = 0; i < copies.size(); ++i) {
                copies[i] = Copy{w[from + 1 + i * 3], w[from + 2 + i * 3], w[from + 3 + i * 3]};
            }
            return copies;
        };
        // arrays: `count` at w[from], then `n` arrays of `count` words
        const auto array = [&](std::size_t from, std::size_t which) {
            const std::size_t count = static_cast<std::size_t>(w[from]);
            return w.subspan(from + 1 + which * count, count);
        };
        switch (kind) {
        case Kind::OutsideRenderPass:
            sink.OutsideRenderPass();
            break;
        case Kind::CopyInOrder:
            sink.CopyInOrder(w[0], w[1], w[2] != 0, take_copies(3));
            break;
        case Kind::CopyReordered:
            sink.CopyReordered(w[0], w[1], take_copies(2));
            break;
        case Kind::PreCopyBarrier:
            sink.PreCopyBarrier();
            break;
        case Kind::PostCopyBarrier:
            sink.PostCopyBarrier();
            break;
        case Kind::ClearBuffer:
            sink.ClearBuffer(w[0], u32(1), w[2], u32(3));
            break;
        case Kind::FillWhole:
            sink.FillWhole(w[0]);
            break;
        case Kind::IndexBind:
            sink.IndexBind(w[0], w[1], u32(2));
            break;
        case Kind::IndexBindForget:
            sink.IndexBindForget(w[0], w[1], u32(2));
            break;
        case Kind::VertexBuffer:
            sink.VertexBuffer(u32(0), w[1], u32(2));
            break;
        case Kind::VertexBufferExt:
            sink.VertexBufferExt(u32(0), w[1], u32(2), u32(3), u32(4));
            break;
        case Kind::VertexBuffers:
            sink.VertexBuffers(u32(0), array(1, 0), array(1, 1));
            break;
        case Kind::VertexBuffersExt:
            sink.VertexBuffersExt(u32(0), array(1, 0), array(1, 1), array(1, 2), array(1, 3));
            break;
        case Kind::TransformFeedback:
            sink.TransformFeedback(u32(0), w[1], u32(2), u32(3));
            break;
        case Kind::TransformFeedbacks:
            sink.TransformFeedbacks(array(0, 0), array(0, 1), array(0, 2));
            break;
        case Kind::Count:
        default:
            throw std::logic_error("BufferCommands: a describer log entry of no kind");
        }
    }
}

/// The first difference between two Describer logs, command by command.
struct Difference {
    std::uint32_t command{};  ///< position of the command in the packet
    Kind expected{Kind::Count}; ///< the direct call's kind (Count: the direct order had no command there)
    Kind got{Kind::Count};      ///< the replayed command's kind (Count: the packet had no command there)
    std::uint32_t word{};     ///< first differing word of the command (0: the length or the kind)
};

struct Comparison {
    std::uint32_t commands{};    ///< commands compared (the longer of the two)
    std::uint32_t differences{}; ///< commands that differ, a missing or an extra one included
    std::array<Difference, 4> first{};
    std::uint32_t kept{};        ///< entries of `first` filled
};

/// Compares the log of what the direct path calls (`expected`) with the log of the replayed packet (`got`): kind, every
/// handle, offset, size, flag and payload word of each command, in order.
[[nodiscard]] inline Comparison Compare(std::span<const std::uint64_t> expected, std::span<const std::uint64_t> got) {
    Comparison result;
    std::size_t a = 0;
    std::size_t b = 0;
    const auto note = [&](const Difference& difference) {
        ++result.differences;
        if (result.kept < result.first.size()) {
            result.first[result.kept++] = difference;
        }
    };
    while (a < expected.size() || b < got.size()) {
        const bool has_a = a < expected.size();
        const bool has_b = b < got.size();
        const std::size_t words_a = has_a ? static_cast<std::size_t>(expected[a] >> 8) : 0;
        const std::size_t words_b = has_b ? static_cast<std::size_t>(got[b] >> 8) : 0;
        const Kind kind_a = has_a ? static_cast<Kind>(expected[a] & 0xff) : Kind::Count;
        const Kind kind_b = has_b ? static_cast<Kind>(got[b] & 0xff) : Kind::Count;
        if (!has_a || !has_b || expected[a] != got[b]) {
            note({result.commands, kind_a, kind_b, 0});
        } else {
            for (std::size_t i = 1; i <= words_a; ++i) {
                if (a + i >= expected.size() || b + i >= got.size() || expected[a + i] != got[b + i]) {
                    note({result.commands, kind_a, kind_b, static_cast<std::uint32_t>(i)});
                    break;
                }
            }
        }
        ++result.commands;
        a += has_a ? 1 + words_a : 0;
        b += has_b ? 1 + words_b : 0;
    }
    return result;
}

// ---------------------------------------------------------------------------------------------------------------------
// The mode, the gate and the stager.

/// The mode of the Vulkan buffer cache runtime (the policy buffer_commands is retired, docs/critical-path-study.md 10.7.3:
/// the runtime stages under render_thread=on and records direct otherwise; Verify is the tests' comparison mode only).
enum class Mode : std::uint8_t { Direct = 0, Staged = 1, Verify = 2 };

[[nodiscard]] constexpr const char* ModeName(Mode mode) {
    return mode == Mode::Direct ? "direct" : mode == Mode::Staged ? "staged" : mode == Mode::Verify ? "verify" : "?";
}

/// Why a pending packet was replayed before the end of its draw scope: a caller outside the packet reached the scheduler
/// (the gate of the entry, by the class of the entry), the runtime called a direct path itself, or the packet was full.
enum class FlushReason : std::uint8_t {
    SchedulerRecord,     ///< Record / RecordWithUploadBuffer
    SchedulerRenderPass, ///< RequestRenderpass, RequestOutsideRenderPassOperationContext, deferred clears
    SchedulerSubmit,     ///< Flush, Finish, DispatchWork, WaitWorker
    SchedulerState,      ///< state updates and reads (pipeline, rescaling, index bind, descriptor chunk, render pass active)
    ComputePass,         ///< the runtime's index conversion passes (quad, uint8): recorded direct
    QuadIndexTable,      ///< the quad index table grows (it finishes the scheduler)
    Full,                ///< capacity policy
    Count,
};
inline constexpr std::size_t FlushReasonCount = static_cast<std::size_t>(FlushReason::Count);

[[nodiscard]] constexpr const char* FlushReasonName(FlushReason reason) {
    constexpr std::array<const char*, FlushReasonCount> names{"scheduler record", "render pass", "submit", "scheduler state",
                                                             "compute pass",     "quad index table", "full"};
    const auto index = static_cast<std::size_t>(reason);
    return index < FlushReasonCount ? names[index] : "?";
}

/// What the scheduler's gate calls: replay the pending packet now. Set on the scheduler only while a packet is pending (so
/// with direct it is never set and the gate is one load and one predictable branch per gated entry).
class PendingHook {
public:
    virtual void FlushPending(FlushReason reason) = 0;

protected:
    ~PendingHook() = default;
};

/// The counters of the "Buffer commands" line (the back thread's own; written only while statistics are on).
struct Stats {
    Mode mode{Mode::Direct};
    std::uint64_t scopes{};         ///< draw scopes opened
    std::uint64_t scopes_staged{};  ///< ... with at least one command staged
    std::uint64_t commands{};
    std::uint64_t bytes{};
    std::uint64_t replays{};        ///< packets replayed (scope end and forced)
    std::array<std::uint64_t, FlushReasonCount> forced{};
    std::uint64_t verify_commands{};
    std::uint64_t verify_differences{};      ///< in this window
    std::uint64_t verify_differences_total{}; ///< process total, never taken (the alarm)
    std::uint64_t grows_total{};              ///< process total
    std::uint64_t dropped_total{}; ///< PD2-E1-D1: packets dropped after their replay threw (process total)
    [[nodiscard]] Stats Take() {
        Stats taken = *this;
        scopes = scopes_staged = commands = bytes = replays = verify_commands = verify_differences = 0;
        forced = {};
        return taken;
    }
};
inline Stats stats;

[[nodiscard]] inline std::string FormatLine(const Stats& s, double seconds) {
    using ShaderBuildStats::Fixed;
    const auto per_second = [&](std::uint64_t value) {
        return Fixed(seconds > 0.0 ? static_cast<double>(value) / seconds : 0.0, 0) + "/s";
    };
    const auto per_staged = [&](std::uint64_t value) {
        return Fixed(s.scopes_staged != 0 ? static_cast<double>(value) / static_cast<double>(s.scopes_staged) : 0.0, 1);
    };
    std::string line = std::string{"Buffer commands (PD-2 E1, draw-path-plan 29, buffer_commands="} + ModeName(s.mode) +
                       "): draws " +
                       per_second(s.scopes) + ", staged " + per_second(s.scopes_staged) + "; per staged draw: commands " +
                       per_staged(s.commands) + ", bytes " + per_staged(s.bytes) + ", replays " + per_staged(s.replays) +
                       "; replayed early by caller:";
    for (std::size_t reason = 0; reason < FlushReasonCount; ++reason) {
        line += std::string{reason != 0 ? ", " : " "} + FlushReasonName(static_cast<FlushReason>(reason)) + " " +
                per_second(s.forced[reason]);
    }
    line += "; packet grows so far " + std::to_string(s.grows_total) + ", dropped after a failed replay " +
            std::to_string(s.dropped_total) + "; verify: commands " +
            per_second(s.verify_commands) + ", differences " + per_second(s.verify_differences) + ", so far " +
            std::to_string(s.verify_differences_total) + " (must be 0)";
    return line;
}

/// What a replay found under verify (the runtime logs the first differences within its budget).
struct ReplayResult {
    Comparison comparison;
    bool checked{};
};

/// docs/draw-path-plan.md 29.7 (PD2-E4-B4): the commands of one posted slot belong to the packet E prepared it for. E begins
/// each use of the slot (the previous use's commands go), detaches into it, and the render thread asks for the commands of
/// its packet: an E half that failed before its detach exposes nothing, never the slot's previous commands.
class SlotCommands {
public:
    /// E, at the slot's reuse for packet `number`.
    void Begin(std::uint64_t number) {
        packet.Clear();
        generation = number;
        detached = false;
    }
    /// E's half: where Stager::Detach puts the draw's commands.
    [[nodiscard]] Packet& Target() {
        detached = true;
        return packet;
    }
    /// The render thread: the commands of packet `number`; empty when the slot belongs to another packet or nothing was
    /// detached.
    [[nodiscard]] const Packet& For(std::uint64_t number) const {
        static const Packet empty;
        return generation == number && detached ? packet : empty;
    }
    [[nodiscard]] const Packet& Raw() const {
        return packet;
    }

private:
    Packet packet;
    std::uint64_t generation{};
    bool detached{};
};

/// The runtime's side of the mechanism: the packet, the draw scope, and the order of the replays. `Executor` is what records
/// (the Vulkan runtime; a reference recorder in the tests): the interface above, plus Arm() (set the scheduler's gate: a
/// packet is pending) and Disarm() (clear it: called before every replay). Mode Direct: Stage is never asked (the runtime
/// tests Open() first) and nothing here runs.
class Stager {
public:
    explicit Stager(Mode mode_ = Mode::Direct) : mode{mode_} {}

    [[nodiscard]] Mode GetMode() const noexcept {
        return mode;
    }
    /// PD2-E4-B2 (render_thread=on): a full packet grows instead of being replayed (a replay from E's half would reach the
    /// scheduler, and wait for the render thread, while E holds the buffer cache's mutex). Counted as packet grows.
    void SetGrowOnly(bool grow) noexcept {
        grow_only = grow;
    }
    /// The test of every staged site: true only inside a draw scope of a staged or verify runtime.
    [[nodiscard]] bool Open() const noexcept {
        return open;
    }
    /// Opens the draw scope (a no-op under Direct). `counting`: statistics on.
    void Begin(bool counting_) {
        if (mode == Mode::Direct) {
            return;
        }
        open = true;
        counting = counting_;
        staged_in_scope = false;
        if (counting) {
            ++stats.scopes;
        }
    }
    /// Writes one call into the packet (and, under verify, into the direct log). When the packet goes from empty to pending
    /// the executor arms the scheduler's gate (Executor::Arm). A full packet is replayed first (FlushReason::Full).
    template <class Call, class Executor>
    ReplayResult Stage(Call&& call, Executor& executor) {
        ReplayResult result;
        if (packet.Full() && !grow_only) {
            result = Flush(FlushReason::Full, executor);
        }
        if (packet.Empty()) {
            executor.Arm();
        }
        call(packet);
        if (mode == Mode::Verify) {
            call(direct_log);
        }
        staged_in_scope = true;
        return result;
    }
    /// Whether commands wait for a replay (false while one runs: a gate reached from the replay itself must not start
    /// another; docs/draw-path-plan.md 29 E4b, the render thread's gate on E).
    [[nodiscard]] bool Pending() const noexcept {
        return !packet.Empty() && !replaying;
    }
    /// Replays the pending packet now (a caller outside it reached the scheduler, or the packet is full).
    template <class Executor>
    ReplayResult Flush(FlushReason reason, Executor& executor) {
        if (counting && !packet.Empty()) {
            ++stats.forced[static_cast<std::size_t>(reason)];
        }
        return Replay(executor);
    }
    /// Closes the draw scope: replays what is pending.
    template <class Executor>
    ReplayResult End(Executor& executor) {
        if (!open) {
            return {};
        }
        // PD2-E1-D2: closed before the replay, so that a replay that throws leaves no open scope behind it (a later Emit
        // outside the draw would join the packet).
        open = false;
        ReplayResult result = Replay(executor);
        if (counting && staged_in_scope) {
            ++stats.scopes_staged;
        }
        return result;
    }
    [[nodiscard]] const Packet& GetPacket() const noexcept {
        return packet;
    }
    /// docs/draw-path-plan.md 29 (PD-2 E4b): closes the draw scope without a replay and hands the pending commands to `out`
    /// (emptied first), for the render thread to replay at the draw's place (Replay). Under verify the direct log is dropped
    /// (a posted draw is not compared; counted by the caller's statistics as a scope). Returns whether a command went.
    template <class Executor>
    bool Detach(Packet& out, Executor& executor) {
        executor.Disarm();
        out.Clear();
        if (!open) {
            return false;
        }
        open = false;
        if (counting && staged_in_scope) {
            ++stats.scopes_staged;
        }
        std::swap(out, packet);
        packet.Clear();
        direct_log.Clear();
        return !out.Empty();
    }

private:
    template <class Executor>
    ReplayResult Replay(Executor& executor) {
        ReplayResult result;
        // The gate first: the executor's own scheduler calls must not come back here. Also when the packet is empty: a call
        // that threw while being encoded leaves the gate armed over an empty packet.
        executor.Disarm();
        if (packet.Empty()) {
            return result;
        }
        replaying = true;
        // PD2-E1-D1: a replay that throws has recorded a prefix of the packet; the packet is dropped (counted), never
        // replayed again, so no prefix is recorded twice. The exception goes on to the caller.
        struct EndReplay {
            Stager& stager;
            int exceptions;
            ~EndReplay() {
                stager.replaying = false;
                if (std::uncaught_exceptions() > exceptions) {
                    stager.packet.Clear();
                    stager.direct_log.Clear();
                    ++stats.dropped_total;
                }
            }
        } end_replay{*this, std::uncaught_exceptions()};
        if (counting) {
            ++stats.replays;
            stats.commands += packet.Commands().size();
            stats.bytes += packet.Bytes();
        }
        if (mode == Mode::Verify) {
            replay_log.Clear();
            BufferCommands::Replay(packet, replay_log);
            result.comparison = Compare(direct_log.Log(), replay_log.Log());
            result.checked = true;
            if (counting) {
                stats.verify_commands += result.comparison.commands;
                stats.verify_differences += result.comparison.differences;
            }
            stats.verify_differences_total += result.comparison.differences;
        }
        if (result.comparison.differences != 0) {
            // The direct result is recorded (the packet is wrong): the image stays the one of direct.
            ReplayLog(direct_log.Log(), executor);
        } else {
            BufferCommands::Replay(packet, executor);
        }
        stats.grows_total += packet.Grows() - grows_seen;
        grows_seen = packet.Grows();
        packet.Clear();
        direct_log.Clear();
        return result;
    }

    Mode mode;
    bool open{};
    bool counting{};
    bool staged_in_scope{};
    std::uint64_t grows_seen{};
    bool replaying{};
    bool grow_only{};
    Packet packet;
    Describer direct_log;
    Describer replay_log;
};

} // namespace VideoCommon::BufferCommands
