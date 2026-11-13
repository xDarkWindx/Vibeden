// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// The hidden case of dumped native shaders (S15-B7, Smell-D12 in docs/history/code-smells-2026-11-12.md 6): a captured
// graphics pair and the dumped compute, task, mesh, fragment, vertex and geometry programs of a fixture directory
// (EDEN_NATIVE_SHADER_FIXTURES), through the CFG, TranslateProgram and, with EDEN_NATIVE_SPIRV_CHECK, EmitSPIRV. Moved
// out of native_shader.cpp so that tools/native-shader-harness/ir_suite.sh builds it alone
// (NATIVE_IR_TEST=native_shader_captured.cpp).

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "common/common_types.h"
#include "shader_recompiler/backend/spirv/emit_spirv.h"
#include "shader_recompiler/frontend/ampere/lower_to_maxwell.h"
#include "shader_recompiler/frontend/ampere/program_address_map.h"
#include "shader_recompiler/frontend/ampere/program_capture.h"
#include "shader_recompiler/frontend/ir/program.h"
#include "shader_recompiler/frontend/maxwell/control_flow.h"
#include "shader_recompiler/frontend/maxwell/translate_program.h"
#include "shader_recompiler/host_translate_info.h"
#include "shader_recompiler/profile.h"
#include "shader_recompiler/program_header.h"
#include "native_shader_environment.h"
#include "video_core/shader_dump_env.h"

namespace {
namespace IR = Shader::IR;
using Native = Shader::Ampere::Instruction;
using NativeShaderTests::EmptyEnvironment;

// S16.18 (docs/native-shader-gaps.md): with EDEN_NATIVE_INFO_REPORT=<file>, one line per translated program with the
// translation-time counts of the silent paths that Shader::Info carries, so that a question such as "is this path live
// in the game?" is answered over the dump archive and not by waiting for a run. The undefined values are also counted
// by their uses: an operand of a phi (no write on some path) or of any other instruction (no write on any path to it).
void ReportInfo(const std::filesystem::path& path, IR::Program& program) {
    const char* const report = std::getenv("EDEN_NATIVE_INFO_REPORT");
    if (report == nullptr) {
        return;
    }
    u32 instructions{};
    u32 phi_uses{};
    u32 direct_uses{};
    for (IR::Block* const block : program.post_order_blocks) {
        for (IR::Inst& inst : block->Instructions()) {
            ++instructions;
            const bool phi{inst.GetOpcode() == IR::Opcode::Phi};
            for (size_t index = 0; index < inst.NumArgs(); ++index) {
                const IR::Value arg{inst.Arg(index)};
                if (arg.IsImmediate()) {
                    continue;
                }
                const IR::Opcode opcode{arg.InstRecursive()->GetOpcode()};
                if (opcode == IR::Opcode::UndefU1 || opcode == IR::Opcode::UndefU32) {
                    ++(phi ? phi_uses : direct_uses);
                }
            }
        }
    }
    std::ofstream output(report, std::ios::app);
    output << path.filename().string() << " instructions=" << instructions
           << " untracked_global=" << program.info.untracked_global_accesses
           << " no_low_address=" << program.info.untracked_global_no_low_address
           << " undefined_u32=" << program.info.undefined_u32_values
           << " undefined_u1=" << program.info.undefined_u1_values << " undefined_phi_uses=" << phi_uses
           << " undefined_direct_uses=" << direct_uses << '\n';
}

// The code of a dumped program as DumpImpl wrote it: loaded from `start` (the environment's initial offset, or 0x50
// for a compute dump without one), the zero words that pad the file dropped unless they belong to the native address
// map that ends the program, and the count of nonzero words at scheduling positions (absolute addresses that are
// multiples of 0x20, location.h): the lowering leaves those zero, so a nonzero one means the phase is wrong.
struct DumpedCode {
    std::vector<u64> code;
    u32 misplaced{};
};

DumpedCode LoadDumpedCode(const std::filesystem::path& path, u32 start) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    DumpedCode dumped;
    auto& code = dumped.code;
    code.resize(start / 8 + static_cast<size_t>(file.tellg()) / 8);
    file.seekg(0);
    file.read(reinterpret_cast<char*>(code.data() + start / 8), static_cast<std::streamsize>((code.size() - start / 8) * 8));
    while (code.size() > start / 8 && code.back() == 0 && !Shader::Ampere::HasNativeAddressMap(code)) code.pop_back();
    size_t program_end = code.size();
    if (Shader::Ampere::HasNativeAddressMap(code)) program_end = code.size() - static_cast<size_t>(code[code.size() - 2]) - 2;
    for (size_t index = start / 8; index < program_end; ++index) {
        if ((index * 8) % 0x20 == 0 && code[index] != 0) ++dumped.misplaced;
    }
    return dumped;
}

/// The environment file beside a dump (<stem>.env, S15-D33), parsed; a missing file reads as empty text and is refused.
VideoCommon::ShaderDumpEnv::Parsed ReadDumpEnv(const std::filesystem::path& env_path) {
    std::ifstream env_file(env_path, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>{env_file}, std::istreambuf_iterator<char>{}};
    return VideoCommon::ShaderDumpEnv::Parse(text);
}

