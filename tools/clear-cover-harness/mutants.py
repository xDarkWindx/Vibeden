# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check of "the clear covers the image" and "the range lies inside"
(docs/gpu-contract-inventory.md 7.10.8, D4, and 7.10.11, step 1) on the shared executor
(tools/common/header_mutants.py). clear_cover.h is a pure header, so clear_cover.cpp builds alone. Only a normal
CHECK/REQUIRE failure kills a mutant; anything else is exit 2.

Usage: python3 mutants.py [mutation-name...]"""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("CLEAR_COVER_MUTANTS_OUT", Path(os.environ.get("TMPDIR", "/tmp")) / "clear-cover-mutants"))
HEADER_REL = "video_core/texture_cache/clear_cover.h"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    # Channels and aspects.
    "partial-channels-accepted": ("} else if (!clear.color_all_channels || clear.color_index != target.color_index) {",
                                  "} else if (clear.color_index != target.color_index) {"),
    "other-color-index-accepted": ("} else if (!clear.color_all_channels || clear.color_index != target.color_index) {",
                                   "} else if (!clear.color_all_channels) {"),
    "depth-target-judged-as-color": ("    if (target.is_depth_stencil) {", "    if (false) {"),
    "color-target-judged-as-depth": ("    if (target.is_depth_stencil) {", "    if (true) {"),
    "format-without-aspects-accepted": ("        if (!target.has_depth && !target.has_stencil) {\n            return Verdict::ChannelOrAspect;\n        }\n", ""),
    "z-not-required": ("        if (target.has_depth && !clear.depth) {", "        if (false) {"),
    "z-required-without-depth-aspect": ("        if (target.has_depth && !clear.depth) {", "        if (!clear.depth) {"),
    "s-not-required": ("(!clear.stencil || clear.stencil_mask != WholeStencilMask)) {", "(clear.stencil_mask != WholeStencilMask)) {"),
    "stencil-mask-ignored": ("(!clear.stencil || clear.stencil_mask != WholeStencilMask)) {", "(!clear.stencil)) {"),
    "stencil-mask-any-nonzero": ("(!clear.stencil || clear.stencil_mask != WholeStencilMask)) {", "(!clear.stencil || clear.stencil_mask == 0)) {"),
    "stencil-mask-low-byte-only": ("(!clear.stencil || clear.stencil_mask != WholeStencilMask)) {",
                                   "(!clear.stencil || (clear.stencil_mask & 0xFF) != WholeStencilMask)) {"),
    "stencil-required-without-stencil-aspect": ("        if (target.has_stencil && (", "        if (("),
    # Layers and levels.
    "levels-ignored": ("if (target.levels != 1 || target.depth != 1 || target.layers == 0) {", "if (target.depth != 1 || target.layers == 0) {"),
    "levels-at-least-one": ("if (target.levels != 1 || target.depth != 1 || target.layers == 0) {",
                            "if (target.levels > 1 || target.depth != 1 || target.layers == 0) {"),
    "volume-ignored": ("if (target.levels != 1 || target.depth != 1 || target.layers == 0) {", "if (target.levels != 1 || target.layers == 0) {"),
    "zero-layers-accepted": ("if (target.levels != 1 || target.depth != 1 || target.layers == 0) {", "if (target.levels != 1 || target.depth != 1) {"),
    "base-layer-ignored": ("if (clear.base_layer != 0 || clear.layer_count < target.layers) {", "if (clear.layer_count < target.layers) {"),
    "layer-count-ignored": ("if (clear.base_layer != 0 || clear.layer_count < target.layers) {", "if (clear.base_layer != 0) {"),
    "layer-count-off-by-one": ("if (clear.base_layer != 0 || clear.layer_count < target.layers) {", "if (clear.base_layer != 0 || clear.layer_count + 1 < target.layers) {"),
    "layer-count-must-be-equal": ("if (clear.base_layer != 0 || clear.layer_count < target.layers) {", "if (clear.base_layer != 0 || clear.layer_count != 1) {"),
    # Area.
    "samples-ignored": ("if (target.samples != 1 || target.width == 0 || target.height == 0) {", "if (target.width == 0 || target.height == 0) {"),
    "zero-width-accepted": ("if (target.samples != 1 || target.width == 0 || target.height == 0) {", "if (target.samples != 1 || target.height == 0) {"),
    "zero-height-accepted": ("if (target.samples != 1 || target.width == 0 || target.height == 0) {", "if (target.samples != 1 || target.width == 0) {"),
    "scissor-x0-ignored": ("if (clear.x0 > 0 || clear.y0 > 0 ||", "if (clear.y0 > 0 ||"),
    "scissor-y0-ignored": ("if (clear.x0 > 0 || clear.y0 > 0 ||", "if (clear.x0 > 0 ||"),
    "scissor-origin-must-be-zero": ("if (clear.x0 > 0 || clear.y0 > 0 ||", "if (clear.x0 != 0 || clear.y0 != 0 ||"),
    "scissor-x1-ignored": ("clear.x1 < std::int64_t{target.width} ||\n        clear.y1", "\n        clear.y1"),
    "scissor-y1-ignored": ("clear.x1 < std::int64_t{target.width} ||\n        clear.y1 < std::int64_t{target.height}) {", "clear.x1 < std::int64_t{target.width}) {"),
    "scissor-x1-off-by-one": ("clear.x1 < std::int64_t{target.width} ||", "clear.x1 + 1 < std::int64_t{target.width} ||"),
    "scissor-y1-off-by-one": ("clear.y1 < std::int64_t{target.height}) {", "clear.y1 + 1 < std::int64_t{target.height}) {"),
    "scissor-ignored": ("        clear.y1 < std::int64_t{target.height}) {\n        return Verdict::Area;", "        clear.y1 < std::int64_t{target.height}) {\n        (void)0;"),
    "framebuffer-width-ignored": ("if (area.width < target.width || area.height < target.height) {", "if (area.height < target.height) {"),
    "framebuffer-height-ignored": ("if (area.width < target.width || area.height < target.height) {", "if (area.width < target.width) {"),
    "framebuffer-area-must-be-equal": ("if (area.width < target.width || area.height < target.height) {",
                                       "if (area.width != target.width || area.height != target.height) {"),
    "framebuffer-area-off-by-one": ("if (area.width < target.width || area.height < target.height) {",
                                    "if (area.width + 1 < target.width || area.height + 1 < target.height) {"),
    # Order of the reasons (the counters name the first one).
    "area-reported-before-layers": ("    if (target.levels != 1 || target.depth != 1 || target.layers == 0) {\n        return Verdict::LayersOrLevels;",
                                    "    if (clear.x1 < std::int64_t{target.width}) {\n        return Verdict::Area;\n    }\n    if (target.levels != 1 || target.depth != 1 || target.layers == 0) {\n        return Verdict::LayersOrLevels;"),
    # 7.10-B7: the discard candidate.
    "decoding-image-discarded": ("!image.asynchronous_decode && !image.decoding;", "!image.asynchronous_decode;"),
    "async-decode-image-discarded": ("!image.asynchronous_decode && !image.decoding;", "!image.decoding;"),
    # The range.
    "range-begin-ignored": ("return inner_begin < inner_end && outer_begin <= inner_begin && inner_end <= outer_end;",
                            "return inner_begin < inner_end && inner_end <= outer_end;"),
    "range-end-ignored": ("return inner_begin < inner_end && outer_begin <= inner_begin && inner_end <= outer_end;",
                          "return inner_begin < inner_end && outer_begin <= inner_begin;"),
    "range-overlap-is-enough": ("return inner_begin < inner_end && outer_begin <= inner_begin && inner_end <= outer_end;",
                                "return inner_begin < inner_end && inner_begin < outer_end && outer_begin < inner_end;"),
    "range-strictly-inside": ("return inner_begin < inner_end && outer_begin <= inner_begin && inner_end <= outer_end;",
                              "return inner_begin < inner_end && outer_begin < inner_begin && inner_end < outer_end;"),
    "range-empty-accepted": ("return inner_begin < inner_end && outer_begin <= inner_begin && inner_end <= outer_end;",
                             "return outer_begin <= inner_begin && inner_end <= outer_end;"),
}

RANGES_REL = "video_core/texture_cache/discarded_ranges.h"
CELL = "        const bool old_has = old_gob.column * GobRowBytes < old_shape.row_bytes &&\n                             old_gob.row * GobRows < old_shape.height;"
WRITTEN = "            written = (new_gob.column + 1) * GobRowBytes <= new_shape.row_bytes &&\n                      (new_gob.row + 1) * GobRows <= new_shape.height;"
ADD_LOOP = "        while (last != intervals.end() && last->begin <= end) {"
MIXED = "            merged.mixed |= last->mixed || last->old_shape != old_shape || last->new_shape != new_shape;"
# docs/gpu-contract-inventory.md 7.10.18: the record of the discards and the cover question. Each pattern occurs once.
RANGES_MUTATIONS = {
    # Sweep-B1: the unproven write of a newer image.
    "unproven-write-keeps-shape": ("    Shape shape{};\n    shape.origin = new_shape.origin;\n    shape.width = new_shape.width;\n"
                                   "    shape.format = new_shape.format;\n    return shape;", "    return new_shape;"),
    "unproven-write-origin-dropped": ("    shape.origin = new_shape.origin;\n", ""),
    "unproven-write-width-dropped": ("    shape.width = new_shape.width;\n", ""),
    "unproven-write-format-dropped": ("    shape.format = new_shape.format;\n", ""),
    # The cover question.
    "unmodeled-old-harmless": ("    if (!IsModeled(old_shape) || !IsModeled(new_shape)) {", "    if (!IsModeled(new_shape)) {"),
    # Answers "no loss" at once for a new shape that is not modeled: walking it would divide by zero (SIGFPE, not a kill
    # the executor accepts) since the Sweep-B1 case reads through an unproven write.
    "unmodeled-new-harmless": ("    if (!IsModeled(old_shape) || !IsModeled(new_shape)) {",
                               "    if (!IsModeled(new_shape)) {\n        return false;\n    }\n    if (!IsModeled(old_shape)) {"),
    "modeled-flag-ignored": ("    return shape.modeled && shape.row_bytes != 0 &&", "    return shape.row_bytes != 0 &&"),
    "zero-row-bytes-modeled": ("shape.modeled && shape.row_bytes != 0 && shape.height != 0", "shape.modeled && shape.height != 0"),
    "zero-height-modeled": ("shape.row_bytes != 0 && shape.height != 0 &&", "shape.row_bytes != 0 &&"),
    "block-height-unlimited": ("           shape.block_height <= MaxBlockHeight &&\n", ""),
    "row-wider-than-columns-modeled": (" &&\n           std::uint64_t{shape.row_bytes} <= std::uint64_t{shape.gobs_in_x} * GobRowBytes;", ";"),
    "empty-read-alarms": ("    if (begin >= end) {\n        return false;\n    }\n    if (!IsModeled(old_shape)", "    if (!IsModeled(old_shape)"),
    "old-column-ignored": (CELL, "        const bool old_has = old_gob.row * GobRows < old_shape.height;"),
    "old-row-ignored": (CELL, "        const bool old_has = old_gob.column * GobRowBytes < old_shape.row_bytes;"),
    "old-only-full-gobs": (CELL, "        const bool old_has = (old_gob.column + 1) * GobRowBytes <= old_shape.row_bytes &&\n                             (old_gob.row + 1) * GobRows <= old_shape.height;"),
    "new-partial-column-written": (WRITTEN, "            written = new_gob.column * GobRowBytes < new_shape.row_bytes &&\n                      (new_gob.row + 1) * GobRows <= new_shape.height;"),
    "new-partial-row-written": (WRITTEN, "            written = (new_gob.column + 1) * GobRowBytes <= new_shape.row_bytes &&\n                      new_gob.row * GobRows < new_shape.height;"),
    "new-exact-column-not-written": (WRITTEN, "            written = (new_gob.column + 1) * GobRowBytes < new_shape.row_bytes &&\n                      (new_gob.row + 1) * GobRows <= new_shape.height;"),
    "new-exact-row-not-written": (WRITTEN, "            written = (new_gob.column + 1) * GobRowBytes <= new_shape.row_bytes &&\n                      (new_gob.row + 1) * GobRows < new_shape.height;"),
    "new-row-ignored": (WRITTEN, "            written = (new_gob.column + 1) * GobRowBytes <= new_shape.row_bytes;"),
    "new-column-ignored": (WRITTEN, "            written = (new_gob.row + 1) * GobRows <= new_shape.height;"),
    "before-new-origin-written": ("        bool written = false;\n        if (address < new_shape.origin) {\n            next", "        bool written = address < new_shape.origin;\n        if (address < new_shape.origin) {\n            next"),
    "before-old-origin-counts": ("    std::uint64_t address = (std::max)(begin, old_shape.origin);\n    while (address < end) {\n        const Gob old_gob = GobAt(old_shape, address);",
                                 "    std::uint64_t address = (std::max)(begin, old_shape.origin);\n    if (begin < old_shape.origin) {\n        return true;\n    }\n    while (address < end) {\n        const Gob old_gob = GobAt(old_shape, address);"),
    # Not here: dropping "end = min(end, old_end)" is equivalent (past the image every GOB has no texel); the line
    # only bounds the walk of a long read. Clipping too early is not equivalent, and is the next mutation.
    "old-end-one-block-row-short": ("    const std::uint64_t block_rows =\n        (std::uint64_t{old_shape.height} + (GobRows << old_shape.block_height) - 1) /",
                                    "    const std::uint64_t block_rows =\n        std::uint64_t{old_shape.height} /"),
    "step-by-old-gob-only": ("            next = (std::min)(next, new_gob.end);\n", ""),
    "first-gob-only": ("        address = next;\n    }\n    return false;", "        address = end;\n    }\n    return false;"),
    "block-height-ignored-in-row": ("        .row = (block_row << shape.block_height) + row_in_block,", "        .row = block_row + row_in_block,"),
    "block-height-ignored-in-column": ("        .column = in_block >> column_shift,", "        .column = in_block >> 9,"),
    "row-in-block-dropped": ("        .row = (block_row << shape.block_height) + row_in_block,", "        .row = (block_row << shape.block_height),"),
    "gob-from-address-not-origin": ("    const std::uint64_t offset = address - shape.origin;", "    const std::uint64_t offset = address - (shape.origin & ~std::uint64_t{0xffff});"),
    # The set.
    "add-accepts-empty": ("        if (begin >= end) {\n            return false;\n        }\n        const auto first", "        const auto first"),
    "add-touching-not-merged": ("[begin](const Interval& interval) { return interval.end >= begin; });", "[begin](const Interval& interval) { return interval.end > begin; });"),
    "add-touching-after-not-merged": (ADD_LOOP, "        while (last != intervals.end() && last->begin < end) {"),
    "add-merges-one-only": (ADD_LOOP, "        if (last != intervals.end() && last->begin <= end) {"),
    "add-keeps-new-begin": ("            merged.begin = (std::min)(merged.begin, last->begin);\n", ""),
    "add-keeps-new-end": ("            merged.end = (std::max)(merged.end, last->end);\n", ""),
    "mixed-never": (MIXED, "            merged.mixed |= last->mixed;"),
    "mixed-forgotten": (MIXED, "            merged.mixed |= last->old_shape != old_shape || last->new_shape != new_shape;"),
    "mixed-ignores-old-shape": (MIXED, "            merged.mixed |= last->mixed || last->new_shape != new_shape;"),
    "mixed-ignores-new-shape": (MIXED, "            merged.mixed |= last->mixed || last->old_shape != old_shape;"),
    "mixed-always": (MIXED, "            merged.mixed = true;"),
    "merged-keeps-first-shapes": ("        const auto position = intervals.erase(first, last);", "        if (first != last) {\n            merged.old_shape = first->old_shape;\n            merged.new_shape = first->new_shape;\n        }\n        const auto position = intervals.erase(first, last);"),
    "limit-not-enforced": ("        if (first == last && intervals.size() >= MaxIntervals) {\n            return false;\n        }\n", ""),
    "limit-refuses-merges-too": ("        if (first == last && intervals.size() >= MaxIntervals) {", "        if (intervals.size() >= MaxIntervals) {"),
    "limit-off-by-one": ("        if (first == last && intervals.size() >= MaxIntervals) {", "        if (first == last && intervals.size() > MaxIntervals) {"),
    "limit-drops-oldest": ("        if (first == last && intervals.size() >= MaxIntervals) {\n            return false;\n        }\n        const auto position = intervals.erase(first, last);\n        intervals.insert(position, merged);",
                           "        if (first == last && intervals.size() >= MaxIntervals) {\n            intervals.erase(intervals.begin());\n            intervals.push_back(merged);\n            return true;\n        }\n        const auto position = intervals.erase(first, last);\n        intervals.insert(position, merged);"),
    "remove-drops-whole-range": ("            if (interval.begin < begin) {\n                Interval left = interval;\n                left.end = begin;\n                kept.push_back(left);\n            }\n            if (interval.end > end) {\n                Interval right = interval;\n                right.begin = end;\n                kept.push_back(right);\n            }\n", ""),
    "remove-drops-left-part": ("            if (interval.begin < begin) {\n                Interval left = interval;\n                left.end = begin;\n                kept.push_back(left);\n            }\n", ""),
    "remove-drops-right-part": ("            if (interval.end > end) {\n                Interval right = interval;\n                right.begin = end;\n                kept.push_back(right);\n            }\n", ""),
    "remove-moves-origin-of-right-part": ("                right.begin = end;\n", "                right.begin = end;\n                right.old_shape.origin = end;\n                right.new_shape.origin = end;\n"),
    "remove-clears-mixed": ("                right.begin = end;\n", "                right.begin = end;\n                right.mixed = false;\n"),
    "remove-takes-touching": ("            if (interval.end <= begin || interval.begin >= end) {", "            if (interval.end < begin || interval.begin > end) {"),
    "remove-reports-no-change": ("            changed = true;\n            if (interval.begin < begin) {", "            if (interval.begin < begin) {"),
    "remove-always-reports-change": ("        bool changed = false;\n        std::vector<Interval> kept;", "        bool changed = true;\n        std::vector<Interval> kept;"),
    "remove-is-capped-by-limit": ("        if (changed) {\n            intervals = std::move(kept);", "        if (changed) {\n            if (kept.size() > MaxIntervals) {\n                kept.resize(MaxIntervals);\n            }\n            intervals = std::move(kept);"),
    "query-includes-touching-before": ("[begin](const Interval& interval) { return interval.end > begin; });\n        for (;", "[begin](const Interval& interval) { return interval.end >= begin; });\n        for (;"),
    "query-includes-touching-after": ("        for (; it != intervals.end() && it->begin < end; ++it) {", "        for (; it != intervals.end() && it->begin <= end; ++it) {"),
    "query-first-only": ("        for (; it != intervals.end() && it->begin < end; ++it) {\n            func(*it);", "        if (it != intervals.end() && it->begin < end) {\n            func(*it);"),
    "query-empty-read-touches": ("        if (begin >= end) {\n            return;\n        }\n", ""),
    "ranges-drop-last": ("            ranges.emplace_back(interval.begin, interval.end);", "            if (&interval != &intervals.back()) {\n                ranges.emplace_back(interval.begin, interval.end);\n            }"),
    # The published copy.
    "published-touching-end-counts": ("    return it != ranges.end() && it->first < end;", "    return it != ranges.end() && it->first <= end;"),
    "published-touching-begin-counts": ("ranges, begin, {}, [](const std::pair<std::uint64_t, std::uint64_t>& range) { return range.second; });",
                                        "ranges, begin, {}, [](const std::pair<std::uint64_t, std::uint64_t>& range) { return range.second + 1; });"),
    "published-first-range-only": ("    return it != ranges.end() && it->first < end;", "    return it == ranges.begin() && it != ranges.end() && it->first < end;"),
    "published-empty-read-touches": ("    if (begin >= end) {\n        return false;\n    }\n    const auto it = std::ranges::upper_bound(", "    const auto it = std::ranges::upper_bound("),
    "published-never-touches": ("    return it != ranges.end() && it->first < end;", "    return it != ranges.end() && it->first < end && false;"),
}

CBUF_REL = "video_core/texture_cache/cbuf_array_read.h"

# S18-B3: the bounded reads of constant buffer texture arrays.
CBUF_MUTATIONS = {
    "word-past-bound-read": ("    return offset + sizeof(std::uint32_t) <= bound_size;", "    return true;"),
    "block-reads-past-bound": ("    return std::min<std::uint64_t>(span, (bound_size - offset) & ~std::uint64_t{3});", "    return span;"),
    "block-copies-partial-word": ("(bound_size - offset) & ~std::uint64_t{3});", "(bound_size - offset));"),
    "tail-not-zeroed": ("    std::memset(out.data() + inside, 0, out.size() - inside);\n", ""),
}

ALIAS_REL = "video_core/texture_cache/alias_cover.h"
# D1 (docs/ocarina-walk-design.md 9.2): every condition of the cover predicate and of the size table.
ALIAS_MUTATIONS = {
    "alias-level-missing-accepted": ("        if (!covered) {\n            return false;", "        if (false) {\n            return false;"),
    "alias-level-match-ignored": ("copy.dst_subresource.base_level == static_cast<std::int32_t>(level) &&", "true &&"),
    "alias-base-layer-ignored": ("copy.dst_subresource.base_layer == 0 && ", ""),
    "alias-layers-ignored": ("copy.dst_subresource.num_layers >= layers &&", "true &&"),
    "alias-offset-ignored": ("copy.dst_offset == Offset3D{} && ", ""),
    "alias-width-ignored": ("copy.extent.width >= levels[level].width &&", "true &&"),
    "alias-height-ignored": ("                   copy.extent.height >= levels[level].height;", "                   true;"),
    "alias-width-off-by-one": ("copy.extent.width >= levels[level].width &&", "copy.extent.width + 1 >= levels[level].width &&"),
    "alias-format-ignored": ("        alias.image.format != target.format || ", "        "),
    "alias-target-type-ignored": ("!target.type_2d || ", ""),
    "alias-source-type-ignored": ("!alias.image.type_2d ||", "false ||"),
    "alias-source-sparse-ignored": ("alias.image.sparse || target.sparse", "target.sparse"),
    "alias-target-sparse-ignored": ("alias.image.sparse || target.sparse", "alias.image.sparse"),
    "alias-no-levels-accepted": (" || levels.empty()) {", ") {"),
    "alias-copy-loop-ignored": ("    if (!IsCopied(alias, target.samples) || ", "    if ("),
    "alias-added-ignored": ("    return alias.has_copies && !alias.cpu_modified", "    return !alias.cpu_modified"),
    "alias-cpu-modified-ignored": (" && !alias.cpu_modified && alias.gpu_modified", " && alias.gpu_modified"),
    "alias-gpu-modified-ignored": (" && alias.gpu_modified && alias.safe_gpu_copy", " && alias.safe_gpu_copy"),
    "alias-safe-copy-ignored": (" && alias.safe_gpu_copy &&\n", " &&\n"),
    "alias-samples-ignored": ("           alias.image.samples == target_samples;", "           true;"),
    # P-2a (docs/ocarina-walk-design.md 39, 41.2): the upload decision.
    "decision-skips-with-any-alias": ("        return WritesWholeImage(candidate.alias, target, levels, layers, candidate.copies);",
                                      "        return true;"),
    "decision-first-alias-only": ("    return std::ranges::any_of(aliases, [&](const AliasCopy& candidate) {",
                                  "    return std::ranges::any_of(aliases.first((std::min)(aliases.size(), std::size_t{1})), [&](const AliasCopy& candidate) {"),
    "decision-whole-copy-ignored": ("    if (policy == AliasCopyUpload::Skip && whole_alias_copy && !deferred_upload) {", "    if (false) {"),
    "decision-deferred-ignored": ("    if (policy == AliasCopyUpload::Skip && whole_alias_copy && !deferred_upload) {", "    if (policy == AliasCopyUpload::Skip && whole_alias_copy) {"),
    "decision-alias-before-clear": ("    if (covering_clear) {\n        return Upload::SkippedCoveringClear;\n    }\n    if (policy == AliasCopyUpload::Skip && whole_alias_copy && !deferred_upload) {\n        return Upload::SkippedWholeAliasCopy;\n    }",
                                    "    if (policy == AliasCopyUpload::Skip && whole_alias_copy && !deferred_upload) {\n        return Upload::SkippedWholeAliasCopy;\n    }\n    if (covering_clear) {\n        return Upload::SkippedCoveringClear;\n    }"),
    # docs/native-shader-gaps.md S16.37: the policy alias_copy_upload.
    "decision-policy-ignored": ("    if (policy == AliasCopyUpload::Skip && whole_alias_copy && !deferred_upload) {", "    if (whole_alias_copy && !deferred_upload) {"),
    "decision-policy-overrides-clear": ("    if (covering_clear) {\n        return Upload::SkippedCoveringClear;\n    }\n    if (policy == AliasCopyUpload::Skip",
                                        "    if (covering_clear && policy == AliasCopyUpload::Skip) {\n        return Upload::SkippedCoveringClear;\n    }\n    if (policy == AliasCopyUpload::Skip"),
    "sizes-interval-not-reset": ("            entries.clear();\n            top = {};\n", ""),
    "sizes-tie-takes-last": ("        if (entry.created > top.created) {", "        if (entry.created >= top.created) {"),
    "sizes-top-never-moves": ("        if (entry.created > top.created) {", "        if (top.created == 0) {"),
    "sizes-duplicates-kept": ("        if (std::ranges::find(entry.sizes, size) == entry.sizes.end()) {", "        if (true) {"),
    "sizes-unbounded": ("            if (entry.sizes.size() < MaxSizesPerAddress) {", "            if (true) {"),
    "sizes-square-counted": ("result.non_square += width != height ? 1 : 0;", "result.non_square += 1;"),
    "sizes-min-ignores-height": ("entry.min_side = (std::min)({entry.min_side, width, height});", "entry.min_side = (std::min)(entry.min_side, width);"),
    "sizes-max-ignores-width": ("entry.max_side = (std::max)({entry.max_side, width, height});", "entry.max_side = (std::max)(entry.max_side, height);"),
    # Walk-B3 (docs/ocarina-walk-design.md 16).
    "sizes-partial-published-as-complete": ("    const std::string bound = top.saturated ? \"at least \" : \"\";", "    const std::string bound = \"\";"),
    "sizes-saturation-never-set": ("                entry.saturated = true;\n", ""),
    "sizes-saturation-not-published": ("                   .saturated = entry.saturated};", "                   .saturated = false};"),
    "sizes-sides-only-from-the-list": ("        entry.min_side = (std::min)({entry.min_side, width, height});\n        entry.max_side = (std::max)({entry.max_side, width, height});\n",
                                       ""),
    "sizes-sides-only-of-kept-sizes": ("        entry.min_side = (std::min)({entry.min_side, width, height});\n        entry.max_side = (std::max)({entry.max_side, width, height});\n        const std::pair<std::uint32_t, std::uint32_t> size{width, height};\n        if (std::ranges::find(entry.sizes, size) == entry.sizes.end()) {\n            if (entry.sizes.size() < MaxSizesPerAddress) {\n                entry.sizes.push_back(size);",
                                       "        const std::pair<std::uint32_t, std::uint32_t> size{width, height};\n        if (std::ranges::find(entry.sizes, size) == entry.sizes.end()) {\n            if (entry.sizes.size() < MaxSizesPerAddress) {\n                entry.min_side = (std::min)({entry.min_side, width, height});\n                entry.max_side = (std::max)({entry.max_side, width, height});\n                entry.sizes.push_back(size);"),
    "sizes-reset-keeps-saturation": ("            entries.clear();\n",
                                     "            for (auto& [kept_address, kept] : entries) {\n                kept.created = 0;\n                kept.sizes.clear();\n                kept.min_side = UINT32_MAX;\n                kept.max_side = 0;\n            }\n"),
}

SUPERSEDED_REL = "video_core/texture_cache/superseded_target.h"
SHAPE = "    if (!image.type_2d || image.levels != 1 || image.layers != 1 || image.samples != 1 || image.excluded_flags) {"
AGE = "    if (image.last_use > now || now - image.last_use < MinIdleFrames) {"
WHOLE = "    const bool whole = image.begin < image.end && other.begin <= image.begin && image.end <= other.end;"
OTHER_SHAPE = "        other.width != image.width || other.height != image.height || other.format != image.format;"
COVERS = "    return whole && other_shape && other.last_use > image.last_use;"
# docs/gpu-contract-inventory.md 7.10.37: every condition of the superseded target decision. Each pattern occurs once.
SUPERSEDED_MUTATIONS = {
    "sst-gpu-modified-ignored": ("    if (!image.gpu_modified || image.cpu_modified) {", "    if (image.cpu_modified) {"),
    "sst-cpu-modified-ignored": ("    if (!image.gpu_modified || image.cpu_modified) {", "    if (!image.gpu_modified) {"),
    "sst-type-ignored": (SHAPE, SHAPE.replace("!image.type_2d || ", "")),
    "sst-levels-ignored": (SHAPE, SHAPE.replace("image.levels != 1 || ", "")),
    "sst-levels-at-most-one": (SHAPE, SHAPE.replace("image.levels != 1", "image.levels > 1")),
    "sst-layers-ignored": (SHAPE, SHAPE.replace("image.layers != 1 || ", "")),
    "sst-samples-ignored": (SHAPE, SHAPE.replace("image.samples != 1 || ", "")),
    "sst-excluded-flags-ignored": (SHAPE, SHAPE.replace(" || image.excluded_flags", "")),
    "sst-read-by-cpu-ignored": ("    if (image.read_by_cpu) {\n        return Reason::ReadByCpu;", "    if (false) {\n        return Reason::ReadByCpu;"),
    "sst-age-ignored": (AGE, "    if (image.last_use > now) {"),
    "sst-age-off-by-one": (AGE, "    if (image.last_use > now || now - image.last_use <= MinIdleFrames) {"),
    "sst-future-tick-old": (AGE, "    if (now - image.last_use < MinIdleFrames) {"),
    "sst-age-constant-59": ("inline constexpr std::uint64_t MinIdleFrames = 60;", "inline constexpr std::uint64_t MinIdleFrames = 59;"),
    "sst-bound-ignored": ("    if (image.bound) {\n        return Reason::Bound;", "    if (false) {\n        return Reason::Bound;"),
    "sst-queued-ignored": ("    if (image.download_queued) {\n        return Reason::DownloadQueued;", "    if (false) {\n        return Reason::DownloadQueued;"),
    "sst-cover-ignored": ("    if (Coverer(image, others) == others.size()) {\n        return Reason::NotCovered;", "    if (false) {\n        return Reason::NotCovered;"),
    "sst-cover-begin-ignored": (WHOLE, WHOLE.replace(" && other.begin <= image.begin", "")),
    "sst-cover-end-ignored": (WHOLE, WHOLE.replace(" && image.end <= other.end", "")),
    "sst-overlap-is-enough": (WHOLE, "    const bool whole = image.begin < image.end && other.begin < image.end && image.begin < other.end;"),
    "sst-empty-covered": (WHOLE, WHOLE.replace("image.begin < image.end && ", "")),
    "sst-same-shape-covers": (COVERS, "    return whole && other.last_use > image.last_use;"),
    "sst-width-not-shape": (OTHER_SHAPE, OTHER_SHAPE.replace("other.width != image.width || ", "")),
    "sst-height-not-shape": (OTHER_SHAPE, OTHER_SHAPE.replace("other.height != image.height || ", "")),
    "sst-format-not-shape": (OTHER_SHAPE, OTHER_SHAPE.replace(" || other.format != image.format", "")),
    "sst-older-covers": (COVERS, "    return whole && other_shape;"),
    "sst-tie-covers": (COVERS, "    return whole && other_shape && other.last_use >= image.last_use;"),
    "sst-coverer-first-not-newest": ("(found == others.size() || others[index].last_use > others[found].last_use)",
                                     "found == others.size()"),
    "sst-coverer-last-not-newest": ("(found == others.size() || others[index].last_use > others[found].last_use)",
                                    "true"),
    "sst-gauge-counts-recent-out": ("    return own != Reason::NotGpuOnly && own != Reason::Shape && Coverer(image, others) != others.size();",
                                    "    return own == Reason::Delete && Coverer(image, others) != others.size();"),
    "sst-gauge-ignores-shape": ("    return own != Reason::NotGpuOnly && own != Reason::Shape && Coverer(image, others) != others.size();",
                                "    return own != Reason::NotGpuOnly && Coverer(image, others) != others.size();"),
    "sst-gauge-ignores-cover": ("    return own != Reason::NotGpuOnly && own != Reason::Shape && Coverer(image, others) != others.size();",
                                "    return own != Reason::NotGpuOnly && own != Reason::Shape;"),
    "sst-deletions-per-frame-17": ("inline constexpr std::uint32_t MaxDeletionsPerFrame = 16;", "inline constexpr std::uint32_t MaxDeletionsPerFrame = 17;"),
    "sst-own-before-bound-swapped": ("    if (const Reason own = JudgeOwn(image, now); own != Reason::Delete) {\n        return own;\n    }\n    if (image.bound) {\n        return Reason::Bound;\n    }",
                                     "    if (image.bound) {\n        return Reason::Bound;\n    }\n    if (const Reason own = JudgeOwn(image, now); own != Reason::Delete) {\n        return own;\n    }"),
}

BUDGET_REL = "video_core/texture_cache/collector_budget.h"
# docs/gpu-contract-inventory.md 7.10.37: the budget of a collector pass. Each pattern occurs once.
BUDGET_MUTATIONS = {
    "gcb-deletions-not-stopping": ("        if (deletions == 0 || examined == MaxExamined) {", "        if (examined == MaxExamined) {"),
    "gcb-examined-uncapped": ("        if (deletions == 0 || examined == MaxExamined) {", "        if (deletions == 0) {"),
    "gcb-examined-not-counted": ("        ++examined;\n", ""),
    "gcb-skip-spends-deletion": ("        ++examined;\n", "        ++examined;\n        --deletions;\n"),
    "gcb-deleted-not-counted": ("        if (deletions != 0) {\n            --deletions;\n        }", "        (void)0;"),
    "gcb-deleted-wraps": ("        if (deletions != 0) {\n            --deletions;\n        }", "        --deletions;"),
    "gcb-cap-off-by-one": ("examined == MaxExamined) {", "examined > MaxExamined) {"),
    "gcb-cutbycap-ignores-deletions": ("        return deletions != 0 && examined == MaxExamined;", "        return examined == MaxExamined;"),
    "gcb-cutbycap-never": ("        return deletions != 0 && examined == MaxExamined;", "        return false;"),
    "gcb-cutbycap-early": ("        return deletions != 0 && examined == MaxExamined;", "        return deletions != 0 && examined >= MaxExamined - 1;"),
    "gcb-skipped-not-refunded": ("        if (refund_skips && examined != 0) {\n            --examined;\n        }", "        (void)0;"),
    "gcb-skipped-refunded-in-legacy": ("        if (refund_skips && examined != 0) {\n            --examined;\n        }", "        if (examined != 0) {\n            --examined;\n        }"),
    "gcb-refund-wraps": ("        if (refund_skips && examined != 0) {", "        if (refund_skips) {"),
    "gcb-walked-cap-ignored": ("        if (deletions == 0 || examined == MaxExamined || (refund_skips && walked == MaxWalked)) {", "        if (deletions == 0 || examined == MaxExamined) {"),
    "gcb-walked-cap-in-legacy": ("        if (deletions == 0 || examined == MaxExamined || (refund_skips && walked == MaxWalked)) {", "        if (deletions == 0 || examined == MaxExamined || walked == MaxWalked) {"),
    "gcb-walked-not-counted": ("        ++examined;\n        ++walked;\n", "        ++examined;\n"),
    "gcb-walked-cap-off-by-one": ("(refund_skips && walked == MaxWalked)) {\n            return false;", "(refund_skips && walked > MaxWalked)) {\n            return false;"),
    "gcb-walked-cap-1024": ("inline constexpr std::size_t MaxWalked = 4096;", "inline constexpr std::size_t MaxWalked = 1024;"),
    "gcb-cap-128": ("inline constexpr std::size_t MaxExamined = 256;", "inline constexpr std::size_t MaxExamined = 128;"),
    # The sentenced bytes.
    "gcb-slot-not-freed": ("        total -= bytes[index];\n", ""),
    "gcb-slot-not-cleared": ("        total -= bytes[index];\n        bytes[index] = 0;\n", "        total -= bytes[index];\n"),
    "gcb-freed-one-tick-early": ("        index = (index + 1) % TICKS;\n        total -= bytes[index];",
                                 "        total -= bytes[(index + 2) % TICKS];\n        bytes[(index + 2) % TICKS] = 0;\n        index = (index + 1) % TICKS;\n        total -= bytes[index];"),
    "gcb-push-not-totalled": ("        bytes[index] += size;\n        total += size;", "        bytes[index] += size;"),
    "gcb-exclude-ignored": ("        return device_usage > total ? device_usage - total : 0;", "        return device_usage;"),
    "gcb-exclude-wraps": ("        return device_usage > total ? device_usage - total : 0;", "        return device_usage - total;"),
}

CENSUS_REL = "video_core/texture_cache/video_memory_census.h"
# docs/gpu-contract-inventory.md 7.10.38 (VM-0): the class and the age of a live image. Each pattern occurs once.
CENSUS_MUTATIONS = {
    "vmc-costly-and-needs-swapped": ("    if (costly_load) {\n        return Class::CostlyLoad;\n    }\n    if (bad_overlap) {\n        return Class::BadOverlap;\n    }\n    return downloadable ? Class::NeedsDownload : Class::Other;",
                                     "    if (costly_load) {\n        return Class::NeedsDownload;\n    }\n    if (bad_overlap) {\n        return Class::BadOverlap;\n    }\n    return downloadable ? Class::CostlyLoad : Class::Other;"),
    "vmc-bad-overlap-and-other-swapped": ("        return Class::BadOverlap;\n    }\n    return downloadable ? Class::NeedsDownload : Class::Other;",
                                          "        return Class::Other;\n    }\n    return downloadable ? Class::NeedsDownload : Class::BadOverlap;"),
    "vmc-downloadable-before-bad-overlap": ("    if (bad_overlap) {\n        return Class::BadOverlap;\n    }\n    return downloadable ? Class::NeedsDownload : Class::Other;",
                                            "    if (downloadable) {\n        return Class::NeedsDownload;\n    }\n    return bad_overlap ? Class::BadOverlap : Class::Other;"),
    "vmc-costly-not-first": ("    if (costly_load) {\n        return Class::CostlyLoad;\n    }\n    if (bad_overlap) {",
                             "    if (bad_overlap) {\n        return Class::BadOverlap;\n    }\n    if (costly_load) {\n        return Class::CostlyLoad;\n    }\n    if (false) {"),
    "vmc-recent-51": ("inline constexpr std::uint64_t RecentFrames = 50;", "inline constexpr std::uint64_t RecentFrames = 51;"),
    "vmc-recent-49": ("inline constexpr std::uint64_t RecentFrames = 50;", "inline constexpr std::uint64_t RecentFrames = 49;"),
    "vmc-middle-601": ("inline constexpr std::uint64_t MiddleFrames = 600;", "inline constexpr std::uint64_t MiddleFrames = 601;"),
    "vmc-middle-strict": ("idle <= MiddleFrames ? Age::Middle", "idle < MiddleFrames ? Age::Middle"),
    "vmc-age-wraps": ("frame_tick > last_use ? frame_tick - last_use : 0", "frame_tick - last_use"),
    "vmc-bytes-not-summed": ("        bytes[static_cast<std::size_t>(cls)][static_cast<std::size_t>(age)] += size_bytes;", "        bytes[static_cast<std::size_t>(cls)][static_cast<std::size_t>(age)] = size_bytes;"),
    "vmc-reused-printed-as-new": ("    return request == expected ? SampleState::New : SampleState::Reused;", "    return SampleState::New;"),
    "vmc-absent-as-reused": ("    if (request == 0) {\n        return SampleState::Absent;\n    }", "    if (request == 0) {\n        return SampleState::Reused;\n    }"),
    "vmc-incoherent-ignored": ("    if (!coherent) {\n        return SampleState::InProgress;\n    }\n", ""),
    "vmc-expected-off-by-one": ("request == expected ?", "request + 1 == expected ?"),
    "vmc-explained-by-census-sign": ("    if (collector_change <= 0) {", "    if (census_change <= 0) {"),
    "vmc-explained-zero-as-growth": ("    if (collector_change <= 0) {", "    if (collector_change < 0) {"),
    "vmc-age-wraps": ("    return report_stamp > sample_stamp ? report_stamp - sample_stamp : 0;", "    return report_stamp - sample_stamp;"),
    "vmc-box-no-retry-check": ("            if (version_.load(std::memory_order_relaxed) == before) {", "            if (true) {"),
    "vmc-box-odd-read": ("            if ((before & 1) != 0) {\n                continue;\n            }\n", ""),
    "vmc-box-publish-no-odd": ("        version_.store(version_.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);\n        std::atomic_thread_fence(std::memory_order_release);\n", ""),
    "vmc-box-out-written-torn": ("                out = copy;\n                return true;\n            }\n        }\n        return false;", "                out = copy;\n                return true;\n            }\n            out = copy;\n        }\n        return false;"),
    "vmc-box-field-skipped": ("        passes_.store(sample.passes, std::memory_order_relaxed);\n", ""),
    "vmc-box-reset-keeps-request": ("        Publish(Sample{});\n        version_.store(0, std::memory_order_relaxed);", "        version_.store(0, std::memory_order_relaxed);"),
    "vmc-change-wraps": ("    return after >= before ? static_cast<std::int64_t>(after - before) : -static_cast<std::int64_t>(before - after);", "    return after >= before ? static_cast<std::int64_t>(after - before) : 0;"),
        "vmc-explained-negative-not-held": ("    return (census_change > 0 ? census_change : 0) * 100 / collector_change;", "    return census_change * 100 / collector_change;"),
    "vmc-explained-held-at-one": ("(census_change > 0 ? census_change : 0)", "(census_change > 0 ? census_change : 1)"),
    "vmc-explained-percent-lost": ("    return (census_change > 0 ? census_change : 0) * 100 / collector_change;", "    return (census_change > 0 ? census_change : 0) / collector_change;"),
    "vmc-images-in-wrong-age": ("        ++images[static_cast<std::size_t>(cls)][static_cast<std::size_t>(age)];", "        ++images[static_cast<std::size_t>(cls)][0];"),
}

SLICE_REL = "video_core/forced_wait_slice.h"
# docs/draw-path-plan.md 32.131 (NAF-M): the split of a forced fence wait and the shared buckets. Each pattern occurs once.
SLICE_MUTATIONS = {
    "fws-elapsed-wraps": ("    return to > from ? to - from : 0;", "    return to - from;"),
    "fws-tail-from-queued": ("    split.tail = Elapsed(ahead_until, tail.done);", "    split.tail = Elapsed(tail.queued, tail.done);"),
    "fws-tail-from-prev": ("    split.tail = Elapsed(ahead_until, tail.done);", "    split.tail = Elapsed(tail.prev_finished, tail.done);"),
    "fws-ahead-from-start": ("    split.ahead = Elapsed(tail.queued, ahead_until);", "    split.ahead = Elapsed(tail.start, ahead_until);"),
    "fws-ahead-not-clamped": ("    const std::uint64_t ahead_until = tail.prev_finished > tail.queued ? tail.prev_finished : tail.queued;", "    const std::uint64_t ahead_until = tail.prev_finished;"),
    "fws-empty-strict": ("    split.queue_empty = tail.prev_finished <= tail.queued;", "    split.queue_empty = tail.prev_finished < tail.queued;"),
    "fws-emission-from-end": ("    split.emission = Elapsed(tail.start, tail.queued);", "    split.emission = Elapsed(tail.start, tail.end);"),
    "fws-rest-lost": ("    split.rest = Elapsed(tail.done, tail.end);", "    split.rest = 0;"),
    "fws-stub-not-counted": ("        stubs.fetch_add(tail_stamps.stubbed ? 1 : 0, std::memory_order_relaxed);", "        stubs.fetch_add(0, std::memory_order_relaxed);"),
    "fws-tail-bucket-from-total": ("static_cast<double>(split.tail) / ticks_per_us", "static_cast<double>(split.total) / ticks_per_us"),
    "fws-tail-take-keeps": ("        taken.tail = take(tail);", "        taken.tail = tail.load(std::memory_order_relaxed);"),
    "fws-bucket-no-clamp": ("    while (gap_us != 0 && bucket + 1 < BucketCount) {", "    while (gap_us != 0) {"),
    "fws-percentile-rank-floor": ("    const std::uint64_t rank = (total * percent + 99) / 100;", "    const std::uint64_t rank = (total * percent) / 100;"),
    "fws-percentile-lower-edge": ("            return BucketUpperUs(bucket);\n        }\n    }\n    return BucketUpperUs(BucketCount - 1);", "            return bucket == 0 ? 0 : BucketUpperUs(bucket - 1);\n        }\n    }\n    return BucketUpperUs(BucketCount - 1);"),
}

REPEAT_REL = "video_core/repeat_ceiling.h"
# docs/draw-path-plan.md 32.145 (XP-4): the two ceilings. Each pattern occurs once.
REPEAT_MUTATIONS = {
    "rc-macro-threshold-off": ("scan.macro_words += target >= macro_first ? 1 : 0;", "scan.macro_words += target > macro_first ? 1 : 0;"),
    "rc-inline-not-counted": ("            scan.macro_words += method >= macro_first ? 1 : 0;\n            break;", "            break;"),
    "rc-increase-once-flat": ("                                             : mode == 5 && i != 0    ? method + 1", "                                             : mode == 5 && i != 0    ? method"),
    "rc-count-past-end": ("const std::size_t data = (std::min)(static_cast<std::size_t>(count), words.size() - index);", "const std::size_t data = static_cast<std::size_t>(count) < words.size() - index ? count : 0;"),
    "rc-list-current-frame": ("        totals.repeated_words.fetch_add(set.InPrevious(scan.hash) ? scan.words : 0, std::memory_order_relaxed);", "        totals.repeated_words.fetch_add(scan.words, std::memory_order_relaxed);"),
    "rc-sets-not-swapped": ("        previous.swap(current);\n", ""),
    "rc-draw-buffers-as-textures": ("buffer_set.InPrevious(signature.buffers)", "buffer_set.InPrevious(signature.textures)"),
    "rc-frames-not-counted": ("        totals.frames.fetch_add(1, std::memory_order_relaxed);\n        all_set.NextFrame();", "        all_set.NextFrame();"),
}

if __name__ == "__main__":
    argv = sys.argv[1:]
    unknown = (set(argv) - set(MUTATIONS) - set(RANGES_MUTATIONS) - set(ALIAS_MUTATIONS) - set(CBUF_MUTATIONS) -
               set(SUPERSEDED_MUTATIONS) - set(BUDGET_MUTATIONS) - set(CENSUS_MUTATIONS) - set(SLICE_MUTATIONS) - set(REPEAT_MUTATIONS))
    if unknown:
        print(f"EXECUTOR ERROR: unknown mutation: {unknown}", file=sys.stderr)
        sys.exit(2)
    # no -Werror: a mutation may leave a parameter unused
    groups = (
        (HEADER_REL, "clear_cover.cpp", "[clear-cover]", MUTATIONS, "clear", "clear cover mutants"),
        (RANGES_REL, "discarded_ranges.cpp", "[discarded-ranges]", RANGES_MUTATIONS, "ranges", "discarded ranges mutants"),
        (ALIAS_REL, "alias_cover.cpp", "[alias-cover]", ALIAS_MUTATIONS, "alias", "alias cover mutants"),
        (CBUF_REL, "cbuf_array_read.cpp", "[cbuf-array-read]", CBUF_MUTATIONS, "cbuf", "cbuf array read mutants"),
        (SUPERSEDED_REL, "superseded_target.cpp", "[superseded-target]", SUPERSEDED_MUTATIONS, "superseded",
         "superseded target mutants"),
        (BUDGET_REL, "collector_budget.cpp", "[collector-budget]", BUDGET_MUTATIONS, "budget", "collector budget mutants"),
        (CENSUS_REL, "video_memory_census.cpp", "[video-memory-census]", CENSUS_MUTATIONS, "census",
         "video memory census mutants"),
        (SLICE_REL, "forced_wait_slice.cpp", "[forced-wait-slice]", SLICE_MUTATIONS, "slice",
         "forced wait slice mutants"),
        (REPEAT_REL, "repeat_ceiling.cpp", "[repeat-ceiling]", REPEAT_MUTATIONS, "repeat", "repeat ceiling mutants"),
    )
    for rel, test, tag, mutations, directory, label in groups:
        selected = [name for name in argv if name in mutations]
        if argv and not selected:
            continue
        code = header_mutants.main(ROOT, ROOT / "src" / rel, rel, ROOT / "src/tests/video_core" / test, tag, mutations,
                                   OUT / directory, label, selected, warnings=["-Wall", "-Wextra"])
        if code:
            sys.exit(code)
    sys.exit(0)
