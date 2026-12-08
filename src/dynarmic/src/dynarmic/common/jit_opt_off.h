// SPDX-License-Identifier: GPL-3.0-or-later

// EDEN_JIT_OFF (boot): a comma list of JIT optimizations to turn off, to bisect a miscompile in one
// build (Ocarina's 2002-6005 panic after Continue, 2026-12-08). Unset or empty: the default list,
// "xmmfastmem" (PC AMD 2026-12-08: off loads Ocarina, memdisp or directpin off do not; the defect in
// it is not found yet). "none" turns nothing off; "all" turns every listed one off. Names: superblock, irfold, bitfield, memdisp, leascale, xmmhints, fusecb,
// fpflags, fpucomis, termregs, selfloop, directpin, regmove, xmmfastmem, addlea, inlinersb,
// upperzero (and its two consumers alone: uzstore, uzalias). An unknown name is logged as an error and ignored (nothing else turns off).
// Off means the code path before the optimization (the commits c502c8d, f334540); what stays on
// regardless: the five pinned registers (EDEN_JIT_PIN_REGS), RSB size 32, the 4-entry indirect
// slots (EDEN_JIT_INDIRECT_CACHE), AVX 3-operand forms.

#pragma once

#include <cstddef>
#include <cstdlib>
#include <iterator>
#include <string>
#include <string_view>

#include "common/logging.h"

namespace Dynarmic {

enum class JitOpt : unsigned {
    Superblock,  ///< frontend: B-following and leaf BL inlining
    IrFold,      ///< opt passes: wider get/set elimination, x&x/x|x/x^x, add/sub folds, vector folds
    Bitfield,    ///< frontend: SBFM/BFM/UBFM lowered to shifts
    MemDisp,     ///< backend pre-pass 1: base + imm32 folded into the fastmem address
    LeaScale,    ///< pre-pass 1b: base + (idx << 1..3) as one scaled lea
    XmmHints,    ///< pre-pass 1c: VectorGetElement kept in XMM, scalar-only GetQ loads
    FuseCheckBit,///< pre-pass 2: IsZero/TestBit fused into the CheckBit terminal
    FpFlagsOnly, ///< pre-pass 2b: FPCompare whose NZCV store is skipped (flags only)
    FpUcomis,    ///< FPCompare's NZCV packed without touching the host flags (ucomis kept)
    TermRegs,    ///< pre-pass 2c: terminal pc in r9, terminal NZCV in eax
    SelfLoop,    ///< pre-pass 3: guest registers promoted to rbx/r10/r11 in self-loops
    DirectPin,   ///< pre-pass 3b: fastmem loads straight into a pinned register
    RegMove,     ///< reg alloc: move to a free register instead of spilling
    XmmFastmem,  ///< 32/64-bit fastmem loads and stores through XMM
    AddLea,      ///< Add32/64 without flags as a non-destructive lea
    InlineRsb,   ///< per-site inline RSB pop (else the shared handler)
    UpperZero,   ///< XMM upper-zero tracking that skips zeroing moves (all of what follows)
    UzStore,     ///< only the SetS/SetD stores of a whole XMM trusted to be zero above
    UzAlias,     ///< only the ZeroExtendWordToLong/LongToQuad aliases onto the same XMM
    Count,
};

namespace JitOptOffDetail {

inline constexpr std::string_view names[] = {
    "superblock", "irfold",   "bitfield", "memdisp",   "leascale",   "xmmhints",
    "fusecb",     "fpflags",  "fpucomis", "termregs",  "selfloop",   "directpin",
    "regmove",    "xmmfastmem", "addlea", "inlinersb", "upperzero",
    "uzstore",    "uzalias",
};
static_assert(std::size(names) == static_cast<size_t>(JitOpt::Count));

/// What stays off when EDEN_JIT_OFF is unset: optimizations with a reproduced defect still open.
inline constexpr const char* kDefaultOff = "xmmfastmem";

inline unsigned Parse() {
    const char* text = std::getenv("EDEN_JIT_OFF");
    const bool by_default = text == nullptr || *text == '\0';
    unsigned mask = 0;
    std::string_view rest{by_default ? kDefaultOff : text};
    while (!rest.empty()) {
        const size_t comma = rest.find(',');
        std::string_view item = rest.substr(0, comma);
        rest = comma == std::string_view::npos ? std::string_view{} : rest.substr(comma + 1);
        while (!item.empty() && item.front() == ' ') {
            item.remove_prefix(1);
        }
        while (!item.empty() && item.back() == ' ') {
            item.remove_suffix(1);
        }
        if (item.empty()) {
            continue;
        }
        if (item == "none") {
            continue;
        }
        if (item == "all") {
            mask = (1u << static_cast<unsigned>(JitOpt::Count)) - 1;
            continue;
        }
        bool known = false;
        for (size_t i = 0; i < std::size(names); ++i) {
            if (item == names[i]) {
                mask |= 1u << i;
                known = true;
            }
        }
        if (!known) {
            LOG_ERROR(Core_ARM, "EDEN_JIT_OFF: unknown name '{}' ignored", std::string{item});
        }
    }
    std::string off;
    for (size_t i = 0; i < std::size(names); ++i) {
        if ((mask >> i) & 1u) {
            off += (off.empty() ? "" : ",") + std::string{names[i]};
        }
    }
    LOG_INFO(Core_ARM, "EDEN_JIT_OFF: off {} (origin: {})", off.empty() ? "none" : off,
             by_default ? "default" : "EDEN_JIT_OFF");
    return mask;
}

}  // namespace JitOptOffDetail

/// EDEN_JIT_VERIFY_UPPERZERO=1 (boot, diagnostic, off by default): every place that trusts an XMM
/// value to have zero bits above its width (SetS/SetD stores, ZeroExtend aliases) first checks it at
/// run time and reports a miss (block location, site, producer chain) without changing the result.
/// Interference: pushfq, an xmm0 save, a shift and ptest at each such site; only with it on.
inline bool VerifyUpperZero() {
    static const bool on = [] {
        const char* text = std::getenv("EDEN_JIT_VERIFY_UPPERZERO");
        const bool value = text != nullptr && *text != '\0' && *text != '0';
        if (value) {
            LOG_INFO(Core_ARM, "EDEN_JIT_VERIFY_UPPERZERO=1: XMM upper-zero trust checked at run time "
                               "(interference: pushfq, xmm0 save, shift and ptest per trusting site)");
        }
        return value;
    }();
    return on;
}

/// The optimization is turned off by EDEN_JIT_OFF (read once per process).
inline bool JitOptOff(JitOpt opt) {
    static const unsigned mask = JitOptOffDetail::Parse();
    return (mask >> static_cast<unsigned>(opt)) & 1u;
}

}  // namespace Dynarmic
