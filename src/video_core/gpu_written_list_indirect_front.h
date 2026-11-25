// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "video_core/gpu_written_list_indirect.h"
#include "video_core/macro_effects.h"
#include "video_core/macro_turing.h"

// docs/critical-path-study.md 8.6, SL-5, the compute kind on the split's front (KeplerCompute::FrontRunMacro). Own port
// of xDarkWindx/xLichx 1d471c6, src/video_core/nx2_list_indirect.h (RunTagged, ComputeFront and the holders). The front
// parses placeholders for the words of a carried entry and runs the compute macros that see them in a tagged dry run: a
// tagged value may be moved, stored in the data RAM or emitted as an inline QMD's grid word or a linear inline upload's
// data word, nothing else (no branch, computation or address depends on it). Any other use concretizes the words first: the front reads the slots back
// (drains the split and waits for the host GPU, as "cut" does) and runs the macro on the words, as before.
// What differs from the reference:
//  - The dry run follows OUR interpreter (TuringMacroInterpreter::ExecuteProgram): both ALUs read the register file
//    before either writes it, the FIFO DMA methods (0x154, 0x155, 0x158) are taken by the interpreter, not emitted, and a
//    FIFO DMA read ends the dry run as an escape (it reads guest memory).
//  - The data RAM is the compute engine's own (ours keeps one per engine; the reference shares one per channel with the
//    3D engine), so no 3D macro can read a held word and the reference's 3D check is not needed.
//  - The words an inline upload takes (the reference's owed words) are landed at once on the back: the slot word is
//    copied over the placeholder in the buffer cache, which holds it as GPU-written from then on (every reader binds the
//    buffer, a download brings it to guest memory), instead of patching each reader and landing the word later. Only a
//    linear upload of one line (each word goes whole to one place as it comes); another concretizes (ReadBack::Upload).
//  - The front's holds are counted in the renderer's SlotTable, not in a static array.
namespace VideoCommon::ListIndirect {

using MacroWord = Tegra::TuringMacroInterpreter::Word;
using MacroInstruction = Tegra::TuringMacroInterpreter::Instruction;

/// What a tagged dry run wrote, in order: emits (method, value) and data RAM stores (word, value), `tagged` where the
/// value is a carried word moved there unchanged.
struct TaggedWrite {
    std::uint32_t address;
    std::uint32_t value;
    bool tagged;
    bool operator==(const TaggedWrite&) const = default;
};

struct TaggedRun {
    enum class Outcome : std::uint8_t {
        Done,    ///< Ran to its end: emits and data_ram are what the interpreter does
        Escaped, ///< A tagged value reached something other than a move, a store or an emit
        Failed,  ///< The call fails (as the interpreter fails it): run it the old way
    };
    Outcome status{};
    std::string_view why;
    std::vector<TaggedWrite> emits;
    std::vector<TaggedWrite> data_ram;
    std::size_t consumed{};
};

/// The compute engine's emit refuses the macro methods (KeplerCompute::FrontRunMacro).
inline constexpr std::uint32_t FirstRefusedEmit = 0xe00;

/// A dry run of a compute macro call as TuringMacroInterpreter::ExecuteDecoded runs it, following the carried words:
/// `params` (the load FIFO) with `params_tagged`, the data RAM words as `read_data_ram(word)` returns them (value,
/// tagged; word < 0xc00), the registers as `read_register(address)` (value, tagged; as the engine's read callback). The
/// call's own stores and emits are kept in `run` and read back from there, as the interpreter's go to the data RAM and,
/// through the engine (FrontApply), to its registers. Nothing outside `run` changes.
///
/// A tagged value stays tagged through a move: an ALU operation whose other operand is the identity of the operation and
/// not tagged itself (x + 0, x - 0, x | 0, x ^ 0, x & ~0, the shifts by 0, a merge of no bits, x + 0 + carry with no
/// carry), a register, the data RAM, an emit. Any other use ends the run as Escaped. Every tagged value is then a carried
/// word unchanged: the call takes the same path whatever the words are, and writes them, and only them, where it wrote
/// the tagged values.
template <typename ReadDataRam, typename ReadRegister>
void RunTagged(std::span<const MacroInstruction> code, MacroWord start, std::span<const MacroWord> params,
               std::span<const std::uint8_t> params_tagged, ReadDataRam&& read_data_ram, ReadRegister&& read_register,
               TaggedRun& run) {
    using Word = MacroWord;
    run.status = TaggedRun::Outcome::Failed;
    run.why = {};
    run.emits.clear();
    run.data_ram.clear();
    run.consumed = 0;
    std::array<Word, 24> regs{};
    std::array<bool, 24> regs_tagged{};
    Word initialized{}, carry{}, method{}, increment{};
    Word pc = start, loop_count{}, loop_start{}, loop_end{};
    std::size_t consumed{}, parameter_cursor{};
    Word dma_count{};
    bool end_next{}, stopped{};
    std::string_view error;
    const auto fail = [&](std::string_view message) {
        if (error.empty()) {
            error = message;
        }
    };
    bool escaped{};
    const auto escape = [&](std::string_view why) {
        if (!escaped) {
            escaped = true;
            run.why = why;
        }
    };
    const auto data_ram = [&](Word address) -> std::pair<Word, bool> {
        for (auto it = run.data_ram.rbegin(); it != run.data_ram.rend(); ++it) {
            if (it->address == address) {
                return {it->value, it->tagged};
            }
        }
        return read_data_ram(address);
    };
    const auto register_value = [&](Word address) -> std::pair<Word, bool> {
        for (auto it = run.emits.rbegin(); it != run.emits.rend(); ++it) {
            if (it->address == address) {
                return {it->value, it->tagged};
            }
        }
        return read_register(address);
    };
    constexpr std::size_t data_ram_size = 0xc00;
    for (Word steps = 0; steps < 1000000 && !escaped; ++steps) {
        if (pc >= code.size()) {
            fail("instruction outside uploaded RAM");
            break;
        }
        const MacroInstruction& instruction = code[pc];
        const auto& imm = instruction.imm;
        std::array<Word, 2> load{}, alu{};
        std::array<bool, 2> load_tagged{}, alu_tagged{};
        for (Word lane = 0; lane < 2; ++lane) {
            if (instruction.load_mask & (1U << lane)) {
                if (parameter_cursor >= params.size()) {
                    fail("parameter FIFO underflow");
                    break;
                }
                load_tagged[lane] = parameter_cursor < params_tagged.size() && params_tagged[parameter_cursor] != 0;
                load[lane] = params[parameter_cursor++];
                ++consumed;
            }
        }
        bool operand_tagged{};
        const auto get = [&](Word reg, Word lane) -> Word {
            operand_tagged = false;
            if (reg < 24) {
                if (!(initialized & (1U << reg))) {
                    fail("uninitialized register read");
                }
                operand_tagged = regs_tagged[reg];
                return regs[reg];
            }
            switch (reg) {
            case 24:
                return 0;
            case 25:
                return Word(std::int32_t(std::int16_t(imm[lane])));
            case 26:
                return Word(std::int32_t(std::int16_t(imm[1 - lane])));
            case 27:
                return (imm[0] << 16) | imm[1];
            case 28:
                operand_tagged = load_tagged[0];
                return load[0];
            case 29:
                operand_tagged = load_tagged[1];
                return load[1];
            default:
                fail("invalid source register");
                return 0;
            }
        };
        Word mask = 15;
        if (instruction.predicated) {
            const Word predicate = get(instruction.pred_reg, 0);
            if (operand_tagged) {
                escape("a predicate");
                break;
            }
            mask = instruction.predicate_masks[predicate != 0];
        }
        Word next_pc = pc + 1;
        bool branch_cancels_end{};
        Word executed_mask{};
        for (Word lane = 0; lane < 2 && error.empty() && !escaped; ++lane) {
            if (!(mask & (1U << lane))) {
                continue;
            }
            executed_mask |= 1U << lane;
            const Word x = get(instruction.src_a[lane], lane);
            const bool tx = operand_tagged;
            const Word y = get(instruction.src_b[lane], lane);
            const bool ty = operand_tagged;
            Word value{};
            bool tagged{};
            // A tagged operand moved unchanged: x with y its identity, or y with x its identity (`commutes`).
            const auto move = [&](Word identity, bool commutes, std::string_view what) -> Word {
                if (tx && !ty && y == identity) {
                    tagged = true;
                    return x;
                }
                if (commutes && ty && !tx && x == identity) {
                    tagged = true;
                    return y;
                }
                escape(what);
                return Word{};
            };
            const auto condition = [&](Word comparison) {
                switch (comparison) {
                case 17:
                case 25:
                    return std::int32_t(x) < std::int32_t(y);
                case 18:
                case 26:
                    return x < y;
                case 19:
                case 27:
                    return std::int32_t(x) <= std::int32_t(y);
                case 20:
                case 28:
                    return x <= y;
                default:
                    return x == y;
                }
            };
            const bool any_tagged = tx || ty;
            const Word op = instruction.op[lane];
            switch (op) {
            case 0:
                if (any_tagged) {
                    value = move(0, true, "an addition");
                    carry = 0; // x + 0 never carries
                } else {
                    value = x + y;
                    carry = value < x;
                }
                break;
            case 1:
                if (!any_tagged) {
                    value = x + y + carry;
                } else if (carry == 0) {
                    value = move(0, true, "an addition");
                } else {
                    escape("an addition");
                }
                break;
            case 2:
                if (any_tagged) {
                    value = move(0, false, "a subtraction");
                    carry = 0; // x - 0 never borrows
                } else {
                    value = x - y;
                    carry = value > x;
                }
                break;
            case 3:
                if (!any_tagged) {
                    value = x - y - carry;
                } else if (carry == 0) {
                    value = move(0, false, "a subtraction");
                } else {
                    escape("a subtraction");
                }
                break;
            case 4:
            case 6: {
                if (any_tagged) {
                    escape("a multiplication");
                    break;
                }
                const std::uint64_t a = op == 4 ? std::uint64_t(std::int64_t(std::int32_t(x))) : x;
                const std::uint64_t b = op == 4 ? std::uint64_t(std::int64_t(std::int32_t(y))) : y;
                const auto product = a * b;
                value = Word(product);
                carry = Word(product >> 32);
                break;
            }
            case 5:
                value = carry;
                break;
            case 7:
                if (any_tagged) {
                    escape("an extended operation");
                } else if (x != 0x1000 || y != 1) {
                    fail("unsupported extended operation");
                } else if (dma_count != 0) {
                    escape("a FIFO DMA read"); // It reads guest memory: the dry run does not
                }
                break;
            case 8:
                if (tx) {
                    escape("a leading zero count");
                    break;
                }
                value = Word(std::countl_zero(x));
                break;
            case 9:
            case 10:
            case 11:
                if (any_tagged) {
                    // Shifts take y's low 5 bits: a tagged x moves by a shift of 0.
                    if (tx && !ty && (y & 31) == 0) {
                        value = x;
                        tagged = true;
                    } else {
                        escape("a shift");
                    }
                } else {
                    value = op == 9    ? x << (y & 31)
                            : op == 10 ? x >> (y & 31)
                                       : Word(std::int32_t(x) >> (y & 31));
                }
                break;
            case 12:
                value = any_tagged ? move(~0U, true, "an and") : x & y;
                break;
            case 13:
                if (any_tagged) {
                    escape("a nand");
                    break;
                }
                value = ~(x & y);
                break;
            case 14:
                value = any_tagged ? move(0, true, "an or") : x | y;
                break;
            case 15:
                value = any_tagged ? move(0, true, "an exclusive or") : x ^ y;
                break;
            case 16: {
                const Word dest = (imm[lane] >> 10) & 63, count = (imm[lane] >> 5) & 31;
                const Word source = imm[lane] & 31;
                if (dest >= 32) {
                    fail("invalid merge destination");
                    break;
                }
                const Word bits_mask = (1U << count) - 1;
                if (any_tagged) {
                    // Merging no bits leaves x unchanged; a tagged y never moves whole.
                    if (tx && !ty && count == 0) {
                        value = x;
                        tagged = true;
                    } else {
                        escape("a merge");
                    }
                    break;
                }
                value = (x & ~(bits_mask << dest)) | (((y >> source) & bits_mask) << dest);
                break;
            }
            case 17:
            case 18:
            case 19:
            case 20:
            case 21:
                if (any_tagged) {
                    escape("a comparison");
                    break;
                }
                value = condition(op) ? ~0U : 0;
                break;
            case 22: {
                if (any_tagged) {
                    escape("a register address");
                    break;
                }
                const auto [read, read_tagged] = register_value((x + y) & 0xffff);
                value = read;
                tagged = read_tagged;
                break;
            }
            case 23:
                if (tx) {
                    escape("a loop count");
                    break;
                }
                if (loop_count || imm[lane] < 2) {
                    fail("invalid loop");
                    break;
                }
                if (x == 0) {
                    next_pc = pc + imm[lane];
                    break;
                }
                loop_count = x - 1;
                loop_start = pc;
                loop_end = pc + imm[lane] - 1;
                break;
            case 24:
                next_pc = pc + (imm[lane] & 0x7fff);
                break;
            case 25:
            case 26:
            case 27:
            case 28:
            case 29:
                if (any_tagged) {
                    escape("a branch");
                    break;
                }
                if (condition(op) == bool(imm[lane] & 0x8000)) {
                    const auto offset = std::int32_t(imm[lane] << 19) >> 19;
                    if (offset == -4096) {
                        stopped = true;
                    } else {
                        next_pc = Word(std::int32_t(pc) + offset);
                        branch_cancels_end = (imm[lane] & 0x4000) != 0;
                    }
                }
                break;
            case 30: {
                if (tx) {
                    escape("a data RAM address");
                    break;
                }
                if (x >= data_ram_size) {
                    fail("data RAM read out of bounds");
                    break;
                }
                const auto [read, read_tagged] = data_ram(x);
                value = read;
                tagged = read_tagged;
                break;
            }
            case 31:
                if (tx) {
                    escape("a data RAM address");
                    break;
                }
                if (x >= data_ram_size) {
                    fail("data RAM write out of bounds");
                    break;
                }
                run.data_ram.push_back({x, y, ty});
                break;
            default:
                break;
            }
            alu[lane] = value;
            alu_tagged[lane] = tagged;
            if (instruction.dst[lane] > 24) {
                fail("invalid destination register");
            }
        }
        if (escaped) {
            break;
        }
        for (Word lane = 0; lane < 2; ++lane) {
            if ((executed_mask & (1U << lane)) && instruction.dst[lane] < 24) {
                regs[instruction.dst[lane]] = alu[lane];
                regs_tagged[instruction.dst[lane]] = alu_tagged[lane];
                initialized |= 1U << instruction.dst[lane];
            }
        }
        bool output_tagged{};
        const auto output = [&](Word selector) -> Word {
            output_tagged = false;
            switch (selector) {
            case 1:
                output_tagged = alu_tagged[0];
                return alu[0];
            case 2:
                output_tagged = alu_tagged[1];
                return alu[1];
            case 3:
                output_tagged = load_tagged[0];
                return load[0];
            case 4:
                output_tagged = load_tagged[1];
                return load[1];
            case 5:
                return imm[0];
            case 6:
                return imm[1];
            case 8:
                return imm[0] >> 12;
            case 9:
                return imm[1] >> 12;
            case 10:
                return (imm[0] << 16) | imm[1];
            default:
                fail("invalid output selector");
                return 0;
            }
        };
        for (Word lane = 0; lane < 2 && error.empty() && !escaped; ++lane) {
            if (!(mask & (4U << lane))) {
                continue;
            }
            if (instruction.out_method[lane]) {
                const Word address = output(instruction.out_method[lane]);
                if (output_tagged) {
                    escape("a method");
                    break;
                }
                method = address & 0xfff;
                increment = (address >> 12) & 15;
            }
            if (instruction.out_emit[lane]) {
                const Word value = output(instruction.out_emit[lane]);
                if (error.empty()) {
                    switch (method) {
                    case 0x154:
                    case 0x155:
                    case 0x158:
                        // The interpreter's FIFO DMA registers: an address or a length.
                        if (output_tagged) {
                            escape("a FIFO DMA register");
                        } else if (method == 0x158) {
                            if (value > 1024) {
                                fail("FIFO DMA length out of bounds");
                            } else {
                                dma_count = value;
                            }
                        }
                        break;
                    case 0x156:
                    case 0x157:
                    case 0x159:
                    case 0x15a:
                        fail("unsupported DMA method");
                        break;
                    default:
                        if (method >= FirstRefusedEmit) {
                            fail("unsupported emitted method");
                        } else {
                            run.emits.push_back({method, value, output_tagged});
                        }
                        break;
                    }
                }
                method += increment;
            }
        }
        if (escaped || !error.empty()) {
            break;
        }
        if (end_next || stopped) {
            run.status = TaggedRun::Outcome::Done;
            run.consumed = consumed;
            return;
        }
        end_next = instruction.end_next && !branch_cancels_end;
        if (loop_count && pc == loop_end) {
            --loop_count;
            next_pc = loop_start + 1;
        }
        pc = next_pc;
    }
    run.consumed = consumed;
    if (escaped) {
        run.status = TaggedRun::Outcome::Escaped;
        return;
    }
    run.status = TaggedRun::Outcome::Failed;
    run.why = error.empty() ? std::string_view{"instruction limit exceeded"} : error;
}

/// A data RAM word or a register that holds a carried word: as long as it holds `value`, the placeholder of word
/// PlaceholderWord(value) of slot PlaceholderSlot(value). Anything that writes it another value ends that (checked
/// where it is used, Prune).
struct Holder {
    std::uint32_t address;
    std::uint32_t value;
};

/// The compute class's inline upload data port and the inline QMD's grid words (LOAD_INLINE_QMD_DATA, QMD words 12 to
/// 14), and the methods that load and bind macro code (KeplerCompute::FrontApply).
inline constexpr std::uint32_t UploadLineCount = 0x61;
inline constexpr std::uint32_t UploadExec = 0x6c;
inline constexpr std::uint32_t UploadData = 0x6d;
inline constexpr std::uint32_t InlineQmdGridFirst = 0xc8 + 12;
inline constexpr std::uint32_t InlineQmdGridLast = 0xc8 + 14;
inline constexpr std::uint32_t MacroCodeFirst = 0x45;
inline constexpr std::uint32_t MacroCodeLast = 0x48;

/// Whether every tagged value `run` emits lands where the back takes it over, and no emit of a call that sees carried
/// words loads or binds macro code. The back takes over an inline QMD grid word (it dispatches from the slot) and a data
/// word of a linear inline upload of one line (an owed word: it copies the slot word over it, KeplerCompute::
/// LandListWord), with `registers` the engine's before the call (the run's own emits come first). The data RAM keeps
/// the others. Otherwise the reason the words are concretized.
[[nodiscard]] inline std::optional<ReadBack> Places(const TaggedRun& run, std::span<const std::uint32_t> registers) {
    const auto reg = [&](std::size_t before, std::uint32_t method) {
        for (std::size_t i = before; i-- > 0;) {
            if (run.emits[i].address == method) {
                return run.emits[i].value;
            }
        }
        return method < registers.size() ? registers[method] : 0U;
    };
    for (std::size_t i = 0; i < run.emits.size(); ++i) {
        const TaggedWrite& emit = run.emits[i];
        if (emit.address >= MacroCodeFirst && emit.address <= MacroCodeLast) {
            return ReadBack::MacroCode;
        }
        if (!emit.tagged) {
            continue;
        }
        if (emit.address == UploadData) {
            // As Upload::State::DefersPartialFlush: the word goes whole to one place as it comes (native compute).
            if ((reg(i, UploadExec) & 1) == 0 || reg(i, UploadLineCount) != 1) {
                return ReadBack::Upload;
            }
            continue;
        }
        if (emit.address < InlineQmdGridFirst || emit.address > InlineQmdGridLast) {
            return ReadBack::Sink;
        }
    }
    return std::nullopt;
}

/// The data RAM words and registers a macro can read (MacroEffects::Analyze), by start, for one generation of the code.
class ReadsCache {
public:
    struct Reads {
        bool data_ram_known{};
        bool registers_known{};
        std::vector<std::uint32_t> data_ram;
        std::vector<std::uint32_t> registers;
    };

