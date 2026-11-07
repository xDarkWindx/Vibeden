// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "core/policy_registry.h"

namespace VideoCommon {

/// Compatibility signature; the leaf owns the strict parser and the registry reports errors.
[[nodiscard]] constexpr bool ResolveHeldWriteMerge(const char* value) {
    return Core::ResolveHeldWriteMerge(value).enabled;
}

/// Both policies freeze together on first access (D2); no private cache or environment read.
[[nodiscard]] inline bool SessionHeldWriteMerge() {
    return Core::Policy::Session().held_write_merge;
}

} // namespace VideoCommon
