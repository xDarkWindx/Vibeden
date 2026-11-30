// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <filesystem>
#include <ostream>

#include "yuzu/theme/package.h"

namespace DesktopTheme {

inline constexpr int ValidateOk = 0;
inline constexpr int ValidateProblems = 1;
inline constexpr int ValidateUnreadable = 2;

// `vibeden --validate-theme <folder>`: loads the folder with LoadPackage, the loader the catalog uses
// for every external package, so the answer is the one the app would give. One line per problem,
// "file<TAB>json path<TAB>message", on `out`. Returns ValidateOk with no line, ValidateProblems when
// the package is refused, ValidateUnreadable when the folder is missing, is not a directory or the
// argument is empty (then the single line names the folder and the usage). The loader stops at the
// first refusal, so a package with several defects reports one per run. `image_validator` decodes
// the package images (null skips decoding, as in the catalog without a Qt app).
[[nodiscard]] int ValidateThemeFolder(const std::filesystem::path& folder, std::ostream& out,
                                      ImageDecodeValidator image_validator);

} // namespace DesktopTheme
