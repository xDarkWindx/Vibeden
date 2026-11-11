// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <optional>
#include <span>

#include "common/common_types.h"

namespace Shader {

/// A record index computed for each draw (docs/native-shader-gaps.md S13.25 and S13.28). The expression of the index of a
/// buffer-backed texture handle, when it is made only of constants and constant buffer words (they are one per draw),
/// is kept as a small program: a stack machine over 32-bit words, in `Info::index_programs`. Operands follow the operation
/// code in the program; values are popped right operand first. The idea of a per-draw handle program is Frizti/Fritchii's
/// (f66ea63, shader_info.h HandleOp); this one carries the index only, has no storage read and no shared subexpression,
/// and reports an undefined result instead of making one up.
enum class IndexOp : u32 {
    Immediate,   ///< value
    Cbuf,        ///< index, offset: the constant buffer word (the builder only emits an aligned offset)
    CbufDynamic, ///< index: the word that holds the popped byte offset (aligned down, as the shader's read is)
    Add, Sub, Mul, Neg, And, Or, Xor, Not,
    Shl, Shr, Sar,
    BitFieldU, ///< base, offset, count (popped in that order from the right): unsigned extraction
    BitFieldS, ///< the signed one
    UMin, UMax, SMin, SMax,
    SLt, SLe, SGt, SGe, ULt, ULe, UGt, UGe, Eq, Ne,
    LAnd, LOr, LXor, LNot,
    Select, ///< condition, true value, false value
};

/// The most nodes (operations and operands that push a value) a program may have, which also bounds its stack. The
/// largest index measured in the Ocarina dump has 7 (S13.27).
inline constexpr u32 MAX_INDEX_PROGRAM_NODES = 64;

/// Runs an index program. `read_cbuf(index, offset)` returns the word of a constant buffer (zero for one that is not
/// bound, which is the caller's contract). Returns nothing when the result is undefined or the program is malformed:
/// a shift by 32 or more, a bit field outside the word (the cases the translator's constant folder rejects as undefined,
/// constant_propagation_pass.cpp), a stack that underflows or overflows, an unknown operation or a leftover value. The
/// caller counts that and does not use a value (nothing is made up). Sums and products wrap at 32 bits.
template <typename ReadCbuf>
[[nodiscard]] std::optional<u32> EvaluateIndexProgram(std::span<const u32> code, ReadCbuf&& read_cbuf) {
    // Not cleared: only what was pushed is read, and a program has at most MAX_INDEX_PROGRAM_NODES values.
    std::array<u32, MAX_INDEX_PROGRAM_NODES> stack;
    size_t size = 0;
    bool failed = false;
    const auto pop = [&]() -> u32 {
        if (size == 0) {
            failed = true;
            return 0;
        }
        return stack[--size];
    };
    const auto push = [&](u32 value) {
        if (size == stack.size()) {
            failed = true;
            return;
        }
        stack[size++] = value;
    };
    for (size_t pc = 0; pc < code.size() && !failed;) {
        const auto op = static_cast<IndexOp>(code[pc++]);
        const auto operand = [&]() -> u32 {
            if (pc >= code.size()) {
                failed = true;
                return 0;
            }
            return code[pc++];
        };
        switch (op) {
        case IndexOp::Immediate:
            push(operand());
            break;
        case IndexOp::Cbuf: {
            const u32 index = operand();
            const u32 offset = operand();
            push(read_cbuf(index, offset));
            break;
        }
        case IndexOp::CbufDynamic: {
            const u32 index = operand();
            // The shader reads the aligned word: the backend divides a computed offset by the width of the element.
            push(read_cbuf(index, pop() & ~3U));
            break;
        }
        case IndexOp::Neg: push(0U - pop()); break;
        case IndexOp::Not: push(~pop()); break;
        case IndexOp::LNot: push(pop() == 0 ? 1U : 0U); break;
        case IndexOp::BitFieldU: {
            const u32 count = pop(), offset = pop(), base = pop();
            if (u64{offset} + u64{count} > 32) {
                return std::nullopt;
            }
            const u32 mask = count == 32 ? ~0U : (1U << count) - 1U;
            push(offset == 32 ? 0U : (base >> offset) & mask);
            break;
        }
        case IndexOp::BitFieldS: {
            const u32 count = pop(), offset = pop(), base = pop();
            const u64 back_shift = u64{offset} + u64{count};
            // The same cases as the folder: a field that is empty or ends past the word has no defined result.
            if (back_shift > 32 || back_shift == 0 || count == 0) {
                return std::nullopt;
            }
            push(static_cast<u32>((static_cast<s32>(base << (32 - back_shift))) >> (32 - count)));
            break;
        }
        case IndexOp::Select: {
            const u32 false_value = pop(), true_value = pop(), condition = pop();
            push(condition != 0 ? true_value : false_value);
            break;
        }
        case IndexOp::Add: case IndexOp::Sub: case IndexOp::Mul: case IndexOp::And: case IndexOp::Or:
        case IndexOp::Xor: case IndexOp::Shl: case IndexOp::Shr: case IndexOp::Sar:
        case IndexOp::UMin: case IndexOp::UMax: case IndexOp::SMin: case IndexOp::SMax:
        case IndexOp::SLt: case IndexOp::SLe: case IndexOp::SGt: case IndexOp::SGe:
        case IndexOp::ULt: case IndexOp::ULe: case IndexOp::UGt: case IndexOp::UGe:
        case IndexOp::Eq: case IndexOp::Ne: case IndexOp::LAnd: case IndexOp::LOr: case IndexOp::LXor: {
            const u32 b = pop(), a = pop();
            const auto sa = static_cast<s32>(a), sb = static_cast<s32>(b);
            switch (op) {
            case IndexOp::Add: push(a + b); break;
            case IndexOp::Sub: push(a - b); break;
            case IndexOp::Mul: push(a * b); break;
            case IndexOp::And: push(a & b); break;
            case IndexOp::Or: push(a | b); break;
            case IndexOp::Xor: push(a ^ b); break;
            case IndexOp::Shl:
            case IndexOp::Shr:
            case IndexOp::Sar:
                // The result of a shift by the width or more is undefined in SPIR-V.
                if (b >= 32) {
                    return std::nullopt;
                }
                push(op == IndexOp::Shl ? a << b : op == IndexOp::Shr ? a >> b : static_cast<u32>(sa >> b));
                break;
            case IndexOp::UMin: push(a < b ? a : b); break;
            case IndexOp::UMax: push(a > b ? a : b); break;
            case IndexOp::SMin: push(static_cast<u32>(sa < sb ? sa : sb)); break;
            case IndexOp::SMax: push(static_cast<u32>(sa > sb ? sa : sb)); break;
            case IndexOp::SLt: push(sa < sb); break;
            case IndexOp::SLe: push(sa <= sb); break;
            case IndexOp::SGt: push(sa > sb); break;
            case IndexOp::SGe: push(sa >= sb); break;
            case IndexOp::ULt: push(a < b); break;
            case IndexOp::ULe: push(a <= b); break;
            case IndexOp::UGt: push(a > b); break;
            case IndexOp::UGe: push(a >= b); break;
            case IndexOp::Eq: push(a == b); break;
            case IndexOp::Ne: push(a != b); break;
            case IndexOp::LAnd: push(a != 0 && b != 0); break;
            case IndexOp::LOr: push(a != 0 || b != 0); break;
            case IndexOp::LXor: push((a != 0) != (b != 0)); break;
            default: failed = true; break;
            }
            break;
        }
        default:
            failed = true; // an operation code this evaluator does not know
            break;
        }
    }
    if (failed || size != 1) {
        return std::nullopt;
    }
    return stack[0];
}

} // namespace Shader
