// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/speed-round.md V3.1 item 4: the decision and the log line of video_core/renderer_vulkan/pipeline_cache_owner.h
// (policy vk_pipeline_cache). Run by tools/policy-harness (the [policy-pure] cases) and by the emulator's test target.

#include <cstdint>
#include <catch2/catch_test_macros.hpp>
#include "video_core/renderer_vulkan/pipeline_cache_owner.h"

namespace PCO = Vulkan::PipelineCacheOwner;
using Mode = PCO::Mode;

namespace {
constexpr std::uint32_t AmdProprietary = 1;
constexpr std::uint32_t AmdOpenSource = 2;    // AMDVLK
constexpr std::uint32_t MesaRadv = 3;
constexpr std::uint32_t NvidiaProprietary = 4;
constexpr std::uint32_t IntelWindows = 5;
constexpr std::uint32_t MesaNvk = 24;
} // namespace

TEST_CASE("policy vk_pipeline_cache: auto leaves the cache to the NVIDIA and AMD proprietary drivers only",
          "[policy-pure]") {
    CHECK(PCO::DriverKeepsOwnCache(NvidiaProprietary));
    CHECK(PCO::DriverKeepsOwnCache(AmdProprietary));
    for (const std::uint32_t other : {AmdOpenSource, MesaRadv, IntelWindows, MesaNvk, std::uint32_t{0}}) {
        INFO(other);
        CHECK_FALSE(PCO::DriverKeepsOwnCache(other));
        // Auto on another driver is app: the setting decides, as before.
        CHECK(PCO::Decide(Mode::Auto, other, true).effective == Mode::App);
        CHECK(PCO::Decide(Mode::Auto, other, true).app_cache);
        CHECK_FALSE(PCO::Decide(Mode::Auto, other, false).app_cache);
    }
    for (const std::uint32_t own : {NvidiaProprietary, AmdProprietary}) {
        INFO(own);
        CHECK(PCO::Decide(Mode::Auto, own, true).effective == Mode::Driver);
        CHECK_FALSE(PCO::Decide(Mode::Auto, own, true).app_cache);
    }
}

TEST_CASE("policy vk_pipeline_cache: driver and app are the same on every driver", "[policy-pure]") {
    for (const std::uint32_t driver : {AmdProprietary, AmdOpenSource, MesaRadv, NvidiaProprietary, IntelWindows}) {
        INFO(driver);
        CHECK(PCO::Decide(Mode::Driver, driver, true).effective == Mode::Driver);
        CHECK_FALSE(PCO::Decide(Mode::Driver, driver, true).app_cache);
        CHECK(PCO::Decide(Mode::App, driver, true).effective == Mode::App);
        CHECK(PCO::Decide(Mode::App, driver, true).app_cache);
        // App keeps obeying the setting, as the code before the policy did.
        CHECK_FALSE(PCO::Decide(Mode::App, driver, false).app_cache);
    }
}

TEST_CASE("policy vk_pipeline_cache: the registry's projection maps to the same mode", "[policy-pure]") {
    // A stand-in with the registry's enumerators (the real one is mapped in vk_pipeline_cache.cpp; including the registry
    // here would make this file depend on Core::Policy::Session).
    enum class Registry : std::uint8_t { Auto, Driver, App };
    CHECK(PCO::FromPolicy(Registry::Auto) == Mode::Auto);
    CHECK(PCO::FromPolicy(Registry::Driver) == Mode::Driver);
    CHECK(PCO::FromPolicy(Registry::App) == Mode::App);
}

TEST_CASE("policy vk_pipeline_cache: the log line says the effective value and why", "[policy-pure]") {
    CHECK(PCO::LogLine(Mode::Auto, NvidiaProprietary, "NVIDIA", true) ==
          "[Policy] vk_pipeline_cache: effective driver (policy auto; driver NVIDIA, id 4, which keeps its own disk "
          "cache of built pipelines): no VkPipelineCache of the emulator; the driver keeps the built pipelines");
    CHECK(PCO::LogLine(Mode::Auto, MesaRadv, "radv", true) ==
          "[Policy] vk_pipeline_cache: effective app (policy auto; driver radv, id 3, not one of the NVIDIA and AMD "
          "proprietary drivers): the emulator's VkPipelineCache (vulkan_pipelines.bin) is created, loaded and saved");
    CHECK(PCO::LogLine(Mode::App, NvidiaProprietary, "NVIDIA", false) ==
          "[Policy] vk_pipeline_cache: effective app (policy app; driver NVIDIA, id 4): no VkPipelineCache, the "
          "setting use_vulkan_driver_pipeline_cache is off");
    CHECK(PCO::LogLine(Mode::Driver, MesaRadv, "radv", true) ==
          "[Policy] vk_pipeline_cache: effective driver (policy driver; driver radv, id 3): no VkPipelineCache of the "
          "emulator; the driver keeps the built pipelines");
}
