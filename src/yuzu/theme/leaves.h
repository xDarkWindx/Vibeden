// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <QColor>
#include <QPixmap>
#include <QPointer>
#include <QSize>
#include <QString>
#include <QWidget>

#include "common/common_types.h"
#include "yuzu/theme/entry_snapshot.h"
#include "yuzu/theme/manifest.h"
#include "yuzu/theme/package.h"

class QHBoxLayout;
class QLabel;

namespace DesktopTheme {

class ControllerRouter;
class MediaProvider;

// A built widget whose `minSize` is a preferred size, not a hard minimum: the layout gives it at least
// that much when there is room and compresses it when there is not, so a minimum never stops the
// window from shrinking to the width that selects a narrower breakpoint (4b-B5).
class SizedWidget : public QWidget {
    Q_OBJECT

public:
    explicit SizedWidget(QWidget* parent = nullptr) : QWidget(parent) {}

    void SetPreferredMinimum(QSize size) {
        preferred_minimum = size;
        updateGeometry();
    }
    [[nodiscard]] QSize PreferredMinimum() const {
        return preferred_minimum;
    }
    [[nodiscard]] QSize sizeHint() const override {
        return QWidget::sizeHint().expandedTo(preferred_minimum);
    }

private:
    QSize preferred_minimum;
};

// What image leaves need beyond their node: where art comes from and the layer's accent rule.
struct LeafContext {
    MediaProvider* media = nullptr;
    // The package's validated files, keyed "package:<relative path>" like the node sources. A copy,
    // not a pointer into ThemeHost: a reload replaces that index while the old leaves await their
    // deleteLater (4b-D8).
    ResourceMap resources;
    bool accent_from_cover = false;
    QColor text;   // the text color the cover accent must keep AA contrast with
    QColor accent; // the layer's accent, used when the cover gives none
    // The family of each look font file registered for this composition (LookFonts, 8.6 item 1;
    // library texts and row fields too, 8.8 item 1), keyed by the look's `font` text.
    std::map<std::string, QString, std::less<>> look_families;
};

// One `text` node: the field of the selected entry, collapsed (hidden, with its spacing) when empty.
class TextLeaf : public SizedWidget {
    Q_OBJECT

public:
    TextLeaf(std::string field, bool node_visible, QWidget* parent = nullptr);

    void Update(const EntrySnapshot& entry);
    // The node's look (8.8 item 1): its family (empty keeps the layer's), size in points (0 keeps
    // it), color and alignment when given (vertical: where the text sits in a box taller than it).
    void ApplyLook(const QString& family, int point_size, std::optional<QColor> color,
                   std::optional<TextAlign> align, std::optional<Align> vertical);
    // The node's 8.18 pieces: the stars format of the rating, the fixed prefix and the package icon
    // left of the text, drawn at the label's line height. The icon and prefix collapse with the field.
    void ApplyFormat(const Node& node);
    void SetIcon(const QImage& image);
    [[nodiscard]] const std::string& Field() const {
        return field;
    }
    [[nodiscard]] QString Text() const;
    [[nodiscard]] const QLabel* Label() const {
        return label;
    }
    [[nodiscard]] const QLabel* IconLabel() const {
        return icon_label;
    }

private:
    std::string field;
    bool node_visible;
    QLabel* label;
    QLabel* icon_label = nullptr;
    bool stars = false;
    int star_count = 5;
    std::array<QString, 3> star_glyphs; // full, half (empty: whole stars only), empty
    QString prefix;
};

// The `stars` text of a rating from 0 to 1 (8.18 item 1): `count` glyphs, rounded to the nearest
// whole star, or to the nearest half when `glyphs[1]` (half) is given.
[[nodiscard]] QString StarText(double value, int count, const std::array<QString, 3>& glyphs);

// One `image` node: asks the media provider for the selected entry's art in its own logical size and
// DPR, paints it with the node's alignment, and drops it when the entry goes away. Decorative: it
// never takes the focus or a click (a stack can place it over the collection). An entry with none of
// its sources collapses it, spacing included, like an empty text (8.8 item 5); it keeps asking at
// the size it had, and the next entry with art shows it again.
class ImageLeaf : public SizedWidget {
    Q_OBJECT

public:
    ImageLeaf(const Node& node, const LeafContext& context, QWidget* parent = nullptr);

    void Update(const EntrySnapshot& entry);
    [[nodiscard]] const QPixmap& Pixmap() const {
        return pixmap;
    }
    [[nodiscard]] const std::optional<QColor>& Accent() const {
        return accent;
    }
    [[nodiscard]] int Requests() const {
        return requests;
    }
    // True while the selected entry has none of the node's sources (the leaf is hidden).
    [[nodiscard]] bool Collapsed() const {
        return collapsed;
    }

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void Request();
    void Clear();
    void ApplyAccent();
    void SetCollapsed(bool collapse);

    std::vector<std::string> sources;
    Fit fit;
    std::array<Align, 2> align;
    std::vector<ImageEffect> effects;
    int radius;
    bool node_visible;
    bool collapsed = false;
    LeafContext context;
    EntrySnapshot entry;
    QPixmap pixmap;
    std::optional<QColor> accent;
    QSize requested_size;
    qreal requested_dpr = 0;
    u64 requested_generation = 0;
    bool request_queued = false;
    int requests = 0;
};

// One `hints` node: the controller actions available for the widget with the focus, with the button
// labels of the active mapping, from the router that performs them (ActiveHints shares its test with
// Press). It follows focus changes, mapping changes and retranslation; it takes no input itself.
class HintsBar : public SizedWidget {
    Q_OBJECT

public:
    explicit HintsBar(QWidget* parent = nullptr);

    void SetRouter(ControllerRouter* router);
    // Rebuilds the labels now (the bar does it by itself, from the event loop, on every change).
    void Refresh();
    // "<button> <action>" per shown hint, in order.
    [[nodiscard]] QStringList Texts() const;
    [[nodiscard]] int Refreshes() const {
        return refreshes;
    }

protected:
    void changeEvent(QEvent* event) override;

private:
    void Schedule();

    QPointer<ControllerRouter> router;
    QHBoxLayout* row;
    std::vector<QLabel*> labels;
    bool scheduled = false;
    int refreshes = 0;
};

} // namespace DesktopTheme
