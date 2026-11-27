# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/critical-path-study.md 10.48 (E2-3, policy e2_buffer_handoff): the pure parts of the experiment.

Mutates a COPY of src/video_core/e2_buffer_handoff.h (the copy precedes src/ on the include path; the source is never
touched), builds src/tests/video_core/e2_buffer_handoff.cpp against it and runs every [e2-buffer-handoff] case alone
through the shared Catch2 executor via tools/common/header_mutants.py. Only a normal CHECK/REQUIRE failure kills a mutant.

Not covered here (no cloud build): the wiring in the buffer cache runtime (the binds into the record, RetainForRender),
the graphics pipeline's halves (vk_graphics_pipeline.cpp) and the rasterizer (TryPostDraw, the shutdown clear)."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("E2_BUFFER_HANDOFF_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "e2-buffer-handoff-mutants"))
HEADER = ROOT / "src/video_core/e2_buffer_handoff.h"
TEST = ROOT / "src/tests/video_core/e2_buffer_handoff.cpp"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    # The mode and who touches the queue.
    "active-without-render-thread": ("return mode == Mode::On && render_thread_on;", "return mode == Mode::On || render_thread_on;"),
    "name-on-wrong": ('        return "on";', '        return "e2-3";'),
    "records-on-any-half": ("return half == Half::E && slot_handoff;", "return half != Half::Whole && slot_handoff;"),
    "writes-on-r-without-slot": ("return half == Half::R && slot_handoff;", "return half == Half::R && (slot_handoff || true);"),
    "e-still-acquires": ("return slot_handoff ? half == Half::R : half != Half::R;", "return half != Half::R || slot_handoff;"),
    "e-still-checks-room": ("    return !handoff;", "    return handoff || !handoff;"),
    # The record (item 1): per-slot reuse, stages, geometry.
    "clear-keeps-descriptors": ("        descriptors.clear();\n        stages.fill({});", "        stages.fill({});"),
    "clear-keeps-stages": ("        descriptors.clear();\n        stages.fill({});", "        descriptors.clear();"),
    "clear-keeps-index": ("        index = {};\n        run_count = 0;", "        run_count = 0;"),
    "clear-keeps-runs": ("        run_count = 0;\n        vertex_used = 0;", "        vertex_used = 0;"),
    "clear-releases-memory": ("        descriptors.clear();\n        stages.fill({});", "        descriptors.clear();\n        descriptors.shrink_to_fit();\n        stages.fill({});"),
    "stage-count-from-zero": ("stages[stage].count = static_cast<std::uint32_t>(descriptors.size()) - stages[stage].begin;",
                              "stages[stage].count = static_cast<std::uint32_t>(descriptors.size());"),
    "emit-stage-from-zero": ("const Descriptor& entry = descriptors[range.begin + i];", "const Descriptor& entry = descriptors[i];"),
    "emit-stage-fields-swapped": ("add(entry.handle, entry.address, entry.offset, entry.size);", "add(entry.handle, entry.offset, entry.address, entry.size);"),
    "run-overflow-accepted": ("vertex_used + count > kVertexBindings || ", ""),
    "run-mismatch-accepted": ("count == 0 || offsets.size() != count || ", "count == 0 || "),
    "run-values-at-zero": ("runs[run_count++] = {first, static_cast<std::uint32_t>(count), at};",
                           "runs[run_count++] = {first, static_cast<std::uint32_t>(count), 0};"),
    "run-first-dropped": ("runs[run_count++] = {first, static_cast<std::uint32_t>(count), at};",
                          "runs[run_count++] = {0, static_cast<std::uint32_t>(count), at + 0 * first};"),
    "geometry-index-skipped": ("        if (index.valid) {\n            sink.IndexBind", "        if (false) {\n            sink.IndexBind"),
    "geometry-ext-ignored": ("            if (vertex_ext) {", "            if (false) {"),
    "index-first-wins": ("        index = {true, handle, offset, type};", "        if (!index.valid) {\n            index = {true, handle, offset, type};\n        }"),
    # The retention (item 2).
    "retain-caught-up-strict": ("        if (played() >= retire_packet) {", "        if (played() > retire_packet) {"),
    "retain-always-gpu": ("            entries.push_back({State::WaitingRender, retire_packet, 0, std::move(buffer)});",
                          "            entries.push_back({State::WaitingGpu, retire_packet, tick(), std::move(buffer)});"),
    "retain-tick-before-played": ("        if (played() >= retire_packet) {\n            entries.push_back({State::WaitingGpu, retire_packet, tick(), std::move(buffer)});",
                                  "        const std::uint64_t early = tick();\n        if (played() >= retire_packet) {\n            entries.push_back({State::WaitingGpu, retire_packet, early, std::move(buffer)});"),
    "collect-tick-before-played": ("        const std::uint64_t played_now = played();\n        std::optional<std::uint64_t> tick_now; // read once, and only after `played_now`",
                                   "        std::optional<std::uint64_t> tick_now = tick();\n        const std::uint64_t played_now = played();"),
    "collect-destroys-waiting-render": ("            if (entry.state == State::WaitingGpu && is_free(entry.gpu_tick)) {",
                                        "            if (is_free(entry.gpu_tick)) {"),
    "collect-destroys-before-free": ("            if (entry.state == State::WaitingGpu && is_free(entry.gpu_tick)) {",
                                     "            if (entry.state == State::WaitingGpu && (is_free(entry.gpu_tick) || true)) {"),
    "collect-passes-before-played": ("played_now >= entry.retire_packet) {", "played_now + 1 >= entry.retire_packet) {"),
    "collect-gpu-tick-stale": ("                entry.gpu_tick = *tick_now;", "                entry.gpu_tick = entry.retire_packet + 0 * *tick_now;"),
    "collect-skips-next-after-destroy": ("                ++result.destroyed;\n                continue;", "                ++result.destroyed;\n                ++at;\n                continue;"),
    "clear-after-idle-keeps": ("        const std::size_t count = entries.size();\n        entries.clear();", "        const std::size_t count = entries.size();"),
    # The Render thread line part.
    "line-said-with-off": ("    if (mode == Mode::Off) {\n        return {};", "    if (false) {\n        return {};"),
    "line-active-without-render-thread": ("    if (!render_thread_on) {\n        return line", "    if (!render_thread_on && false) {\n        return line"),
    "line-take-keeps-refused": ("        s.refused = take(refused);", "        s.refused = refused.load();"),
    "line-cleared-always": ("    if (c.cleared != 0) {", "    if (true) {"),
}

if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/e2_buffer_handoff.h", TEST, "[e2-buffer-handoff]", MUTATIONS, OUT,
                                 "e2_buffer_handoff mutants", sys.argv[1:]))
