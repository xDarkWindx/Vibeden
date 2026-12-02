// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The logger of the MemoryTracker cases: it drops the message. word_manager.h reaches common/logging.h through
// volatile_pages.h (EDEN_VOLATILE_PAGES, off in these cases, but its report is compiled), and the real logger is not built
// here: without this the link fails on an unresolved symbol.
#include "common/logging.h"

namespace Common::Log {
void FmtLogMessageImpl(Class, Level, const char*, unsigned int, const char*, fmt::string_view, const fmt::format_args&) {}
} // namespace Common::Log
