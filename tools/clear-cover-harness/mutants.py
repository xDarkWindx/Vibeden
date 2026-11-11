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

if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, ROOT / "src" / HEADER_REL, HEADER_REL,
                                 ROOT / "src/tests/video_core/clear_cover.cpp", "[clear-cover]", MUTATIONS, OUT,
                                 "clear cover mutants", sys.argv[1:],
                                 warnings=["-Wall", "-Wextra"]))  # no -Werror: a mutation may leave a parameter unused
