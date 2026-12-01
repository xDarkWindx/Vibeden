// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <chrono>
#include <string>

namespace MetadataScraper {

// One HTTPS GET. `status` is the HTTP status, or 0 when no response came (`error` says why, and
// never carries the URL: the URL holds the user's credentials).
struct HttpResponse {
    int status = 0;
    std::string body;
    std::string error;
};

// The scraper reaches the services only through this, so the core runs on recorded responses in
// the tests and the build's HTTPS client in the app. One request at a time (8.24 item 6).
class Transport {
public:
    virtual ~Transport() = default;
    [[nodiscard]] virtual HttpResponse Get(const std::string& url) = 0;
};

// The clock the ScreenScraper pacing reads and waits on; the tests advance it without sleeping.
class Clock {
public:
    virtual ~Clock() = default;
    [[nodiscard]] virtual std::chrono::steady_clock::time_point Now() = 0;
    virtual void SleepFor(std::chrono::milliseconds duration) = 0;
};

} // namespace MetadataScraper
