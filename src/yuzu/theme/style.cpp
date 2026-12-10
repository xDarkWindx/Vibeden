// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/style.h"

#include <algorithm>
#include <cmath>

namespace DesktopTheme {
namespace {

int HexValue(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

std::uint8_t Channel(double value) {
    return static_cast<std::uint8_t>(std::clamp(std::lround(value), 0L, 255L));
}

double Linear(std::uint8_t channel) {
    const double c = channel / 255.0;
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

Rgba Role(const Style& style, const char* name, Rgba fallback) {
    const auto it = style.colors.find(name);
    if (it != style.colors.end()) {
        if (const auto parsed = ParseHex(it->second)) {
            return *parsed;
        }
    }
    return fallback;
}

} // namespace

std::optional<Rgba> ParseHex(std::string_view text) {
    if ((text.size() != 7 && text.size() != 9) || text.front() != '#') {
        return std::nullopt;
    }
    int digits[8]{};
    for (std::size_t i = 1; i < text.size(); ++i) {
        digits[i - 1] = HexValue(text[i]);
        if (digits[i - 1] < 0) {
            return std::nullopt;
        }
    }
    Rgba color;
    color.r = static_cast<std::uint8_t>(digits[0] * 16 + digits[1]);
    color.g = static_cast<std::uint8_t>(digits[2] * 16 + digits[3]);
    color.b = static_cast<std::uint8_t>(digits[4] * 16 + digits[5]);
    if (text.size() == 9) {
        color.a = static_cast<std::uint8_t>(digits[6] * 16 + digits[7]);
    }
    return color;
}

Rgba Mix(Rgba base, Rgba over, double t) {
    return {Channel(base.r + (over.r - base.r) * t), Channel(base.g + (over.g - base.g) * t),
            Channel(base.b + (over.b - base.b) * t), base.a};
}

double RelativeLuminance(Rgba color) {
    return 0.2126 * Linear(color.r) + 0.7152 * Linear(color.g) + 0.0722 * Linear(color.b);
}

double ContrastRatio(Rgba a, Rgba b) {
    const double la = RelativeLuminance(a);
    const double lb = RelativeLuminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

Rgba OnColor(Rgba background, Rgba first, Rgba second) {
    return ContrastRatio(background, first) >= ContrastRatio(background, second) ? first : second;
}

bool DeclaresLook(const Style& style) {
    return !style.colors.empty() || style.radius || style.density || !style.font.empty() ||
           style.widget_style || style.font_antialias || style.background || style.frame ||
           !style.status_chips.empty() || style.accent_gradient || !style.sheet.empty();
}

double GradientContrast(Rgba start, Rgba end, Rgba text) {
    // 32 steps: far finer than the luminance curve bends between two 8-bit stops.
    constexpr int Steps = 32;
    double lowest = ContrastRatio(start, text);
    for (int k = 1; k <= Steps; ++k) {
        lowest = std::min(lowest, ContrastRatio(Mix(start, end, static_cast<double>(k) / Steps), text));
    }
    return lowest;
}

Rgba BestOnGradient(Rgba start, Rgba end, std::span<const Rgba> candidates) {
    Rgba best = candidates.front();
    double best_contrast = GradientContrast(start, end, best);
    for (const auto& text : candidates.subspan(1)) {
        if (const double contrast = GradientContrast(start, end, text); contrast > best_contrast) {
            best = text;
            best_contrast = contrast;
        }
    }
    return best;
}

PrimaryColors PrimaryButtonColors(const ResolvedStyle& style) {
    // Candidates: the layer's own text and surface, then pure white and black.
    const std::array<Rgba, 4> candidates{style.text, style.surface, Rgba{255, 255, 255, 255},
                                         Rgba{0, 0, 0, 255}};
    if (style.accent_gradient) {
        const auto& [start, end] = *style.accent_gradient;
        for (const auto& text : candidates) {
            if (GradientContrast(start, end, text) >= MinimumContrast) {
                return {true, start, end, text};
            }
        }
    }
    // A solid surface: the accent under whichever candidate reads best on it.
    Rgba best = candidates[0];
    for (const auto& text : candidates) {
        if (ContrastRatio(style.accent, text) > ContrastRatio(style.accent, best)) {
            best = text;
        }
    }
    return {false, style.accent, style.accent, best};
}

ResolvedStyle ResolveStyle(const Style& style, const StyleBase& base) {
    ResolvedStyle out;
    out.surface = Role(style, "surface", base.surface);
    out.text = Role(style, "text", base.text);
    out.accent = Role(style, "accent", base.accent);
    out.focus = Role(style, "focus", base.focus);
    out.surface_alt = Role(style, "surfaceAlt", Mix(out.surface, out.text, 0.08));
    out.border = Role(style, "border", Mix(out.surface, out.text, 0.24));
    out.text_muted = Role(style, "textMuted", Mix(out.surface, out.text, 0.70));
    out.scrim = Role(style, "scrim", Rgba{0, 0, 0, 140}); // 55% of 255
    out.radius = style.radius.value_or(6);
    out.density = style.density.value_or(Density::Normal);
    // A style that sets the surface or text colors gets Fusion unless it names a widget style: the
    // Windows native styles paint panes, tab pages and group boxes themselves and ignore the
    // palette's Window role, so a light surface on a dark system left light text on dark panes.
    const bool declares_colors = style.colors.contains("surface") || style.colors.contains("text");
    out.widget_style = style.widget_style.value_or(declares_colors ? WidgetStyle::Fusion
                                                                   : WidgetStyle::Native);
    out.font_antialias = style.font_antialias.value_or(true);
    out.background = style.background;
    out.frame = style.frame;
    for (const auto& [id, chip] : style.status_chips) {
        out.status_chips[id] = {chip.border ? ParseHex(*chip.border) : std::nullopt,
                                chip.text ? ParseHex(*chip.text) : std::nullopt};
    }
    out.font = style.font;
    if (style.accent_gradient) {
        const auto start = ParseHex((*style.accent_gradient)[0]);
        const auto end = ParseHex((*style.accent_gradient)[1]);
        if (start && end) {
            out.accent_gradient = std::array<Rgba, 2>{*start, *end};
        }
    }
    out.dark = RelativeLuminance(out.surface) < DarkLuminance;
    return out;
}

} // namespace DesktopTheme
