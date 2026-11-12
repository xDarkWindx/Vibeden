// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The captured BRX tables of a dumped native program (<key>_brx_stage<N>.bin and .txt, shader_environment.cpp), placed
// where the emulator reads them at run time: each table's constant buffer bank and offset come from the Maxwell tracker
// (TrackIndirectBranchTable) on the lowered code, as the game's own environment answers them (S15.21, commit 1; the same
// method as the S15.16 prototype, tools/native-lowering-diff/s15b2b-proto/tables.h on branch tempo-s15b2b).
#pragma once
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>
#include "shader_recompiler/environment.h"
#include "shader_recompiler/frontend/maxwell/indirect_branch_table_track.h"

struct BrxTable {
    u32 branch{};
    std::vector<u32> words;
    std::vector<u32> targets; ///< As the .txt gives them (instruction indices)
};
struct BrxFile {
    u32 base{};
    u32 header{};
    std::vector<BrxTable> tables;
};

inline BrxFile ReadBrxFile(const std::filesystem::path& bin) {
    BrxFile file;
    std::ifstream t(bin.parent_path() / (bin.stem().string() + ".txt"));
    std::string line;
    while (std::getline(t, line)) {
        std::istringstream in(line);
        std::string w;
        in >> w;
        if (w == "base") {
            std::string base, extended_key, extended, header_key, header;
            in >> base >> extended_key >> extended >> header_key >> header;
            file.base = static_cast<u32>(std::stoul(base, nullptr, 0));
            file.header = static_cast<u32>(std::stoul(header, nullptr, 0));
        } else if (w == "branch") {
            BrxTable table{};
            in >> table.branch >> w; // "words"
            while (in >> w && w != "targets") table.words.push_back(static_cast<u32>(std::stoul(w, nullptr, 0)));
            while (in >> w) table.targets.push_back(static_cast<u32>(std::stoul(w)));
            file.tables.push_back(std::move(table));
        }
    }
    return file;
}

/// How the .txt targets of one program relate to its table words.
struct BrxCheck {
    u32 tables{};
    u32 tracked{};          ///< Tables the Maxwell tracker found on the lowered BRX
    u32 targets_word{};     ///< Tables whose .txt targets are word / 16 (what the Maxwell CFG branches to)
    u32 targets_base{};     ///< ... are (word - base) / 16 (the capture's convention)
    std::string error;      ///< Empty when every table was placed
};

/// Fills `cbuf` with each table's words at the bank and offset the tracker reads for its BRX. `offsets` is
/// LoweredProgram::source_instruction_offsets; `word_of_lowered` maps a lowered instruction to its word in `code`.
inline BrxCheck PlaceBrxTables(Shader::Environment& env, std::map<std::pair<u32, u32>, u32>& cbuf, const BrxFile& file,
                               const std::vector<u64>& lowered, const std::vector<u32>& offsets,
                               const std::vector<u32>& word_of_lowered) {
    BrxCheck check{};
    for (const auto& table : file.tables) {
        ++check.tables;
        std::set<u32> by_word, by_base, given(table.targets.begin(), table.targets.end());
        for (const u32 word : table.words) {
            by_word.insert(word / 16);
            if (word >= file.base) by_base.insert((word - file.base) / 16);
        }
        check.targets_word += by_word == given;
        check.targets_base += by_base == given;
        if (table.branch >= offsets.size()) {
            check.error = "table branch outside the program";
            continue;
        }
        const u32 end = table.branch + 1 < offsets.size() ? offsets[table.branch + 1] : static_cast<u32>(lowered.size());
        u32 k = offsets[table.branch];
        while (k < end && (lowered[k] >> 52) != 0xe25) ++k;
        if (k == end) {
            check.error = "no lowered BRX at the table's branch";
            continue;
        }
        const auto info = Shader::Maxwell::TrackIndirectBranchTable(env, Shader::Maxwell::Location{word_of_lowered[k] * 8},
                                                                    Shader::Maxwell::Location{0x50});
        if (!info) {
            check.error = "the Maxwell tracker found no table";
            continue;
        }
        ++check.tracked;
        if (info->num_entries < table.words.size()) check.error = "table longer than the tracked bound";
        for (u32 i = 0; i < table.words.size(); ++i) cbuf[{info->cbuf_index, info->cbuf_offset + i * 4}] = table.words[i];
    }
    return check;
}