    [[nodiscard]] const Reads& Get(std::span<const MacroInstruction> code, std::uint64_t generation,
                                   std::uint32_t start) {
        if (generation != code_generation || code.data() != code_data) {
            index.clear();
            reads.clear();
            code_generation = generation;
            code_data = code.data();
        }
        if (start >= index.size()) {
            index.resize(static_cast<std::size_t>(start) + 1, NoEntry);
        }
        if (index[start] == NoEntry) {
            Tegra::MacroEffects::Effects effects = Tegra::MacroEffects::Analyze(code, start);
            reads.push_back({effects.data_ram_reads_known && effects.complete,
                             effects.register_reads_known && effects.complete, std::move(effects.data_ram_reads),
                             std::move(effects.register_reads)});
            index[start] = static_cast<std::uint32_t>(reads.size() - 1);
        }
        return reads[index[start]];
    }

private:
    static constexpr std::uint32_t NoEntry = ~0U;
    std::vector<std::uint32_t> index;
    std::vector<Reads> reads;
    std::uint64_t code_generation{~std::uint64_t{0}};
    const MacroInstruction* code_data{};
};

/// Whether a macro that reads `reads` (any word unless `known`) may read one of `holders`.
[[nodiscard]] inline bool MayRead(bool known, std::span<const std::uint32_t> reads, std::span<const Holder> holders) {
    if (holders.empty()) {
        return false;
    }
    if (!known) {
        return true;
    }
    return std::any_of(holders.begin(), holders.end(), [reads](const Holder& holder) {
        return std::binary_search(reads.begin(), reads.end(), holder.address);
    });
}

/// One compute engine's front while carried words are about (KeplerCompute::FrontRunMacro): the data RAM words and
/// registers that hold placeholders, and the call whose parameters are placeholders. `Context` is the engine's, for one
/// call:
/// - std::span<const MacroInstruction> code; std::uint64_t generation; std::uint32_t start: the call's macro;
/// - std::vector<std::uint32_t>& params; std::span<std::uint32_t> data_ram; std::span<const std::uint32_t> registers;
/// - SlotTable& slot_table;
/// - void Emit(std::uint32_t method, std::uint32_t value): the engine's emit (FrontApply and the split);
/// - void Release(std::uint32_t slot): the front let go of the slot (the back drops the front's hold, after what the
///   front sent);
/// - void ReadSlots(std::span<const std::uint32_t> slots, std::span<std::uint32_t> words): the words, three a slot
///   (drains the split and waits for the host GPU);
/// - void SetRegister(std::uint32_t method, std::uint32_t value): a concretized register, on the front and the back (the
///   upload's data port only on the front: only macros read it back);
/// - void SendOwed(std::uint32_t placeholder): the upload data word just emitted is that placeholder; the back lands the
///   slot word there.
class ComputeFront {
public:
    /// DmaPusher, at an entry of `count` GPU-written words that are all the parameters of the call about to run, with
    /// `slot` acquired for it: whether a dry run of the call with them as tagged parameters leaves them only where the
    /// back takes them over. If so the front holds the slot for the call (Run takes it).
    template <typename Context>
    [[nodiscard]] bool PrepareCall(Context& ctx, std::uint32_t slot, std::uint32_t count, ReadBack& refusal) {
        PruneAll(ctx);
        std::vector<std::uint32_t> params(count);
        for (std::uint32_t k = 0; k < count; ++k) {
            params[k] = Placeholder(slot, k);
        }
        DryRun(ctx, params, true, run);
        if (run.status != TaggedRun::Outcome::Done) {
            refusal = run.status == TaggedRun::Outcome::Escaped ? ReadBack::Escaped : ReadBack::Failed;
            return false;
        }
        if (const std::optional<ReadBack> place = Places(run, ctx.registers)) {
            refusal = *place;
            return false;
        }
        DropPending(ctx);
        pending = PendingCall{slot, count, true};
        ctx.slot_table.FrontHold(slot);
        return true;
    }

