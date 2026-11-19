# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for Lote A (docs/architecture-plan.md 14, A3 and A4): the pure decisions of
src/video_core/vulkan_common/oom_fallback.h (staging release cooldown, sampler fallback choice).

Mutates a COPY of the header (the copy precedes src/ on the include path; the source is never touched), builds
src/tests/video_core/oom_fallback.cpp against it and runs every [oom-fallback] case alone through the shared Catch2
executor via tools/common/header_mutants.py. Only a normal CHECK/REQUIRE failure kills a mutant."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("OOM_FALLBACK_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "oom-fallback-mutants"))
HEADER = ROOT / "src/video_core/vulkan_common/oom_fallback.h"
TEST = ROOT / "src/tests/video_core/oom_fallback.cpp"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    "pressure-host-dropped": ("return result == ErrorOutOfHostMemory || result == ErrorOutOfDeviceMemory;",
                              "return result == ErrorOutOfDeviceMemory;"),
    "pressure-device-dropped": ("return result == ErrorOutOfHostMemory || result == ErrorOutOfDeviceMemory;",
                                "return result == ErrorOutOfHostMemory;"),
    "pressure-includes-objects": ("return result == ErrorOutOfHostMemory || result == ErrorOutOfDeviceMemory;",
                                  "return result == ErrorOutOfHostMemory || result == ErrorOutOfDeviceMemory || result == ErrorTooManyObjects;"),
    "borrowable-objects-dropped": ("return result == ErrorTooManyObjects || IsMemoryPressure(result);",
                                   "return IsMemoryPressure(result);"),
    "borrowable-pressure-dropped": ("return result == ErrorTooManyObjects || IsMemoryPressure(result);",
                                    "return result == ErrorTooManyObjects;"),
    "borrowable-any-failure": ("return result == ErrorTooManyObjects || IsMemoryPressure(result);",
                               "return result != 0;"),
    "cooldown-never-fires-first": ("if (seen != 0 && (now_ms < seen - 1 || now_ms - (seen - 1) < IntervalMs)) {",
                                   "if (seen == 0 || (now_ms < seen - 1 || now_ms - (seen - 1) < IntervalMs)) {"),
    "cooldown-interval-strict": ("now_ms - (seen - 1) < IntervalMs)) {", "now_ms - (seen - 1) <= IntervalMs)) {"),
    "cooldown-interval-short": ("now_ms - (seen - 1) < IntervalMs)) {", "now_ms - (seen - 1) < IntervalMs / 2)) {"),
    "cooldown-clock-back-fires": ("(now_ms < seen - 1 || now_ms - (seen - 1) < IntervalMs)", "(now_ms - (seen - 1) < IntervalMs)"),
    "cooldown-measured-from-refusal": ("if (state.compare_exchange_weak(seen, now_ms + 1, std::memory_order_relaxed)) {",
                                       "state.store(now_ms + 1, std::memory_order_relaxed);\n            if (state.compare_exchange_weak(seen, now_ms + 1, std::memory_order_relaxed)) {"),
    "cooldown-zero-is-never": ("if (state.compare_exchange_weak(seen, now_ms + 1,", "if (state.compare_exchange_weak(seen, now_ms,"),
    "fallback-ignores-result": ("    if (!IsSamplerBorrowable(result)) {\n        return Handle{};\n    }\n", "    (void)result;\n"),
    "fallback-ignores-has-existing": ("if (has_existing && existing != Handle{}) {", "(void)has_existing;\n    if (existing != Handle{}) {"),
    "fallback-null-existing-served": ("if (has_existing && existing != Handle{}) {", "if (has_existing) {"),
    "fallback-spare-first": ("    if (has_existing && existing != Handle{}) {\n        return existing;\n    }\n    return spare;",
                             "    (void)has_existing;\n    if (spare != Handle{}) {\n        return spare;\n    }\n    return existing;"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/vulkan_common/oom_fallback.h", TEST, "[oom-fallback]",
                                 MUTATIONS, OUT, "oom-fallback mutants", sys.argv[1:]))
