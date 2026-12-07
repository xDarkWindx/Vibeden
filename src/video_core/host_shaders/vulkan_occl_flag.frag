// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// General early-fragment-tests occlusion flag fragment shader (EDEN_OCCL_FLAG):
// With early_fragment_tests, the GPU runs depth/stencil testing before invoking main().
// Any surviving fragment writes a non-zero 64-bit pass count (4096) directly to the
// current query slot's BDA address passed via push constants at offset 48, eliminating
// host VkQueryPool BeginQuery/EndQuery/CopyQueryPoolResults stalls for color-off draws.

#version 460
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require

layout(early_fragment_tests) in;

layout(buffer_reference, std430, buffer_reference_align = 8) buffer OcclFlagSlot {
    uvec2 value;
};

layout(push_constant) uniform OcclFlagPush {
    layout(offset = 48) uvec2 slot_address;
};

void main() {
    OcclFlagSlot slot = OcclFlagSlot(slot_address);
    if (slot.value.x == 0u) {
        slot.value = uvec2(4096u, 0u);
    }
}