    /// Whether a call may need the tagged path: placeholders held or a call prepared.
    [[nodiscard]] bool Busy() const {
        return pending.active || !data_ram_words.empty() || !registers.empty();
    }

    /// The call `ctx` describes, at its last parameter. If it takes the prepared placeholders, or may read a data RAM
    /// word or register that holds one, runs it tagged (its writes go out through ctx) and returns true. Otherwise, and
    /// where its carried words go elsewhere than the back follows them (it concretizes every carried word first:
    /// `concretized` with `reason`), the caller runs it as before (false).
    template <typename Context>
    [[nodiscard]] bool Run(Context& ctx, bool& concretized, ReadBack& reason) {
        concretized = false;
        const bool takes = pending.active && pending.count == ctx.params.size() && TakesPlaceholders(ctx.params);
        if (pending.active && !takes) {
            // Not the call it was prepared for (never expected: the DmaPusher prepares the call whose parameters the
            // entry is): every placeholder about is concretized, the prepared ones in the parameters too.
            ConcretizeAll(ctx);
            concretized = true;
            reason = ReadBack::NotTaken;
            return false;
        }
        if (!takes) {
            if (data_ram_words.empty() && registers.empty()) {
                return false;
            }
            if (!MayReadHeld(ctx)) {
                return false;
            }
            PruneAll(ctx);
            if (!MayReadHeld(ctx)) {
                return false;
            }
        }
        DryRun(ctx, ctx.params, takes, run);
        std::optional<ReadBack> place;
        if (run.status == TaggedRun::Outcome::Done) {
            place = Places(run, ctx.registers);
            if (!place) {
                Commit(ctx);
                if (takes) {
                    DropPending(ctx);
                }
                return true;
            }
        }
        reason = run.status == TaggedRun::Outcome::Escaped  ? ReadBack::Escaped
                 : run.status == TaggedRun::Outcome::Failed ? ReadBack::Failed
                                                            : *place;
        ConcretizeAll(ctx);
        concretized = true;
        return false;
    }

