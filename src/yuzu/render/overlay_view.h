// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <memory>
#include <optional>
#include <string_view>
#include <vector>

#include <QColor>
#include <QFont>
#include <QPixmap>
#include <QRect>
#include <QString>
#include <QWidget>

#include "yuzu/theme/overlay.h"

// What the performance overlay shows at one stats update, worded by its owner (PerformanceOverlay,
// which keeps the metrics and their meaning); the view only places and paints it. Built once per
// stats update and never changed afterwards.
struct OverlaySnapshot {
    enum class Level { Plain, Good, Warn, Bad };
    struct Line {
        QString text;
        Level level = Level::Plain;
    };
    struct Figure {
        QString value;
        QString min;
        QString avg;
        QString max;
    };
    Figure fps;
    Figure frametime;
    std::vector<double> graph; // FPS samples, oldest first
    double graph_max = 60.0;
    Line header;
    Line threads;
    Line tail;
    Line settling;
    Line shaders;
    Line vram;
    Line policies;
    Line stats;
    Line ram;
    Line ram_free;
    Line cpu;
    Line vram_free;
    std::optional<double> vram_fraction; // used / budget, when known
};

// The colors of an overlay style over a palette: what the package omits keeps the look the overlay
// had before the themes (the window color at alpha 170, the window text, red FPS and blue frame time).
struct OverlayColors {
    QColor background;
    QColor text;
    QColor label;
    QColor graph;
    QColor fps;
    QColor frametime;
    QColor good;
    QColor warn;
    QColor bad;
    std::optional<QColor> border;
    int border_width = 0;
    std::optional<QColor> glow;
    int glow_radius = 0;
    int radius = 10;
    int padding = 9;
    int gap = 6;
};

// "#RRGGBB" or "#RRGGBBAA" (the manifest's order; Qt reads 9 characters as #AARRGGBB).
[[nodiscard]] QColor OverlayColor(std::string_view hex);
[[nodiscard]] OverlayColors ResolveOverlayColors(const DesktopTheme::OverlayStyle& style,
                                                 const QPalette& palette);

// Lays the blocks of the active overlay theme out from data and paints them from the last snapshot.
// The static part (glow, panel, border, block labels, graph panel) is drawn once per size, device
// pixel ratio and layout into a pixmap; each update repaints only the figures, lines and graph.
class OverlayView : public QWidget {
    Q_OBJECT

public:
    struct Placed {
        DesktopTheme::OverlayBlock block;
        QRect rect;
    };

    explicit OverlayView(QWidget* parent = nullptr);
    ~OverlayView() override;

    // `hidden` are the blocks the player turned off for this package.
    void SetTheme(const DesktopTheme::OverlaySettings& settings,
                  std::vector<DesktopTheme::OverlayBlock> hidden);
    void SetSnapshot(std::shared_ptr<const OverlaySnapshot> snapshot);
    // Block heights only grow while the overlay is shown, so it does not jitter; this starts over.
    void ResetHeights();

    [[nodiscard]] QSize sizeHint() const override;
    // The panel inside the widget: the widget is larger by the glow on every side.
    [[nodiscard]] QRect Panel() const {
        return panel;
    }
    [[nodiscard]] const std::vector<Placed>& Blocks() const {
        return placed;
    }
    [[nodiscard]] const DesktopTheme::OverlaySettings& Settings() const {
        return settings;
    }
    [[nodiscard]] const OverlayColors& Colors() const {
        return colors;
    }
    // How many times the static layer was drawn (one per size and layout, not per update).
    [[nodiscard]] int StaticRenders() const {
        return static_renders;
    }

signals:
    // The size the view needs changed (a theme, a hidden block or a longer text).
    void SizeHintChanged();

protected:
    void paintEvent(QPaintEvent* event) override;
    void changeEvent(QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void UpdateFonts(double scale);
    void Relayout();
    int BlockHeight(DesktopTheme::OverlayBlock block, int width, double scale) const;
    const OverlaySnapshot::Line* LineOf(DesktopTheme::OverlayBlock block) const;
    QColor LevelColor(OverlaySnapshot::Level level) const;
    void RenderStatic(qreal dpr);
    /// The min, max and avg line of a figure block, which wraps rather than being cut.
    static QString FigureStats(const OverlaySnapshot::Figure& figure);
    void PaintFigure(QPainter& painter, const QRect& rect, const QString& label,
                     const OverlaySnapshot::Figure& figure) const;
    void PaintGraph(QPainter& painter, const QRect& rect) const;

    DesktopTheme::OverlaySettings settings;
    std::vector<DesktopTheme::OverlayBlock> hidden;
    std::shared_ptr<const OverlaySnapshot> snapshot;
    OverlayColors colors;
    double active_scale = 1.0;
    QFont title_font;
    QFont value_font;
    QFont small_font;
    QFont line_font;
    std::vector<DesktopTheme::OverlayRow> rows;
    std::vector<Placed> placed;
    std::vector<int> row_heights; // grows only, per row, until ResetHeights or a new theme
    QRect panel;
    QSize needed;
    int glow_margin = 0;
    int fit_width = 0;  // the widget's width, used by docked responsive layouts (resizeEvent)
    int fit_height = 0; // the widget's height, which the rows fit (resizeEvent)
    QPixmap static_layer;
    bool static_dirty = true;
    int static_renders = 0;
};
