// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/style_apply.h"

#include <algorithm>

#include <QApplication>
#include <QColor>
#include <QFontDatabase>
#include <QIcon>
#include <QImage>
#include <QPaintEvent>
#include <QPainter>
#include <QPixmap>
#include <QStyle>
#include <QStyleFactory>
#include <QWidget>

#include "common/logging.h"
#include "yuzu/theme/image.h"
#include "yuzu/theme/path_util.h"
#include "yuzu/theme/status_chips.h"

namespace DesktopTheme {
namespace {

QColor ToQColor(Rgba c) {
    return QColor(c.r, c.g, c.b, c.a);
}

constexpr const char* LibraryRootProperty = "vibedenLibraryRoot";

QString Css(Rgba c) {
    return QStringLiteral("rgba(%1, %2, %3, %4)").arg(c.r).arg(c.g).arg(c.b).arg(c.a);
}

Rgba FromQColor(const QColor& c) {
    return {static_cast<std::uint8_t>(c.red()), static_cast<std::uint8_t>(c.green()),
            static_cast<std::uint8_t>(c.blue()), static_cast<std::uint8_t>(c.alpha())};
}

int Padding(Density density) {
    switch (density) {
    case Density::Compact:
        return 2;
    case Density::Large:
        return 8;
    case Density::Normal:
        break;
    }
    return 4;
}

} // namespace

namespace {

// With a stylesheet set, QApplication::style() is the stylesheet proxy and has no name: read the real
// style with the sheet lifted for a moment.
QString PlatformStyleName() {
    const QString sheet = qApp->styleSheet();
    if (!sheet.isEmpty()) {
        qApp->setStyleSheet({});
    }
    const QString name = QApplication::style()->name();
    if (!sheet.isEmpty()) {
        qApp->setStyleSheet(sheet);
    }
    return name;
}

// Paints one image behind the window. The scaled copy is made once per size, never per paint.
class BackgroundLayer : public QWidget {
public:
    BackgroundLayer(QWidget* host, QImage image_, Fit fit_)
        : QWidget(host), image(std::move(image_)), fit(fit_) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        host->installEventFilter(this);
        Reposition();
    }

    int renders = 0;
    QSize DeviceSize() const {
        return cached_size;
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == parentWidget() && event->type() == QEvent::Resize) {
            Reposition();
        }
        return QWidget::eventFilter(watched, event);
    }

    void paintEvent(QPaintEvent*) override {
        const QSize wanted = size() * devicePixelRatioF();
        if (cached.isNull() || cached_size != wanted) {
            cached_size = wanted;
            ++renders;
            QImage target(wanted, QImage::Format_ARGB32_Premultiplied);
            target.fill(Qt::transparent);
            const auto mode = fit == Fit::Cover ? Qt::KeepAspectRatioByExpanding : Qt::KeepAspectRatio;
            const QImage scaled = image.scaled(wanted, mode, Qt::SmoothTransformation);
            QPainter painter(&target);
            painter.drawImage((wanted.width() - scaled.width()) / 2,
                              (wanted.height() - scaled.height()) / 2, scaled);
            painter.end();
            cached = QPixmap::fromImage(target);
            cached.setDevicePixelRatio(devicePixelRatioF());
        }
        QPainter painter(this);
        painter.drawPixmap(0, 0, cached);
    }

private:
    void Reposition() {
        setGeometry(parentWidget()->rect());
        lower();
    }

    QImage image;
    Fit fit;
    QPixmap cached;
    QSize cached_size;
};

} // namespace

StyleApplier::StyleApplier(std::function<void(std::optional<bool>)> title_bar_,
                           std::function<QStringList()> available_styles_, QString structure_)
    : title_bar(std::move(title_bar_)), available_styles(std::move(available_styles_)),
      original_palette(QApplication::palette()),
      original_font(QApplication::font()), original_style_name(PlatformStyleName()),
      current_style_name(original_style_name), base_sheet(qApp->styleSheet()),
      structure(std::move(structure_)) {}

StyleApplier::~StyleApplier() {
    if (ui_font_id >= 0) {
        QFontDatabase::removeApplicationFont(ui_font_id);
    }
    if (library_font_id >= 0) {
        QFontDatabase::removeApplicationFont(library_font_id);
    }
}

StyleBase StyleApplier::Base() const {
    return {FromQColor(original_palette.color(QPalette::Window)),
            FromQColor(original_palette.color(QPalette::WindowText)),
            FromQColor(original_palette.color(QPalette::Highlight)),
            FromQColor(original_palette.color(QPalette::Highlight))};
}

bool StyleApplier::IsDark() const {
    return ui_style ? ui_style->dark : RelativeLuminance(Base().surface) < DarkLuminance;
}

