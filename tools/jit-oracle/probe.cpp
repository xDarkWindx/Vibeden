// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Differential probe for the A64 JIT (dynarmic x64 backend), built and driven by jit_oracle.py.
// Random A64 programs run on the JIT three times each (run 0: pointers into fastmem; runs 1 and 2: 50%
// and 15% of the pointers into a region that only the callbacks reach) and the final state is hashed.
// Usage: probe <first_seed> <count> [verbose]; output: "<seed> <hash>/<fpsr>/<exceptions>" per run.
// Environment: PROBE_PT (page table shaped like the emulator's), PROBE_NOFASTMEM, PROBE_EDGE=<pct>
// (pointers put at the end of a page), PROBE_CODE=<file of hex words> (replaces the program),
// PROBE_RUNS=<n>, PROBE_TRACE (callbacks and Run() returns).
#include <sys/mman.h>
#include <unistd.h>
#include <signal.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <vector>

#include "common/common_types.h"
#include "dynarmic/interface/A64/a64.h"
#include "dynarmic/interface/A64/config.h"
#include "dynarmic/interface/exclusive_monitor.h"

using namespace Dynarmic;
using Vector = A64::Vector;

static constexpr u64 kGuard = 64ull << 20;
static constexpr u64 kArena = 4ull << 20;
static constexpr u64 kSlowBase = 0x300000, kSlowSize = 0x10000;
static constexpr u64 kPtrBase = 0x200000;
static u8* g_arena;
static u8 g_slow[kSlowSize];
static u64 g_fault_reads, g_fault_writes;
static bool g_trace = std::getenv("PROBE_TRACE") != nullptr;
static u32 g_edge = std::getenv("PROBE_EDGE") ? std::atoi(std::getenv("PROBE_EDGE")) : 0;

struct Rng {
    u64 s;
    explicit Rng(u64 seed) : s(seed * 0x9E3779B97F4A7C15ull + 0x1234567) { next(); next(); }
    u64 next() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s * 0x2545F4914F6CDD1Dull; }
    u32 u(u32 n) { return u32((next() >> 16) % n); }
    bool chance(u32 pct) { return u(100) < pct; }
    template<size_t N> u32 pick(const std::array<u32, N>& a) { return a[u(u32(N))]; }
};

static u8* Translate(u64 vaddr) {
    if (vaddr >= kSlowBase && vaddr < kSlowBase + kSlowSize) return &g_slow[vaddr - kSlowBase];
    if (vaddr < kArena) return g_arena + vaddr;
    return nullptr;
}

class Env final : public A64::UserCallbacks {
public:
    std::vector<u32> code;
    u64 code_base = 0;
    A64::Jit* jit = nullptr;
    u64 exceptions = 0;
    u64 tpidr = 0, tpidrro = 0;

    std::optional<u32> MemoryReadCode(u64 vaddr) override {
        if (vaddr < code_base || vaddr >= code_base + code.size() * 4) return 0xD4000001;  // svc
        return code[(vaddr - code_base) / 4];
    }
    u8 Read8(u64 vaddr) {
        const u8* p = Translate(vaddr);
        return p ? *p : u8(vaddr * 7 + 3);
    }
    u8 MemoryRead8(u64 vaddr) { return Read8(vaddr); }
    u64 MemoryRead(u64 vaddr, size_t size) override {
        ++g_fault_reads;
        if (g_trace) std::printf("    CB read  %016llx size %zu\n", (unsigned long long)vaddr, size);
        u64 v = 0;
        for (size_t i = 0; i < size; ++i) v |= u64(Read8(vaddr + i)) << (8 * i);
        return v;
    }
    Vector MemoryRead128(u64 vaddr) override { return {MemoryRead(vaddr, 8), MemoryRead(vaddr + 8, 8)}; }
    void MemoryWrite(u64 vaddr, u64 value, size_t size) override {
        ++g_fault_writes;
        if (g_trace) std::printf("    CB write %016llx size %zu value %016llx\n", (unsigned long long)vaddr, size, (unsigned long long)value);
        for (size_t i = 0; i < size; ++i)
            if (u8* p = Translate(vaddr + i)) *p = u8(value >> (8 * i));
    }
    void MemoryWrite128(u64 vaddr, Vector value) override {
        MemoryWrite(vaddr, value[0], 8);
        MemoryWrite(vaddr + 8, value[1], 8);
    }
    bool Cas(u64 vaddr, u64 value, u64 expected, size_t size) {
        if (MemoryRead(vaddr, size) != expected) return false;
        MemoryWrite(vaddr, value, size);
        return true;
    }
    bool MemoryWriteExclusive8(u64 vaddr, u8 value, u8 expected) override { return Cas(vaddr, value, expected, 1); }
    bool MemoryWriteExclusive16(u64 vaddr, u16 value, u16 expected) override { return Cas(vaddr, value, expected, 2); }
    bool MemoryWriteExclusive32(u64 vaddr, u32 value, u32 expected) override { return Cas(vaddr, value, expected, 4); }
    bool MemoryWriteExclusive64(u64 vaddr, u64 value, u64 expected) override { return Cas(vaddr, value, expected, 8); }
    bool MemoryWriteExclusive128(u64 vaddr, Vector value, Vector expected) override {
        if (MemoryRead(vaddr, 8) != expected[0] || MemoryRead(vaddr + 8, 8) != expected[1]) return false;
        MemoryWrite128(vaddr, value);
        return true;
    }
    bool done = false;
    void CallSVC(u32) override { done = true; jit->HaltExecution(); }
    void ExceptionRaised(u64, A64::Exception) override { ++exceptions; done = true; jit->HaltExecution(); }
    void AddTicks(u64) override {}
    u64 GetTicksRemaining() override { return 1ull << 40; }
    u64 GetCNTPCT() override { return 0x1234; }
};

