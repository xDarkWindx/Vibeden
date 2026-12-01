// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "frontend_common/metadata_scraper/https_transport.h"

#include <string_view>
#include <thread>

#include <fmt/format.h>

// The project's wrapper defines CPPHTTPLIB_OPENSSL_SUPPORT before httplib.h; including
// <httplib.h> directly would give this file another definition of the same classes (ODR).
#include "common/httplib.h"

#ifdef YUZU_BUNDLED_OPENSSL
#include <openssl/cert.h>
#endif

namespace MetadataScraper {

namespace {

class HttpsTransport final : public Transport {
public:
    HttpResponse Get(const std::string& url) override {
        constexpr std::string_view scheme = "https://";
        // Only HTTPS: the query carries the user's credentials.
        if (!url.starts_with(scheme)) {
            return {0, {}, "refused: not an HTTPS address"};
        }
        const auto path_start = url.find('/', scheme.size());
        const std::string host = url.substr(0, path_start);
        const std::string path = path_start == std::string::npos ? "/" : url.substr(path_start);
        try {
            httplib::Client client(host);
            client.set_connection_timeout(std::chrono::seconds(15));
            client.set_read_timeout(std::chrono::seconds(30));
            client.set_write_timeout(std::chrono::seconds(15));
            // No redirects: following one could resend the query, credentials included, to another
            // host or over plain HTTP. Neither API redirects today; a 3xx is reported, not followed.
            client.set_follow_location(false);
#ifdef YUZU_BUNDLED_OPENSSL
            client.load_ca_cert_store(kCert, sizeof(kCert));
#endif
            const auto result = client.Get(path);
            if (!result) {
                // httplib's error names the failure kind only, never the request.
                return {0, {}, httplib::to_string(result.error())};
            }
            if (result->status >= 300 && result->status < 400) {
                return {0, {}, fmt::format("refused: redirect (HTTP {}) not followed", result->status)};
            }
            return {result->status, result->body, {}};
        } catch (const std::exception& e) {
            return {0, {}, fmt::format("transport exception: {}", e.what())};
        }
    }
};

class SystemClock final : public Clock {
public:
    std::chrono::steady_clock::time_point Now() override {
        return std::chrono::steady_clock::now();
    }
    void SleepFor(std::chrono::milliseconds duration) override {
        std::this_thread::sleep_for(duration);
    }
};

} // namespace

std::unique_ptr<Transport> MakeHttpsTransport() {
    return std::make_unique<HttpsTransport>();
}

std::unique_ptr<Clock> MakeSystemClock() {
    return std::make_unique<SystemClock>();
}

} // namespace MetadataScraper
