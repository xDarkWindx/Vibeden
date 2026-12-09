// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <cstring>
#include <optional>

#include <span>
#include <type_traits>
#include <utility>
#include <vector>

#include "common/common_types.h"
#include "shader_recompiler/shader_info.h"
#include "video_core/texture_cache/compact_texture_table.h"
#include "video_core/texture_cache/types.h"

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

/// Where a constant buffer word of an index program comes from at the bind. The shader reads a buffer that is not bound as
/// the host's null buffer, and a word past the size the buffer is bound with as whatever the host's robust access gives:
/// in both cases the bind does not read the game's memory at that address (which holds something else) and the word is
/// zero, counted and logged as one case (S13.28 item 5, S13c-B4, S13.35).
enum class IndexWordSource : u8 {
    Bound,         ///< The word is inside the bound buffer: read it
    NotBound,      ///< The buffer is not bound: zero
    PastBoundSize, ///< The word ends past the size the buffer is bound with: zero
};

[[nodiscard]] constexpr IndexWordSource ClassifyIndexWord(bool enabled, u32 size, u32 offset) {
    if (!enabled) {
        return IndexWordSource::NotBound;
    }
    if (u64{offset} + sizeof(u32) > size) { // 64 bits: an offset near 2^32 does not wrap into the buffer
        return IndexWordSource::PastBoundSize;
    }
    return IndexWordSource::Bound;
}

[[nodiscard]] constexpr const char* IndexWordSourceName(IndexWordSource source) {
    switch (source) {
    case IndexWordSource::Bound: return "is bound";
    case IndexWordSource::NotBound: return "is not bound";
    case IndexWordSource::PastBoundSize: return "is read past the bound size";
    }
    return "unknown";
}

/// The limited log lines of the bind of a one-element descriptor (S13.28 item 5): each case that is not a handle logs its
/// first LIMIT occurrences. The constant buffer of the index that is not bound (and reads zero) is a case of its own: it is
/// not an outcome, because the zero may well name a valid record, so it is reported whatever the record resolves to and
/// whether or not the statistics are on (S13.33, S13c-B4; nothing is replaced by zero in silence).
struct SingleRecordWarnings {
    static constexpr u32 LIMIT = 8;
    std::array<u32, 7> outcomes{}; ///< By SingleRecordOutcome
    u32 cbuf_unbound{};

    /// True when this occurrence of the outcome is to be logged. A handle and a record excluded by its tag are not cases.
    [[nodiscard]] bool TakeOutcome(SingleRecordOutcome outcome) {
        if (outcome == SingleRecordOutcome::Resolved || outcome == SingleRecordOutcome::Excluded) {
            return false;
        }
        u32& logged = outcomes[static_cast<size_t>(outcome)];
        if (logged >= LIMIT) {
            return false;
        }
        ++logged;
        return true;
    }
    /// True when a draw whose index read a constant buffer word that is not there (the buffer is not bound, or the word is
    /// past its bound size) is to be logged.
    [[nodiscard]] bool TakeCbufUnbound(bool unbound) {
        if (!unbound || cbuf_unbound >= LIMIT) {
            return false;
        }
        ++cbuf_unbound;
        return true;
    }
};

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
    // No table (the root is not bound, or holds a null pointer) is told apart before the size is looked at: its size word
    // is not a size, and counting it as an index past the table would read as an access the shader guards (S13.33, D7).
    if (!base) {
        return {Outcome::RecordUnmapped};
    }
    const u64 record = u64{*index} * source.stride; // below 2^64: both factors are 32 bits
    if (record + high > size) {
        return {Outcome::IndexOutsideTable};
    }
    if (base + size < base || !prepare(base + record + low, high - low)) {
        return {Outcome::RecordUnmapped};
    }
    for (const auto& exclusion : source.exclusions) {
        if (exclusion.mask && exclusion.Matches(read(base + record + exclusion.offset))) {
            return {Outcome::Excluded};
        }
    }
    const auto [tic, tsc] = split(source.TransformHandle(read(base + record + source.offset)));
    if (tic > tic_limit || tsc > tsc_limit) {
        return {Outcome::HandleOutsideLimits};
    }
    return {Outcome::Resolved, tic, tsc};
}

