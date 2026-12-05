// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "common/common_types.h"
#include "frontend_common/metadata_scraper/transport.h"

namespace MetadataScraper {

enum class Service : u8 { ScreenScraper, TheGamesDb };
// "ss" and "tgdb": the names of --service and --pick.
[[nodiscard]] std::string_view ServiceKey(Service service);
// "screenscraper" and "thegamesdb": the names in the trace and in the "source" map.
[[nodiscard]] std::string_view ServiceName(Service service);

// One game as a service describes it. Texts are already in the reader's form; an empty text is a
// field the service did not give.
struct GameRecord {
    std::string id;                 // the service's game ID (what --pick names)
    std::string name;               // the name shown among the candidates
    std::vector<std::string> names; // every name the service has, for the match
    std::string description;
    std::string developer;
    std::string publisher;
    std::string genre;
    std::string release_date;
    std::string players;
    std::optional<double> rating;
    std::map<std::string, std::string> art; // cover, screenshot, logo -> URL
    // TheGamesDB gives developers, publishers and genres as IDs, named by Complete.
    std::vector<long long> developer_ids;
    std::vector<long long> publisher_ids;
    std::vector<long long> genre_ids;
};

// The result of one service request. Stopped is a limit (8.24 item 6): the whole run stops.
// Failed is a network error or an unexpected answer (item 7): the game in progress writes nothing.
enum class StepKind : u8 { Ok, Failed, Stopped };
struct Step {
    StepKind kind = StepKind::Ok;
    std::string message; // never holds a URL or a credential
};

// What the merged record still lacks, so a service is asked only for that.
struct Needs {
    bool developer = false;
    bool publisher = false;
    bool genre = false;
    bool art = false;
};

class ServiceClient {
public:
    virtual ~ServiceClient() = default;
    [[nodiscard]] virtual Service Id() const = 0;
    // Before the first game; `note` gets the line to print (ScreenScraper's account limits).
    [[nodiscard]] virtual Step Prepare(std::string& note) = 0;
    // Search by name, on the Switch platform only.
    [[nodiscard]] virtual Step Search(const std::string& title, std::vector<GameRecord>& out) = 0;
    // Fills what the search left out and the merge still needs.
    [[nodiscard]] virtual Step Complete(GameRecord& record, const Needs& needs) = 0;
    [[nodiscard]] virtual Step Download(const std::string& url, std::string& bytes) = 0;
};

struct ScreenScraperLogin {
    std::string dev_id;
    std::string dev_password;
    std::string user;     // optional: raises the limits and lets Prepare read them
    std::string password;
};
// `language` picks the synopsis and genre names, English after it.
[[nodiscard]] std::unique_ptr<ServiceClient> MakeScreenScraper(Transport& transport, Clock& clock,
                                                               ScreenScraperLogin login,
                                                               std::string language);
[[nodiscard]] std::unique_ptr<ServiceClient> MakeTheGamesDb(Transport& transport,
                                                            std::string api_key);

// The platform each service gives the Switch (8.24 item 3).
constexpr int screenscraper_switch_system = 225;
constexpr int thegamesdb_switch_platform = 4971;
// ScreenScraper asks for this gap between requests (8.24 item 6).
constexpr int screenscraper_pause_ms = 1200;

} // namespace MetadataScraper
