// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The two things the hwacod harness does not build from src/common: the logger drops the message, and both assert
// paths abort, so an ASSERT the code under test reaches fails the run instead of passing silently.
#include <cstdlib>
#include "common/logging.h"

void AssertFailSoftImpl() {
    std::abort();
}

void AssertFatalImpl() {
    std::abort();
}

namespace Common::Log {
void FmtLogMessageImpl(Class, Level, const char*, unsigned int, const char*, fmt::string_view, const fmt::format_args&) {}
} // namespace Common::Log
