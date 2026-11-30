// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>

#include <QEvent>
#include <QObject>
#include <QScreen>
#include <QScrollArea>
#include <QWidget>

#include "yuzu/util/scroll_page.h"

namespace Util {

namespace {

// Fits `window` inside the available geometry of its screen, frame included. The frame (title bar
// and borders) only exists once the native window is created, so before the first show it reads
// as zero and a window sized to the whole screen ends up with its bottom edge below it.
void FitToScreen(QWidget* window, QScreen* screen) {
    const QRect available = screen->availableGeometry();
    const QRect frame = window->frameGeometry();
    const int frame_height = std::max(0, frame.height() - window->height());
    const int frame_width = std::max(0, frame.width() - window->width());
    const QSize budget(std::max(1, available.width() - frame_width),
                       std::max(1, available.height() - frame_height));
    window->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    window->resize(window->size().boundedTo(budget));
    // The position was chosen for the pre-show size; pull the frame back inside the screen.
    const QRect fitted = window->frameGeometry();
    if (fitted.bottom() > available.bottom() || fitted.top() < available.top()) {
        const int lowest = std::max(available.top(), available.bottom() + 1 - fitted.height());
        const int top = std::clamp(fitted.top(), available.top(), lowest);
        window->move(window->x(), window->y() + (top - fitted.top()));
    }
}

// Re-fits the window when it is shown: that is the first moment its frame is known. A window
// clamped before then keeps the whole screen as its height, the scroll area sizes its range for a
// viewport that reaches below the screen, and no scrollbar shows until the user resizes it.
class FitOnShow final : public QObject {
public:
    explicit FitOnShow(QWidget* window) : QObject(window) {
        setObjectName(QStringLiteral("vibeden_fit_on_show"));
        window->installEventFilter(this);
    }

    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::Show && !event->spontaneous()) {
            auto* const window = static_cast<QWidget*>(watched);
            if (QScreen* const screen = window->screen()) {
                FitToScreen(window, screen);
            }
        }
        return false;
    }
};

} // namespace

QScrollArea* ScrollPage(QWidget* page) {
    // Pages are re-added each time the selector changes; reuse the area that already wraps them.
    if (auto* const viewport = page->parentWidget()) {
        if (auto* const area = qobject_cast<QScrollArea*>(viewport->parentWidget());
            area && area->widget() == page) {
            return area;
        }
    }
    auto* const area = new QScrollArea;
    area->setFrameShape(QFrame::NoFrame);
    area->setWidgetResizable(true);
    area->setWidget(page);
    // Tab titles in ConfigureDialog come from the page's accessible name.
    area->setAccessibleName(page->accessibleName());
    return area;
}

void ClampToScreen(QWidget* window, const QWidget* anchor) {
    const QWidget* const source = anchor ? anchor : window;
    QScreen* const screen = source->screen();
    if (!screen) {
        return;
    }
    FitToScreen(window, screen);
    if (!window->findChild<QObject*>(QStringLiteral("vibeden_fit_on_show"),
                                     Qt::FindDirectChildrenOnly)) {
        new FitOnShow(window);
    }
}

} // namespace Util
