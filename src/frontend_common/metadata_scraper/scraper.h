// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <ostream>
#include <string>
#include <vector>

#include "frontend_common/metadata_scraper/transport.h"

namespace MetadataScraper {

// Exit codes of `vibeden --scrape-metadata` (8.24 items 6 to 8).
enum ExitCode : int {
    ExitWritten = 0,    // every game written (or, with --dry-run, would be)
    ExitUsage = 1,      // bad arguments or no active service: nothing was asked or written
    ExitIncomplete = 2, // the run ended; some games ambiguous, without result or failed
    ExitStopped = 3,    // a limit, or a service out before the first game: the summary says where
};

// What the command reads from the outside, so the tests run it on recorded answers.
struct Environment {
    std::filesystem::path config_dir; // library-metadata/ and media/ are under it
    Transport& transport;
    Clock& clock;
    // The environment variable `name`, or nullopt when it is not set or empty.
    std::function<std::optional<std::string>(const char* name)> variable;
};

// `args` are the command line after the program name, UTF-8; "--scrape-metadata" itself is
// skipped. Prints one line per game and a summary to `out`; credentials never reach it.
[[nodiscard]] int RunScrapeCommand(const std::vector<std::string>& args,
                                   const Environment& environment, std::ostream& out);

} // namespace MetadataScraper
