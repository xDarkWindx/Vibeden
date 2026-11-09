// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>
#include "common/common_types.h"

namespace Shader::Ampere {

/// Result of parsing EDEN_NATIVE_SKIP_HASH. A non-empty error means the whole key is ignored (all or nothing).
struct SkipHashList {
    std::vector<u64> hashes;
    std::string error;

    [[nodiscard]] bool Contains(u64 hash) const {
        return std::find(hashes.begin(), hashes.end(), hash) != hashes.end();
    }
};

/// Parses "<hex>[,<hex>...]": 1 to 16 hex digits per token, optional 0x prefix, surrounding blanks allowed.
/// A null or empty value is "off" (no hashes, no error); an empty token, a non-hex character or more than 16
/// digits is an error and yields no hashes (diagnostic switch: a typo must not skip a subset).
/// Diagnostic only (docs/ocarina-plan.md O1h): remove when S7 closes.
inline SkipHashList ParseSkipHashList(const char* value) {
    SkipHashList list;
    if (value == nullptr || *value == '\0') return list;
    std::string_view rest{value};
    for (;;) {
        const size_t comma = rest.find(',');
        std::string_view token = rest.substr(0, comma);
        while (!token.empty() && (token.front() == ' ' || token.front() == '\t')) token.remove_prefix(1);
        while (!token.empty() && (token.back() == ' ' || token.back() == '\t')) token.remove_suffix(1);
        if (token.size() > 2 && token[0] == '0' && (token[1] == 'x' || token[1] == 'X')) token.remove_prefix(2);
        u64 hash = 0;
        bool valid = !token.empty() && token.size() <= 16;
        for (const char c : token) {
            const u32 digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
                            : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 16U;
            if (digit == 16U) { valid = false; break; }
            hash = (hash << 4) | digit;
        }
        if (!valid) {
            list.hashes.clear();
            list.error = "invalid hash token \"" + std::string{token} + "\" in EDEN_NATIVE_SKIP_HASH";
            return list;
        }
        list.hashes.push_back(hash);
        if (comma == std::string_view::npos) return list;
        rest.remove_prefix(comma + 1);
    }
}

} // namespace Shader::Ampere
