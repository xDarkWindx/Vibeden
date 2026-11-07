// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <mutex>
#include <string>

#include "common/common_types.h"
#include "video_core/frame_stats.h"

// Glue of the completion-cadence statistics (docs/handoff-coder.md, section 8): the real clock, the
// log, the real file system. The logic is in frame_stats.h. Only EDEN_BACK_THREAD_STATS turns it
// on: the callers guard every call with BackStats::Enabled().
namespace VideoCommon::FrameStats {

/// Wall-clock microseconds (steady_clock).
struct SteadyClock {
    [[nodiscard]] u64 operator()() const;
};

/// The session of one Tegra::GPU instance. It is a member of GPU::Impl, so a call from the
/// renderer of that GPU can only reach this object (docs/handoff-coder.md 8.4, C3).
class Recorder {
public:
    Recorder();
    ~Recorder();
    Recorder(const Recorder&) = delete;
    Recorder& operator=(const Recorder&) = delete;

    /// GPU::Start: builds the session and logs the effective configuration.
    void Begin();

    /// GPU::NotifyShutdown, after the GPU thread was joined: logs the partial window, writes the
    /// CSV and logs the summary line. `title_known` false: the file name says "semtitulo".
    void End(u64 title_id, const std::string& title, bool title_known);

    /// The end of Composite: one real host frame completed.
    void OnPresent();

    /// An early exit of Composite (no frame completed).
    void OnSkipped(SkipReason reason);

private:
    Hub<SteadyClock, std::mutex> hub_;
    u32 number_{};
};

} // namespace VideoCommon::FrameStats