    /// Replaces every carried word the data RAM, the registers and the prepared call's parameters hold by the word
    /// itself, read back from its slot, and lets go of them all.
    template <typename Context>
    void ConcretizeAll(Context& ctx) {
        // The prepared call's placeholders, wherever they are among the parameters (all of them when it takes them).
        const bool params = pending.active;
        slots_read.clear();
        const auto add = [this](std::uint32_t placeholder) {
            const std::uint32_t slot = PlaceholderSlot(placeholder);
            if (std::find(slots_read.begin(), slots_read.end(), slot) == slots_read.end()) {
                slots_read.push_back(slot);
            }
        };
        for (const Holder& holder : data_ram_words) {
            add(holder.value);
        }
        for (const Holder& holder : registers) {
            add(holder.value);
        }
        if (params) {
            add(Placeholder(pending.slot, 0));
        }
        words_read.assign(slots_read.size() * SlotWords, 0);
        if (!slots_read.empty()) {
            ctx.ReadSlots(std::span<const std::uint32_t>{slots_read}, std::span<std::uint32_t>{words_read});
        }
        const auto word = [this](std::uint32_t placeholder) {
            const std::size_t index = static_cast<std::size_t>(
                std::find(slots_read.begin(), slots_read.end(), PlaceholderSlot(placeholder)) - slots_read.begin());
            return words_read[index * SlotWords + PlaceholderWord(placeholder)];
        };
        for (const Holder& holder : data_ram_words) {
            if (ctx.data_ram[holder.address] == holder.value) {
                ctx.data_ram[holder.address] = word(holder.value);
            }
            DropHold(ctx, PlaceholderSlot(holder.value));
        }
        data_ram_words.clear();
        for (const Holder& holder : registers) {
            if (holder.address < ctx.registers.size() && ctx.registers[holder.address] == holder.value) {
                ctx.SetRegister(holder.address, word(holder.value));
            }
            DropHold(ctx, PlaceholderSlot(holder.value));
        }
        registers.clear();
        if (params) {
            for (std::uint32_t& param : ctx.params) {
                if (IsPlaceholder(param) && PlaceholderSlot(param) == pending.slot &&
                    PlaceholderWord(param) < pending.count) {
                    param = word(param);
                }
            }
        }
        DropPending(ctx);
    }

