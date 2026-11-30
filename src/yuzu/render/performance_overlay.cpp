// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/perf_stats.h"
#include "performance_overlay.h"
#include "ui_performance_overlay.h"

#include "main_window.h"

#include "common/logging.h"
#include "common/policy.h"
#include "common/thread_budget.h"
#include "common/thread_budget_view.h"
#include "core/policy_registry.h"
#include "video_core/back_thread_stats.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>
#include <vector>

#include <QChart>
#include <QChartView>
#include <QFontMetrics>
#include <QGraphicsLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QProcessEnvironment>
#include <QLineSeries>
#include <QMouseEvent>
#include <QPainter>
#include <QVBoxLayout>
#include <QValueAxis>

namespace {

// Opacity of the overlay panel, 0 to 255. Lowered from 220 to 170 (user request: the default overlay
// hid too much of the game); the text stays legible because its color follows WindowText.
constexpr int kOverlayBackgroundAlpha = 170;

// The panel takes the active theme's surface, translucent over the game, so the palette's text
// keeps its contrast: a fixed mid gray under light theme text read at about 2:1.
QColor OverlayBackground(const QPalette& palette) {
    QColor color = palette.color(QPalette::Window);
    color.setAlpha(kOverlayBackgroundAlpha);
    return color;
}

} // namespace

// TODO(crueter): Reset samples when user changes turbo, slow, etc.
PerformanceOverlay::PerformanceOverlay(MainWindow* parent)
    : QWidget(parent), m_mainWindow{parent}, ui(new Ui::PerformanceOverlay) {
    ui->setupUi(this);

    setAttribute(Qt::WA_TranslucentBackground);
    setWindowFlags(Qt::FramelessWindowHint | Qt::Tool);
    raise();

    // chart setup
    m_fpsSeries = new QLineSeries(this);

    QPen pen(Qt::red);
    pen.setWidth(2);
    m_fpsSeries->setPen(pen);

    m_fpsChart = new QChart;
    m_fpsChart->addSeries(m_fpsSeries);
    m_fpsChart->legend()->hide();
    m_fpsChart->setBackgroundBrush(Qt::black);
    m_fpsChart->setBackgroundVisible(true);
    m_fpsChart->layout()->setContentsMargins(2, 2, 2, 2);
    m_fpsChart->setMargins(QMargins{4, 4, 4, 4});

    // axes
    m_fpsX = new QValueAxis(this);
    m_fpsX->setRange(0, NUM_FPS_SAMPLES);
    m_fpsX->setVisible(false);

    m_fpsY = new QValueAxis(this);
    m_fpsY->setRange(0, 60);
    m_fpsY->setLabelFormat(QStringLiteral("%d"));
    m_fpsY->setLabelsColor(palette().color(QPalette::WindowText));

    QFont axisFont = m_fpsY->labelsFont();
    axisFont.setPixelSize(10);
    m_fpsY->setLabelsFont(axisFont);
    m_fpsY->setTickCount(3);

    // gray-ish label w/ white lines
    m_fpsY->setLabelsVisible(true);
    m_fpsY->setGridLineColor(QColor(50, 50, 50));
    m_fpsY->setLinePenColor(Qt::white);

    m_fpsChart->addAxis(m_fpsX, Qt::AlignBottom);
    m_fpsChart->addAxis(m_fpsY, Qt::AlignLeft);
    m_fpsSeries->attachAxis(m_fpsX);
    m_fpsSeries->attachAxis(m_fpsY);

    // chart view
    m_fpsChartView = new QChartView(m_fpsChart, this);
    m_fpsChartView->setRenderHint(QPainter::Antialiasing);
    m_fpsChartView->setMinimumHeight(100);

    ui->verticalLayout->addWidget(m_fpsChartView, 1);

    // Capture context under the graph: small text, so a screenshot says what was on and how settled the run was.
    m_contextLabel = new QLabel(this);
    QFont contextFont = ui->ft_min->font();
    contextFont.setPointSize(8);
    m_contextLabel->setFont(contextFont);
    m_contextLabel->setWordWrap(true);
    m_contextLabel->setTextInteractionFlags(Qt::NoTextInteraction);
    m_contextLabel->setToolTip(
        tr("The tail (frames above 40 ms per minute and the 1% low) is computed from the time of each presented frame "
           "of the last 60 s, collected only while this overlay is visible."));
    ui->verticalLayout->addWidget(m_contextLabel);
    m_gameStart = std::chrono::steady_clock::now();

    // thanks Debian.
    QFont font = ui->fps->font();
    font.setWeight(QFont::DemiBold);

    ui->fps->setFont(font);
    ui->frametime->setFont(font);

    // pos/stats
    resetPosition(m_mainWindow->pos());
    connect(parent, &MainWindow::positionChanged, this, &PerformanceOverlay::resetPosition);
    connect(m_mainWindow, &MainWindow::statsUpdated, this, &PerformanceOverlay::updateStats);
}

