// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/frame_edges.h"

#include <QEvent>
#include <QMouseEvent>
#include <QWindow>

namespace DesktopTheme {
namespace {

class EdgeStrip final : public QWidget {
public:
    EdgeStrip(QWidget* parent, Qt::Edges edges_) : QWidget(parent), edges(edges_) {
        setObjectName(QStringLiteral("themeFrameEdge"));
        setAttribute(Qt::WA_NoSystemBackground);
        setFocusPolicy(Qt::NoFocus);
        const bool horizontal = edges == Qt::LeftEdge || edges == Qt::RightEdge;
        const bool vertical = edges == Qt::TopEdge || edges == Qt::BottomEdge;
        const bool main_diagonal = edges == (Qt::TopEdge | Qt::LeftEdge) ||
                                   edges == (Qt::BottomEdge | Qt::RightEdge);
        setCursor(horizontal ? Qt::SizeHorCursor
                  : vertical ? Qt::SizeVerCursor
                  : main_diagonal ? Qt::SizeFDiagCursor
                                  : Qt::SizeBDiagCursor);
    }

protected:
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton && window()->windowHandle() != nullptr) {
            window()->windowHandle()->startSystemResize(edges);
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

private:
    Qt::Edges edges;
};

} // Anonymous namespace

FrameEdges::FrameEdges(QWidget* window_, int thickness_)
    : QObject(window_), window(window_), thickness(thickness_) {
    const std::array<Qt::Edges, 8> edges{
        Qt::LeftEdge,
        Qt::TopEdge,
        Qt::RightEdge,
        Qt::BottomEdge,
        Qt::TopEdge | Qt::LeftEdge,
        Qt::TopEdge | Qt::RightEdge,
        Qt::BottomEdge | Qt::LeftEdge,
        Qt::BottomEdge | Qt::RightEdge,
    };
    for (std::size_t i = 0; i < strips.size(); ++i) {
        strips[i] = new EdgeStrip(window_, edges[i]);
    }
    window_->installEventFilter(this);
    Place();
}

FrameEdges::~FrameEdges() {
    if (window) {
        window->removeEventFilter(this);
        for (auto* strip : strips) {
            delete strip;
        }
    }
}

bool FrameEdges::SetFrameless(QWidget* window, bool frameless) {
    if (window->windowFlags().testFlag(Qt::FramelessWindowHint) == frameless) {
        return false;
    }
    const bool visible = window->isVisible();
    window->setWindowFlag(Qt::FramelessWindowHint, frameless);
    if (visible) {
        window->show();
    }
    return true;
}

bool FrameEdges::eventFilter(QObject* watched, QEvent* event) {
    if (watched == window) {
        switch (event->type()) {
        case QEvent::Resize:
        case QEvent::WindowStateChange:
        case QEvent::Show:
        case QEvent::ChildAdded:
            Place();
            break;
        default:
            break;
        }
    }
    return QObject::eventFilter(watched, event);
}

void FrameEdges::Place() {
    if (!window) {
        return;
    }
    const bool active = !window->isMaximized() && !window->isFullScreen() &&
                        window->windowFlags().testFlag(Qt::FramelessWindowHint);
    const int w = window->width();
    const int h = window->height();
    const int t = thickness;
    const int c = t * 2; // corners are larger than the edges, as grips
    const std::array<QRect, 8> rects{
        QRect(0, c, t, h - 2 * c),     QRect(c, 0, w - 2 * c, t),
        QRect(w - t, c, t, h - 2 * c), QRect(c, h - t, w - 2 * c, t),
        QRect(0, 0, c, c),             QRect(w - c, 0, c, c),
        QRect(0, h - c, c, c),         QRect(w - c, h - c, c, c),
    };
    for (std::size_t i = 0; i < strips.size(); ++i) {
        strips[i]->setGeometry(rects[i]);
        strips[i]->setVisible(active);
        if (active) {
            strips[i]->raise();
        }
    }
}

} // namespace DesktopTheme
