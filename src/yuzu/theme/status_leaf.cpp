// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/status_leaf.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>

#include "yuzu/theme/look.h"
#include "yuzu/theme/style.h"

namespace DesktopTheme {

QColor DefaultShaderStateColor(ShaderState state) {
    switch (state) {
    case ShaderState::Stall:
        return QColor(0xe5, 0x48, 0x4d); // red
    case ShaderState::Compiling:
        return QColor(0xf5, 0xa5, 0x24); // orange
    case ShaderState::Cache:
        return QColor(0x30, 0xa4, 0x6c); // green
    case ShaderState::Idle:
        break;
    }
    return QColor(0x3a, 0x3a, 0x3a); // off
}

StatusLeaf::StatusLeaf(const Node& node, QWidget* parent)
    : SizedWidget(parent), field(StatusFieldFromName(node.field).value_or(StatusField::GameTitle)),
      label_text(QString::fromStdString(node.label)), state_text(node.state_text) {
    for (std::size_t i = 0; i < state_color.size(); ++i) {
        const auto shader_state = ShaderStateNames[i].first;
        state_color[i] = DefaultShaderStateColor(shader_state);
        if (const auto& hex = node.state_color[i]) {
            if (const auto rgba = ParseHex(*hex)) {
                state_color[i] = QColor(rgba->r, rgba->g, rgba->b, rgba->a);
            }
        }
    }
    auto* layout = new QHBoxLayout(this);
    layout->setSpacing(0);
    label = new QLabel(this);
    label->setObjectName(QStringLiteral("themeStatus"));
    label->setTextFormat(Qt::PlainText);
    layout->addWidget(label);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    label->setAttribute(Qt::WA_TransparentForMouseEvents);
    setFocusPolicy(Qt::NoFocus);
    UpdateMargins();
    Update(StatusSnapshot{});
}

void StatusLeaf::UpdateMargins() {
    // The text sits inside the frame's cuts and the padding, after the light or the bars.
    layout()->setContentsMargins(slice[3] + padding + IndicatorWidth(), slice[0] + padding,
                                 slice[1] + padding, slice[2] + padding);
}

void StatusLeaf::ApplyLook(const Look& look, const QFont& font, QImage frame_) {
    // On the label too: under an application style sheet a parent's font does not reach its children.
    setFont(font);
    label->setFont(font);
    if (const auto color = LookColor(look.color)) {
        // On the leaf (the battery bars read it) and on the label, which may carry its own palette.
        for (QWidget* widget : {static_cast<QWidget*>(this), static_cast<QWidget*>(label)}) {
            QPalette colors = widget->palette();
            colors.setColor(QPalette::WindowText, *color);
            widget->setPalette(colors);
        }
    }
    background = LookColor(look.background);
    frame = std::move(frame_);
    slice = !frame.isNull() && look.frame ? look.frame->slice : std::array<int, 4>{};
    padding = look.padding.value_or(0);
    if (look.align) {
        const Qt::Alignment horizontal = *look.align == TextAlign::Center ? Qt::AlignHCenter
                                         : *look.align == TextAlign::Right ? Qt::AlignRight
                                                                           : Qt::AlignLeft;
        label->setAlignment(horizontal | Qt::AlignVCenter);
    }
    UpdateMargins();
    update();
}

void StatusLeaf::SetStateImages(std::array<QImage, 4> images) {
    state_images = std::move(images);
    update();
}

int StatusLeaf::IndicatorWidth() const {
    const int line = fontMetrics().height();
    if (field == StatusField::ShaderState) {
        return line; // the light, a circle of about the text's height, and a gap
    }
    if (field == StatusField::Battery) {
        return line * 2;
    }
    return 0;
}

QString StatusLeaf::StateText(ShaderState shown, std::uint64_t count) const {
    const auto index = static_cast<std::size_t>(shown);
    if (const auto& text = state_text[index]) {
        return QString::fromStdString(ExpandCount(*text, count));
    }
    switch (shown) {
    case ShaderState::Stall:
        return tr("Shader stall");
    case ShaderState::Compiling:
        return tr("Compiling %1").arg(count);
    case ShaderState::Cache:
        return tr("Cache %1").arg(count);
    case ShaderState::Idle:
        break;
    }
    return tr("Shaders idle");
}

void StatusLeaf::Update(const StatusSnapshot& snapshot) {
    QString value = snapshot[field];
    if (field == StatusField::ShaderState) {
        state = snapshot.shader;
        light = state_color[static_cast<std::size_t>(state)];
        value = StateText(state, snapshot.shader_count);
    } else if (field == StatusField::Battery) {
        battery = snapshot.battery;
        if (value.isEmpty()) {
            switch (battery.kind) {
            case BatteryIndicator::Kind::Keyboard:
                value = tr("Keyboard");
                break;
            case BatteryIndicator::Kind::Bars:
                value = battery.charging ? tr("Charging") : QString{};
                break;
            case BatteryIndicator::Kind::Unknown:
                break;
            }
        }
    }
    if (value.isEmpty() && !(field == StatusField::Battery && battery.kind == BatteryIndicator::Kind::Bars)) {
        value = QStringLiteral("—"); // not known now (no game, no reading)
    }
    const QString shown = label_text.isEmpty() ? value
                          : value.isEmpty()    ? label_text
                                               : label_text + QLatin1Char(' ') + value;
    if (label->text() != shown) {
        label->setText(shown);
    }
    if (field == StatusField::Battery && !isWindow()) {
        const bool has_reading =
            battery.kind != BatteryIndicator::Kind::Unknown || !snapshot[field].isEmpty();
        setVisible(has_reading);
    }
    if (field == StatusField::ShaderState || field == StatusField::Battery) {
        update();
    }
}

QString StatusLeaf::Text() const {
    return label->text();
}

void StatusLeaf::paintEvent(QPaintEvent* event) {
    SizedWidget::paintEvent(event);
    QPainter painter(this);
    if (background) {
        painter.fillRect(rect(), *background);
    }
    PaintNineSlice(painter, rect(), frame, slice);
    if (field != StatusField::ShaderState && field != StatusField::Battery) {
        return;
    }
    painter.setRenderHint(QPainter::Antialiasing);
    const int line = fontMetrics().height();
    const int top = (height() - line) / 2;
    // The indicator starts inside the frame's cut and the padding.
    painter.translate(slice[3] + padding, 0);
    if (field == StatusField::ShaderState) {
        if (const auto& image = state_images[static_cast<std::size_t>(state)]; !image.isNull()) {
            // The package's light, scaled to about the text's height.
            const int side = static_cast<int>(line * 0.8);
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.drawImage(QRect(static_cast<int>(line * 0.05), top + (line - side) / 2, side, side), image);
            return;
        }
        // The light: a disc in the state's color, with a soft halo when lit.
        const QRectF disc(line * 0.15, top + line * 0.15, line * 0.6, line * 0.6);
        if (state != ShaderState::Idle) {
            QColor halo = light;
            halo.setAlpha(70);
            painter.setPen(Qt::NoPen);
            painter.setBrush(halo);
            painter.drawEllipse(disc.adjusted(-line * 0.1, -line * 0.1, line * 0.1, line * 0.1));
        }
        painter.setPen(QPen(light.darker(150), 1));
        painter.setBrush(light);
        painter.drawEllipse(disc);
        return;
    }
    if (battery.kind != BatteryIndicator::Kind::Bars) {
        return;
    }
    // Four bars in the text color: lit up to the level, outlined above it.
    const QColor ink = palette().color(QPalette::WindowText);
    const qreal gap = line * 0.12;
    const qreal bar = (line * 1.6 - gap * (BatteryBars - 1)) / BatteryBars;
    for (int i = 0; i < BatteryBars; ++i) {
        const QRectF rect(i * (bar + gap), top + line * 0.2, bar, line * 0.6);
        painter.setPen(QPen(ink, 1));
        painter.setBrush(i < battery.bars ? QBrush(ink) : QBrush(Qt::NoBrush));
        painter.drawRect(rect);
    }
}

} // namespace DesktopTheme
