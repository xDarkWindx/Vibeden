// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The logger of native-ir-diff, for both trees: warnings and above go to stderr (run.sh keeps them per tree), the rest
// is dropped. The real logger (common/logging) is not built here. Our tree also needs the statistics switch, off
// (compact_texture_table.h reads it; back_thread_stats.cpp is not built), as tools/native-shader-harness/log_stub.cpp.
#include <cstdio>

#include "common/logging.h"
#ifndef REF
#include "video_core/back_thread_stats.h"

namespace VideoCommon::BackStats {
const int mode = 0;
std::uint64_t probe_lines = 0;
} // namespace VideoCommon::BackStats
#endif

namespace Common::Log {
void FmtLogMessageImpl(Class, Level level, const char* file, unsigned int line, const char*, fmt::string_view format,
                       const fmt::format_args& args) {
    if (static_cast<int>(level) < static_cast<int>(Level::Warning)) return;
    std::fprintf(stderr, "LOG %s:%u %s\n", file, line, fmt::vformat(format, args).c_str());
}
} // namespace Common::Log