// ---------------------------------------------------------------------------------------------
// Program generator
// ---------------------------------------------------------------------------------------------
static constexpr std::array<u32, 5> kPtr{0, 8, 19, 20, 21};
static constexpr std::array<u32, 2> kIdx{22, 23};
static constexpr std::array<u32, 14> kData{1, 2, 3, 4, 5, 6, 7, 9, 10, 11, 12, 13, 14, 15};
static constexpr u32 kLoopA = 24, kLoopB = 25;

struct Gen {
    Rng& r;
    std::vector<u32>& out;
    u32 nvec;      // vector registers in play
    u32 mem_pct;   // share of memory instructions
    u32 fp_pct;
    u32 vec_pct;

    u32 D() { return r.pick(kData); }
    u32 P() { return r.pick(kPtr); }
    u32 V() { return r.u(nvec); }
    u32 Src() { return r.chance(15) ? P() : (r.chance(4) ? 31 : D()); }  // 31 = zr where allowed
    void E(u32 w) { out.push_back(w); }

    void Int() {
        const u32 sf = r.chance(55), rd = D(), rn = Src() == 31 ? D() : (r.chance(15) ? P() : D()), rm = D();
        switch (r.u(22)) {
        case 0: case 1:  // add/sub imm
            E(sf << 31 | r.u(2) << 30 | r.u(2) << 29 | 0x11000000 | r.u(2) << 22 | r.u(4096) << 10 | rn << 5 | rd);
            break;
        case 2: case 3:  // add/sub shifted
            E(sf << 31 | r.u(2) << 30 | r.u(2) << 29 | 0x0B000000 | r.u(3) << 22 | rm << 16 | r.u(sf ? 64 : 32) << 10 | rn << 5 | rd);
            break;
        case 4:  // add/sub extended
            E(sf << 31 | r.u(2) << 30 | r.u(2) << 29 | 0x0B200000 | rm << 16 | r.u(8) << 13 | r.u(5) << 10 | rn << 5 | rd);
            break;
        case 5: case 6:  // logical shifted
            E(sf << 31 | r.u(4) << 29 | 0x0A000000 | r.u(4) << 22 | r.u(2) << 21 | rm << 16 | r.u(sf ? 64 : 32) << 10 | rn << 5 | rd);
            break;
        case 7:  // logical imm
            if (sf) E(1u << 31 | r.u(4) << 29 | 0x12000000 | 1 << 22 | r.u(64) << 16 | r.u(63) << 10 | rn << 5 | rd);
            else E(r.u(4) << 29 | 0x12000000 | r.u(32) << 16 | r.u(31) << 10 | rn << 5 | rd);
            break;
        case 8: {  // movz/movn/movk
            static constexpr std::array<u32, 3> opc{0, 2, 3};
            E(sf << 31 | r.pick(opc) << 29 | 0x12800000 | r.u(sf ? 4 : 2) << 21 | r.u(65536) << 5 | rd);
            break;
        }
        case 9: case 10: case 11: {  // bitfield
            const u32 n = sf ? 64 : 32;
            E(sf << 31 | r.u(3) << 29 | 0x13000000 | sf << 22 | r.u(n) << 16 | r.u(n) << 10 | rn << 5 | rd);
            break;
        }
        case 12:  // extr
            E(sf << 31 | 0x13800000 | sf << 22 | rm << 16 | r.u(sf ? 64 : 32) << 10 | rn << 5 | rd);
            break;
        case 13:  // variable shifts
            E(sf << 31 | 0x1AC02000 | rm << 16 | r.u(4) << 10 | rn << 5 | rd);
            break;
        case 14:  // madd/msub
            E(sf << 31 | 0x1B000000 | rm << 16 | r.u(2) << 15 | (r.chance(50) ? 31 : D()) << 10 | rn << 5 | rd);
            break;
        case 15:  // udiv/sdiv
            E(sf << 31 | 0x1AC00800 | rm << 16 | r.u(2) << 10 | rn << 5 | rd);
            break;
        case 16: case 17:  // csel family
            E(sf << 31 | r.u(2) << 30 | 0x1A800000 | rm << 16 | r.u(16) << 12 | r.u(2) << 10 | rn << 5 | rd);
            break;
        case 18:  // ccmp/ccmn (reg or imm)
            E(sf << 31 | r.u(2) << 30 | 0x3A400000 | r.u(2) << 11 | rm << 16 | r.u(16) << 12 | rn << 5 | r.u(16));
            break;
        case 19: {  // rbit/rev/clz/cls
            u32 opc = r.u(6);
            if (!sf && opc == 3) opc = 2;
            E(sf << 31 | 0x5AC00000 | opc << 10 | rn << 5 | rd);
            break;
        }
        case 20:  // adc/sbc
            E(sf << 31 | r.u(2) << 30 | r.u(2) << 29 | 0x1A000000 | rm << 16 | rn << 5 | rd);
            break;
        case 21:  // cmp/tst (rd = zr)
            if (r.chance(50)) E(sf << 31 | 1u << 30 | 1u << 29 | 0x0B000000 | rm << 16 | rn << 5 | 31);
            else E(sf << 31 | 3u << 29 | 0x0A000000 | rm << 16 | rn << 5 | 31);
            break;
        }
    }

    void SanitizeIdx(u32 reg) { E(0x92400000 | 61 << 16 | 8 << 10 | reg << 5 | reg); }  // and x, x, #0xff8

