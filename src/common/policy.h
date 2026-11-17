// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Common::Policy {

enum class Boundary { Process, Game, Quiescent, Use };
enum class Origin { Default, Alias, Policy };
enum class Level { Info, Warning, Error };

struct Mode {
    std::string_view name;
    std::string_view classification;
    std::string_view note;
};

struct Requirement {
    size_t mode;
    size_t policy;
    std::span<const size_t> allowed;
};

using AliasParser = std::optional<size_t> (*)(const char*);
struct Entry {
    std::string_view name;
    std::span<const Mode> modes;
    size_t default_mode;
    Boundary boundary;
    std::string_view alias;
    AliasParser parse_alias;
    std::string_view alias_accepted;
    std::span<const Requirement> requirements;
};

struct Message {
    Level level;
    std::string text;
    bool operator==(const Message&) const = default;
};

struct Selection {
    size_t mode;
    Origin origin = Origin::Default;
    std::optional<std::string> alias_raw;
    bool alias_valid = false;
};

struct Resolution {
    // Invalid metadata never yields usable indices. Input errors instead preserve a valid base.
    std::vector<std::string> registry_errors;
    std::vector<Selection> selected;
    std::optional<std::string> policy_raw;
    std::vector<Message> problems;
};

inline std::string ModeNames(const Entry& entry) {
    std::string result;
    for (const auto& mode : entry.modes) {
        if (!result.empty()) {
            result += ", ";
        }
        result += mode.name;
    }
    return result;
}

inline bool Token(std::string_view text, bool mode = false) {
    return !text.empty() && std::all_of(text.begin(), text.end(), [mode](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || (mode && c == '-');
    });
}

inline std::vector<std::string> ConstraintErrors(std::span<const Entry> entries,
                                                 const std::vector<Selection>& candidate) {
    std::vector<std::string> errors;
    for (size_t i = 0; i < entries.size(); ++i) {
        for (const auto& req : entries[i].requirements) {
            if (candidate[i].mode == req.mode &&
                std::find(req.allowed.begin(), req.allowed.end(), candidate[req.policy].mode) ==
                    req.allowed.end()) {
                std::string accepted;
                for (size_t m : req.allowed) {
                    if (!accepted.empty()) {
                        accepted += ", ";
                    }
                    accepted += entries[req.policy].modes[m].name;
                }
                errors.push_back(std::string{entries[i].name} + "=" +
                                 std::string{entries[i].modes[req.mode].name} + " requires " +
                                 std::string{entries[req.policy].name} + " (accepted: " + accepted +
                                 ")");
            }
        }
    }
    return errors;
}

inline std::vector<std::string> ValidateRegistry(std::span<const Entry> entries) {
    std::vector<std::string> errors;
    if (entries.empty()) {
        errors.emplace_back("empty registry");
    }
    for (size_t i = 0; i < entries.size(); ++i) {
        const Entry& e = entries[i];
        const auto bad = [&](std::string_view why) {
            errors.push_back(std::string{e.name} + ": " + std::string{why});
        };
        if (!Token(e.name)) {
            bad("invalid name");
        }
        if (e.modes.empty() || e.default_mode >= e.modes.size()) {
            bad("invalid default index or absent modes");
        }
        if (e.boundary != Boundary::Process) {
            bad("unsupported boundary (accepted: process)");
        }
        if ((!e.alias.empty()) != (e.parse_alias != nullptr) ||
            (!e.alias.empty() && e.alias_accepted.empty())) {
            bad("invalid alias metadata");
        }
        for (size_t j = 0; j < i; ++j) {
            if (entries[j].name == e.name || (!e.alias.empty() && entries[j].alias == e.alias)) {
                bad("duplicate policy or alias");
            }
        }
        for (size_t m = 0; m < e.modes.size(); ++m) {
            if (!Token(e.modes[m].name, true) || e.modes[m].classification.empty()) {
                bad("invalid mode metadata");
            }
            for (size_t n = 0; n < m; ++n) {
                if (e.modes[n].name == e.modes[m].name) {
                    bad("duplicate mode");
                }
            }
        }
        for (const auto& req : e.requirements) {
            if (req.mode >= e.modes.size() || req.policy >= entries.size() || req.allowed.empty()) {
                bad("invalid requires index or empty allowed modes");
            } else {
                for (size_t m : req.allowed) {
                    if (m >= entries[req.policy].modes.size()) {
                        bad("invalid requires mode reference");
                    }
                }
            }
        }
    }
    if (errors.empty()) {
        std::vector<Selection> defaults;
        for (const Entry& e : entries) {
            defaults.push_back({e.default_mode, Origin::Default, std::nullopt, false});
        }
        errors = ConstraintErrors(entries, defaults);
    }
    return errors;
}

inline std::string JoinErrors(const std::vector<std::string>& errors) {
    std::string text;
    for (const auto& error : errors) {
        if (!text.empty()) {
            text += "; ";
        }
        text += error;
    }
    return text;
}

