// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/common_types.h"
#include "video_core/health.h"

// R5 (docs/architecture-plan.md 12.6.6, S16.16 M-6): why a texture entry got the null view. IsValidEntry (util.cpp)
// answers only yes or no on the healthy path, which stays as it is; the reason is classified here AFTER it said no, so
// the classification never runs for a valid entry. Its tests (address zero, past 40 bits, then not mapped) are the same
// as IsValidEntry's, in its order: an entry it refused with a nonzero address below 2^40 was refused because neither
// the address nor the image behind it is mapped. Pure.
namespace VideoCommon {

/// The first address IsValidEntry refuses as out of range.
inline constexpr GPUVAddr TEXTURE_ENTRY_ADDRESS_LIMIT = GPUVAddr{1} << 40;

/// The reason of an entry IsValidEntry refused, from its address.
[[nodiscard]] constexpr HealthSign InvalidTextureEntryReason(GPUVAddr address) noexcept {
    if (address == 0) {
        return HealthSign::ViewNullAddressZero;
    }
    if (address >= TEXTURE_ENTRY_ADDRESS_LIMIT) {
        return HealthSign::ViewNullAddressOutOfRange;
    }
    return HealthSign::ViewNullUnmapped;
}

} // namespace VideoCommon
