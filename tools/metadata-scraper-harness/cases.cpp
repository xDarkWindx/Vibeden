// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// 8.24 (delivery 4.1a): the metadata scraper's core and command on recorded answers. No network:
// a fake transport serves the fixtures (shaped after the ScreenScraper API v2 and TheGamesDB API
// documentation) and a fake clock records the pauses.

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include "common/stb.h"
#include "frontend_common/metadata_scraper/image.h"
#include "frontend_common/metadata_scraper/metadata_writer.h"
#include "frontend_common/metadata_scraper/scraper.h"
#include "frontend_common/metadata_scraper/services.h"
#include "frontend_common/metadata_scraper/text.h"

namespace fs = std::filesystem;
using namespace MetadataScraper;

namespace {

constexpr const char* fe_id = "04007EF01F8AE000";
constexpr const char* fe_title = "Fire Emblem: Fortune's Weave";

std::string ReadFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

void WriteFile(const fs::path& path, std::string_view bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

std::string Fixture(const char* name) {
    return ReadFile(fs::path(METADATA_SCRAPER_FIXTURES) / name);
}

void Append(void* context, void* data, int size) {
    static_cast<std::string*>(context)->append(static_cast<const char*>(data),
                                               static_cast<std::size_t>(size));
}

std::string Png(int width, int height, unsigned char shade) {
    std::vector<unsigned char> pixels(static_cast<std::size_t>(width * height * 3), shade);
    std::string out;
    stbi_write_png_to_func(Append, &out, width, height, 3, pixels.data(), width * 3);
    return out;
}

std::string Jpeg(int width, int height, unsigned char shade) {
    std::vector<unsigned char> pixels(static_cast<std::size_t>(width * height * 3), shade);
    std::string out;
    stbi_write_jpg_to_func(Append, &out, width, height, 3, pixels.data(), 90);
    return out;
}

// A PNG signature and IHDR only: enough for the size check, which reads the header.
std::string PngHeader(std::uint32_t width, std::uint32_t height) {
    std::string out("\x89PNG\r\n\x1A\n\0\0\0\x0DIHDR", 16);
    for (const auto value : {width, height}) {
        for (int shift = 24; shift >= 0; shift -= 8) {
            out += static_cast<char>((value >> shift) & 0xFF);
        }
    }
    out += std::string("\x08\x02\0\0\0", 5);
    return out;
}

struct FakeTransport final : Transport {
    std::vector<std::pair<std::string, HttpResponse>> routes;
    std::function<std::optional<HttpResponse>(const std::string&)> before;
    std::vector<std::string> urls;

    void Serve(std::string needle, std::string body, int status = 200) {
        routes.insert(routes.begin(), {std::move(needle), HttpResponse{status, std::move(body), {}}});
    }

    HttpResponse Get(const std::string& url) override {
        urls.push_back(url);
        if (before) {
            if (auto response = before(url)) {
                return *response;
            }
        }
        for (const auto& [needle, response] : routes) {
            if (url.find(needle) != std::string::npos) {
                return response;
            }
        }
        return {404, "not found", {}};
    }

    int Count(std::string_view needle) const {
        int count = 0;
        for (const auto& url : urls) {
            count += url.find(needle) != std::string::npos ? 1 : 0;
        }
        return count;
    }
};

struct FakeClock final : Clock {
    std::chrono::steady_clock::time_point now{};
    std::vector<std::chrono::milliseconds> sleeps;
    std::chrono::steady_clock::time_point Now() override {
        return now;
    }
    void SleepFor(std::chrono::milliseconds duration) override {
        sleeps.push_back(duration);
        now += duration;
    }
};

const std::string cover_png = Png(4, 6, 10);
const std::string screenshot_jpg = Jpeg(16, 9, 120);
const std::string logo_png = Png(8, 2, 200);
const std::string tgdb_cover_jpg = Jpeg(10, 16, 40);
const std::string tgdb_screenshot_jpg = Jpeg(16, 10, 80);
const std::string tgdb_logo_png = Png(6, 2, 160);

struct Harness {
    fs::path root;
    FakeTransport transport;
    FakeClock clock;
    std::map<std::string, std::string> variables{
        {"VIBEDEN_SS_DEVID", "dev-ident"},
        {"VIBEDEN_SS_DEVPASSWORD", "dev-secret"},
        {"VIBEDEN_SS_USER", "player"},
        {"VIBEDEN_SS_PASSWORD", "player-secret"},
        {"VIBEDEN_TGDB_APIKEY", "tgdb-key-123"},
    };
    std::string output;

    Harness() {
        std::string pattern = (fs::temp_directory_path() / "scraper-XXXXXX").string();
        REQUIRE(mkdtemp(pattern.data()) != nullptr);
        root = pattern;
        transport.Serve("ssuserInfos.php", Fixture("ss_userinfo.json"));
        transport.Serve("jeuRecherche.php", Fixture("ss_search_fe.json"));
        transport.Serve("media=box-2D", cover_png);
        transport.Serve("media=ss(", screenshot_jpg);
        transport.Serve("media=wheel", logo_png);
        transport.Serve("/v1.1/Games/ByGameName", Fixture("tgdb_search_fe.json"));
        transport.Serve("/v1/Games/Images", Fixture("tgdb_images.json"));
        transport.Serve("/v1/Developers", Fixture("tgdb_developers.json"));
        transport.Serve("/v1/Publishers", Fixture("tgdb_publishers.json"));
        transport.Serve("/v1/Genres", Fixture("tgdb_genres.json"));
        transport.Serve("original/boxart/front/", tgdb_cover_jpg);
        transport.Serve("original/screenshots/", tgdb_screenshot_jpg);
        transport.Serve("original/clearlogo/", tgdb_logo_png);
    }
    ~Harness() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }

    int Run(std::vector<std::string> args) {
        args.insert(args.begin(), "--scrape-metadata");
        const Environment environment{root, transport, clock, [this](const char* name) {
                                          const auto it = variables.find(name);
                                          return it == variables.end()
                                                     ? std::nullopt
                                                     : std::optional<std::string>(it->second);
                                      }};
        std::ostringstream out;
        const int code = RunScrapeCommand(args, environment, out);
        output = out.str();
        return code;
    }

    int RunFe(std::vector<std::string> extra = {}) {
        std::vector<std::string> args{"--id", fe_id, "--title", fe_title};
        args.insert(args.end(), extra.begin(), extra.end());
        return Run(std::move(args));
    }

    fs::path MetadataPath(const char* id = fe_id) const {
        return root / "library-metadata" / id / "scraped" / "metadata.json";
    }
    fs::path Media(const char* name, const char* id = fe_id) const {
        return root / "media" / id / "scraped" / name;
    }
    nlohmann::json Metadata(const char* id = fe_id) const {
        return nlohmann::json::parse(ReadFile(MetadataPath(id)));
    }
    bool Says(std::string_view text) const {
        return output.find(text) != std::string::npos;
    }
};

} // namespace

