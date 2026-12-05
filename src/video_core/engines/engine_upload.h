// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <optional>
#include <span>

#include "common/bit_field.h"
#include "common/common_types.h"
#include "common/scratch_buffer.h"
#include "video_core/inline_upload_runs.h"

namespace Tegra {
class MemoryManager;
}

namespace VideoCore {
class RasterizerInterface;
}

namespace Tegra::Engines::Upload {

struct Registers {
    u32 line_length_in;
    u32 line_count;

    struct {
        u32 address_high;
        u32 address_low;
        u32 pitch;
        union {
            BitField<0, 4, u32> block_width;
            BitField<4, 4, u32> block_height;
            BitField<8, 4, u32> block_depth;
        };
        u32 width;
        u32 height;
        u32 depth;
        u32 layer;
        u32 x;
        u32 y;

        GPUVAddr Address() const {
            return (GPUVAddr{address_high} << 32) | GPUVAddr{address_low};
        }

        u32 BlockWidth() const {
            return block_width.Value();
        }

        u32 BlockHeight() const {
            return block_height.Value();
        }

        u32 BlockDepth() const {
            return block_depth.Value();
        }
    } dest;
};

class State {
public:
    explicit State(MemoryManager& memory_manager_, Registers& regs_);
    ~State();

    void SetNativePartialTransfers(bool enabled) { native_partial = enabled; }
    void ProcessExec(bool is_linear_);
    void ProcessData(u32 data, bool is_last_call);
    void ProcessData(const u32* data, size_t num_data);
    void ProcessDataRun(const u32* data, size_t num_data);

    /// Native partial transfers write each flushed chunk straight to memory, so data words may be
    /// buffered (is_last_call = false) and flushed together with FlushPartial().
    [[nodiscard]] bool DefersPartialFlush() const {
        return native_partial && is_linear && regs.line_count == 1;
    }
    void FlushPartial();
    /// inline_upload_runs=run (docs/draw-path-plan.md 32.199): the data word about to be taken, which the next ring entry
    /// continues, stays in the buffer when InlineUploadRuns::MayHold says so (counted until the flush that writes it).
    [[nodiscard]] VideoCommon::InlineUploadRuns::Hold TryHoldWord();

    /// docs/critical-path-study.md 8.6, SL-5: where the last data word went, once flushed, when it went whole to one
    /// place: a linear upload of one line that flushes as it goes (DefersPartialFlush), the word inside the upload.
    [[nodiscard]] std::optional<GPUVAddr> LastFlushedWord(u32 placeholder) const {
        if (!DefersPartialFlush() || flushed_offset != write_offset || write_offset < 4 || (write_offset & 3) != 0 ||
            !LastWordIs(placeholder)) {
            return std::nullopt;
        }
        return regs.dest.Address() + write_offset - 4;
    }
    /// SL-5: whether the last word the upload took (whole, or its first bytes at the upload's end) is `value`.
    [[nodiscard]] bool LastWordIs(u32 value) const;
    /// SL-5: the last data word, `placeholder`, is `value` instead (the bytes of it the upload took): in the upload's
    /// buffer, and again in memory where it already went (a linear upload of one line). Whether it was written again.
    bool PatchLastWord(u32 placeholder, u32 value);

    /// Binds a rasterizer to this engine.
    void BindRasterizer(VideoCore::RasterizerInterface* rasterizer);

    GPUVAddr ExecTargetAddress() const {
        return regs.dest.Address();
    }

    u32 GetUploadSize() const {
        return copy_size;
    }

private:
    void ProcessData(std::span<const u8> read_buffer);

    bool native_partial{};
    u32 flushed_offset{};
    /// inline_upload_runs=run: the words held since the last flush (TryHoldWord); 0 with the policy off.
    u32 held_words{};
    u32 write_offset = 0;
    u32 copy_size = 0;
    Common::ScratchBuffer<u8> inner_buffer;
    Common::ScratchBuffer<u8> tmp_buffer;
    bool is_linear = false;
    Registers& regs;
    MemoryManager& memory_manager;
    VideoCore::RasterizerInterface* rasterizer = nullptr;
};

} // namespace Tegra::Engines::Upload
