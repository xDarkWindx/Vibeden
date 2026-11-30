// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <chrono>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>
#include <QPointer>
#include <QWidget>

#include "common/overlay_figures.h"

namespace VideoCore {
class ShaderNotify;
}
namespace Core {
struct PerfStatsResults;
}
namespace Ui {
class PerformanceOverlay;
}

class QHBoxLayout;
class QLabel;
class QLineSeries;
class QChart;
class QChartView;
class QValueAxis;
class MainWindow;

class PerformanceOverlay : public QWidget {
    Q_OBJECT

public:
    explicit PerformanceOverlay(MainWindow* parent = nullptr);
    ~PerformanceOverlay();

    /// Values the status bar already reads, pushed by the main window at the stats rate only while the overlay is visible:
    /// shaders building now, and video memory used and its budget in bytes (`available` false, no budget extension or
    /// another renderer, shows "n/a").
    void setHostContext(int shadersBuilding, bool available, std::uint64_t used, std::uint64_t budget);
    /// The time in ms of each frame presented since the last call (Core::PerfStats::GameFrameCapture), pushed by the
    /// main window before each stats update while the overlay is visible: the samples of the tail and of "settled".
    void setFrameTimes(const std::vector<double>& frames_ms);

protected:
    void showEvent(QShowEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    void resetPosition(const QPoint& pos);
    void clearSamples();
    void updateContext();
    void updateStats(const Core::PerfStatsResults& results, const VideoCore::ShaderNotify& shaders);

    MainWindow* m_mainWindow = nullptr;
    Ui::PerformanceOverlay* ui;

    // colors
    QColor m_background{127, 127, 127, 190};

    QPoint m_offset{25, 75};

    // frametime
    const size_t NUM_FRAMETIME_SAMPLES = 300;
    std::deque<double> m_frametimeSamples;

    // fps
    const size_t NUM_FPS_SAMPLES = 120;
    qreal m_xPos = 0;
    std::deque<double> m_fpsSamples;
    std::deque<QPointF> m_fpsPoints;

    // Capture context (docs/performance-roadmap.md 0): samples of the last 60 s, kept only while visible.
    std::deque<Common::OverlayFigures::Sample> m_tailSamples;
    std::chrono::steady_clock::time_point m_gameStart;
    QLabel* m_contextLabel = nullptr;
    int m_shadersBuilding = 0;
    bool m_vramAvailable = false;
    std::uint64_t m_vramUsed = 0;
    std::uint64_t m_vramBudget = 0;
    // Thread rows (common/thread_budget_view.h): taken at the stats rate while visible; logged every ~10 s.
    QString m_threadText;
    std::chrono::steady_clock::time_point m_threadLogAt;

    // drag
    QPoint m_drag_start_pos;

    // fps chart
    QLineSeries* m_fpsSeries = nullptr;
    QChart* m_fpsChart = nullptr;
    QChartView* m_fpsChartView = nullptr;
    QValueAxis* m_fpsX = nullptr;
    QValueAxis* m_fpsY = nullptr;

signals:
    void closed();
};

/// The policies panel, at the top right of the game: every non-default policy, one per line, so a screenshot carries
/// the whole profile (the performance overlay only says how many). It adds columns instead of cutting when the game is
/// too short for the list. Its own View action, independent of the performance overlay; it takes neither the mouse nor
/// the focus, and is not dragged.
class PoliciesOverlay : public QWidget {
    Q_OBJECT

public:
    /// `anchor`: the widget the game renders into; its top right corner places the panel (the main window when null).
    explicit PoliciesOverlay(MainWindow* parent, QWidget* anchor);

    /// Takes the policies text again and follows the anchor: called on show and by the main window at the stats rate
    /// while visible, which also catches a detached render window that moved or went fullscreen.
    void updatePolicies();

protected:
    void showEvent(QShowEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    void resetPosition();

    MainWindow* m_mainWindow = nullptr;
    QPointer<QWidget> m_anchor;
    QLabel* m_title = nullptr;
    QHBoxLayout* m_columnsLayout = nullptr;
    std::vector<QLabel*> m_columns;
    std::vector<std::string> m_shownColumns;
    QColor m_background{127, 127, 127, 190};
};
