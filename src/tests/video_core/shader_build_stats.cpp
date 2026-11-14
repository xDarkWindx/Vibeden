// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// docs/speed-round.md V4.3 against the real video_core/shader_build_stats.h: the [Shaders] lines and the counters of
// the shader builds. Run by tools/frame-stats-harness (-O2, TSan, ASan+UBSan) and by the emulator's test target.
#include <cstdint>
#include <string>
#include <catch2/catch_test_macros.hpp>
#include "video_core/shader_build_stats.h"
using namespace VideoCommon::ShaderBuildStats;

TEST_CASE("Shader load line: every count in its place, seconds with a dot", "[shader-build-stats]") {
    const LoadTotals t{.records = 1458, .graphics_built = 1300, .compute_built = 150, .failed = 2, .stale = 3,
                       .device = 4, .duplicates = 5, .seconds = 12.345, .threads = 15, .stopped = false};
    CHECK(FormatLoad(t) == "[Shaders] load: 1458 records read; 1300 graphics and 150 compute pipelines built, 2 failed; "
                           "skipped 3 by an older translation, 4 by a device feature, 5 duplicate keys; 12.35 s on 15 "
                           "threads");
}

TEST_CASE("Shader load line: an empty cache is zero records, and a stop is said", "[shader-build-stats]") {
    CHECK(FormatLoad(LoadTotals{.seconds = 0.004, .threads = 1}) ==
          "[Shaders] load: 0 records read; 0 graphics and 0 compute pipelines built, 0 failed; skipped 0 by an older "
          "translation, 0 by a device feature, 0 duplicate keys; 0.00 s on 1 threads");
    const std::string stopped = FormatLoad(LoadTotals{.records = 9, .seconds = 1.0, .threads = 2, .stopped = true});
    CHECK(stopped.ends_with("; 1.00 s on 2 threads; stopped before the end"));
}
