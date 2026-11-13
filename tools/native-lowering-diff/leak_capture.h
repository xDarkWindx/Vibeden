// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// Forced include of leak_tests.sh (native-shader-gaps.md S16.28), never part of a build of the emulator or of tests.exe:
// with -include leak_capture.h and -DLowerToMaxwell=LowerToMaxwellCaptured on ONE test translation unit, every
// program that unit's cases lower through LowerToMaxwell is written to $LEAK_CAPTURE_DIR as
// testsuite0000000_native_<address>_<digest>.bin (the dump's naming, so corpus.h reads it), once per distinct content
// and address, and then lowered as before; the cases run unchanged. The real LowerToMaxwell is declared here first,
// with the macro suspended, so the forwarder below calls it.
#pragma once
#pragma push_macro("LowerToMaxwell")
#undef LowerToMaxwell
#include <cstdio>
#include <cstdlib>
#include <string>
#include "shader_recompiler/frontend/ampere/lower_to_maxwell.h"

namespace Shader::Ampere {
inline LoweredProgram LowerToMaxwellCaptured(std::span<const Instruction> code, std::span<const u32> verified_traps = {},
                                             bool allow_register_spills = false, bool geometry = false,
                                             u64 native_code_address = 0, bool barrier_noop_fallback = false,
                                             FormBitsMode form_bits = FormBitsMode::Refuse) {
    if (const char* dir = std::getenv("LEAK_CAPTURE_DIR"); dir && !code.empty()) {
        u64 digest = 1469598103934665603ULL ^ native_code_address;
        for (const Instruction& instruction : code)
            for (const u32 word : instruction.words) digest = (digest ^ word) * 1099511628211ULL;
        char name[160];
        std::snprintf(name, sizeof(name), "%s/testsuite0000000_native_%llx_%016llx.bin", dir,
                      static_cast<unsigned long long>(native_code_address), static_cast<unsigned long long>(digest));
        if (std::FILE* existing = std::fopen(name, "rb")) {
            std::fclose(existing);
        } else if (std::FILE* file = std::fopen(name, "wb")) {
            std::fwrite(code.data(), sizeof(Instruction), code.size(), file);
            std::fclose(file);
        }
    }
    return LowerToMaxwell(code, verified_traps, allow_register_spills, geometry, native_code_address,
                          barrier_noop_fallback, form_bits);
}
} // namespace Shader::Ampere
#pragma pop_macro("LowerToMaxwell")