PerformanceOverlay::~PerformanceOverlay() {
    // No thread rows without the overlay: the spin edges go back to one relaxed load.
    Common::ThreadBudget::SetWanted(false);
    delete ui;
}

void PerformanceOverlay::resetPosition(const QPoint& _) {
    auto pos = m_mainWindow->pos();
    move(pos.x() + m_offset.x(), pos.y() + m_offset.y());
}

void PerformanceOverlay::clearSamples() {
    m_frametimeSamples.clear();
    m_fpsSamples.clear();
    m_fpsPoints.clear();
    m_fpsSeries->clear();
    m_tailSamples.clear();
    m_xPos = 0;
    m_fpsX->setRange(0, NUM_FPS_SAMPLES);
}

void PerformanceOverlay::showEvent(QShowEvent* event) {
    // Nothing is collected while hidden, so a shown overlay starts empty instead of with history.
    clearSamples();
    // The thread rows too: the next Take only sets the baselines.
    Common::ThreadBudget::Reset();
    m_threadText = tr("threads: no data yet");
    m_threadLogAt = std::chrono::steady_clock::now();
    QWidget::showEvent(event);
}

void PerformanceOverlay::setHostContext(int shadersBuilding, bool available, std::uint64_t used,
                                        std::uint64_t budget) {
    m_shadersBuilding = shadersBuilding;
    m_vramAvailable = available;
    m_vramUsed = used;
    m_vramBudget = budget;
}

void PerformanceOverlay::setFrameTimes(const std::vector<double>& frames_ms) {
    for (const double ms : frames_ms) {
        // A freeze is the point of the tail: every presented frame counts, whatever its length.
        if (ms > 0.0) {
            m_tailSamples.push_back(Common::OverlayFigures::FrameSample(ms));
        }
    }
    Common::OverlayFigures::Trim(m_tailSamples);
}

