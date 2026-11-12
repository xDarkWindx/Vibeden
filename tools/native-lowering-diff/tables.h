// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// Maps each captured BRX table onto the constant-buffer words the real tracker reads for that branch.
#pragma once
#include <map>
#include <sstream>
#include <fstream>
#include <filesystem>
#include "shader_recompiler/frontend/maxwell/indirect_branch_table_track.h"
struct BrxTable { u32 branch; std::vector<u32> words; };
inline std::vector<BrxTable> ReadTables(const std::filesystem::path& bin) {
    std::vector<BrxTable> tables;
    std::ifstream t(bin.parent_path() / (bin.stem().string() + ".txt"));
    std::string line;
    while (std::getline(t, line)) {
        std::istringstream in(line); std::string w; in >> w;
        if (w != "branch") continue;
        BrxTable table{};
        in >> table.branch >> w;
        while (in >> w && w != "targets") table.words.push_back(static_cast<u32>(std::stoul(w, nullptr, 16)));
        tables.push_back(std::move(table));
    }
    return tables;
}
// Returns an error text, empty on success.
inline std::string FillTables(Shader::Environment& env, std::map<std::pair<u32, u32>, u32>& cbuf,
                              const std::vector<BrxTable>& tables, const std::vector<u64>& lowered,
                              const std::vector<u32>& offsets, const std::map<u32, u32>& word_of_lowered) {
    for (const auto& table : tables) {
        if (table.branch >= offsets.size()) return "table branch out of range";
        const u32 end = table.branch + 1 < offsets.size() ? offsets[table.branch + 1] : static_cast<u32>(lowered.size());
        u32 k = offsets[table.branch];
        while (k < end && (lowered[k] >> 52) != 0xe25) ++k;
        if (k == end) return "no lowered BRX";
        const auto info = Shader::Maxwell::TrackIndirectBranchTable(env, Shader::Maxwell::Location{word_of_lowered.at(k) * 8},
                                                                    Shader::Maxwell::Location{0x50});
        if (!info) return "tracker failed";
        if (info->num_entries < table.words.size()) return "table size mismatch";
        for (u32 i = 0; i < table.words.size(); ++i) cbuf[{info->cbuf_index, info->cbuf_offset + i * 4}] = table.words[i];
    }
    return {};
}