// A dumped graphics, task or mesh program with an environment of the current format (stage and program header,
// f23deb3 and later): every value comes from the .env, and a constant buffer word the emulator did not read fails the
// program (the cloud diverged from it). What the .env does not carry: the texture type of a handle (texture_type,
// the same for every handle), the storage pointer classification (the Environment default, "is a pointer") and the
// viewport transform state (EmptyEnvironment: enabled, so the position pass does nothing).
class DumpedGraphicsEnvironment final : public EmptyEnvironment {
public:
    DumpedGraphicsEnvironment(const std::vector<u64>& code_, const VideoCommon::ShaderDumpEnv::Env& dump_)
        : code{code_}, dump{dump_} {
        stage = static_cast<Shader::Stage>(*dump.stage);
        start_address = dump.start_address;
        std::memcpy(&sph, dump.header->data(), sizeof(sph));
        if (dump.mesh_registers) mesh_registers = *dump.mesh_registers;
        if (dump.mesh_primitive_header) {
            std::memcpy(&mesh_primitive_header, dump.mesh_primitive_header->data(), sizeof(mesh_primitive_header));
        }
        is_proprietary_driver = true;
    }
    u64 ReadInstruction(u32 address) override { return code.at(address / 8); }
    u32 TranslateProgramAddress(u32 address) const override {
        const auto translated = Shader::Ampere::NativeProgramAddress(code, address);
        if (!translated) throw std::logic_error("invalid private native branch target " + std::to_string(address));
        return *translated;
    }
    u32 LocalMemorySize() const override { return dump.local_memory_size; }
    u32 SharedMemorySize() const override { return dump.shared_memory_size; }
    std::array<u32, 3> WorkgroupSize() const override { return dump.workgroup_size; }
    u32 TextureBoundBuffer() const override { return dump.texture_bound; }
    Shader::TextureType ReadTextureType(u32) override { return texture_type; }
    u32 ReadCbufValue(u32 bank, u32 offset) override {
        const auto found = std::ranges::find_if(dump.cbuf_reads, [&](const auto& read) {
            return read.bank == bank && read.offset == offset;
        });
        if (found == dump.cbuf_reads.end()) {
            throw std::logic_error("constant read the emulator did not make: bank " + std::to_string(bank) +
                                   " offset " + std::to_string(offset));
        }
        return found->value;
    }
    const std::vector<u64>& code;
    const VideoCommon::ShaderDumpEnv::Env& dump;
    Shader::TextureType texture_type{}; ///< task and mesh: EmptyEnvironment's value, as before S16.19
};

// S16.19: the host of the user's machine (an NVIDIA card, Vulkan), for the fragment, vertex and geometry dumps. The
// fields that vk_pipeline_cache.cpp derives from the driver id or a policy are set as it sets them for NVIDIA; the
// device limits and features are the ones NVIDIA drivers of that generation report (not read from a log of the
// user's machine). Without the descriptor limits, ApplyDescriptorLimitPolicy would not even raise them to 1024: a
// zero limit caps a dynamic texture array at one element and refuses every buffer-backed texture table.
Shader::HostTranslateInfo UserHost() {
    Shader::HostTranslateInfo host{
        .min_ssbo_alignment = 16,
        .max_per_stage_descriptor_sampled_images = 1048576,
        .max_per_stage_resources = 4294967295U,
        .max_descriptor_set_samplers = 1048576,
        .max_descriptor_set_uniform_buffers = 1048576,
        .max_descriptor_set_uniform_buffers_dynamic = 15,
        .max_descriptor_set_storage_buffers = 1048576,
        .max_descriptor_set_storage_buffers_dynamic = 16,
        .max_descriptor_set_sampled_images = 1048576,
        .max_descriptor_set_storage_images = 1048576,
        .max_descriptor_set_input_attachements = 1048576,
        .support_float64 = true,
        .support_float16 = true,
        .support_int64 = true,
        .needs_demote_reorder = false, // AMD and Samsung only
        .support_snorm_render_buffer = true,
        .support_viewport_index_layer = true,
        .support_viewport_mask = true,
        .support_geometry_shader_passthrough = true,
        .support_conditional_barrier = true, // false only on Intel
        .single_lane_geometry_subgroups = false,
        .support_buffer_texture_handles = true, // shaderSampledImageArrayNonUniformIndexing
        .support_null_descriptor = true,
        .accept_float_handle_arm = true, // policy texture_handle_float_arm, mode 0 (accept) by default
    };
    host.ApplyDescriptorLimitPolicy();
    return host;
}