TEST_CASE("ScreenScraper fields and art are extracted", "[metadata-scraper]") {
    Harness h;
    REQUIRE(h.RunFe({"--service", "ss"}) == ExitWritten);
    const auto json = h.Metadata();
    CHECK(json["title"] == fe_title); // the "wor" name over "jp" and "ss"
    CHECK(json["description"] == "An English synopsis.");
    CHECK(json["developer"] == "Intelligent Systems");
    CHECK(json["publisher"] == "Nintendo");
    CHECK(json["genre"] == "Strategy, Role Playing Game");
    CHECK(json["releaseDate"] == "2026-03-02"); // "us" before "jp"
    CHECK(json["players"] == "1");
    CHECK(json["rating"] == 0.8); // note 16 of 20
    for (const char* field : {"title", "description", "developer", "publisher", "genre",
                              "releaseDate", "players", "rating", "cover", "screenshot", "logo"}) {
        CHECK(json["source"][field] == "screenscraper");
    }
    CHECK(ReadFile(h.Media("cover.png")) == cover_png);
    CHECK(ReadFile(h.Media("screenshot.jpg")) == screenshot_jpg);
    CHECK(ReadFile(h.Media("logo.png")) == logo_png);
    // The "us" box over the "jp" one, the server asked to shrink, no fanart, no TheGamesDB.
    CHECK(h.transport.Count("media=box-2D(us)&maxwidth=4096&maxheight=4096") == 1);
    CHECK(h.transport.Count("media=box-2D(jp)") == 0);
    CHECK(h.transport.Count("media=fanart") == 0);
    CHECK(h.transport.Count("thegamesdb") == 0);
    CHECK(h.transport.Count("jeuRecherche.php?devid=dev-ident&devpassword=dev-secret&softname="
                            "Vibeden&output=json&ssid=player&sspassword=player-secret&systemeid="
                            "225&recherche=Fire%20Emblem%3A%20Fortune%27s%20Weave") == 1);
    CHECK(h.Says("screenscraper: 120 of 20000 requests used today"));
}