    void Mem() {
        const u32 rn = (r.chance(10)) ? 31 : P();  // 31 = sp
        const u32 v = r.chance(45);
        u32 size = r.u(4), opc;
        u32 rt;
        if (v) {
            rt = V();
            if (r.chance(25)) { size = 0; opc = 2 + r.u(2); }
            else { opc = r.u(2); if (r.chance(60)) size = 2 + r.u(2); }
        } else {
            rt = r.chance(12) ? P() : D();
            opc = r.u(4);
            if (size == 3 && opc >= 2) opc = r.u(2);
            if (size == 2 && opc == 3) opc = 2;
            // A load into a pointer register would leave it pointing anywhere.
            if (opc != 0 && rt == rn) rt = D();
            if (opc != 0) { bool isp = false; for (u32 p : kPtr) isp |= p == rt; if (isp) rt = D(); }
        }
        switch (r.u(10)) {
        case 0: case 1: case 2: case 3:  // unsigned offset
            E(size << 30 | 0x39000000 | v << 26 | opc << 22 | r.u(256) << 10 | rn << 5 | rt);
            break;
        case 4:  // unscaled
            E(size << 30 | 0x38000000 | v << 26 | opc << 22 | r.u(512) << 12 | rn << 5 | rt);
            break;
        case 5: case 6: {  // post/pre index
            if (!v && rt == rn) rt = D();
            const u32 type = r.chance(50) ? 1 : 3;
            E(size << 30 | 0x38000000 | v << 26 | opc << 22 | r.u(512) << 12 | type << 10 | rn << 5 | rt);
            break;
        }
        case 7: case 8: {  // register offset
            const u32 rm = r.pick(kIdx);
            SanitizeIdx(rm);
            static constexpr std::array<u32, 4> opt{3, 2, 6, 7};
            E(size << 30 | 0x38200800 | v << 26 | opc << 22 | rm << 16 | r.pick(opt) << 13 | r.u(2) << 12 | rn << 5 | rt);
            break;
        }
        case 9: {  // ldp/stp
            const u32 l = r.u(2);
            u32 popc, rt2;
            if (v) { popc = r.u(3); rt = V(); rt2 = V(); if (l && rt == rt2) rt2 = (rt + 1) % nvec; }
            else {
                popc = r.chance(50) ? 2 : 0;
                rt = D(); rt2 = D();
                if (l && rt == rt2) rt2 = rt == 1 ? 2 : 1;
            }
            static constexpr std::array<u32, 3> mode{1, 3, 2};
            E(popc << 30 | 0x28000000 | v << 26 | r.pick(mode) << 23 | l << 22 | r.u(128) << 15 | rt2 << 10 | rn << 5 | rt);
            break;
        }
        }
    }

    void Fp() {
        const u32 type = r.u(2), rd = V(), rn = V(), rm = V();
        switch (r.u(16)) {
        case 0: case 1: case 2: case 3:  // fmul fdiv fadd fsub fmax fmin fmaxnm fminnm fnmul
            E(0x1E200800 | type << 22 | rm << 16 | r.u(9) << 12 | rn << 5 | rd);
            break;
        case 4: case 5: {  // fmov fabs fneg fsqrt
            E(0x1E204000 | type << 22 | r.u(4) << 15 | rn << 5 | rd);
            break;
        }
        case 6:  // fcvt single <-> double
            E(0x1E204000 | type << 22 | (type ? 4u : 5u) << 15 | rn << 5 | rd);
            break;
        case 7: {  // frint*
            static constexpr std::array<u32, 7> op{8, 9, 10, 11, 12, 14, 15};
            E(0x1E204000 | type << 22 | r.pick(op) << 15 | rn << 5 | rd);
            break;
        }
        case 8: case 9:  // fmadd fmsub fnmadd fnmsub
            E(0x1F000000 | type << 22 | r.u(2) << 21 | rm << 16 | r.u(2) << 15 | V() << 10 | rn << 5 | rd);
            break;
        case 10: {  // fcmp / fcmpe / with zero
            static constexpr std::array<u32, 4> op{0x00, 0x08, 0x10, 0x18};
            E(0x1E202000 | type << 22 | rm << 16 | rn << 5 | r.pick(op));
            break;
        }
        case 11:  // fcsel
            E(0x1E200C00 | type << 22 | rm << 16 | r.u(16) << 12 | rn << 5 | rd);
            break;
        case 12: {  // fmov gpr <-> fp
            switch (r.u(4)) {
            case 0: E(0x1E270000 | D() << 5 | rd); break;   // fmov s, w
            case 1: E(0x1E260000 | rn << 5 | D()); break;   // fmov w, s
            case 2: E(0x9E670000 | D() << 5 | rd); break;   // fmov d, x
            case 3: E(0x9E660000 | rn << 5 | D()); break;   // fmov x, d
            }
            break;
        }
        case 13: {  // scvtf/ucvtf gpr -> fp
            E(r.u(2) << 31 | 0x1E220000 | type << 22 | r.u(2) << 16 | D() << 5 | rd);
            break;
        }
        case 14: {  // fcvt{n,p,m,z}{s,u} fp -> gpr
            E(r.u(2) << 31 | 0x1E200000 | type << 22 | r.u(4) << 19 | r.u(2) << 16 | rn << 5 | D());
            break;
        }
        case 15:  // fmov imm
            E(0x1E201000 | type << 22 | r.u(256) << 13 | rd);
            break;
        }
    }