// S16.19: the profile of the same machine for the emission of those dumps; the driver-derived fields as
// vk_pipeline_cache.cpp sets them for NVIDIA (has_broken_fp16_float_controls among them), the rest as above.
Shader::Profile UserProfile() {
    Shader::Profile profile;
    profile.supported_spirv = 0x00010600;
    profile.unified_descriptor_binding = true;
    profile.support_descriptor_aliasing = true;
    profile.support_int8 = true;
    profile.support_uniform_and_storage_buffer_8bit = true;
    profile.support_storage_buffer_8bit = true;
    profile.support_int16 = true;
    profile.support_uniform_and_storage_buffer_16bit = true;
    profile.support_storage_buffer_16bit = true;
    profile.support_int64 = true;
    profile.support_float_controls = true;
    profile.support_separate_denorm_behavior = true;
    profile.support_separate_rounding_mode = true;
    profile.support_fp16_denorm_preserve = true;
    profile.support_fp32_denorm_preserve = true;
    profile.support_fp32_denorm_flush = true;
    profile.support_fp16_signed_zero_nan_preserve = true;
    profile.support_fp32_signed_zero_nan_preserve = true;
    profile.support_fp64_signed_zero_nan_preserve = true;
    profile.support_explicit_workgroup_layout = true;
    profile.support_workgroup_layout_8bit_access = true;
    profile.support_workgroup_layout_16bit_access = true;
    profile.support_quad_shuffles = true;
    profile.support_vote = true;
    profile.support_shuffle_relative = true;
    profile.supported_subgroup_stages |= (1U << static_cast<u32>(Shader::Stage::Task)) |
                                         (1U << static_cast<u32>(Shader::Stage::Mesh));
    profile.support_viewport_index_layer_non_geometry = true;
    profile.support_viewport_mask = true;
    profile.support_typeless_image_loads = true;
    profile.support_demote_to_helper_invocation = true;
    profile.support_int64_atomics = true;
    profile.support_shared_int64_atomics = true;
    profile.support_derivative_control = true;
    profile.support_geometry_shader_passthrough = true;
    profile.support_native_ndc = true;
    profile.support_scaled_attributes = true;
    profile.support_multi_viewport = true;
    profile.support_geometry_streams = true;
    profile.support_sampled_image_array_nonuniform_indexing = true;
    profile.support_storage_image_array_nonuniform_indexing = true;
    profile.support_uniform_texel_buffer_array_nonuniform_indexing = true;
    profile.support_storage_texel_buffer_array_nonuniform_indexing = true;
    profile.has_broken_fp16_float_controls = true; // driver_id == NVIDIA_PROPRIETARY
    profile.max_subgroup_size = 32;
    profile.min_ssbo_alignment = 16;
    profile.max_user_clip_distances = 8;
    return profile;
}

// The module of an emitted program, kept with EDEN_NATIVE_SPIRV_OUT=<directory> as <stem>.spv.
void KeepModule(const std::filesystem::path& path, const std::vector<u32>& binary) {
    if (const char* out = std::getenv("EDEN_NATIVE_SPIRV_OUT")) {
        std::filesystem::create_directories(out);
        std::ofstream module(std::filesystem::path{out} / (path.stem().string() + ".spv"), std::ios::binary);
        module.write(reinterpret_cast<const char*>(binary.data()), static_cast<std::streamsize>(binary.size() * 4));
    }
}
} // Anonymous namespace