void PerformanceOverlay::updateStats(const Core::PerfStatsResults& results,
                                     const VideoCore::ShaderNotify& shaders) {
    if (!isVisible()) {
        return;
    }
    auto fps = results.average_game_fps;
    if (!std::isnan(fps)) {
        // don't sample measurements < 3 fps because they are probably outliers or freezes
        static constexpr double FPS_SAMPLE_THRESHOLD = 3.0;

        QString fpsText = tr("%1 fps").arg(std::round(fps), 0, 'f', 0);
        // if (!m_fpsSuffix.isEmpty()) fpsText = fpsText % QStringLiteral(" (%1)").arg(m_fpsSuffix);
        ui->fps->setText(fpsText);

        // sampling
        if (fps > FPS_SAMPLE_THRESHOLD) {
            m_fpsSamples.push_back(fps);
            m_fpsPoints.push_back(QPointF{m_xPos++, fps});
        }

        if (m_fpsSamples.size() > NUM_FPS_SAMPLES) {
            m_fpsSamples.pop_front();
            m_fpsPoints.pop_front();
        }

        // For the average only go back 10 samples max
        if (m_fpsSamples.size() >= 2) {
            const int back_search = std::min(size_t(10), m_fpsSamples.size() - 1);
            double sum = std::accumulate(m_fpsSamples.end() - back_search, m_fpsSamples.end(), 0.0);
            double avg = sum / back_search;

            ui->fps_avg->setText(tr("Avg: %1").arg(avg, 0, 'f', 0));
        }

        // chart it :)
        if (!m_fpsPoints.empty()) {
            auto [min_it, max_it] = std::minmax_element(m_fpsSamples.begin(), m_fpsSamples.end());
            double min_fps = *min_it;
            double max_fps = *max_it;

            ui->fps_min->setText(tr("Min: %1").arg(min_fps, 0, 'f', 0));
            ui->fps_max->setText(tr("Max: %1").arg(max_fps, 0, 'f', 0));

            m_fpsSeries->replace(QList<QPointF>(m_fpsPoints.begin(), m_fpsPoints.end()));

            qreal x_min = std::max(0.0, m_xPos - NUM_FPS_SAMPLES);
            qreal x_max = std::max(qreal(10), m_xPos);
            m_fpsX->setRange(x_min, x_max);
            m_fpsY->setRange(0.0, max_fps);
        }
    }

    auto ft = results.frametime;
    if (!std::isnan(ft)) {
        // don't sample measurements > 500 ms because they are probably outliers
        static constexpr double FT_SAMPLE_THRESHOLD = 500.0;

        double ft_ms = results.frametime * 1000.0;
        ui->frametime->setText(tr("%1 ms").arg(ft_ms, 0, 'f', 2));

        // sampling
        if (ft_ms <= FT_SAMPLE_THRESHOLD)
            m_frametimeSamples.push_back(ft_ms);

        if (m_frametimeSamples.size() > NUM_FRAMETIME_SAMPLES)
            m_frametimeSamples.pop_front();

        if (!m_frametimeSamples.empty()) {
            auto [min_it, max_it] =
                std::minmax_element(m_frametimeSamples.begin(), m_frametimeSamples.end());
            ui->ft_min->setText(tr("Min: %1").arg(*min_it, 0, 'f', 1));
            ui->ft_max->setText(tr("Max: %1").arg(*max_it, 0, 'f', 1));
        }

        // For the average only go back 10 samples max
        if (m_frametimeSamples.size() >= 2) {
            const int back_search = std::min(size_t(10), m_frametimeSamples.size() - 1);
            double sum = std::accumulate(m_frametimeSamples.end() - back_search,
                                         m_frametimeSamples.end(), 0.0);
            double avg = sum / back_search;

            ui->ft_avg->setText(tr("Avg: %1").arg(avg, 0, 'f', 1));
        }
    }

    // Thread rows: CPU time of each GPU thread and guest core less the spin it stamped, per frame (1000 / the game's
    // fps over the stats interval: the time a frame takes on the wall, not results.frametime, the guest frame's own).
    const auto threads = Common::ThreadBudgetView::Make(Common::ThreadBudget::Take(), fps);
    m_threadText = QString::fromStdString(Common::ThreadBudgetView::Lines(threads));
    const auto now = std::chrono::steady_clock::now();
    if (now - m_threadLogAt >= std::chrono::seconds{10}) {
        m_threadLogAt = now;
        LOG_INFO(Frontend, "{}", Common::ThreadBudgetView::LogLine(threads));
    }

    updateContext();
}

namespace {
// The process environment as "NAME=value" strings, for Common::OverlayFigures::EnvironmentSwitches. Read once: the
// emulator reads its keys at start, so a later change would not be what ran.
const std::vector<std::string>& EnvironmentEntries() {
    static const std::vector<std::string> entries = [] {
        std::vector<std::string> list;
        for (const QString& entry : QProcessEnvironment::systemEnvironment().toStringList()) {
            list.push_back(entry.toStdString());
        }
        return list;
    }();
    return entries;
}
} // namespace

