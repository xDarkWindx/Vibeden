// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2014 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <memory>
#include <optional>

#include "core/policy_registry.h"

namespace Core {
class System;
}

namespace Core::Frontend {
class EmuWindow;
}

namespace Tegra {
class GPU;
}

namespace VideoCore {

class RendererBase;
void CreateGPU(std::optional<Tegra::GPU>& gpu, Core::Frontend::EmuWindow& emu_window, Core::System& system);

/// docs/draw-path-plan.md 32.216 (D6): native_read_back as it runs on the configured backend (the selection on Vulkan,
/// fence elsewhere: Core::Policy::NativeReadBackOnBackend). Read where the GPU and the front read the policy; the first
/// call outside Vulkan with a mode other than fence says it once.
[[nodiscard]] Core::Policy::NativeReadBack EffectiveNativeReadBack();

} // namespace VideoCore
