// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace DesktopTheme {

// Text in a manifest and in the logs is UTF-8. std::filesystem::path(std::string) and path::string()
// use the ANSI code page on Windows, so a profile such as C:\Users\João would be misread both ways:
// build paths from the UTF-8 text and read them back as UTF-8 only through these.
[[nodiscard]] inline std::filesystem::path PathFromUtf8(std::string_view utf8) {
    return std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size()));
}

[[nodiscard]] inline std::string Utf8FromPath(const std::filesystem::path& path) {
    const auto text = path.u8string();
    return std::string(reinterpret_cast<const char*>(text.data()), text.size());
}

} // namespace DesktopTheme