    void Vec() {
        const u32 q = r.u(2), rd = V(), rn = V(), rm = V();
        switch (r.u(20)) {
        case 0: case 1: {  // integer three-same
            static constexpr std::array<u32, 8> ops{0x10 << 1 | 0, 0x10 << 1 | 1, 0x11 << 1 | 1, 0x06 << 1 | 0, 0x0C << 1 | 0, 0x0C << 1 | 1, 0x11 << 1 | 0, 0x07 << 1 | 1};
            const u32 o = r.pick(ops);
            u32 size = r.u(4);
            if (size == 3 && !q) size = 2;
            if ((o >> 1) == 0x0C && size == 3) size = 2;  // smax/umax have no 64-bit form
            E(0x0E200400 | q << 30 | (o & 1) << 29 | size << 22 | rm << 16 | (o >> 1) << 11 | rn << 5 | rd);
            break;
        }
        case 2:  // and/bic/orr/orn/eor/bsl/bit/bif
            E(0x0E201C00 | q << 30 | r.u(2) << 29 | r.u(4) << 22 | rm << 16 | rn << 5 | rd);
            break;
        case 3: {  // fp three-same: fadd fsub fmul fdiv fmax fmin
            static constexpr std::array<u32, 6> ops{0x1A << 2 | 0, 0x1A << 2 | 2, 0x1B << 2 | 1, 0x1F << 2 | 1, 0x1E << 2 | 0, 0x1E << 2 | 2};
            const u32 o = r.pick(ops);
            u32 sz = r.u(2);
            if (sz && !q) sz = 0;
            E(0x0E200400 | q << 30 | (o & 1) << 29 | ((o >> 1) & 1) << 23 | sz << 22 | rm << 16 | (o >> 2) << 11 | rn << 5 | rd);
            break;
        }
        case 4: case 5: {  // scalar three-same on D: add sub cmeq cmgt cmhi cmtst
            static constexpr std::array<u32, 6> ops{0x10 << 1 | 0, 0x10 << 1 | 1, 0x11 << 1 | 1, 0x06 << 1 | 0, 0x06 << 1 | 1, 0x11 << 1 | 0};
            const u32 o = r.pick(ops);
            E(0x5E200400 | (o & 1) << 29 | 3 << 22 | rm << 16 | (o >> 1) << 11 | rn << 5 | rd);
            break;
        }
        case 6: {  // two-reg misc: abs neg not cnt rev64
            switch (r.u(5)) {
            case 0: E(0x0E20B800 | q << 30 | r.u(q ? 4 : 3) << 22 | rn << 5 | rd); break;            // abs
            case 1: E(0x2E20B800 | q << 30 | r.u(q ? 4 : 3) << 22 | rn << 5 | rd); break;            // neg
            case 2: E(0x2E205800 | q << 30 | rn << 5 | rd); break;                                    // not
            case 3: E(0x0E205800 | q << 30 | rn << 5 | rd); break;                                    // cnt
            case 4: E(0x0E200800 | q << 30 | r.u(3) << 22 | rn << 5 | rd); break;                     // rev64
            }
            break;
        }
        case 7: {  // xtn / shrn / ushll / sshll
            const u32 size = r.u(3);
            switch (r.u(4)) {
            case 0: E(0x0E212800 | q << 30 | size << 22 | rn << 5 | rd); break;  // xtn/xtn2
            case 1: { const u32 esz = 8u << size; E(0x0F008400 | q << 30 | (esz | r.u(esz)) << 16 | rn << 5 | rd); break; }  // shrn
            case 2: { const u32 esz = 8u << size; E(0x2F00A400 | q << 30 | (esz | r.u(esz)) << 16 | rn << 5 | rd); break; }  // ushll
            case 3: { const u32 esz = 8u << size; E(0x0F00A400 | q << 30 | (esz | r.u(esz)) << 16 | rn << 5 | rd); break; }  // sshll
            }
            break;
        }
        case 8: {  // shl / sshr / ushr
            const u32 size = r.u(q ? 4 : 3), esz = 8u << size;
            static constexpr std::array<u32, 3> ops{0x0F005400, 0x0F000400, 0x2F000400};
            E(r.pick(ops) | q << 30 | (esz | r.u(esz)) << 16 | rn << 5 | rd);
            break;
        }
        case 9: {  // scalar shifts on D: shl sshr ushr
            static constexpr std::array<u32, 3> ops{0x5F005400, 0x5F000400, 0x7F000400};
            E(r.pick(ops) | (64 | r.u(64)) << 16 | rn << 5 | rd);
            break;
        }
        case 10: case 11: {  // umov / smov-less: umov w/x from lane
            const u32 size = r.u(4);
            const u32 idx = r.u(16 >> size);
            const u32 imm5 = (idx << (size + 1) | 1u << size) & 31;
            E(0x0E003C00 | (size == 3) << 30 | imm5 << 16 | rn << 5 | D());
            break;
        }
        case 12: case 13: {  // ins from gpr
            const u32 size = r.u(4);
            const u32 idx = r.u(16 >> size);
            const u32 imm5 = (idx << (size + 1) | 1u << size) & 31;
            E(0x4E001C00 | imm5 << 16 | D() << 5 | rd);
            break;
        }
        case 14: {  // ins element
            const u32 size = r.u(4);
            const u32 di = r.u(16 >> size), si = r.u(16 >> size);
            const u32 imm5 = (di << (size + 1) | 1u << size) & 31;
            E(0x6E000400 | imm5 << 16 | (si << size) << 11 | rn << 5 | rd);
            break;
        }
        case 15: {  // dup element / dup gpr / scalar dup (mov b/h/s/d from lane)
            const u32 size = r.u(4);
            const u32 idx = r.u(16 >> size);
            const u32 imm5 = (idx << (size + 1) | 1u << size) & 31;
            switch (r.u(3)) {
            case 0: E(0x0E000400 | ((size == 3) ? 1u : q) << 30 | imm5 << 16 | rn << 5 | rd); break;
            case 1: E(0x0E000C00 | ((size == 3) ? 1u : q) << 30 | imm5 << 16 | D() << 5 | rd); break;
            case 2: E(0x5E000400 | imm5 << 16 | rn << 5 | rd); break;
            }
            break;
        }
        case 16: {  // zip/uzp/trn
            static constexpr std::array<u32, 6> ops{1, 2, 3, 5, 6, 7};
            E(0x0E000800 | q << 30 | r.u(q ? 4 : 3) << 22 | rm << 16 | r.pick(ops) << 12 | rn << 5 | rd);
            break;
        }
        case 17:  // ext
            E(0x2E000000 | q << 30 | rm << 16 | r.u(q ? 16 : 8) << 11 | rn << 5 | rd);
            break;
        case 18: {  // fp two-reg misc: fabs fneg fsqrt (vector), scvtf, fcvtzs
            u32 sz = r.u(2);
            if (sz && !q) sz = 0;
            static constexpr std::array<u32, 5> ops{0x0EA0F800, 0x2EA0F800, 0x2EA1F800, 0x0E21D800, 0x0EA1B800};
            E(r.pick(ops) | q << 30 | sz << 22 | rn << 5 | rd);
            break;
        }
        case 19:  // movi 8-bit / mov vector
            if (r.chance(50)) E(0x0F00E400 | q << 30 | r.u(8) << 16 | r.u(32) << 5 | rd);
            else E(0x0EA01C00 | q << 30 | rn << 16 | rn << 5 | rd);
            break;
        }
    }

