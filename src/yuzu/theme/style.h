// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "yuzu/theme/manifest.h"

namespace DesktopTheme {

struct Rgba {
    std::uint8_t r{};
    std::uint8_t g{};
    std::uint8_t b{};
    std::uint8_t a{255};
    bool operator==(const Rgba&) const = default;
};

// "#RRGGBB" or "#RRGGBBAA".
[[nodiscard]] std::optional<Rgba> ParseHex(std::string_view text);

// `base` + (`over` - `base`) * t per channel; alpha stays `base`'s.
[[nodiscard]] Rgba Mix(Rgba base, Rgba over, double t);

// Relative luminance of the sRGB color, 0 (black) to 1 (white); alpha is ignored.
[[nodiscard]] double RelativeLuminance(Rgba color);
// A surface below this relative luminance is dark (section 10, "Estilo").
inline constexpr double DarkLuminance = 0.179;

// WCAG contrast ratio of two colors, 1 to 21.
[[nodiscard]] double ContrastRatio(Rgba a, Rgba b);

// Whichever of `first` and `second` reads better on `background`.
[[nodiscard]] Rgba OnColor(Rgba background, Rgba first, Rgba second);

// Colors a package may omit fall back to these (the application's own palette).
struct StyleBase {
    Rgba surface;
    Rgba text;
    Rgba accent;
    Rgba focus;
};

struct ResolvedStyle {
    Rgba surface, text, accent, focus, surface_alt, border, text_muted, scrim;
    int radius = 6;
    Density density = Density::Normal;
    WidgetStyle widget_style = WidgetStyle::Native;
    bool font_antialias = true;
    std::optional<Background> background;
    std::optional<Frame> frame;
    // Status indicator ID -> its colors, already parsed.
    std::map<std::string, std::pair<std::optional<Rgba>, std::optional<Rgba>>, std::less<>> status_chips;
    std::string font;
    std::optional<std::array<Rgba, 2>> accent_gradient;
    bool dark = false;
};

// The fill and text of a primary (`emphasis: primary`) button. Over `accentGradient` the text must
// reach WCAG AA (4.5:1) against both ends; when no single text color does, the fill falls back to the
// solid accent with its best text color (4b-D2).
struct PrimaryColors {
    bool gradient = false;
    Rgba start, end; // equal when solid
    Rgba text;
};
inline constexpr double MinimumContrast = 4.5;
[[nodiscard]] PrimaryColors PrimaryButtonColors(const ResolvedStyle& style);
// The lowest contrast of `text` over a two-stop gradient, sampled along it: Qt interpolates in
// sRGB, so the worst point can be inside the gradient, not at an end (4b-D3).
[[nodiscard]] double GradientContrast(Rgba start, Rgba end, Rgba text);
// The candidate with the best lowest contrast over the gradient (the first on a tie).
[[nodiscard]] Rgba BestOnGradient(Rgba start, Rgba end, std::span<const Rgba> candidates);

// True when the style declares anything that changes the look; a layer without it keeps the
// application's own styling (Classic keeps its QSS files).
[[nodiscard]] bool DeclaresLook(const Style& style);

// Resolves a style once: declared roles win, the rest derive from surface and text (surfaceAlt, border
// and textMuted mix 8%, 24% and 70% of text into surface), radius 6, scrim black at 55%. Dark is the
// relative luminance of the effective surface below 0.179.
[[nodiscard]] ResolvedStyle ResolveStyle(const Style& style, const StyleBase& base);

} // namespace DesktopTheme
