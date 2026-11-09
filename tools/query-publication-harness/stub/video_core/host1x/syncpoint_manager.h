// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "common/common_types.h"
namespace Tegra::Host1x {
class SyncpointManager {
public:
    void IncrementGuest(u32) {}
    void IncrementHost(u32) {}
};
} // namespace Tegra::Host1x
