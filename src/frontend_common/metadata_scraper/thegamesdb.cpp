// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// TheGamesDB API (api.thegamesdb.net): the user's apikey on every call; each answer says what is
// left of the month's allowance in remaining_monthly_allowance.

#include <map>

#include <fmt/format.h>
#include <nlohmann/json.hpp>

#include "frontend_common/metadata_scraper/services.h"
#include "frontend_common/metadata_scraper/text.h"

namespace MetadataScraper {

namespace {

using Json = nlohmann::json;

constexpr std::string_view base_url = "https://api.thegamesdb.net";

const Json& Member(const Json& object, const char* key) {
    static const Json null_value;
    if (!object.is_object()) {
        return null_value;
    }
    const auto it = object.find(key);
    return it == object.end() ? null_value : *it;
}

std::string Text(const Json& value) {
    return value.is_string() ? value.get<std::string>() : std::string{};
}

std::vector<long long> Ids(const Json& list) {
    std::vector<long long> ids;
    if (list.is_array()) {
        for (const auto& id : list) {
            if (id.is_number_integer()) {
                ids.push_back(id.get<long long>());
            }
        }
    }
    return ids;
}

class TheGamesDb final : public ServiceClient {
public:
    TheGamesDb(Transport& transport_, std::string api_key_)
        : transport(transport_), api_key(std::move(api_key_)) {}

    Service Id() const override {
        return Service::TheGamesDb;
    }

    Step Prepare(std::string&) override {
        return {}; // the allowance is read from every answer
    }

    Step Search(const std::string& title, std::vector<GameRecord>& out) override {
        Json body;
        const auto query = fmt::format(
            "name={}&fields=players%2Cpublishers%2Cgenres%2Coverview&filter%5Bplatform%5D={}",
            UrlEncode(title), thegamesdb_switch_platform);
        if (auto step = Call("/v1.1/Games/ByGameName", query, body); step.kind != StepKind::Ok) {
            return step;
        }
        const auto& games = Member(Member(body, "data"), "games");
        if (!games.is_array()) {
            return {};
        }
        for (const auto& game : games) {
            const auto& id = Member(game, "id");
            const auto& platform = Member(game, "platform");
            if (!id.is_number_integer() ||
                (platform.is_number_integer() &&
                 platform.get<long long>() != thegamesdb_switch_platform)) {
                continue;
            }
            GameRecord record;
            record.id = std::to_string(id.get<long long>());
            record.name = Text(Member(game, "game_title"));
            if (!record.name.empty()) {
                record.names.push_back(record.name);
            }
            record.description = Text(Member(game, "overview"));
            if (auto date = Text(Member(game, "release_date")); IsReleaseDate(date)) {
                record.release_date = std::move(date);
            }
            // TheGamesDB gives the most players; the catalog shows a range.
            if (const auto& players = Member(game, "players"); players.is_number_integer()) {
                const auto most = players.get<long long>();
                if (most == 1) {
                    record.players = "1";
                } else if (most > 1) {
                    record.players = fmt::format("1-{}", most);
                }
            }
            record.developer_ids = Ids(Member(game, "developers"));
            record.publisher_ids = Ids(Member(game, "publishers"));
            record.genre_ids = Ids(Member(game, "genres"));
            out.push_back(std::move(record));
        }
        return {};
    }

