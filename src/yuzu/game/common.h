// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <QModelIndex>
#include <QRegularExpression>
#include <QStringList>

#include "qt_common/game_list/game_list_p.h"

namespace Yuzu {

inline bool ContainsAllWords(const QString& haystack, const QString& userinput) {
    const QStringList userinput_split = userinput.split(QLatin1Char{' '}, Qt::SkipEmptyParts);
    return std::all_of(userinput_split.begin(), userinput_split.end(), [&haystack](const QString& s) {
        return haystack.contains(s);
    });
}

// A program ID matches only a filter of at least four characters, so a short numeric title
// ("2", "10") does not list every game whose ID happens to contain the digit.
inline bool MatchesProgramId(const QString& trimmed_filter, const QString& program_id) {
    constexpr int min_id_filter_length = 4;
    if (trimmed_filter.size() < min_id_filter_length) {
        return false;
    }
    // The ID string is hexadecimal only, so any other character in the filter never matches.
    return program_id.contains(trimmed_filter, Qt::CaseInsensitive);
}

inline bool FilterMatches(const QString& filter, const QModelIndex& item) {
    if (filter.isEmpty())
        return true;

    auto const sluggify = [](const QString& s) {
        QString o(s.normalized(QString::NormalizationForm_D).toLower());
        return o.replace(QRegularExpression(QStringLiteral("[^a-z0-9\\s]")), QStringLiteral(""));
    };

    const auto norm_filter = sluggify(filter);
    const auto trimmed_filter = norm_filter.trimmed();
    const auto program_id = item.data(GameListItemPath::ProgramIdRole).toULongLong();
    // Take the file name from the raw path: sluggify drops the separators, so doing it first would
    // make every parent directory part of the name.
    const QString raw_path = item.data(GameListItemPath::FullPathRole).toString();
    const QString file_path = raw_path.mid(
        std::max(raw_path.lastIndexOf(QLatin1Char{'/'}), raw_path.lastIndexOf(QLatin1Char{'\\'})) + 1);
    const QString file_title = sluggify(item.data(GameListItemPath::TitleRole).toString());
    const QString file_program_id = QStringLiteral("%1").arg(program_id, 16, 16, QLatin1Char{'0'});
    const QString file_name = sluggify(file_path + QLatin1Char{' '} + file_title);
    return (ContainsAllWords(file_name, norm_filter)
        || ContainsAllWords(file_title, norm_filter))
        || (program_id != 0 && MatchesProgramId(trimmed_filter, file_program_id));
}

} // namespace Yuzu
