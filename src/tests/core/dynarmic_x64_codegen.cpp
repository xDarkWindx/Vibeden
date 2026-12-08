// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#if defined(ARCHITECTURE_x86_64)

#include <array>
#include <bit>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "common/common_types.h"
#include "common/host_memory.h"
#include "dynarmic/interface/A32/a32.h"
#include "dynarmic/interface/A32/config.h"
#include "dynarmic/interface/A64/a64.h"
#include "dynarmic/interface/A64/config.h"
#include "dynarmic/interface/optimization_flags.h"

namespace {

constexpr u32 kSvc0 = 0xD4000001u;

constexpr u32 AddImm64(u32 rd, u32 rn, u32 imm12) {
    return 0x91000000u | ((imm12 & 0xFFFu) << 10) | ((rn & 31u) << 5) | (rd & 31u);
}

constexpr u32 SubImm64(u32 rd, u32 rn, u32 imm12) {
    return 0xD1000000u | ((imm12 & 0xFFFu) << 10) | ((rn & 31u) << 5) | (rd & 31u);
}

constexpr u32 AddReg64(u32 rd, u32 rn, u32 rm) {
    return 0x8B000000u | ((rm & 31u) << 16) | ((rn & 31u) << 5) | (rd & 31u);
}

constexpr u32 EorReg64(u32 rd, u32 rn, u32 rm) {
    return 0xCA000000u | ((rm & 31u) << 16) | ((rn & 31u) << 5) | (rd & 31u);
}

constexpr u32 SubsReg64(u32 rd, u32 rn, u32 rm) {
    return 0xEB000000u | ((rm & 31u) << 16) | ((rn & 31u) << 5) | (rd & 31u);
}

constexpr u32 AndsReg64(u32 rd, u32 rn, u32 rm) {
    return 0xEA000000u | ((rm & 31u) << 16) | ((rn & 31u) << 5) | (rd & 31u);
}

constexpr u32 Adc64(u32 rd, u32 rn, u32 rm) {
    return 0x9A000000u | ((rm & 31u) << 16) | ((rn & 31u) << 5) | (rd & 31u);
}

constexpr u32 Adcs64(u32 rd, u32 rn, u32 rm) {
    return 0xBA000000u | ((rm & 31u) << 16) | ((rn & 31u) << 5) | (rd & 31u);
}

constexpr u32 Adc32(u32 rd, u32 rn, u32 rm) {
    return 0x1A000000u | ((rm & 31u) << 16) | ((rn & 31u) << 5) | (rd & 31u);
}

constexpr u32 Adcs32(u32 rd, u32 rn, u32 rm) {
    return 0x3A000000u | ((rm & 31u) << 16) | ((rn & 31u) << 5) | (rd & 31u);
}

constexpr u32 Movz64(u32 rd, u16 imm16, u32 hw = 0) {
    return 0xD2800000u | ((hw & 3u) << 21) | (u32(imm16) << 5) | (rd & 31u);
}

constexpr u32 Movk64(u32 rd, u16 imm16, u32 hw) {
    return 0xF2800000u | ((hw & 3u) << 21) | (u32(imm16) << 5) | (rd & 31u);
}

constexpr u32 Movn64(u32 rd, u16 imm16, u32 hw = 0) {
    return 0x92800000u | ((hw & 3u) << 21) | (u32(imm16) << 5) | (rd & 31u);
}

constexpr u32 StpWPostIdx(u32 rt1, u32 rt2, u32 rn, s32 imm_bytes) {
    const u32 imm7 = static_cast<u32>(imm_bytes / 4) & 0x7Fu;
    return 0x28800000u | (imm7 << 15) | ((rt2 & 31u) << 10) | ((rn & 31u) << 5) | (rt1 & 31u);
}

constexpr u32 LdrXImm(u32 rt, u32 rn, u32 imm_bytes) {
    return 0xF9400000u | (((imm_bytes / 8u) & 0xFFFu) << 10) | ((rn & 31u) << 5) | (rt & 31u);
}

constexpr u32 StrXImm(u32 rt, u32 rn, u32 imm_bytes) {
    return 0xF9000000u | (((imm_bytes / 8u) & 0xFFFu) << 10) | ((rn & 31u) << 5) | (rt & 31u);
}

constexpr u32 LdrSImm(u32 rt, u32 rn, u32 imm_bytes) {
    return 0xBD400000u | (((imm_bytes / 4u) & 0xFFFu) << 10) | ((rn & 31u) << 5) | (rt & 31u);
}

constexpr u32 StrSImm(u32 rt, u32 rn, u32 imm_bytes) {
    return 0xBD000000u | (((imm_bytes / 4u) & 0xFFFu) << 10) | ((rn & 31u) << 5) | (rt & 31u);
}

constexpr u32 SturH(u32 rt, u32 rn, s32 simm9) {
    return 0x7C000000u | ((static_cast<u32>(simm9) & 0x1FFu) << 12) | ((rn & 31u) << 5) | (rt & 31u);
}

constexpr u32 UcvtfSX(u32 sd, u32 xn) {
    return 0x9E230000u | ((xn & 31u) << 5) | (sd & 31u);
}

constexpr u32 FmaddS(u32 sd, u32 sn, u32 sm, u32 sa) {
    return 0x1F000000u | ((sm & 31u) << 16) | ((sa & 31u) << 10) | ((sn & 31u) << 5) | (sd & 31u);
}

constexpr u32 FcmpS(u32 sn, u32 sm) {
    return 0x1E202000u | ((sm & 31u) << 16) | ((sn & 31u) << 5);
}

constexpr u32 FcselS(u32 sd, u32 sn, u32 sm, u32 cond) {
    return 0x1E200C00u | ((sm & 31u) << 16) | ((cond & 15u) << 12) | ((sn & 31u) << 5) | (sd & 31u);
}

constexpr u32 Cbnz64(u32 rn, s32 imm_insns) {
    return 0xB5000000u | ((static_cast<u32>(imm_insns) & 0x7FFFFu) << 5) | (rn & 31u);
}

constexpr u32 BCond(u32 cond, s32 imm_insns) {
    return 0x54000000u | ((static_cast<u32>(imm_insns) & 0x7FFFFu) << 5) | (cond & 15u);
}

constexpr u64 kCodeBase = 0x00001000ULL;
constexpr u64 kRamBase = 0x00010000ULL;
constexpr size_t kRamSize = 0x00010000ULL; // 64 KiB (16 pages)
constexpr size_t kPageSize = 4096;

struct SimpleA64Env final : public Dynarmic::A64::UserCallbacks {
    std::vector<u32> code;
    std::vector<u8> ram;
    std::vector<u8> fallback_ram;
    Dynarmic::A64::Jit* jit = nullptr;
    u64 fallback_reads = 0;
    u64 fallback_writes = 0;
    bool allow_unmapped_fallback = false;
    u64 unmapped_base = 0x00020000ULL;

