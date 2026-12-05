// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

// The parts of vk.h that need no Vulkan instance: the device record and the VSync choice. Kept apart
// from vk.cpp so a test builds them without the renderer.

#include <QCoreApplication>

#include "qt_common/util/vk.h"

namespace VkDeviceInfo {
Record::Record(std::string_view name_, const std::vector<VkPresentModeKHR>& vsync_modes_,
               bool has_broken_compute_)
    : name{name_}, vsync_support{vsync_modes_}, has_broken_compute{has_broken_compute_} {}

Record::~Record() = default;

QString TranslateVSyncMode(VkPresentModeKHR mode, Settings::RendererBackend backend) {
    // The dialog's context and source texts, so the existing translations keep applying.
    const bool opengl = backend == Settings::RendererBackend::OpenGL_GLSL ||
                        backend == Settings::RendererBackend::OpenGL_GLASM ||
                        backend == Settings::RendererBackend::OpenGL_SPIRV;
    switch (mode) {
    case VK_PRESENT_MODE_IMMEDIATE_KHR:
        return opengl ? QCoreApplication::translate("ConfigureGraphics", "Off")
                      : QStringLiteral("Immediate (%1)")
                            .arg(QCoreApplication::translate("ConfigureGraphics", "VSync Off"));
    case VK_PRESENT_MODE_MAILBOX_KHR:
        return QStringLiteral("Mailbox (%1)")
            .arg(QCoreApplication::translate("ConfigureGraphics", "Recommended"));
    case VK_PRESENT_MODE_FIFO_KHR:
        return opengl ? QCoreApplication::translate("ConfigureGraphics", "On")
                      : QStringLiteral("FIFO (%1)")
                            .arg(QCoreApplication::translate("ConfigureGraphics", "VSync On"));
    case VK_PRESENT_MODE_FIFO_RELAXED_KHR:
        return QStringLiteral("FIFO Relaxed");
    default:
        return {};
    }
}

VSyncOffer OfferVSyncModes(Settings::RendererBackend backend, std::optional<std::size_t> device,
                           const std::vector<Record>& records) {
    VSyncOffer offer;
    if (backend == Settings::RendererBackend::Null) {
        offer.reason = QCoreApplication::translate("VkDeviceInfo", "Not available with the Null renderer");
        return offer;
    }
    const std::vector<VkPresentModeKHR>* present_modes = &default_present_modes;
    if (backend == Settings::RendererBackend::Vulkan && device) {
        if (*device >= records.size()) {
            // A device index the enumeration did not return (another machine's config, a removed
            // GPU): nothing is offered rather than another device's list.
            offer.reason = QCoreApplication::translate(
                               "VkDeviceInfo", "The selected Vulkan device (%1) was not found; %2 found")
                               .arg(*device)
                               .arg(records.size());
            return offer;
        }
        present_modes = &records[*device].vsync_support;
    }
    for (const auto mode : *present_modes) {
        auto name = TranslateVSyncMode(mode, backend);
        if (!name.isEmpty()) {
            offer.modes.emplace_back(mode, std::move(name));
        }
    }
    return offer;
}

} // namespace VkDeviceInfo
