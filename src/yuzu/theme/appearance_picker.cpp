// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/appearance_picker.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <system_error>

#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QEvent>
#include <QFile>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QRandomGenerator>
#include <QUrl>
#include <nlohmann/json.hpp>

#include "common/logging.h"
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

bool HasChoice(const OptionGroup& group, const std::string& id) {
    return std::ranges::find(group.choices, id, &OptionChoice::id) != group.choices.end();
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
    recovery = new QLabel(context.recovery_note, this);
    recovery->setObjectName(QStringLiteral("appearanceRecovery"));
    recovery->setWordWrap(true);
    recovery->setVisible(!context.recovery_note.isEmpty());
    form->addRow(recovery);
    library_row.library = true;
    for (auto* row : {&ui_row, &library_row}) {
        const QString prefix = row->library ? QStringLiteral("library") : QStringLiteral("interface");
        row->label = new QLabel(this);
        row->package = new QComboBox(this);
        row->package->setObjectName(prefix + QStringLiteral("Theme"));
        row->actions = new QWidget(this);
        auto* buttons = new QHBoxLayout(row->actions);
        buttons->setContentsMargins(0, 0, 0, 0);
        row->copy = new QPushButton(row->actions);
        row->copy->setObjectName(prefix + QStringLiteral("Copy"));
        row->open_folder = new QPushButton(row->actions);
        row->open_folder->setObjectName(prefix + QStringLiteral("OpenFolder"));
        buttons->addWidget(row->copy);
        buttons->addWidget(row->open_folder);
        buttons->addStretch();
        form->addRow(row->label, row->package);
        form->addRow(QString{}, row->actions);
        FillPackages(*row, row->library ? applied.library_id : applied.ui_id);
        RebuildGroups(*row);
        connect(row->package, &QComboBox::currentIndexChanged, this, [this, row] {
            RebuildGroups(*row);
            UpdateButtons(*row);
        });
        connect(row->copy, &QPushButton::clicked, this, [this, row] { CreateCopy(*row); });
        connect(row->open_folder, &QPushButton::clicked, this, [this, row] { OpenFolder(*row); });
    }
    preview_button = new QPushButton(this);
    preview_button->setObjectName(QStringLiteral("appearancePreview"));
    connect(preview_button, &QPushButton::clicked, this, [this] { Preview(); });
    status = new QLabel(this);
    status->setObjectName(QStringLiteral("appearanceStatus"));
    status->setWordWrap(true);
    status->hide();
    form->addRow(QString{}, preview_button);
    form->addRow(status);
    Retranslate();
}

AppearancePicker::~AppearancePicker() {
    if (previewing && context.cancel) {
        LOG_INFO(Frontend, "Theme preview cancelled: the settings closed without OK or Apply");
        context.cancel();
    }
}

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

