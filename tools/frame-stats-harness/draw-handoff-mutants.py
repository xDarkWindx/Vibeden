# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/draw-path-plan.md 32.193 (policy draw_handoff): the bind notes, the lean comparison of the
constant buffer bindings, the verify comparisons and the counters of src/video_core/draw_handoff.h, and the capture
comparison of src/video_core/render_view.h (HandleCapture::SameAs). Mutates a COPY of one header at a time, builds
src/tests/video_core/draw_handoff.cpp against it and runs every [draw-handoff] case alone through the shared Catch2
executor (tools/common/header_mutants.py). Only a normal CHECK/REQUIRE failure kills a mutant.

Left out on purpose: WalkChanges (the tests' oracle of the walk, not used by the emulator)."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("DRAW_HANDOFF_MUTANTS_OUT", Path(os.environ.get("TMPDIR", "/tmp")) / "draw-handoff-mutants"))
TEST = ROOT / "src/tests/video_core/draw_handoff.cpp"

# Each pattern must occur exactly once in its header.
HANDOFF = {
    "note-outside-dropped": ("            outside = true;\n            return;", "            return;"),
    "note-stage-bound": ("if (stage >= Stages || slot >= Banks)", "if (stage > Stages || slot >= Banks)"),
    "note-slot-bound": ("if (stage >= Stages || slot >= Banks)", "if (stage >= Stages || slot > Banks)"),
    "count-last-word": ("            count += static_cast<std::size_t>(std::popcount(word));",
                        "            count = static_cast<std::size_t>(std::popcount(word));"),
    # A swapped (slot, stage) would index past the stages (a crash, not a kill): the slot moves by one instead.
    "foreach-slot-off": ("visit(static_cast<std::uint8_t>(bit / Banks), static_cast<std::uint8_t>(bit % Banks));",
                         "visit(static_cast<std::uint8_t>(bit / Banks), static_cast<std::uint8_t>((bit + 1) % Banks));"),
    "foreach-first-word": ("        for (std::size_t i = 0; i < bits.size(); ++i) {\n            for (std::uint64_t word",
                           "        for (std::size_t i = 0; i < 1; ++i) {\n            for (std::uint64_t word"),
    "clear-keeps-outside": ("        bits = {};\n        outside = false;", "        bits = {};"),
    "differs-no-enabled": ("now.size != sent.size || now.enabled != sent.enabled;", "now.size != sent.size;"),
    "differs-no-size": ("now.address != sent.address || now.size != sent.size ||", "now.address != sent.address ||"),
    "noted-sent-kept": ("            emit(stage, slot, binding);\n            last = binding;",
                        "            emit(stage, slot, binding);"),
    "noted-emits-same": ("        if (BindingDiffers(binding, last)) {\n            emit(stage, slot, binding);",
                         "        if (true) {\n            emit(stage, slot, binding);"),
    "noted-count-zero": ("            last = binding;\n            ++count;\n        }\n    });",
                         "            last = binding;\n        }\n    });"),
    "same-changes-short-b": ("    if (a_count != b_count) {\n        return false;", "    if (a_count < b_count) {\n        return false;"),
    "same-changes-no-stage": ("if (a[i].stage != b[i].stage || a[i].index", "if (a[i].index"),
    "same-changes-no-index": ("a[i].index != b[i].index || BindingDiffers", "BindingDiffers"),
    "same-changes-no-info": (" || BindingDiffers(a[i].info, b[i].info)) {", ") {"),
    "same-bindings-no-last-stage": ("    for (std::size_t stage = 0; stage < a.size(); ++stage) {",
                                    "    for (std::size_t stage = 0; stage + 1 < a.size(); ++stage) {"),
    "take-resets-total": ("t.verify_mismatches_total = c.verify_mismatches_total.load(std::memory_order_relaxed);",
                          "t.verify_mismatches_total = take(c.verify_mismatches_total);"),
    "take-no-fallbacks": ("        t.fallbacks[i] = take(c.fallbacks[i]);", "        t.fallbacks[i] = 0;"),
    "mismatch-window-uncounted": ("    c.verify_mismatches.fetch_add(1, std::memory_order_relaxed);\n    return",
                                  "    return"),
    "mismatch-log-all": ("std::memory_order_relaxed) < kLoggedDifferences;", "std::memory_order_relaxed) < 1000;"),
    "line-fallback-first": ("<< kFallbackNames[i] << ' ' << per_s(t.fallbacks[i])",
                            "<< kFallbackNames[i] << ' ' << per_s(t.fallbacks[0])"),
    "line-bytes-per-draw": ("per(t.view_bytes, t.updates)", "per(t.view_bytes, t.draws)"),
    "line-skipped-per-update": ("per(t.capture_stages_skipped, t.draws)", "per(t.capture_stages_skipped, t.updates)"),
    # docs/draw-path-plan.md 32.207: the verify-self control and the capture's share of the differences.
    "self-name-walk": ("mode == Mode::VerifySelf ? \"verify-self\" : \"walk\"", "mode == Mode::VerifySelf ? \"walk\" : \"walk\""),
    "notes-in-self": ("    return mode == Mode::Lean || mode == Mode::Verify;", "    return mode != Mode::Walk;"),
    "notes-not-in-verify": ("    return mode == Mode::Lean || mode == Mode::Verify;", "    return mode == Mode::Lean;"),
    "take-no-capture": ("    t.verify_capture_mismatches = take(c.verify_capture_mismatches);",
                        "    t.verify_capture_mismatches = 0;"),
    "line-capture-as-all": ("<< per_s(t.verify_capture_mismatches) << \"/s), \"", "<< per_s(t.verify_mismatches) << \"/s), \""),
}

RENDER_VIEW = {
    "sameas-no-sealed": ("if (sealed != other.sealed || words != other.words ||", "if (words != other.words ||"),
    "sameas-no-words": ("if (sealed != other.sealed || words != other.words ||", "if (sealed != other.sealed ||"),
    "sameas-no-block-count": ("words != other.words || blocks_used != other.blocks_used ||", "words != other.words ||"),
    "sameas-no-record-count": ("            records_used != other.records_used) {", "            false) {"),
    "sameas-no-block-base": ("if (a.key != b.key || a.base != b.base || a.past_bound_bytes", "if (a.key != b.key || a.past_bound_bytes"),
    "sameas-no-past-bound": ("a.past_bound_bytes != b.past_bound_bytes || a.size != b.size)", "a.size != b.size)"),
    "sameas-no-block-bytes": ("if (!std::equal(bytes.begin(), bytes.end(), other_bytes.begin(), other_bytes.end())) {",
                              "if (false) {"),
    "sameas-no-records": ("records[n].key != other.records[n].key || !records[n].SameResult(other.records[n])",
                          "records[n].key != other.records[n].key"),
}


if __name__ == "__main__":
    args = sys.argv[1:]
    handoff = [a for a in args if a in HANDOFF]
    render_view = [a for a in args if a in RENDER_VIEW]
    unknown = [a for a in args if a not in HANDOFF and a not in RENDER_VIEW]
    if unknown:
        print(f"unknown mutation: {unknown}", file=sys.stderr)
        sys.exit(2)
    status = 0
    if not args or handoff:
        status = header_mutants.main(ROOT, ROOT / "src/video_core/draw_handoff.h", "video_core/draw_handoff.h", TEST,
                                     "[draw-handoff]", HANDOFF, OUT / "draw_handoff", "draw-handoff mutants", handoff)
    if status == 0 and (not args or render_view):
        status = header_mutants.main(ROOT, ROOT / "src/video_core/render_view.h", "video_core/render_view.h", TEST,
                                     "[draw-handoff]", RENDER_VIEW, OUT / "render_view", "draw-handoff SameAs mutants",
                                     render_view)
    sys.exit(status)
