// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/appearance_picker.h"

#include <algorithm>

#include <QComboBox>
#include <QEvent>
#include <QFormLayout>
#include <QLabel>

#include "common/logging.h"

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

} // namespace

AppearancePicker::AppearancePicker(std::vector<Manifest> packages_, ThemeChoice current,
                                   ApplyFn apply, QWidget* parent)
    : QWidget(parent), packages(std::move(packages_)), apply_fn(std::move(apply)),
      applied(std::move(current)), form(new QFormLayout(this)) {
    form->setContentsMargins(0, 0, 0, 0);
    library_row.library = true;
    for (auto* row : {&ui_row, &library_row}) {
        row->label = new QLabel(this);
        row->package = new QComboBox(this);
        row->package->setObjectName(row->library ? QStringLiteral("libraryTheme")
                                                 : QStringLiteral("interfaceTheme"));
        form->addRow(row->label, row->package);
        FillPackages(*row, row->library ? applied.library_id : applied.ui_id);
        RebuildGroups(*row);
        connect(row->package, &QComboBox::currentIndexChanged, this,
                [this, row] { RebuildGroups(*row); });
    }
    Retranslate();
}

AppearancePicker::~AppearancePicker() = default;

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
    form->getWidgetPosition(row.package, &position, &role);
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
        return std::nullopt;
    }
    if (!apply_fn) {
        return tr("The theme cannot be applied from here.");
    }
    if (auto problem = apply_fn(picked)) {
        return problem;
    }
    applied = picked;
    return std::nullopt;
}

void AppearancePicker::Retranslate() {
    ui_row.label->setText(tr("Interface theme:"));
    library_row.label->setText(tr("Library theme:"));
}

void AppearancePicker::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        Retranslate();
    }
    QWidget::changeEvent(event);
}

} // namespace DesktopTheme
