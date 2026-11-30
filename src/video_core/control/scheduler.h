// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <memory>
#include <mutex>
#include <vector>
#include "common/container/unordered_map.h"

#include "video_core/dma_pusher.h"

namespace Tegra {

class GPU;

namespace Control {

struct ChannelState;

class Scheduler {
public:
    void Push(GPU& gpu, s32 channel, CommandList&& entries);

    /// Resumes the suspended native channels whose acquire is met. `idle`: the guest queue was empty on this turn of
    /// the front loop, nothing else to process (docs/speed-round.md V1.2: the acquire may then wait for the GPU).
    void ResumePending(GPU& gpu, bool idle);
    [[nodiscard]] bool HasPendingNativeChannels() const { return !pending_native_channels.empty(); }
    /// SL-1 (front_wake=event): the front's progress test, the suspended channels before and after a resume pass.
    [[nodiscard]] std::size_t PendingNativeCount() const { return pending_native_channels.size(); }

    void DeclareChannel(std::shared_ptr<ChannelState> new_channel);

private:
    void BindChannel(GPU& gpu, s32 bind_id);

    ::Common::unordered_map<s32, std::shared_ptr<ChannelState>> channels;
    std::mutex scheduling_guard;
    std::vector<std::shared_ptr<ChannelState>> pending_native_channels;
};

} // namespace Control

} // namespace Tegra