TEST_CASE("ScreenScraper synopsis and genres follow --lang, English after it", "[metadata-scraper]") {
    Harness h;
    REQUIRE(h.RunFe({"--service", "ss", "--lang", "pt_BR"}) == ExitWritten);
    CHECK(h.Metadata()["description"] == "Uma sinopse em português.");
    CHECK(h.Metadata()["genre"] == "Estratégia, Role Playing Game");
    REQUIRE(h.RunFe({"--service", "ss", "--lang", "de"}) == ExitWritten);
    CHECK(h.Metadata()["description"] == "An English synopsis.");
    CHECK(h.RunFe({"--lang", "x"}) == ExitUsage);
}

TEST_CASE("TheGamesDB fields and art are extracted", "[metadata-scraper]") {
    Harness h;
    REQUIRE(h.RunFe({"--service", "tgdb"}) == ExitWritten);
    const auto json = h.Metadata();
    CHECK(json["title"] == fe_title);
    CHECK(json["description"] == "The TheGamesDB overview.");
    CHECK(json["developer"] == "Intelligent Systems");
    CHECK(json["publisher"] == "Nintendo");
    CHECK(json["genre"] == "Action, Strategy");
    CHECK(json["releaseDate"] == "2026-03-20");
    CHECK(json["players"] == "1");
    CHECK_FALSE(json.contains("rating")); // TheGamesDB has none
    CHECK(json["source"]["cover"] == "thegamesdb");
    CHECK(ReadFile(h.Media("cover.jpg")) == tgdb_cover_jpg); // the front, not the back
    CHECK(ReadFile(h.Media("screenshot.jpg")) == tgdb_screenshot_jpg);
    CHECK(ReadFile(h.Media("logo.png")) == tgdb_logo_png);
    // The other platform's entry with the same name is filtered: the match stays unique.
    CHECK(h.transport.Count("filter%5Bplatform%5D=4971") == 1);
    CHECK(h.transport.Count("apikey=tgdb-key-123") == 5);
}

TEST_CASE("Both services: ScreenScraper first, TheGamesDB fills the gaps", "[metadata-scraper]") {
    Harness h;
    // ScreenScraper without genres and logo: TheGamesDB gives them, and only what is missing is
    // asked (developers and publishers are not looked up).
    auto search = nlohmann::json::parse(Fixture("ss_search_fe.json"));
    auto& game = search["response"]["jeux"][0];
    game.erase("genres");
    game["medias"].erase(3);
    h.transport.Serve("jeuRecherche.php", search.dump());
    REQUIRE(h.RunFe() == ExitWritten);
    const auto json = h.Metadata();
    CHECK(json["description"] == "An English synopsis.");
    CHECK(json["source"]["description"] == "screenscraper");
    CHECK(json["genre"] == "Action, Strategy");
    CHECK(json["source"]["genre"] == "thegamesdb");
    CHECK(json["source"]["logo"] == "thegamesdb");
    CHECK(json["source"]["cover"] == "screenscraper");
    CHECK(ReadFile(h.Media("logo.png")) == tgdb_logo_png);
    CHECK(ReadFile(h.Media("cover.png")) == cover_png);
    CHECK(h.transport.Count("/v1/Developers") == 0);
    CHECK(h.transport.Count("/v1/Publishers") == 0);
    CHECK(h.transport.Count("/v1/Genres") == 1);
    CHECK(h.transport.Count("original/boxart") == 0);
}

TEST_CASE("ScreenScraper rating goes from 0-20 to 0-1", "[metadata-scraper]") {
    FakeTransport transport;
    FakeClock clock;
    transport.Serve("jeuRecherche.php", Fixture("ss_search_two.json"));
    auto client = MakeScreenScraper(transport, clock, {"d", "p", "", ""}, "en");
    std::vector<GameRecord> records;
    REQUIRE(client->Search("Pokopia", records).kind == StepKind::Ok);
    REQUIRE(records.size() == 3);
    CHECK(records[0].rating == 1.0);
    CHECK(records[1].rating == 0.0);
    CHECK_FALSE(records[2].rating.has_value()); // 25 is outside the scale: left out
}

