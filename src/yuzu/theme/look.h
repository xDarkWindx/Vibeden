// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <QColor>
#include <QFont>
#include <QImage>
#include <QString>

#include "yuzu/theme/manifest.h"
#include "yuzu/theme/package.h"

class QPainter;
class QRect;

namespace DesktopTheme {

struct LeafContext;

// The font files the looks of one applied UI layout name (8.6 item 1), registered with Qt once for
// that composition and released when the next one is live (or when it failed to build). A file that
// does not register is logged with its JSON path and left out, so its element keeps the layer's font.
class LookFonts {
public:
    LookFonts() = default;
    LookFonts(const LookFonts&) = delete;
    LookFonts& operator=(const LookFonts&) = delete;
    LookFonts(LookFonts&& other) noexcept;
    LookFonts& operator=(LookFonts&& other) noexcept;
    ~LookFonts();

    // Registers every file `root` names in a look, row field looks included (keys "font:<text>" of
    // `resources`).
    void Register(const Node& root, std::string_view base_path, const ResourceMap& resources,
                  const std::string& package);
    // Font text -> the family the registered file holds.
    [[nodiscard]] const std::map<std::string, QString, std::less<>>& Families() const {
        return families;
    }
    [[nodiscard]] std::size_t Count() const {
        return ids.size();
    }
    void Release();

private:
    void RegisterOne(const Look& look, const std::string& path, const ResourceMap& resources,
                     const std::string& package);

    std::vector<int> ids;
    std::map<std::string, QString, std::less<>> families;
};

// The family a look names (a registered file's or the family named); empty keeps the inherited one.
[[nodiscard]] QString LookFamily(const Look& look, const LeafContext& context);

// `base` with the look's family (a registered file's or the family named) and size.
[[nodiscard]] QFont LookFont(const Look& look, const QFont& base, const LeafContext& context);

[[nodiscard]] std::optional<QColor> LookColor(const std::optional<std::string>& hex);

// The decoded image of a look frame or a package image, only from the package's validated files;
// null (and a note with `path`) when it is not there or does not decode.
[[nodiscard]] QImage LookImage(const std::string& relative, const LeafContext& context,
                               const std::string& path, std::vector<std::string>& notes);

// Nine-slice drawing in logical pixels: corners as they are, edges and middle stretched.
void PaintNineSlice(QPainter& painter, const QRect& target, const QImage& image,
                    const std::array<int, 4>& slice);

// The sheet of an `actions` group's buttons: frame, pressed frame, colors and padding. The frames are
// the validated files (a ":/" resource or a canonical path).
[[nodiscard]] QString ActionsLookSheet(const Look& look, const LeafContext& context);

} // namespace DesktopTheme
