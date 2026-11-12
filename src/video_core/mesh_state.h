// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstdint>
#include <cstring>

// The state a Switch 2 task or mesh program is translated with (B4, docs/native-shader-gaps.md S15.37 S15-B4, S15-D16
// in S15.42, step 6 in S15.44): the mesh control register, SET_MESH_SHADER_A and B, SET_MESH_INIT_SHADER and, when the
// geometry slot is on, the 80-byte primitive header at the address that slot holds. ShaderCache::RefreshStages builds
// one copy per call on the GPU thread and hands it by value to the environments; nothing else reads it from the 3D
// engine or from memory. Pure on purpose (integers and bytes only): tools/mesh-state-harness builds it alone.
namespace VideoCommon {

struct MeshState {
    static constexpr std::size_t HeaderWords = 20; ///< 0x50 bytes: a program header (SPH)

    std::uint32_t control{};
    std::uint32_t shader_a{};
    std::uint32_t shader_b{};
    std::uint32_t init{};
    bool has_header{};
    std::array<std::uint32_t, HeaderWords> header{};

    /// The mesh control bit: task and mesh programs are bound.
    [[nodiscard]] bool Enabled() const noexcept {
        return (control & 1) != 0;
    }

    [[nodiscard]] bool operator==(const MeshState&) const = default;

    /// Nonzero hash of every field, so two states that differ in one register, one header word or has_header differ.
    [[nodiscard]] std::uint64_t Hash() const noexcept {
        std::array<std::uint32_t, 5 + HeaderWords> words{control, shader_a, shader_b, init, has_header ? 1U : 0U};
        std::memcpy(words.data() + 5, header.data(), sizeof(header));
        std::uint64_t hash{0xcbf29ce484222325ULL};
        for (const std::uint32_t word : words) {
            for (int byte = 0; byte < 4; ++byte) {
                hash = (hash ^ ((word >> (byte * 8)) & 0xff)) * 0x100000001b3ULL;
            }
        }
        return hash | 1;
    }

    /// The identity of a task or mesh program: its code hash with this state and its stage. The same code is a task
    /// program when the tessellation slot is on and a mesh program when it is off, with the same registers.
    [[nodiscard]] std::uint64_t ProgramHash(std::uint64_t code_hash, bool task) const noexcept {
        const std::uint64_t stage{task ? 0x9e3779b97f4a7c15ULL : 0xc2b2ae3d27d4eb4fULL};
        return code_hash ^ Hash() ^ stage;
    }
};

/// S15-D16: the CPU can rewrite the primitive header without touching a register. Before RefreshStages of a draw with
/// the mesh bit on and a native program, the header read now is compared with the one the last refresh copied: a
/// different one (or one that appeared or went away) means the programs must be refreshed.
[[nodiscard]] inline bool NeedsRefresh(const MeshState& last, bool has_header,
                                       const std::array<std::uint32_t, MeshState::HeaderWords>& header) noexcept {
    return last.has_header != has_header || (has_header && last.header != header);
}

} // namespace VideoCommon