    void Extra() {
        const u32 type = r.u(2), rd = V(), rn = V(), rm = V();
        switch (r.u(16)) {
        case 0: {  // ldar / stlr
            const u32 size = r.u(4), l = r.u(2);
            E(size << 30 | (l ? 0x08DFFC00 : 0x089FFC00) | P() << 5 | D());
            break;
        }
        case 1: case 2: {  // exclusive load, a little work, exclusive store
            const u32 size = r.u(4), base = P(), rt = D(), acq = r.u(2);
            E(size << 30 | 0x085F7C00 | acq << 15 | base << 5 | rt);
            for (u32 i = r.u(3); i > 0; --i) Int();
            u32 rs = D(), rt2 = r.chance(60) ? rt : D();
            if (rs == rt2) rs = rs == 1 ? 2 : 1;
            E(size << 30 | 0x08007C00 | rs << 16 | r.u(2) << 15 | base << 5 | rt2);
            break;
        }
        case 3: E(0xD5033F5F); break;  // clrex
        case 4: case 5: {  // ld1 / st1, one or two registers, optional post-index
            const u32 q = r.u(2), size = r.u(4), l = r.u(2), post = r.u(2), two = r.chance(30);
            E(0x0C000000 | q << 30 | post << 23 | l << 22 | (post ? 31u : 0u) << 16 | (two ? 0xA000u : 0x7000u) | size << 10 | P() << 5 | rd);
            break;
        }
        case 6:  // ld1r
            E(0x0D40C000 | r.u(2) << 30 | r.u(4) << 10 | P() << 5 | rd);
            break;
        case 7: {  // adr
            const u32 imm = r.u(64);
            E(0x10000000 | (imm & 3) << 29 | (imm >> 2) << 5 | D());
            break;
        }
        case 8: {  // mrs / msr nzcv
            // The value is masked first: msr of a value with low bits set, read back in the same block,
            // returns those bits unmasked (get/set elimination forwards SetNZCVRaw to GetNZCVRaw). That
            // is older than the reference and only its reach changes with block shape, so it would show
            // up as noise here.
            const u32 reg = D();
            if (r.chance(50)) E(0xD53B4200 | reg);
            else { E(0x92640C00 | reg << 5 | reg); E(0xD51B4200 | reg); }
            break;
        }
        case 9:  // mrs / msr tpidr_el0
            E((r.chance(60) ? 0xD53BD040 : 0xD51BD040) | D());
            break;
        case 10:  // fccmp / fccmpe
            E(0x1E200400 | type << 22 | rm << 16 | r.u(16) << 12 | rn << 5 | r.u(2) << 4 | r.u(16));
            break;
        case 11: {  // scalar estimates and steps
            switch (r.u(4)) {
            case 0: E(0x5EA1D800 | type << 22 | rn << 5 | rd); break;
            case 1: E(0x7EA1D800 | type << 22 | rn << 5 | rd); break;
            case 2: E(0x5E20FC00 | type << 22 | rm << 16 | rn << 5 | rd); break;
            case 3: E(0x5EA0FC00 | type << 22 | rm << 16 | rn << 5 | rd); break;
            }
            break;
        }
        case 12: {  // fixed-point conversions with a gpr
            const u32 sf = r.u(2), scale = sf ? 1 + r.u(63) : 33 + r.u(31);
            if (r.chance(50)) E(sf << 31 | 0x1E020000 | type << 22 | r.u(2) << 16 | scale << 10 | D() << 5 | rd);
            else E(sf << 31 | 0x1E180000 | type << 22 | r.u(2) << 16 | scale << 10 | rn << 5 | D());
            break;
        }
        case 13: {  // a compare and the instruction that reads its flags
            if (r.chance(50)) {
                static constexpr std::array<u32, 4> op{0x00, 0x08, 0x10, 0x18};
                E(0x1E202000 | type << 22 | rm << 16 | rn << 5 | r.pick(op));
            } else {
                const u32 sf = r.u(2);
                E(sf << 31 | 1u << 30 | 1u << 29 | 0x0B000000 | D() << 16 | D() << 5 | 31);
            }
            const u32 sf = r.u(2);
            switch (r.u(4)) {
            case 0: E(sf << 31 | r.u(2) << 30 | 0x1A800000 | D() << 16 | r.u(16) << 12 | r.u(2) << 10 | D() << 5 | D()); break;
            case 1: E(sf << 31 | 0x1A9F07E0 | (r.u(14) ^ 1) << 12 | D()); break;  // cset
            case 2: E(0x1E200C00 | type << 22 | rm << 16 | r.u(16) << 12 | rn << 5 | rd); break;  // fcsel
            case 3: E(sf << 31 | r.u(2) << 30 | 0x3A400000 | r.u(2) << 11 | D() << 16 | r.u(16) << 12 | D() << 5 | r.u(16)); break;
            }
            break;
        }
        case 14: case 15: {  // more vector
            const u32 q = r.u(2);
            u32 sz = r.u(2);
            if (sz && !q) sz = 0;
            switch (r.u(10)) {
            case 0: E(0x0E209C00 | q << 30 | r.u(3) << 22 | rm << 16 | rn << 5 | rd); break;          // mul
            case 1: E(0x0E20CC00 | q << 30 | sz << 22 | rm << 16 | rn << 5 | rd); break;              // fmla
            case 2: E(0x0EA0CC00 | q << 30 | sz << 22 | rm << 16 | rn << 5 | rd); break;              // fmls
            case 3: E(0x0E209800 | q << 30 | r.u(q ? 4 : 3) << 22 | rn << 5 | rd); break;             // cmeq #0
            case 4: E(0x0E20BC00 | q << 30 | r.u(q ? 4 : 3) << 22 | rm << 16 | rn << 5 | rd); break;  // addp
            case 5: E((r.chance(50) ? 0x2E200C00 : 0x0E200C00) | q << 30 | r.u(q ? 4 : 3) << 22 | rm << 16 | rn << 5 | rd); break;  // uqadd / sqadd
            case 6: E(0x2E21D800 | q << 30 | sz << 22 | rn << 5 | rd); break;                         // ucvtf
            case 7: E(0x0E000000 | q << 30 | rm << 16 | r.u(2) << 13 | rn << 5 | rd); break;          // tbl, 1 or 2 tables
            case 8: E(0x0E31B800 | q << 30 | r.u(q ? 3 : 2) << 22 | rn << 5 | rd); break;             // addv
            case 9: E(0x2EA1B800 | q << 30 | sz << 22 | rn << 5 | rd); break;                         // fcvtzu
            }
            break;
        }
        }
    }

