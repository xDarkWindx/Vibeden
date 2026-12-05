// SPDX-FileCopyrightText: Copyright 2025 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <cstring>

#include "common/algorithm.h"
#include "common/assert.h"
#include "common/logging.h"
#include "video_core/back_thread_stats.h"
#include "video_core/engines/engine_upload.h"
#include "video_core/guest_memory.h"
#include "video_core/memory_manager.h"
#include "video_core/rasterizer_interface.h"
#include "video_core/textures/decoders.h"

namespace Tegra::Engines::Upload {

State::State(MemoryManager& memory_manager_, Registers& regs_)
    : regs{regs_}, memory_manager{memory_manager_} {}

State::~State() = default;

void State::BindRasterizer(VideoCore::RasterizerInterface* rasterizer_) {
    rasterizer = rasterizer_;
}

void State::ProcessExec(const bool is_linear_) {
    if (held_words != 0) [[unlikely]] {
        // inline_upload_runs: a word is held only when the next ring entry writes the port again, which flushes it; a
        // new upload finding held words would lose them (must not happen).
        if (VideoCommon::InlineUploadRuns::NoteDropped(VideoCommon::BackStats::shared.inline_upload_runs, held_words)) {
            LOG_ERROR(HW_GPU, "[InlineUploadRuns] a new upload found {} held words of {:#x} not written (offsets {} to {})",
                      held_words, regs.dest.Address(), flushed_offset, write_offset);
        }
        held_words = 0;
    }
    write_offset = 0;
    flushed_offset = 0;
    copy_size = regs.line_length_in * regs.line_count;
    inner_buffer.resize_destructive(copy_size);
    is_linear = is_linear_;
}

void State::ProcessData(const u32 data, const bool is_last_call) {
    const u32 sub_copy_size = (std::min)(4U, copy_size - write_offset);
    std::memcpy(&inner_buffer[write_offset], &data, sub_copy_size);
    write_offset += sub_copy_size;
    if (!is_last_call) {
        return;
    }
    if (DefersPartialFlush()) {
        FlushPartial();
        return;
    }
    ProcessData(inner_buffer);
}

void State::ProcessDataRun(const u32* data, size_t num_data) {
    if (num_data == 0) {
        return;
    }
    if (!DefersPartialFlush()) {
        for (size_t i = 0; i < num_data; ++i) {
            ProcessData(data[i], true);
        }
        return;
    }
    for (size_t i = 0; i < num_data; ++i) {
        const u32 remaining = write_offset < copy_size ? copy_size - write_offset : 0;
        const u32 sub_copy_size = (std::min)(4U, remaining);
        if (sub_copy_size == 0) {
            break;
        }
        std::memcpy(inner_buffer.data() + write_offset, &data[i], sub_copy_size);
        write_offset += sub_copy_size;
    }
    FlushPartial();
}

void State::FlushPartial() {
    if (!DefersPartialFlush()) {
        return;
    }
    const u32 count = write_offset - flushed_offset;
    if (held_words != 0) [[unlikely]] {
        // inline_upload_runs: this flush writes a run; it must stay in one page (InlineUploadRuns::MayHold).
        const GPUVAddr address = regs.dest.Address() + flushed_offset;
        const bool rates = VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split,
                                                          VideoCommon::BackStatsSelection::Level::Medium);
        if (VideoCommon::InlineUploadRuns::NoteFlush(VideoCommon::BackStats::shared.inline_upload_runs, held_words,
                                                     address, count, rates)) {
            LOG_ERROR(HW_GPU, "[InlineUploadRuns] a run of {} held words at {:#x} ({} bytes) crosses a page", held_words,
                      address, count);
        }
        held_words = 0;
    }
    if (count) {
        rasterizer->AccelerateInlineToMemory(regs.dest.Address() + flushed_offset, count,
            std::span<const u8>{inner_buffer.data() + flushed_offset, count});
        flushed_offset = write_offset;
    }
}