    /// The slots ConcretizeAll read last (statistics).
    [[nodiscard]] std::size_t SlotsRead() const {
        return slots_read.size();
    }
    [[nodiscard]] std::span<const Holder> DataRamWords() const {
        return data_ram_words;
    }
    [[nodiscard]] std::span<const Holder> Registers() const {
        return registers;
    }
    [[nodiscard]] bool Pending() const {
        return pending.active;
    }

private:
    struct PendingCall {
        std::uint32_t slot{};
        std::uint32_t count{};
        bool active{};
    };

    [[nodiscard]] bool TakesPlaceholders(std::span<const std::uint32_t> params) const {
        for (std::uint32_t k = 0; k < pending.count; ++k) {
            if (params[k] != Placeholder(pending.slot, k)) {
                return false;
            }
        }
        return true;
    }

    template <typename Context>
    void DropHold(Context& ctx, std::uint32_t slot) {
        if (ctx.slot_table.FrontDrop(slot)) {
            ctx.Release(slot);
        }
    }

    template <typename Context>
    void DropPending(Context& ctx) {
        if (!pending.active) {
            return;
        }
        pending.active = false;
        DropHold(ctx, pending.slot);
    }

    /// Drops the holders that no longer hold their placeholder (a write the front made untagged since).
    template <typename Context, typename Value>
    void Prune(Context& ctx, std::vector<Holder>& holders, Value&& value) {
        std::erase_if(holders, [&](const Holder& holder) {
            if (value(holder.address) == holder.value) {
                return false;
            }
            DropHold(ctx, PlaceholderSlot(holder.value));
            return true;
        });
    }

    template <typename Context>
    void PruneAll(Context& ctx) {
        Prune(ctx, data_ram_words, [&ctx](std::uint32_t address) { return ctx.data_ram[address]; });
        Prune(ctx, registers, [&ctx](std::uint32_t address) {
            return address < ctx.registers.size() ? ctx.registers[address] : 0U;
        });
    }

    /// From now on `address` holds `value`: a carried word if `tagged`, else nothing of the front's.
    template <typename Context>
    void Hold(Context& ctx, std::vector<Holder>& holders, std::uint32_t address, std::uint32_t value, bool tagged) {
        if (tagged) {
            ctx.slot_table.FrontHold(PlaceholderSlot(value)); // First: an old hold of the same slot stays above 0
        }
        const auto it = std::find_if(holders.begin(), holders.end(),
                                     [address](const Holder& holder) { return holder.address == address; });
        if (it != holders.end()) {
            const std::uint32_t slot = PlaceholderSlot(it->value);
            holders.erase(it);
            DropHold(ctx, slot);
        }
        if (tagged) {
            holders.push_back({address, value});
        }
    }

    /// Whether the call's macro may read a data RAM word or register that holds a carried word.
    template <typename Context>
    [[nodiscard]] bool MayReadHeld(Context& ctx) {
        const ReadsCache::Reads& reads = cache.Get(ctx.code, ctx.generation, ctx.start);
        return MayRead(reads.data_ram_known, reads.data_ram, data_ram_words) ||
               MayRead(reads.registers_known, reads.registers, registers);
    }

