// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// The hidden case of dumped native shaders (S15-B7, Smell-D12 in docs/history/code-smells-2026-11-12.md 6): a captured
// graphics pair and the dumped compute, task, mesh, fragment, vertex and geometry programs of a fixture directory
// (EDEN_NATIVE_SHADER_FIXTURES), through the CFG, TranslateProgram and, with EDEN_NATIVE_SPIRV_CHECK, EmitSPIRV. Moved
// out of native_shader.cpp so that tools/native-shader-harness/ir_suite.sh builds it alone
// (NATIVE_IR_TEST=native_shader_captured.cpp).

#include <algorithm>
#include <array>
#include <cstdio>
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
#include <catch2/matchers/catch_matchers_string.hpp>

#include "common/common_types.h"
#include "core/policy_registry.h"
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
#include "video_core/host_shader_caps.h"
#include "video_core/mesh_draw.h"
#include "video_core/shader_dump_env.h"

namespace {
namespace IR = Shader::IR;
using Native = Shader::Ampere::Instruction;
using NativeShaderTests::EmptyEnvironment;

// S16.18 (docs/native-shader-gaps.md): with EDEN_NATIVE_INFO_REPORT=<file>, one line per translated program with the
// translation-time counts of the silent paths that Shader::Info carries, so that a question such as "is this path live
// in the game?" is answered over the dump archive and not by waiting for a run. The undefined values are also counted
// by their uses: an operand of a phi (no write on some path) or of any other instruction (no write on any path to it).
/// One line per translated program in EDEN_NATIVE_INFO_REPORT. Made after the translation and written when it goes out of
/// scope, after the emission (or the exception that stops it), so that the degradations the SPIR-V backend records are
/// in it (R4, docs/architecture-plan.md 12.6).
class InfoReport {
public:
    InfoReport(const std::filesystem::path& path_, const IR::Program& program_)
        : report{std::getenv("EDEN_NATIVE_INFO_REPORT")}, path{path_}, program{program_} {
        if (report == nullptr) {
            return;
        }
        for (IR::Block* const block : program.post_order_blocks) {
            for (const IR::Inst& inst : block->Instructions()) {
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
    }
    InfoReport(const InfoReport&) = delete;
    InfoReport& operator=(const InfoReport&) = delete;

    ~InfoReport() {
        if (report == nullptr) {
            return;
        }
        std::ofstream output(report, std::ios::app);
        output << path.filename().string() << " instructions=" << instructions
               << " untracked_global=" << program.info.untracked_global_accesses
               << " no_low_address=" << program.info.untracked_global_no_low_address
               << " undefined_u32=" << program.info.undefined_u32_values
               << " undefined_u1=" << program.info.undefined_u1_values << " undefined_phi_uses=" << phi_uses
               << " undefined_direct_uses=" << direct_uses
               // Inventory 7.9.46: at the end, so the fields before them compare with reports written before.
               << " dropped=" << program.info.storage_candidates_dropped
               << " undeclared_leaves=" << program.info.undeclared_dynamic_pointer_leaves;
        // R4: every entry of the degradation list that is not one of the fields above, by its name, after them.
        for (const Shader::DegradationEntry& entry : Shader::DEGRADATIONS) {
            if (!entry.mirrored) {
                output << ' ' << entry.name << '=' << program.info.degradations.Count(entry.id);
            }
        }
        output << '\n';
    }

private:
    const char* report;
    const std::filesystem::path& path;
    const IR::Program& program;
    u32 instructions{};
    u32 phi_uses{};
    u32 direct_uses{};
};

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

// S16.19: without EDEN_NATIVE_HOST_FACTS, the host of the user's machine written by hand (an NVIDIA card, Vulkan), for the dumps of every stage (compute, task and mesh
// since S16.21). The fields that vk_pipeline_cache.cpp derives from the driver id or a policy are set as it sets them
// for NVIDIA; the device limits and features are the ones NVIDIA drivers of that generation report (not read from a log
// of the user's machine). Without the descriptor limits, ApplyDescriptorLimitPolicy would not even raise them to 1024:
// a zero limit caps a dynamic texture array at one element and refuses every buffer-backed texture table.
Shader::HostTranslateInfo HandWrittenHost() {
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
        // Policy native_table_pointers (inventory 7.9.42), as the Vulkan cache reads it: EDEN_POLICY selects the mode.
        .native_table_pointers = static_cast<Shader::NativeTablePointers>(Core::Policy::Session().native_table_pointers),
        // Inventory 7.9.50: VideoCommon::NUM_COMPUTE_STORAGE_BUFFERS, as the Vulkan cache passes it (UserHost may
        // override it).
        .max_compute_storage_buffers = 128,
    };
    host.ApplyDescriptorLimitPolicy();
    return host;
}

// S16.19: the profile of the same machine for the emission of those dumps; the driver-derived fields as
// vk_pipeline_cache.cpp sets them for NVIDIA (has_broken_fp16_float_controls among them), the rest as above.
Shader::Profile HandWrittenProfile() {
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

// S16.33: EDEN_NATIVE_HOST_FACTS=<file> takes the host and the profile from the raw device facts of a real machine
// (docs/reference/host-*/host-facts.txt, written by tools/host-profile/host_profile.py from a vulkaninfo profile) instead
// of the hand-written ones above.
//
// REPLICA (R3, docs/architecture-plan.md 12.6): ReplicaDevice and MeshLimitsFromFacts repeat the Device code the
// pipeline cache reads (src/video_core/vulkan_common/vulkan_device.h accessors, and in vulkan_device.cpp the
// constructor's driver overrides, GetSuitability and RemoveUnsuitableExtensions); whoever changes that code changes this
// replica in the same commit. Only Vulkan 1.3 and later devices are replicated (the 1.2 extension-structure paths of
// GetSuitability are not). The mapping from those device facts to the profile, the host and the compute profile is
// NOT replicated: CapsFromFacts fills the same VideoCommon::HostShaderCaps::DeviceCaps the PipelineCache constructor
// fills, and ProfileFromFacts, HostFromFacts and ComputeProfile call the product's functions (host_shader_caps.h). A
// fact the mapping needs and the file lacks, or has as `missing`, fails the case naming the key; nothing falls back to
// a default.
class HostFacts {
public:
    /// The facts file EDEN_NATIVE_HOST_FACTS names, read once; nullptr without the variable.
    static const HostFacts* Selected() {
        static const std::optional<HostFacts> facts = []() -> std::optional<HostFacts> {
            const char* path = std::getenv("EDEN_NATIVE_HOST_FACTS");
            if (path == nullptr) return std::nullopt;
            return HostFacts{path};
        }();
        return facts ? &*facts : nullptr;
    }
    const std::string& Path() const { return path; }
    const std::string& Header() const { return header; }
    bool Bool(const std::string& key) const {
        const std::string& value = Raw(key);
        if (value != "true" && value != "false") Fail(key, "is not a boolean: " + value);
        return value == "true";
    }
    u64 Uint(const std::string& key) const {
        const std::string& value = Raw(key);
        if (value.empty() || value.find_first_not_of("0123456789") != std::string::npos) {
            Fail(key, "is not an unsigned integer: " + value);
        }
        return std::stoull(value);
    }
    u32 Mask(const std::string& key) const {
        const std::string& value = Raw(key);
        if (!value.starts_with("0x") || value.size() == 2 ||
            value.find_first_not_of("0123456789abcdef", 2) != std::string::npos) {
            Fail(key, "is not a hexadecimal mask: " + value);
        }
        return static_cast<u32>(std::stoull(value, nullptr, 16));
    }
    const std::string& Enum(const std::string& key) const {
        const std::string& value = Raw(key);
        if (!value.starts_with("VK_")) Fail(key, "is not an enumerant: " + value);
        return value;
    }
    bool Extension(const std::string& name) const { return Bool("extension." + name); }

    /// Reads a facts file; a missing file, a malformed line, a key twice or another format throw.
    explicit HostFacts(std::string path_) : path{std::move(path_)} {
        std::ifstream file(path);
        if (!file) throw std::runtime_error("host facts " + path + ": cannot be read");
        std::string line;
        while (std::getline(file, line)) {
            if (line.empty()) continue;
            if (line.starts_with('#')) {
                if (header.empty()) header = line;
                continue;
            }
            const auto space = line.find(' ');
            if (space == std::string::npos || space == 0 || space + 1 == line.size()) {
                throw std::runtime_error("host facts " + path + ": malformed line '" + line + "'");
            }
            if (!values.emplace(line.substr(0, space), line.substr(space + 1)).second) {
                throw std::runtime_error("host facts " + path + ": key twice: " + line.substr(0, space));
            }
        }
        if (!header.starts_with("# vibeden-host-facts 1 ")) {
            throw std::runtime_error("host facts " + path + ": not a vibeden-host-facts 1 file");
        }
    }

private:
    const std::string& Raw(const std::string& key) const {
        const auto found = values.find(key);
        if (found == values.end()) Fail(key, "is not in the file");
        if (found->second == "missing") Fail(key, "is missing from the device profile");
        return found->second;
    }
    [[noreturn]] void Fail(const std::string& key, const std::string& why) const {
        throw std::runtime_error("host facts " + path + ": " + key + " " + why);
    }
    std::string path;
    std::string header;
    std::map<std::string, std::string> values;
};

// The device as vulkan_device.cpp leaves it for the accessors the pipeline cache calls, from the facts.
struct ReplicaDevice {
    explicit ReplicaDevice(const HostFacts& f) : facts{f} {
        const std::string props{"VkPhysicalDeviceProperties."};
        const std::string limits{props + "limits."};
        const std::string v11p{"VkPhysicalDeviceVulkan11Properties."};
        const std::string v12p{"VkPhysicalDeviceVulkan12Properties."};
        const std::string v13p{"VkPhysicalDeviceVulkan13Properties."};
        const std::string v12f{"VkPhysicalDeviceVulkan12Features."};
        const std::string v13f{"VkPhysicalDeviceVulkan13Features."};
        // GetSuitability: instance_version = properties.apiVersion; VK_API_VERSION_1_3 = 1 << 22 | 3 << 12.
        api_version = f.Uint(props + "apiVersion");
        if (api_version < ((1U << 22) | (3U << 12))) {
            throw std::runtime_error("host facts " + f.Path() + ": the replica covers Vulkan 1.3 and later devices only");
        }
        driver = f.Enum(v12p + "driverID");
        const bool is_amd_driver = driver == "VK_DRIVER_ID_AMD_PROPRIETARY" || driver == "VK_DRIVER_ID_AMD_OPEN_SOURCE";
        const bool is_radv = driver == "VK_DRIVER_ID_MESA_RADV";
        const bool is_intel_windows = driver == "VK_DRIVER_ID_INTEL_PROPRIETARY_WINDOWS";
        const bool is_intel_anv = driver == "VK_DRIVER_ID_INTEL_OPEN_SOURCE_MESA";
        is_nvidia = driver == "VK_DRIVER_ID_NVIDIA_PROPRIETARY";
        is_qualcomm = driver == "VK_DRIVER_ID_QUALCOMM_PROPRIETARY";
        is_turnip = driver == "VK_DRIVER_ID_MESA_TURNIP";
        if (is_nvidia) {
            // GetNvidiaArchitecture: only its first branch (VK_KHR_fragment_shading_rate) is replicated.
            if (!f.Extension("VK_KHR_fragment_shading_rate")) {
                throw std::runtime_error("host facts " + f.Path() + ": NVIDIA architecture detection without "
                                         "VK_KHR_fragment_shading_rate is not replicated");
            }
            nvidia_ampere_or_newer = f.Bool("VkPhysicalDeviceFragmentShadingRatePropertiesKHR."
                                            "primitiveFragmentShadingRateWithMultipleViewports");
            // Arch_Turing otherwise; has_broken_robust (<= Pascal) is therefore false on every replicated NVIDIA.
        }
        // Device constructor: float16 is turned off on NVIDIA Ampere and newer, on AMD drivers, on Intel Windows.
        float16 = f.Bool(v12f + "shaderFloat16") && !(is_nvidia && nvidia_ampere_or_newer) && !is_amd_driver &&
                  !is_intel_windows;
        // Device constructor: Qualcomm loses shaderInt64, int64 atomics and the explicit workgroup layout.
        int64 = !is_qualcomm && f.Bool("VkPhysicalDeviceFeatures.shaderInt64");
        int16 = f.Bool("VkPhysicalDeviceFeatures.shaderInt16");
        int8 = f.Bool(v12f + "shaderInt8");
        // RemoveUnsuitableExtensions: VK_EXT_subgroup_size_control. With Vulkan 1.3 the feature is always queried and
        // the properties are fetched only when it is set (GetSuitability), so they read zero otherwise.
        const bool size_control_feature = f.Bool(v13f + "subgroupSizeControl");
        const u32 min_size = size_control_feature ? static_cast<u32>(f.Uint(v13p + "minSubgroupSize")) : 0;
        max_size_control = size_control_feature ? static_cast<u32>(f.Uint(v13p + "maxSubgroupSize")) : 0;
        required_size_stages = size_control_feature ? f.Mask(v13p + "requiredSubgroupSizeStages") : 0;
        subgroup_size_control = size_control_feature && min_size <= 32 && max_size_control >= 32;
        // Device constructor: is_warp_potentially_bigger.
        warp_potentially_bigger = !subgroup_size_control || max_size_control > 32;
        subgroup_size = static_cast<u32>(f.Uint(v11p + "subgroupSize"));
        subgroup_stages = f.Mask(v11p + "subgroupSupportedStages");
        subgroup_operations = f.Mask(v11p + "subgroupSupportedOperations");
        // RemoveUnsuitableExtensions: VK_KHR_shader_atomic_int64 (both atomics), removed on Qualcomm.
        atomic_int64 = !is_qualcomm && f.Bool(v12f + "shaderBufferInt64Atomics") &&
                       f.Bool(v12f + "shaderSharedInt64Atomics");
        // RemoveUnsuitableExtensions: VK_KHR_workgroup_memory_explicit_layout (the feature structure is queried only
        // with the extension), removed on Qualcomm.
        const std::string wmel{"VkPhysicalDeviceWorkgroupMemoryExplicitLayoutFeaturesKHR."};
        explicit_layout = !is_qualcomm && f.Extension("VK_KHR_workgroup_memory_explicit_layout") &&
                          f.Bool(wmel + "workgroupMemoryExplicitLayout") &&
                          f.Bool(wmel + "workgroupMemoryExplicitLayoutScalarBlockLayout");
        explicit_layout_8bit = explicit_layout && f.Bool(wmel + "workgroupMemoryExplicitLayout8BitAccess") && int8;
        explicit_layout_16bit = explicit_layout && f.Bool(wmel + "workgroupMemoryExplicitLayout16BitAccess") && int16;
        quad_control = f.Extension("VK_KHR_shader_quad_control") &&
                       f.Bool("VkPhysicalDeviceShaderQuadControlFeaturesKHR.shaderQuadControl");
        depth_clip_control = f.Extension("VK_EXT_depth_clip_control") &&
                             f.Bool("VkPhysicalDeviceDepthClipControlFeaturesEXT.depthClipControl");
        // RemoveUnsuitableExtensions: VK_EXT_transform_feedback needs the feature and a buffer; geometryStreams is
        // cleared with it.
        transform_feedback = f.Extension("VK_EXT_transform_feedback") &&
                             f.Bool("VkPhysicalDeviceTransformFeedbackFeaturesEXT.transformFeedback") &&
                             f.Uint("VkPhysicalDeviceTransformFeedbackPropertiesEXT.maxTransformFeedbackBuffers") > 0;
        geometry_streams = transform_feedback && f.Bool("VkPhysicalDeviceTransformFeedbackFeaturesEXT.geometryStreams");
        // GetSuitability queries the robustness2 features only when VK_EXT_robustness2 is listed (EXT_FEATURE).
        null_descriptor = f.Extension("VK_EXT_robustness2") &&
                          f.Bool("VkPhysicalDeviceRobustness2FeaturesKHR.nullDescriptor");
        // RemoveUnsuitableExtensions: VK_EXT_mesh_shader, off on AMD drivers (S15-D15).
        amd_mesh_driver = is_radv || is_amd_driver;
        mesh_shader = f.Extension("VK_EXT_mesh_shader") && f.Bool("VkPhysicalDeviceMeshShaderFeaturesEXT.taskShader") &&
                      f.Bool("VkPhysicalDeviceMeshShaderFeaturesEXT.meshShader") && !amd_mesh_driver;
        float_controls = f.Extension("VK_KHR_shader_float_controls");
        conditional_barriers = !(is_intel_anv || is_intel_windows);
        storage_alignment = f.Uint(limits + "minStorageBufferOffsetAlignment");
    }
    /// IsSubgroupFeatureSupported.
    bool SubgroupOperation(u32 bit) const { return (subgroup_operations & bit) != 0; }
    /// GetMaxSubgroupSize: the larger of the default size and the size control maximum.
    u32 MaxSubgroupSize() const { return (std::max)(subgroup_size, max_size_control); }
    /// FloatControlProperties(): the structure is fetched only with VK_KHR_shader_float_controls, zero otherwise.
    bool FloatControl(const std::string& member) const {
        return float_controls && facts.Bool("VkPhysicalDeviceVulkan12Properties." + member);
    }
    bool FloatIndependenceAll(const std::string& member) const {
        return float_controls &&
               facts.Enum("VkPhysicalDeviceVulkan12Properties." + member) == "VK_SHADER_FLOAT_CONTROLS_INDEPENDENCE_ALL";
    }
    u32 Limit(const std::string& name) const {
        return static_cast<u32>(facts.Uint("VkPhysicalDeviceProperties.limits." + name));
    }

    const HostFacts& facts;
    u64 api_version{};
    std::string driver;
    bool is_nvidia{}, is_qualcomm{}, is_turnip{}, nvidia_ampere_or_newer{};
    bool float16{}, int64{}, int16{}, int8{};
    bool subgroup_size_control{}, warp_potentially_bigger{};
    u32 max_size_control{}, required_size_stages{}, subgroup_size{}, subgroup_stages{}, subgroup_operations{};
    bool atomic_int64{}, explicit_layout{}, explicit_layout_8bit{}, explicit_layout_16bit{}, quad_control{};
    bool depth_clip_control{}, transform_feedback{}, geometry_streams{}, null_descriptor{};
    bool amd_mesh_driver{}, mesh_shader{}, float_controls{}, conditional_barriers{};
    u64 storage_alignment{};
};

// Vulkan bit values the replica tests (vulkan_core.h): the compute stage and subgroup operations.
constexpr u32 VkCompute = 0x20;
constexpr u32 VkSubgroupVote = 0x2, VkSubgroupArithmetic = 0x4, VkSubgroupShuffleRelative = 0x20,
              VkSubgroupQuad = 0x80;

/// A VkDriverId enumerant of the facts as its number; only the drivers the mapping names (host_shader_caps.h) are
/// known, any other one fails naming it.
u32 DriverNumber(const HostFacts& facts, const std::string& driver) {
    namespace Caps = VideoCommon::HostShaderCaps;
    static const std::map<std::string, u32> numbers{
        {"VK_DRIVER_ID_AMD_PROPRIETARY", Caps::DriverAmdProprietary},
        {"VK_DRIVER_ID_AMD_OPEN_SOURCE", Caps::DriverAmdOpenSource},
        {"VK_DRIVER_ID_MESA_RADV", Caps::DriverMesaRadv},
        {"VK_DRIVER_ID_NVIDIA_PROPRIETARY", Caps::DriverNvidiaProprietary},
        {"VK_DRIVER_ID_INTEL_PROPRIETARY_WINDOWS", Caps::DriverIntelProprietaryWindows},
        {"VK_DRIVER_ID_INTEL_OPEN_SOURCE_MESA", Caps::DriverIntelOpenSourceMesa},
        {"VK_DRIVER_ID_QUALCOMM_PROPRIETARY", Caps::DriverQualcommProprietary},
        {"VK_DRIVER_ID_MESA_TURNIP", Caps::DriverMesaTurnip},
        {"VK_DRIVER_ID_SAMSUNG_PROPRIETARY", Caps::DriverSamsungProprietary},
    };
    const auto found = numbers.find(driver);
    if (found == numbers.end()) {
        throw std::runtime_error("host facts " + facts.Path() + ": driver " + driver + " is not replicated");
    }
    return found->second;
}

/// A VkShaderFloatControlsIndependence enumerant as its number; the structure is fetched only with
/// VK_KHR_shader_float_controls (FloatControlProperties()), zero otherwise.
u32 FloatIndependence(const ReplicaDevice& device, const std::string& member) {
    if (!device.float_controls) return 0;
    const std::string& value = device.facts.Enum("VkPhysicalDeviceVulkan12Properties." + member);
    if (value == "VK_SHADER_FLOAT_CONTROLS_INDEPENDENCE_32_BIT_ONLY") return 0;
    if (value == "VK_SHADER_FLOAT_CONTROLS_INDEPENDENCE_ALL") return 1;
    if (value == "VK_SHADER_FLOAT_CONTROLS_INDEPENDENCE_NONE") return 2;
    throw std::runtime_error("host facts " + device.facts.Path() + ": " + member + " is not an independence: " + value);
}

// R3 (docs/architecture-plan.md 12.6): the DeviceCaps the PipelineCache constructor fills from the Device getters,
// filled from the replica of the device instead, field by field (the getter each field names, as the replica above
// leaves it). The mapping from here on is the product's: VideoCommon::HostShaderCaps.
VideoCommon::HostShaderCaps::DeviceCaps CapsFromFacts(const HostFacts& facts) {
    const ReplicaDevice device{facts};
    const auto& f = facts;
    const std::string v11f{"VkPhysicalDeviceVulkan11Features."};
    const std::string v12f{"VkPhysicalDeviceVulkan12Features."};
    return VideoCommon::HostShaderCaps::DeviceCaps{
        .driver_id = DriverNumber(facts, device.driver),
        .driver_version = static_cast<u32>(f.Uint("VkPhysicalDeviceProperties.driverVersion")),
        .is_nvidia = device.is_nvidia,
        // GetNvidiaArch: Arch_AmpereOrNewer (5) or Arch_Turing (4), as the replica detects it; the member's initial
        // Arch_AmpereOrNewer on other drivers.
        .nvidia_arch = device.is_nvidia && !device.nvidia_ampere_or_newer ? 4U : 5U,
        .supported_spirv = 0x00010600, // SupportedSpirvVersion: instance_version >= 1.3
        .descriptor_aliasing = !device.is_qualcomm,
        .int8 = device.int8,
        .uniform_and_storage_buffer_8bit = f.Bool(v12f + "uniformAndStorageBuffer8BitAccess"),
        .storage_buffer_8bit = f.Bool(v12f + "storageBuffer8BitAccess"),
        .int16 = device.int16,
        .uniform_and_storage_buffer_16bit = f.Bool(v11f + "uniformAndStorageBuffer16BitAccess"),
        .storage_buffer_16bit = f.Bool(v11f + "storageBuffer16BitAccess"),
        .int64 = device.int64,
        .float64 = f.Bool("VkPhysicalDeviceFeatures.shaderFloat64"),
        .float16 = device.float16,
        .float_controls = device.float_controls,
        .denorm_behavior_independence = FloatIndependence(device, "denormBehaviorIndependence"),
        .rounding_mode_independence = FloatIndependence(device, "roundingModeIndependence"),
        .denorm_preserve_float16 = device.FloatControl("shaderDenormPreserveFloat16"),
        .denorm_preserve_float32 = device.FloatControl("shaderDenormPreserveFloat32"),
        .denorm_flush_to_zero_float16 = device.FloatControl("shaderDenormFlushToZeroFloat16"),
        .denorm_flush_to_zero_float32 = device.FloatControl("shaderDenormFlushToZeroFloat32"),
        .signed_zero_inf_nan_preserve_float16 = device.FloatControl("shaderSignedZeroInfNanPreserveFloat16"),
        .signed_zero_inf_nan_preserve_float32 = device.FloatControl("shaderSignedZeroInfNanPreserveFloat32"),
        .signed_zero_inf_nan_preserve_float64 = device.FloatControl("shaderSignedZeroInfNanPreserveFloat64"),
        .workgroup_memory_explicit_layout = device.explicit_layout,
        .workgroup_memory_explicit_layout_8bit = device.explicit_layout_8bit,
        .workgroup_memory_explicit_layout_16bit = device.explicit_layout_16bit,
        .shader_quad_control = device.quad_control,
        .subgroup_quad = device.SubgroupOperation(VkSubgroupQuad),
        .subgroup_vote = device.SubgroupOperation(VkSubgroupVote),
        .subgroup_shuffle_relative = device.SubgroupOperation(VkSubgroupShuffleRelative),
        .subgroup_arithmetic = device.SubgroupOperation(VkSubgroupArithmetic),
        .subgroup_supported_stages = device.subgroup_stages,
        .subgroup_size_control = device.subgroup_size_control,
        .guest_warp_size_compute = (device.required_size_stages & VkCompute) != 0,
        .max_subgroup_size = device.MaxSubgroupSize(),
        .warp_size_potentially_bigger = device.warp_potentially_bigger,
        .shader_viewport_index_layer = f.Extension("VK_EXT_shader_viewport_index_layer"),
        .nv_viewport_array2 = f.Extension("VK_NV_viewport_array2"),
        .formatless_image_load = f.Bool("VkPhysicalDeviceFeatures.shaderStorageImageReadWithoutFormat"),
        .demote_to_helper_invocation = f.Bool("VkPhysicalDeviceVulkan13Features.shaderDemoteToHelperInvocation"),
        .shader_atomic_int64 = device.atomic_int64,
        .shared_int64_atomics = device.atomic_int64, // both atomics are required for the extension above
        .nv_geometry_shader_passthrough = f.Extension("VK_NV_geometry_shader_passthrough"),
        .depth_clip_control = device.depth_clip_control,
        .must_emulate_scaled_formats = device.is_qualcomm,
        .multi_viewport = f.Bool("VkPhysicalDeviceFeatures.multiViewport"),
        .transform_feedback_geometry_streams = device.geometry_streams,
        .sampled_image_array_nonuniform_indexing = f.Bool(v12f + "shaderSampledImageArrayNonUniformIndexing"),
        .storage_image_array_nonuniform_indexing = f.Bool(v12f + "shaderStorageImageArrayNonUniformIndexing"),
        .uniform_texel_buffer_array_nonuniform_indexing = f.Bool(v12f + "shaderUniformTexelBufferArrayNonUniformIndexing"),
        .storage_texel_buffer_array_nonuniform_indexing = f.Bool(v12f + "shaderStorageTexelBufferArrayNonUniformIndexing"),
        .conditional_barriers = device.conditional_barriers,
        .null_descriptor = device.null_descriptor,
        .storage_buffer_alignment = device.storage_alignment,
        .max_user_clip_distances = device.Limit("maxClipDistances"),
        .max_per_stage_descriptor_sampled_images = device.Limit("maxPerStageDescriptorSampledImages"),
        .max_per_stage_resources = device.Limit("maxPerStageResources"),
        .max_descriptor_set_samplers = device.Limit("maxDescriptorSetSamplers"),
        .max_descriptor_set_uniform_buffers = device.Limit("maxDescriptorSetUniformBuffers"),
        .max_descriptor_set_uniform_buffers_dynamic = device.Limit("maxDescriptorSetUniformBuffersDynamic"),
        .max_descriptor_set_storage_buffers = device.Limit("maxDescriptorSetStorageBuffers"),
        .max_descriptor_set_storage_buffers_dynamic = device.Limit("maxDescriptorSetStorageBuffersDynamic"),
        .max_descriptor_set_sampled_images = device.Limit("maxDescriptorSetSampledImages"),
        .max_descriptor_set_storage_images = device.Limit("maxDescriptorSetStorageImages"),
        .max_descriptor_set_input_attachments = device.Limit("maxDescriptorSetInputAttachments"),
    };
}

// The PipelineCache constructor's `profile`: the product's mapping over the facts.
Shader::Profile ProfileFromFacts(const HostFacts& facts) {
    return VideoCommon::HostShaderCaps::ProfileFromCaps(CapsFromFacts(facts));
}

// The PipelineCache constructor's `host_info`, with the policies as it reads them (Core::Policy::Session, EDEN_POLICY
// here) and the Vulkan buffer cache's compute limit, VideoCommon::NUM_COMPUTE_STORAGE_BUFFERS (inventory 7.9.50).
Shader::HostTranslateInfo HostFromFacts(const HostFacts& facts) {
    const auto caps = CapsFromFacts(facts);
    return VideoCommon::HostShaderCaps::HostFromCaps(
        caps, VideoCommon::HostShaderCaps::ProfileFromCaps(caps),
        VideoCommon::HostShaderCaps::HostPolicies{
            .accept_float_handle_arm = Core::Policy::Session().texture_handle_float_arm_accept,
            .native_table_pointers =
                static_cast<Shader::NativeTablePointers>(Core::Policy::Session().native_table_pointers),
            .max_compute_storage_buffers = 128,
        });
}

// CreateComputePipeline's compute_profile, for programs with native register copies (every dumped native program
// here).
Shader::Profile ComputeProfile(const HostFacts& facts, const Shader::Profile& profile) {
    return VideoCommon::HostShaderCaps::ComputeProfileFromCaps(CapsFromFacts(facts), profile, true);
}

// Device::MeshLimits (RemoveUnsuitableExtensions), for the refusals of task and mesh pipelines.
VideoCommon::MeshDraw::Limits MeshLimitsFromFacts(const HostFacts& facts) {
    const ReplicaDevice device{facts};
    VideoCommon::MeshDraw::Limits limits{.supported = device.mesh_shader, .amd_driver = device.amd_mesh_driver};
    limits.subgroup_stages = device.subgroup_stages;
    if (!facts.Extension("VK_EXT_mesh_shader")) return limits; // properties not fetched: zero
    const auto get = [&](const char* name) {
        return static_cast<std::uint32_t>(facts.Uint(std::string{"VkPhysicalDeviceMeshShaderPropertiesEXT."} + name));
    };
    limits.max_task_workgroup_size = get("maxTaskWorkGroupSize[0]");
    limits.max_mesh_workgroup_size = get("maxMeshWorkGroupSize[0]");
    limits.max_task_payload_size = get("maxTaskPayloadSize");
    limits.max_task_shared_memory_size = get("maxTaskSharedMemorySize");
    limits.max_mesh_shared_memory_size = get("maxMeshSharedMemorySize");
    limits.max_mesh_output_vertices = get("maxMeshOutputVertices");
    limits.max_mesh_output_primitives = get("maxMeshOutputPrimitives");
    limits.max_task_workgroup_count = get("maxTaskWorkGroupCount[0]");
    limits.max_mesh_workgroup_count = get("maxMeshWorkGroupCount[0]");
    limits.max_task_payload_and_shared_memory_size = get("maxTaskPayloadAndSharedMemorySize");
    limits.max_mesh_payload_and_shared_memory_size = get("maxMeshPayloadAndSharedMemorySize");
    limits.max_mesh_output_memory_size = get("maxMeshOutputMemorySize");
    limits.max_mesh_payload_and_output_memory_size = get("maxMeshPayloadAndOutputMemorySize");
    limits.mesh_output_per_vertex_granularity = get("meshOutputPerVertexGranularity");
    limits.mesh_output_per_primitive_granularity = get("meshOutputPerPrimitiveGranularity");
    return limits;
}

/// The host of the dumps: from the facts file when EDEN_NATIVE_HOST_FACTS names one, else the hand-written one.
/// Inventory 7.9.46: EDEN_NATIVE_COMPUTE_STORAGE_BUFFERS=<n> (1 to Shader::Info::MAX_SSBOS) replaces the compute
/// storage buffer limit both replicas take from the Vulkan pipeline cache (128 since stage B, 7.9.50), so the dumps can
/// be translated with the limit of stage A and of OpenGL (32). Test only; anything else fails the case.
Shader::HostTranslateInfo UserHost() {
    const HostFacts* facts = HostFacts::Selected();
    Shader::HostTranslateInfo host = facts ? HostFromFacts(*facts) : HandWrittenHost();
    if (const char* raw = std::getenv("EDEN_NATIVE_COMPUTE_STORAGE_BUFFERS")) {
        char* end{};
        const unsigned long limit = std::strtoul(raw, &end, 10);
        if (*raw == '\0' || *end != '\0' || limit == 0 || limit > Shader::Info::MAX_SSBOS) {
            throw std::invalid_argument(std::string{"EDEN_NATIVE_COMPUTE_STORAGE_BUFFERS: not 1 to 128: "} + raw);
        }
        host.max_compute_storage_buffers = static_cast<u32>(limit);
        WARN("compute storage buffer limit " << limit << " (EDEN_NATIVE_COMPUTE_STORAGE_BUFFERS)");
    }
    return host;
}

/// The profile of the dumps, likewise.
Shader::Profile UserProfile() {
    const HostFacts* facts = HostFacts::Selected();
    return facts ? ProfileFromFacts(*facts) : HandWrittenProfile();
}

/// The profile a compute dump is emitted with: compute_profile with facts, UserProfile without (as before S16.33).
Shader::Profile UserComputeProfile() {
    const HostFacts* facts = HostFacts::Selected();
    return facts ? ComputeProfile(*facts, ProfileFromFacts(*facts)) : HandWrittenProfile();
}

/// Said once per case, so a run's output names the machine it was translated for.
void SayHost() {
    if (const HostFacts* facts = HostFacts::Selected()) {
        WARN("host and profile from " << facts->Path() << " (" << facts->Header() << ")");
    }
}

// The module of an emitted program, kept with EDEN_NATIVE_SPIRV_OUT=<directory> as <stem>.spv.
void KeepModule(const std::filesystem::path& path, const std::vector<u32>& binary) {
    if (const char* out = std::getenv("EDEN_NATIVE_SPIRV_OUT")) {
        std::filesystem::create_directories(out);
        std::ofstream module(std::filesystem::path{out} / (path.stem().string() + ".spv"), std::ios::binary);
        module.write(reinterpret_cast<const char*>(binary.data()), static_cast<std::streamsize>(binary.size() * 4));
    }
}

// R1-B1 (docs/architecture-plan.md 12.6.13): the closing line of one dump loop in EDEN_NATIVE_INFO_REPORT, written at the
// normal end of the loop over the folder and only there, so that a run that stopped early (a signal, an exception that
// left the loop) has no closing line and the translation fingerprint refuses it. The fingerprint checks the counts
// against the program lines of the report and the modules on disk; it keeps this line out of the per-program digests.
// `family` names the file suffixes the loop reads (comma separated); read: the files of those suffixes; skipped: the
// ones not translated by design (a dump without a usable .env); translated: the ones with a program line; emitted: the
// modules emitted (kept with EDEN_NATIVE_SPIRV_OUT); refused: the entries of the loop's failure list.
void WriteClosingLine(const char* family, size_t read, size_t skipped, size_t translated, size_t emitted,
                      size_t refused) {
    if (const char* report = std::getenv("EDEN_NATIVE_INFO_REPORT")) {
        std::ofstream output(report, std::ios::app);
        output << "#closing " << family << " read=" << read << " skipped=" << skipped << " translated=" << translated
               << " emitted=" << emitted << " refused=" << refused << '\n';
    }
}

// V7.2 item 2 (docs/speed-round.md): with EDEN_NATIVE_LOWERED_REPORT=<file>, one line per native program of the folder
// (<title>_native_<base>_*.bin: the accepted, indirect-branch and refused programs the emulator dumps before lowering)
// with a digest of what this tree's lowering makes of it, and a closing line. The .ash files are the code after the
// lowering of the build that dumped them, so the dump loops above cannot see a change of the lowering; these programs
// can. The translation fingerprint keeps the digests in its own table and fails when one changed while RECORD_REVISION
// did not (a cached record holds the lowered code, shader_recompiler/translation_revision.h).
// The lowering is called as shader_environment.cpp (LowerNativeCode) calls it, with what the folder does not keep put
// as tools/native-lowering-diff/hash.cpp puts it: every TRAP offset as a verified trap (the emulator refuses a program
// whose guards it cannot verify before lowering), register spills on, geometry for stage 3 (the stage index of the
// file name; a refused program has none and lowers as not geometry), the code address the program base of the file
// name (the emulator adds the header size: LEPC values differ by it, the same for every run), the barrier and form-bit
// modes of the session's policies (the defaults: the fingerprint runs without EDEN_POLICY). The digest covers what the
// cache record is built from (the words, the source offsets of the address map, the source size, the texture buffer)
// and the acceptance with its offset, not the error text. No assertion: the case's totals are part of the fingerprint.
void WriteLoweredReport(const std::filesystem::path& directory) {
    const char* report = std::getenv("EDEN_NATIVE_LOWERED_REPORT");
    if (report == nullptr) {
        return;
    }
    std::vector<std::filesystem::path> programs;
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        const auto name = entry.path().filename().string();
        if (entry.path().extension() == ".bin" && name.find("_native_") != std::string::npos) {
            programs.push_back(entry.path());
        }
    }
    std::ranges::sort(programs);
    const bool fallback = Core::Policy::Session().barrier_noop_fallback;
    const auto form_bits = Core::Policy::Session().native_form_bits_warn ? Shader::Ampere::FormBitsMode::Warn
                                                                         : Shader::Ampere::FormBitsMode::Refuse;
    std::ofstream output(report, std::ios::trunc);
    size_t accepted{};
    size_t refused{};
    size_t failed{};
    for (const auto& path : programs) {
        const std::string name = path.filename().string();
        std::ifstream file(path, std::ios::binary);
        const std::vector<char> bytes{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
        std::vector<Native> code(bytes.size() / sizeof(Native));
        std::memcpy(code.data(), bytes.data(), code.size() * sizeof(Native));
        std::vector<u32> traps;
        for (u32 index = 0; index < code.size(); ++index) {
            if (code[index].Bits(0, 12) == 0x95c) traps.push_back(index * static_cast<u32>(sizeof(Native)));
        }
        const u64 address = std::strtoull(name.c_str() + name.find("_native_") + 8, nullptr, 16);
        const bool geometry = name.find("_stage3.bin") != std::string::npos;
        // FNV-1a over every value, each container prefixed with its length.
        u64 digest = 1469598103934665603ULL;
        const auto mix = [&digest](u64 value) {
            for (int byte = 0; byte < 8; ++byte) digest = (digest ^ ((value >> (byte * 8)) & 0xff)) * 1099511628211ULL;
        };
        try {
            const auto lowered = Shader::Ampere::LowerToMaxwell(code, traps, true, geometry, address, fallback, form_bits);
            mix(lowered.instructions.size());
            for (const u64 word : lowered.instructions) mix(word);
            mix(lowered.source_instruction_offsets.size());
            for (const auto offset : lowered.source_instruction_offsets) mix(offset);
            mix(lowered.source_size);
            mix(lowered.required_texture_buffer);
            mix(lowered ? 1 : 0);
            mix(lowered.error_offset);
            ++(lowered ? accepted : refused);
            char hex[17];
            std::snprintf(hex, sizeof(hex), "%016llx", static_cast<unsigned long long>(digest));
            output << name << ' ' << hex << '\n';
        } catch (const std::exception&) {
            ++failed;
            output << name << " exception\n";
        }
    }
    // Written only here, at the normal end of the loop, as WriteClosingLine.
    output << "#closing lowered read=" << programs.size() << " accepted=" << accepted << " refused=" << refused
           << " exceptions=" << failed << '\n';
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
    // The host and profile of the user's machine, as the graphics case below (S16.21): with a default host,
    // support_conditional_barrier is false and the barrier pass removed barriers the emulator keeps there. Built once:
    // a facts file that lacks a fact fails the case here, naming it (S16.33).
    SayHost();
    const Shader::HostTranslateInfo host = UserHost();
    const Shader::Profile compute_profile = UserComputeProfile();
    size_t compute_programs{};
    size_t with_env{};
    size_t compute_translated{};
    size_t compute_emitted{};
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
            auto program = Shader::Maxwell::TranslateProgram(inst_pool, block_pool, env, cfg, host);
            ++compute_translated;
            const InfoReport report{path, program};
            // Inventory 7.9.46 point 9: the translated IR of each compute program, as the other two dump cases write it.
            if (const char* out = std::getenv("EDEN_NATIVE_IR_DUMP")) {
                std::filesystem::create_directories(out);
                std::ofstream ir(std::filesystem::path{out} / (path.stem().string() + ".ir"));
                ir << IR::DumpProgram(program);
            }
            if (std::getenv("EDEN_NATIVE_SPIRV_CHECK")) {
                step = "emit";
                const auto binary = Shader::Backend::SPIRV::EmitSPIRV(compute_profile, program);
                if (binary.size() <= 5 || binary[0] != 0x07230203) throw std::logic_error("empty module");
                ++compute_emitted;
                KeepModule(path, binary);
            }
        } catch (const std::exception& error) {
            failures.push_back(path.filename().string() + " " + step + ": " + error.what());
        }
    }
    WriteClosingLine("cs", dumped.size(), 0, compute_translated, compute_emitted, failures.size());
    WriteLoweredReport(directory);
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

TEST_CASE("A dump reads both words of every storage descriptor whose bank the dispatch enables", "[shader-dump-env]") {
    // Inventory 7.9.50 point 8: VideoCommon::ShaderDumpEnv::ReadStorageDescriptorWords, with the real descriptor type.
    decltype(Shader::Info::storage_buffers_descriptors) descriptors;
    descriptors.push_back({.cbuf_index = 4, .cbuf_offset = 0x10, .count = 1});
    descriptors.push_back({.cbuf_index = 0, .cbuf_offset = 0x200, .count = 1, .indirect_offset = 8}); // table holder
    descriptors.push_back({.cbuf_index = 3, .cbuf_offset = 0x40, .count = 1});                     // bank off
    descriptors.push_back({.cbuf_index = 4, .cbuf_offset = 0x7f8, .count = 1});
    std::vector<std::pair<u32, u32>> reads;
    VideoCommon::ShaderDumpEnv::ReadStorageDescriptorWords(descriptors, (1U << 0) | (1U << 4),
                                                           [&](u32 bank, u32 offset) { reads.emplace_back(bank, offset); });
    const std::vector<std::pair<u32, u32>> expected{{4, 0x10}, {4, 0x14}, {0, 0x200}, {0, 0x204}, {4, 0x7f8}, {4, 0x7fc}};
    REQUIRE(reads == expected);
    reads.clear();
    VideoCommon::ShaderDumpEnv::ReadStorageDescriptorWords(descriptors, 0,
                                                           [&](u32 bank, u32 offset) { reads.emplace_back(bank, offset); });
    REQUIRE(reads.empty());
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
    // The host and the profile of the user's machine, as the graphics case below (S16.21); UserProfile has the
    // subgroups of both stages (S15.74) and descriptor aliasing that this case set by hand before. With a facts file
    // (S16.33) the pipeline refusals of Device::MeshLimits apply as in CreateGraphicsPipeline: no task or mesh pipeline
    // without the extension (AMD drivers included) and, after the emission, MeshDraw::CheckPipeline.
    SayHost();
    const Shader::HostTranslateInfo host = UserHost();
    const Shader::Profile profile = UserProfile();
    const HostFacts* const facts = HostFacts::Selected();
    const std::optional<VideoCommon::MeshDraw::Limits> mesh_limits =
        facts ? std::optional{MeshLimitsFromFacts(*facts)} : std::nullopt;
    std::vector<std::string> failures;
    size_t programs{};
    size_t translated{};
    size_t emitted{};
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
            auto program = Shader::Maxwell::TranslateProgram(inst_pool, block_pool, env, cfg, host);
            ++translated;
            const InfoReport report{path, program};
            if (const char* out = std::getenv("EDEN_NATIVE_IR_DUMP")) {
                std::filesystem::create_directories(out);
                std::ofstream ir(std::filesystem::path{out} / (path.stem().string() + ".ir"));
                ir << IR::DumpProgram(program);
            }
            if (mesh_limits && !mesh_limits->supported) {
                // CreateGraphicsPipeline (S15.37 contract 3): refused before the emission, the AMD driver named.
                step = "pipeline";
                throw std::logic_error(VideoCommon::MeshDraw::Name(
                    mesh_limits->amd_driver ? VideoCommon::MeshDraw::PipelineRefusal::AmdDriver
                                            : VideoCommon::MeshDraw::PipelineRefusal::NoExtension));
            }
            if (std::getenv("EDEN_NATIVE_SPIRV_CHECK")) {
                step = "emit";
                Shader::RuntimeInfo runtime;
                Shader::Backend::Bindings bindings;
                const auto binary = Shader::Backend::SPIRV::EmitSPIRV(profile, runtime, program, bindings);
                if (binary.size() <= 5 || binary[0] != 0x07230203) throw std::logic_error("empty module");
                ++emitted;
                KeepModule(path, binary);
                if (mesh_limits) {
                    // CreateGraphicsPipeline (S15-D15): the device limits against what the emission declared.
                    step = "pipeline";
                    const auto& stats = program.mesh.emit_stats;
                    const std::array mesh_program{VideoCommon::MeshDraw::Program{
                        .task = program.stage == Shader::Stage::Task,
                        .workgroup_size = program.workgroup_size[0],
                        .payload_bytes = stats.payload_bytes,
                        .workgroup_bytes = stats.workgroup_bytes,
                        .max_vertices = program.mesh.max_vertices,
                        .max_primitives = program.mesh.max_primitives,
                        .vertex_output_locations = stats.vertex_locations,
                        .primitive_output_locations = stats.primitive_locations,
                    }};
                    const auto refusal = VideoCommon::MeshDraw::CheckPipeline(*mesh_limits, mesh_program);
                    if (refusal != VideoCommon::MeshDraw::PipelineRefusal::None) {
                        throw std::logic_error(VideoCommon::MeshDraw::Name(refusal));
                    }
                }
            }
        } catch (const std::exception& error) {
            failures.push_back(path.filename().string() + " " + step + ": " + error.what());
        }
    }
    // A pipeline refusal after the emission counts as emitted and refused (the module is kept).
    WriteClosingLine("ms,ts", dumped.size(), 0, translated, emitted, failures.size());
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
    SayHost();
    const Shader::HostTranslateInfo host = UserHost();
    const Shader::Profile profile = UserProfile();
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
            auto program = Shader::Maxwell::TranslateProgram(inst_pool, block_pool, env, cfg, host);
            ++count.translated;
            const InfoReport report{path, program};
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
                const auto binary = Shader::Backend::SPIRV::EmitSPIRV(profile, runtime, program, bindings);
                if (binary.size() <= 5 || binary[0] != 0x07230203) throw std::logic_error("empty module");
                ++count.emitted;
                KeepModule(path, binary);
            }
        } catch (const std::exception& error) {
            failures.push_back(name + " " + step + ": " + error.what());
        }
    }
    {
        size_t skipped{};
        size_t translated{};
        size_t emitted{};
        for (const auto& [suffix, count] : counts) {
            skipped += count.no_env + count.old_env;
            translated += count.translated;
            emitted += count.emitted;
        }
        WriteClosingLine("fs,gs,vs", dumped.size(), skipped, translated, emitted, failures.size());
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

TEST_CASE("The host and profile of the user's two machines come from their facts files as the pipeline cache maps them",
          "[.host-facts]") {
    // S16.33: the replica (HostFromFacts, ProfileFromFacts, ComputeProfile, MeshLimitsFromFacts) over the committed
    // facts files of docs/reference, against what vk_pipeline_cache.cpp and vulkan_device.cpp give for those drivers;
    // each expectation names the code it follows. Hidden: it reads the repository's docs through __FILE__.
    const auto reference = std::filesystem::path{__FILE__}.parent_path() / ".." / ".." / ".." / "docs" / "reference";
    const HostFacts nvidia{(reference / "host-rtx5060ti-610.88" / "host-facts.txt").string()};
    const HostFacts amd{(reference / "host-rx9070xt-2.0.416" / "host-facts.txt").string()};
    const auto compute = Shader::Stage::Compute;
    const u32 compute_bit = 1U << static_cast<u32>(compute);

    const Shader::Profile nv = ProfileFromFacts(nvidia);
    const Shader::HostTranslateInfo nv_host = HostFromFacts(nvidia);
    // Device constructor: float16 off on NVIDIA Ampere and newer (primitiveFragmentShadingRateWithMultipleViewports).
    CHECK_FALSE(nv_host.support_float16);
    CHECK(nv_host.support_conditional_barrier);
    CHECK(nv_host.support_null_descriptor);
    CHECK(nv_host.max_descriptor_set_storage_buffers_dynamic == 16);
    CHECK(nv.has_broken_fp16_float_controls);
    CHECK(nv.support_separate_denorm_behavior);
    CHECK_FALSE(nv.support_fp32_denorm_preserve); // shaderDenormPreserveFloat32 false on this driver
    CHECK(nv.support_shader_quad_control);
    CHECK(nv.max_subgroup_size == 32);
    CHECK_FALSE(nv.warp_size_potentially_larger_than_guest);
    CHECK(nv.required_guest_warp_size_stages == compute_bit);
    CHECK(nv.GuaranteesGuestWarpSize(compute));
    CHECK(nv.SupportsSubgroupStage(Shader::Stage::Mesh));
    CHECK(ComputeProfile(nvidia, nv).prefer_subgroup_ballot_reduction);
    const auto nv_mesh = MeshLimitsFromFacts(nvidia);
    CHECK(nv_mesh.supported);
    CHECK(nv_mesh.max_mesh_workgroup_size == 128);
    CHECK(nv_mesh.mesh_output_per_vertex_granularity == 32);

    const Shader::Profile rx = ProfileFromFacts(amd);
    const Shader::HostTranslateInfo rx_host = HostFromFacts(amd);
    CHECK_FALSE(rx_host.support_float16); // device constructor: AMD drivers
    CHECK(rx_host.needs_demote_reorder);
    CHECK(rx_host.min_ssbo_alignment == 4);
    CHECK_FALSE(rx_host.support_viewport_mask);
    CHECK_FALSE(rx.has_broken_fp16_float_controls);
    CHECK(rx.need_gather_subpixel_offset);
    CHECK_FALSE(rx.support_separate_denorm_behavior); // INDEPENDENCE_32_BIT_ONLY
    CHECK(rx.max_subgroup_size == 64);
    CHECK(rx.warp_size_potentially_larger_than_guest);
    // AMD.1 (hmma-design.md): compute requires 32 lanes; no graphics stage is listed.
    CHECK(rx.required_guest_warp_size_stages == compute_bit);
    CHECK(rx.GuaranteesGuestWarpSize(compute));
    CHECK_FALSE(rx.GuaranteesGuestWarpSize(Shader::Stage::Fragment));
    CHECK_FALSE(ComputeProfile(amd, rx).prefer_subgroup_ballot_reduction);
    const auto rx_mesh = MeshLimitsFromFacts(amd);
    CHECK_FALSE(rx_mesh.supported); // RemoveUnsuitableExtensions: VK_EXT_mesh_shader off on AMD drivers
    CHECK(rx_mesh.amd_driver);
    const std::array task{VideoCommon::MeshDraw::Program{.task = true}};
    CHECK(VideoCommon::MeshDraw::CheckPipeline(rx_mesh, task) == VideoCommon::MeshDraw::PipelineRefusal::AmdDriver);

    // A fact the mapping needs and the file lacks, or has as missing, fails naming the key; nothing falls back.
    const auto scratch = std::filesystem::temp_directory_path() / "vibeden-host-facts-test.txt";
    const auto rewrite = [&](const std::string& key, const std::string& replacement,
                             const char* machine = "host-rtx5060ti-610.88") {
        std::ifstream in((reference / machine / "host-facts.txt").string());
        std::ofstream out(scratch, std::ios::trunc);
        std::string line;
        while (std::getline(in, line)) {
            out << (line.starts_with(key + ' ') ? replacement : line) << '\n';
        }
    };
    const std::string fp16_key{"VkPhysicalDeviceVulkan12Features.shaderFloat16"};
    rewrite(fp16_key, fp16_key + " missing");
    CHECK_THROWS_WITH(HostFromFacts(HostFacts{scratch.string()}),
                      Catch::Matchers::ContainsSubstring(fp16_key + " is missing from the device profile"));
    rewrite(fp16_key, "");
    CHECK_THROWS_WITH(HostFromFacts(HostFacts{scratch.string()}),
                      Catch::Matchers::ContainsSubstring(fp16_key + " is not in the file"));
    rewrite(fp16_key, fp16_key + " maybe");
    CHECK_THROWS_WITH(HostFromFacts(HostFacts{scratch.string()}),
                      Catch::Matchers::ContainsSubstring(fp16_key + " is not a boolean"));

    // Without compute among the stages that can require a size (0xd0: fragment, task, mesh), the RX 9070 XT no longer
    // guarantees 32 lanes in compute: the refusal of software HMMA the FE showed before AMD.1 (hmma-design.md).
    const std::string required_key{"VkPhysicalDeviceVulkan13Properties.requiredSubgroupSizeStages"};
    rewrite(required_key, required_key + " 0xd0", "host-rx9070xt-2.0.416");
    const Shader::Profile rx_no_compute = ProfileFromFacts(HostFacts{scratch.string()});
    CHECK(rx_no_compute.required_guest_warp_size_stages == 0);
    CHECK_FALSE(rx_no_compute.GuaranteesGuestWarpSize(compute));
    std::filesystem::remove(scratch);
}
