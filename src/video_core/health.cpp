// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/logging.h"
#include "video_core/health.h"

namespace VideoCommon {

// R5 (docs/architecture-plan.md 12.6.6): once per session, without a budget; the text is FormatHealth's, tested pure.
void ReportHealth() {
    if (!CloseHealthSession()) {
        return;
    }
    for (const std::string& line : FormatHealth(TakeHealthSnapshot())) {
        LOG_INFO(HW_GPU, "{}", line);
    }
}

} // namespace VideoCommon
