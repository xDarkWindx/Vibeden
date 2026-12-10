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
#include <QImage>
#include <QPointer>
#include <QSize>
#include <QString>
#include <QVariantAnimation>
#include <QWidget>

#include "common/common_types.h"
#include "yuzu/theme/entry_snapshot.h"
#include "yuzu/theme/manifest.h"
#include "yuzu/theme/package.h"

class QComboBox;
class QHBoxLayout;
class QLabel;
class QMenu;
class QSlider;

namespace DesktopTheme {

class ControllerRouter;
class MediaProvider;
class SettingRegistry;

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
    // The window's setting registry (8.20 item 6), UI layer only; without it a `setting` leaf or a
    // `settings-menu` item is a build problem at its JSON path.
    SettingRegistry* settings = nullptr;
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
    bool duration = false;
    int star_count = 5;
    std::array<QString, 3> star_glyphs; // full, half (empty: whole stars only), empty
    QString prefix;
    QString suffix;
    QString fallback;
    QString literal;
};

// A play time in seconds as "1h 5m" ("12m" under an hour, at least "1m"); empty for 0.
[[nodiscard]] QString DurationText(u64 seconds);

// One `gradient` node: a linear ramp over its rectangle, painted from a cached image per size and
// scale; decoration only (no focus, no click).
class GradientLeaf : public SizedWidget {
    Q_OBJECT

public:
    explicit GradientLeaf(const Node& node, QWidget* parent = nullptr);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    bool vertical;
    bool dither;
    std::vector<std::pair<double, QColor>> stops;
    QImage cache;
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
    // `whenMissing`: hidden while the image it stands in for has art.
    void SetSuppressed(bool suppress);

signals:
    // Whether the selected entry has art for this image (emitted when that changes).
    void PresenceChanged(bool has_art);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void Request();
    void Clear();
    void ApplyAccent();
    void SetCollapsed(bool collapse);
    void DrawArt(QPainter& painter, const QPixmap& art) const;

    std::vector<std::string> sources;
    Fit fit;
    std::array<Align, 2> align;
    std::vector<ImageEffect> effects;
    int radius;
    double opacity;
    int transition_ms;
    bool node_visible;
    bool collapsed = false;
    bool suppressed = false;
    // The art being replaced while a transition fades the new one in (`transition`).
    QPixmap previous;
    QVariantAnimation* fade = nullptr;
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

// One `setting` node (8.20 item 3): the emulator's label (with "(this game)" while a write goes to the
// game's own config) over a combo (enum) or a slider with its value (range). Every value put on the
// control by the program goes in with its signals blocked, so building, a theme switch, a preview and
// a change made elsewhere never write; only the player's own choice reaches the registry's Write.
class SettingLeaf : public SizedWidget {
    Q_OBJECT

public:
    SettingLeaf(std::string key, SettingRegistry& registry, QWidget* parent = nullptr);
    // Ends a slider gesture still in progress, so its trail line is not lost with the theme.
    ~SettingLeaf() override;

    // The node's look: font and text color of the label and the value.
    void ApplyLook(const QFont& font, std::optional<QColor> color);
    // Reads the effective value, the scope, the options and the availability again; never writes.
    // An enum's items are rebuilt only when the options changed (8.22 item 5), and a value outside
    // them is shown off (item 3).
    void Sync();

    [[nodiscard]] const std::string& Key() const {
        return key;
    }
    [[nodiscard]] QLabel* Label() const {
        return label;
    }
    // One of the two is null: the combo for an enum, the slider and its value for a range.
    [[nodiscard]] QComboBox* Combo() const {
        return combo;
    }
    [[nodiscard]] QSlider* Slider() const {
        return slider;
    }
    [[nodiscard]] QLabel* ValueLabel() const {
        return value_label;
    }

private:
    std::string key;
    QPointer<SettingRegistry> registry;
    QLabel* label = nullptr;
    QComboBox* combo = nullptr;
    QSlider* slider = nullptr;
    QLabel* value_label = nullptr;
};

// Fills `menu` with one item per setting in `keys`, in order (8.20 item 4): an enum is a submenu with
// the value checked, a range a slider in the menu. The items read the value, the options and the
// availability again whenever the menu opens and whenever the registry announces a change, with signals
// blocked; only the player's pick writes. A slider's trail line is logged when it is released or the
// menu closes (8.22 item 6). Every key must be registered (the caller checked).
void FillSettingsMenu(QMenu& menu, const std::vector<std::string>& keys, SettingRegistry& registry);

} // namespace DesktopTheme
