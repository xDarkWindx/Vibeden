// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/panel.h"

#include <QBoxLayout>
#include <QEvent>
#include <QLabel>
#include <QPainter>
#include <QToolButton>
#include <qdrawutil.h>

#include "yuzu/theme/style.h"

namespace DesktopTheme {
namespace {

std::optional<QColor> Color(const std::optional<std::string>& hex) {
    if (!hex) {
        return std::nullopt;
    }
    const auto rgba = ParseHex(*hex);
    if (!rgba) {
        return std::nullopt;
    }
    return QColor(rgba->r, rgba->g, rgba->b, rgba->a);
}

} // namespace

PanelWidget::PanelWidget(const Node& node, QImage frame_, QWidget* parent)
    : SizedWidget(parent), id(node.id), frame(QPixmap::fromImage(frame_)) {
    setProperty("themePanel", true);
    if (!frame.isNull() && node.frame) {
        slice = node.frame->slice;
    }
    auto* outer = new QVBoxLayout(this);
    // The children sit inside the frame's cut, so the border is never drawn under them.
    outer->setContentsMargins(slice[3], slice[0], slice[1], slice[2]);
    outer->setSpacing(0);

    const bool bar = !node.title.empty() || node.collapsible || node.closable ||
                     node.title_bar.background || node.title_bar.text || node.title_bar.height > 0;
    if (bar) {
        title_bar = new QWidget(this);
        title_bar->setObjectName(QStringLiteral("themePanelTitle"));
        auto* row = new QHBoxLayout(title_bar);
        row->setContentsMargins(4, 0, 2, 0);
        row->setSpacing(2);
        title_label = new QLabel(QString::fromStdString(node.title), title_bar);
        title_label->setTextFormat(Qt::PlainText);
        row->addWidget(title_label, 1);
        QPalette palette = title_bar->palette();
        if (const auto background = Color(node.title_bar.background)) {
            palette.setColor(QPalette::Window, *background);
            title_bar->setAutoFillBackground(true);
        }
        if (const auto text = Color(node.title_bar.text)) {
            palette.setColor(QPalette::WindowText, *text);
            palette.setColor(QPalette::ButtonText, *text);
        }
        title_bar->setPalette(palette);
        const auto make_button = [&](const QString& name, const QString& glyph) {
            auto* button = new QToolButton(title_bar);
            button->setObjectName(name);
            button->setText(glyph);
            button->setAutoRaise(true);
            row->addWidget(button);
            return button;
        };
        if (node.collapsible) {
            collapse_button = make_button(QStringLiteral("themePanelCollapse"), QStringLiteral("_"));
            connect(collapse_button, &QToolButton::clicked, this, &PanelWidget::CollapseClicked);
        }
        if (node.closable) {
            close_button = make_button(QStringLiteral("themePanelClose"), QStringLiteral("×"));
            connect(close_button, &QToolButton::clicked, this, &PanelWidget::CloseClicked);
        }
        if (node.title_bar.height > 0) {
            title_bar->setFixedHeight(node.title_bar.height);
        }
        outer->addWidget(title_bar);
        Retranslate();
    }

    body = new QWidget(this);
    body->setObjectName(QStringLiteral("themePanelBody"));
    body_layout = new QBoxLayout(QBoxLayout::TopToBottom, body);
    body_layout->setContentsMargins(node.padding, node.padding, node.padding, node.padding);
    body_layout->setSpacing(node.gap);
    outer->addWidget(body, 1);
}

QString PanelWidget::Title() const {
    return title_label != nullptr ? title_label->text() : QString{};
}

void PanelWidget::Retranslate() {
    if (collapse_button != nullptr) {
        collapse_button->setToolTip(tr("Collapse or expand"));
        collapse_button->setAccessibleName(tr("Collapse or expand"));
    }
    if (close_button != nullptr) {
        close_button->setToolTip(tr("Close (View > Themes > Panels shows it again)"));
        close_button->setAccessibleName(tr("Close"));
    }
}

void PanelWidget::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        Retranslate();
    }
    SizedWidget::changeEvent(event);
}

void PanelWidget::SetState(PanelState next) {
    if (state == PanelState::Open && next != PanelState::Open) {
        // The cap the layout gave (maxSize), put back when the panel opens again.
        declared_max = maximumSize();
    }
    state = next;
    ApplyState();
}

void PanelWidget::ApplyState() {
    body->setVisible(state == PanelState::Open);
    if (state == PanelState::Collapsed) {
        // A fixed title bar height (titleBar.height) is its minimum; otherwise its natural height.
        const int bar = title_bar == nullptr          ? 0
                        : title_bar->minimumHeight() > 0 ? title_bar->minimumHeight()
                                                         : title_bar->sizeHint().height();
        setMaximumHeight(bar + slice[0] + slice[2]);
    } else if (declared_max.isValid()) {
        setMaximumSize(declared_max);
    }
    // Only a widget in a composition is shown here: a parentless one would open as a window.
    const bool shown = wanted && state != PanelState::Closed;
    if (parentWidget() != nullptr || !shown) {
        SizedWidget::setVisible(shown);
    }
}

void PanelWidget::setVisible(bool visible) {
    wanted = visible;
    SizedWidget::setVisible(visible && state != PanelState::Closed);
}

void PanelWidget::paintEvent(QPaintEvent* event) {
    SizedWidget::paintEvent(event);
    if (frame.isNull()) {
        return;
    }
    QPainter painter(this);
    // The nine-slice cut, in logical pixels: corners as they are, edges and middle stretched.
    const QMargins cut(slice[3], slice[0], slice[1], slice[2]);
    qDrawBorderPixmap(&painter, rect(), cut, frame, frame.rect(), cut,
                      QTileRules(Qt::StretchTile));
}

} // namespace DesktopTheme
