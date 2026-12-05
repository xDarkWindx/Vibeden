// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// ScreenScraper API v2 (api.screenscraper.fr/api2): every call carries devid, devpassword and
// softname (the user's developer credential, 8.24 credentials note), the account is optional.

#include <array>
#include <charconv>
#include <span>

#include <fmt/format.h>
#include <nlohmann/json.hpp>

#include "frontend_common/metadata_scraper/services.h"
#include "frontend_common/metadata_scraper/text.h"

namespace MetadataScraper {

namespace {

using Json = nlohmann::json;

constexpr std::string_view base_url = "https://api.screenscraper.fr/api2/";
constexpr std::string_view soft_name = "Vibeden";
// Regions tried in this order for names, dates and media; any other region after them.
constexpr std::array<std::string_view, 5> region_order{"wor", "us", "eu", "ss", "jp"};

// ScreenScraper sends numbers as strings, and sometimes as numbers.
std::string Text(const Json& value) {
    if (value.is_string()) {
        return value.get<std::string>();
    }
    if (value.is_number_integer()) {
        return std::to_string(value.get<long long>());
    }
    return {};
}

// `object[key]`, or null when `object` is not an object or has no such key: an answer of the wrong
// shape reads as missing fields, never as an exception.
const Json& Member(const Json& object, const char* key) {
    static const Json null_value;
    if (!object.is_object()) {
        return null_value;
    }
    const auto it = object.find(key);
    return it == object.end() ? null_value : *it;
}

std::string Field(const Json& object, const char* key) {
    if (!object.is_object()) {
        return {};
    }
    const auto it = object.find(key);
    return it == object.end() ? std::string{} : Text(*it);
}

std::optional<long long> Number(const std::string& text) {
    long long value = 0;
    const auto* end = text.data() + text.size();
    const auto [ptr, ec] = std::from_chars(text.data(), end, value);
    if (ec != std::errc{} || ptr != end) {
        return std::nullopt;
    }
    return value;
}

// The entry of `list` whose `key` comes first in `order`, else the first entry.
const Json* Preferred(const Json& list, const char* key, std::span<const std::string_view> order) {
    if (!list.is_array() || list.empty()) {
        return nullptr;
    }
    for (const auto wanted : order) {
        for (const auto& entry : list) {
            if (Field(entry, key) == wanted) {
                return &entry;
            }
        }
    }
    return &list.front();
}

// The text of `list` in `language`, then English; empty when neither is there.
std::string InLanguage(const Json& list, const std::string& language) {
    if (!list.is_array()) {
        return {};
    }
    for (const auto& wanted : {language, std::string("en")}) {
        for (const auto& entry : list) {
            if (Field(entry, "langue") == wanted) {
                return Field(entry, "text");
            }
        }
    }
    return {};
}

std::string_view LimitMessage(int status) {
    switch (status) {
    case 401:
        return "the API is closed to non-members for now (server load)";
    case 403:
        return "developer login refused (check VIBEDEN_SS_DEVID and VIBEDEN_SS_DEVPASSWORD)";
    case 426:
        return "this software is blacklisted or its version is obsolete";
    case 429:
        return "too many threads for this account";
    case 430:
        return "daily request quota exceeded";
    case 431:
        return "too many failed requests today";
    default:
        return {};
    }
}

class ScreenScraper final : public ServiceClient {
public:
    ScreenScraper(Transport& transport_, Clock& clock_, ScreenScraperLogin login_,
                  std::string language_)
        : transport(transport_), clock(clock_), login(std::move(login_)),
          language(std::move(language_)) {}

    Service Id() const override {
        return Service::ScreenScraper;
    }

    Step Prepare(std::string& note) override {
        if (login.user.empty()) {
            note = "screenscraper: no account (VIBEDEN_SS_USER), limits not read before the run; "
                   "the server's limit codes still stop it";
            return {};
        }
        Json body;
        if (auto step = Call("ssuserInfos.php", {}, body); step.kind != StepKind::Ok) {
            return step;
        }
        const auto& user = Member(Member(body, "response"), "ssuser");
        const auto today = Number(Field(user, "requeststoday"));
        const auto per_day = Number(Field(user, "maxrequestsperday"));
        const auto failed_today = Number(Field(user, "requestskotoday"));
        const auto failed_per_day = Number(Field(user, "maxrequestskoperday"));
        if (!today || !per_day) {
            return {StepKind::Failed, "screenscraper: account limits missing from ssuserInfos"};
        }
        note = fmt::format("screenscraper: {} of {} requests used today", *today, *per_day);
        if (*per_day > 0 && *today >= *per_day) {
            return {StepKind::Stopped,
                    fmt::format("screenscraper: daily request quota reached ({} of {})", *today,
                                *per_day)};
        }
        if (failed_today && failed_per_day && *failed_per_day > 0 &&
            *failed_today >= *failed_per_day) {
            return {StepKind::Stopped,
                    fmt::format("screenscraper: daily failed request quota reached ({} of {})",
                                *failed_today, *failed_per_day)};
        }
        return {};
    }

    Step Search(const std::string& title, std::vector<GameRecord>& out) override {
        Json body;
        const auto query = fmt::format("&systemeid={}&recherche={}", screenscraper_switch_system,
                                       UrlEncode(title));
        if (auto step = Call("jeuRecherche.php", query, body); step.kind != StepKind::Ok) {
            return step;
        }
        const auto& games = Member(Member(body, "response"), "jeux");
        if (!games.is_array()) {
            return {};
        }
        for (const auto& game : games) {
            // An empty object stands for "nothing found"; another system is filtered again here.
            const auto id = Field(game, "id");
            const auto system = Field(Member(game, "systeme"), "id");
            if (id.empty() ||
                (!system.empty() && system != std::to_string(screenscraper_switch_system))) {
                continue;
            }
            out.push_back(Read(game, id));
        }
        return {};
    }

