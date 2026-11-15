// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The logger of the IR suite: it drops the message. The real one (src/common/logging) is not built here, and without
// this a pass that logs on a path under test (GlobalMemoryToStorageBufferPass when a pointer is not found, inventory
// 7.9.26) calls an unresolved symbol and the case dies with SIGSEGV. Nothing else is stubbed: a case that reaches the
// SPIR-V backend (unless ir_suite.sh links it) or the video_core environments still crashes visibly.
// The one other definition is the statistics switch, off: compact_texture_table.h (the [buffer-texture-record] cases of the
// null record, native-shader-gaps.md S13.33 D6) reads it in Build, and back_thread_stats.cpp is not built here. With it off
// nothing else of the statistics is touched.
#include "common/logging.h"
#include "video_core/back_thread_stats.h"

namespace VideoCommon::BackStats {
const int mode = 0;
std::uint64_t probe_lines = 0;
} // namespace VideoCommon::BackStats

namespace Common::Log {
void FmtLogMessageImpl(Class, Level, const char*, unsigned int, const char*, fmt::string_view, const fmt::format_args&) {}
} // namespace Common::Log
