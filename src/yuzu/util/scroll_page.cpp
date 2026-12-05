// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <string>

#include <QEvent>
#include <QObject>
#include <QPointer>
#include <QRect>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyle>
#include <QTabWidget>
#include <QTimer>
#include <QWidget>
#include <QWindow>

#include <fmt/format.h>

#include "common/logging.h"
#include "yuzu/util/scroll_page.h"

namespace Util {

namespace {

// The window frame (title bar and borders) around the client area. Once the native window exists
// the real frame is read; before that the style's title bar and frame metrics are a conservative
// estimate, because an unknown frame reads as zero and a window sized to the whole screen would
// end up with its bottom edge below it.
QSize FrameMargins(const QWidget* window) {
    if (window->windowHandle() && window->isVisible()) {
        const QRect frame = window->frameGeometry();
        return QSize(std::max(0, frame.width() - window->width()),
                     std::max(0, frame.height() - window->height()));
    }
    const QStyle* const style = window->style();
    const int border = style->pixelMetric(QStyle::PM_MdiSubWindowFrameWidth, nullptr, window);
    const int title = style->pixelMetric(QStyle::PM_TitleBarHeight, nullptr, window);
    return QSize(2 * border, title + 2 * border);
}

// Caps `window` at the available geometry of its screen, frame included, then resizes it to fit.
// The cap is a hard maximumSize, so a later adjustSize(), restored geometry or layout request
// cannot grow the window past the screen; the scroll areas absorb the difference.
void FitToScreen(QWidget* window, QScreen* screen) {
    const QRect available = screen->availableGeometry();
    const QSize margins = FrameMargins(window);
    const QSize budget(std::max(1, available.width() - margins.width()),
                       std::max(1, available.height() - margins.height()));
    window->setMaximumSize(budget);
    window->resize(window->size().boundedTo(budget));
    // The position was chosen for the pre-show size; pull the frame back inside the screen.
    const QRect fitted = window->frameGeometry();
    if (fitted.bottom() > available.bottom() || fitted.top() < available.top()) {
        const int lowest = std::max(available.top(), available.bottom() + 1 - fitted.height());
        const int top = std::clamp(fitted.top(), available.top(), lowest);
        window->move(window->x(), window->y() + (top - fitted.top()));
    }
}

std::string RectText(const QRect& rect) {
    return fmt::format("{}x{}{:+}{:+}", rect.width(), rect.height(), rect.x(), rect.y());
}

// Re-fits the window when it is shown (the first moment its frame is known) and when it moves to
// another screen (other available area and scale). A window clamped before the first show keeps
// the whole screen as its height, the scroll area sizes its range for a viewport that reaches
// below the screen, and no scrollbar shows until the user resizes it.
class FitOnShow final : public QObject {
public:
    explicit FitOnShow(QWidget* owner) : QObject(owner), window(owner) {
        setObjectName(QStringLiteral("vibeden_fit_on_show"));
        owner->installEventFilter(this);
    }

    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == window && event->type() == QEvent::Show && !event->spontaneous()) {
            Refit();
            if (QWindow* const handle = window->windowHandle(); handle && handle != hooked) {
                hooked = handle;
                connect(handle, &QWindow::screenChanged, this, [this] { Refit(); });
            }
            if (!logged) {
                logged = true;
                LogGeometry();
            }
        }
        return false;
    }

private:
    void Refit() {
        if (QScreen* const screen = window->screen()) {
            FitToScreen(window, screen);
        }
    }

    // One line per window, to tell why a dialog still overflows a screen. The page's scrollbar
    // only settles once the layout has run after show, so it is read from the next event loop
    // turn; reading it inside the Show event would report the pre-layout state.
    void LogGeometry() {
        QTimer::singleShot(0, this, [this] {
            const QScreen* const screen = window->screen();
            const QRect available = screen ? screen->availableGeometry() : QRect();
            const char* scrollbar = "no page";
            if (const auto* const tabs = window->findChild<QTabWidget*>()) {
                if (const auto* const area = qobject_cast<QScrollArea*>(tabs->currentWidget())) {
                    scrollbar = area->verticalScrollBar()->isVisible() ? "visible" : "hidden";
                }
            }
            const QSize hint = window->minimumSizeHint();
            LOG_INFO(Frontend,
                     "Window {} geometry {} frame {} min hint {}x{} max {}x{} available {} "
                     "dpr {:.2f} page scrollbar {}",
                     window->metaObject()->className(), RectText(window->geometry()),
                     RectText(window->frameGeometry()), hint.width(), hint.height(),
                     window->maximumWidth(), window->maximumHeight(), RectText(available),
                     screen ? screen->devicePixelRatio() : 0.0, scrollbar);
        });
    }

    QWidget* const window;
    QPointer<QWindow> hooked;
    bool logged = false;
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