    Step Complete(GameRecord&, const Needs&) override {
        return {}; // the search answer already has every field and media URL
    }

    Step Download(const std::string& url, std::string& bytes) override {
        Pace();
        const auto response = transport.Get(url);
        last_request = clock.Now();
        if (auto step = Check(response); step.kind != StepKind::Ok) {
            return step;
        }
        bytes = response.body;
        return {};
    }

private:
    GameRecord Read(const Json& game, const std::string& id) const {
        GameRecord record;
        record.id = id;
        const auto& names = Member(game, "noms");
        for (const auto& entry : names) {
            if (auto name = Field(entry, "text"); !name.empty()) {
                record.names.push_back(std::move(name));
            }
        }
        if (const auto* name = Preferred(names, "region", region_order)) {
            record.name = Field(*name, "text");
        }
        record.description = InLanguage(Member(game, "synopsis"), language);
        record.developer = Field(Member(game, "developpeur"), "text");
        record.publisher = Field(Member(game, "editeur"), "text");
        std::string genres;
        for (const auto& genre : Member(game, "genres")) {
            const auto name = InLanguage(Member(genre, "noms"), language);
            if (!name.empty()) {
                genres += (genres.empty() ? "" : ", ") + name;
            }
        }
        record.genre = genres;
        if (const auto* date = Preferred(Member(game, "dates"), "region",
                                         region_order)) {
            // Only a date the 8.16 reader accepts: anything else would get the field refused.
            if (auto text = Field(*date, "text"); IsReleaseDate(text)) {
                record.release_date = std::move(text);
            }
        }
        if (auto players = Field(Member(game, "joueurs"), "text");
            players.size() <= 32) {
            record.players = std::move(players);
        }
        // The note is 0 to 20; the catalog's rating is 0 to 1.
        if (const auto note = Number(Field(Member(game, "note"), "text"));
            note && *note >= 0 && *note <= 20) {
            record.rating = static_cast<double>(*note) / 20.0;
        }
        const auto& medias = Member(game, "medias");
        constexpr std::array<std::pair<const char*, const char*>, 3> kinds{
            {{"box-2D", "cover"}, {"ss", "screenshot"}, {"wheel", "logo"}}};
        for (const auto& [type, kind] : kinds) {
            Json of_type = Json::array();
            for (const auto& media : medias) {
                if (Field(media, "type") == type && !Field(media, "url").empty()) {
                    of_type.push_back(media);
                }
            }
            if (const auto* media = Preferred(of_type, "region", region_order)) {
                // The server shrinks the image to the catalog's limit (8.24 item 4).
                auto url = Field(*media, "url");
                url += url.find('?') == std::string::npos ? '?' : '&';
                url += "maxwidth=4096&maxheight=4096";
                record.art[kind] = std::move(url);
            }
        }
        return record;
    }

    // ScreenScraper asks for one request at a time and a gap between them.
    void Pace() {
        if (!last_request) {
            return;
        }
        const auto since = std::chrono::duration_cast<std::chrono::milliseconds>(
            clock.Now() - *last_request);
        const auto pause = std::chrono::milliseconds(screenscraper_pause_ms);
        if (since < pause) {
            clock.SleepFor(pause - since);
        }
    }

    Step Check(const HttpResponse& response) const {
        if (response.status == 0) {
            return {StepKind::Failed, fmt::format("screenscraper: no answer ({})", response.error)};
        }
        if (const auto limit = LimitMessage(response.status); !limit.empty()) {
            return {StepKind::Stopped,
                    fmt::format("screenscraper: HTTP {}: {}", response.status, limit)};
        }
        if (response.status != 200) {
            return {StepKind::Failed, fmt::format("screenscraper: HTTP {}", response.status)};
        }
        return {};
    }

    Step Call(std::string_view endpoint, std::string_view extra, Json& body) {
        std::string url = fmt::format("{}{}?devid={}&devpassword={}&softname={}&output=json",
                                      base_url, endpoint, UrlEncode(login.dev_id),
                                      UrlEncode(login.dev_password), soft_name);
        if (!login.user.empty()) {
            url += fmt::format("&ssid={}&sspassword={}", UrlEncode(login.user),
                               UrlEncode(login.password));
        }
        url += extra;
        Pace();
        const auto response = transport.Get(url);
        last_request = clock.Now();
        if (auto step = Check(response); step.kind != StepKind::Ok) {
            return step;
        }
        body = Json::parse(response.body, nullptr, false);
        if (!body.is_object()) {
            return {StepKind::Failed,
                    fmt::format("screenscraper: {} did not answer JSON", endpoint)};
        }
        return {};
    }

    Transport& transport;
    Clock& clock;
    ScreenScraperLogin login;
    std::string language;
    std::optional<std::chrono::steady_clock::time_point> last_request;
};

} // namespace

std::string_view ServiceKey(Service service) {
    switch (service) {
    case Service::ScreenScraper:
        return "ss";
    case Service::TheGamesDb:
        return "tgdb";
    }
    return "unknown";
}

std::string_view ServiceName(Service service) {
    switch (service) {
    case Service::ScreenScraper:
        return "screenscraper";
    case Service::TheGamesDb:
        return "thegamesdb";
    }
    return "unknown";
}

std::unique_ptr<ServiceClient> MakeScreenScraper(Transport& transport, Clock& clock,
                                                 ScreenScraperLogin login, std::string language) {
    return std::make_unique<ScreenScraper>(transport, clock, std::move(login),
                                           std::move(language));
}

} // namespace MetadataScraper