    SimpleA64Env() : ram(kRamSize, 0), fallback_ram(kPageSize * 4, 0) {}

    std::optional<u32> MemoryReadCode(Dynarmic::A64::VAddr vaddr) override {
        if (vaddr >= kCodeBase && vaddr < kCodeBase + code.size() * 4) {
            return code[(vaddr - kCodeBase) / 4];
        }
        return kSvc0;
    }

    u8* ResolveByte(u64 vaddr) {
        if (vaddr >= kRamBase && vaddr < kRamBase + ram.size()) {
            return &ram[vaddr - kRamBase];
        }
        if (allow_unmapped_fallback && vaddr >= unmapped_base && vaddr < unmapped_base + fallback_ram.size()) {
            return &fallback_ram[vaddr - unmapped_base];
        }
        return nullptr;
    }

    u64 MemoryRead(Dynarmic::A64::VAddr vaddr, size_t size) override {
        ++fallback_reads;
        u64 val = 0;
        for (size_t i = 0; i < size; ++i) {
            if (u8* p = ResolveByte(vaddr + i)) {
                val |= u64(*p) << (i * 8);
            }
        }
        return val;
    }

    Dynarmic::A64::Vector MemoryRead128(Dynarmic::A64::VAddr vaddr) override {
        return {MemoryRead(vaddr, 8), MemoryRead(vaddr + 8, 8)};
    }

    void MemoryWrite(Dynarmic::A64::VAddr vaddr, u64 value, size_t size) override {
        ++fallback_writes;
        for (size_t i = 0; i < size; ++i) {
            if (u8* p = ResolveByte(vaddr + i)) {
                *p = static_cast<u8>((value >> (i * 8)) & 0xFFu);
            }
        }
    }

    void MemoryWrite128(Dynarmic::A64::VAddr vaddr, Dynarmic::A64::Vector value) override {
        MemoryWrite(vaddr, value[0], 8);
        MemoryWrite(vaddr + 8, value[1], 8);
    }

    bool MemoryWriteExclusive8(Dynarmic::A64::VAddr, u8, u8) override { return true; }
    bool MemoryWriteExclusive16(Dynarmic::A64::VAddr, u16, u16) override { return true; }
    bool MemoryWriteExclusive32(Dynarmic::A64::VAddr, u32, u32) override { return true; }
    bool MemoryWriteExclusive64(Dynarmic::A64::VAddr, u64, u64) override { return true; }
    bool MemoryWriteExclusive128(Dynarmic::A64::VAddr, Dynarmic::A64::Vector, Dynarmic::A64::Vector) override {
        return true;
    }

    void CallSVC(u32) override {
        if (jit) {
            jit->HaltExecution();
        }
    }

    void ExceptionRaised(Dynarmic::A64::VAddr, Dynarmic::A64::Exception) override {
        if (jit) {
            jit->HaltExecution();
        }
    }

