// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// The `status` leaf (desenho-tecnico-ui-temas.md 8.4 items 3, 5 and 6) fed a snapshot by hand: label
// and value, the dash without a value, the shader light per state with the package's text and color,
// the battery bars and the keyboard. The fields ThemeHost asks for are in theme.cpp.

#include <string>

#include <QApplication>
#include <QImage>
#include <QLabel>
#include <QVBoxLayout>
#include <QWidget>

#include <nlohmann/json.hpp>

#include "yuzu/theme/manifest.h"
#include "yuzu/theme/status_leaf.h"

void Check(bool passed, const char* expression, const char* file, int line);
#define CHECK(condition) Check((condition), #condition, __FILE__, __LINE__)

namespace {

using DesktopTheme::BatteryIndicator;
using DesktopTheme::ShaderState;
using DesktopTheme::StatusField;
using DesktopTheme::StatusLeaf;
using DesktopTheme::StatusSnapshot;
using Json = nlohmann::json;

DesktopTheme::Node StatusNode(const Json& node) {
    const Json doc{{"formatVersion", 1}, {"id", "st"}, {"name", "St"},
                   {"ui", {{"layout", {{"type", "row"}, {"children", Json::array({node, {{"type", "libraryHost"}}})}}}}}};
    auto parsed = DesktopTheme::ParseManifest(doc.dump());
    CHECK(std::holds_alternative<DesktopTheme::ParsedManifest>(parsed));
    return std::get<DesktopTheme::ParsedManifest>(parsed).manifest.ui->layout->base.children[0];
}

// The color painted at the light's center.
QColor LightPixel(StatusLeaf& leaf) {
    leaf.resize(160, 24);
    QImage image(leaf.size(), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    leaf.render(&image, QPoint(), QRegion(), QWidget::DrawChildren);
    const int line = leaf.fontMetrics().height();
    return image.pixelColor(static_cast<int>(line * 0.45), leaf.height() / 2);
}

void ExerciseLeafValues() {
    StatusLeaf fps(StatusNode({{"type", "status"}, {"field", "fps"}, {"label", "FPS"}}));
    CHECK(fps.Field() == StatusField::Fps && fps.Text() == QStringLiteral("FPS —"));
    StatusSnapshot snap;
    snap[StatusField::Fps] = QStringLiteral("60 FPS");
    fps.Update(snap);
    CHECK(fps.Text() == QStringLiteral("FPS 60 FPS"));
    fps.Update(StatusSnapshot{});
    CHECK(fps.Text() == QStringLiteral("FPS —"));
    StatusLeaf clock(StatusNode({{"type", "status"}, {"field", "clock"}}));
    snap[StatusField::Clock] = QStringLiteral("21:05");
    clock.Update(snap);
    CHECK(clock.Text() == QStringLiteral("21:05"));
}

void ExerciseShaderLight() {
    const Json node{{"type", "status"}, {"field", "shaderState"},
                    {"states", {{"stall", {{"text", "STALL"}, {"color", "#ff0000"}}},
                                {"cache", {{"text", "CACHE {n}"}, {"color", "#00ff00"}}}}}};
    StatusLeaf light(StatusNode(node));
    StatusSnapshot snap;
    // Idle by default: the default text and the off color.
    light.Update(snap);
    CHECK(light.State() == ShaderState::Idle && light.LightColor() == DesktopTheme::DefaultShaderStateColor(ShaderState::Idle));
    snap.shader = ShaderState::Stall;
    light.Update(snap);
    CHECK(light.Text() == QStringLiteral("STALL") && light.LightColor() == QColor(0xff, 0, 0));
    CHECK(LightPixel(light) == QColor(0xff, 0, 0));
    snap.shader = ShaderState::Cache;
    snap.shader_count = 812;
    light.Update(snap);
    CHECK(light.Text() == QStringLiteral("CACHE 812") && LightPixel(light) == QColor(0, 0xff, 0));
    // A state the package left out takes the built-in text and color.
    snap.shader = ShaderState::Compiling;
    snap.shader_count = 3;
    light.Update(snap);
    CHECK(light.Text() == QStringLiteral("Compiling 3") &&
          light.LightColor() == DesktopTheme::DefaultShaderStateColor(ShaderState::Compiling) &&
          LightPixel(light) == DesktopTheme::DefaultShaderStateColor(ShaderState::Compiling));
    // The other fields paint no light.
    StatusLeaf fps(StatusNode({{"type", "status"}, {"field", "fps"}}));
    CHECK(!fps.LightColor().isValid());
}

void ExerciseBattery() {
    StatusLeaf battery(StatusNode({{"type", "status"}, {"field", "battery"}, {"label", "BAT"}}));
    StatusSnapshot snap;
    battery.Update(snap);
    CHECK(battery.Text() == QStringLiteral("BAT —"));
    snap.battery = {BatteryIndicator::Kind::Keyboard, 0, false};
    battery.Update(snap);
    CHECK(battery.Text() == QStringLiteral("BAT Keyboard"));
    snap.battery = {BatteryIndicator::Kind::Bars, 3, false};
    battery.Update(snap);
    CHECK(battery.Text() == QStringLiteral("BAT") && battery.Battery().bars == 3);
    snap.battery = {BatteryIndicator::Kind::Bars, 4, true};
    battery.Update(snap);
    CHECK(battery.Text() == QStringLiteral("BAT Charging"));
    // The bars are painted in the text color: at 1 of 4 the first is filled, the second and last are not.
    snap.battery = {BatteryIndicator::Kind::Bars, 1, false};
    battery.Update(snap);
    battery.resize(160, 24);
    QImage image(battery.size(), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    battery.render(&image, QPoint(), QRegion(), QWidget::DrawChildren);
    const int line = battery.fontMetrics().height();
    const qreal gap = line * 0.12;
    const qreal bar = (line * 1.6 - gap * 3) / 4;
    const int y = battery.height() / 2;
    CHECK(image.pixelColor(static_cast<int>(bar / 2), y).alpha() == 255);
    CHECK(image.pixelColor(static_cast<int>(1 * (bar + gap) + bar / 2), y).alpha() == 0);
    CHECK(image.pixelColor(static_cast<int>(3 * (bar + gap) + bar / 2), y).alpha() == 0);
}

} // namespace

void ExerciseStatus() {
    ExerciseLeafValues();
    ExerciseShaderLight();
    ExerciseBattery();
}