void AppearancePicker::ShowStatus(const QString& text) {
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
    const std::string other_id = CurrentId(row.library ? ui_row.package : library_row.package);
    for (auto* each : {&ui_row, &library_row}) {
        // The copy is selected where its source was; the other row keeps what it showed.
        const bool here = each == &row || other_id == id;
        FillPackages(*each, here ? new_id : CurrentId(each->package));
        RebuildGroups(*each);
        UpdateButtons(*each);
    }
    if (CurrentId(row.package) != new_id) {
        ShowStatus(tr("Copy \"%1\" created, but the reloaded catalog does not list it (see the log).")
                       .arg(QString::fromStdString(new_id)));
        return;
    }
    ShowStatus(tr("Copy \"%1\" created.").arg(QString::fromStdString(new_id)));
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

std::optional<QString> AppearancePicker::Preview() {
    if (!context.preview) {
        ShowStatus(tr("The theme cannot be previewed from here."));
        return tr("The theme cannot be previewed from here.");
    }
    if (auto problem = context.preview(Choice())) {
        ShowStatus(*problem);
        return problem;
    }
    previewing = true;
    ShowStatus(tr("Previewing: OK or Apply keeps it, closing the settings puts back the saved theme."));
    return std::nullopt;
}

const Layer* AppearancePicker::LayerOf(const Row& row, const std::string& package_id) const {
    const auto it = std::ranges::find(packages, package_id, &Manifest::id);
    if (it == packages.end()) {
        return nullptr;
    }
    const auto& layer = row.library ? it->library : it->ui;
    return layer ? &*layer : nullptr;
}

void AppearancePicker::FillPackages(Row& row, const std::string& selected) {
    const QSignalBlocker blocker(row.package);
    row.package->clear();
    for (const auto& manifest : packages) {
        if (LayerOf(row, manifest.id) != nullptr) {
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
        form->removeRow(combo);
    }
    row.groups.clear();
    const std::string package_id = CurrentId(row.package);
    const Layer* layer = LayerOf(row, package_id);
    if (layer == nullptr) {
        return;
    }
    // The applied values while the applied package stays chosen; a newly chosen package starts on
    // its defaults.
    const auto& applied_id = row.library ? applied.library_id : applied.ui_id;
    const auto& applied_options = row.library ? applied.library_options : applied.ui_options;
    int position = 0;
    QFormLayout::ItemRole role{};
    form->getWidgetPosition(row.actions, &position, &role);
    for (const auto& group : layer->options) {
        auto* combo = new QComboBox(this);
        combo->setObjectName(QStringLiteral("%1Option:%2")
                                 .arg(row.library ? QStringLiteral("library") : QStringLiteral("interface"),
                                      QString::fromStdString(group.id)));
        for (const auto& choice : group.choices) {
            combo->addItem(Text(choice.name, choice.id), QString::fromStdString(choice.id));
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
    }
}

ThemeChoice AppearancePicker::Choice() const {
    ThemeChoice choice;
    choice.ui_id = CurrentId(ui_row.package);
    choice.library_id = CurrentId(library_row.package);
    choice.ui_variant = choice.ui_id == applied.ui_id ? applied.ui_variant : std::string{};
    choice.library_variant =
        choice.library_id == applied.library_id ? applied.library_variant : std::string{};
    for (const auto& [id, combo] : ui_row.groups) {
        choice.ui_options[id] = CurrentId(combo);
    }
    for (const auto& [id, combo] : library_row.groups) {
        choice.library_options[id] = CurrentId(combo);
    }
    return choice;
}

ThemeChoice AppearancePicker::Normalized(ThemeChoice choice) const {
    const auto fill = [&](const Row& row, const std::string& id,
                          std::map<std::string, std::string>& options) {
        std::map<std::string, std::string> out;
        if (const Layer* layer = LayerOf(row, id)) {
            for (const auto& group : layer->options) {
                const auto it = options.find(group.id);
                out[group.id] = it != options.end() && HasChoice(group, it->second)
                                    ? it->second
                                    : group.default_choice;
            }
        }
        options = std::move(out);
    };
    fill(ui_row, choice.ui_id, choice.ui_options);
    fill(library_row, choice.library_id, choice.library_options);
    return choice;
}

std::optional<QString> AppearancePicker::Apply() {
    const ThemeChoice picked = Choice();
    if (Normalized(picked) == Normalized(applied)) {
        // Back on the saved choice after a preview: the preview goes, nothing is saved.
        if (previewing && context.cancel) {
            context.cancel();
        }
        previewing = false;
        return std::nullopt;
    }
    if (!context.apply) {
        return tr("The theme cannot be applied from here.");
    }
    // Either way the preview ends: committed, or cancelled by the failing apply.
    previewing = false;
    if (auto problem = context.apply(picked)) {
        return problem;
    }
    applied = picked;
    ShowStatus({});
    return std::nullopt;
}

void AppearancePicker::Retranslate() {
    ui_row.label->setText(tr("Interface theme:"));
    library_row.label->setText(tr("Library theme:"));
    for (auto* row : {&ui_row, &library_row}) {
        row->copy->setText(tr("Create editable copy"));
        row->open_folder->setText(tr("Open folder"));
        UpdateButtons(*row);
    }
    preview_button->setText(tr("Preview"));
}

void AppearancePicker::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        Retranslate();
    }
    QWidget::changeEvent(event);
}

} // namespace DesktopTheme