TEST_CASE("Match: unique, ambiguous and none", "[metadata-scraper]") {
    Harness h;
    // Unique despite the trademark sign, the typographic apostrophe and the case.
    REQUIRE(h.Run({"--id", fe_id, "--title", "FIRE EMBLEM™: Fortune\xE2\x80\x99s Weave",
                   "--service", "ss"}) == ExitWritten);
    CHECK(NormalizeTitle("Fire  Emblem™: Fortune’s-Weave!") == "fire emblem fortune s weave");

    // Two exact names: ambiguous, the candidates listed with their IDs, nothing written.
    Harness two;
    two.transport.Serve("jeuRecherche.php", Fixture("ss_search_two.json"));
    REQUIRE(two.Run({"--id", "0400A3A01EE4C000", "--title", "Pokopia", "--service", "ss"}) ==
            ExitIncomplete);
    CHECK(two.Says("0400A3A01EE4C000: ambiguous, nothing written: screenscraper: several exact "
                   "names among candidates [500001 \"Pokopia\", 500002 \"Pokopia\", 500003 "
                   "\"Pokopia Deluxe\"]; choose with --pick ss:<id>"));
    CHECK_FALSE(fs::exists(two.root / "library-metadata"));
    CHECK(two.Says("Summary: 0 written, 1 ambiguous, 0 without result"));

    // Results, none with the same name: ambiguous too.
    REQUIRE(two.Run({"--id", "0400A3A01EE4C000", "--title", "Pokopia 2", "--service", "ss"}) ==
            ExitIncomplete);
    CHECK(two.Says("no exact name among candidates"));

    // Nothing found: no result, nothing written.
    Harness none;
    none.transport.Serve("jeuRecherche.php", Fixture("ss_search_empty.json"));
    none.transport.Serve("/v1.1/Games/ByGameName", R"({"data":{"count":0,"games":[]}})");
    REQUIRE(none.RunFe() == ExitIncomplete);
    CHECK(none.Says(std::string(fe_id) + ": no result on screenscraper or thegamesdb"));
    CHECK(none.Says("0 written, 0 ambiguous, 1 without result"));
    CHECK_FALSE(fs::exists(none.root / "library-metadata"));
}

TEST_CASE("--pick chooses among the candidates", "[metadata-scraper]") {
    Harness h;
    h.transport.Serve("jeuRecherche.php", Fixture("ss_search_two.json"));
    REQUIRE(h.Run({"--id", "0400a3a01ee4c000", "--title", "Pokopia", "--service", "ss", "--pick",
                   "ss:500002"}) == ExitWritten);
    // A lower-case --id still names the upper-case folder the library reads.
    CHECK(h.Metadata("0400A3A01EE4C000")["description"] == "Second.");
    CHECK(h.Metadata("0400A3A01EE4C000")["rating"] == 0.0);

    REQUIRE(h.Run({"--id", "0400A3A01EE4C000", "--title", "Pokopia", "--service", "ss", "--pick",
                   "ss:999"}) == ExitIncomplete);
    CHECK(h.Says("--pick 999 is not among the candidates"));
    CHECK(h.Run({"--id", fe_id, "--title", "x", "--pick", "ss"}) == ExitUsage);
    CHECK(h.Run({"--id", fe_id, "--title", "x", "--pick", "gog:1"}) == ExitUsage);
    // A pick for an inactive service is refused before any request.
    h.variables.erase("VIBEDEN_TGDB_APIKEY");
    h.transport.urls.clear();
    CHECK(h.Run({"--id", fe_id, "--title", "x", "--pick", "tgdb:1"}) == ExitUsage);
    CHECK(h.transport.urls.empty());
    // One game only: --pick with --list is refused.
    WriteFile(h.root / "list.txt", std::string(fe_id) + "\t" + fe_title + "\n");
    CHECK(h.Run({"--list", (h.root / "list.txt").string(), "--pick", "ss:1"}) == ExitUsage);
}

