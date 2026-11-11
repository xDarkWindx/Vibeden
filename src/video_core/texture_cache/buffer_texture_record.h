// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <optional>

#include "common/common_types.h"
#include "shader_recompiler/shader_info.h"

namespace VideoCommon {

/// What the draw does with the one record of a buffer-backed texture table that a one-element descriptor names
/// (docs/native-shader-gaps.md S13.28, item 5). Every outcome but the last two lets the draw go on; the null view is the
/// one a table record the shader cannot sample gets, and each case is counted and logged by the caller.
enum class SingleRecordOutcome : u8 {
    Resolved,            ///< The record's handle: its TIC and TSC
    Excluded,            ///< The record's tag excludes it: the null view, as for a table element
    IndexUndefined,      ///< The index program has no defined result (a shift by 32, a bit field outside the word): null view
    IndexOutsideTable,   ///< The index points past the current size of the table: null view
    RecordUnmapped,      ///< The table or the record is not mapped (or the root is not bound): null view
    HandleOutsideLimits, ///< The handle is past the TIC or TSC table of the draw: null view
    InvalidExclusion,    ///< An exclusion field outside the record: a defect of the program, not of the draw (the caller throws)
};

struct SingleRecord {
    SingleRecordOutcome outcome{};
    u32 tic{};
    u32 tsc{};
};

[[nodiscard]] constexpr const char* SingleRecordOutcomeName(SingleRecordOutcome outcome) {
    switch (outcome) {
    case SingleRecordOutcome::Resolved: return "resolved";
    case SingleRecordOutcome::Excluded: return "excluded by its tag";
    case SingleRecordOutcome::IndexUndefined: return "the index has no defined value";
    case SingleRecordOutcome::IndexOutsideTable: return "the index is past the table";
    case SingleRecordOutcome::RecordUnmapped: return "the record is not mapped";
    case SingleRecordOutcome::HandleOutsideLimits: return "the handle is past the TIC or TSC table";
    case SingleRecordOutcome::InvalidExclusion: return "an exclusion field is outside the record";
    }
    return "unknown";
}

/// What the one-element table of a descriptor was last built from. A draw whose record gives the same (TIC, TSC, excluded)
/// keeps the table as it is (S13.28, S13c-D3): rebuilding it for a record that changes with the draw is the cost the table
/// path had, and a different pair must never be served by the old table.
struct SingleRecordKey {
    bool valid{};
    u32 tic{};
    u32 tsc{};
    bool excluded{};

    [[nodiscard]] bool Matches(u32 other_tic, u32 other_tsc, bool other_excluded) const {
        return valid && tic == other_tic && tsc == other_tsc && excluded == other_excluded;
    }
    void Set(u32 new_tic, u32 new_tsc, bool new_excluded) {
        valid = true;
        tic = new_tic;
        tsc = new_tsc;
        excluded = new_excluded;
    }
};

/// Resolves the record `index` of the table at `base` with `size` bytes now. The bytes it needs (the handle word and the
/// words of the exclusion fields) are validated against the current size and made available by `prepare(address, bytes)`
/// (mapped, and written back if the GPU wrote them), then read with `read(address)`; `split(word)` gives the (TIC, TSC)
/// pair. Pure of everything else, so a test can run it over a model of the memory.
template <typename Prepare, typename ReadWord, typename Split>
[[nodiscard]] SingleRecord ResolveSingleRecord(std::optional<u32> index, const Shader::BufferTextureSource& source,
                                               u64 base, u64 size, u32 tic_limit, u32 tsc_limit, Prepare&& prepare,
                                               ReadWord&& read, Split&& split) {
    using Outcome = SingleRecordOutcome;
    if (!index) {
        return {Outcome::IndexUndefined};
    }
    // The bytes of the record the draw reads: the handle word and each exclusion word.
    u64 low = source.offset, high = u64{source.offset} + sizeof(u32);
    for (const auto& exclusion : source.exclusions) {
        if (!exclusion.mask) continue;
        if (exclusion.offset > source.stride || source.stride - exclusion.offset < sizeof(u32)) {
            return {Outcome::InvalidExclusion};
        }
        low = (std::min)(low, u64{exclusion.offset});
        high = (std::max)(high, u64{exclusion.offset} + sizeof(u32));
    }
    const u64 record = u64{*index} * source.stride; // below 2^64: both factors are 32 bits
    if (record + high > size) {
        return {Outcome::IndexOutsideTable};
    }
    if (!base || base + size < base || !prepare(base + record + low, high - low)) {
        return {Outcome::RecordUnmapped};
    }
    for (const auto& exclusion : source.exclusions) {
        if (exclusion.mask && exclusion.Matches(read(base + record + exclusion.offset))) {
            return {Outcome::Excluded};
        }
    }
    const auto [tic, tsc] = split(read(base + record + source.offset));
    if (tic > tic_limit || tsc > tsc_limit) {
        return {Outcome::HandleOutsideLimits};
    }
    return {Outcome::Resolved, tic, tsc};
}

} // namespace VideoCommon
