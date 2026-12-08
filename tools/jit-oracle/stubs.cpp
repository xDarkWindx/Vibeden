// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// What the dynarmic sources need from src/common when built alone for jit_oracle.py: asserts and the log sink.
#include <cstdio>
#include <cstdlib>
#include <fmt/format.h>
#include "common/logging.h"
#include "common/assert.h"
int g_soft_asserts = 0;
void AssertFailSoftImpl() { ++g_soft_asserts; std::fprintf(stderr, "SOFT ASSERT\n"); }
void AssertFatalImpl() { std::fprintf(stderr, "FATAL ASSERT\n"); std::abort(); }
namespace Common::Log {
void FmtLogMessageImpl(Class, Level level, const char* filename, unsigned int line_num, const char* function, fmt::string_view format, const fmt::format_args& args) {
    if (u8(level) < u8(Level::Info)) return;
    std::fprintf(stderr, "[%s:%u %s] %s\n", filename, line_num, function, fmt::vformat(format, args).c_str());
}
}