TEST_CASE("A ScreenScraper limit code stops the run where it is", "[metadata-scraper]") {
    for (const int code : {401, 403, 426, 429, 430, 431}) {
        Harness h;
        const auto list = h.root / "list.txt";
        WriteFile(list, std::string(fe_id) + "\t" + fe_title + "\r\n\r\n0400A3A01EE4C000\tPokopia\n"
                        "0400486024DEC000\tThe Legend of Zelda: Ocarina of Time\n");
        h.transport.before = [code](const std::string& url) -> std::optional<HttpResponse> {
            if (url.find("recherche=Pokopia") != std::string::npos) {
                return HttpResponse{code, "Erreur", {}};
            }
            return std::nullopt;
        };
        REQUIRE(h.Run({"--list", list.string(), "--service", "ss"}) == ExitStopped);
        CHECK(h.Says("0400A3A01EE4C000: stopped: screenscraper: HTTP " + std::to_string(code)));
        CHECK(h.Says("1 written, 0 ambiguous, 0 without result, 0 failed, 1 stopped by a limit; "
                     "stopped at 0400A3A01EE4C000 (game 2 of 3), resume from there"));
        // What was written stays; the third game was never asked.
        CHECK(fs::exists(h.MetadataPath()));
        CHECK(h.transport.Count("recherche=The%20Legend") == 0);
    }
    // The account's daily quota, read before the first game: nothing is asked or written.
    Harness quota;
    quota.transport.Serve("ssuserInfos.php",
                          R"({"response":{"ssuser":{"requeststoday":"20000","maxrequestsperday":"20000"}}})");
    REQUIRE(quota.RunFe() == ExitStopped);
    CHECK(quota.Says("daily request quota reached (20000 of 20000)"));
    CHECK(quota.transport.Count("jeuRecherche") == 0);
    CHECK_FALSE(fs::exists(quota.root / "library-metadata"));
}

TEST_CASE("TheGamesDB stops on 403, 429 and an allowance of zero", "[metadata-scraper]") {
    for (const int code : {403, 429}) {
        Harness h;
        h.transport.Serve("/v1.1/Games/ByGameName", "{}", code);
        REQUIRE(h.RunFe({"--service", "tgdb"}) == ExitStopped);
        CHECK(h.Says("stopped: thegamesdb: HTTP " + std::to_string(code)));
        CHECK_FALSE(fs::exists(h.root / "library-metadata"));
    }
    // The search answer says the allowance is gone: the next request (the images) is not sent.
    Harness h;
    auto search = nlohmann::json::parse(Fixture("tgdb_search_fe.json"));
    search["remaining_monthly_allowance"] = 0;
    h.transport.Serve("/v1.1/Games/ByGameName", search.dump());
    REQUIRE(h.RunFe({"--service", "tgdb"}) == ExitStopped);
    CHECK(h.Says("monthly allowance used up (remaining_monthly_allowance 0)"));
    CHECK(h.transport.Count("/v1/") == 0);
    CHECK_FALSE(fs::exists(h.root / "library-metadata"));
}

TEST_CASE("A missing credential names its variable", "[metadata-scraper]") {
    Harness h;
    h.variables.clear();
    REQUIRE(h.RunFe() == ExitUsage);
    CHECK(h.Says("screenscraper: inactive, VIBEDEN_SS_DEVID and VIBEDEN_SS_DEVPASSWORD not set"));
    CHECK(h.Says("thegamesdb: inactive, VIBEDEN_TGDB_APIKEY not set"));
    CHECK(h.transport.urls.empty());

    // TheGamesDB alone runs; ScreenScraper says what it lacks.
    // (Values long enough that redacting them leaves the lines readable.)
    h.variables = {{"VIBEDEN_TGDB_APIKEY", "key-value"}, {"VIBEDEN_SS_DEVID", "dev-value"}};
    REQUIRE(h.RunFe() == ExitWritten);
    CHECK(h.Says("screenscraper: inactive, VIBEDEN_SS_DEVPASSWORD not set"));
    CHECK(h.Metadata()["source"]["title"] == "thegamesdb");

    // Half an account is said, not ignored; --service limits the check to that service.
    h.variables = {{"VIBEDEN_SS_DEVID", "dev-value"}, {"VIBEDEN_SS_DEVPASSWORD", "pass-value"},
                   {"VIBEDEN_SS_USER", "user-value"}};
    REQUIRE(h.RunFe({"--service", "ss"}) == ExitUsage);
    CHECK(h.Says("screenscraper: inactive, VIBEDEN_SS_PASSWORD not set"));
    CHECK_FALSE(h.Says("thegamesdb"));
}

