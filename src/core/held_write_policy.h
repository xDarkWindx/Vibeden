// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <string>

#include "common/common_types.h"

namespace Core {

/// The grain of the dirty manager: the bytes one bit of a transformation's u32 mask stands for. A
/// transformation always holds 32 grains, so B64 is the transformation of 2 KiB of always, and B4
/// one of 128 B (docs/t4-coherence-fix-plan.md, 3 and 8, revision 5). B4 is the DEFAULT since the
/// reviewer's decision of 2026-11-07 (docs/history/planner-2026-11.md 4.1). It is a MITIGATION of
/// the neighbour-byte loss (G), not exact coherence: it removes the loss only for writes aligned to
/// 4 B in address and size; G below 4 B or misaligned remains. B64 stays as the explicit option
/// (EDEN_DIRTY_GRAIN=64), and keeps its known defect (the [!shouldfail] cases of the diagnostic
/// harness).
enum class DirtyGrain : u8 { B64, B4 };

/// The identity of the policy that picks the grain: `held_write_grain`, with the modes `grain-4`
/// (the default: 4 B, a transformation of 128 B; a mitigation) and `legacy-64` (64 B, 2 KiB;
/// explicit, EDEN_DIRTY_GRAIN=64). The mode `grain-4` was called `experimental-4` until the default
/// changed; the old name is no longer printed or accepted anywhere. Its only input today is the
/// alias EDEN_DIRTY_GRAIN; the general EDEN_POLICY is resolved by the single resolver of L4, not by
/// a parser here (docs/t4-coherence-fix-plan.md, revision 6).
[[nodiscard]] constexpr const char* HeldWriteGrainName(DirtyGrain grain) {
    return grain == DirtyGrain::B4 ? "grain-4" : "legacy-64";
}

/// Where the effective value came from. EDEN_DIRTY_GRAIN has three cases: absent (the default),
/// valid ("4" or "64") and invalid.
enum class HeldWriteGrainOrigin : u8 { Default, Alias, InvalidAlias, Policy };

/// The origin as the logs print it (the start-up line and the statistics report).
[[nodiscard]] constexpr const char* HeldWriteGrainOriginName(HeldWriteGrainOrigin origin) {
    switch (origin) {
    case HeldWriteGrainOrigin::Default:
        return "default";
    case HeldWriteGrainOrigin::Alias:
        return "EDEN_DIRTY_GRAIN";
    case HeldWriteGrainOrigin::Policy:
        return "EDEN_POLICY";
    case HeldWriteGrainOrigin::InvalidAlias:
        break;
    }
    return "invalid EDEN_DIRTY_GRAIN, default kept";
}

/// The caveat of the decision, for the modes that carry one (the start-up line and the periodic
/// report print the same text): the 4 B grain is a mitigation, not exact coherence. Empty for
/// legacy-64.
[[nodiscard]] constexpr const char* HeldWriteGrainMitigationNote(DirtyGrain grain) {
    return grain == DirtyGrain::B4 ? "mitigation: G below 4 B or misaligned remains" : "";
}

struct HeldWriteGrain {
    DirtyGrain grain = DirtyGrain::B4; ///< the default is the 4 B grain
    HeldWriteGrainOrigin origin = HeldWriteGrainOrigin::Default;
    std::string rejected; ///< the value received, when it was invalid
};

/// Pure: `value` is the content of EDEN_DIRTY_GRAIN (null: not set, which gives the default,
/// grain-4). "4" selects grain-4 and "64" selects legacy-64 (both explicit); anything else, the
/// empty string included, is an invalid configuration: the default (grain-4) is kept, and the
/// result says so, so that the start-up can show it. Never silent.
[[nodiscard]] inline HeldWriteGrain ResolveHeldWriteGrain(const char* value) {
    HeldWriteGrain result;
    if (value == nullptr) {
        return result;
    }
    const std::string text{value};
    if (text == "4") {
        result.origin = HeldWriteGrainOrigin::Alias;
    } else if (text == "64") {
        result.grain = DirtyGrain::B64;
        result.origin = HeldWriteGrainOrigin::Alias;
    } else {
        result.origin = HeldWriteGrainOrigin::InvalidAlias;
        result.rejected = text;
    }
    return result;
}

/// The line of the start-up for a resolution: the effective value and its origin; for an invalid
/// alias, the error that says the value received and that the default was kept.
[[nodiscard]] inline std::string DescribeHeldWriteGrain(const HeldWriteGrain& resolved) {
    const char* const name = HeldWriteGrainName(resolved.grain);
    const size_t bytes = resolved.grain == DirtyGrain::B4 ? 4 : 64;
    std::string detail = std::string{"grain "} + std::to_string(bytes) + " B, transformation " +
                         std::to_string(bytes * 32) + " B";
    if (const std::string note = HeldWriteGrainMitigationNote(resolved.grain); !note.empty()) {
        detail += "; " + note; // the scope of the decision: a mitigation, not exact coherence
    }
    switch (resolved.origin) {
    case HeldWriteGrainOrigin::Default:
        return std::string{"held_write_grain = "} + name +
               " (origin: default, EDEN_DIRTY_GRAIN not set; " + detail + ")";
    case HeldWriteGrainOrigin::Alias:
        return std::string{"held_write_grain = "} + name +
               " (origin: EDEN_DIRTY_GRAIN=" + (bytes == 4 ? "4" : "64") + "; " + detail + ")";
    case HeldWriteGrainOrigin::Policy:
        return std::string{"held_write_grain = "} + name + " (origin: EDEN_POLICY; " + detail + ")";
    case HeldWriteGrainOrigin::InvalidAlias:
        break;
    }
    return std::string{"EDEN_DIRTY_GRAIN='"} + resolved.rejected +
           "' is not valid (accepted: 4 or 64); the default was kept: " + "held_write_grain = " +
           name + " (" + detail + ")";
}

[[nodiscard]] inline bool IsHeldWriteGrainError(const HeldWriteGrain& resolved) {
    return resolved.origin == HeldWriteGrainOrigin::InvalidAlias;
}

[[nodiscard]] constexpr size_t DirtyGrainBytes(DirtyGrain grain) {
    return grain == DirtyGrain::B4 ? 4 : 64;
}

// D1: every present value other than exactly 0/1 is rejected, including empty strings.
struct HeldWriteMerge {
    bool enabled = true;
    bool invalid = false;
};

[[nodiscard]] constexpr HeldWriteMerge ResolveHeldWriteMerge(const char* value) {
    if (value == nullptr) {
        return {};
    }
    if ((value[0] == '0' || value[0] == '1') && value[1] == '\0') {
        return {value[0] == '1', false};
    }
    return {true, true};
}

} // namespace Core