QString StyleApplier::IconThemeName(IconSet set) {
    const auto row = std::ranges::find(IconSets, set, &IconSetName::set);
    // The table covers every enumerator (the manifest harness checks each row against the resources).
    return QString::fromLatin1(row->qt.data(), static_cast<qsizetype>(row->qt.size()));
}

void StyleApplier::ApplyIconSet(IconSet set) {
    const QString name = IconThemeName(set);
    if (QIcon::themeName() != name) {
        QIcon::setThemeName(name);
    }
}

QString StyleApplier::StructureSheet(const QString& structure, bool dark) {
    // The status colors of the old light and dark sheets: blue and amber/green read on either surface
    // only in their own tone.
    struct Token {
        const char* name;
        const char* light;
        const char* dark;
    };
    static constexpr Token tokens[] = {
        {"@renderer-off@", "#0066ff", "#00ccdd"},
        {"@gpu-on@", "#b06020", "#ff8040"},
        {"@gpu-off@", "#109010", "#40dd40"},
    };
    QString sheet = structure;
    for (const auto& token : tokens) {
        sheet.replace(QLatin1String(token.name), QLatin1String(dark ? token.dark : token.light));
    }
    return sheet;
}

QString StyleApplier::ComposedBase(bool dark) const {
    if (structure.isEmpty()) {
        return base_sheet;
    }
    const QString filled = StructureSheet(structure, dark);
    return base_sheet.isEmpty() ? filled : base_sheet + QLatin1Char('\n') + filled;
}

void StyleApplier::PutOriginalsBack() {
    delete background_layer.data();
    if (ui_font_id >= 0) {
        QFontDatabase::removeApplicationFont(ui_font_id);
        ui_font_id = -1;
    }
    if (current_style_name != original_style_name) {
        QApplication::setStyle(QStyleFactory::create(original_style_name));
        current_style_name = original_style_name;
    }
    QApplication::setPalette(original_palette);
    QApplication::setFont(original_font);
}

void StyleApplier::Restore() {
    // Without a package nothing was changed, so there is nothing to take off; putting the saved
    // palette back would also undo what the application set since (3.12-D1).
    if (!ui_style) {
        return;
    }
    // The sheet is the caller's to write: it sets the new one right after (3.12-D3).
    PutOriginalsBack();
}

void StyleApplier::Rebase() {
    original_palette = QApplication::palette();
    original_font = QApplication::font();
    // Restore() put the platform style back, so the style names stay as they are.
    base_sheet = qApp->styleSheet();
    if (ui_style) {
        ApplyUi(ui_style, ui_files);
        return;
    }
    // The system colors may have turned dark or light: the structural sheet and the title bar follow.
    if (!structure.isEmpty()) {
        qApp->setStyleSheet(ComposedBase(IsDark()));
    }
    if (title_bar) {
        title_bar(std::nullopt);
    }
}

namespace {

QString QtStyleName(WidgetStyle style) {
    switch (style) {
    case WidgetStyle::Fusion:
        return QStringLiteral("fusion");
    case WidgetStyle::Windows:
        return QStringLiteral("windows");
    case WidgetStyle::Native:
        break;
    }
    return {};
}

} // namespace

bool StyleApplier::HasWidgetStyle(WidgetStyle style) const {
    if (style == WidgetStyle::Native) {
        return true;
    }
    const QStringList keys = available_styles ? available_styles() : QStyleFactory::keys();
    for (const auto& key : keys) {
        if (key.compare(QtStyleName(style), Qt::CaseInsensitive) == 0) {
            return true;
        }
    }
    return false;
}

QPalette StyleApplier::MakePalette(const ResolvedStyle& s, const QPalette& base) {
    QPalette palette = base;
    const auto set = [&](QPalette::ColorRole role, Rgba color) {
        palette.setColor(role, ToQColor(color));
    };
    const Rgba on_accent = OnColor(s.accent, s.text, s.surface);
    set(QPalette::Window, s.surface);
    set(QPalette::Base, s.surface);
    set(QPalette::AlternateBase, s.surface_alt);
    set(QPalette::Button, s.surface_alt);
    set(QPalette::WindowText, s.text);
    set(QPalette::Text, s.text);
    set(QPalette::ButtonText, s.text);
    set(QPalette::BrightText, s.text);
    set(QPalette::ToolTipBase, s.surface_alt);
    set(QPalette::ToolTipText, s.text);
    set(QPalette::PlaceholderText, s.text_muted);
    set(QPalette::Highlight, s.accent);
    set(QPalette::HighlightedText, on_accent);
    set(QPalette::Link, s.accent);
    set(QPalette::LinkVisited, s.text_muted);
    // Bevel tones for the classic styles come from the surface, so a package needs no field for them.
    const Rgba white{255, 255, 255};
    const Rgba black{0, 0, 0};
    set(QPalette::Light, Mix(s.surface, white, 0.70));
    set(QPalette::Midlight, Mix(s.surface, white, 0.35));
    set(QPalette::Mid, Mix(s.surface, black, 0.25));
    set(QPalette::Dark, Mix(s.surface, black, 0.50));
    set(QPalette::Shadow, Mix(s.surface, black, 0.80));
    for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) {
        palette.setColor(QPalette::Disabled, role, ToQColor(s.text_muted));
    }
    return palette;
}

