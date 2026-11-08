// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <string>

#include "common/logging.h"
#include "common/scm_rev.h"
#include "video_core/list_diag.h"

namespace VideoCommon::ListDiag {

namespace {
void WriteSinkLine(Level level, const std::string& line) {
    switch (level) {
    case Level::Info:
        if (line.find("cmd: historical reference") != std::string::npos)
            LOG_INFO(HW_GPU, "{} (commit {})", line, Common::g_scm_rev);
        else LOG_INFO(HW_GPU, "{}", line);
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
