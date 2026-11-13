// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// X8_D24_UNORM -> A8B8G8R8_UNORM, the 24 depth bits in bytes 0 to 2, low byte first, byte 3 zero (the X8).
// Ported from Frizti/Fritchii fritchii-v5.8.4 (4f5c531), host_shaders/convert_x8d24_to_abgr8.frag and
// x8d24_conversion.glsl.

#version 450

layout(binding = 0) uniform sampler2D depth_texture;
layout(location = 0) out vec4 color;

void main() {
    const float depth = texelFetch(depth_texture, ivec2(gl_FragCoord.xy), 0).r;
    color = unpackUnorm4x8(uint(round(depth * 16777215.0)));
}
