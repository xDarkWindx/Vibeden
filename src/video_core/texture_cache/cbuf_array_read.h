// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <span>

// The handle words of a constant buffer texture array that lie inside the bound constant buffer (docs/native-shader-
// gaps.md S18 D1, S18-B3): a word past the bound size reads as 0, as the hardware's out-of-range constant read and the
// SPIR-V backend's bounded dynamic read give. One rule for the three readers of the Vulkan binding: the scalar one and
// the block one of graphics pipelines (vk_graphics_pipeline.cpp, read_handle and cbuf_handles) and the compute one
// (vk_compute_pipeline.cpp, read_handle). A word partly past the bound reads as 0 in all of them (S18-D4). Pure on
// purpose: tools/clear-cover-harness builds it alone.
namespace VideoCommon::CbufArrayRead {

/// Whether the 32-bit word at byte `offset` of a constant buffer bound with `bound_size` bytes lies inside it.
[[nodiscard]] constexpr bool WordInside(std::uint64_t offset, std::uint64_t bound_size) {
    return offset + sizeof(std::uint32_t) <= bound_size;
}

/// Of a block of `span` bytes read from byte `offset` (words every 4 bytes from its start), the leading bytes that hold
/// whole words inside a constant buffer bound with `bound_size` bytes: what the block reader copies from memory.
[[nodiscard]] constexpr std::uint64_t BytesInside(std::uint64_t span, std::uint64_t offset, std::uint64_t bound_size) {
    if (offset >= bound_size) {
        return 0;
    }
    return std::min<std::uint64_t>(span, (bound_size - offset) & ~std::uint64_t{3});
}

/// Fills `out` with the block at byte `offset`: the bytes inside the bound constant buffer from `read(offset, dst, n)`,
/// zero past them. Returns the bytes left as zero (the statistics count them). The memo of decoded arrays compares
/// these bytes, so a bound size that changes changes them and the array is decoded again.
template <typename Read>
std::uint64_t ReadBlock(std::span<std::uint8_t> out, std::uint64_t offset, std::uint64_t bound_size, Read&& read) {
    const std::uint64_t inside = BytesInside(out.size(), offset, bound_size);
    if (inside != 0) {
        read(offset, out.data(), inside);
    }
    std::memset(out.data() + inside, 0, out.size() - inside);
    return out.size() - inside;
}

} // namespace VideoCommon::CbufArrayRead