    /// The dry run of the call with `params` (tagged if `tagged`), the data RAM and the registers with their holders.
    template <typename Context>
    void DryRun(Context& ctx, std::span<const std::uint32_t> params, bool tagged, TaggedRun& out) {
        params_tagged.assign(params.size(), static_cast<std::uint8_t>(tagged ? 1 : 0));
        RunTagged(
            ctx.code, ctx.start, params, std::span<const std::uint8_t>{params_tagged},
            [&](std::uint32_t word) -> std::pair<std::uint32_t, bool> {
                const std::uint32_t value = ctx.data_ram[word];
                const auto it = std::find_if(data_ram_words.begin(), data_ram_words.end(),
                                             [word](const Holder& holder) { return holder.address == word; });
                return {value, it != data_ram_words.end() && it->value == value};
            },
            [&](std::uint32_t address) -> std::pair<std::uint32_t, bool> {
                if (address >= ctx.registers.size()) {
                    return {0U, false};
                }
                const std::uint32_t value = ctx.registers[address];
                const auto it = std::find_if(registers.begin(), registers.end(),
                                             [address](const Holder& holder) { return holder.address == address; });
                return {value, it != registers.end() && it->value == value};
            },
            out);
    }

    /// Applies the run: its data RAM stores, its emits through the engine, and where carried words are now.
    template <typename Context>
    void Commit(Context& ctx) {
        // The slots the run writes carried words of stay held until it is applied: a write over a slot's last holder
        // (the stores go before the emits) must not let the slot go while a later write holds it again.
        committing.clear();
        const auto keep = [&](const TaggedWrite& write) {
            if (write.tagged && std::find(committing.begin(), committing.end(), PlaceholderSlot(write.value)) ==
                                    committing.end()) {
                committing.push_back(PlaceholderSlot(write.value));
                ctx.slot_table.FrontHold(committing.back());
            }
        };
        std::for_each(run.data_ram.begin(), run.data_ram.end(), keep);
        std::for_each(run.emits.begin(), run.emits.end(), keep);
        for (const TaggedWrite& store : run.data_ram) {
            ctx.data_ram[store.address] = store.value;
            Hold(ctx, data_ram_words, store.address, store.value, store.tagged);
        }
        for (const TaggedWrite& emit : run.emits) {
            ctx.Emit(emit.address, emit.value);
            if (emit.tagged && emit.address == UploadData) {
                // An owed word (Places): the back lands the slot word where the upload just wrote the placeholder,
                // before anything the call emits after it.
                ctx.SendOwed(emit.value);
            }
            if (emit.tagged || !registers.empty()) {
                Hold(ctx, registers, emit.address, emit.value, emit.tagged);
            }
        }
        for (const std::uint32_t slot : committing) {
            DropHold(ctx, slot);
        }
    }

    std::vector<Holder> data_ram_words;
    std::vector<Holder> registers;
    PendingCall pending;
    ReadsCache cache;
    TaggedRun run;
    std::vector<std::uint8_t> params_tagged;
    std::vector<std::uint32_t> committing; ///< The slots Commit holds while it applies a run
    std::vector<std::uint32_t> slots_read;
    std::vector<std::uint32_t> words_read;
};

// The draw kind on the split's front (Maxwell3D::FrontRunMacro). Own port of the front of xDarkWindx/xFritchx c36d853
// (Maxwell3D::FrontTakeListDraw, FrontIsListDrawMacro, the list guard). What differs from the reference:
//  - The reference recognises the macro by its effects and three probe runs, sends the entry's address and leaves the
//    two registers with their old values (a guard watches reads of them). Here the call runs in the tagged dry run of
//    the compute kind (RunTagged) with placeholders, which proves that it only moves the words, whatever they are, and
//    its writes go out as they are: the registers hold the placeholders on the front and the back, as a QMD grid does.
//  - A 3D macro that reads a register holding a placeholder gets the word itself: the front reads every held slot back
//    first (ReadBack::DrawRead), where the reference's guard counts or resolves the stale register.
//  - The shadow RAM keeps the registers' writes while it tracks; when it stops tracking with placeholders held, they
//    are read back first (ReadBack::ShadowMode), so that a replay never writes a placeholder whose slot was let go.

/// The 3D shadow RAM mode register (Maxwell3D::Regs shadow_ram_control, checked where it is used).
inline constexpr std::uint32_t ShadowRamControl3D = 0x49;

/// Whether every carried word a 3D call's tagged run writes lands in an array draw's parameters (the only 3D registers
/// the back takes placeholders from, at the draw), and the run neither loads macro code nor sets the shadow RAM mode.
/// The data RAM never keeps a carried word of a 3D call. Otherwise the reason the words are read back.
[[nodiscard]] inline std::optional<ReadBack> DrawPlaces(const TaggedRun& run) {
    for (const TaggedWrite& store : run.data_ram) {
        if (store.tagged) {
            return ReadBack::Sink;
        }
    }
    for (const TaggedWrite& emit : run.emits) {
        if (emit.address >= MacroCodeFirst && emit.address <= MacroCodeLast) {
            return ReadBack::MacroCode;
        }
        if (emit.address == ShadowRamControl3D) {
            return ReadBack::ShadowMode;
        }
        if (emit.tagged && emit.address != DrawFirstRegister && emit.address != DrawCountRegister) {
            return ReadBack::Sink;
        }
    }
    return std::nullopt;
}

/// The words of `slot` the run leaves in the vertex count and the first vertex (its last writes of them), when both are
/// that slot's placeholders: what the back builds the slot's draw command from.
[[nodiscard]] inline std::optional<DrawWords> PreparedDrawWords(const TaggedRun& run, std::uint32_t slot) {
    const TaggedWrite* count = nullptr;
    const TaggedWrite* first = nullptr;
    for (const TaggedWrite& emit : run.emits) {
        if (emit.address == DrawCountRegister) {
            count = &emit;
        } else if (emit.address == DrawFirstRegister) {
            first = &emit;
        }
    }
    const auto of_slot = [slot](const TaggedWrite* write) {
        return write != nullptr && write->tagged && IsPlaceholder(write->value) && PlaceholderSlot(write->value) == slot;
    };
    if (!of_slot(count) || !of_slot(first)) {
        return std::nullopt;
    }
    return DrawWords{static_cast<std::uint8_t>(PlaceholderWord(count->value)),
                     static_cast<std::uint8_t>(PlaceholderWord(first->value))};
}

/// list_draw_on_back (docs/draw-path-plan.md 32.180): whether a 3D draw call whose dry run read `reads` and wrote
/// `writes` must fall back to the cut because a back-run call (macro_on_back) still owns one of its registers (`owner`:
/// MacroOnBack::Ownership, RegisterUntil not zero), and which, first match in OwnerRefusal's order. With `writes_too`
/// (owner) the vertex count, the first vertex and every written register count; without (reads) only the reads: a write
/// of the front takes the register over (MacroOnBack::PrepareWrite), as for any macro the front runs.
template <typename Owner>
[[nodiscard]] std::optional<OwnerRefusal> OwnedByBack(const Owner& owner, bool writes_too,
                                                      std::span<const std::uint32_t> reads,
                                                      std::span<const TaggedWrite> writes) {
    if (!owner.Any()) {
        return std::nullopt;
    }
    if (writes_too && (owner.RegisterUntil(DrawCountRegister) != 0 || owner.RegisterUntil(DrawFirstRegister) != 0)) {
        return OwnerRefusal::DrawParameter;
    }
    for (const std::uint32_t address : reads) {
        if (owner.RegisterUntil(address) != 0) {
            return OwnerRefusal::Read;
        }
    }
    if (writes_too) {
        for (const TaggedWrite& write : writes) {
            if (owner.RegisterUntil(write.address) != 0) {
                return OwnerRefusal::Write;
            }
        }
    }
    return std::nullopt;
}

/// One 3D engine's front while carried draw words are about: the registers that hold placeholders and the call
/// prepared for an entry. `Context` is the engine's, for one call:
/// - std::span<const MacroInstruction> code; std::uint32_t start: the call's macro;
/// - std::span<const std::uint32_t> data_ram; std::span<const std::uint32_t> registers: the front's copies;
/// - SlotTable& slot_table;
/// - void Emit(std::uint32_t method, std::uint32_t value): a write of the macro (Maxwell3D::FrontWrite from a macro);
/// - void Release(std::uint32_t slot): the front let go of the slot (the back drops the hold after what was sent);
/// - void ReadSlots(std::span<const std::uint32_t> slots, std::span<std::uint32_t> words): three words a slot (drains
///   the split and waits for the host GPU);
/// - void SetRegister(std::uint32_t method, std::uint32_t value): a draw parameter read back (a write of the register on
///   the front and the back, as a method).
class DrawFront {
public:
    /// DmaPusher, at an entry of DrawCallWords GPU-written words that are all the parameters of the call about to run,
    /// with `slot` acquired for it: whether a dry run of the call with them as tagged parameters only moves them into the
    /// draw parameters, both from the slot (`words`: which is which). If so the front holds the slot for the call.
    template <typename Context>
    [[nodiscard]] bool PrepareCall(Context& ctx, std::uint32_t slot, DrawWords& words, ReadBack& refusal) {
        const auto no_veto = [](std::span<const std::uint32_t>, std::span<const TaggedWrite>) { return false; };
        return PrepareCall(ctx, slot, words, refusal, no_veto);
    }

