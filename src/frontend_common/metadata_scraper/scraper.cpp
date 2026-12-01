// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "frontend_common/metadata_scraper/scraper.h"

#include <array>
#include <fstream>
#include <memory>

#include <fmt/format.h>
#include <fmt/ranges.h>

#include "frontend_common/metadata_scraper/image.h"
#include "frontend_common/metadata_scraper/metadata_writer.h"
#include "frontend_common/metadata_scraper/services.h"
#include "frontend_common/metadata_scraper/text.h"

namespace MetadataScraper {

namespace {

struct GameRequest {
    u64 program_id = 0;
    std::string title;
};

struct Pick {
    Service service = Service::ScreenScraper;
    std::string id;
};

struct Options {
    std::vector<GameRequest> games;
    std::vector<Pick> picks;
    std::optional<Service> only;
    std::string language = "en";
    bool dry_run = false;
};

constexpr std::string_view usage =
    "usage: vibeden --scrape-metadata (--id <16 hex> --title <name> | --list <file>) "
    "[--pick ss|tgdb:<id>] [--service ss|tgdb] [--lang <code>] [--dry-run]";

std::optional<Service> ServiceFromKey(std::string_view key) {
    for (const auto service : {Service::ScreenScraper, Service::TheGamesDb}) {
        if (key == ServiceKey(service)) {
            return service;
        }
    }
    return std::nullopt;
}

// One line per game of the list file: "<16 hex ID><TAB><title>"; empty lines are skipped.
std::optional<std::string> ReadList(const std::string& file, std::vector<GameRequest>& games) {
    std::ifstream in(std::filesystem::path(std::u8string(file.begin(), file.end())),
                     std::ios::binary);
    if (!in) {
        return fmt::format("cannot read the list {}", file);
    }
    std::string line;
    int number = 0;
    while (std::getline(in, line)) {
        ++number;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        const auto tab = line.find('\t');
        const auto id = ParseProgramId(line.substr(0, tab));
        if (tab == std::string::npos || !id || tab + 1 == line.size()) {
            return fmt::format("{} line {}: expected <16 hex ID, not zero><TAB><title>", file,
                               number);
        }
        games.push_back({*id, line.substr(tab + 1)});
    }
    return std::nullopt;
}

std::optional<std::string> ParseOptions(const std::vector<std::string>& args, Options& options) {
    std::optional<u64> id;
    std::optional<std::string> title;
    std::optional<std::string> list;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        if (arg == "--scrape-metadata") {
            continue;
        }
        if (arg == "--dry-run") {
            options.dry_run = true;
            continue;
        }
        if (i + 1 >= args.size()) {
            return fmt::format("{} needs a value, or is unknown", arg);
        }
        const std::string& value = args[++i];
        if (arg == "--id") {
            id = ParseProgramId(value);
            if (!id) {
                return fmt::format("--id {}: expected 16 hex digits, not zero", value);
            }
        } else if (arg == "--title") {
            if (value.empty()) {
                return "--title is empty";
            }
            title = value;
        } else if (arg == "--list") {
            list = value;
        } else if (arg == "--service") {
            options.only = ServiceFromKey(value);
            if (!options.only) {
                return fmt::format("--service {}: expected ss or tgdb", value);
            }
        } else if (arg == "--lang") {
            const auto code = LanguageCode(value);
            if (!code) {
                return fmt::format("--lang {}: expected a language code such as en or pt_BR",
                                   value);
            }
            options.language = *code;
        } else if (arg == "--pick") {
            const auto colon = value.find(':');
            const auto service =
                colon == std::string::npos ? std::nullopt : ServiceFromKey(value.substr(0, colon));
            if (!service || colon + 1 == value.size()) {
                return fmt::format("--pick {}: expected ss:<id> or tgdb:<id>", value);
            }
            options.picks.push_back({*service, value.substr(colon + 1)});
        } else {
            return fmt::format("unknown option {}", arg);
        }
    }
    if (list && (id || title)) {
        return std::string("--list replaces --id and --title");
    }
    if (list) {
        if (!options.picks.empty()) {
            return std::string("--pick chooses for one game: use it with --id and --title");
        }
        if (auto error = ReadList(*list, options.games)) {
            return error;
        }
        if (options.games.empty()) {
            return fmt::format("the list {} has no game", *list);
        }
        return std::nullopt;
    }
    if (!id || !title) {
        return std::string("give --id and --title, or --list");
    }
    options.games.push_back({*id, *title});
    return std::nullopt;
}

enum class Outcome : u8 { Written, Ambiguous, NoResult, Failed, Stopped };

class Run {
public:
    Run(const Environment& environment_, std::ostream& out_, Options options_)
        : environment(environment_), out(out_), options(std::move(options_)) {}

