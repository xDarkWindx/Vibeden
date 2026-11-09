// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "video_core/host1x/host1x.h"
namespace Tegra {
class GPU {
public:
    Host1x::Host1x& Host1x() { return host1x; }
private:
    Host1x::Host1x host1x;
};
} // namespace Tegra
