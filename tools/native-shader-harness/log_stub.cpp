// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The logger of the IR suite: it drops the message. The real one (src/common/logging) is not built here, and without
// this a pass that logs on a path under test (GlobalMemoryToStorageBufferPass when a pointer is not found, inventory
// 7.9.26) calls an unresolved symbol and the case dies with SIGSEGV. Nothing else is stubbed: a case that reaches the
// SPIR-V backend, Settings or the video_core environments still crashes visibly.
#include "common/logging.h"

namespace Common::Log {
void FmtLogMessageImpl(Class, Level, const char*, unsigned int, const char*, fmt::string_view, const fmt::format_args&) {}
} // namespace Common::Log