TEST_CASE("Captured native shader pair compiles through existing control flow and shader IR", "[.native-shader-captured]") {
    const char* directory = std::getenv("EDEN_NATIVE_SHADER_FIXTURES");
    REQUIRE(directory != nullptr);
    class FixtureEnvironment final : public EmptyEnvironment {
    public:
        FixtureEnvironment(const std::vector<u64>& code_, std::span<const u8> header, Shader::Stage stage_)
            : code{code_} {
            std::memcpy(&sph, header.data(), sizeof(sph));
            stage = stage_;
            start_address = 0;
            is_proprietary_driver = true;
        }
        u64 ReadInstruction(u32 address) override { return code.at(address / 8); }
        u32 TranslateProgramAddress(u32 address) const override {
            const auto translated = Shader::Ampere::NativeProgramAddress(code, address);
            if (!translated) throw std::logic_error("invalid private native branch target " + std::to_string(address));
            return *translated;
        }
        u32 LocalMemorySize() const override {
            if (dump_env) return dump_env->local_memory_size;
            return static_cast<u32>(sph.LocalMemorySize()) + sph.common3.shader_local_memory_crs_size;
        }
        u32 TextureBoundBuffer() const override { return dump_env ? dump_env->texture_bound : texture_bank; }
        u32 ReadCbufValue(u32 bank, u32 offset) override {
            if (dump_env) {
                // S15-D33: the reads the emulator made; one it did not make means the cloud diverged from it.
                const auto& reads = dump_env->cbuf_reads;
                const auto found = std::ranges::find_if(reads, [&](const auto& read) {
                    return read.bank == bank && read.offset == offset;
                });
                if (found == reads.end()) {
                    throw std::logic_error("constant read the emulator did not make: bank " + std::to_string(bank) +
                                           " offset " + std::to_string(offset));
                }
                return found->value;
            }
            if (bank == 0 && !cbuf0.empty()) {
                REQUIRE(offset % 4 == 0);
                return cbuf0.at(offset / 4);
            }
            if (bank == 1 && !cbuf1.empty()) {
                REQUIRE(offset % 4 == 0);
                REQUIRE(offset / 4 < cbuf1.size());
                return cbuf1.at(offset / 4);
            }
            INFO("constant bank=" << bank << " offset=" << offset);
            if (const auto found = extra_cbufs.find(bank); found != extra_cbufs.end()) {
                REQUIRE(offset % 4 == 0);
                return found->second.at(offset / 4);
            }
            if (dumped_compute) return 0; // the dump has no constant buffers: zero, as in a fresh bank
            REQUIRE(bank == texture_bank);
            return 0; // Synthetic texture handle; only compilation is tested here.
        }
        Shader::TextureType ReadTextureType(u32) override { return Shader::TextureType::Color2D; }
        u32 SharedMemorySize() const override {
            if (dump_env) return dump_env->shared_memory_size;
            return dumped_compute ? 0xC000 : 0;
        }
        std::array<u32, 3> WorkgroupSize() const override {
            if (dump_env) return dump_env->workgroup_size;
            return dumped_compute ? std::array<u32, 3>{32, 1, 1} : std::array<u32, 3>{};
        }
        bool dumped_compute{};
        const VideoCommon::ShaderDumpEnv::Env* dump_env{}; ///< S15-D33: the .env beside the .ash, when there is one
        const std::vector<u64>& code;
        std::unordered_map<u32, std::vector<u32>> extra_cbufs;
        u32 texture_bank{2};
        std::vector<u32> cbuf0;
        std::vector<u32> cbuf1;
    };
    const bool has_pair = std::filesystem::exists(std::filesystem::path{directory} / "native-graphics-shader-1.bin");
    for (const int stage : {1, 5}) {
        if (!has_pair) break; // a directory with only dumped compute programs (below)
        const auto path = std::filesystem::path{directory} / ("native-graphics-shader-" + std::to_string(stage) + ".bin");
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        REQUIRE(file.good());
        const auto size = static_cast<size_t>(file.tellg());
        REQUIRE(size >= 0x90);
        std::vector<u8> bytes(size);
        file.seekg(0);
        file.read(reinterpret_cast<char*>(bytes.data()), bytes.size());
        std::vector<Native> input((size - 0x80) / 16);
        std::memcpy(input.data(), bytes.data() + 0x80, input.size() * 16);
        const auto lowered = Shader::Ampere::LowerToMaxwell(input);
        INFO("stage=" << stage << " offset=" << lowered.error_offset << " error=" << lowered.error);
        REQUIRE(lowered);
        Shader::Ampere::ProgramCaptureState capture;
        u32 captured_size{};
        for (u32 i = 0; i < input.size(); ++i) {
            const auto status = capture.Observe(input[i], i);
            REQUIRE(status != Shader::Ampere::ProgramCaptureState::Result::InvalidTarget);
            if (status == Shader::Ampere::ProgramCaptureState::Result::Complete) {
                captured_size = (i + 1) * sizeof(Native);
                break;
            }
        }
        REQUIRE(captured_size == lowered.source_size);
        std::vector<u64> code(0x50 / 8);
        for (const u64 word : lowered.instructions) {
            if ((code.size() * 8) % 32 == 0) code.push_back(0);
            code.push_back(word);
        }
        code.push_back(0);
        Shader::Ampere::AppendNativeAddressMap(code, lowered.source_instruction_offsets);
        FixtureEnvironment env{code, std::span{bytes}.first(0x50), stage == 1 ? Shader::Stage::VertexB : Shader::Stage::Fragment};
        if (lowered.required_texture_buffer != ~0U) env.texture_bank = lowered.required_texture_buffer;
        auto constants_path = std::filesystem::path{directory} / ("cbuf1-" + std::to_string(stage) + ".bin");
        if (!std::filesystem::exists(constants_path)) constants_path = std::filesystem::path{directory} / "cbuf1.bin";
        std::ifstream constants(constants_path, std::ios::binary | std::ios::ate);
        if (constants) {
            env.cbuf1.resize(static_cast<size_t>(constants.tellg()) / 4);
            constants.seekg(0);
            constants.read(reinterpret_cast<char*>(env.cbuf1.data()), env.cbuf1.size() * 4);
        }
        auto roots_path = std::filesystem::path{directory} / ("cbuf0-" + std::to_string(stage) + ".bin");
        if (!std::filesystem::exists(roots_path)) roots_path = std::filesystem::path{directory} / "cbuf0.bin";
        std::ifstream roots(roots_path, std::ios::binary | std::ios::ate);
        if (roots) {
            env.cbuf0.resize(static_cast<size_t>(roots.tellg()) / 4);
            roots.seekg(0);
            roots.read(reinterpret_cast<char*>(env.cbuf0.data()), env.cbuf0.size() * 4);
        }
        for (u32 bank = 2; bank < Shader::Info::MAX_CBUFS; ++bank) {
            auto bank_path = std::filesystem::path{directory} / ("cbuf" + std::to_string(bank) + "-" + std::to_string(stage) + ".bin");
            if (!std::filesystem::exists(bank_path)) bank_path = std::filesystem::path{directory} / ("cbuf" + std::to_string(bank) + ".bin");
            std::ifstream bank_constants(bank_path, std::ios::binary | std::ios::ate);
            if (!bank_constants) continue;
            auto& words = env.extra_cbufs[bank];
            words.resize(static_cast<size_t>(bank_constants.tellg()) / 4);
            bank_constants.seekg(0);
            bank_constants.read(reinterpret_cast<char*>(words.data()), words.size() * 4);
        }
        Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
        Shader::ObjectPool<IR::Inst> inst_pool;
        Shader::ObjectPool<IR::Block> block_pool;
        Shader::Maxwell::Flow::CFG cfg{env, flow_pool, 0x50};
        Shader::HostTranslateInfo host;
        host.support_buffer_texture_handles = !env.cbuf0.empty();
        host.support_int64 = true;
        host.support_float64 = true;
        host.support_float16 = true;
        auto program = Shader::Maxwell::TranslateProgram(inst_pool, block_pool, env, cfg, host);
        if (const char* report = std::getenv("EDEN_NATIVE_DESCRIPTOR_REPORT")) {
            std::ofstream output(report, std::ios::app);
            for (const auto& descriptor : program.info.texture_descriptors) {
                if (!descriptor.buffer_source.enabled) continue;
                output << "stage=" << stage << " type=" << static_cast<u32>(descriptor.type)
                       << " query=" << descriptor.buffer_source.width_query
                       << " field=" << descriptor.buffer_source.offset
                       << " count=" << descriptor.count << '\n';
                for (const auto& guard : descriptor.buffer_source.exclusions) if (guard.mask)
                    output << " exclusion offset=" << guard.offset << " mask=" << guard.mask
                           << " value=" << guard.value << " not_equal=" << guard.not_equal << '\n';
            }
        }
        REQUIRE(program.stage == env.ShaderStage());
        REQUIRE_FALSE(program.blocks.empty());
        REQUIRE_FALSE(program.post_order_blocks.empty());
        if (std::getenv("EDEN_NATIVE_SPIRV_CHECK")) {
            Shader::Profile profile;
            profile.supported_spirv = 0x00010300;
            profile.support_int64 = true;
            const auto binary = Shader::Backend::SPIRV::EmitSPIRV(profile, program);
            REQUIRE(binary.size() > 5);
            REQUIRE(binary[0] == 0x07230203);
        }
    }

    // Dumped compute programs (S15.47 item 2, S15-B7): every <title>_<hash>_cs.ash in the directory (or the ones whose
    // name contains EDEN_NATIVE_SHADER_CS), already lowered to Maxwell words, through the CFG, TranslateProgram and, with
    // EDEN_NATIVE_SPIRV_CHECK and the backend linked (ir_suite.sh NATIVE_IR_BACKEND_OBJ), EmitSPIRV. DumpImpl writes the
    // code from the environment's initial offset, which a native compute program puts at sizeof(SPH) = 0x50
    // (ComputeEnvironment): the file is loaded at 0x50 and the CFG starts there, and its trailing address map serves
    // the branch targets as in the emulator. Scheduling words sit at absolute
    // addresses that are multiples of 0x20 (location.h) and the lowering leaves them zero, so a nonzero word there means
    // the phase is wrong and the program is reported as such, not translated. A dump with its environment beside it
    // (<stem>.env, S15-D33) is loaded at the environment's initial offset, starts at its start address and reads only
    // the constant buffer words the emulator read (another read fails the program). A dump without one has no constant
    // buffers, workgroup size nor shared memory size: banks read zero, the workgroup is 32x1x1 and shared memory 48 KiB,
    // so a result that depends on them (an indirect branch tracked through a constant buffer) is no evidence. Every
    // program is tried; the failures are listed together, and the count says how many had an environment.
    std::vector<std::string> failures;
    size_t compute_programs{};
    size_t with_env{};
    const char* only = std::getenv("EDEN_NATIVE_SHADER_CS");
    std::vector<std::filesystem::path> dumped;
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        const auto name = entry.path().filename().string();
        if (name.ends_with("_cs.ash") && (!only || name.find(only) != std::string::npos)) dumped.push_back(entry.path());
    }
    std::ranges::sort(dumped);
    for (const auto& path : dumped) {
        std::optional<VideoCommon::ShaderDumpEnv::Env> dump_env;
        if (auto env_path = std::filesystem::path{path}.replace_extension(".env"); std::filesystem::exists(env_path)) {
            std::ifstream env_file(env_path, std::ios::binary);
            const std::string text{std::istreambuf_iterator<char>{env_file}, std::istreambuf_iterator<char>{}};
            auto parsed = VideoCommon::ShaderDumpEnv::Parse(text);
            if (!parsed.env) {
                failures.push_back(path.filename().string() + " env: " + parsed.error);
                continue;
            }
            dump_env = std::move(parsed.env);
            if (dump_env->initial_offset % 8 != 0) {
                failures.push_back(path.filename().string() + " env: initial offset not a whole instruction");
                continue;
            }
        }
        const u32 dump_start = dump_env ? dump_env->initial_offset : 0x50;
        const u32 cfg_start = dump_env ? dump_env->start_address : dump_start;
        // DumpImpl pads the file with zero words; a native program ends with its address map (entries, count, magic),
        // which the lowering appended after the code and which maps branch targets as in the emulator.
        const DumpedCode dumped_code = LoadDumpedCode(path, dump_start);
        if (dumped_code.misplaced != 0) {
            failures.push_back(path.filename().string() + " phase: " + std::to_string(dumped_code.misplaced) +
                               " nonzero words at scheduling positions");
            continue;
        }
        const std::array<u8, 0x50> no_header{};
        FixtureEnvironment env{dumped_code.code, no_header, Shader::Stage::Compute};
        env.dumped_compute = true;
        env.dump_env = dump_env ? &*dump_env : nullptr;
        ++compute_programs;
        with_env += dump_env ? 1 : 0;
        const char* step = "cfg";
        try {
            Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
            Shader::ObjectPool<IR::Inst> inst_pool;
            Shader::ObjectPool<IR::Block> block_pool;
            Shader::Maxwell::Flow::CFG cfg{env, flow_pool, cfg_start};
            step = "translate";
            Shader::HostTranslateInfo host;
            host.support_int64 = true;
            host.support_float64 = true;
            host.support_float16 = true;
            auto program = Shader::Maxwell::TranslateProgram(inst_pool, block_pool, env, cfg, host);
            ReportInfo(path, program);
            if (std::getenv("EDEN_NATIVE_SPIRV_CHECK")) {
                step = "emit";
                Shader::Profile profile;
                profile.supported_spirv = 0x00010600;
                profile.support_int64 = true;
                // The user's NVIDIA card: 32-lane subgroups with vote and shuffles (what the HMMA paths ask for).
                profile.max_subgroup_size = 32;
                profile.support_vote = true;
                const auto binary = Shader::Backend::SPIRV::EmitSPIRV(profile, program);
                if (binary.size() <= 5 || binary[0] != 0x07230203) throw std::logic_error("empty module");
                KeepModule(path, binary);
            }
        } catch (const std::exception& error) {
            failures.push_back(path.filename().string() + " " + step + ": " + error.what());
        }
    }
    std::string list;
    for (const auto& failure : failures) list += failure + "\n";
    INFO("dumped compute programs " << compute_programs << " (with environment " << with_env << "), failed "
                                     << failures.size() << "\n" << list);
    REQUIRE((has_pair || compute_programs != 0));
    CHECK(failures.empty());
}