    int Execute() {
        if (!ActivateServices()) {
            return ExitUsage;
        }
        for (const auto& client : clients) {
            std::string note;
            const auto step = client->Prepare(note);
            if (!note.empty()) {
                Print(note);
            }
            if (step.kind != StepKind::Ok) {
                Print(step.message);
                Print(fmt::format("Summary: stopped before the first game; nothing written; "
                                  "resume from {}",
                                  IdFolderName(options.games.front().program_id)));
                return ExitStopped;
            }
        }
        std::array<int, 5> counts{};
        std::size_t index = 0;
        for (; index < options.games.size(); ++index) {
            const auto outcome = Scrape(options.games[index]);
            ++counts[static_cast<std::size_t>(outcome)];
            if (outcome == Outcome::Stopped) {
                break;
            }
        }
        const auto written = counts[static_cast<std::size_t>(Outcome::Written)];
        const auto stopped = counts[static_cast<std::size_t>(Outcome::Stopped)] > 0;
        std::string summary = fmt::format(
            "Summary: {} {}, {} ambiguous, {} without result, {} failed, {} stopped by a limit",
            written, options.dry_run ? "would be written (dry run)" : "written",
            counts[static_cast<std::size_t>(Outcome::Ambiguous)],
            counts[static_cast<std::size_t>(Outcome::NoResult)],
            counts[static_cast<std::size_t>(Outcome::Failed)],
            counts[static_cast<std::size_t>(Outcome::Stopped)]);
        if (stopped) {
            summary += fmt::format("; stopped at {} (game {} of {}), resume from there",
                                   IdFolderName(options.games[index].program_id), index + 1,
                                   options.games.size());
        }
        Print(summary);
        if (stopped) {
            return ExitStopped;
        }
        return static_cast<std::size_t>(written) == options.games.size() ? ExitWritten
                                                                         : ExitIncomplete;
    }

private:
    void Print(const std::string& line) {
        out << redactor.Apply(line) << '\n';
    }

    std::optional<std::string> Variable(const char* name) {
        auto value = environment.variable(name);
        if (value && !value->empty()) {
            redactor.AddSecret(*value);
            return value;
        }
        return std::nullopt;
    }

    // A service without what it needs is inactive, and the line names the missing variable.
    bool ActivateServices() {
        const auto dev_id = Variable("VIBEDEN_SS_DEVID");
        const auto dev_password = Variable("VIBEDEN_SS_DEVPASSWORD");
        const auto user = Variable("VIBEDEN_SS_USER");
        const auto password = Variable("VIBEDEN_SS_PASSWORD");
        const auto api_key = Variable("VIBEDEN_TGDB_APIKEY");
        std::vector<std::string> inactive;
        const auto wanted = [this](Service service) {
            return !options.only || *options.only == service;
        };
        if (wanted(Service::ScreenScraper)) {
            std::vector<std::string> missing;
            if (!dev_id) {
                missing.emplace_back("VIBEDEN_SS_DEVID");
            }
            if (!dev_password) {
                missing.emplace_back("VIBEDEN_SS_DEVPASSWORD");
            }
            // The account is optional, but half of it is a mistake worth saying.
            if (user && !password) {
                missing.emplace_back("VIBEDEN_SS_PASSWORD");
            }
            if (!user && password) {
                missing.emplace_back("VIBEDEN_SS_USER");
            }
            if (missing.empty()) {
                clients.push_back(MakeScreenScraper(
                    environment.transport, environment.clock,
                    {*dev_id, *dev_password, user.value_or(""), password.value_or("")},
                    options.language));
            } else {
                inactive.push_back(fmt::format(
                    "screenscraper: inactive, {} not set (the developer credential is the "
                    "user's own; the build carries none)",
                    fmt::join(missing, " and ")));
            }
        }
        if (wanted(Service::TheGamesDb)) {
            if (api_key) {
                clients.push_back(MakeTheGamesDb(environment.transport, *api_key));
            } else {
                inactive.emplace_back("thegamesdb: inactive, VIBEDEN_TGDB_APIKEY not set");
            }
        }
        for (const auto& line : inactive) {
            Print(line);
        }
        if (clients.empty()) {
            Print("No metadata service is active; nothing was asked or written");
            return false;
        }
        for (const auto& pick : options.picks) {
            if (!Client(pick.service)) {
                Print(fmt::format("--pick {}:{} names an inactive service",
                                  ServiceKey(pick.service), pick.id));
                return false;
            }
        }
        return true;
    }

