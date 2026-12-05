// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/panel.h"

#include <algorithm>

#include <QBoxLayout>
#include <QEvent>
#include <QIcon>
#include <QLabel>
#include <QPainter>
#include <QToolButton>
#include <qdrawutil.h>

#include "yuzu/theme/look.h"
#include "yuzu/theme/style.h"

namespace DesktopTheme {
namespace {

std::optional<QColor> Color(const std::optional<std::string>& hex) {
    return LookColor(hex);
}

// A plain widget that paints a nine-slice image under its children: the title bar's art (8.6 item 2)
// and the title's own look frame.
class SlicedWidget : public QWidget {
public:
    SlicedWidget(QImage image_, std::array<int, 4> slice_, QWidget* parent)
        : QWidget(parent), image(std::move(image_)), slice(slice_) {}

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        PaintNineSlice(painter, rect(), image, slice);
    }

private:
    QImage image;
    std::array<int, 4> slice;
};

// The title label with an optional fill and nine-slice frame behind its text.
class TitleText : public QLabel {
public:
    TitleText(const QString& text, QWidget* parent) : QLabel(text, parent) {}

    std::optional<QColor> fill;
    QImage frame;
    std::array<int, 4> slice{};

protected:
    void paintEvent(QPaintEvent* event) override {
        QPainter painter(this);
        if (fill) {
            painter.fillRect(rect(), *fill);
        }
        PaintNineSlice(painter, rect(), frame, slice);
        painter.end();
        QLabel::paintEvent(event);
    }
};

} // namespace

PanelWidget::PanelWidget(const Node& node, QImage frame_, PanelArt art, QWidget* parent)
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
                     node.title_bar.background || node.title_bar.text || node.title_bar.height > 0 ||
                     node.title_bar.frame || node.title_bar.look;
    const auto& look = node.title_bar.look;
    const bool bar_art = !art.title_frame.isNull() && node.title_bar.frame;
    if (bar) {
        title_bar = bar_art ? new SlicedWidget(art.title_frame, node.title_bar.frame->slice, this)
                            : new QWidget(this);
        title_bar->setObjectName(QStringLiteral("themePanelTitle"));
        auto* row = new QHBoxLayout(title_bar);
        // The buttons and the title sit inside the art's cuts.
        const auto& cut = bar_art ? node.title_bar.frame->slice : std::array<int, 4>{0, 0, 0, 0};
        row->setContentsMargins(std::max(4, cut[3]), cut[0] > 2 ? cut[0] - 2 : 0, std::max(2, cut[1]),
                                cut[2] > 2 ? cut[2] - 2 : 0);
        row->setSpacing(2);
        auto* label = new TitleText(QString::fromStdString(node.title), title_bar);
        title_label = label;
        title_label->setTextFormat(Qt::PlainText);
        QPalette palette = title_bar->palette();
        const auto background = Color(node.title_bar.background);
        if (background && !bar_art) {
            palette.setColor(QPalette::Window, *background);
            title_bar->setAutoFillBackground(true);
        }
        if (const auto text = Color(node.title_bar.text)) {
            palette.setColor(QPalette::WindowText, *text);
            palette.setColor(QPalette::ButtonText, *text);
        }
        title_bar->setPalette(palette);
        // With art the bar's color fills only behind the title, so the art's stripes stop at the
        // text; the title's own look may give its fill and frame instead.
        label->fill = look && look->background ? Color(look->background)
                      : bar_art                ? background
                                               : std::nullopt;
        if (look) {
            if (art.title_font) {
                title_label->setFont(*art.title_font);
            }
            if (const auto color = Color(look->color)) {
                QPalette text = title_label->palette();
                text.setColor(QPalette::WindowText, *color);
                title_label->setPalette(text);
            }
            if (!art.title_look_frame.isNull() && look->frame) {
                label->frame = art.title_look_frame;
                label->slice = look->frame->slice;
            }
            // A filled title keeps a little air on its sides unless the look says otherwise.
            const int pad = look->padding.value_or(label->fill ? 4 : 0);
            const auto& lc = label->slice;
            title_label->setContentsMargins(lc[3] + pad, lc[0], lc[1] + pad, lc[2]);
        } else if (label->fill) {
            title_label->setContentsMargins(4, 0, 4, 0);
        }
        // A title with its own fill or alignment takes only its text's width, placed by the alignment;
        // otherwise it takes the bar's free width, as before 8.6.
        const auto align = look && look->align ? look->align : std::nullopt;
        if (align || label->fill) {
            if (align == TextAlign::Center || align == TextAlign::Right) {
                row->addStretch(1);
            }
            row->addWidget(title_label);
            if (align != TextAlign::Right) {
                row->addStretch(1);
            }
        } else {
            row->addWidget(title_label, 1);
        }
        const auto make_button = [&](const QString& name, const QString& glyph, const QImage& image) {
            auto* button = new QToolButton(title_bar);
            button->setObjectName(name);
            if (image.isNull()) {
                button->setText(glyph);
            } else {
                button->setIcon(QIcon(QPixmap::fromImage(image)));
                button->setIconSize(image.size());
                // The art is the whole button: no bevel or padding of the widget style around it.
                button->setStyleSheet(QStringLiteral("QToolButton { border: none; padding: 0px; background: transparent; }"));
            }
            button->setAutoRaise(true);
            row->addWidget(button);
            return button;
        };
        if (node.collapsible) {
            collapse_button = make_button(QStringLiteral("themePanelCollapse"), QStringLiteral("_"),
                                          art.collapse_glyph);
            connect(collapse_button, &QToolButton::clicked, this, &PanelWidget::CollapseClicked);
        }
        if (node.closable) {
            close_button = make_button(QStringLiteral("themePanelClose"), QStringLiteral("×"),
                                       art.close_glyph);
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