    void AddTicks(u64) override {}
    u64 GetTicksRemaining() override { return 100000; }
    u64 GetCNTPCT() override { return 0; }
};

u64 ExpectedFold14(const std::array<u64, 14>& vals) {
    u64 acc = 0;
    for (size_t i = 0; i < vals.size(); ++i) {
        const u64 v = vals[i] + (i + 1);
        acc ^= v;
        acc += v;
    }
    return acc;
}

void RunPageTableMisalignedCase(bool absolute_offset, u32 address_space_bits, bool mirror) {
    SimpleA64Env env;
    // Page table covering [0x00000, 0x40000) -> 64 pages.
    std::vector<void*> page_table(64, nullptr);
    for (size_t p = kRamBase / kPageSize; p < (kRamBase + kRamSize) / kPageSize; ++p) {
        if (absolute_offset) {
            // page + vaddr == &ram[vaddr - kRamBase] => page = ram.data() - kRamBase
            page_table[p] = env.ram.data() - kRamBase;
        } else {
            page_table[p] = env.ram.data() + (p * kPageSize - kRamBase);
        }
    }

    // Build a single block with 14 live GPR values (X1..X14) alive across a misaligned
    // page-boundary-crossing STP W14, W11, [X21], #232 in page-table mode.
    // Without the fix in emit_x64_memory.h (pt/bit_count allocated after EmitDetectMisalignedVAddr),
    // ScratchGpr spills a live GPR only on the non-crossing path; on the crossing path the spill
    // is bypassed and the reload reads stale values from run 1.
    for (u32 r = 1; r <= 14; ++r) {
        env.code.push_back(AddImm64(r, r, r));
    }
    env.code.push_back(StpWPostIdx(14, 11, 21, 232));
    env.code.push_back(Movz64(0, 0));
    for (u32 r = 1; r <= 14; ++r) {
        env.code.push_back(EorReg64(0, 0, r));
        env.code.push_back(AddReg64(0, 0, r));
    }
    env.code.push_back(kSvc0);

    Dynarmic::A64::UserConfig conf{};
    conf.callbacks = &env;
    conf.page_table = page_table.data();
    conf.page_table_address_space_bits = address_space_bits;
    conf.silently_mirror_page_table = mirror;
    conf.absolute_offset_page_table = absolute_offset;
    conf.page_table_pointer_mask = 0;
    conf.detect_misaligned_access_via_page_table = 16 | 32 | 64 | 128;
    conf.only_detect_misalignment_via_page_table_on_page_boundary = true;
    conf.fastmem_pointer = std::nullopt;
    conf.enable_cycle_counting = false;
    conf.code_cache_size = 16u << 20;

    Dynarmic::A64::Jit jit{conf};
    env.jit = &jit;

    const std::array<u64, 14> run1_vals = {
        0x1111111100000001ULL, 0x2222222200000002ULL, 0x3333333300000003ULL, 0x4444444400000004ULL,
        0x5555555500000005ULL, 0x6666666600000006ULL, 0x7777777700000007ULL, 0x8888888800000008ULL,
        0x9999999900000009ULL, 0xAAAAAAAA0000000AULL, 0xBBBBBBBB0000000BULL, 0xCCCCCCCC0000000CULL,
        0xDDDDDDDD0000000DULL, 0xEEEEEEEE0000000EULL,
    };
    const std::array<u64, 14> run2_vals = {
        0x0102030405060708ULL, 0x1112131415161718ULL, 0x2122232425262728ULL, 0x3132333435363738ULL,
        0x4142434445464748ULL, 0x5152535455565758ULL, 0x6162636465666768ULL, 0x7172737475767778ULL,
        0x8182838485868788ULL, 0x9192939495969798ULL, 0xA1A2A3A4A5A6A7A8ULL, 0xB1B2B3B4B5B6B7B8ULL,
        0xC1C2C3C4C5C6C7C8ULL, 0xD1D2D3D4D5D6D7D8ULL,
    };

    // Run 1: aligned address in RAM -> takes page-table fast path (priming any spill slots with run1 values).
    jit.Reset();
    jit.SetPC(kCodeBase);
    for (u32 r = 1; r <= 14; ++r) {
        jit.SetRegister(r, run1_vals[r - 1]);
    }
    jit.SetRegister(21, kRamBase + 0x100);
    jit.Run();
    REQUIRE(jit.GetRegister(0) == ExpectedFold14(run1_vals));
    REQUIRE(jit.GetRegister(21) == kRamBase + 0x100 + 232);

    // Run 2: page-boundary-crossing address (0x10FFF..0x11006) -> takes detect_boundary -> abort callback.
    jit.SetPC(kCodeBase);
    for (u32 r = 1; r <= 14; ++r) {
        jit.SetRegister(r, run2_vals[r - 1]);
    }
    const u64 crossing_addr = kRamBase + kPageSize - 1;
    jit.SetRegister(21, crossing_addr);
    const u64 writes_before = env.fallback_writes;
    jit.Run();

    REQUIRE(env.fallback_writes > writes_before);
    REQUIRE(jit.GetRegister(0) == ExpectedFold14(run2_vals));
    REQUIRE(jit.GetRegister(21) == crossing_addr + 232);

    u32 stored_lo = 0;
    u32 stored_hi = 0;
    std::memcpy(&stored_lo, env.ram.data() + (crossing_addr - kRamBase), 4);
    std::memcpy(&stored_hi, env.ram.data() + (crossing_addr - kRamBase) + 4, 4);
    REQUIRE(stored_lo == static_cast<u32>(run2_vals[13] + 14));
    REQUIRE(stored_hi == static_cast<u32>(run2_vals[10] + 11));
}

} // namespace