void PerformanceOverlay::updateContext() {
    namespace F = Common::OverlayFigures;
    // Only the count here: the whole list is the policies panel's (PoliciesOverlay), so a long profile does not push
    // this overlay off the window.
    // The environment switches (EDEN_* but EDEN_POLICY) are counted next to the policies: the panel lists them.
    const std::size_t env_count = F::EnvironmentSwitches(EnvironmentEntries()).size();
    QString policyText = tr("policies: %1").arg(
        QString::fromStdString(F::PolicySummary(F::SplitPolicies(Core::Policy::NonDefaultPolicies()))));
    if (env_count != 0) {
        policyText += tr(" | env: %1").arg(env_count);
    }
    const auto up = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - m_gameStart);
    const QString statsText = tr("stats: %1").arg(QString::fromStdString(VideoCommon::BackStats::SelectionDescription()));
    const QString upText = tr("up %1:%2")
                               .arg(up.count() / 60, 2, 10, QLatin1Char('0'))
                               .arg(up.count() % 60, 2, 10, QLatin1Char('0'));
    const QString shaderText = tr("shaders building: %1").arg(m_shadersBuilding);

    const F::Tail tail = F::ComputeTail(m_tailSamples);
    QString tailText;
    if (tail.frames <= 0.0) {
        tailText = tr("last 60 s: no data yet");
    } else {
        tailText = tr(">40 ms: %1/min | 1% low: %2 fps")
                       .arg(tail.long_frames_per_minute, 0, 'f', 1)
                       .arg(tail.low_1pct_fps, 0, 'f', 1);
        if (tail.frames < F::FULL_PERCENTILE_FRAMES) {
            tailText += tr(" (%1 frames)").arg(std::lround(tail.frames));
        }
    }

    const F::Settle settle = F::ComputeSettle(m_tailSamples);
    QString settleText;
    switch (settle.state) {
    case F::SettleState::Settled:
        settleText = tr("settled (halves differ %1%)").arg(settle.drift * 100.0, 0, 'f', 1);
        break;
    case F::SettleState::TooShort:
        settleText = tr("settling (%1 s of 60 s)").arg(settle.covered_seconds, 0, 'f', 0);
        break;
    case F::SettleState::Drifting:
        settleText = tr("settling (halves differ %1%)").arg(settle.drift * 100.0, 0, 'f', 1);
        break;
    }

    QString vramText = tr("vram: n/a");
    if (m_vramAvailable) {
        constexpr double MIB = 1024.0 * 1024.0;
        vramText = tr("vram: %1 / %2 MiB")
                       .arg(static_cast<double>(m_vramUsed) / MIB, 0, 'f', 0)
                       .arg(static_cast<double>(m_vramBudget) / MIB, 0, 'f', 0);
    }

    m_contextLabel->setText(QStringList{m_threadText, policyText, statsText + QStringLiteral(" | ") + upText, tailText,
                                        settleText + QStringLiteral(" | ") + shaderText, vramText}
                                .join(QLatin1Char('\n')));
    // The context lines wrap at the overlay's width, so their height changes with the text: grow to what the layout
    // asks for (the .ui height only fits the graph and the two figures). Never shrinks, so the overlay does not jitter.
    const int needed = ui->verticalLayout->hasHeightForWidth() ? ui->verticalLayout->heightForWidth(width())
                                                               : ui->verticalLayout->sizeHint().height();
    if (needed > height()) {
        resize(width(), needed);
    }
}

void PerformanceOverlay::changeEvent(QEvent* event) {
    // The axis labels are chart items, not widgets: they follow a theme change only from here.
    if (event->type() == QEvent::PaletteChange && m_fpsY) {
        m_fpsY->setLabelsColor(palette().color(QPalette::WindowText));
    }
    QWidget::changeEvent(event);
}

void PerformanceOverlay::paintEvent(QPaintEvent* event) {
    QPainter painter(this);

    painter.setRenderHint(QPainter::Antialiasing);

    painter.setBrush(OverlayBackground(palette()));
    painter.setPen(Qt::NoPen);

    painter.drawRoundedRect(rect(), 10.0, 10.0);
}

void PerformanceOverlay::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        m_drag_start_pos = event->pos();
    }
}

void PerformanceOverlay::mouseMoveEvent(QMouseEvent* event) {
    // drag
    if (event->buttons() & Qt::LeftButton) {
        QPoint new_global_pos = event->globalPosition().toPoint() - m_drag_start_pos;
        m_offset = new_global_pos - m_mainWindow->pos();
        move(new_global_pos);
    }
}

void PerformanceOverlay::closeEvent(QCloseEvent* event) {
    emit closed();
}

namespace {
// Gap between the policies panel and the game's top right corner, in pixels.
constexpr int POLICIES_EDGE = 10;
} // namespace

