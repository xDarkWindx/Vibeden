// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <locale>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

// S15-D33 (docs/native-shader-gaps.md S15.52): the environment of a dumped shader program, written by DumpImpl beside
// its .ash as <title>_<hash>_<stage>.env and read back by the [.native-shader-captured] case, so that the cloud
// translates a dumped program with the start address, workgroup, memory sizes and constant buffer reads the emulator
// used. Without it a result that depends on them (an indirect branch tracked through a constant buffer) is no evidence.
// Pure on purpose (text and integers): the writer in video_core and the reader in the test share this one format.
namespace VideoCommon::ShaderDumpEnv {

struct CbufRead {
    std::uint32_t bank{};
    std::uint32_t offset{};
    std::uint32_t value{};
    friend bool operator==(const CbufRead&, const CbufRead&) = default;
};

struct Env {
    std::uint32_t start_address{};      ///< where the CFG starts (Environment::StartAddress)
    std::uint32_t initial_offset{};     ///< where the .ash begins in the program's address space
    std::uint32_t local_memory_size{};
    std::uint32_t shared_memory_size{};
    std::array<std::uint32_t, 3> workgroup_size{};
    std::uint32_t texture_bound{};
    std::vector<CbufRead> cbuf_reads;   ///< every constant buffer word the emulator read, sorted by bank and offset
    friend bool operator==(const Env&, const Env&) = default;
};

inline constexpr std::string_view Magic{"vibeden-shader-env 1"};

/// The bank of a cbuf_values key of the shader environments (MakeCbufKey: bank in the high word).
[[nodiscard]] constexpr CbufRead FromKey(std::uint64_t key, std::uint32_t value) {
    return {static_cast<std::uint32_t>(key >> 32), static_cast<std::uint32_t>(key), value};
}

[[nodiscard]] inline std::string Format(Env env) {
    std::ranges::sort(env.cbuf_reads, [](const CbufRead& a, const CbufRead& b) {
        return a.bank != b.bank ? a.bank < b.bank : a.offset < b.offset;
    });
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << Magic << '\n' << std::hex << std::showbase;
    out << "start_address " << env.start_address << '\n';
    out << "initial_offset " << env.initial_offset << '\n';
    out << "local_memory_size " << env.local_memory_size << '\n';
    out << "shared_memory_size " << env.shared_memory_size << '\n';
    out << std::dec << std::noshowbase;
    out << "workgroup_size " << env.workgroup_size[0] << ' ' << env.workgroup_size[1] << ' ' << env.workgroup_size[2]
        << '\n';
    out << "texture_bound " << env.texture_bound << '\n';
    for (const CbufRead& read : env.cbuf_reads) {
        out << "cbuf " << read.bank << std::hex << std::showbase << ' ' << read.offset << ' ' << read.value
            << std::dec << std::noshowbase << '\n';
    }
    out << "end\n";
    return out.str();
}

/// The parsed environment, or the first line it could not read (a truncated file has no "end": refused, not partial).
struct Parsed {
    std::optional<Env> env;
    std::string error;
};

[[nodiscard]] inline Parsed Parse(std::string_view text) {
    const auto number = [](std::string_view word, std::uint32_t& value) {
        int base = 10;
        if (word.starts_with("0x")) {
            word.remove_prefix(2);
            base = 16;
        }
        const auto [end, code] = std::from_chars(word.data(), word.data() + word.size(), value, base);
        return code == std::errc{} && end == word.data() + word.size() && !word.empty();
    };
    std::vector<std::string_view> lines;
    for (std::size_t begin = 0; begin < text.size();) {
        const std::size_t end = std::min(text.find('\n', begin), text.size());
        lines.push_back(text.substr(begin, end - begin));
        begin = end + 1;
    }
    if (lines.empty() || lines.front() != Magic) {
        return {{}, "not a shader environment (first line is not \"" + std::string{Magic} + "\")"};
    }
    Env env;
    std::array<bool, 6> seen{};
    for (std::size_t index = 1; index < lines.size(); ++index) {
        const std::string_view line{lines[index]};
        std::vector<std::string_view> words;
        for (std::size_t begin = 0; begin < line.size();) {
            const std::size_t end = std::min(line.find(' ', begin), line.size());
            if (end > begin) {
                words.push_back(line.substr(begin, end - begin));
            }
            begin = end + 1;
        }
        const auto bad = [&] { return Parsed{{}, "line " + std::to_string(index + 1) + ": " + std::string{line}}; };
        if (words.empty()) {
            return bad();
        }
        const std::string_view key{words[0]};
        if (key == "end") {
            if (words.size() != 1 || std::ranges::find(seen, false) != seen.end()) {
                return {{}, "line " + std::to_string(index + 1) + ": end before every field"};
            }
            return {env, {}};
        }
        static constexpr std::array<std::string_view, 6> scalar_keys{
            "start_address", "initial_offset", "local_memory_size", "shared_memory_size", "workgroup_size",
            "texture_bound"};
        const auto scalar = std::ranges::find(scalar_keys, key);
        if (scalar != scalar_keys.end()) {
            const auto field = static_cast<std::size_t>(scalar - scalar_keys.begin());
            const std::size_t count = key == "workgroup_size" ? 3 : 1;
            if (seen[field] || words.size() != count + 1) {
                return bad();
            }
            std::array<std::uint32_t, 3> values{};
            for (std::size_t word = 0; word < count; ++word) {
                if (!number(words[word + 1], values[word])) {
                    return bad();
                }
            }
            seen[field] = true;
            switch (field) {
            case 0: env.start_address = values[0]; break;
            case 1: env.initial_offset = values[0]; break;
            case 2: env.local_memory_size = values[0]; break;
            case 3: env.shared_memory_size = values[0]; break;
            case 4: env.workgroup_size = values; break;
            default: env.texture_bound = values[0]; break;
            }
            continue;
        }
        CbufRead read;
        if (key != "cbuf" || words.size() != 4 || !number(words[1], read.bank) || !number(words[2], read.offset) ||
            !number(words[3], read.value)) {
            return bad();
        }
        env.cbuf_reads.push_back(read);
    }
    return {{}, "no \"end\" line (truncated)"};
}

} // namespace VideoCommon::ShaderDumpEnv