    void One() {
        if (r.chance(14)) { Extra(); return; }
        const u32 x = r.u(100);
        if (x < mem_pct) Mem();
        else if (x < mem_pct + fp_pct) Fp();
        else if (x < mem_pct + fp_pct + vec_pct) Vec();
        else Int();
    }

    void Straight(u32 n) {
        for (u32 i = 0; i < n; ++i) One();
    }

    void Skip() {  // a forward conditional branch over 1..3 instructions
        bool fused = false;
        if (r.chance(40)) {
            fused = true;
            const u32 sf = r.u(2);
            switch (r.u(4)) {
            case 0: E(sf << 31 | 1u << 30 | 1u << 29 | 0x0B000000 | D() << 16 | D() << 5 | 31); break;            // cmp
            case 1: E(sf << 31 | 3u << 29 | 0x0A000000 | D() << 16 | D() << 5 | 31); break;                       // tst
            case 2: E(sf << 31 | 1u << 30 | 1u << 29 | 0x11000000 | r.u(64) << 10 | D() << 5 | 31); break;        // cmp imm
            case 3: { static constexpr std::array<u32, 4> op{0x00, 0x08, 0x10, 0x18}; E(0x1E202000 | r.u(2) << 22 | V() << 16 | V() << 5 | r.pick(op)); break; }
            }
        }
        const size_t at = out.size();
        E(0);
        Straight(1 + r.u(3));
        const u32 dist = u32(out.size() - at);
        switch (fused ? 0 : r.u(3)) {
        case 0: out[at] = 0x54000000 | dist << 5 | r.u(14); break;                                           // b.cond
        case 1: out[at] = r.u(2) << 31 | 0x34000000 | r.u(2) << 24 | dist << 5 | D(); break;                 // cbz/cbnz
        case 2: { const u32 bit = r.u(64); out[at] = (bit >> 5) << 31 | 0x36000000 | r.u(2) << 24 | (bit & 31) << 19 | dist << 5 | D(); break; }
        }
    }

    void Loop(u32 counter) {
        const u32 n = 2 + r.u(7);
        E(0x52800000 | n << 5 | counter);  // movz w, #n
        const size_t top = out.size();
        Straight(1 + r.u(6));
        if (r.chance(30)) Skip();
        if (r.chance(50)) {
            E(0x71000400 | counter << 5 | counter);  // subs w, w, #1
            const u32 back = u32(top - out.size()) & 0x7FFFF;
            E(0x54000000 | back << 5 | 1);  // b.ne
        } else {
            E(0x51000400 | counter << 5 | counter);  // sub w, w, #1
            const u32 back = u32(top - out.size()) & 0x7FFFF;
            E(0x35000000 | back << 5 | counter);  // cbnz w
        }
    }
};

static std::vector<u32> MakeProgram(u64 seed) {
    Rng r{seed};
    std::vector<u32> out;
    Gen g{r, out, 2 + r.u(7), 10 + r.u(45), 5 + r.u(25), 5 + r.u(20)};
    if (g.mem_pct + g.fp_pct + g.vec_pct > 95) g.vec_pct = 5;
    const u32 segments = 2 + r.u(9);
    std::vector<size_t> calls;
    std::vector<size_t> indirect_calls;
    for (u32 s = 0; s < segments; ++s) {
        if (r.chance(25)) {
            switch (r.u(4)) {
            case 0: g.Straight(20 + r.u(40)); break;  // long run: many live values
            case 1: indirect_calls.push_back(out.size()); out.push_back(0); out.push_back(0xD63F0200); break;  // adr x16 ; blr x16
            case 2: {  // a call inside a loop
                const u32 n = 2 + r.u(5);
                out.push_back(0x52800000 | n << 5 | kLoopB);
                const size_t top = out.size();
                g.Straight(r.u(3));
                if (r.chance(50)) { calls.push_back(out.size()); out.push_back(0); }
                else { indirect_calls.push_back(out.size()); out.push_back(0); out.push_back(0xD63F0200); }
                out.push_back(0x51000400 | kLoopB << 5 | kLoopB);
                out.push_back(0x35000000 | (u32(top - out.size()) & 0x7FFFF) << 5 | kLoopB);
                break;
            }
            case 3: g.Loop(kLoopB); break;
            }
            continue;
        }
        switch (r.u(8)) {
        case 0: case 1: case 2: g.Straight(2 + r.u(14)); break;
        case 3: g.Skip(); break;
        case 4: case 5: g.Loop(kLoopA); break;
        case 6: calls.push_back(out.size()); out.push_back(0); break;  // bl leaf
        case 7: g.Straight(1 + r.u(4)); out.push_back(0x14000001); break;  // b next (superblock following)
        }
    }
    out.push_back(0xD4000001);  // svc #0
    // Leaf functions.
    for (size_t at : calls) {
        out[at] = 0x94000000 | u32(out.size() - at);
        g.Straight(1 + r.u(5));
        out.push_back(r.chance(25) ? 0xD61F03C0 : 0xD65F03C0);  // br x30 / ret
    }
    for (size_t at : indirect_calls) {
        const u32 imm = u32(out.size() - at) * 4;
        out[at] = 0x10000000 | (imm & 3) << 29 | (imm >> 2) << 5 | 16;  // adr x16, leaf
        g.Straight(1 + r.u(5));
        out.push_back(0xD65F03C0);
    }
    out.push_back(0xD4000001);
    return out;
}