/// What the bind of a buffer-backed table (a descriptor of more than one element, indexed per invocation) does with one
/// element (docs/native-shader-gaps.md S13.43, item 2). The table counts the records whose read words fit in the buffer
/// as it was when the program was translated, and the buffer is shared with records of other strides: an element may
/// hold bytes that are not a handle. Such an element samples the null view, as an excluded one does; it is counted and
/// logged by the caller, and the draw goes on.
enum class TableElementOutcome : u8 {
    Handle,              ///< The element's handle: its TIC and TSC
    OutsideBuffer,       ///< A word the element reads (the handle or an exclusion field) ends past the table: null view
    Excluded,            ///< The element's tag excludes it (its handle is not looked at): null view
    HandleOutsideLimits, ///< The handle is past the TIC or TSC table of the draw: null view
    InvalidExclusion,    ///< An exclusion field outside the record: a defect of the program, not of the draw (the caller throws)
};

inline constexpr size_t TABLE_ELEMENT_OUTCOMES = 5;

struct TableElement {
    TableElementOutcome outcome{};
    u32 tic{};
    u32 tsc{};
};

[[nodiscard]] constexpr const char* TableElementOutcomeName(TableElementOutcome outcome) {
    switch (outcome) {
    case TableElementOutcome::Handle: return "a handle";
    case TableElementOutcome::OutsideBuffer: return "outside the buffer";
    case TableElementOutcome::Excluded: return "excluded by its tag";
    case TableElementOutcome::HandleOutsideLimits: return "the handle is past the TIC or TSC table";
    case TableElementOutcome::InvalidExclusion: return "an exclusion field is outside the record";
    }
    return "unknown";
}

/// Classifies the element `index` of a buffer-backed table of `size` bytes, in this order (S13.43, item 2): an exclusion
/// field outside the record is a defect of the program; (a) a word the element reads that ends past `size` gives the null
/// view, decided before any word of the record is read; (b) an exclusion that matches gives the null view, without
/// looking at the handle; (c) a TIC or TSC above its limit (the limits are inclusive: the last valid index) gives the null
/// view; (d) otherwise the pair. `read(offset)` reads the word at `offset` bytes from the start of the table and
/// `split(word)` gives the (TIC, TSC) pair. Pure of everything else, so a test can run it over a model of the memory.
template <typename ReadWord, typename Split>
[[nodiscard]] TableElement ClassifyTableElement(u32 index, const Shader::BufferTextureSource& source, u64 size,
                                                u32 tic_limit, u32 tsc_limit, ReadWord&& read, Split&& split) {
    const u64 element_start = u64{index} * source.stride; // below 2^64: both factors are 32 bits
    u64 element_end = u64{source.offset} + sizeof(u32);
    for (const auto& field : source.exclusions) {
        if (!field.mask) continue;
        if (field.offset > source.stride || source.stride - field.offset < sizeof(u32)) {
            return TableElement{TableElementOutcome::InvalidExclusion};
        }
        element_end = (std::max)(element_end, u64{field.offset} + sizeof(u32));
    }
    if (element_start + element_end > size) {
        return TableElement{TableElementOutcome::OutsideBuffer};
    }
    for (const auto& field : source.exclusions) {
        if (field.mask && field.Matches(read(element_start + field.offset))) {
            return TableElement{TableElementOutcome::Excluded};
        }
    }
    const auto [element_tic, element_tsc] = split(source.TransformHandle(read(element_start + source.offset)));
    if (element_tic > tic_limit || element_tsc > tsc_limit) {
        return TableElement{TableElementOutcome::HandleOutsideLimits};
    }
    return TableElement{TableElementOutcome::Handle, element_tic, element_tsc};
}

/// What decoding a buffer-backed table gave: how many elements of each outcome and, when the program is defective, that.
struct TableDecode {
    bool invalid_exclusion{};
    std::array<u64, TABLE_ELEMENT_OUTCOMES> outcomes{};
};

/// Decodes the `count` elements of a buffer-backed table into `handles` and `excluded` (S13.43, item 2): every element,
/// the first included, goes through ClassifyTableElement; a handle is its pair, and every other outcome is a null element,
/// excluded with the pair (0, 0), so that bytes which are not a handle never name a TIC or TSC to look up. `on_null(index,
/// outcome)` is told of each null element (the caller counts and logs). An exclusion field outside the record stops the
/// decode and says so: the caller throws, as for a defect of the program.
template <typename ReadWord, typename Split, typename OnNull>
[[nodiscard]] TableDecode DecodeTableElements(u32 count, const Shader::BufferTextureSource& source, u64 size, u32 tic_limit,
                                              u32 tsc_limit, ReadWord&& read, Split&& split,
                                              std::vector<std::pair<u32, u32>>& handles, std::vector<u8>& excluded,
                                              OnNull&& on_null) {
    TableDecode result;
    handles.clear();
    handles.reserve(count);
    excluded.assign(count, 0);
    for (u32 index = 0; index < count; ++index) {
        const TableElement element = ClassifyTableElement(index, source, size, tic_limit, tsc_limit, read, split);
        if (element.outcome == TableElementOutcome::InvalidExclusion) {
            result.invalid_exclusion = true;
            return result;
        }
        ++result.outcomes[static_cast<size_t>(element.outcome)];
        if (element.outcome == TableElementOutcome::Handle) {
            handles.emplace_back(element.tic, element.tsc);
            continue;
        }
        handles.emplace_back(0U, 0U);
        excluded[index] = 1;
        on_null(index, element.outcome);
    }
    return result;
}

