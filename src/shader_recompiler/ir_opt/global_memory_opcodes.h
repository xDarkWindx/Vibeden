// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstddef>
#include <string_view>

#include "common/common_types.h"
#include "shader_recompiler/exception.h"
#include "shader_recompiler/frontend/ir/opcodes.h"

// The global memory opcodes of the IR, in one table (docs/architecture-plan.md 12.6, R2). Before it, four switches of
// global_memory_to_storage_buffer_pass.cpp (IsGlobalMemory, IsGlobalMemoryWrite, GlobalToStorage, GlobalWriteWidth)
// and the pass's Replace each listed the family by hand, and an opcode missing from one of them fell into a
// `default: return false` and stayed global, untracked and silent. Every function of the family now reads this table,
// and the build fails (static_assert below) when an opcode of opcodes.inc whose name contains "Global" has no row, or a
// row's storage opcode is not the same name with "Storage" for "Global". The test
// (src/tests/video_core/global_memory_opcodes.cpp) compares the functions with frozen copies of the old switches for
// every opcode. IR::Inst::MayHaveSideEffects (microinstruction.cpp) keeps its own list of every family with side
// effects; the test checks that its global entries are the Write and Atomic rows here.
namespace Shader::Optimization::GlobalMemory {

enum class Kind : u8 {
    Load,   ///< reads only; replaced by the storage load
    Write,  ///< a store; replaced by the storage store, the global one removed
    Atomic, ///< reads and writes; replaced by the storage atomic, which takes over its uses
};

struct Row {
    IR::Opcode global;
    IR::Opcode storage; ///< the storage buffer opcode the pass replaces it with
    Kind kind;
    u32 write_width; ///< bytes a Write or an Atomic writes from its address; 0 for a Load
};

// In the order of the old GlobalToStorage switch.
inline constexpr std::array ROWS{
    Row{IR::Opcode::LoadGlobalS8, IR::Opcode::LoadStorageS8, Kind::Load, 0},
    Row{IR::Opcode::LoadGlobalU8, IR::Opcode::LoadStorageU8, Kind::Load, 0},
    Row{IR::Opcode::LoadGlobalS16, IR::Opcode::LoadStorageS16, Kind::Load, 0},
    Row{IR::Opcode::LoadGlobalU16, IR::Opcode::LoadStorageU16, Kind::Load, 0},
    Row{IR::Opcode::LoadGlobal32, IR::Opcode::LoadStorage32, Kind::Load, 0},
    Row{IR::Opcode::LoadGlobal64, IR::Opcode::LoadStorage64, Kind::Load, 0},
    Row{IR::Opcode::LoadGlobal128, IR::Opcode::LoadStorage128, Kind::Load, 0},
    Row{IR::Opcode::WriteGlobalS8, IR::Opcode::WriteStorageS8, Kind::Write, 1},
    Row{IR::Opcode::WriteGlobalU8, IR::Opcode::WriteStorageU8, Kind::Write, 1},
    Row{IR::Opcode::WriteGlobalS16, IR::Opcode::WriteStorageS16, Kind::Write, 2},
    Row{IR::Opcode::WriteGlobalU16, IR::Opcode::WriteStorageU16, Kind::Write, 2},
    Row{IR::Opcode::WriteGlobal32, IR::Opcode::WriteStorage32, Kind::Write, 4},
    Row{IR::Opcode::WriteGlobal64, IR::Opcode::WriteStorage64, Kind::Write, 8},
    Row{IR::Opcode::WriteGlobal128, IR::Opcode::WriteStorage128, Kind::Write, 16},
    Row{IR::Opcode::GlobalAtomicIAdd32, IR::Opcode::StorageAtomicIAdd32, Kind::Atomic, 4},
    Row{IR::Opcode::GlobalAtomicSMin32, IR::Opcode::StorageAtomicSMin32, Kind::Atomic, 4},
    Row{IR::Opcode::GlobalAtomicUMin32, IR::Opcode::StorageAtomicUMin32, Kind::Atomic, 4},
    Row{IR::Opcode::GlobalAtomicSMax32, IR::Opcode::StorageAtomicSMax32, Kind::Atomic, 4},
    Row{IR::Opcode::GlobalAtomicUMax32, IR::Opcode::StorageAtomicUMax32, Kind::Atomic, 4},
    Row{IR::Opcode::GlobalAtomicInc32, IR::Opcode::StorageAtomicInc32, Kind::Atomic, 4},
    Row{IR::Opcode::GlobalAtomicDec32, IR::Opcode::StorageAtomicDec32, Kind::Atomic, 4},
    Row{IR::Opcode::GlobalAtomicAnd32, IR::Opcode::StorageAtomicAnd32, Kind::Atomic, 4},
    Row{IR::Opcode::GlobalAtomicOr32, IR::Opcode::StorageAtomicOr32, Kind::Atomic, 4},
    Row{IR::Opcode::GlobalAtomicXor32, IR::Opcode::StorageAtomicXor32, Kind::Atomic, 4},
    Row{IR::Opcode::GlobalAtomicExchange32, IR::Opcode::StorageAtomicExchange32, Kind::Atomic, 4},
    Row{IR::Opcode::GlobalAtomicCompareExchange32, IR::Opcode::StorageAtomicCompareExchange32, Kind::Atomic, 4},
    Row{IR::Opcode::GlobalAtomicIAdd64, IR::Opcode::StorageAtomicIAdd64, Kind::Atomic, 8},
    Row{IR::Opcode::GlobalAtomicSMin64, IR::Opcode::StorageAtomicSMin64, Kind::Atomic, 8},
    Row{IR::Opcode::GlobalAtomicUMin64, IR::Opcode::StorageAtomicUMin64, Kind::Atomic, 8},
    Row{IR::Opcode::GlobalAtomicSMax64, IR::Opcode::StorageAtomicSMax64, Kind::Atomic, 8},
    Row{IR::Opcode::GlobalAtomicUMax64, IR::Opcode::StorageAtomicUMax64, Kind::Atomic, 8},
    Row{IR::Opcode::GlobalAtomicAnd64, IR::Opcode::StorageAtomicAnd64, Kind::Atomic, 8},
    Row{IR::Opcode::GlobalAtomicOr64, IR::Opcode::StorageAtomicOr64, Kind::Atomic, 8},
    Row{IR::Opcode::GlobalAtomicXor64, IR::Opcode::StorageAtomicXor64, Kind::Atomic, 8},
    Row{IR::Opcode::GlobalAtomicExchange64, IR::Opcode::StorageAtomicExchange64, Kind::Atomic, 8},
    Row{IR::Opcode::GlobalAtomicIAdd32x2, IR::Opcode::StorageAtomicIAdd32x2, Kind::Atomic, 8},
    Row{IR::Opcode::GlobalAtomicSMin32x2, IR::Opcode::StorageAtomicSMin32x2, Kind::Atomic, 8},
    Row{IR::Opcode::GlobalAtomicUMin32x2, IR::Opcode::StorageAtomicUMin32x2, Kind::Atomic, 8},
    Row{IR::Opcode::GlobalAtomicSMax32x2, IR::Opcode::StorageAtomicSMax32x2, Kind::Atomic, 8},
    Row{IR::Opcode::GlobalAtomicUMax32x2, IR::Opcode::StorageAtomicUMax32x2, Kind::Atomic, 8},
    Row{IR::Opcode::GlobalAtomicAnd32x2, IR::Opcode::StorageAtomicAnd32x2, Kind::Atomic, 8},
    Row{IR::Opcode::GlobalAtomicOr32x2, IR::Opcode::StorageAtomicOr32x2, Kind::Atomic, 8},
    Row{IR::Opcode::GlobalAtomicXor32x2, IR::Opcode::StorageAtomicXor32x2, Kind::Atomic, 8},
    Row{IR::Opcode::GlobalAtomicExchange32x2, IR::Opcode::StorageAtomicExchange32x2, Kind::Atomic, 8},
    Row{IR::Opcode::GlobalAtomicAddF32, IR::Opcode::StorageAtomicAddF32, Kind::Atomic, 4},
    Row{IR::Opcode::GlobalAtomicAddF16x2, IR::Opcode::StorageAtomicAddF16x2, Kind::Atomic, 4},
    Row{IR::Opcode::GlobalAtomicMinF16x2, IR::Opcode::StorageAtomicMinF16x2, Kind::Atomic, 4},
    Row{IR::Opcode::GlobalAtomicMaxF16x2, IR::Opcode::StorageAtomicMaxF16x2, Kind::Atomic, 4},
    Row{IR::Opcode::GlobalAtomicAddF32x2, IR::Opcode::StorageAtomicAddF32x2, Kind::Atomic, 8},
    Row{IR::Opcode::GlobalAtomicMinF32x2, IR::Opcode::StorageAtomicMinF32x2, Kind::Atomic, 8},
    Row{IR::Opcode::GlobalAtomicMaxF32x2, IR::Opcode::StorageAtomicMaxF32x2, Kind::Atomic, 8},
};

namespace Detail {
inline constexpr std::array<std::string_view, IR::NUM_OPCODES> NAMES{
#define OPCODE(name, ...) std::string_view{#name},
#include "shader_recompiler/frontend/ir/opcodes.inc"
#undef OPCODE
};

inline constexpr u8 NO_ROW = 0xff;
static_assert(ROWS.size() < NO_ROW);

/// Row index per opcode, NO_ROW for an opcode outside the family; the last row wins for an opcode listed twice, which
/// TableMatchesOpcodes refuses.
inline constexpr std::array<u8, IR::NUM_OPCODES> INDEX = [] {
    std::array<u8, IR::NUM_OPCODES> index{};
    index.fill(NO_ROW);
    for (size_t row = 0; row < ROWS.size(); ++row) {
        index[static_cast<size_t>(ROWS[row].global)] = static_cast<u8>(row);
    }
    return index;
}();

constexpr bool Contains(std::string_view text, std::string_view part) {
    return text.find(part) != std::string_view::npos;
}

/// The table against opcodes.inc: one row per opcode named "...Global...", each storage opcode the same name with
/// "Storage" for "Global", the kind from the name, a width exactly where something is written.
consteval bool TableMatchesOpcodes() {
    size_t global_opcodes = 0;
    for (const std::string_view name : NAMES) {
        global_opcodes += Contains(name, "Global") ? 1 : 0;
    }
    if (global_opcodes != ROWS.size()) {
        return false;
    }
    for (size_t row = 0; row < ROWS.size(); ++row) {
        const Row& r = ROWS[row];
        if (INDEX[static_cast<size_t>(r.global)] != row) {
            return false; // listed twice
        }
        const std::string_view global = NAMES[static_cast<size_t>(r.global)];
        const std::string_view storage = NAMES[static_cast<size_t>(r.storage)];
        const size_t at = global.find("Global");
        if (at == std::string_view::npos) {
            return false;
        }
        if (storage.size() != global.size() + 1 || storage.substr(0, at) != global.substr(0, at) ||
            storage.substr(at, 7) != "Storage" || storage.substr(at + 7) != global.substr(at + 6)) {
            return false;
        }
        const Kind kind = global.starts_with("Load")    ? Kind::Load
                          : global.starts_with("Write") ? Kind::Write
                                                        : Kind::Atomic;
        if (r.kind != kind || (kind == Kind::Atomic) != Contains(global, "Atomic")) {
            return false;
        }
        if ((r.kind == Kind::Load) != (r.write_width == 0)) {
            return false;
        }
    }
    return true;
}
static_assert(TableMatchesOpcodes(), "opcodes.inc and the global memory table disagree: an opcode named ...Global... "
                                     "without its row, a row twice, or a storage pair, kind or width that does not fit");
} // namespace Detail

/// The row of a global memory opcode, nullptr for any other opcode.
[[nodiscard]] constexpr const Row* Find(IR::Opcode opcode) noexcept {
    const u8 row = Detail::INDEX[static_cast<size_t>(opcode)];
    return row == Detail::NO_ROW ? nullptr : &ROWS[row];
}

/// True for every global memory opcode (load, store or atomic).
[[nodiscard]] constexpr bool IsGlobalMemory(IR::Opcode opcode) noexcept {
    return Find(opcode) != nullptr;
}

/// True for a global store or atomic.
[[nodiscard]] constexpr bool IsGlobalMemoryWrite(IR::Opcode opcode) noexcept {
    const Row* const row = Find(opcode);
    return row != nullptr && row->kind != Kind::Load;
}

/// The storage buffer opcode of a global memory opcode; any other opcode throws.
[[nodiscard]] inline IR::Opcode GlobalToStorage(IR::Opcode opcode) {
    const Row* const row = Find(opcode);
    if (row == nullptr) {
        throw InvalidArgument("Invalid global memory opcode {}", opcode);
    }
    return row->storage;
}

/// Bytes a global store or atomic writes from its address; any other opcode, a load included, throws.
[[nodiscard]] inline u32 GlobalWriteWidth(IR::Opcode opcode) {
    const Row* const row = Find(opcode);
    if (row == nullptr || row->kind == Kind::Load) {
        throw InvalidArgument("Invalid global memory write opcode {}", opcode);
    }
    return row->write_width;
}

} // namespace Shader::Optimization::GlobalMemory