    Step Complete(GameRecord& record, const Needs& needs) override {
        const auto name = [this](const char* endpoint, const char* list_key,
                                 std::map<long long, std::string>& cache, bool& loaded,
                                 const std::vector<long long>& ids, std::string& out) -> Step {
            if (ids.empty()) {
                return {};
            }
            if (!loaded) {
                Json body;
                if (auto step = Call(endpoint, {}, body); step.kind != StepKind::Ok) {
                    return step;
                }
                const auto& entries = Member(Member(body, "data"), list_key);
                if (entries.is_object()) {
                    for (const auto& entry : entries) {
                        const auto& entry_id = Member(entry, "id");
                        if (entry_id.is_number_integer()) {
                            cache[entry_id.get<long long>()] = Text(Member(entry, "name"));
                        }
                    }
                }
                loaded = true;
            }
            for (const auto id : ids) {
                const auto it = cache.find(id);
                if (it != cache.end() && !it->second.empty()) {
                    out += (out.empty() ? "" : ", ") + it->second;
                }
            }
            return {};
        };
        if (needs.developer) {
            if (auto step = name("/v1/Developers", "developers", developers, developers_loaded,
                                 record.developer_ids, record.developer);
                step.kind != StepKind::Ok) {
                return step;
            }
        }
        if (needs.publisher) {
            if (auto step = name("/v1/Publishers", "publishers", publishers, publishers_loaded,
                                 record.publisher_ids, record.publisher);
                step.kind != StepKind::Ok) {
                return step;
            }
        }
        if (needs.genre) {
            if (auto step = name("/v1/Genres", "genres", genres, genres_loaded, record.genre_ids,
                                 record.genre);
                step.kind != StepKind::Ok) {
                return step;
            }
        }
        if (!needs.art) {
            return {};
        }
        Json body;
        const auto query =
            fmt::format("games_id={}&filter%5Btype%5D=boxart%2Cscreenshot%2Cclearlogo", record.id);
        if (auto step = Call("/v1/Games/Images", query, body); step.kind != StepKind::Ok) {
            return step;
        }
        const auto& data = Member(body, "data");
        const auto base = Text(Member(Member(data, "base_url"), "original"));
        const auto& images = Member(Member(data, "images"), record.id.c_str());
        if (base.empty() || !images.is_array()) {
            return {};
        }
        for (const auto& image : images) {
            const auto type = Text(Member(image, "type"));
            const auto file = Text(Member(image, "filename"));
            if (file.empty()) {
                continue;
            }
            const char* kind = nullptr;
            if (type == "boxart" && Text(Member(image, "side")) == "front") {
                kind = "cover";
            } else if (type == "screenshot") {
                kind = "screenshot";
            } else if (type == "clearlogo") {
                kind = "logo";
            }
            if (kind != nullptr && !record.art.contains(kind)) {
                record.art[kind] = base + file;
            }
        }
        return {};
    }

    Step Download(const std::string& url, std::string& bytes) override {
        // The images come from the CDN: no key, no allowance.
        const auto response = transport.Get(url);
        if (response.status == 0) {
            return {StepKind::Failed, fmt::format("thegamesdb: no answer ({})", response.error)};
        }
        if (response.status != 200) {
            return {StepKind::Failed, fmt::format("thegamesdb: image HTTP {}", response.status)};
        }
        bytes = response.body;
        return {};
    }

private:
    Step Call(std::string_view endpoint, std::string_view query, Json& body) {
        if (remaining && *remaining <= 0) {
            return {StepKind::Stopped,
                    "thegamesdb: monthly allowance used up (remaining_monthly_allowance 0)"};
        }
        const auto url = fmt::format("{}{}?apikey={}{}{}", base_url, endpoint, UrlEncode(api_key),
                                     query.empty() ? "" : "&", query);
        const auto response = transport.Get(url);
        if (response.status == 0) {
            return {StepKind::Failed, fmt::format("thegamesdb: no answer ({})", response.error)};
        }
        if (response.status == 403) {
            return {StepKind::Stopped,
                    "thegamesdb: HTTP 403: key refused (check VIBEDEN_TGDB_APIKEY) or allowance "
                    "used up"};
        }
        if (response.status == 429) {
            return {StepKind::Stopped, "thegamesdb: HTTP 429: too many requests"};
        }
        if (response.status != 200) {
            return {StepKind::Failed, fmt::format("thegamesdb: HTTP {}", response.status)};
        }
        body = Json::parse(response.body, nullptr, false);
        if (!body.is_object()) {
            return {StepKind::Failed, fmt::format("thegamesdb: {} did not answer JSON", endpoint)};
        }
        if (const auto& left = Member(body, "remaining_monthly_allowance");
            left.is_number_integer()) {
            remaining = left.get<long long>();
        }
        return {};
    }

    Transport& transport;
    std::string api_key;
    std::optional<long long> remaining;
    std::map<long long, std::string> developers;
    std::map<long long, std::string> publishers;
    std::map<long long, std::string> genres;
    bool developers_loaded = false;
    bool publishers_loaded = false;
    bool genres_loaded = false;
};

} // namespace

std::unique_ptr<ServiceClient> MakeTheGamesDb(Transport& transport, std::string api_key) {
    return std::make_unique<TheGamesDb>(transport, std::move(api_key));
}

} // namespace MetadataScraper