/// TC-M1 (docs/draw-path-plan.md 32.96 item 2): what ClassifyTableElement recomputes for every element, once per table.
/// `invalid_exclusion`: an active exclusion field outside the record (only a table with elements decodes it: with `count == 0`
/// nothing is classified, as before). `element_end`: the bytes of a record the element reads, from its start (the handle word
/// and every active exclusion word). `active`: the exclusions with a mask, in the order of `source.exclusions` (they are
/// read in that order). `in_bounds_count`: elements below it fit in `size`; elements from it on are OutsideBuffer, decided
/// before any word is read, exactly where ClassifyTableElement decides it.
struct TableLayout {
    bool invalid_exclusion{};
    u64 element_end{};
    u32 active_count{};
    std::array<Shader::BufferTextureExclusion, 4> active{};
    u32 in_bounds_count{};
};

[[nodiscard]] constexpr TableLayout PrepareTableLayout(u32 count, const Shader::BufferTextureSource& source, u64 size) {
    TableLayout layout;
    layout.element_end = u64{source.offset} + sizeof(u32);
    for (const auto& field : source.exclusions) {
        if (!field.mask) continue;
        if (field.offset > source.stride || source.stride - field.offset < sizeof(u32)) {
            // ClassifyTableElement decides this at the first element: a table of no elements never sees it.
            layout.invalid_exclusion = count != 0;
            return layout;
        }
        layout.element_end = (std::max)(layout.element_end, u64{field.offset} + sizeof(u32));
        layout.active[layout.active_count++] = field;
    }
    if (layout.element_end > size) {
        layout.in_bounds_count = 0;
    } else if (source.stride == 0) {
        layout.in_bounds_count = count;
    } else {
        const u64 fit = (size - layout.element_end) / source.stride + 1; // elements with index * stride + end <= size
        layout.in_bounds_count = static_cast<u32>((std::min)(u64{count}, fit));
    }
    return layout;
}

/// The bytes a table of `count` elements reads at most, from the start of the table (docs/draw-path-plan.md 32.96): the last
/// element's record end, or `source.size` when the table is smaller (no element reads past it: OutsideBuffer comes first).
/// Saturating: `count - 1` and `stride` are 32 bits, so the product is below 2^64 and only the sum can wrap.
[[nodiscard]] constexpr u64 TableBytesNeeded(u32 count, const Shader::BufferTextureSource& source, u64 element_end) {
    if (count == 0) {
        return 0;
    }
    const u64 last_start = u64{count - 1} * source.stride;
    const u64 end = last_start > ~u64{0} - element_end ? ~u64{0} : last_start + element_end;
    return (std::min)(u64{source.size}, end);
}

