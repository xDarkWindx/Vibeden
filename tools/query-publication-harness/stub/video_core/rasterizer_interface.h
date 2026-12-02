// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
namespace VideoCore {
class RasterizerInterface {
public:
    virtual ~RasterizerInterface() = default;
    // FN2 (fence_manager_deferred.cpp): a posted fence calls neither.
    virtual void FlushCommands() { ++flushes; }
    virtual void InvalidateGPUCache() { ++invalidations; }
    int flushes = 0;
    int invalidations = 0;
};
} // namespace VideoCore
