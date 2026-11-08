// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// The configuration of the diagnostic (docs/list-diag-design.md, 12.2): a strict resolver, pure (no log, no globals). The environment
// reaches it through an injected reader, so the tests pass a map and never touch the real one. A variable resolves to ABSENT (the
// default), VALID (value and origin) or INVALID (the reason); any invalid one turns the whole diagnostic off for the session and the
// announcement says every problem at once.

#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "common/common_types.h"

namespace VideoCommon::ListDiag {

enum Part : u32 {
    PartCmd = 16, ///< Explicit historical command-list reference; never part of aliases.
    PartPop = 1,    ///< Problem A: the pop window
    PartBlk = 2,    ///< Problem B: 64-byte blocks
    PartList = 4,   ///< Command list entries (T3b, not implemented yet)
    PartBlkcmp = 8, ///< T3a.2: the old bytes of the GPU against the upload payload (needs blk; never in "1")
};

/// The environment as the resolver reads it: null when the variable is not set.
using EnvReader = std::function<const char*(const char*)>;

/// What the printed line says about the size of the ledger and its expiry (the defaults of Protocol and Ledger; a test compares them).
inline constexpr unsigned kLedgerSlotsPerCore = 1024;
inline constexpr u64 kLedgerExpiryUs = 5'000'000;

/// Same function as Protocol::SplitMix64 (a test compares them): the default of the blkcmp seed is derived from the sample seed.
[[nodiscard]] constexpr u64 ConfigSplitMix64(u64 x) {
    x += 0x9e3779b97f4a7c15ull;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
    return x ^ (x >> 31);
}

/// A number: decimal digits, or 0x/0X and at least one hexadecimal digit. NO space, sign or octal ("010" is ten); the WHOLE input is
/// consumed ("12abc", "5 " and the empty string are errors); an overflow is detected here, not through errno, and is an error of its
/// own; then the range of the variable. `why` says what was wrong.
[[nodiscard]] inline bool ParseNumber(const char* text, u64 lo, u64 hi, u64& out, std::string& why) {
    if (text == nullptr || text[0] == '\0') {
        why = "vazio";
        return false;
    }
    u64 base = 10;
    const char* p = text;
    if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        base = 16;
        p = text + 2;
        if (*p == '\0') {
            why = "0x sem digitos";
            return false;
        }
    }
    u64 value = 0;
    for (; *p != '\0'; ++p) {
        const char c = *p;
        u64 digit = 0;
        if (c >= '0' && c <= '9') {
            digit = static_cast<u64>(c - '0');
        } else if (base == 16 && c >= 'a' && c <= 'f') {
            digit = static_cast<u64>(c - 'a') + 10;
        } else if (base == 16 && c >= 'A' && c <= 'F') {
            digit = static_cast<u64>(c - 'A') + 10;
        } else {
            why = std::string{"caractere invalido '"} + c + "'";
            return false;
        }
        if (value > (~u64{0} - digit) / base) {
            why = "fora do intervalo de 64 bits";
            return false;
        }
        value = value * base + digit;
    }
    if (value < lo || value > hi) {
        why = "fora da faixa " + std::to_string(lo) + ".." + std::to_string(hi);
        return false;
    }
    out = value;
    return true;
}

/// A resolved value and where it came from (for the printed line).
struct Field {
    u64 value = 0;
    bool from_env = false;
};

/// What a session runs with: a SNAPSHOT resolved by BeginSession and kept; nothing reads the environment afterwards.
struct Config {
    u32 parts = 0;
    bool explicit_off = false; ///< EDEN_LIST_DIAG=0
    Field sample_n{8};
    Field sample_seed{1};
    Field blkcmp_seed{};
    Field blkcmp_odds{4};
    Field blkcmp_rate{5};
    Field blkcmp_burst{5};
    Field blkcmp_max_bytes{4096};
    bool merge_on = true;           ///< the value the upload really uses (video_core/held_write_merge.h), handed by the caller
    std::string grain;              ///< held_write_grain name (per process), handed by the caller, printed
    std::vector<std::string> errors;  ///< EVERY problem found; any of them leaves `parts` at 0
    std::vector<std::string> ignored; ///< EDEN_LIST_DIAG_* set while the diagnostic is off
    [[nodiscard]] bool Valid() const {
        return errors.empty();
    }
};

inline constexpr const char* kDiagVariables[] = {"EDEN_LIST_DIAG_SAMPLE",         "EDEN_LIST_DIAG_SEED",
                                                 "EDEN_LIST_DIAG_BLKCMP_SEED",   "EDEN_LIST_DIAG_BLKCMP_ODDS",
                                                 "EDEN_LIST_DIAG_BLKCMP_BUDGET", "EDEN_LIST_DIAG_BLKCMP_BURST",
                                                 "EDEN_LIST_DIAG_BLKCMP_MAXBYTES"};