QString StyleApplier::MakeStyleSheet(const ResolvedStyle& s,
                                     const std::optional<std::filesystem::path>& frame_file) {
    const int pad = Padding(s.density);
    QString sheet;
    sheet += QStringLiteral(
        "QLineEdit, QComboBox, QSpinBox, QPushButton, QToolButton {"
        " border: 1px solid %1; border-radius: %2px; padding: %3px; }\n"
        "QAbstractItemView { background: %4; alternate-background-color: %5; color: %6;"
        " border: 1px solid %1; selection-background-color: %7; selection-color: %8; outline: none; }\n"
        "QAbstractItemView::item { padding: %3px; }\n"
        "QHeaderView::section { background: %5; color: %6; border: 1px solid %1; padding: %3px; }\n"
        "QMenu { background: %4; color: %6; border: 1px solid %1; }\n"
        "QMenu::item:selected { background: %7; color: %8; }\n"
        "QToolTip { background: %5; color: %6; border: 1px solid %1; }\n")
                 .arg(Css(s.border))
                 .arg(s.radius)
                 .arg(pad)
                 .arg(Css(s.surface))
                 .arg(Css(s.surface_alt))
                 .arg(Css(s.text))
                 .arg(Css(s.accent))
                 .arg(Css(OnColor(s.accent, s.text, s.surface)));
    {
        // The primary button: the accent (or its gradient), with text that keeps AA contrast.
        const auto primary = PrimaryButtonColors(s);
        const QString fill =
            primary.gradient
                ? QStringLiteral("qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 %1, stop:1 %2)")
                      .arg(Css(primary.start), Css(primary.end))
                : Css(primary.start);
        sheet += QStringLiteral("QToolButton[themeEmphasis=\"primary\"] { background: %1; color: %2;"
                                " font-weight: bold; }\n")
                     .arg(fill, Css(primary.text));
    }
    for (const auto& [id, colors] : s.status_chips) {
        // Chips are tagged by a dynamic property, so the existing object names stay as they are.
        QString rule;
        if (colors.first) {
            rule += QStringLiteral(" border: 1px solid %1;").arg(Css(*colors.first));
        }
        if (colors.second) {
            rule += QStringLiteral(" color: %1;").arg(Css(*colors.second));
        }
        sheet += QStringLiteral("QPushButton[%1=\"%2\"] {%3 }\n")
                     .arg(QLatin1String(StatusChipProperty), QString::fromStdString(id), rule);
    }
    if (s.frame && frame_file) {
        // The Qt stylesheet engine does the nine-slice cut: border-image with the four distances.
        const auto& cut = s.frame->slice;
        const QString url = QStringFromPath(*frame_file).replace(QLatin1Char('\\'), QLatin1Char('/'));
        sheet += QStringLiteral(
                     "QMenu, QPushButton, QToolButton, QToolTip { border-image: url(\"%1\") %2 %3 %4 %5"
                     " stretch stretch; border-width: %2px %3px %4px %5px; }\n")
                     .arg(url)
                     .arg(cut[0])
                     .arg(cut[1])
                     .arg(cut[2])
                     .arg(cut[3]);
    }
    return sheet;
}

QFont StyleApplier::LoadFont(const ResolvedStyle& style,
                             const std::optional<std::filesystem::path>& file, const QFont& base,
                             int& font_id) {
    if (font_id >= 0) {
        QFontDatabase::removeApplicationFont(font_id);
        font_id = -1;
    }
    QFont font = base;
    QString family = QString::fromStdString(style.font);
    if (file) {
        // The file comes from the validated resource map: register it and use the family it holds.
        font_id = QFontDatabase::addApplicationFont(QStringFromPath(*file));
        const auto families = QFontDatabase::applicationFontFamilies(font_id);
        if (families.isEmpty()) {
            LOG_WARNING(Frontend, "Theme font file could not be registered: {}", Utf8FromPath(*file));
            font_id = -1;
        } else {
            family = families.front();
        }
    }
    if (!family.isEmpty()) {
        font.setFamily(family);
    }
    return font;
}

