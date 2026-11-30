// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

// The `status` leaf's vocabulary and the rules behind its indicators (desenho-tecnico-ui-temas.md
// 8.4 items 3, 5 and 6). The values themselves are read by the window from the status bar's sources;
// what is decided from them lives here, pure, so the tests feed it by hand. No Qt.
namespace DesktopTheme {

enum class StatusField {
    GameTitle, ActiveTime, BuildName, Backend, DockedMode, Scale, Resolution, Fps, FrameTime, Speed,
    Vram, VramFree, Ram, RamFree, Cpu, Clock, Controller, Battery, ShaderState,
};
inline constexpr std::array<std::pair<StatusField, std::string_view>, 19> StatusFieldNames{{
    {StatusField::GameTitle, "gameTitle"},
    {StatusField::ActiveTime, "activeTime"},
    {StatusField::BuildName, "buildName"},
    {StatusField::Backend, "backend"},
    {StatusField::DockedMode, "dockedMode"},
    {StatusField::Scale, "scale"},
    {StatusField::Resolution, "resolution"},
    {StatusField::Fps, "fps"},
    {StatusField::FrameTime, "frameTime"},
    {StatusField::Speed, "speed"},
    {StatusField::Vram, "vram"},
    {StatusField::VramFree, "vramFree"},
    {StatusField::Ram, "ram"},
    {StatusField::RamFree, "ramFree"},
    {StatusField::Cpu, "cpu"},
    {StatusField::Clock, "clock"},
    {StatusField::Controller, "controller"},
    {StatusField::Battery, "battery"},
    {StatusField::ShaderState, "shaderState"},
}};
inline constexpr std::size_t StatusFieldCount = StatusFieldNames.size();

[[nodiscard]] std::string_view StatusFieldName(StatusField field);
[[nodiscard]] std::optional<StatusField> StatusFieldFromName(std::string_view name);

// The shader indicator, in priority order: the Vulkan worker waited for a pipeline in the last
// window (stall), pipelines are being built now (compiling), the disk cache is loading or loaded a
// moment ago (cache), nothing (idle).
enum class ShaderState { Stall, Compiling, Cache, Idle };
inline constexpr std::array<std::pair<ShaderState, std::string_view>, 4> ShaderStateNames{{
    {ShaderState::Stall, "stall"},
    {ShaderState::Compiling, "compiling"},
    {ShaderState::Cache, "cache"},
    {ShaderState::Idle, "idle"},
}};
[[nodiscard]] std::string_view ShaderStateName(ShaderState state);
[[nodiscard]] std::optional<ShaderState> ShaderStateFromName(std::string_view name);

// `stalls`: waits counted since the previous sample; `building`: ShaderNotify::ShadersBuilding().
[[nodiscard]] ShaderState ClassifyShaderState(std::uint64_t stalls, int building, bool cache_window);

// How long `cache` stays lit after the disk cache load ended.
inline constexpr std::uint64_t CacheHoldNs = 5'000'000'000ULL;
// True while the disk cache loads and for `hold_ns` after it ended (`finished_ns`, a steady clock).
[[nodiscard]] bool InCacheWindow(bool loading, std::optional<std::uint64_t> finished_ns,
                                 std::uint64_t now_ns, std::uint64_t hold_ns = CacheHoldNs);

// The package's text for a state, with "{n}" replaced by `count` (the pipelines building or loaded).
[[nodiscard]] std::string ExpandCount(std::string_view text, std::uint64_t count);

// A controller's battery as the indicator shows it. The input layer reports levels, not a number
// (Common::Input::BatteryLevel, mirrored here so this stays free of the input headers).
enum class BatteryLevel { None, Empty, Critical, Low, Medium, Full, Charging };
struct BatteryIndicator {
    enum class Kind { Unknown, Keyboard, Bars };
    Kind kind{Kind::Unknown};
    int bars{0}; // 0 to BatteryBars
    bool charging{false};
    bool operator==(const BatteryIndicator&) const = default;
};
inline constexpr int BatteryBars = 4;
// `keyboard`: player 1 is mapped to the keyboard (no controller to report).
[[nodiscard]] BatteryIndicator MakeBatteryIndicator(bool keyboard, BatteryLevel level);

} // namespace DesktopTheme