TEST_CASE("A64 page-table misaligned boundary crossing preserves live GPRs", "[core][dynarmic]") {
    SECTION("relative page table (39-bit)") {
        RunPageTableMisalignedCase(false, 39, false);
    }
    SECTION("absolute offset page table (share_tmp_with_page)") {
        RunPageTableMisalignedCase(true, 39, false);
    }
    SECTION("mirrored 48-bit page table (BMI2 bzhi path)") {
        RunPageTableMisalignedCase(false, 48, true);
    }
}

TEST_CASE("A64 UCVTF S, X preserves live GPRs across sign branch", "[core][dynarmic]") {
    SimpleA64Env env;
    // 14 live GPR values (X1..X14) across UCVTF S0, X15 followed by STUR H2, [X14, #-16]
    // and folding all 14 live GPRs into X0.
    // Without the fix in emit_x64_floating_point.cpp (tmp allocated inside `negative:` branch),
    // run 1 (bit 63 == 1) spills into a stack slot, and run 2 (bit 63 == 0) skips `negative:`
    // and reloads run 1's stale value.
    for (u32 r = 1; r <= 14; ++r) {
        env.code.push_back(AddImm64(r, r, r));
    }
    env.code.push_back(UcvtfSX(0, 15));
    env.code.push_back(SturH(2, 14, -16));
    env.code.push_back(Movz64(0, 0));
    for (u32 r = 1; r <= 14; ++r) {
        env.code.push_back(EorReg64(0, 0, r));
        env.code.push_back(AddReg64(0, 0, r));
    }
    env.code.push_back(kSvc0);

    Dynarmic::A64::UserConfig conf{};
    conf.callbacks = &env;
    conf.enable_cycle_counting = false;
    conf.code_cache_size = 16u << 20;

    Dynarmic::A64::Jit jit{conf};
    env.jit = &jit;

    const std::array<u64, 14> run1_vals = {
        0x1000000100000001ULL, 0x2000000200000002ULL, 0x3000000300000003ULL, 0x4000000400000004ULL,
        0x5000000500000005ULL, 0x6000000600000006ULL, 0x7000000700000007ULL, 0x8000000800000008ULL,
        0x9000000900000009ULL, 0xA000000A0000000AULL, 0xB000000B0000000BULL, 0xC000000C0000000CULL,
        0xD000000D0000000DULL, kRamBase + 0x200 - 14,
    };
    const std::array<u64, 14> run2_vals = {
        0x0123456789ABCDEFULL, 0x1123456789ABCDEFULL, 0x2123456789ABCDEFULL, 0x3123456789ABCDEFULL,
        0x4123456789ABCDEFULL, 0x5123456789ABCDEFULL, 0x6123456789ABCDEFULL, 0x7123456789ABCDEFULL,
        0x8123456789ABCDEFULL, 0x9123456789ABCDEFULL, 0xA123456789ABCDEFULL, 0xB123456789ABCDEFULL,
        0xC123456789ABCDEFULL, kRamBase + 0x400 - 14,
    };

    // Run 1: negative signed interpretation (bit 63 == 1) -> enters `negative:` branch.
    jit.Reset();
    jit.SetPC(kCodeBase);
    for (u32 r = 1; r <= 14; ++r) {
        jit.SetRegister(r, run1_vals[r - 1]);
    }
    const u64 neg_u64 = 0x8000000000001000ULL;
    jit.SetRegister(15, neg_u64);
    jit.SetVector(2, {0xBEEF1234ULL, 0});
    jit.Run();

    const float expected_neg = static_cast<float>(neg_u64);
    REQUIRE(static_cast<u32>(jit.GetVector(0)[0]) == std::bit_cast<u32>(expected_neg));
    REQUIRE(jit.GetRegister(0) == ExpectedFold14(run1_vals));

    // Run 2: positive signed interpretation (bit 63 == 0) -> skips `negative:` branch.
    jit.SetPC(kCodeBase);
    for (u32 r = 1; r <= 14; ++r) {
        jit.SetRegister(r, run2_vals[r - 1]);
    }
    const u64 pos_u64 = 0x0000000000012345ULL;
    jit.SetRegister(15, pos_u64);
    jit.SetVector(2, {0xCAFE5678ULL, 0});
    jit.Run();

    const float expected_pos = static_cast<float>(pos_u64);
    REQUIRE(static_cast<u32>(jit.GetVector(0)[0]) == std::bit_cast<u32>(expected_pos));
    REQUIRE(jit.GetRegister(0) == ExpectedFold14(run2_vals));
    u16 stored_h = 0;
    std::memcpy(&stored_h, env.ram.data() + (0x400 - 16), 2);
    REQUIRE(stored_h == 0x5678u);
}