TEST_CASE("The environment of a dumped shader is read back as written, and a damaged one is refused",
          "[shader-dump-env]") {
    using namespace VideoCommon::ShaderDumpEnv;
    Env env{
        .start_address = 0x50,
        .initial_offset = 0x50,
        .local_memory_size = 0x200,
        .shared_memory_size = 0xC000,
        .workgroup_size = {64, 2, 1},
        .texture_bound = 2,
        .cbuf_reads = {{1, 0x10, 0xdeadbeef}, {0, 0x8, 0}, {1, 0x4, 7}},
    };
    const std::string text{Format(env)};
    INFO(text);
    const auto parsed = Parse(text);
    REQUIRE(parsed.error.empty());
    REQUIRE(parsed.env.has_value());
    // Written sorted by bank and offset, so the files of two runs compare.
    std::ranges::sort(env.cbuf_reads, [](const CbufRead& a, const CbufRead& b) {
        return a.bank != b.bank ? a.bank < b.bank : a.offset < b.offset;
    });
    REQUIRE(*parsed.env == env);
    REQUIRE(FromKey((std::uint64_t{3} << 32) | 0x40, 9) == CbufRead{3, 0x40, 9});
    // Nothing partial: a truncated file, a field missing, a field twice, an unknown line and another format.
    REQUIRE_FALSE(Parse(text.substr(0, text.find("end"))).env);
    std::string missing{text};
    missing.erase(missing.find("texture_bound"), missing.find('\n', missing.find("texture_bound")) + 1 -
                                                     missing.find("texture_bound"));
    REQUIRE_FALSE(Parse(missing).env);
    REQUIRE_FALSE(Parse(std::string{text}.insert(text.find("end"), "texture_bound 2\n")).env);
    REQUIRE_FALSE(Parse(std::string{text}.insert(text.find("end"), "cbuf 1 0x10\n")).env);
    REQUIRE_FALSE(Parse(std::string{text}.insert(text.find("end"), "unknown 1\n")).env);
    REQUIRE_FALSE(Parse("vibeden-shader-env 2\nend\n").env);
    REQUIRE_FALSE(Parse("").env);
    // S15-B8: a constant buffer word given twice (even with the same value) and anything after the terminator are
    // refused; blank lines after it are not content.
    const auto repeated = Parse(std::string{text}.insert(text.find("end"), "cbuf 1 0x10 0x63\n"));
    REQUIRE_FALSE(repeated.env);
    REQUIRE(repeated.error.find("read twice") != std::string::npos);
    REQUIRE_FALSE(Parse(std::string{text}.insert(text.find("end"), "cbuf 1 0x10 0xdeadbeef\n")).env);
    const auto trailing = Parse(text + "unknown 1\n");
    REQUIRE_FALSE(trailing.env);
    REQUIRE(trailing.error.find("after end") != std::string::npos);
    REQUIRE(Parse(text + "\n  \n").env.has_value());

    // S15.60: the optional graphics fields round-trip; a file without them (as the dumps of c5ab548) still reads.
    REQUIRE_FALSE(parsed.env->stage.has_value());
    Env mesh{env};
    mesh.stage = 8;
    mesh.header = std::array<std::uint32_t, 20>{};
    (*mesh.header)[0] = 0x00064861;
    (*mesh.header)[19] = 0xffffffff;
    mesh.mesh_registers = std::array<std::uint32_t, 3>{0x20, 0x40, 0x3};
    mesh.mesh_primitive_header = std::array<std::uint32_t, 20>{};
    (*mesh.mesh_primitive_header)[7] = 0x1234;
    const std::string mesh_text{Format(mesh)};
    INFO(mesh_text);
    const auto mesh_parsed = Parse(mesh_text);
    REQUIRE(mesh_parsed.error.empty());
    REQUIRE(mesh_parsed.env.has_value());
    REQUIRE(*mesh_parsed.env == mesh);
    // Each at most once, with exactly its number of words.
    const auto insert = [&](std::string_view line) {
        return Parse(std::string{mesh_text}.insert(mesh_text.find("end"), std::string{line} + "\n")).env.has_value();
    };
    REQUIRE_FALSE(insert("stage 8"));
    REQUIRE_FALSE(insert("mesh_registers 1 2 3"));
    std::string short_registers{text};
    short_registers.insert(short_registers.find("end"), "mesh_registers 1 2\n");
    REQUIRE_FALSE(Parse(short_registers).env);
    std::string long_stage{text};
    long_stage.insert(long_stage.find("end"), "stage 8 9\n");
    REQUIRE_FALSE(Parse(long_stage).env);
}