/// DecodeTableElements with the invariants lifted out of the loop (TC-M1): the same outcomes, the same `handles` and
/// `excluded`, the same order of `on_null` calls, element by element (ClassifyTableElement stays the oracle the tests run it
/// against). The words come straight from `bytes` (the table's bytes from its start) when the last in-bounds record lies
/// inside them, else through `fallback_read(offset)` as before; `split(word)` gives (TIC, TSC).
template <typename ReadWord, typename Split, typename OnNull>
[[nodiscard]] TableDecode DecodeTableElementsFromBytes(u32 count, const Shader::BufferTextureSource& source, u64 size,
                                                       u32 tic_limit, u32 tsc_limit, std::span<const u8> bytes,
                                                       ReadWord&& fallback_read, Split&& split,
                                                       std::vector<std::pair<u32, u32>>& handles, std::vector<u8>& excluded,
                                                       OnNull&& on_null) {
    TableDecode result;
    handles.clear();
    excluded.assign(count, 0);
    const TableLayout layout = PrepareTableLayout(count, source, size);
    if (layout.invalid_exclusion) {
        result.invalid_exclusion = true;
        return result;
    }
    handles.reserve(count);
    const bool direct = layout.in_bounds_count == 0 ||
                        u64{layout.in_bounds_count - 1} * source.stride + layout.element_end <= bytes.size();
    // BC4-D5: the loop without exclusions (most tables) has no inner loop over them.
    const auto run = [&](auto&& read, auto has_exclusions) {
        for (u32 index = 0; index < count; ++index) {
            if (index >= layout.in_bounds_count) {
                ++result.outcomes[static_cast<size_t>(TableElementOutcome::OutsideBuffer)];
                handles.emplace_back(0U, 0U);
                excluded[index] = 1;
                on_null(index, TableElementOutcome::OutsideBuffer);
                continue;
            }
            const u64 start = u64{index} * source.stride;
            if constexpr (decltype(has_exclusions)::value) {
                bool is_excluded = false;
                for (u32 field = 0; field < layout.active_count; ++field) {
                    if (layout.active[field].Matches(read(start + layout.active[field].offset))) {
                        is_excluded = true;
                        break;
                    }
                }
                if (is_excluded) {
                    ++result.outcomes[static_cast<size_t>(TableElementOutcome::Excluded)];
                    handles.emplace_back(0U, 0U);
                    excluded[index] = 1;
                    on_null(index, TableElementOutcome::Excluded);
                    continue;
                }
            }
            const auto [tic, tsc] = split(source.TransformHandle(read(start + source.offset)));
            if (tic > tic_limit || tsc > tsc_limit) {
                ++result.outcomes[static_cast<size_t>(TableElementOutcome::HandleOutsideLimits)];
                handles.emplace_back(0U, 0U);
                excluded[index] = 1;
                on_null(index, TableElementOutcome::HandleOutsideLimits);
                continue;
            }
            ++result.outcomes[static_cast<size_t>(TableElementOutcome::Handle)];
            handles.emplace_back(tic, tsc);
        }
    };
    const auto run_with = [&](auto&& read) {
        if (layout.active_count == 0) {
            run(read, std::false_type{});
        } else {
            run(read, std::true_type{});
        }
    };
    if (direct) {
        run_with([&bytes](u64 offset) {
            u32 word;
            std::memcpy(&word, bytes.data() + offset, sizeof(word));
            return word;
        });
    } else {
        run_with(fallback_read);
    }
    return result;
}

/// The limited log lines of the null elements of buffer-backed tables: each outcome that is not a handle logs its first
/// LIMIT occurrences (S13.43, item 2). An excluded element is the shader's own choice, not a case.
struct TableElementWarnings {
    static constexpr u32 LIMIT = 8;
    std::array<u32, TABLE_ELEMENT_OUTCOMES> logged_by_outcome{};

    [[nodiscard]] bool Take(TableElementOutcome outcome) {
        if (outcome == TableElementOutcome::Handle || outcome == TableElementOutcome::Excluded) {
            return false;
        }
        u32& lines = logged_by_outcome[static_cast<size_t>(outcome)];
        if (lines >= LIMIT) {
            return false;
        }
        ++lines;
        return true;
    }
};

/// Binds the host's null view and null sampler to the block of a one-element descriptor whose record is not a handle
/// (every outcome but Resolved), without looking anything up (S13.33, S13c-D6). The table of such a block is the excluded
/// pair (0, 0), and zero as an index of the game is not the cache's null id: looked up like a table element, it would read
/// the game's TIC 0 and TSC 0, which the shader does not use here and may hold anything (an image to create and prepare).
/// So the block's resolved ids are put in place and the block is marked as having nothing to look up: CompactViewLookups
/// adds no lookup for it and ExpandViewLookups keeps the ids. `view_ids` and `sampler_ids` are the draw's arrays, already
/// sized for the block. The caller keeps the mark if it resolves the draw's views again, and keeps the block out of the
/// resolved banks (as every one-element block is).
inline void BindNullRecord(CompactTextureBlock& block, std::span<ImageViewId> view_ids, std::span<SamplerId> sampler_ids) {
    const CompactTextureTable& table = *block.table;
    std::ranges::fill(view_ids.subspan(block.view_ids, table.unique_tics.size()), NULL_IMAGE_VIEW_ID);
    std::ranges::fill(sampler_ids.subspan(block.sampler_ids, table.unique_tscs.size()), NULL_SAMPLER_ID);
    block.views_reused = true;
}

} // namespace VideoCommon
