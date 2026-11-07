// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdlib>

// EDEN_HELD_WRITE_MERGE: whether the invalidation joins touching and overlapping ranges of one 4 KiB page before they go through the
// caches (gpu.cpp, InvalidateGPUCache). ONE function decides it, and both the join and the diagnostic's session take their value from
// here, so the diagnostic cannot say "merge on" while the upload does not merge (docs/list-diag-design.md 12.2). Before this there
// were two reads of the same variable, with the same rule by accident.
namespace VideoCommon {

/// The rule: unset, or a value that does not start with '0', joins; a value starting with '0' turns it off. (Any other text joins:
/// making the rule strict is another item, AGENTS 5.1.)
[[nodiscard]] constexpr bool ResolveHeldWriteMerge(const char* value) {
    return value == nullptr || value[0] != '0';
}

/// Read once per process, at the first use, and fixed.
[[nodiscard]] inline bool SessionHeldWriteMerge() {
    static const bool merge = ResolveHeldWriteMerge(std::getenv("EDEN_HELD_WRITE_MERGE"));
    return merge;
}

} // namespace VideoCommon