    ServiceClient* Client(Service service) const {
        for (const auto& client : clients) {
            if (client->Id() == service) {
                return client.get();
            }
        }
        return nullptr;
    }

    // Unique exact match, the pick, or nothing (with the reason in `problem`).
    std::optional<GameRecord> Choose(Service service, const std::string& title,
                                     std::vector<GameRecord>& records, std::string& problem) {
        const auto list = [&records] {
            std::string text;
            for (const auto& record : records) {
                text += fmt::format("{}{} \"{}\"", text.empty() ? "" : ", ", record.id,
                                    record.name);
            }
            return text;
        };
        for (const auto& pick : options.picks) {
            if (pick.service != service) {
                continue;
            }
            for (auto& record : records) {
                if (record.id == pick.id) {
                    return std::move(record);
                }
            }
            problem = fmt::format("{}: --pick {} is not among the candidates [{}]",
                                  ServiceName(service), pick.id, list());
            return std::nullopt;
        }
        const auto key = NormalizeTitle(title);
        std::vector<std::size_t> equal;
        for (std::size_t i = 0; i < records.size(); ++i) {
            for (const auto& name : records[i].names) {
                if (NormalizeTitle(name) == key) {
                    equal.push_back(i);
                    break;
                }
            }
        }
        if (equal.size() == 1) {
            return std::move(records[equal.front()]);
        }
        problem = fmt::format("{}: {} candidates [{}]; choose with --pick {}:<id>",
                              ServiceName(service),
                              equal.empty() ? "no exact name among" : "several exact names among",
                              list(), ServiceKey(service));
        return std::nullopt;
    }