// ---------------------------------------------------------------------------------------------
static u64 Mix(u64 h, u64 v) { h ^= v; h *= 0x100000001B3ull; return h ^ (h >> 29); }

static const u64 kFloatBits32[] = {0, 0x80000000, 0x3F800000, 0xBF800000, 0x7F800000, 0xFF800000, 0x7FC00000, 0x7FA00000, 0x00000001, 0x40490FDB, 0x4B800000, 0x00800000};
static const u64 kFloatBits64[] = {0, 0x8000000000000000ull, 0x3FF0000000000000ull, 0xBFF0000000000000ull, 0x7FF0000000000000ull, 0x7FF8000000000000ull, 0x7FF4000000000000ull, 1, 0x400921FB54442D18ull, 0x4330000000000000ull};

static u64 RandLane(Rng& r) {
    switch (r.u(6)) {
    case 0: return r.next();
    case 1: return kFloatBits64[r.u(10)];
    case 2: return kFloatBits32[r.u(12)] | kFloatBits32[r.u(12)] << 32;
    case 3: { float f = float(s32(r.u(2000)) - 1000) / 8.0f; u32 b; std::memcpy(&b, &f, 4); return b | u64(r.u(2) ? 0 : r.next()) << 32; }
    case 4: { double d = double(s32(r.u(200000)) - 100000) / 64.0; u64 b; std::memcpy(&b, &d, 8); return b; }
    default: return r.u(256);
    }
}

struct Result { u64 core; u32 fpsr; u64 exceptions; };

static Result RunOnce(A64::Jit& jit, Env& env, u64 seed, u32 run, bool verbose) {
    Rng r{seed * 131 + run};
    std::memset(g_arena, 0, kSlowBase);
    std::memset(g_arena + kSlowBase + kSlowSize, 0, kArena - kSlowBase - kSlowSize);
    for (u64 a = 0x1C0000; a < 0x250000; a += 8) { const u64 v = (a % 64 == 0 || r.u(4)) ? r.next() : RandLane(r); std::memcpy(g_arena + a, &v, 8); }
    for (u64 a = 0; a < kSlowSize; a += 8) { const u64 v = r.u(3) ? r.next() : RandLane(r); std::memcpy(g_slow + a, &v, 8); }

    std::array<u64, 31> regs;
    for (auto& x : regs) x = r.u(4) == 0 ? r.u(256) : (r.u(3) == 0 ? u64(s64(s32(r.next()))) : r.next());
    for (u32 p : kPtr) {
        const bool slow = run == 1 ? r.chance(50) : (run == 2 ? r.chance(15) : false);
        regs[p] = (slow ? kSlowBase + 0x4000 : kPtrBase + 0x4000) + r.u(0x4000) * (r.chance(80) ? 8 : 1);
        if (g_edge && r.chance(g_edge)) regs[p] = (regs[p] & ~u64(0xFFF)) + 0x1000 - 1 - r.u(12);  // PROBE_EDGE
    }
    jit.SetRegisters(regs);
    jit.SetSP(kPtrBase + 0x20000);
    std::array<Vector, 32> vecs;
    for (auto& v : vecs) v = {RandLane(r), r.u(3) ? RandLane(r) : 0};
    jit.SetVectors(vecs);
    jit.SetPstate(r.u(16) << 28);
    jit.SetFpsr(0);
    env.tpidr = r.next();
    env.tpidrro = r.next();
    jit.SetPC(env.code_base);
    env.exceptions = 0;
    jit.ClearHalt();
    env.done = false;
    for (int spins = 0; spins < 64 && !env.done; ++spins) { jit.ClearHalt(); const auto hr = jit.Run(); if (g_trace) std::printf("    Run -> %x pc=%llx\n", unsigned(hr), (unsigned long long)jit.GetPC()); }
    if (!env.done) std::fprintf(stderr, "seed %llu run %u: never reached the end\n", (unsigned long long)seed, run);

    u64 h = 0xCBF29CE484222325ull;
    const auto out = jit.GetRegisters();
    for (u64 x : out) h = Mix(h, x);
    h = Mix(h, jit.GetSP());
    const auto ov = jit.GetVectors();
    for (const auto& v : ov) { h = Mix(h, v[0]); h = Mix(h, v[1]); }
    h = Mix(h, jit.GetPstate() & 0xF0000000);
    h = Mix(h, jit.GetPC());
    h = Mix(h, env.tpidr);
    if (!env.done) h = 0xDEAD0000DEAD0000ull;  // the program never reached its end
    u64 mh = 0;
    for (u64 a = 0; a < kArena; a += 8) { if (a >= kSlowBase && a < kSlowBase + kSlowSize) continue; u64 v; std::memcpy(&v, g_arena + a, 8); mh = mh * 1000003 + v; }
    for (u64 a = 0; a < kSlowSize; a += 8) { u64 v; std::memcpy(&v, g_slow + a, 8); mh = mh * 1000003 + v; }
    h = Mix(h, mh);
    if (verbose) {
        std::printf("  run %u pc=%llx nzcv=%x fpsr=%x exc=%llu memhash=%016llx\n", run, (unsigned long long)jit.GetPC(), jit.GetPstate() >> 28, jit.GetFpsr(), (unsigned long long)env.exceptions, (unsigned long long)mh);
        for (int i = 0; i < 31; ++i) std::printf("    x%-2d %016llx\n", i, (unsigned long long)out[i]);
        for (int i = 0; i < 32; ++i) std::printf("    v%-2d %016llx %016llx\n", i, (unsigned long long)ov[i][1], (unsigned long long)ov[i][0]);
        // Dirty memory words, to locate a memory difference.
        Rng r2{seed * 131 + run};
        for (u64 a = 0x1C0000; a < 0x250000; a += 8) {
            const u64 v0 = (a % 64 == 0 || r2.u(4)) ? r2.next() : RandLane(r2);
            u64 v; std::memcpy(&v, g_arena + a, 8);
            if (v != v0) std::printf("    mem %06llx %016llx\n", (unsigned long long)a, (unsigned long long)v);
        }
        for (u64 a = 0; a < kSlowSize; a += 8) {
            const u64 v0 = r2.u(3) ? r2.next() : RandLane(r2);
            u64 v; std::memcpy(&v, g_slow + a, 8);
            if (v != v0) std::printf("    slow %06llx %016llx\n", (unsigned long long)(kSlowBase + a), (unsigned long long)v);
        }
    }
    return {h, jit.GetFpsr(), env.exceptions};
}

