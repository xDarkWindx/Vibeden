// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/appearance_picker.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <system_error>

#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QEvent>
#include <QFile>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QRandomGenerator>
#include <QStyle>
#include <QUrl>
#include <nlohmann/json.hpp>

#include "common/logging.h"
#include "yuzu/theme/catalog.h"
#include "yuzu/theme/image.h"
#include "yuzu/theme/path_util.h"

namespace DesktopTheme {
namespace {

QString Text(const std::string& name, const std::string& id) {
    return QString::fromStdString(name.empty() ? id : name);
}

std::string CurrentId(const QComboBox* combo) {
    return combo->currentData().toString().toStdString();
}

template <typename Group>
bool HasChoice(const Group& group, const std::string& id) {
    return std::ranges::any_of(group.choices, [&](const auto& choice) { return choice.first == id; });
}

// The fields of one layer in a choice, by row.
template <typename Choice, typename Which>
auto& IdOf(Which which, Choice& choice) {
    return which == Which::Ui ? choice.ui_id : which == Which::Library ? choice.library_id : choice.overlay_id;
}
template <typename Choice, typename Which>
auto& VariantOf(Which which, Choice& choice) {
    return which == Which::Ui        ? choice.ui_variant
           : which == Which::Library ? choice.library_variant
                                     : choice.overlay_variant;
}
template <typename Choice, typename Which>
auto& OptionsOf(Which which, Choice& choice) {
    return which == Which::Ui        ? choice.ui_options
           : which == Which::Library ? choice.library_options
                                     : choice.overlay_options;
}

template <typename Which>
QString Prefix(Which which) {
    return which == Which::Ui        ? QStringLiteral("interface")
           : which == Which::Library ? QStringLiteral("library")
                                     : QStringLiteral("overlay");
}

bool DecodesAsImage(const std::filesystem::path& path, std::string& error) {
    return !ReadPackageImage(path, error).isNull();
}

// Every step of the copy; a false return leaves `error` set and the caller removes the folder.
bool WriteCopy(const QString& source_dir, const QString& target, const std::string& new_id,
               const QString& name, QString& error) {
    const QDir source(source_dir);
    QFile manifest_file(source.filePath(QStringLiteral("theme.json")));
    if (!manifest_file.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("cannot read %1: %2").arg(manifest_file.fileName(), manifest_file.errorString());
        return false;
    }
    auto manifest = nlohmann::ordered_json::parse(manifest_file.readAll().toStdString(), nullptr, false);
    if (manifest.is_discarded() || !manifest.is_object()) {
        error = QStringLiteral("%1 is not a JSON object").arg(manifest_file.fileName());
        return false;
    }
    manifest["id"] = new_id;
    manifest["name"] = name.toStdString();
    const QDir out(target);
    // Links are not followed: a package's files are its own (a resource a link stood for makes the
    // copy fail the load check below, with the reason).
    QDirIterator it(source_dir, QDir::Files | QDir::NoSymLinks | QDir::Hidden,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString file = it.next();
        const QString relative = source.relativeFilePath(file);
        if (relative == QStringLiteral("theme.json")) {
            continue;
        }
        const QString destination = out.filePath(relative);
        if (!out.mkpath(QFileInfo(destination).path()) || !QFile::copy(file, destination)) {
            error = QStringLiteral("cannot copy %1").arg(relative);
            return false;
        }
        // Files from the resources come read-only.
        QFile::setPermissions(destination, QFile::permissions(destination) | QFileDevice::WriteOwner);
    }
    QFile written(out.filePath(QStringLiteral("theme.json")));
    const QByteArray bytes = QByteArray::fromStdString(manifest.dump(2) + "\n");
    if (!written.open(QIODevice::WriteOnly) || written.write(bytes) != bytes.size() ||
        !written.flush()) {
        error = QStringLiteral("cannot write theme.json: %1").arg(written.errorString());
        return false;
    }
    written.close();
    auto loaded = LoadPackage(PathFromUtf8(target.toStdString()), &DecodesAsImage);
    if (const auto* problem = std::get_if<PackageProblem>(&loaded)) {
        error = QStringLiteral("the copy does not load (%1): %2")
                    .arg(QString::fromStdString(problem->json_path),
                         QString::fromStdString(problem->message));
        return false;
    }
    return true;
}

} // namespace

std::variant<std::string, QString> CreateEditableCopy(const QString& source_dir,
                                                      const std::string& source_id,
                                                      const QString& name,
                                                      const std::vector<Manifest>& listed,
                                                      const std::filesystem::path& themes_dir) {
    std::error_code ec;
    std::filesystem::create_directories(themes_dir, ec);
    if (ec) {
        return QStringLiteral("cannot create %1: %2")
            .arg(QString::fromStdString(Utf8FromPath(themes_dir)), QString::fromStdString(ec.message()));
    }
    std::string new_id;
    for (int n = 1;; ++n) {
        new_id = source_id + "-copy" + (n == 1 ? std::string{} : "-" + std::to_string(n));
        const bool listed_id = std::ranges::find(listed, new_id, &Manifest::id) != listed.end();
        if (!listed_id && !std::filesystem::exists(themes_dir / PathFromUtf8(new_id), ec) && !ec) {
            break;
        }
        if (ec) {
            return QString::fromStdString(ec.message());
        }
    }
    const auto final_dir = themes_dir / PathFromUtf8(new_id);
    // A dot folder: an interrupted copy is easy to tell apart (the catalog reports it, never hides it).
    const auto temp_dir =
        themes_dir / PathFromUtf8("." + new_id + ".partial-" +
                                  std::to_string(QRandomGenerator::global()->generate()));
    const QString temp = QString::fromStdString(Utf8FromPath(temp_dir));
    QString error;
    if (!QDir().mkpath(temp)) {
        error = QStringLiteral("cannot create %1").arg(temp);
    } else if (WriteCopy(source_dir, temp, new_id, name, error)) {
        std::filesystem::rename(temp_dir, final_dir, ec);
        if (!ec) {
            LOG_INFO(Frontend, "Theme '{}' copied to '{}' at {}", source_id, new_id,
                     Utf8FromPath(final_dir));
            return new_id;
        }
        error = QStringLiteral("cannot rename the copy: %1").arg(QString::fromStdString(ec.message()));
    }
    if (QDir(temp).exists() && !QDir(temp).removeRecursively()) {
        LOG_ERROR(Frontend, "Unfinished theme copy left at {}", temp.toStdString());
    }
    LOG_ERROR(Frontend, "Theme '{}' not copied: {}", source_id, error.toStdString());
    return error;
}

AppearancePicker::AppearancePicker(Context context_, QWidget* parent)
    : QWidget(parent), packages(std::move(context_.packages.manifests)),
      external_roots(std::move(context_.packages.external_roots)), context(std::move(context_)),
      applied(context.current), form(new QFormLayout(this)) {
    form->setContentsMargins(0, 0, 0, 0);
    form->setVerticalSpacing(8);
    form->setHorizontalSpacing(12);
    recovery = new QLabel(context.recovery_note, this);
    recovery->setObjectName(QStringLiteral("appearanceRecovery"));
    recovery->setProperty("themeNotice", QStringLiteral("warning"));
    recovery->setWordWrap(true);
    recovery->setVisible(!context.recovery_note.isEmpty());
    form->addRow(recovery);

    unified_label = new QLabel(this);
    unified_combo = new QComboBox(this);
    unified_combo->setObjectName(QStringLiteral("unifiedTheme"));
    form->addRow(unified_label, unified_combo);

    customize_layers = new QCheckBox(this);
    customize_layers->setObjectName(QStringLiteral("customizeLayers"));
    form->addRow(QString{}, customize_layers);

    library_row.which = Which::Library;
    overlay_row.which = Which::Overlay;
    for (auto* row : Rows()) {
        auto* divider = new QFrame(this);
        divider->setFrameShape(QFrame::HLine);
        divider->setFrameShadow(QFrame::Sunken);
        row->divider = divider;
        form->addRow(divider);
        const QString prefix = Prefix(row->which);
        row->label = new QLabel(this);
        row->package = new QComboBox(this);
        row->package->setObjectName(prefix + QStringLiteral("Theme"));
        row->actions = new QWidget(this);
        auto* buttons = new QHBoxLayout(row->actions);
        buttons->setContentsMargins(0, 0, 0, 0);
        buttons->setSpacing(6);
        row->copy = new QPushButton(row->actions);
        row->copy->setObjectName(prefix + QStringLiteral("Copy"));
        row->open_folder = new QPushButton(row->actions);
        row->open_folder->setObjectName(prefix + QStringLiteral("OpenFolder"));
        buttons->addWidget(row->copy);
        buttons->addWidget(row->open_folder);
        buttons->addStretch();
        form->addRow(row->label, row->package);
        form->addRow(QString{}, row->actions);
        FillPackages(*row, IdOf(row->which, applied));
        RebuildGroups(*row);
        connect(row->package, &QComboBox::currentIndexChanged, this, [this, row] {
            RebuildGroups(*row);
            UpdateButtons(*row);
            if (row->which == Which::Ui) {
                TakeJoinedLayers();
            }
            FillUnified();
            SyncRowVisibility();
            ApplyPicked();
        });
        connect(row->copy, &QPushButton::clicked, this, [this, row] { CreateCopy(*row); });
        connect(row->open_folder, &QPushButton::clicked, this, [this, row] { OpenFolder(*row); });
    }
    FillUnified();
    customize_layers->setChecked(IsMixed());
    SyncRowVisibility();
    connect(unified_combo, &QComboBox::currentIndexChanged, this, [this] {
        const std::string id = CurrentId(unified_combo);
        if (!id.empty()) {
            ApplyUnified(id);
        }
    });
    connect(customize_layers, &QCheckBox::toggled, this, [this] { SyncRowVisibility(); });

    if (context.reload) {
        auto* footer = new QWidget(this);
        auto* footer_layout = new QHBoxLayout(footer);
        footer_layout->setContentsMargins(0, 4, 0, 0);
        reload_button = new QPushButton(footer);
        reload_button->setObjectName(QStringLiteral("appearanceReload"));
        connect(reload_button, &QPushButton::clicked, this, [this] { ReloadCatalog(); });
        footer_layout->addWidget(reload_button);
        footer_layout->addStretch();
        form->addRow(QString{}, footer);
    }
    status = new QLabel(this);
    status->setObjectName(QStringLiteral("appearanceStatus"));
    status->setProperty("themeNotice", QStringLiteral("info"));
    status->setWordWrap(true);
    status->hide();
    form->addRow(status);
    Retranslate();
}

// Nothing is pending when the picker goes: every change was applied and saved as it was made.
AppearancePicker::~AppearancePicker() = default;

QString AppearancePicker::LayerRecoveryNote(const ApplyProblem& problem,
                                            const std::vector<PackageProblem>& skipped) {
    QString reason = QString::fromStdString(problem.message);
    if (const auto it = std::ranges::find(skipped, problem.package, &PackageProblem::package);
        it != skipped.end()) {
        reason = QStringLiteral("%1 %2").arg(QString::fromStdString(it->json_path),
                                             QString::fromStdString(it->message));
    }
    return tr("The saved theme \"%1\" was not applied (%2); using Classic.")
        .arg(QString::fromStdString(problem.package), reason);
}

void AppearancePicker::ShowStatus(const QString& text, bool is_error) {
    const QString kind = is_error ? QStringLiteral("warning") : QStringLiteral("info");
    if (status->property("themeNotice").toString() != kind) {
        status->setProperty("themeNotice", kind);
        status->style()->unpolish(status);
        status->style()->polish(status);
    }
    status->setText(text);
    status->setVisible(!text.isEmpty());
}

void AppearancePicker::UpdateButtons(Row& row) {
    const std::string id = CurrentId(row.package);
    const bool external = external_roots.contains(id);
    row.copy->setEnabled(!id.empty());
    row.open_folder->setEnabled(external);
    row.open_folder->setToolTip(external ? QString::fromStdString(Utf8FromPath(external_roots.at(id)))
                                         : tr("Built-in themes have no folder; create an editable copy to get one."));
}

void AppearancePicker::CreateCopy(Row& row) {
    const std::string id = CurrentId(row.package);
    const auto manifest = std::ranges::find(packages, id, &Manifest::id);
    if (manifest == packages.end()) {
        ShowStatus(tr("No theme is selected to copy."));
        return;
    }
    const auto root = external_roots.find(id);
    const QString source = root != external_roots.end()
                               ? QString::fromStdString(Utf8FromPath(root->second))
                               : QStringLiteral(":/themes/%1").arg(QString::fromStdString(id));
    auto result = CreateEditableCopy(source, id, tr("%1 (copy)").arg(Text(manifest->name, id)), packages,
                                     context.themes_dir);
    if (const auto* error = std::get_if<QString>(&result)) {
        ShowStatus(tr("The copy of \"%1\" was not created: %2").arg(QString::fromStdString(id), *error));
        return;
    }
    const std::string new_id = std::get<std::string>(result);
    if (!context.reload) {
        ShowStatus(tr("Copy \"%1\" created; it is listed after a theme reload.")
                       .arg(QString::fromStdString(new_id)));
        return;
    }
    auto reloaded = context.reload();
    packages = std::move(reloaded.manifests);
    external_roots = std::move(reloaded.external_roots);
    std::array<std::string, 3> shown;
    for (std::size_t i = 0; i < shown.size(); ++i) {
        shown[i] = CurrentId(Rows()[i]->package);
    }
    for (std::size_t i = 0; i < shown.size(); ++i) {
        Row* each = Rows()[i];
        // The copy is selected where its source was; the other rows keep what they showed.
        const bool here = each == &row || shown[i] == id;
        FillPackages(*each, here ? new_id : shown[i]);
        RebuildGroups(*each);
        UpdateButtons(*each);
    }
    if (CurrentId(row.package) != new_id) {
        ShowStatus(tr("Copy \"%1\" created, but the reloaded catalog does not list it (see the log).")
                       .arg(QString::fromStdString(new_id)));
        return;
    }
    ShowStatus(tr("Copy \"%1\" created.").arg(QString::fromStdString(new_id)));
    // Selected like any pick: it applies at once.
    ApplyPicked();
}

void AppearancePicker::OpenFolder(const Row& row) {
    const auto root = external_roots.find(CurrentId(row.package));
    if (root == external_roots.end()) {
        ShowStatus(tr("Built-in themes have no folder."));
        return;
    }
    const QUrl url = QUrl::fromLocalFile(QString::fromStdString(Utf8FromPath(root->second)));
    const bool opened = context.open_url ? context.open_url(url) : QDesktopServices::openUrl(url);
    if (!opened) {
        LOG_WARNING(Frontend, "Theme folder not opened: {}", Utf8FromPath(root->second));
        ShowStatus(tr("The folder %1 could not be opened.").arg(url.toLocalFile()));
    }
}

std::optional<std::vector<AppearancePicker::GroupView>> AppearancePicker::GroupsOf(
    const Row& row, const std::string& package_id) const {
    const auto it = std::ranges::find(packages, package_id, &Manifest::id);
    if (it == packages.end()) {
        return std::nullopt;
    }
    std::vector<GroupView> out;
    const auto add = [&out](const auto& groups) {
        for (const auto& group : groups) {
            GroupView view{group.id, group.name, group.default_choice, {}};
            for (const auto& choice : group.choices) {
                view.choices.emplace_back(choice.id, choice.name);
            }
            out.push_back(std::move(view));
        }
    };
    if (row.which == Which::Overlay) {
        if (!it->overlay) {
            return std::nullopt;
        }
        add(it->overlay->options);
        return out;
    }
    const auto& layer = row.which == Which::Library ? it->library : it->ui;
    if (!layer) {
        return std::nullopt;
    }
    add(layer->options);
    return out;
}

void AppearancePicker::FillPackages(Row& row, const std::string& selected) {
    const QSignalBlocker blocker(row.package);
    row.package->clear();
    for (const auto& manifest : packages) {
        if (GroupsOf(row, manifest.id)) {
            row.package->addItem(Text(manifest.name, manifest.id), QString::fromStdString(manifest.id));
        }
    }
    const int index = row.package->findData(QString::fromStdString(selected));
    if (index < 0) {
        // The host applied it, so it is listed; anything else is a defect worth a line.
        LOG_WARNING(Frontend, "Theme '{}' is not in the catalog; the picker shows '{}'", selected,
                    CurrentId(row.package));
        return;
    }
    row.package->setCurrentIndex(index);
}

void AppearancePicker::RebuildGroups(Row& row) {
    for (const auto& [id, combo] : row.groups) {
        // Deferred: a failed apply rebuilds the rows from inside the changed combo's own signal.
        const auto taken = form->takeRow(combo);
        for (auto* item : {taken.labelItem, taken.fieldItem}) {
            if (item != nullptr) {
                if (auto* widget = item->widget()) {
                    widget->hide();
                    widget->deleteLater();
                }
                delete item;
            }
        }
    }
    row.groups.clear();
    const std::string package_id = CurrentId(row.package);
    const auto groups = GroupsOf(row, package_id);
    if (!groups) {
        return;
    }
    // The applied values while the applied package stays chosen; a newly chosen package starts on
    // its defaults.
    const auto& applied_id = IdOf(row.which, applied);
    const auto& applied_options = OptionsOf(row.which, applied);
    int position = 0;
    QFormLayout::ItemRole role{};
    form->getWidgetPosition(row.actions, &position, &role);
    for (const auto& group : *groups) {
        auto* combo = new QComboBox(this);
        combo->setObjectName(QStringLiteral("%1Option:%2")
                                 .arg(Prefix(row.which), QString::fromStdString(group.id)));
        for (const auto& [choice_id, choice_name] : group.choices) {
            combo->addItem(Text(choice_name, choice_id), QString::fromStdString(choice_id));
        }
        std::string wanted = group.default_choice;
        if (package_id == applied_id) {
            if (const auto it = applied_options.find(group.id);
                it != applied_options.end() && HasChoice(group, it->second)) {
                wanted = it->second;
            }
        }
        combo->setCurrentIndex(std::max(0, combo->findData(QString::fromStdString(wanted))));
        form->insertRow(++position, Text(group.name, group.id), combo);
        row.groups.emplace_back(group.id, combo);
        // Connected after the initial selection, so building the rows applies nothing.
        connect(combo, &QComboBox::currentIndexChanged, this, [this, &row, group_id = group.id, combo] {
            SyncOptionAcrossLayers(row, group_id, CurrentId(combo));
            ApplyPicked();
        });
    }
}

bool AppearancePicker::IsMixed() const {
    const std::string ui_id = CurrentId(ui_row.package);
    const std::string lib_id = CurrentId(library_row.package);
    if (ui_id == lib_id) {
        return false;
    }
    const auto lib_pkg = std::ranges::find(packages, lib_id, &Manifest::id);
    if (lib_pkg != packages.end() && !lib_pkg->ui) {
        return false; // Library-only package paired with any window interface is not a custom mix.
    }
    return true;
}

void AppearancePicker::FillUnified() {
    if (unified_combo == nullptr) {
        return;
    }
    const QSignalBlocker blocker(unified_combo);
    unified_combo->clear();
    for (const auto& manifest : packages) {
        if (manifest.ui || manifest.library) {
            unified_combo->addItem(Text(manifest.name, manifest.id), QString::fromStdString(manifest.id));
        }
    }
    const std::string ui_id = CurrentId(ui_row.package);
    const std::string lib_id = CurrentId(library_row.package);
    std::string active_id;
    if (ui_id == lib_id) {
        active_id = ui_id;
    } else if (const auto lib_pkg = std::ranges::find(packages, lib_id, &Manifest::id);
               lib_pkg != packages.end() && !lib_pkg->ui) {
        active_id = lib_id;
    }
    if (!active_id.empty()) {
        const int idx = unified_combo->findData(QString::fromStdString(active_id));
        if (idx >= 0) {
            unified_combo->setCurrentIndex(idx);
            return;
        }
    }
    unified_combo->addItem(tr("Custom mix"), QString{});
    unified_combo->setCurrentIndex(unified_combo->count() - 1);
}

void AppearancePicker::ApplyUnified(const std::string& package_id) {
    const auto pick = PickPackage(Choice(), package_id, packages);
    for (const auto& [changed, row] : {std::pair{pick.ui, &ui_row}, std::pair{pick.library, &library_row},
                                       std::pair{pick.overlay, &overlay_row}}) {
        if (!changed) {
            continue;
        }
        FillPackages(*row, package_id);
        RebuildGroups(*row);
        UpdateButtons(*row);
    }
    FillUnified();
    SyncRowVisibility();
    ApplyPicked();
}

void AppearancePicker::SyncOptionAcrossLayers(const Row& source, const std::string& group_id,
                                              const std::string& option_id) {
    const std::string pkg_id = CurrentId(source.package);
    if (pkg_id.empty()) {
        return;
    }
    for (auto* row : Rows()) {
        if (row == &source || CurrentId(row->package) != pkg_id) {
            continue;
        }
        for (const auto& [gid, combo] : row->groups) {
            if (gid != group_id) {
                continue;
            }
            const int idx = combo->findData(QString::fromStdString(option_id));
            if (idx >= 0 && combo->currentIndex() != idx) {
                const QSignalBlocker blocker(combo);
                combo->setCurrentIndex(idx);
            }
        }
    }
}

void AppearancePicker::SyncRowVisibility() {
    if (customize_layers == nullptr) {
        return;
    }
    const bool expanded = customize_layers->isChecked();
    std::vector<std::string> seen_groups;
    for (auto* row : Rows()) {
        const bool is_overlay = row->which == Which::Overlay;
        const bool show_header = expanded || is_overlay;
        if (row->divider != nullptr) {
            row->divider->setVisible(show_header);
        }
        row->label->setVisible(show_header);
        row->package->setVisible(show_header);
        row->actions->setVisible(expanded);
        const std::string pkg_id = CurrentId(row->package);
        for (const auto& [gid, combo] : row->groups) {
            bool show_group = expanded || is_overlay;
            if (!show_group) {
                const std::string key = pkg_id + ":" + gid;
                if (std::ranges::find(seen_groups, key) == seen_groups.end()) {
                    seen_groups.push_back(key);
                    show_group = true;
                }
            }
            combo->setVisible(show_group);
            if (auto* lbl = form->labelForField(combo)) {
                lbl->setVisible(show_group);
            }
        }
    }
}

ThemeChoice AppearancePicker::Choice() const {
    ThemeChoice choice;
    for (const Row* row : {&ui_row, &library_row, &overlay_row}) {
        if (row->which == Which::Overlay && row->package->count() == 0) {
            // No listed package has an overlay layer (a catalog without the built-ins): the picker
            // leaves the overlay as it was applied.
            choice.overlay_id = applied.overlay_id;
            choice.overlay_variant = applied.overlay_variant;
            choice.overlay_options = applied.overlay_options;
            continue;
        }
        auto& id = IdOf(row->which, choice);
        id = CurrentId(row->package);
        VariantOf(row->which, choice) =
            id == IdOf(row->which, applied) ? VariantOf(row->which, applied) : std::string{};
        auto& options = OptionsOf(row->which, choice);
        options.clear();
        for (const auto& [group, combo] : row->groups) {
            options[group] = CurrentId(combo);
        }
    }
    return choice;
}

ThemeChoice AppearancePicker::Normalized(ThemeChoice choice) const {
    for (const Row* row : {&ui_row, &library_row, &overlay_row}) {
        auto& options = OptionsOf(row->which, choice);
        std::map<std::string, std::string> out;
        if (const auto groups = GroupsOf(*row, IdOf(row->which, choice))) {
            for (const auto& group : *groups) {
                const auto it = options.find(group.id);
                out[group.id] = it != options.end() && HasChoice(group, it->second)
                                    ? it->second
                                    : group.default_choice;
            }
        } else if (row->which == Which::Overlay) {
            // Not listed: compared as saved, like the overlay Choice() keeps.
            continue;
        }
        options = std::move(out);
    }
    return choice;
}

std::optional<QString> AppearancePicker::Apply() {
    const ThemeChoice picked = Choice();
    if (Normalized(picked) == Normalized(applied)) {
        return std::nullopt;
    }
    if (!context.apply) {
        return tr("The theme cannot be applied from here.");
    }
    if (auto problem = context.apply(picked)) {
        // The host is back on the applied choice; the combos follow it.
        for (auto* row : Rows()) {
            FillPackages(*row, IdOf(row->which, applied));
            RebuildGroups(*row);
            UpdateButtons(*row);
        }
        FillUnified();
        SyncRowVisibility();
        return problem;
    }
    applied = picked;
    FillUnified();
    SyncRowVisibility();
    ShowStatus({});
    return std::nullopt;
}

void AppearancePicker::TakeJoinedLayers() {
    const auto pick = PickInterface(Choice(), CurrentId(ui_row.package), packages);
    for (const auto& [joined, row] : {std::pair{pick.library, &library_row}, std::pair{pick.overlay, &overlay_row}}) {
        if (!joined || CurrentId(row->package) == pick.choice.ui_id) {
            continue;
        }
        FillPackages(*row, pick.choice.ui_id);
        RebuildGroups(*row);
        UpdateButtons(*row);
    }
    if (const auto note = JoinedLayersNote(pick); !note.empty()) {
        LOG_INFO(Frontend, "{}", note);
    }
}

void AppearancePicker::ReloadCatalog() {
    if (!context.reload) {
        return;
    }
    auto reloaded = context.reload();
    packages = std::move(reloaded.manifests);
    external_roots = std::move(reloaded.external_roots);
    for (auto* row : Rows()) {
        const std::string selected = CurrentId(row->package);
        FillPackages(*row, selected.empty() ? IdOf(row->which, applied) : selected);
        RebuildGroups(*row);
        UpdateButtons(*row);
    }
    FillUnified();
    SyncRowVisibility();
    ShowStatus(tr("Themes reloaded (%1 packages).").arg(packages.size()));
}

void AppearancePicker::ApplyPicked() {
    if (auto problem = Apply()) {
        ShowStatus(*problem, true);
    }
}

void AppearancePicker::Retranslate() {
    if (unified_label != nullptr) {
        unified_label->setText(tr("Theme:"));
    }
    if (customize_layers != nullptr) {
        customize_layers->setText(tr("Customize layers separately"));
    }
    ui_row.label->setText(tr("Interface theme:"));
    library_row.label->setText(tr("Library theme:"));
    overlay_row.label->setText(tr("Overlay theme:"));
    for (auto* row : Rows()) {
        row->copy->setText(tr("Create editable copy"));
        row->open_folder->setText(tr("Open folder"));
        UpdateButtons(*row);
    }
    if (reload_button != nullptr) {
        reload_button->setText(tr("Reload themes"));
        reload_button->setToolTip(tr("Reload theme packages from disk without closing this dialog."));
    }
    FillUnified();
}

void AppearancePicker::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        Retranslate();
    }
    QWidget::changeEvent(event);
}

} // namespace DesktopTheme