TEST_CASE("No credential reaches the output", "[metadata-scraper]") {
    Harness h;
    h.variables = {{"VIBEDEN_SS_DEVID", "dev id&1"},
                   {"VIBEDEN_SS_DEVPASSWORD", "dev/pass?2"},
                   {"VIBEDEN_SS_USER", "user name"},
                   {"VIBEDEN_SS_PASSWORD", "p@ss word#3"},
                   {"VIBEDEN_TGDB_APIKEY", "tgdb+key=4"}};
    const auto secrets = [&h] {
        std::vector<std::string> all;
        for (const auto& [name, value] : h.variables) {
            all.push_back(value);
            all.push_back(UrlEncode(value));
        }
        return all;
    }();
    const auto leaks = [&] {
        int count = 0;
        for (const auto& secret : secrets) {
            count += h.output.find(secret) != std::string::npos ? 1 : 0;
        }
        return count;
    };
    // A transport whose error text echoes the whole URL, on every request of a run.
    h.transport.before = [](const std::string& url) -> std::optional<HttpResponse> {
        return HttpResponse{0, {}, "connect failed for " + url};
    };
    REQUIRE(h.RunFe() == ExitStopped);
    CHECK(h.Says("connect failed for https://api.screenscraper.fr/api2/ssuserInfos.php?devid=***"));
    CHECK(leaks() == 0);
    // The same through a search failure, a limit, an ambiguity and a written game.
    h.transport.before = [](const std::string& url) -> std::optional<HttpResponse> {
        if (url.find("ByGameName") != std::string::npos) {
            return HttpResponse{0, {}, "reset on " + url};
        }
        return std::nullopt;
    };
    REQUIRE(h.RunFe() == ExitIncomplete);
    CHECK(h.Says("not written: thegamesdb: no answer (reset on https://api.thegamesdb.net"));
    CHECK(leaks() == 0);
    h.transport.before = nullptr;
    h.transport.Serve("jeuRecherche.php", "", 430);
    REQUIRE(h.RunFe() == ExitStopped);
    CHECK(leaks() == 0);
    h.transport.Serve("jeuRecherche.php", Fixture("ss_search_two.json"));
    REQUIRE(h.Run({"--id", fe_id, "--title", "Pokopia"}) == ExitIncomplete);
    CHECK(leaks() == 0);
    h.transport.Serve("jeuRecherche.php", Fixture("ss_search_fe.json"));
    REQUIRE(h.RunFe() == ExitWritten);
    CHECK(leaks() == 0);
    // The files written hold no credential either (the media URLs carry them).
    for (const auto& entry : fs::recursive_directory_iterator(h.root)) {
        if (entry.is_regular_file()) {
            const auto bytes = ReadFile(entry.path());
            for (const auto& secret : secrets) {
                CHECK(bytes.find(secret) == std::string::npos);
            }
        }
    }
}

TEST_CASE("A description over the reader's 16 KiB is trimmed to fit", "[metadata-scraper]") {
    Harness h;
    auto search = nlohmann::json::parse(Fixture("ss_search_fe.json"));
    std::string long_text;
    while (long_text.size() < 20000) {
        long_text += "Línea \"com\" acentos é ç\n"; // multi-byte, quotes and newlines escape
    }
    search["response"]["jeux"][0]["synopsis"] = {{{"langue", "en"}, {"text", long_text}}};
    h.transport.Serve("jeuRecherche.php", search.dump());
    REQUIRE(h.RunFe({"--service", "ss"}) == ExitWritten);
    const auto bytes = ReadFile(h.MetadataPath());
    CHECK(bytes.size() <= max_metadata_bytes);
    CHECK(bytes.size() > max_metadata_bytes - 64); // cut to the limit, not far below it
    const auto json = nlohmann::json::parse(bytes); // valid UTF-8 and JSON
    const auto description = json["description"].get<std::string>();
    CHECK(long_text.starts_with(description));
    CHECK(h.Says(std::string(fe_id) + ": description trimmed from " +
                 std::to_string(long_text.size()) + " to " +
                 std::to_string(description.size()) + " bytes to fit the 16384 byte metadata limit"));

    // A short description is left whole, without the line.
    std::string error;
    ScrapedFields fields;
    fields.description = "short";
    const auto small = BuildMetadataJson(fields, error);
    REQUIRE(small.has_value());
    CHECK_FALSE(small->trim_note.has_value());
    // Without a description to cut, an oversized file is an error, not a silent cut.
    fields.description.clear();
    fields.title = std::string(20000, 'a');
    CHECK_FALSE(BuildMetadataJson(fields, error).has_value());
    CHECK(error.find("over the 16384 byte limit") != std::string::npos);
}

