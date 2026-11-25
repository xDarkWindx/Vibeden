// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "common/settings.h"
#include "core/policy_registry.h"
// The real one is defined in video_core.cpp (with its once-only log line); the fixture applies the same pure decision to
// the fake settings' backend (Vulkan), so the front's idle rule sees the session's native_read_back (draw-path-plan 32.216).
namespace VideoCore {
[[nodiscard]] inline Core::Policy::NativeReadBack EffectiveNativeReadBack() {
    return Core::Policy::NativeReadBackOnBackend(
        Core::Policy::Session().native_read_back,
        Settings::values.renderer_backend.GetValue() == Settings::RendererBackend::Vulkan);
}
} // namespace VideoCore