VideoCommon::InlineUploadRuns::Hold State::TryHoldWord() {
    namespace IR = VideoCommon::InlineUploadRuns;
    if (!DefersPartialFlush()) {
        return IR::Hold::NotPort;
    }
    if (!IR::MayHold(true, regs.dest.Address(), flushed_offset, write_offset, copy_size)) {
        return IR::Hold::PageOrEnd;
    }
    ++held_words;
    return IR::Hold::Hold;
}

bool State::LastWordIs(u32 value) const {
    if (write_offset == 0) {
        return false;
    }
    // The last word the upload took, whole or the first bytes of it at the end of the upload (ProcessData).
    const u32 begin = (write_offset - 1) & ~3U;
    return std::memcmp(&inner_buffer[begin], &value, write_offset - begin) == 0;
}

bool State::PatchLastWord(u32 placeholder, u32 value) {
    // docs/critical-path-study.md 8.6, SL-5: a carried word whose slot the back read back (a partial last word).
    if (!LastWordIs(placeholder)) {
        return false; // The word went nowhere (past the end of the upload), or another word came after it
    }
    const u32 begin = (write_offset - 1) & ~3U;
    const u32 bytes = write_offset - begin;
    std::memcpy(&inner_buffer[begin], &value, bytes);
    if (!DefersPartialFlush() || flushed_offset != write_offset) {
        return false; // Written with the rest of the upload, from the buffer
    }
    rasterizer->AccelerateInlineToMemory(regs.dest.Address() + begin, bytes,
                                         std::span<const u8>{inner_buffer.data() + begin, bytes});
    return true;
}

void State::ProcessData(const u32* data, size_t num_data) {
    if (native_partial && is_linear && regs.line_count == 1) {
        // Words taken one at a time (not the last call) wait in inner_buffer from flushed_offset: write them before the
        // run below, which starts at write_offset and moves flushed_offset past them.
        FlushPartial();
        const auto count = std::min<size_t>(num_data * sizeof(u32), copy_size - write_offset);
        if (count) {
            rasterizer->AccelerateInlineToMemory(regs.dest.Address() + write_offset, count,
                std::span<const u8>{reinterpret_cast<const u8*>(data), count});
            write_offset += static_cast<u32>(count);
            flushed_offset = write_offset;
        }
        return;
    }
    std::span<const u8> read_buffer(reinterpret_cast<const u8*>(data), num_data * sizeof(u32));
    ProcessData(read_buffer);
}

void State::ProcessData(std::span<const u8> read_buffer) {
    const GPUVAddr address{regs.dest.Address()};
    if (is_linear) {
        for (size_t line = 0; line < regs.line_count; ++line) {
            const GPUVAddr dest_line = address + line * regs.dest.pitch;
            std::span<const u8> buffer(read_buffer.data() + line * regs.line_length_in,
                                       regs.line_length_in);
            rasterizer->AccelerateInlineToMemory(dest_line, regs.line_length_in, buffer);
        }
    } else {
        u32 width = regs.dest.width;
        u32 x_elements = regs.line_length_in;
        u32 x_offset = regs.dest.x;
        const u32 bpp_shift = Common::FoldRight(
            4U, [](u32 x, u32 y) { return (std::min)(x, static_cast<u32>(std::countr_zero(y))); },
            width, x_elements, x_offset, static_cast<u32>(address));
        width >>= bpp_shift;
        x_elements >>= bpp_shift;
        x_offset >>= bpp_shift;
        const u32 bytes_per_pixel = 1U << bpp_shift;
        const std::size_t dst_size = Tegra::Texture::CalculateSize(
            true, bytes_per_pixel, width, regs.dest.height, regs.dest.depth,
            regs.dest.BlockHeight(), regs.dest.BlockDepth());

        Tegra::Memory::GpuGuestMemoryScoped<u8,
                                            Tegra::Memory::GuestMemoryFlags::SafeReadCachedWrite>
            tmp(memory_manager, address, dst_size, &tmp_buffer);

        Tegra::Texture::SwizzleSubrect(tmp, read_buffer, bytes_per_pixel, width, regs.dest.height,
                                       regs.dest.depth, x_offset, regs.dest.y, x_elements,
                                       regs.line_count, regs.dest.BlockHeight(),
                                       regs.dest.BlockDepth(), regs.line_length_in);
    }
}

} // namespace Tegra::Engines::Upload
