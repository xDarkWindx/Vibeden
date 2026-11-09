// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
namespace VideoCore {
class RasterizerInterface {
public:
    virtual ~RasterizerInterface() = default;
    virtual void FlushCommands() {}
    virtual void InvalidateGPUCache() {}
};
} // namespace VideoCore