    /// As above; `veto(reads, writes)` sees, before anything is held, the registers the dry run read from `ctx` (in
    /// order, not those it wrote first) and what it wrote, and returns true to refuse the call (list_draw_on_back,
    /// docs/draw-path-plan.md 32.180: a register a back-run call still owns). A vetoed call holds and sends nothing;
    /// `refusal` is left as it was.
    template <typename Context, typename Veto>
    [[nodiscard]] bool PrepareCall(Context& ctx, std::uint32_t slot, DrawWords& words, ReadBack& refusal,
                                   const Veto& veto) {
        Prune(ctx);
        const std::array<std::uint32_t, DrawCallWords> params{Placeholder(slot, 0), Placeholder(slot, 1)};
        registers_read.clear();
        DryRun(ctx, params, &registers_read);
        if (run.status != TaggedRun::Outcome::Done) {
            refusal = run.status == TaggedRun::Outcome::Escaped ? ReadBack::Escaped : ReadBack::Failed;
            return false;
        }
        if (const std::optional<ReadBack> place = DrawPlaces(run)) {
            refusal = *place;
            return false;
        }
        const std::optional<DrawWords> prepared = PreparedDrawWords(run, slot);
        if (!prepared) {
            refusal = ReadBack::Sink; // Not both draw parameters from this entry: the back would draw from no command
            return false;
        }
        if (veto(std::span<const std::uint32_t>{registers_read}, std::span<const TaggedWrite>{run.emits})) {
            return false;
        }
        DropPending(ctx);
        pending = PendingCall{slot, true};
        ctx.slot_table.FrontHold(slot);
        words = *prepared;
        return true;
    }

    /// Whether a carried word may be about: placeholders held or a call prepared.
    [[nodiscard]] bool Busy() const {
        return pending.active || !registers.empty();
    }
    [[nodiscard]] bool Pending() const {
        return pending.active;
    }
    [[nodiscard]] std::span<const Holder> Registers() const {
        return registers;
    }

    /// A macro reads register `address`, which holds `value` on the front: whether that is a carried word (the caller
    /// reads every carried word back first, ConcretizeAll).
    [[nodiscard]] bool Holds(std::uint32_t address, std::uint32_t value) const {
        for (const Holder& holder : registers) {
            if (holder.address == address && holder.value == value) {
                return true;
            }
        }
        return false;
    }

    /// The call `ctx` describes with `params`, at its last parameter, while a call is prepared: if it is that call it
    /// runs tagged (its writes go out through ctx) and Run returns true. Otherwise (never expected: the DmaPusher
    /// prepares the call whose parameters the entry is) every carried word is read back first, in `params` too
    /// (`concretized`, `reason`), and the caller runs the call as before.
    template <typename Context>
    [[nodiscard]] bool Run(Context& ctx, std::span<std::uint32_t> params, bool& concretized, ReadBack& reason) {
        concretized = false;
        if (!pending.active) {
            return false;
        }
        const std::uint32_t slot = pending.slot;
        if (params.size() == DrawCallWords && params[0] == Placeholder(slot, 0) && params[1] == Placeholder(slot, 1)) {
            DryRun(ctx, params);
            if (run.status == TaggedRun::Outcome::Done) {
                const std::optional<ReadBack> place = DrawPlaces(run);
                if (!place && PreparedDrawWords(run, slot)) {
                    Commit(ctx);
                    DropPending(ctx);
                    return true;
                }
                reason = place.value_or(ReadBack::Sink);
            } else {
                reason = run.status == TaggedRun::Outcome::Escaped ? ReadBack::Escaped : ReadBack::Failed;
            }
        } else {
            reason = ReadBack::NotTaken;
        }
        ConcretizeAll(ctx, params);
        concretized = true;
        return false;
    }

