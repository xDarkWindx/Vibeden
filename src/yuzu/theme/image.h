// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <filesystem>
#include <string>

#include <QImage>
#include <QString>

namespace DesktopTheme {

// Reads a package image that the package validation already accepted. The decoder is chosen by the
// file extension and never by the content, so a ".png" that holds another format (an svg with
// external references, say) is refused instead of reaching a different decoder. On failure the
// image is null and `error` says why.
[[nodiscard]] QImage ReadPackageImage(const std::filesystem::path& canonical_file,
                                      std::string& error);

// The first bytes of a font file in the Qt resources (FontHeadReader of package.h): built-in packages
// validate their font files with it (8.6 item 6).
bool ReadResourceHead(const std::filesystem::path& resource, std::string& head, std::string& error);

// A filesystem path as a QString without the ANSI detour of path::string() on Windows.
[[nodiscard]] inline QString QStringFromPath(const std::filesystem::path& path) {
    return QString::fromStdU16String(path.u16string());
}

} // namespace DesktopTheme