TEST_CASE("Dumped task and mesh programs translate and emit with their environment", "[.native-shader-captured]") {
    // S15-D24 (S15.66/S15.68): every <title>_<hash>_{ts,ms}.ash with a .env that carries the stage, the program header
    // and the mesh state (f23deb3 and later). The .ash starts at the environment's initial offset, past the header, as
    // DumpImpl writes it; the CFG starts at start address + sizeof(ProgramHeader), as CreateGraphicsPipeline does.
    // EDEN_NATIVE_SHADER_MS filters by name; EDEN_NATIVE_IR_DUMP names a directory for <stem>.ir (IR::DumpProgram);
    // EDEN_NATIVE_SPIRV_CHECK emits, and EDEN_NATIVE_SPIRV_OUT keeps the modules.
    const char* directory = std::getenv("EDEN_NATIVE_SHADER_FIXTURES");
    REQUIRE(directory != nullptr);
    const char* only = std::getenv("EDEN_NATIVE_SHADER_MS");
    std::vector<std::filesystem::path> dumped;
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        const auto name = entry.path().filename().string();
        if ((name.ends_with("_ms.ash") || name.ends_with("_ts.ash")) && (!only || name.find(only) != std::string::npos)) {
            dumped.push_back(entry.path());
        }
    }
    std::ranges::sort(dumped);
    std::vector<std::string> failures;
    size_t programs{};
    for (const auto& path : dumped) {
        auto parsed = ReadDumpEnv(std::filesystem::path{path}.replace_extension(".env"));
        if (!parsed.env || !parsed.env->stage || !parsed.env->header) {
            failures.push_back(path.filename().string() + " env: " +
                               (parsed.env ? std::string{"no stage or header (dumped before f23deb3)"} : parsed.error));
            continue;
        }
        const auto& dump_env = *parsed.env;
        const DumpedCode dumped_code = LoadDumpedCode(path, dump_env.initial_offset);
        if (dumped_code.misplaced != 0) {
            failures.push_back(path.filename().string() + " phase: " + std::to_string(dumped_code.misplaced) +
                               " nonzero scheduling words");
            continue;
        }
        DumpedGraphicsEnvironment env{dumped_code.code, dump_env};
        ++programs;
        const char* step = "cfg";
        try {
            Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
            Shader::ObjectPool<IR::Inst> inst_pool;
            Shader::ObjectPool<IR::Block> block_pool;
            Shader::Maxwell::Flow::CFG cfg{env, flow_pool, dump_env.start_address + static_cast<u32>(sizeof(Shader::ProgramHeader))};
            step = "translate";
            Shader::HostTranslateInfo host;
            host.support_int64 = true;
            host.support_float64 = true;
            host.support_float16 = true;
            auto program = Shader::Maxwell::TranslateProgram(inst_pool, block_pool, env, cfg, host);
            ReportInfo(path, program);
            if (const char* out = std::getenv("EDEN_NATIVE_IR_DUMP")) {
                std::filesystem::create_directories(out);
                std::ofstream ir(std::filesystem::path{out} / (path.stem().string() + ".ir"));
                ir << IR::DumpProgram(program);
            }
            if (std::getenv("EDEN_NATIVE_SPIRV_CHECK")) {
                step = "emit";
                Shader::Profile profile;
                profile.supported_spirv = 0x00010600;
                profile.support_int64 = true;
                profile.max_subgroup_size = 32;
                profile.support_vote = true;
                profile.support_descriptor_aliasing = true;
                // S15.74: as the Vulkan profile on a device with subgroups in both stages; without them a lane
                // operation of a task or mesh program is refused.
                profile.supported_subgroup_stages |= (1U << static_cast<u32>(Shader::Stage::Task)) |
                                                     (1U << static_cast<u32>(Shader::Stage::Mesh));
                Shader::RuntimeInfo runtime;
                Shader::Backend::Bindings bindings;
                const auto binary = Shader::Backend::SPIRV::EmitSPIRV(profile, runtime, program, bindings);
                if (binary.size() <= 5 || binary[0] != 0x07230203) throw std::logic_error("empty module");
                KeepModule(path, binary);
            }
        } catch (const std::exception& error) {
            failures.push_back(path.filename().string() + " " + step + ": " + error.what());
        }
    }
    std::string list;
    for (const auto& failure : failures) list += failure + "\n";
    INFO("task and mesh programs " << programs << ", failed " << failures.size() << "\n" << list);
    REQUIRE(programs != 0);
    CHECK(failures.empty());
}