TEST_CASE("Writes are atomic and a failure leaves no partial file", "[metadata-scraper]") {
    Harness h;
    const auto target = h.root / "dir" / "file.json";
    WriteFile(target, "old");
    REQUIRE_FALSE(WriteFileAtomically(target, "new").has_value());
    CHECK(ReadFile(target) == "new");
    CHECK_FALSE(fs::exists(h.root / "dir" / "file.json.vibeden-tmp"));

    // The rename cannot replace a non-empty folder: the error is returned, the temporary file is
    // removed and the target is as it was.
    const auto blocked = h.root / "dir" / "blocked";
    WriteFile(blocked / "inside", "keep");
    const auto error = WriteFileAtomically(blocked, "new");
    REQUIRE(error.has_value());
    CHECK(error->find("could not replace") != std::string::npos);
    CHECK(ReadFile(blocked / "inside") == "keep");
    CHECK_FALSE(fs::exists(h.root / "dir" / "blocked.vibeden-tmp"));

    // Within a game: the art folder cannot be created, so metadata.json is not written either.
    WriteFile(h.root / "media" / fe_id, "a file where the folder goes");
    REQUIRE(h.RunFe({"--service", "ss"}) == ExitIncomplete);
    CHECK(h.Says(std::string(fe_id) + ": not written: could not create"));
    CHECK_FALSE(fs::exists(h.MetadataPath()));
}

TEST_CASE("A network error in a game writes nothing for it, and the run goes on",
          "[metadata-scraper]") {
    Harness h;
    const auto list = h.root / "list.txt";
    WriteFile(list, std::string("0400A3A01EE4C000\tPokopia\n") + fe_id + "\t" + fe_title + "\n");
    h.transport.before = [](const std::string& url) -> std::optional<HttpResponse> {
        if (url.find("recherche=Pokopia") != std::string::npos) {
            return HttpResponse{0, {}, "timeout"};
        }
        return std::nullopt;
    };
    REQUIRE(h.Run({"--list", list.string(), "--service", "ss"}) == ExitIncomplete);
    CHECK(h.Says("0400A3A01EE4C000: not written: screenscraper: no answer (timeout)"));
    CHECK(h.Says("Summary: 1 written, 0 ambiguous, 0 without result, 1 failed"));
    CHECK(fs::exists(h.MetadataPath()));

    // An image download that fails mid-game: that game writes nothing.
    Harness media;
    media.transport.before = [](const std::string& url) -> std::optional<HttpResponse> {
        if (url.find("media=wheel") != std::string::npos) {
            return HttpResponse{0, {}, "reset"};
        }
        return std::nullopt;
    };
    REQUIRE(media.RunFe({"--service", "ss"}) == ExitIncomplete);
    CHECK_FALSE(fs::exists(media.root / "library-metadata"));
    CHECK_FALSE(fs::exists(media.root / "media"));

    // A service out at the start: the message says which, and nothing is touched.
    Harness out;
    out.transport.Serve("ssuserInfos.php", "", 0);
    REQUIRE(out.RunFe() == ExitStopped);
    CHECK(out.Says("screenscraper: no answer"));
    CHECK(out.Says("nothing written"));
    CHECK_FALSE(fs::exists(out.root / "library-metadata"));
}

TEST_CASE("ScreenScraper requests are 1.2 s apart", "[metadata-scraper]") {
    Harness h;
    REQUIRE(h.RunFe({"--service", "ss"}) == ExitWritten);
    // ssuserInfos, the search and three images: four pauses, none before the first request.
    REQUIRE(h.clock.sleeps.size() == 4);
    for (const auto pause : h.clock.sleeps) {
        CHECK(pause == std::chrono::milliseconds(screenscraper_pause_ms));
    }
    // Time already spent counts toward the pause.
    FakeTransport transport;
    FakeClock clock;
    transport.Serve("jeuRecherche.php", Fixture("ss_search_empty.json"));
    auto client = MakeScreenScraper(transport, clock, {"d", "p", "", ""}, "en");
    std::vector<GameRecord> records;
    REQUIRE(client->Search("a", records).kind == StepKind::Ok);
    clock.now += std::chrono::milliseconds(1000);
    REQUIRE(client->Search("b", records).kind == StepKind::Ok);
    REQUIRE(clock.sleeps.size() == 1);
    CHECK(clock.sleeps[0] == std::chrono::milliseconds(200));
}

