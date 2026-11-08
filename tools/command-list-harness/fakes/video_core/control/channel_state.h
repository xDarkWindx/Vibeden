// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <memory>
#include "video_core/memory_manager.h"
namespace Tegra::Control {
struct ChannelState : std::enable_shared_from_this<ChannelState> {
    struct Failure { bool native_execution_failed{}; };
    struct Context { Failure engine, compute_engine; };
    bool native_abi{true};
    int bind_id{1};
    std::shared_ptr<Context> native_macro_context;
    std::shared_ptr<MemoryManager> memory_manager_owner = std::make_shared<MemoryManager>();
};
}