int main(int argc, char** argv) {
    const u64 first = argc > 1 ? std::strtoull(argv[1], nullptr, 0) : 1;
    const u64 count = argc > 2 ? std::strtoull(argv[2], nullptr, 0) : 100;
    const bool verbose = argc > 3;
    u8* map = static_cast<u8*>(mmap(nullptr, kGuard * 2 + kArena, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
    if (map == MAP_FAILED) { std::perror("mmap"); return 1; }
    g_arena = map + kGuard;
    mprotect(g_arena, kArena, PROT_READ | PROT_WRITE);
    mprotect(g_arena + kSlowBase, kSlowSize, PROT_NONE);

    Env env;
    A64::UserConfig conf;
    ExclusiveMonitor monitor{1};
    conf.callbacks = &env;
    conf.global_monitor = &monitor;
    conf.fastmem_pointer = reinterpret_cast<uintptr_t>(g_arena);
    conf.fastmem_address_space_bits = 64;
    conf.silently_mirror_fastmem = false;
    conf.fastmem_exclusive_access = true;
    conf.recompile_on_exclusive_fastmem_failure = true;
    conf.unsafe_optimizations = true;
    conf.optimizations |= OptimizationFlag::Unsafe_UnfuseFMA | OptimizationFlag::Unsafe_IgnoreGlobalMonitor;
    conf.define_unpredictable_behaviour = true;
    conf.wall_clock_cntpct = true;
    conf.enable_cycle_counting = false;
    conf.tpidr_el0 = &env.tpidr;
    conf.tpidrro_el0 = &env.tpidrro;
    conf.code_cache_size = 64u << 20;
    if (std::getenv("PROBE_NOFASTMEM")) conf.fastmem_pointer = std::nullopt;
    if (std::getenv("PROBE_PT")) {
        // Page table shaped like the emulator's: absolute offsets, attribute bits masked, marked bit 0.
        const size_t entries = size_t(1) << (39 - 12);
        void** pt = static_cast<void**>(mmap(nullptr, entries * 8, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
        for (u64 a = 0; a < kArena; a += 0x1000) {
            if (a >= kSlowBase && a < kSlowBase + kSlowSize) continue;
            pt[a >> 12] = g_arena;
        }
        conf.page_table = pt;
        conf.code_cache_size = 512u << 20;
        conf.page_table_address_space_bits = 39;
        conf.page_table_pointer_mask = ~u64(7);
        conf.page_table_marked_bit = u8(0);
        conf.silently_mirror_page_table = false;
        conf.absolute_offset_page_table = true;
        conf.detect_misaligned_access_via_page_table = 16 | 32 | 64 | 128;
        conf.only_detect_misalignment_via_page_table_on_page_boundary = true;
    }
    A64::Jit jit{conf};
    env.jit = &jit;

    const u32 runs = std::getenv("PROBE_RUNS") ? std::atoi(std::getenv("PROBE_RUNS")) : 3;
    for (u64 seed = first; seed < first + count; ++seed) {
        env.code = MakeProgram(seed);
        if (const char* f = std::getenv("PROBE_CODE")) {
            env.code.clear();
            FILE* fp = std::fopen(f, "r");
            unsigned w;
            while (fp && std::fscanf(fp, "%x", &w) == 1) env.code.push_back(w);
            if (fp) std::fclose(fp);
        }
        env.code_base = 0x10000000 + (seed - first) * 0x1000;
        Rng fr{seed ^ 0x5555};
        u32 fpcr = 0;
        if (fr.chance(12)) fpcr |= 1u << 25;
        if (fr.chance(8)) fpcr |= 1u << 24;
        if (fr.chance(8)) fpcr |= fr.u(4) << 22;
        jit.SetFpcr(fpcr);
        if (verbose) {
            std::printf("seed %llu fpcr=%x code:\n", (unsigned long long)seed, fpcr);
            for (size_t i = 0; i < env.code.size(); ++i) std::printf("  %3zu: %08x\n", i, env.code[i]);
        }
        std::printf("%llu", (unsigned long long)seed);
        for (u32 run = 0; run < runs; ++run) {
            const Result res = RunOnce(jit, env, seed, run, verbose);
            std::printf(" %016llx/%02x/%llu", (unsigned long long)res.core, res.fpsr, (unsigned long long)res.exceptions);
        }
        std::printf("\n");
        if ((seed - first) % 2000 == 1999) jit.ClearCache();
    }
    std::fprintf(stderr, "callback reads %llu writes %llu\n", (unsigned long long)g_fault_reads, (unsigned long long)g_fault_writes);
    return 0;
}
