// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>

#include <QScreen>
#include <QScrollArea>
#include <QWidget>

#include "yuzu/util/scroll_page.h"

namespace Util {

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
    const QRect available = screen->availableGeometry();
    // Leave room for the title bar and frame, which the window's size does not include.
    const int frame = std::max(0, window->frameGeometry().height() - window->height());
    const QSize budget(available.width(), std::max(1, available.height() - frame));
    window->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    window->resize(window->size().boundedTo(budget));
}

} // namespace Util
