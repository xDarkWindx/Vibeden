// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>

#include "video_core/native_macro_hle.h"

namespace Tegra::NativeMacroHle {

namespace {

constexpr u32 MaxInstructions = 1024;

// Standard NVN2 Turing MME macro bytecode hashes (64-bit FNV-1a over 96-bit instructions + length).
constexpr std::array macros{
    Macro{0x2ee8ad56465747bfULL, "bind_const_buffer", Id::BindConstBuffer},
    Macro{0x46c054102001e459ULL, "indexed_draw", Id::IndexedDraw},
    Macro{0x999c63d624da37a4ULL, "stage_program", Id::StageProgram},
    Macro{0xe25bdd1f82c86e49ULL, "state_cache_3", Id::StateCache3},
    Macro{0xbe42b5cb86694207ULL, "select_cached_const_buffer", Id::SelectCachedConstBuffer},
    Macro{0xd3f63d16fa69462dULL, "blend_mask_bits", Id::BlendMaskBits},
    Macro{0x4bdbe220379623d9ULL, "scissor_pairs", Id::ScissorPairs},
    Macro{0xa5fc8a3a55ec5a41ULL, "viewport_guard", Id::ViewportGuard},
    Macro{0xd44bd7403b220b38ULL, "render_enable_mode", Id::RenderEnableMode},
    Macro{0x3b26ab7eb3fc9863ULL, "conditional_render", Id::ConditionalRender},
    Macro{0xcecda2c386f441e1ULL, "select_const_buffer_offset", Id::SelectConstBufferOffset},
    Macro{0x7653928eec3315a8ULL, "stage_disable", Id::StageDisable},
    Macro{0x053e08f952ce26eeULL, "raster_state_bits", Id::RasterStateBits},
    Macro{0xd7011b3ed6907773ULL, "instanced_indexed_draw", Id::InstancedIndexedDraw},
    Macro{0x4f3ca32a4d22aaf0ULL, "depth_bounds_pack", Id::DepthBoundsPack},
    Macro{0xdaba5f7044390cd4ULL, "data_ram_write", Id::DataRamWrite},
    Macro{0x0fc20101c0d79a0aULL, "noop_1", Id::NoOp1},
    Macro{0x57f1ff45827c7b87ULL, "trigger_flag", Id::TriggerFlag},
    Macro{0x9d3c85c8f0bea13aULL, "vertex_attrib_formats", Id::VertexAttribFormats},
    Macro{0x0d3ef03cb86ff29bULL, "vertex_streams", Id::VertexStreams},
    Macro{0x38b7414725298d00ULL, "instanced_indexed_draw_cb", Id::InstancedIndexedDrawCb},
    Macro{0xa53fe0ab08bad81fULL, "flag_latch", Id::FlagLatch},
    Macro{0x2e38eccae827f4f1ULL, "bit_mask_select", Id::BitMaskSelect},
};

} // Anonymous namespace

u64 HashMacro(std::span<const u32> code, u32 start) {
    u64 hash = 0xcbf29ce484222325ULL;
    const auto mix = [&hash](u32 word) {
        for (u32 byte = 0; byte < 4; ++byte) {
            hash ^= (word >> (byte * 8)) & 0xff;
            hash *= 0x100000001b3ULL;
        }
    };
    u32 count = 0;
    bool end_next = false;
    for (u32 pc = start; count < MaxInstructions && size_t{pc} * 3 + 2 < code.size(); ++pc) {
        mix(code[pc * 3]);
        mix(code[pc * 3 + 1]);
        mix(code[pc * 3 + 2]);
        ++count;
        if (end_next) {
            break;
        }
        // Bit 0 of the instruction's third word: end after the delay slot.
        end_next = (code[pc * 3 + 2] & 1) != 0;
    }
    mix(count);
    return hash;
}

const Macro* Find(u64 hash) {
    for (const Macro& macro : macros) {
        if (macro.hash == hash) {
            return &macro;
        }
    }
    return nullptr;
}

const char* Name(Id id) {
    for (const Macro& macro : macros) {
        if (macro.id == id) {
            return macro.name;
        }
    }
    return "none";
}

u32 MacroLength(std::span<const u32> code, u32 start) {
    u32 count = 0;
    bool end_next = false;
    for (u32 pc = start; count < MaxInstructions && size_t{pc} * 3 + 2 < code.size(); ++pc) {
        ++count;
        if (end_next) {
            break;
        }
        end_next = (code[pc * 3 + 2] & 1) != 0;
    }
    return count;
}

} // namespace Tegra::NativeMacroHle
