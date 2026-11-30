// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include <QColor>
#include <QFont>
#include <QImage>
#include <QString>

#include "yuzu/theme/leaves.h"
#include "yuzu/theme/manifest.h"
#include "yuzu/theme/status.h"

class QLabel;

namespace DesktopTheme {

// What every `status` leaf shows at one status bar update (8.4 item 3), worded by the window from
// the sources the status bar already reads; built once per update (500 ms) and only while a leaf is
// visible, never per frame of the game. An empty text is a value not known now (no game) and shows
// as a dash.
struct StatusSnapshot {
    std::array<QString, StatusFieldCount> text;
    ShaderState shader{ShaderState::Idle};
    std::uint64_t shader_count{}; // pipelines building (compiling) or loaded from disk (cache)
    BatteryIndicator battery;

    [[nodiscard]] QString& operator[](StatusField field) {
        return text[static_cast<std::size_t>(field)];
    }
    [[nodiscard]] const QString& operator[](StatusField field) const {
        return text[static_cast<std::size_t>(field)];
    }
};

// The color a shader state's light takes when the package names none.
[[nodiscard]] QColor DefaultShaderStateColor(ShaderState state);

// One `status` node: an optional label and the field's value. `shaderState` paints a light in the
// state's color and `battery` paints bars; the other fields are text. Decorative: no focus, no click.
class StatusLeaf : public SizedWidget {
    Q_OBJECT

public:
    explicit StatusLeaf(const Node& node, QWidget* parent = nullptr);

    void Update(const StatusSnapshot& snapshot);
    // 8.6 item 1: the node's look, its font already resolved and its frame decoded (null: none).
    void ApplyLook(const Look& look, const QFont& font, QImage frame);
    // 8.6 item 3: the package image of the light per state (null: the painted light).
    void SetStateImages(std::array<QImage, 4> images);
    [[nodiscard]] bool HasStateImage(ShaderState shown) const {
        return !state_images[static_cast<std::size_t>(shown)].isNull();
    }
    [[nodiscard]] StatusField Field() const {
        return field;
    }
    [[nodiscard]] QString Text() const;
    // The light's color for shaderState (invalid for other fields).
    [[nodiscard]] QColor LightColor() const {
        return light;
    }
    [[nodiscard]] const BatteryIndicator& Battery() const {
        return battery;
    }
    [[nodiscard]] ShaderState State() const {
        return state;
    }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    [[nodiscard]] QString StateText(ShaderState shown, std::uint64_t count) const;
    [[nodiscard]] int IndicatorWidth() const;
    void UpdateMargins();

    StatusField field;
    QString label_text;
    std::array<std::optional<std::string>, 4> state_text;
    std::array<QColor, 4> state_color;
    QLabel* label;
    QColor light;
    BatteryIndicator battery;
    ShaderState state{ShaderState::Idle};
    std::array<QImage, 4> state_images;
    // The look's frame and fill, and the inset of the content (frame cuts plus padding).
    QImage frame;
    std::array<int, 4> slice{};
    std::optional<QColor> background;
    int padding{0};
};

} // namespace DesktopTheme
