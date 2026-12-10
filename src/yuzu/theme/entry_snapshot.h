// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <optional>

#include <QByteArray>
#include <QString>

namespace DesktopTheme {

// What the presentation leaves (text, image, details) show of the selected game. GameList builds it
// from the model roles of the current entry and publishes it on every real change of the selection,
// so a leaf never holds a model index of its own. `valid` is false with no game selected (empty
// collection, a folder in the tree): the leaves then collapse and drop their art.
struct EntrySnapshot {
    bool valid = false;
    std::uint64_t program_id = 0;
    QString full_path;
    QString title;
    QString description;
    QString file_type;
    QString size_text;
    QString play_time_text;
    std::uint64_t play_seconds = 0;
    // The library's games shown by the flat views (filter and platform applied) and in all; set with
    // or without a selected game, so a count heading stays up on an empty filter.
    int shown_games = 0;
    int total_games = 0;
    int ordinal = 0; // 1-based position in the active visible order, 0 when invalid
    // The local metadata texts the text source order chose (8.16); rating as "4.5/5".
    QString developer;
    QString publisher;
    QString genre;
    QString release_date;
    QString players;
    QString rating;
    // The same rating as a number, 0 to 1, for `format: "stars"` (8.18): drawn, never reparsed.
    std::optional<double> rating_value;
    QString icon_path;        // the manual icon file of the entry, if any
    QByteArray icon_bytes;    // the encoded icon the loader gave, if any
    QString scraped_icon_path; // the scraper's icon file, if any

    // Same entry (the art of an image leaf stays while only the position or the texts change).
    [[nodiscard]] bool SameEntry(const EntrySnapshot& other) const {
        return valid == other.valid && program_id == other.program_id &&
               full_path == other.full_path;
    }
    bool operator==(const EntrySnapshot& other) const {
        return SameEntry(other) && shown_games == other.shown_games &&
               total_games == other.total_games && play_seconds == other.play_seconds &&
               title == other.title && description == other.description &&
               file_type == other.file_type && size_text == other.size_text &&
               play_time_text == other.play_time_text && ordinal == other.ordinal &&
               developer == other.developer && publisher == other.publisher &&
               genre == other.genre && release_date == other.release_date &&
               players == other.players && rating == other.rating &&
               rating_value == other.rating_value &&
               icon_path == other.icon_path && icon_bytes == other.icon_bytes &&
               scraped_icon_path == other.scraped_icon_path;
    }
};

} // namespace DesktopTheme