PoliciesOverlay::PoliciesOverlay(MainWindow* parent, QWidget* anchor)
    : QWidget(parent), m_mainWindow{parent}, m_anchor{anchor} {
    // A frameless tool window over the game like the performance overlay, but input passes through it and it never
    // takes the focus: a click or a key meant for the game reaches the game.
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setWindowFlags(Qt::FramelessWindowHint | Qt::Tool | Qt::WindowTransparentForInput |
                   Qt::WindowDoesNotAcceptFocus);
    setFocusPolicy(Qt::NoFocus);

    // The performance overlay's context lines: its .ui font at 8 points.
    QFont textFont(QStringLiteral("Sans Serif"));
    textFont.setPointSize(8);
    setFont(textFont);

    auto* box = new QVBoxLayout(this);
    m_title = new QLabel(this);
    m_title->setTextInteractionFlags(Qt::NoTextInteraction);
    box->addWidget(m_title);
    m_columnsLayout = new QHBoxLayout();
    m_columnsLayout->setSpacing(12);
    box->addLayout(m_columnsLayout);

    connect(parent, &MainWindow::positionChanged, this, [this] { resetPosition(); });
    connect(parent, &MainWindow::sizeChanged, this, [this] { resetPosition(); });
}

void PoliciesOverlay::showEvent(QShowEvent* event) {
    updatePolicies();
    QWidget::showEvent(event);
}

void PoliciesOverlay::updatePolicies() {
    namespace F = Common::OverlayFigures;
    F::PolicyList list = F::SplitPolicies(Core::Policy::NonDefaultPolicies());
    // The EDEN_* environment switches go under the policies (user, 2026-11-28): experiment keys are not policies, and a
    // screenshot has to show them too.
    const std::vector<std::string> env = F::EnvironmentSwitches(EnvironmentEntries());
    const bool no_policies = list.entries.empty();
    list.entries.insert(list.entries.end(), env.begin(), env.end());
    m_title->setText(list.entries.empty() ? tr("policies: default")
                     : no_policies          ? tr("policies: default; environment")
                     : env.empty()          ? tr("policies")
                                            : tr("policies; environment"));

    // Lines that fit in the game's height under the title: more columns instead of a cut list.
    const QWidget* area = !m_anchor.isNull() && m_anchor->isVisible() ? m_anchor.data() : m_mainWindow;
    const int line = std::max(1, QFontMetrics(font()).lineSpacing());
    const QMargins margins = layout()->contentsMargins();
    const int room = area->height() - 2 * POLICIES_EDGE - margins.top() - margins.bottom() - line -
                     layout()->spacing();
    const std::vector<std::string> columns =
        F::PolicyColumns(list.entries, static_cast<std::size_t>(std::max(1, room / line)));
    if (columns != m_shownColumns) {
        while (m_columns.size() < columns.size()) {
            auto* label = new QLabel(this);
            label->setTextInteractionFlags(Qt::NoTextInteraction);
            label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
            m_columnsLayout->addWidget(label, 0, Qt::AlignTop);
            m_columns.push_back(label);
        }
        for (std::size_t i = 0; i < m_columns.size(); ++i) {
            m_columns[i]->setText(i < columns.size() ? QString::fromStdString(columns[i]) : QString{});
            m_columns[i]->setVisible(i < columns.size());
        }
        m_shownColumns = columns;
    }
    // resize, not adjustSize: adjustSize caps a window at 2/3 of the screen, which would cut a fullscreen list.
    resize(sizeHint());
    resetPosition();
}

void PoliciesOverlay::resetPosition() {
    const QWidget* area = !m_anchor.isNull() && m_anchor->isVisible() ? m_anchor.data() : m_mainWindow;
    const QPoint topRight = area->mapToGlobal(QPoint{area->width(), 0});
    move(topRight.x() - width() - POLICIES_EDGE, topRight.y() + POLICIES_EDGE);
}

void PoliciesOverlay::paintEvent(QPaintEvent* event) {
    QPainter painter(this);

    painter.setRenderHint(QPainter::Antialiasing);

    painter.setBrush(OverlayBackground(palette()));
    painter.setPen(Qt::NoPen);

    painter.drawRoundedRect(rect(), 10.0, 10.0);
}