TEST_CASE("A64 EmitAdd with constant carry_in=1 handles flags and signed displacements", "[core][dynarmic]") {
    auto run_add_c1 = [](bool is_64, bool set_flags, u64 lhs, u64 rhs_imm, u64& out_res, u32& out_nzcv) {
        SimpleA64Env env;
        // SUBS XZR, X0, X0 -> sets C = 1 (folded to constant carry_in=1 by IR pass).
        env.code.push_back(SubsReg64(31, 0, 0));
        // Materialize constant rhs_imm in X1 (folded to immediate by ConstantPropagation).
        env.code.push_back(Movz64(1, static_cast<u16>(rhs_imm & 0xFFFFu), 0));
        env.code.push_back(Movk64(1, static_cast<u16>((rhs_imm >> 16) & 0xFFFFu), 1));
        env.code.push_back(Movk64(1, static_cast<u16>((rhs_imm >> 32) & 0xFFFFu), 2));
        env.code.push_back(Movk64(1, static_cast<u16>((rhs_imm >> 48) & 0xFFFFu), 3));
        if (is_64) {
            env.code.push_back(set_flags ? Adcs64(2, 0, 1) : Adc64(2, 0, 1));
        } else {
            env.code.push_back(set_flags ? Adcs32(2, 0, 1) : Adc32(2, 0, 1));
        }
        env.code.push_back(kSvc0);

        Dynarmic::A64::UserConfig conf{};
        conf.callbacks = &env;
        conf.enable_cycle_counting = false;
        conf.code_cache_size = 16u << 20;

        Dynarmic::A64::Jit jit{conf};
        env.jit = &jit;
        jit.SetPC(kCodeBase);
        jit.SetRegister(0, lhs);
        jit.Run();
        out_res = jit.GetRegister(2);
        out_nzcv = jit.GetPstate() & 0xF0000000u;
    };

    u64 res = 0;
    u32 nzcv = 0;

    // 64-bit ADCS with INT32_MAX (0x7FFFFFFF) + carry_in=1: must use stc+adc, not lea!
    run_add_c1(true, true, 0x100ULL, 0x000000007FFFFFFFULL, res, nzcv);
    REQUIRE(res == 0x0000000080000100ULL);
    REQUIRE(nzcv == 0x00000000u);

    // 64-bit ADCS overflow + carry check: 0xFFFFFFFF80000000 + 0x7FFFFFFF + 1 == 0 (Z=1, C=1).
    run_add_c1(true, true, 0xFFFFFFFF80000000ULL, 0x000000007FFFFFFFULL, res, nzcv);
    REQUIRE(res == 0ULL);
    REQUIRE(nzcv == 0x60000000u); // Z | C

    // 64-bit ADC (no flags) with INT32_MAX (0x7FFFFFFF): s32+1 overflows disp32, must NOT wrap negative!
    run_add_c1(true, false, 0x100ULL, 0x000000007FFFFFFFULL, res, nzcv);
    REQUIRE(res == 0x0000000080000100ULL);

    // 64-bit ADC (no flags) with negative s32 immediates (-5, -1, INT32_MIN).
    run_add_c1(true, false, 0x100ULL, static_cast<u64>(-5LL), res, nzcv);
    REQUIRE(res == 0x100ULL - 4ULL);

    run_add_c1(true, false, 0x100ULL, static_cast<u64>(-1LL), res, nzcv);
    REQUIRE(res == 0x100ULL);

    run_add_c1(true, false, 0x0000000100000000ULL, static_cast<u64>(-0x80000000LL), res, nzcv);
    REQUIRE(res == 0x0000000080000001ULL);

    // 32-bit ADCS with 0x7FFFFFFF + carry_in=1: 0x80000000 + 0x7FFFFFFF + 1 == 0 (Z=1, C=1, V=0).
    run_add_c1(false, true, 0x80000000ULL, 0x7FFFFFFFULL, res, nzcv);
    REQUIRE(res == 0ULL);
    REQUIRE(nzcv == 0x60000000u);

    // 32-bit ADC (no flags) with -5.
    run_add_c1(false, false, 0x100ULL, 0xFFFFFFFBULL, res, nzcv);
    REQUIRE(res == 0xFCULL);

    // A32 path: MSR APSR_nzcvq, #0x20000000 (C=1) folds A32GetCFlag() to immediate carry_in=1,
    // directly exercising EmitAdd's carry_in==1 immediate branch for out-of-range s32 (0x80000000)
    // both with and without flag updates (ADCS / ADC).
    struct SimpleA32Env final : public Dynarmic::A32::UserCallbacks {
        std::vector<u32> code;
        Dynarmic::A32::Jit* jit = nullptr;

        std::optional<u32> MemoryReadCode(Dynarmic::A32::VAddr vaddr) override {
            if (vaddr < code.size() * 4) {
                return code[vaddr / 4];
            }
            return 0xEF000000u; // SVC #0
        }
        u64 MemoryRead(Dynarmic::A32::VAddr, size_t) override { return 0; }
        void MemoryWrite(Dynarmic::A32::VAddr, u64, size_t) override {}
        void CallSVC(u32) override {
            if (jit) {
                jit->HaltExecution();
            }
        }
        void ExceptionRaised(Dynarmic::A32::VAddr, Dynarmic::A32::Exception) override {
            if (jit) {
                jit->HaltExecution();
            }
        }
        void AddTicks(u64) override {}
        u64 GetTicksRemaining() override { return 100000; }
    };

    {
        SimpleA32Env a32_env;
        // MOVS r1, #0x80000000 (rot=1, imm8=2 -> carry out = 1 -> A32SetCFlag(true) -> immediate carry_in=1!)
        // ADCS r2, r0, #0x80000000 (imm8=2, rot=1 -> 2 ROR 2 = 0x80000000)
        // SVC #0
        a32_env.code = {0xE3B01102u, 0xE2B02102u, 0xEF000000u};
        Dynarmic::A32::UserConfig a32_conf{};
        a32_conf.callbacks = &a32_env;
        a32_conf.enable_cycle_counting = false;
        Dynarmic::A32::Jit a32_jit{a32_conf};
        a32_env.jit = &a32_jit;

        a32_jit.Regs()[15] = 0;
        a32_jit.Regs()[0] = 0x100u;
        a32_jit.Run();
        // 0x100 + 0x80000000 + 1 = 0x80000101 -> N=1, Z=0, C=0, V=0 (0x80000000)
        REQUIRE(a32_jit.Regs()[2] == 0x80000101u);
        REQUIRE((a32_jit.Cpsr() & 0xF0000000u) == 0x80000000u);
    }
    {
        SimpleA32Env a32_env;
        // MOVS r1, #0x80000000 (sets immediate carry_in=1)
        // ADC r2, r0, #0xFF000000 (no flags, negative s32 immediate)
        // SVC #0
        a32_env.code = {0xE3B01102u, 0xE2A024FFu, 0xEF000000u};
        Dynarmic::A32::UserConfig a32_conf{};
        a32_conf.callbacks = &a32_env;
        a32_conf.enable_cycle_counting = false;
        Dynarmic::A32::Jit a32_jit{a32_conf};
        a32_env.jit = &a32_jit;

        a32_jit.Regs()[15] = 0;
        a32_jit.Regs()[0] = 0x02000000u;
        a32_jit.Run();
        REQUIRE(a32_jit.Regs()[2] == 0x01000001u);
    }
}