[[nodiscard]] inline Config ResolveConfig(const EnvReader& env, bool merge_on = true, std::string grain = {}) {
    Config c;
    c.merge_on = merge_on;
    c.grain = std::move(grain);

    // EDEN_LIST_DIAG.
    const char* const diag = env("EDEN_LIST_DIAG");
    u32 parts = 0;
    if (diag == nullptr) {
        // absent: off, no line (the usual case)
    } else if (diag[0] == '\0') {
        c.errors.push_back("EDEN_LIST_DIAG='' vazia (use 0 para desligar; aceito: 0, 1 ou nomes pop, blk, blkcmp, list, cmd separados por virgula)");
    } else if (std::strcmp(diag, "0") == 0) {
        c.explicit_off = true;
    } else if (std::strcmp(diag, "1") == 0) {
        parts = PartPop | PartBlk | PartList;
    } else {
        const char* p = diag;
        bool bad = false;
        while (true) {
            const char* end = std::strchr(p, ',');
            const std::string item = end != nullptr ? std::string(p, static_cast<size_t>(end - p)) : std::string(p);
            if (item.empty()) {
                c.errors.push_back("EDEN_LIST_DIAG='" + std::string{diag} + "': item vazio na lista");
                bad = true;
            } else if (item == "pop") {
                parts |= PartPop;
            } else if (item == "blk") {
                parts |= PartBlk;
            } else if (item == "blkcmp") {
                parts |= PartBlkcmp;
            } else if (item == "cmd") {
                parts |= PartCmd;
            } else if (item == "list") {
                parts |= PartList;
            } else if (item == "0" || item == "1") {
                c.errors.push_back("EDEN_LIST_DIAG='" + std::string{diag} + "': 0 e 1 nao se misturam com nomes");
                bad = true;
            } else {
                c.errors.push_back("EDEN_LIST_DIAG='" + std::string{diag} + "': nome desconhecido '" + item + "' (aceito: pop, blk, blkcmp, list, cmd)");
                bad = true;
            }
            if (end == nullptr) {
                break;
            }
            p = end + 1;
        }
        if (!bad && (parts & PartBlkcmp) != 0 && (parts & PartBlk) == 0) {
            c.errors.push_back("EDEN_LIST_DIAG='" + std::string{diag} + "': blkcmp exige blk");
        }
    }

    // The EDEN_LIST_DIAG_* variables: read when the diagnostic was asked for (valid or not, so that every problem comes at once);
    // otherwise they are not read, and the ones that are set are listed as ignored.
    const bool asked = diag != nullptr && !c.explicit_off;
    if (asked) {
        const auto number = [&](const char* name, u64 lo, u64 hi, Field& field, const char* accepted) {
            const char* const text = env(name);
            if (text == nullptr) {
                return;
            }
            u64 value = 0;
            std::string why;
            if (ParseNumber(text, lo, hi, value, why)) {
                field.value = value;
                field.from_env = true;
            } else {
                c.errors.push_back(std::string{name} + "='" + text + "': " + why + " (aceito: " + accepted + ")");
            }
        };
        number("EDEN_LIST_DIAG_SAMPLE", 1, u64{1} << 32, c.sample_n, "1..4294967296");
        number("EDEN_LIST_DIAG_SEED", 0, ~u64{0}, c.sample_seed, "qualquer valor de 64 bits");
        c.blkcmp_seed.value = ConfigSplitMix64(c.sample_seed.value ^ 0x626c6b636d70ull); // "blkcmp": uncorrelated with the page predicate
        number("EDEN_LIST_DIAG_BLKCMP_SEED", 0, ~u64{0}, c.blkcmp_seed, "qualquer valor de 64 bits");
        number("EDEN_LIST_DIAG_BLKCMP_ODDS", 1, u64{1} << 32, c.blkcmp_odds, "1..4294967296");
        number("EDEN_LIST_DIAG_BLKCMP_BUDGET", 1, 1'000'000, c.blkcmp_rate, "1..1000000");
        number("EDEN_LIST_DIAG_BLKCMP_BURST", 1, 1'000'000, c.blkcmp_burst, "1..1000000");
        number("EDEN_LIST_DIAG_BLKCMP_MAXBYTES", 64, u64{1} << 24, c.blkcmp_max_bytes, "64..16777216");
    } else {
        c.blkcmp_seed.value = ConfigSplitMix64(c.sample_seed.value ^ 0x626c6b636d70ull);
        for (const char* name : kDiagVariables) {
            if (env(name) != nullptr) {
                c.ignored.emplace_back(name);
            }
        }
    }

    // An error anywhere leaves the whole diagnostic off.
    c.parts = c.errors.empty() ? parts : 0;
    return c;
}

} // namespace VideoCommon::ListDiag
