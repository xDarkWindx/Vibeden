// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <map>
#include <vector>

#include <QListView>
#include <QPixmap>
#include <QString>
#include <QTransform>

#include "yuzu/game/row_fields.h"

class GameCard;
class QResizeEvent;
class QVariantAnimation;

// The horizontal strip of the library. With the default parameters it is the flat strip of a
// QListView. A collection node that asks for depth (an anchor off the middle, smaller or overlapping
// neighbours, a tilt) switches it to a projective layout in which one helper, ItemGeometry(), is the
// only source of every rectangle: painting, hit-testing, visualRect, scrolling, keyboard and
// controller navigation, cursor restoration and the context menu all read it, so what is clicked is
// always what is painted there (4b-B4).
class GameCarousel : public QListView {
    Q_OBJECT

public:
    // The carousel parameters of the collection node (the reader already clamped them).
    struct Depth {
        double focus_anchor = 0.5;
        double neighbor_scale = 1.0;
        double overlap = 0.0;
        int visible_neighbors = 5;
        double tilt = 0.0;
        double tilt_step = 0.0;
        bool operator==(const Depth&) const = default;
    };

    // Where one entry is drawn: the card's local rectangle (centred on the origin) and the transform
    // that puts it in the viewport. `visible` is false outside the active band or the viewport.
    struct Geometry {
        bool visible = false;
        QRectF local;
        QTransform transform;
        double distance = 0.0; // signed, in entries, from the focused position
        double angle = 0.0;    // degrees around the vertical axis
    };

    // The accumulated angle stays inside this bound, far from the edge-on 90 degrees where the
    // projection degenerates.
    static constexpr double MaxAngle = 60.0;
    // Rendered cards are kept for the active band only, and never above this many bytes.
    static constexpr qint64 MaxCacheBytes = 8LL * 1024 * 1024;

    explicit GameCarousel(QWidget* parent = nullptr);

    void SetModel(QAbstractItemModel* model);
    void UpdateIconSize();
    // Themed cards (row fields declared) size their cells from the card content, not the icon size.
    void SetCardStyle(const CardStyle& style);
    [[nodiscard]] GameCard* Card() const {
        return m_gameCard;
    }

    void SetDepth(const Depth& depth);
    [[nodiscard]] const Depth& DepthParameters() const {
        return depth;
    }
    // Depth is on when any parameter leaves the flat strip's value.
    [[nodiscard]] bool DepthMode() const;
    // Reduced motion: selection and scrolling jump to the final position at once.
    void SetReduceMotion(bool reduce);
    // A game is running (section 6): moves jump like reduced motion and a running move ends now,
    // without touching the player's reduced-motion choice.
    void SetSuspended(bool suspend);
    // Puts the focused position on `index` at once, without animation (a restored cursor).
    void SettleOn(const QModelIndex& index);
    // The focused position, fractional while an animation runs.
    [[nodiscard]] double Position() const {
        return position;
    }

    [[nodiscard]] Geometry ItemGeometry(int row) const;
    // The projected centre of the entry's card, the point a context menu opens on.
    [[nodiscard]] QPoint ProjectedCenter(const QModelIndex& index) const;
    // Rows of the active band in painting order: far to near, the lower row first on a tie, so the
    // focused card is painted last; hit-testing walks it backwards.
    [[nodiscard]] std::vector<int> PaintOrder() const;
    [[nodiscard]] int CardRenders() const {
        return card_renders;
    }
    [[nodiscard]] qint64 CacheBytes() const {
        return cache_bytes;
    }

    QModelIndex indexAt(const QPoint& point) const override;
    QRect visualRect(const QModelIndex& index) const override;
    void scrollTo(const QModelIndex& index, ScrollHint hint = EnsureVisible) override;

protected:
    QModelIndex moveCursor(CursorAction action, Qt::KeyboardModifiers modifiers) override;
    void paintEvent(QPaintEvent* event) override;
    void setSelection(const QRect& rect, QItemSelectionModel::SelectionFlags flags) override;
    QRegion visualRegionForSelection(const QItemSelection& selection) const override;
    void updateGeometries() override;
    int horizontalOffset() const override;
    void dataChanged(const QModelIndex& top_left, const QModelIndex& bottom_right,
                     const QList<int>& roles = QList<int>()) override;
    void rowsInserted(const QModelIndex& parent, int start, int end) override;
    void rowsAboutToBeRemoved(const QModelIndex& parent, int start, int end) override;
    void changeEvent(QEvent* event) override;

private:
    struct CachedCard {
        QPixmap pixmap;
        bool selected = false;
    };

    [[nodiscard]] QSizeF BaseSize() const;
    [[nodiscard]] double CenterOffset(double distance) const;
    QPixmap CardPixmap(int row, QSize size, bool selected) const;
    void ClearCards();
    void MoveTo(double target);
    void ConnectModel(QAbstractItemModel* model);

    GameCard* m_gameCard = nullptr;
    QSize content_size; // the card's own size, from UpdateIconSize
    Depth depth;
    bool reduce_motion = false;
    bool suspended = false;
    double position = 0.0;
    QVariantAnimation* motion = nullptr;
    QList<QMetaObject::Connection> model_connections;
    // Keyed by row: any change of which entry a row holds (reset, insertion, removal, move, new
    // order) must clear it, or the band paints another game's card (4b-B9).
    mutable std::map<int, CachedCard> cards;
    mutable qint64 cache_bytes = 0;
    mutable int card_renders = 0;
};