TEST_CASE("A64 FPMulAdd32 FZ fallback clears upper XMM bits", "[core][dynarmic]") {
    SimpleA64Env env;
    // FMADD S0, S1, S2, S3 -> triggers FZ rounding fallback when S1*S2 rounds to f32_smallest_normal
    // (0x00800000) before flushing to zero; A64SetS relies on MarkXmmUpper32Zero.
    env.code.push_back(FmaddS(0, 1, 2, 3));
    env.code.push_back(kSvc0);

    Dynarmic::A64::UserConfig conf{};
    conf.callbacks = &env;
    conf.enable_cycle_counting = false;
    conf.code_cache_size = 16u << 20;

    Dynarmic::A64::Jit jit{conf};
    env.jit = &jit;
    jit.SetPC(kCodeBase);
    jit.SetFpcr(1u << 24); // FZ = 1, DN = 0, RMode = TieEven
    // Pre-poison V0 upper bits; S1=2^-126 (0x00800000), S2=1-2^-24 (0x3F7FFFFF), S3=0.0.
    jit.SetVector(0, {0xDEADBEEF11111111ULL, 0xCAFEBABE22222222ULL});
    jit.SetVector(1, {0x00800000ULL, 0});
    jit.SetVector(2, {0x3F7FFFFFULL, 0});
    jit.SetVector(3, {0x00000000ULL, 0});
    jit.Run();

    // Result must flush to +0.0 and bits 32..127 must be zero.
    const auto v0 = jit.GetVector(0);
    REQUIRE(v0[0] == 0ULL);
    REQUIRE(v0[1] == 0ULL);
}

TEST_CASE("A64 PreservesHostFlags and flag-branch sequences remain exact", "[core][dynarmic]") {
    SimpleA64Env env;
    // Exercise FCMP -> FCSEL -> ANDS -> B.NE -> FCMP (Pre-pass 2b + GetNZCVFromOp).
    env.code.push_back(FcmpS(0, 1));        // S0 > S1 -> GT
    env.code.push_back(FcselS(2, 3, 4, 12)); // cond=GT (12): S2 = S3
    env.code.push_back(AndsReg64(5, 6, 7)); // standalone GetNZCVFromOp (test)
    env.code.push_back(BCond(1, 3));        // B.NE +3 -> lands on MOVZ X8, #42
    env.code.push_back(Movz64(8, 99));
    env.code.push_back(kSvc0);
    env.code.push_back(Movz64(8, 42));
    env.code.push_back(kSvc0);

    Dynarmic::A64::UserConfig conf{};
    conf.callbacks = &env;
    conf.enable_cycle_counting = false;
    conf.code_cache_size = 16u << 20;

    Dynarmic::A64::Jit jit{conf};
    env.jit = &jit;
    jit.SetPC(kCodeBase);
    jit.SetVector(0, {std::bit_cast<u32>(5.0f), 0});
    jit.SetVector(1, {std::bit_cast<u32>(2.0f), 0});
    jit.SetVector(3, {std::bit_cast<u32>(11.0f), 0});
    jit.SetVector(4, {std::bit_cast<u32>(22.0f), 0});
    jit.SetRegister(6, 0xFF00ULL);
    jit.SetRegister(7, 0x0F00ULL); // AND != 0 -> B.NE taken -> X8 = 42
    jit.Run();

    REQUIRE(static_cast<u32>(jit.GetVector(2)[0]) == std::bit_cast<u32>(11.0f));
    REQUIRE(jit.GetRegister(5) == 0x0F00ULL);
    REQUIRE(jit.GetRegister(8) == 42ULL);
}