    /// Replaces every carried word the registers still hold, and the prepared call's in `params`, by the word itself,
    /// read back from its slot, and lets go of them all.
    template <typename Context>
    void ConcretizeAll(Context& ctx, std::span<std::uint32_t> params = {}) {
        Prune(ctx);
        slots_read.clear();
        const auto add = [this](std::uint32_t slot) {
            if (std::find(slots_read.begin(), slots_read.end(), slot) == slots_read.end()) {
                slots_read.push_back(slot);
            }
        };
        for (const Holder& holder : registers) {
            add(PlaceholderSlot(holder.value));
        }
        if (pending.active) {
            add(pending.slot);
        }
        words_read.assign(slots_read.size() * SlotWords, 0);
        if (!slots_read.empty()) {
            ctx.ReadSlots(std::span<const std::uint32_t>{slots_read}, std::span<std::uint32_t>{words_read});
        }
        const auto word = [this](std::uint32_t placeholder) {
            const std::size_t index = static_cast<std::size_t>(
                std::find(slots_read.begin(), slots_read.end(), PlaceholderSlot(placeholder)) - slots_read.begin());
            return words_read[index * SlotWords + PlaceholderWord(placeholder)];
        };
        // Taken out first: SetRegister writes through the engine, which may ask Holds.
        std::vector<Holder> held;
        held.swap(registers);
        for (const Holder& holder : held) {
            ctx.SetRegister(holder.address, word(holder.value));
            DropHold(ctx, PlaceholderSlot(holder.value));
        }
        if (pending.active) {
            for (std::uint32_t& param : params) {
                if (IsPlaceholder(param) && PlaceholderSlot(param) == pending.slot &&
                    PlaceholderWord(param) < DrawCallWords) {
                    param = word(param);
                }
            }
        }
        DropPending(ctx);
    }

    /// The slots ConcretizeAll read last (statistics).
    [[nodiscard]] std::size_t SlotsRead() const {
        return slots_read.size();
    }

private:
    struct PendingCall {
        std::uint32_t slot{};
        bool active{};
    };

    template <typename Context>
    void DropHold(Context& ctx, std::uint32_t slot) {
        if (ctx.slot_table.FrontDrop(slot)) {
            ctx.Release(slot);
        }
    }

    template <typename Context>
    void DropPending(Context& ctx) {
        if (!pending.active) {
            return;
        }
        pending.active = false;
        DropHold(ctx, pending.slot);
    }

    /// Drops the holders whose register no longer holds their placeholder (a write the front made since).
    template <typename Context>
    void Prune(Context& ctx) {
        std::erase_if(registers, [&](const Holder& holder) {
            if (holder.address < ctx.registers.size() && ctx.registers[holder.address] == holder.value) {
                return false;
            }
            DropHold(ctx, PlaceholderSlot(holder.value));
            return true;
        });
    }

    /// From now on register `address` holds `value`: a carried word if `tagged`, else nothing of the front's.
    template <typename Context>
    void Hold(Context& ctx, std::uint32_t address, std::uint32_t value, bool tagged) {
        if (tagged) {
            ctx.slot_table.FrontHold(PlaceholderSlot(value)); // First: an old hold of the same slot stays above 0
        }
        const auto it = std::find_if(registers.begin(), registers.end(),
                                     [address](const Holder& holder) { return holder.address == address; });
        if (it != registers.end()) {
            const std::uint32_t slot = PlaceholderSlot(it->value);
            registers.erase(it);
            DropHold(ctx, slot);
        }
        if (tagged) {
            registers.push_back({address, value});
        }
    }

    /// The tagged dry run of the call with `params` all tagged; the registers tagged where a holder holds them.
    template <typename Context>
    void DryRun(Context& ctx, std::span<const std::uint32_t> params, std::vector<std::uint32_t>* reads = nullptr) {
        params_tagged.assign(params.size(), std::uint8_t{1});
        RunTagged(
            ctx.code, ctx.start, params, std::span<const std::uint8_t>{params_tagged},
            [&](std::uint32_t word) -> std::pair<std::uint32_t, bool> {
                return {word < ctx.data_ram.size() ? ctx.data_ram[word] : 0U, false};
            },
            [&](std::uint32_t address) -> std::pair<std::uint32_t, bool> {
                if (reads != nullptr) {
                    reads->push_back(address);
                }
                if (address >= ctx.registers.size()) {
                    return {0U, false};
                }
                const std::uint32_t value = ctx.registers[address];
                return {value, Holds(address, value)};
            },
            run);
    }

    /// Applies the run: its emits through the engine, and where carried words are now.
    template <typename Context>
    void Commit(Context& ctx) {
        // The slots the run writes stay held until it is applied (a write over a slot's last holder must not let the
        // slot go while a later write holds it again).
        committing.clear();
        for (const TaggedWrite& emit : run.emits) {
            if (emit.tagged && std::find(committing.begin(), committing.end(), PlaceholderSlot(emit.value)) ==
                                   committing.end()) {
                committing.push_back(PlaceholderSlot(emit.value));
                ctx.slot_table.FrontHold(committing.back());
            }
        }
        for (const TaggedWrite& emit : run.emits) {
            ctx.Emit(emit.address, emit.value);
            if (emit.tagged || !registers.empty()) {
                Hold(ctx, emit.address, emit.value, emit.tagged);
            }
        }
        for (const std::uint32_t slot : committing) {
            DropHold(ctx, slot);
        }
    }

    std::vector<Holder> registers;
    PendingCall pending;
    TaggedRun run;
    std::vector<std::uint8_t> params_tagged;
    std::vector<std::uint32_t> committing;
    std::vector<std::uint32_t> slots_read;
    std::vector<std::uint32_t> words_read;
    std::vector<std::uint32_t> registers_read; ///< PrepareCall's dry run, for its veto
};

} // namespace VideoCommon::ListIndirect
