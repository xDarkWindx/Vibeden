// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <filesystem>
#include <string>

#include <QImage>

namespace DesktopTheme {

// Reads a package image that the package validation already accepted. The decoder is chosen by the
// file extension and never by the content, so a ".png" that holds another format (an svg with
// external references, say) is refused instead of reaching a different decoder. On failure the
// image is null and `error` says why.
[[nodiscard]] QImage ReadPackageImage(const std::filesystem::path& canonical_file,
                                      std::string& error);

} // namespace DesktopTheme