    Outcome Scrape(const GameRequest& game) {
        const auto id = IdFolderName(game.program_id);
        const auto fail = [&](const Step& step) {
            if (step.kind == StepKind::Stopped) {
                Print(fmt::format("{}: stopped: {}", id, step.message));
                return Outcome::Stopped;
            }
            Print(fmt::format("{}: not written: {}", id, step.message));
            return Outcome::Failed;
        };
        std::vector<std::pair<Service, GameRecord>> chosen;
        std::vector<std::string> ambiguous;
        std::vector<std::string> empty;
        for (const auto& client : clients) {
            std::vector<GameRecord> records;
            if (const auto step = client->Search(game.title, records); step.kind != StepKind::Ok) {
                return fail(step);
            }
            if (records.empty()) {
                empty.emplace_back(ServiceName(client->Id()));
                continue;
            }
            std::string problem;
            if (auto record = Choose(client->Id(), game.title, records, problem)) {
                chosen.emplace_back(client->Id(), std::move(*record));
            } else {
                ambiguous.push_back(std::move(problem));
            }
        }
        if (!ambiguous.empty()) {
            for (const auto& problem : ambiguous) {
                Print(fmt::format("{}: ambiguous, nothing written: {}", id, problem));
            }
            return Outcome::Ambiguous;
        }
        if (chosen.empty()) {
            Print(fmt::format("{}: no result on {}", id, fmt::join(empty, " or ")));
            return Outcome::NoResult;
        }

        // Field by field, the first service in the order (ScreenScraper, then TheGamesDB) wins.
        ScrapedFields fields;
        std::vector<ScrapedArt> art;
        std::vector<std::string> notes;
        constexpr std::array<const char*, 3> kinds{"cover", "screenshot", "logo"};
        for (auto& [service, record] : chosen) {
            const Needs needs{fields.developer.empty(), fields.publisher.empty(),
                              fields.genre.empty(), art.size() < kinds.size()};
            auto* client = Client(service);
            if (const auto step = client->Complete(record, needs); step.kind != StepKind::Ok) {
                return fail(step);
            }
            const std::string name(ServiceName(service));
            const auto take = [&](std::string& field, std::string& value, const char* key) {
                if (field.empty() && !value.empty()) {
                    field = std::move(value);
                    fields.source[key] = name;
                }
            };
            take(fields.title, record.name, "title");
            take(fields.description, record.description, "description");
            take(fields.developer, record.developer, "developer");
            take(fields.publisher, record.publisher, "publisher");
            take(fields.genre, record.genre, "genre");
            take(fields.release_date, record.release_date, "releaseDate");
            take(fields.players, record.players, "players");
            if (!fields.rating && record.rating) {
                fields.rating = record.rating;
                fields.source["rating"] = name;
            }
            for (const char* kind : kinds) {
                const auto url = record.art.find(kind);
                if (fields.source.contains(kind) || url == record.art.end()) {
                    continue;
                }
                std::string bytes;
                if (const auto step = client->Download(url->second, bytes);
                    step.kind != StepKind::Ok) {
                    return fail(step);
                }
                std::string error;
                auto image = PrepareImage(std::move(bytes), error);
                if (!image) {
                    notes.push_back(fmt::format("{} from {} refused: {}", kind, name, error));
                    continue;
                }
                if (image->note) {
                    notes.push_back(fmt::format("{} from {} {}", kind, name, *image->note));
                }
                art.push_back({kind, image->extension, std::move(image->bytes)});
                fields.source[kind] = name;
            }
        }
        std::string error;
        const auto json = BuildMetadataJson(fields, error);
        if (!json) {
            Print(fmt::format("{}: not written: {}", id, error));
            return Outcome::Failed;
        }
        if (json->trim_note) {
            notes.push_back(*json->trim_note);
        }
        for (const auto& note : notes) {
            Print(fmt::format("{}: {}", id, note));
        }
        std::string trace;
        for (const auto& [field, service] : fields.source) {
            trace += fmt::format("{}{}={}", trace.empty() ? "" : " ", field, service);
        }
        if (options.dry_run) {
            Print(fmt::format("{}: dry run, would write {}", id, trace));
            return Outcome::Written;
        }
        const auto written =
            WriteScrapedGame(environment.config_dir, game.program_id, json->bytes, art);
        if (written.error) {
            if (written.written.empty()) {
                Print(fmt::format("{}: not written: {}", id, *written.error));
            } else {
                Print(fmt::format("{}: not written whole ({} written): {}", id,
                                  fmt::join(written.written, ", "), *written.error));
            }
            return Outcome::Failed;
        }
        Print(fmt::format("{}: written {} ({})", id, trace, fmt::join(written.written, ", ")));
        return Outcome::Written;
    }

    const Environment& environment;
    std::ostream& out;
    Options options;
    Redactor redactor;
    std::vector<std::unique_ptr<ServiceClient>> clients;
};

} // namespace

int RunScrapeCommand(const std::vector<std::string>& args, const Environment& environment,
                     std::ostream& out) {
    Options options;
    if (auto error = ParseOptions(args, options)) {
        out << *error << '\n' << usage << '\n';
        return ExitUsage;
    }
    // The order between services is fixed (8.24 item 5); --service only narrows it.
    return Run(environment, out, std::move(options)).Execute();
}

} // namespace MetadataScraper