// Reader(name) returns an optional owned string. No environment, settings, logging or session here.
template <class Reader>
Resolution Resolve(std::span<const Entry> entries, Reader&& read) {
    Resolution result;
    result.registry_errors = ValidateRegistry(entries);
    if (!result.registry_errors.empty()) {
        return result;
    }
    for (const Entry& entry : entries) {
        result.selected.push_back({entry.default_mode, Origin::Default, std::nullopt, false});
    }
    for (size_t i = 0; i < entries.size(); ++i) {
        const Entry& entry = entries[i];
        if (entry.alias.empty()) {
            continue;
        }
        auto& selected = result.selected[i];
        selected.alias_raw = read(entry.alias);
        if (!selected.alias_raw) {
            continue;
        }
        const auto mode = entry.parse_alias(selected.alias_raw->c_str());
        if (mode && *mode >= entry.modes.size()) {
            result.registry_errors.emplace_back(std::string{entry.name} +
                                                ": alias parser returned invalid index");
            result.selected.clear();
            return result;
        }
        auto candidate = result.selected;
        if (mode) {
            candidate[i].mode = *mode;
        }
        const auto constraints = ConstraintErrors(entries, candidate);
        if (!mode || !constraints.empty()) {
            result.problems.push_back(
                {Level::Error,
                 "[Policy] " + std::string{entry.alias} + "='" + *selected.alias_raw + "': " +
                     (!mode ? "invalid value (accepted: " + std::string{entry.alias_accepted} + ")"
                            : JoinErrors(constraints)) +
                     "; " + std::string{entry.alias} + " NOT applied"});
            continue;
        }
        selected.mode = *mode;
        selected.origin = Origin::Alias;
        selected.alias_valid = true;
    }

    result.policy_raw = read("EDEN_POLICY");
    if (!result.policy_raw) {
        return result;
    }
    auto candidate = result.selected;
    std::vector<bool> seen(entries.size(), false);
    std::vector<std::string> errors;
    const std::string_view raw = *result.policy_raw;
    size_t start = 0;
    do {
        const size_t comma = raw.find(',', start);
        const auto item = raw.substr(start, comma == raw.npos ? raw.npos : comma - start);
        const size_t equal = item.find('=');
        if (item.empty()) {
            errors.emplace_back(
                "empty item (accepted: name=mode separated by commas, no empty items)");
        } else if (equal == item.npos) {
            errors.push_back("item '" + std::string{item} + "' lacks '=' (accepted: name=mode)");
        } else {
            const auto name = item.substr(0, equal);
            const auto mode = item.substr(equal + 1);
            size_t i = 0;
            while (i < entries.size() && entries[i].name != name) {
                ++i;
            }
            if (i == entries.size()) {
                std::string known;
                for (const auto& e : entries) {
                    if (!known.empty()) {
                        known += ", ";
                    }
                    known += e.name;
                }
                errors.push_back("unknown policy '" + std::string{name} + "' (accepted: " + known +
                                 ")");
            } else {
                if (seen[i]) {
                    errors.push_back("repeated policy '" + std::string{name} +
                                     "' (accepted: each name once)");
                }
                seen[i] = true;
                size_t m = 0;
                while (m < entries[i].modes.size() && entries[i].modes[m].name != mode) {
                    ++m;
                }
                if (m == entries[i].modes.size()) {
                    errors.push_back("unknown mode '" + std::string{mode} + "' for " +
                                     std::string{name} + " (accepted: " + ModeNames(entries[i]) +
                                     ")");
                } else {
                    candidate[i].mode = m;
                    candidate[i].origin = Origin::Policy;
                }
            }
        }
        if (comma == raw.npos) {
            break;
        }
        start = comma + 1;
    } while (start <= raw.size());

    // Validate once, after all items: textual order cannot reject a valid complete transaction.
    const auto constraints = ConstraintErrors(entries, candidate);
    errors.insert(errors.end(), constraints.begin(), constraints.end());
    if (!errors.empty()) {
        result.problems.push_back({Level::Error, "[Policy] EDEN_POLICY='" + *result.policy_raw +
                                                     "': " + JoinErrors(errors) +
                                                     "; EDEN_POLICY NOT applied"});
        return result;
    }
    for (size_t i = 0; i < entries.size(); ++i) {
        if (seen[i] && result.selected[i].alias_valid) {
            const bool same = candidate[i].mode == result.selected[i].mode;
            result.problems.push_back(
                {same ? Level::Info : Level::Warning,
                 "[Policy] EDEN_POLICY " + std::string{same ? "is redundant with " : "overrides "} +
                     std::string{entries[i].alias} + "=" + *result.selected[i].alias_raw});
        }
    }
    result.selected = std::move(candidate);
    return result;
}

inline Message Effective(std::span<const Entry> entries, const Resolution& resolved) {
    if (!resolved.registry_errors.empty() || resolved.selected.size() != entries.size()) {
        return {Level::Error, "[Policy] invalid registry: " + JoinErrors(resolved.registry_errors)};
    }
    std::string text = "[Policy] effective: ";
    for (size_t i = 0; i < entries.size(); ++i) {
        const auto& entry = entries[i];
        const auto& selected = resolved.selected[i];
        const auto& mode = entry.modes[selected.mode];
        if (i != 0) {
            text += ", ";
        }
        const std::string origin = selected.origin == Origin::Policy  ? "EDEN_POLICY"
                                   : selected.origin == Origin::Alias ? std::string{entry.alias}
                                                                      : "default";
        text += std::string{entry.name} + "=" + std::string{mode.name} + " (origin: " + origin +
                "; " + std::string{mode.classification};
        if (!mode.note.empty()) {
            text += ": " + std::string{mode.note};
        }
        text += "; boundary: process)";
    }
    return {Level::Info, std::move(text)};
}

/// The policies whose selected mode is not their default, as "name=mode, name=mode" (empty when all are at their
/// default). The same resolution Effective prints, for a display that cannot carry the whole line (the overlay).
inline std::string NonDefault(std::span<const Entry> entries, const Resolution& resolved) {
    std::string text;
    if (!resolved.registry_errors.empty() || resolved.selected.size() != entries.size()) {
        return "invalid registry";
    }
    for (size_t i = 0; i < entries.size(); ++i) {
        const auto& selected = resolved.selected[i];
        if (selected.mode == entries[i].default_mode) {
            continue;
        }
        if (!text.empty()) {
            text += ", ";
        }
        text += std::string{entries[i].name} + "=" + std::string{entries[i].modes[selected.mode].name};
    }
    return text;
}

} // namespace Common::Policy