TEST_CASE("Images stay within 4096 px per axis", "[metadata-scraper]") {
    std::string error;
    const auto small = PrepareImage(Jpeg(32, 16, 50), error);
    REQUIRE(small.has_value());
    CHECK(small->extension == "jpg");
    CHECK_FALSE(small->note.has_value());

    const auto shrunk = PrepareImage(Jpeg(5000, 100, 50), error);
    REQUIRE(shrunk.has_value());
    CHECK(shrunk->note == "shrunk from 5000x100 to 4096x81");
    int width = 0;
    int height = 0;
    int channels = 0;
    REQUIRE(stbi_info_from_memory(reinterpret_cast<const stbi_uc*>(shrunk->bytes.data()),
                                  static_cast<int>(shrunk->bytes.size()), &width, &height,
                                  &channels) == 1);
    CHECK(width == 4096);
    CHECK(height == 81);

    const auto png = PrepareImage(PngHeader(4096, 4096), error);
    REQUIRE(png.has_value());
    CHECK(png->extension == "png");
    CHECK_FALSE(PrepareImage(PngHeader(4097, 10), error).has_value());
    CHECK(error.find("PNG of 4097x10 is over 4096 px") != std::string::npos);
    CHECK_FALSE(PrepareImage("<html>error</html>", error).has_value());
    CHECK(error == "not a PNG or JPEG image");

    // In a run, a refused image is said, and the next service's art takes its place.
    Harness h;
    h.transport.Serve("media=wheel", PngHeader(8000, 100));
    REQUIRE(h.RunFe() == ExitWritten);
    CHECK(h.Says(std::string(fe_id) + ": logo from screenscraper refused: PNG of 8000x100"));
    CHECK(h.Metadata()["source"]["logo"] == "thegamesdb");
    CHECK(ReadFile(h.Media("logo.png")) == tgdb_logo_png);
}

TEST_CASE("Only scraped/ is touched; a new extension replaces the old file", "[metadata-scraper]") {
    Harness h;
    const auto manual = h.root / "library-metadata" / fe_id / "metadata.json";
    const auto manual_cover = h.root / "media" / fe_id / "cover.png";
    WriteFile(manual, R"({"title":"Mine"})");
    WriteFile(manual_cover, "my cover");
    WriteFile(h.Media("cover.jpg"), "old scraped cover");
    REQUIRE(h.RunFe() == ExitWritten);
    CHECK(ReadFile(manual) == R"({"title":"Mine"})");
    CHECK(ReadFile(manual_cover) == "my cover");
    CHECK(fs::exists(h.Media("cover.png")));
    CHECK_FALSE(fs::exists(h.Media("cover.jpg")));
    for (const auto& entry : fs::recursive_directory_iterator(h.root)) {
        if (entry.is_regular_file() && entry.path() != manual && entry.path() != manual_cover) {
            CHECK(entry.path().parent_path().filename() == "scraped");
        }
    }
}

TEST_CASE("Dry run asks everything and writes nothing", "[metadata-scraper]") {
    Harness h;
    REQUIRE(h.RunFe({"--dry-run"}) == ExitWritten);
    CHECK(h.Says(std::string(fe_id) + ": dry run, would write cover=screenscraper"));
    CHECK(h.Says("Summary: 1 would be written (dry run)"));
    CHECK(h.transport.Count("media=box-2D") == 1);
    CHECK_FALSE(fs::exists(h.root / "library-metadata"));
    CHECK_FALSE(fs::exists(h.root / "media"));
}

TEST_CASE("Bad command lines are refused before any request", "[metadata-scraper]") {
    Harness h;
    for (const std::vector<std::string>& args : std::vector<std::vector<std::string>>{
             {"--id", "0400", "--title", "x"},
             {"--id", "0000000000000000", "--title", "x"},
             {"--id", fe_id},
             {"--title", "x"},
             {"--id", fe_id, "--title", ""},
             {"--id", fe_id, "--title", "x", "--service", "gog"},
             {"--id", fe_id, "--title", "x", "--bogus", "1"},
             {"--id", fe_id, "--title", "x", "--lang"},
             {"--list", (h.root / "missing.txt").string()},
             {"--list", (h.root / "list.txt").string(), "--id", fe_id}}) {
        CHECK(h.Run(args) == ExitUsage);
        CHECK(h.Says("usage: vibeden --scrape-metadata"));
    }
    WriteFile(h.root / "bad.txt", std::string(fe_id) + "\tok\nnot an id\tx\n");
    CHECK(h.Run({"--list", (h.root / "bad.txt").string()}) == ExitUsage);
    CHECK(h.Says("line 2: expected <16 hex ID, not zero><TAB><title>"));
    CHECK(h.transport.urls.empty());
    CHECK(ParseProgramId("04007ef01f8ae000") == 0x04007EF01F8AE000ULL);
    CHECK(IdFolderName(0x04007EF01F8AE000ULL) == fe_id);
}
