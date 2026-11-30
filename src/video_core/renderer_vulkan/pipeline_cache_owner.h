// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// Who keeps the cache of built pipelines on Vulkan (docs/speed-round.md V3.1 item 4): our port of Frizti/Fritchii
// 70b39fe1 (cherry-pick of ea3dcd44), behind the L4 policy vk_pipeline_cache=auto|app (core/policy_registry.h).
//
// The NVIDIA and AMD proprietary drivers keep a disk cache of built pipelines of their own. The emulator's
// VkPipelineCache on top holds every pipeline the title ever built in host memory (the reference: a 245 MB file) and
// copies it whole at each save. "driver" (what "auto" resolves to on the drivers the reference names) does not create, load
// or save that blob; "app" does what the emulator did before (the setting use_vulkan_driver_pipeline_cache decides);
// "auto", the default, is "driver" on those drivers and "app" on the others. The policy no longer offers "driver" on
// every driver (retired, docs/critical-path-study.md 10.7.3). The registry does not know the device, so "auto" is resolved here, where the
// pipeline cache is created. The emulator's shader disk cache (programs and keys) is not affected.
//
// Pure (integers and strings, no Vulkan include) so that the tests run THE decision and THE log line the Vulkan side
// uses. The driver ids are Vulkan's; vk_pipeline_cache.cpp static_asserts them against VK_DRIVER_ID_*.

#include <cstdint>
#include <string>
#include <string_view>

namespace Vulkan::PipelineCacheOwner {

/// Auto and App are the modes of the policy (Core::Policy::VkPipelineCacheOwner); Driver is what Auto resolves to on the
/// drivers that keep their own cache. This header does not include the registry, so that a test of it does not pull in
/// Core::Policy::Session; vk_pipeline_cache.cpp maps one to the other with a switch (FromPolicy) the compiler checks for
/// every enumerator.
enum class Mode : std::uint8_t { Auto = 0, Driver = 1, App = 2 };

/// The registry's projection to this Mode (any enum with the enumerators Auto and App).
template <typename PolicyMode>
[[nodiscard]] constexpr Mode FromPolicy(PolicyMode mode) {
    switch (mode) {
    case PolicyMode::Auto:
        return Mode::Auto;
    case PolicyMode::App:
        return Mode::App;
    }
    return Mode::App;
}

/// VkDriverId values of the drivers that keep their own pipeline cache (the criterion of 70b39fe1).
inline constexpr std::uint32_t DriverIdAmdProprietary = 1;    // VK_DRIVER_ID_AMD_PROPRIETARY
inline constexpr std::uint32_t DriverIdNvidiaProprietary = 4; // VK_DRIVER_ID_NVIDIA_PROPRIETARY

[[nodiscard]] constexpr bool DriverKeepsOwnCache(std::uint32_t driver_id) {
    return driver_id == DriverIdNvidiaProprietary || driver_id == DriverIdAmdProprietary;
}

struct Decision {
    Mode effective;      ///< Driver or App, never Auto
    bool app_cache;      ///< the emulator creates, loads and saves its VkPipelineCache blob
};

/// `setting` is use_vulkan_driver_pipeline_cache, which app keeps obeying as before.
[[nodiscard]] constexpr Decision Decide(Mode mode, std::uint32_t driver_id, bool setting) {
    const Mode effective =
        mode == Mode::Auto ? (DriverKeepsOwnCache(driver_id) ? Mode::Driver : Mode::App) : mode;
    return {effective, effective == Mode::App && setting};
}

[[nodiscard]] constexpr std::string_view Name(Mode mode) {
    switch (mode) {
    case Mode::Auto:
        return "auto";
    case Mode::Driver:
        return "driver";
    case Mode::App:
        return "app";
    }
    return "unknown";
}

/// The one log line of the effective value and why (logged once, when the pipeline cache is created).
[[nodiscard]] inline std::string LogLine(Mode mode, std::uint32_t driver_id, std::string_view driver_name,
                                         bool setting) {
    const Decision decision = Decide(mode, driver_id, setting);
    std::string text = "[Policy] vk_pipeline_cache: effective ";
    text += Name(decision.effective);
    text += " (policy ";
    text += Name(mode);
    text += "; driver ";
    text += driver_name;
    text += ", id ";
    text += std::to_string(driver_id);
    if (mode == Mode::Auto) {
        text += DriverKeepsOwnCache(driver_id) ? ", which keeps its own disk cache of built pipelines"
                                               : ", not one of the NVIDIA and AMD proprietary drivers";
    }
    text += "): ";
    if (decision.app_cache) {
        text += "the emulator's VkPipelineCache (vulkan_pipelines.bin) is created, loaded and saved";
    } else if (decision.effective == Mode::App) {
        text += "no VkPipelineCache, the setting use_vulkan_driver_pipeline_cache is off";
    } else {
        text += "no VkPipelineCache of the emulator; the driver keeps the built pipelines";
    }
    return text;
}

} // namespace Vulkan::PipelineCacheOwner
