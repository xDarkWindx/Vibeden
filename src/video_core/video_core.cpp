// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2014 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <atomic>
#include <memory>

#include "common/logging.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/device_memory.h"
#include "core/policy_registry.h"
#include "core/frontend/emu_window.h"
#include "core/frontend/graphics_context.h"
#include "video_core/host1x/gpu_device_memory_manager.h"
#include "video_core/host1x/host1x.h"
#include "video_core/renderer_base.h"
#include "video_core/renderer_null/renderer_null.h"
#ifdef HAS_OPENGL
#include "video_core/renderer_opengl/renderer_opengl.h"
#endif
#include "video_core/renderer_vulkan/renderer_vulkan.h"
#include "video_core/video_core.h"

namespace {

std::unique_ptr<VideoCore::RendererBase> CreateRenderer(Core::System& system, Core::Frontend::EmuWindow& emu_window, Tegra::GPU& gpu, std::unique_ptr<Core::Frontend::GraphicsContext> context) {
    [[maybe_unused]] auto& device_memory = system.Host1x().MemoryManager();
    switch (Settings::values.renderer_backend.GetValue()) {
#ifdef HAS_OPENGL
    case Settings::RendererBackend::OpenGL_GLSL:
    case Settings::RendererBackend::OpenGL_GLASM:
    case Settings::RendererBackend::OpenGL_SPIRV:
        return std::make_unique<OpenGL::RendererOpenGL>(emu_window, device_memory, gpu, std::move(context));
#endif
    case Settings::RendererBackend::Vulkan: {
        auto renderer = std::make_unique<Vulkan::RendererVulkan>(emu_window, device_memory, gpu, std::move(context));
        if (Core::Policy::Session().guest_memory_import_probe) {
            // docs/unified-memory-plan.md 4 (UM-0): once, with the device, allocator and scheduler built and before the
            // renderer is bound to the GPU, so before any guest frame.
            auto& backing = system.DeviceMemory().buffer;
            renderer->ProbeGuestMemoryImport(backing.BackingBasePointer(), backing.BackingSize());
        }
        return renderer;
    }
    case Settings::RendererBackend::Null:
        return std::make_unique<Null::RendererNull>(emu_window, gpu, std::move(context));
    default:
        return nullptr;
    }
}

} // Anonymous namespace

namespace VideoCore {

Core::Policy::NativeReadBack EffectiveNativeReadBack() {
    const Core::Policy::NativeReadBack selected = Core::Policy::Session().native_read_back;
    const bool vulkan = Settings::values.renderer_backend.GetValue() == Settings::RendererBackend::Vulkan;
    const Core::Policy::NativeReadBack effective = Core::Policy::NativeReadBackOnBackend(selected, vulkan);
    if (effective != selected) [[unlikely]] {
        // Said once per process, as the render_thread line of the OpenGL rasterizer.
        static std::atomic<bool> said{};
        if (!said.load(std::memory_order_relaxed) && !said.exchange(true, std::memory_order_relaxed)) {
            LOG_WARNING(HW_GPU,
                        "[ReadBack] native_read_back={}, but only the Vulkan backend lands what a read trap asks for: "
                        "runs as fence on this backend (no read traps; native_acquire_fences=idle runs as quiet)",
                        Core::Policy::NativeReadBackName(selected));
        }
    }
    return effective;
}

/// @brief Creates an emulated GPU instance using the given system context.
void CreateGPU(std::optional<Tegra::GPU>& gpu, Core::Frontend::EmuWindow& emu_window, Core::System& system) {
    Settings::UpdateRescalingInfo();

    const auto nvdec_value = Settings::values.nvdec_emulation.GetValue();
    const bool use_nvdec = nvdec_value != Settings::NvdecEmulation::Off;
    const bool use_async = Settings::values.use_asynchronous_gpu_emulation.GetValue();
    gpu.emplace(system, use_async, use_nvdec);
    auto context = emu_window.CreateSharedContext();
    auto scope = context->Acquire();
    try {
        auto renderer = CreateRenderer(system, emu_window, *gpu, std::move(context));
        gpu->BindRenderer(std::move(renderer));
    } catch (const std::runtime_error& exception) {
        scope.Cancel();
        LOG_ERROR(HW_GPU, "Failed to initialize GPU: {}", exception.what());
        gpu.reset();
    }
}

} // namespace VideoCore
