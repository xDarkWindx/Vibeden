// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <vector>
#include "common/common_types.h"
namespace Tegra::Host1x {
class SyncpointManager {
public:
    // FN2 (fence_manager_deferred.cpp): the increments in their order, guest and host apart.
    void IncrementGuest(u32 id) { guest.push_back(id); }
    void IncrementHost(u32 id) { host.push_back(id); }
    std::vector<u32> guest;
    std::vector<u32> host;
};
} // namespace Tegra::Host1x
