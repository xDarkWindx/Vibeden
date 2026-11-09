// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "video_core/host1x/syncpoint_manager.h"
namespace Tegra::Host1x {
class Host1x {
public:
    SyncpointManager& GetSyncpointManager() { return manager; }
private:
    SyncpointManager manager;
};
} // namespace Tegra::Host1x
