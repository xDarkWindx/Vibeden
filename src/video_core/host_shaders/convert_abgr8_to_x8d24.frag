// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// A8B8G8R8_UNORM -> X8_D24_UNORM, the colour bytes 0 to 2 as the 24 depth bits, low byte first.
// Ported from Frizti/Fritchii fritchii-v5.8.4 (4f5c531), host_shaders/convert_abgr8_to_x8d24.frag and
// x8d24_conversion.glsl: the depth is the 24-bit value over 2^24 plus one ulp when it is not zero, which is
// the value over 2^24 - 1 (the UNORM24 depth the hardware stores) rounded as the depth attachment reads it.

#version 450

layout(binding = 0) uniform sampler2D color_texture;

void main() {
    const vec4 color = texelFetch(color_texture, ivec2(gl_FragCoord.xy), 0);
    const uint depth = uint(round(color.r * 255.0)) | (uint(round(color.g * 255.0)) << 8) |
                       (uint(round(color.b * 255.0)) << 16);
    const uint scaled = floatBitsToUint(float(depth) * (1.0 / 16777216.0));
    gl_FragDepth = uintBitsToFloat(scaled + uint(depth != 0u));
}