void StyleApplier::SetBackgroundHost(QWidget* host) {
    background_host = host;
}

QWidget* StyleApplier::BackgroundLayerWidget() const {
    return background_layer.data();
}

// background_layer only ever holds a BackgroundLayer (ApplyUi creates it), and QPointer clears it when
// the widget dies. A static_cast needs no RTTI: the build compiles with /GR-, where dynamic_cast is undefined.
static const BackgroundLayer* AsBackgroundLayer(const QWidget* widget) {
    return static_cast<const BackgroundLayer*>(widget);
}

int StyleApplier::BackgroundRenders() const {
    const auto* layer = AsBackgroundLayer(background_layer.data());
    return layer != nullptr ? layer->renders : 0;
}

QSize StyleApplier::BackgroundDeviceSize() const {
    const auto* layer = AsBackgroundLayer(background_layer.data());
    return layer != nullptr ? layer->DeviceSize() : QSize();
}

void StyleApplier::ApplyUi(const std::optional<ResolvedStyle>& style, const StyleFiles& files) {
    ui_style = style;
    ui_files = files;
    delete background_layer.data();
    if (!style) {
        PutOriginalsBack();
        qApp->setStyleSheet(ComposedBase(IsDark()));
        if (title_bar) {
            title_bar(std::nullopt);
        }
        return;
    }
    // Changing the widget style recomposes the palette, so the style goes first and the palette after.
    const QString wanted = style->widget_style == WidgetStyle::Native ? original_style_name
                                                                      : QtStyleName(style->widget_style);
    if (current_style_name.compare(wanted, Qt::CaseInsensitive) != 0) {
        if (auto* created = QStyleFactory::create(wanted)) {
            QApplication::setStyle(created);
            current_style_name = wanted;
        } else {
            LOG_ERROR(Frontend, "Theme widget style '{}' is not available", wanted.toStdString());
        }
    }
    if (style->background && files.background && background_host) {
        std::string error;
        QImage image = ReadPackageImage(*files.background, error);
        if (image.isNull()) {
            LOG_WARNING(Frontend, "Theme background could not be read: {}", error);
        } else {
            background_layer = new BackgroundLayer(background_host, std::move(image),
                                                   style->background->fit);
            background_layer->show();
        }
    }
    QFont font = LoadFont(*style, files.font, original_font, ui_font_id);
    font.setStyleStrategy(style->font_antialias ? QFont::PreferDefault : QFont::NoAntialias);
    QApplication::setFont(font);
    QApplication::setPalette(MakePalette(*style, original_palette));
    qApp->setStyleSheet(ComposedBase(style->dark) + QLatin1Char('\n') +
                        MakeStyleSheet(*style, files.frame));
    if (title_bar) {
        title_bar(style->dark);
    }
}

void StyleApplier::ApplyLibrary(QWidget* root, const std::optional<ResolvedStyle>& style,
                                const StyleFiles& files) {
    if (!style) {
        if (library_font_id >= 0) {
            QFontDatabase::removeApplicationFont(library_font_id);
            library_font_id = -1;
        }
        root->setPalette(QPalette());
        root->setProperty(LibraryRootProperty, QVariant());
        root->setStyleSheet({});
        root->setFont(QFont());
        return;
    }
    const QFont font = LoadFont(*style, files.font, QApplication::font(), library_font_id);
    root->setFont(font);
    root->setPalette(MakePalette(*style, QApplication::palette()));
    // Under the application's sheet Qt's sheet style gives each polished child the sheet's font, not the
    // root's, so a package font says its family in the root's sheet too, for the root and below (8.9 item 2).
    QString font_rule;
    if (!style->font.empty() && !font.family().isEmpty()) {
        QString family = font.family();
        family.remove(QLatin1Char('"')).remove(QLatin1Char('\\'));
        font_rule = QStringLiteral("*[%1=\"true\"], *[%1=\"true\"] * { font-family: \"%2\"; }\n")
                        .arg(QLatin1String(LibraryRootProperty), family);
    }
    // With the application's own sheet active, Qt's sheet style resets the palette that was set on a
    // widget when the widget's own sheet changes, so the layer also says its colors in the sheet, by a
    // selector for the root; a widget sheet beats the application's by specificity (3.19).
    root->setProperty(LibraryRootProperty, true);
    root->setStyleSheet(QStringLiteral("*[%1=\"true\"] { background-color: %2; color: %3; }\n")
                            .arg(QLatin1String(LibraryRootProperty), Css(style->surface),
                                 Css(style->text)) +
                        font_rule + MakeStyleSheet(*style, files.frame));
}

} // namespace DesktopTheme