TEST_CASE("A64 fastmem folded displacement handles hit and fault", "[core][dynarmic]") {
    Common::HostMemory host_mem{0x00040000ULL, 0x00040000ULL};
    host_mem.Map(kRamBase, 0, kRamSize, Common::MemoryPermission::ReadWrite, false);

    SimpleA64Env env;
    env.allow_unmapped_fallback = true;
    env.unmapped_base = 0x00020000ULL;

    // Folded disp != 0 for GPR and XMM loads/stores.
    env.code.push_back(LdrXImm(1, 0, 16));
    env.code.push_back(StrXImm(2, 0, 24));
    env.code.push_back(LdrSImm(1, 0, 32));
    env.code.push_back(StrSImm(2, 0, 40));
    env.code.push_back(kSvc0);

    Dynarmic::A64::UserConfig conf{};
    conf.callbacks = &env;
    conf.fastmem_pointer = reinterpret_cast<u64>(host_mem.VirtualBasePointer());
    conf.fastmem_address_space_bits = 64;
    conf.recompile_on_fastmem_failure = false;
    conf.enable_cycle_counting = false;
    conf.code_cache_size = 16u << 20;

    Dynarmic::A64::Jit jit{conf};
    env.jit = &jit;

    // Mapped hit.
    const u64 v_in = 0x1122334455667788ULL;
    const u32 f_in = std::bit_cast<u32>(3.25f);
    std::memcpy(host_mem.VirtualBasePointer() + kRamBase + 16, &v_in, 8);
    std::memcpy(host_mem.VirtualBasePointer() + kRamBase + 32, &f_in, 4);
    jit.SetPC(kCodeBase);
    jit.SetRegister(0, kRamBase);
    jit.SetRegister(2, 0xAABBCCDDEEFF0011ULL);
    jit.SetVector(2, {std::bit_cast<u32>(7.5f), 0});
    jit.Run();
    REQUIRE(jit.GetRegister(1) == v_in);
    REQUIRE(static_cast<u32>(jit.GetVector(1)[0]) == f_in);
    u64 v_out = 0;
    u32 f_out = 0;
    std::memcpy(&v_out, host_mem.VirtualBasePointer() + kRamBase + 24, 8);
    std::memcpy(&f_out, host_mem.VirtualBasePointer() + kRamBase + 40, 4);
    REQUIRE(v_out == 0xAABBCCDDEEFF0011ULL);
    REQUIRE(f_out == std::bit_cast<u32>(7.5f));

    // Unmapped fault -> exercises disp != 0 fault_cb path.
    const u64 fb_in = 0xCAFEBABE12345678ULL;
    const u32 fbf_in = std::bit_cast<u32>(-2.5f);
    std::memcpy(env.fallback_ram.data() + 16, &fb_in, 8);
    std::memcpy(env.fallback_ram.data() + 32, &fbf_in, 4);
    jit.SetPC(kCodeBase);
    jit.SetRegister(0, env.unmapped_base);
    jit.SetRegister(2, 0xDEADBEEF87654321ULL);
    jit.SetVector(2, {std::bit_cast<u32>(9.75f), 0});
    jit.Run();
    REQUIRE(env.fallback_reads >= 2);
    REQUIRE(env.fallback_writes >= 2);
    REQUIRE(jit.GetRegister(1) == fb_in);
    REQUIRE(static_cast<u32>(jit.GetVector(1)[0]) == fbf_in);
    std::memcpy(&v_out, env.fallback_ram.data() + 24, 8);
    std::memcpy(&f_out, env.fallback_ram.data() + 40, 4);
    REQUIRE(v_out == 0xDEADBEEF87654321ULL);
    REQUIRE(f_out == std::bit_cast<u32>(9.75f));
}

