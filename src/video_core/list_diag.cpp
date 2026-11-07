// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <string>

#include "common/logging.h"
#include "video_core/list_diag.h"

namespace VideoCommon::ListDiag {

namespace {
void WriteSinkLine(Level level, const std::string& line) {
    switch (level) {
    case Level::Info:
        LOG_INFO(HW_GPU, "{}", line);
        break;
    case Level::Warning:
        LOG_WARNING(HW_GPU, "{}", line);
        break;
    case Level::Error:
        LOG_ERROR(HW_GPU, "{}", line);
        break;
    }
}
} // namespace

void InstallLogSink() {
    g_sink.store(&WriteSinkLine, std::memory_order_release);
}

} // namespace VideoCommon::ListDiag