TEST_CASE("Dumped fragment, vertex and geometry programs translate and emit with their environment",
          "[.native-shader-captured]") {
    // S16.19 (S16.18 R5): every <title>_<hash>_{fs,vs,gs}.ash whose .env carries the stage and the program header
    // (f23deb3 and later) is translated as the task and mesh case above does (the .ash from the initial offset, the
    // CFG from start address + sizeof(ProgramHeader), every constant buffer word from the .env), with the host and
    // the profile of the user's machine (UserHost, UserProfile). A dump without a .env, or with one written before the
    // stage and the header existed, cannot be translated faithfully: it is counted as skipped and said in the message,
    // not failed (the dumps of those builds stay in the archive). EDEN_NATIVE_SHADER_GFX filters by name;
    // EDEN_NATIVE_IR_DUMP, EDEN_NATIVE_INFO_REPORT, EDEN_NATIVE_SPIRV_CHECK and EDEN_NATIVE_SPIRV_OUT as above. The
    // emission is of the program alone: a fragment program sees every attribute as written by the previous stage, as
    // MakeRuntimeInfo does without one, and the rest of the pipeline state (vertex attribute types, alpha test,
    // transform feedback, topology) is RuntimeInfo's default.
    const char* directory = std::getenv("EDEN_NATIVE_SHADER_FIXTURES");
    REQUIRE(directory != nullptr);
    const char* only = std::getenv("EDEN_NATIVE_SHADER_GFX");
    std::vector<std::filesystem::path> dumped;
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        const auto name = entry.path().filename().string();
        if ((name.ends_with("_fs.ash") || name.ends_with("_vs.ash") || name.ends_with("_gs.ash")) &&
            (!only || name.find(only) != std::string::npos)) {
            dumped.push_back(entry.path());
        }
    }
    std::ranges::sort(dumped);
    struct Counts {
        size_t dumped{};
        size_t no_env{};
        size_t old_env{};
        size_t translated{};
        size_t emitted{};
    };
    // By the stage in the file name: fs, gs, vs.
    std::map<std::string, Counts> counts;
    std::vector<std::string> failures;
    const bool emit = std::getenv("EDEN_NATIVE_SPIRV_CHECK") != nullptr;
    for (const auto& path : dumped) {
        const auto name = path.filename().string();
        const std::string suffix = name.substr(name.size() - 6, 2);
        Counts& count = counts[suffix];
        ++count.dumped;
        const auto env_path = std::filesystem::path{path}.replace_extension(".env");
        if (!std::filesystem::exists(env_path)) {
            ++count.no_env;
            continue;
        }
        auto parsed = ReadDumpEnv(env_path);
        if (!parsed.env) {
            failures.push_back(name + " env: " + parsed.error);
            continue;
        }
        if (!parsed.env->stage || !parsed.env->header) {
            ++count.old_env;
            continue;
        }
        const auto& dump_env = *parsed.env;
        const auto stage = static_cast<Shader::Stage>(*dump_env.stage);
        const Shader::Stage named = suffix == "fs" ? Shader::Stage::Fragment
                                  : suffix == "gs" ? Shader::Stage::Geometry
                                                   : Shader::Stage::VertexB;
        if (stage != named) {
            failures.push_back(name + " env: stage " + std::to_string(*dump_env.stage) + " is not the file's");
            continue;
        }
        const DumpedCode dumped_code = LoadDumpedCode(path, dump_env.initial_offset);
        if (dumped_code.misplaced != 0) {
            failures.push_back(name + " phase: " + std::to_string(dumped_code.misplaced) + " nonzero scheduling words");
            continue;
        }
        DumpedGraphicsEnvironment env{dumped_code.code, dump_env};
        // The .env has no texture types; a query or a sample of a bound handle sees a 2D color texture, the most
        // common one (the compute fixture above does the same).
        env.texture_type = Shader::TextureType::Color2D;
        const char* step = "cfg";
        try {
            Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
            Shader::ObjectPool<IR::Inst> inst_pool;
            Shader::ObjectPool<IR::Block> block_pool;
            Shader::Maxwell::Flow::CFG cfg{env, flow_pool,
                                           dump_env.start_address + static_cast<u32>(sizeof(Shader::ProgramHeader))};
            step = "translate";
            auto program = Shader::Maxwell::TranslateProgram(inst_pool, block_pool, env, cfg, UserHost());
            ++count.translated;
            ReportInfo(path, program);
            if (const char* out = std::getenv("EDEN_NATIVE_IR_DUMP")) {
                std::filesystem::create_directories(out);
                std::ofstream ir(std::filesystem::path{out} / (path.stem().string() + ".ir"));
                ir << IR::DumpProgram(program);
            }
            if (emit) {
                step = "emit";
                Shader::RuntimeInfo runtime;
                if (stage == Shader::Stage::Fragment) runtime.previous_stage_stores.mask.set();
                Shader::Maxwell::ConvertLegacyToGeneric(program, runtime);
                Shader::Backend::Bindings bindings;
                const auto binary = Shader::Backend::SPIRV::EmitSPIRV(UserProfile(), runtime, program, bindings);
                if (binary.size() <= 5 || binary[0] != 0x07230203) throw std::logic_error("empty module");
                ++count.emitted;
                KeepModule(path, binary);
            }
        } catch (const std::exception& error) {
            failures.push_back(name + " " + step + ": " + error.what());
        }
    }
    std::string summary;
    for (const auto& [suffix, count] : counts) {
        summary += suffix + ": dumped " + std::to_string(count.dumped) + ", skipped without .env " +
                   std::to_string(count.no_env) + ", skipped with a .env without stage or header " +
                   std::to_string(count.old_env) + ", translated " + std::to_string(count.translated) +
                   (emit ? ", emitted " + std::to_string(count.emitted) : std::string{", not emitted"}) + "\n";
    }
    // A skip is said even when nothing fails (a passing case shows no INFO).
    if (std::ranges::any_of(counts, [](const auto& entry) { return entry.second.no_env + entry.second.old_env != 0; })) {
        WARN("skipped dumps of fragment, vertex and geometry programs\n" << summary);
    }
    std::string list;
    for (const auto& failure : failures) list += failure + "\n";
    INFO("fragment, vertex and geometry programs\n" << summary << "failed " << failures.size() << "\n" << list);
    if (dumped.empty()) {
        WARN("no fragment, vertex or geometry dump in " << directory);
        return;
    }
    CHECK(failures.empty());
}