TEST_CASE("A64 SelfLoop with FMA preserves promoted loop registers", "[core][dynarmic]") {
    SimpleA64Env env;
    // Tight self-loop (PC == kCodeBase) with FMADD + 3 hot GPRs (X1, X2, X3).
    // loop:
    //   FMADD S0, S1, S2, S0
    //   ADD X2, X2, #3
    //   ADD X3, X3, X2
    //   SUB X1, X1, #1
    //   CBNZ X1, loop (-4 insns)
    //   SVC #0
    env.code.push_back(FmaddS(0, 1, 2, 0));
    env.code.push_back(AddImm64(2, 2, 3));
    env.code.push_back(AddReg64(3, 3, 2));
    env.code.push_back(SubImm64(1, 1, 1));
    env.code.push_back(Cbnz64(1, -4));
    env.code.push_back(kSvc0);

    Dynarmic::A64::UserConfig conf{};
    conf.callbacks = &env;
    conf.enable_cycle_counting = false;
    conf.code_cache_size = 16u << 20;

    Dynarmic::A64::Jit jit{conf};
    env.jit = &jit;
    jit.SetPC(kCodeBase);
    jit.SetFpcr(1u << 24); // FZ = 1 so FMADD exercises FZ check too
    jit.SetRegister(1, 8);
    jit.SetRegister(2, 10);
    jit.SetRegister(3, 0);
    jit.SetVector(0, {std::bit_cast<u32>(1.0f), 0});
    jit.SetVector(1, {std::bit_cast<u32>(2.0f), 0});
    jit.SetVector(2, {std::bit_cast<u32>(0.5f), 0});
    jit.Run();

    REQUIRE(jit.GetRegister(1) == 0ULL);
    REQUIRE(jit.GetRegister(2) == 10ULL + 8ULL * 3ULL);
    // Sum of (13 + 16 + 19 + 22 + 25 + 28 + 31 + 34) = 188
    REQUIRE(jit.GetRegister(3) == 188ULL);
    REQUIRE(std::bit_cast<float>(static_cast<u32>(jit.GetVector(0)[0])) == 9.0f);
}

TEST_CASE("A64 SharedCode with 64 MiB cache and FAR_CODE does not thrash-clear", "[core][dynarmic]") {
    struct CountingCodeEnv final : public Dynarmic::A64::UserCallbacks {
        std::vector<u32> code;
        Dynarmic::A64::Jit* jit = nullptr;
        u64 code_reads = 0;

        std::optional<u32> MemoryReadCode(Dynarmic::A64::VAddr vaddr) override {
            ++code_reads;
            if (vaddr >= kCodeBase && vaddr < kCodeBase + code.size() * 4) {
                return code[(vaddr - kCodeBase) / 4];
            }
            return kSvc0;
        }
        u64 MemoryRead(Dynarmic::A64::VAddr, size_t) override { return 0; }
        Dynarmic::A64::Vector MemoryRead128(Dynarmic::A64::VAddr) override { return {0, 0}; }
        void MemoryWrite(Dynarmic::A64::VAddr, u64, size_t) override {}
        void MemoryWrite128(Dynarmic::A64::VAddr, Dynarmic::A64::Vector) override {}
        bool MemoryWriteExclusive8(Dynarmic::A64::VAddr, u8, u8) override { return true; }
        bool MemoryWriteExclusive16(Dynarmic::A64::VAddr, u16, u16) override { return true; }
        bool MemoryWriteExclusive32(Dynarmic::A64::VAddr, u32, u32) override { return true; }
        bool MemoryWriteExclusive64(Dynarmic::A64::VAddr, u64, u64) override { return true; }
        bool MemoryWriteExclusive128(Dynarmic::A64::VAddr, Dynarmic::A64::Vector, Dynarmic::A64::Vector) override {
            return true;
        }
        void CallSVC(u32) override {
            if (jit) {
                jit->HaltExecution();
            }
        }
        void ExceptionRaised(Dynarmic::A64::VAddr, Dynarmic::A64::Exception) override {
            if (jit) {
                jit->HaltExecution();
            }
        }
        void AddTicks(u64) override {}
        u64 GetTicksRemaining() override { return 100000; }
        u64 GetCNTPCT() override { return 0; }
    };

    CountingCodeEnv env;
    env.code = {AddImm64(0, 0, 7), kSvc0};
    std::vector<void*> page_table(64, nullptr);

    Dynarmic::A64::UserConfig conf{};
    conf.callbacks = &env;
    conf.page_table = page_table.data();
    conf.page_table_address_space_bits = 39;
    conf.enable_cycle_counting = false;
    conf.code_cache_size = 64u << 20; // 64 MiB -> 24 MiB far region under FAR_CODE=1

    Dynarmic::A64::Jit jit{conf};
    env.jit = &jit;

    jit.SetPC(kCodeBase);
    jit.SetRegister(0, 10);
    jit.Run();
    REQUIRE(jit.GetRegister(0) == 17ULL);

    const u64 reads_after_first = env.code_reads;
    REQUIRE(reads_after_first > 0);

    // Second run must hit the cached block without triggering a shared-code cache clear.
    jit.SetPC(kCodeBase);
    jit.SetRegister(0, 20);
    jit.Run();
    REQUIRE(jit.GetRegister(0) == 27ULL);
    REQUIRE(env.code_reads == reads_after_first);
}

#endif // ARCHITECTURE_x86_64
