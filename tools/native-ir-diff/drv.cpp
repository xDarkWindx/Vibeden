// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Translates dumped programs (<stem>.ash beside its <stem>.env, video_core/shader_dump_env.h) with ONE shader_recompiler
// tree and writes, per program, <out>/<stem>.ir (IR::DumpProgram after every pass), <stem>.flags (the flags of every
// instruction that has some, keyed by the address the dump prints; image instructions decoded with their texture
// descriptor) and <stem>.info (the descriptors of Shader::Info). run.sh builds it twice: against this tree, and with
// -DREF against a reference fork's tree, so the same dump goes through both translators (docs/native-shader-gaps.md
// S15.71 test 2, made a tool after its second use). REF follows the Environment and HostTranslateInfo of Frizti/Fritchii
// fritchii-v5.8.4 (4f5c531); another fork may need that block adapted.
//
// The environment answers what the dump recorded: the program header and stage, start address, sizes, bound texture
// buffer and the constant buffer words the emulator read. A word the dump does not have reads 0 and is listed in .info
// (missing_cbuf): the reference may read words our translator did not, and a result that depends on one is no evidence.
// ReadTextureType answers Color2D for every handle (the dump has no texture headers) and the storage pointer
// classification is the interface default (every pointer mapped), so for both trees alike. The host is a desktop NVIDIA
// card as the emulators fill it, our policy defaults included (texture_handle_float_arm=accept).
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "common/common_types.h"
#include "shader_recompiler/environment.h"
#include "shader_recompiler/frontend/ampere/program_address_map.h"
#include "shader_recompiler/frontend/ir/basic_block.h"
#include "shader_recompiler/frontend/ir/modifiers.h"
#include "shader_recompiler/frontend/ir/opcodes.h"
#include "shader_recompiler/frontend/ir/program.h"
#include "shader_recompiler/frontend/maxwell/control_flow.h"
#include "shader_recompiler/frontend/maxwell/translate_program.h"
#include "shader_recompiler/host_translate_info.h"
#include "shader_recompiler/object_pool.h"
#include "shader_recompiler/program_header.h"
#include "video_core/shader_dump_env.h"

namespace {
namespace IR = Shader::IR;
using DumpEnv = VideoCommon::ShaderDumpEnv::Env;

class FixtureEnv final : public Shader::Environment {
public:
    FixtureEnv(const std::vector<u64>& code_, const DumpEnv& dump_, Shader::Stage stage_) : code{code_}, dump{dump_} {
        stage = stage_;
        start_address = dump.start_address;
        if (dump.header) std::memcpy(&sph, dump.header->data(), sizeof(sph));
        if (dump.mesh_registers) mesh_registers = *dump.mesh_registers;
        if (dump.mesh_primitive_header) {
            std::memcpy(&mesh_primitive_header, dump.mesh_primitive_header->data(), sizeof(mesh_primitive_header));
        }
        is_proprietary_driver = true;
    }
#ifdef REF
    bool IsNativeProgram() const override { return true; }
    bool HasNativeInstructions() const override { return true; }
#else
    bool HasNativeRegisterCopies() const override { return true; }
#endif
    u64 ReadInstruction(u32 address) override { return code.at(address / 8); }
    u32 TranslateProgramAddress(u32 address) const override {
        const auto translated = Shader::Ampere::NativeProgramAddress(code, address);
        if (!translated) throw std::logic_error("invalid native branch target " + std::to_string(address));
        return *translated;
    }
    u32 ReadCbufValue(u32 bank, u32 offset) override {
        const auto found = std::ranges::find_if(dump.cbuf_reads, [&](const auto& read) {
            return read.bank == bank && read.offset == offset;
        });
        if (found == dump.cbuf_reads.end()) {
            missing.insert((u64{bank} << 32) | offset);
            return 0;
        }
        return found->value;
    }
    Shader::TextureType ReadTextureType(u32) override { return Shader::TextureType::Color2D; }
    Shader::TexturePixelFormat ReadTexturePixelFormat(u32) override { return {}; }
    bool IsTexturePixelFormatInteger(u32) override { return false; }
    u32 ReadViewportTransformState() override { return 1; }
    u32 TextureBoundBuffer() const override { return dump.texture_bound; }
    u32 LocalMemorySize() const override { return dump.local_memory_size; }
    u32 SharedMemorySize() const override { return dump.shared_memory_size; }
    std::array<u32, 3> WorkgroupSize() const override { return dump.workgroup_size; }
    bool HasHLEMacroState() const override { return false; }
    std::optional<Shader::ReplaceConstant> GetReplaceConstBuffer(u32, u32) override { return {}; }
    void Dump(u64, u64) override {}

    const std::vector<u64>& code;
    const DumpEnv& dump;
    std::set<u64> missing;
};

Shader::HostTranslateInfo DesktopHost() {
    Shader::HostTranslateInfo host{};
    host.min_ssbo_alignment = 16;
    host.max_per_stage_descriptor_sampled_images = 1U << 20;
    host.max_per_stage_resources = 1U << 20;
    host.max_descriptor_set_samplers = 1U << 20;
    host.max_descriptor_set_uniform_buffers = 1U << 20;
    host.max_descriptor_set_uniform_buffers_dynamic = 15;
    host.max_descriptor_set_storage_buffers = 1U << 20;
    host.max_descriptor_set_storage_buffers_dynamic = 16;
    host.max_descriptor_set_sampled_images = 1U << 20;
    host.max_descriptor_set_storage_images = 1U << 20;
    host.max_descriptor_set_input_attachements = 1U << 20;
    host.support_float64 = true;
    host.support_float16 = true;
    host.support_int64 = true;
    host.support_snorm_render_buffer = true;
    host.support_viewport_index_layer = true;
    host.support_viewport_mask = true;
    host.support_geometry_shader_passthrough = true;
    host.support_conditional_barrier = true;
#ifdef REF
    host.max_per_stage_descriptor_storage_buffers = 1U << 20;
    host.support_byte_addressed_r16 = true;
#else
    host.support_buffer_texture_handles = true;
    host.support_null_descriptor = true;
    host.accept_float_handle_arm = true; // policy texture_handle_float_arm, default accept (core/policy_registry.h)
    host.native_table_pointers = Shader::NativeTablePointers::Bind; // policy native_table_pointers, default bind (7.9.42, 7.9.46)
    // Inventory 7.9.46: the compute limit stage B gives (the pipeline caches still pass 32), to compare what the
    // translator declares against the reference without our budget cutting it.
    host.max_compute_storage_buffers = 128;
#endif
    return host;
}

void WriteFlags(const IR::Program& program, std::ofstream& out) {
    for (const IR::Block* const block : program.blocks) {
        for (const IR::Inst& inst : *block) {
            const u32 raw = inst.Flags<u32>();
            const std::string name{IR::NameOf(inst.GetOpcode())};
            const bool image = name.starts_with("Image") || name.starts_with("Bound") || name.starts_with("Bindless");
            if (raw == 0 && !image) continue;
            // The key is the pointer IR::DumpProgram prints in brackets.
            char key[32];
            std::snprintf(key, sizeof key, "%016llx", static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(&inst)));
            out << key;
            if (!image) {
                out << " flags=" << std::hex << raw << std::dec << '\n';
                continue;
            }
            // The descriptor index depends on the order the descriptors were found: print what it names instead.
            const IR::TextureInstInfo info{.raw = raw};
            out << " type=" << static_cast<int>(info.type.Value()) << " depth=" << info.is_depth.Value()
                << " bias=" << info.has_bias.Value() << " clamp=" << info.has_lod_clamp.Value()
                << " gc=" << info.gather_component.Value() << " nd=" << info.num_derivatives.Value()
                << " fmt=" << static_cast<int>(info.image_format.Value()) << " int=" << info.is_integer.Value();
            const bool storage = name.find("Read") != std::string::npos || name.find("Write") != std::string::npos ||
                                 name.find("Atomic") != std::string::npos;
            const auto& textures = program.info.texture_descriptors;
            if (!storage && info.type != Shader::TextureType::Buffer && info.descriptor_index < textures.size()) {
                const auto& desc = textures[info.descriptor_index];
                out << " desc=" << desc.cbuf_index << ':' << desc.cbuf_offset << "<<" << desc.shift_left << "/t"
                    << static_cast<int>(desc.type) << 'd' << desc.is_depth << 'c' << desc.count;
            } else {
                out << " idx=" << info.descriptor_index.Value();
            }
            out << '\n';
        }
    }
}

void WriteInfo(const IR::Program& program, const FixtureEnv& env, std::ofstream& out) {
    const auto& info = program.info;
    for (const auto& c : info.constant_buffer_descriptors) out << "cbuf " << c.index << " count " << c.count << '\n';
    for (const auto& s : info.storage_buffers_descriptors) {
        // Inventory 7.9.42: the entry of a pointer table, on both sides (~0U, printed 4294967295, is a direct pointer).
        out << "ssbo " << s.cbuf_index << ':' << s.cbuf_offset << " count " << s.count << " written " << s.is_written
            << " indirect " << s.indirect_offset << '\n';
    }
    for (const auto& t : info.texture_buffer_descriptors) {
        out << "texbuf " << t.cbuf_index << ':' << t.cbuf_offset << " secondary " << t.has_secondary << " count " << t.count << '\n';
    }
    for (const auto& t : info.image_buffer_descriptors) {
        out << "imgbuf " << t.cbuf_index << ':' << t.cbuf_offset << " format " << static_cast<int>(t.format) << " count "
            << t.count << '\n';
    }
    for (const auto& t : info.texture_descriptors) {
        out << "tex type " << static_cast<int>(t.type) << " depth " << t.is_depth << " ms " << t.is_multisample << " int "
            << t.is_integer << ' ' << t.cbuf_index << ':' << t.cbuf_offset << " shl " << t.shift_left << " secondary "
            << t.has_secondary << ' ' << t.secondary_cbuf_index << ':' << t.secondary_cbuf_offset << " count " << t.count
#ifdef REF
            << " per_draw_handle " << (t.handle_program != ~0U)
#else
            << " per_draw_handle " << (t.index_program != ~0U) << " buffer_table " << t.buffer_source.enabled
#endif
            << '\n';
    }
    for (const auto& t : info.image_descriptors) {
        out << "img type " << static_cast<int>(t.type) << " format " << static_cast<int>(t.format) << " written "
            << t.is_written << " read " << t.is_read << ' ' << t.cbuf_index << ':' << t.cbuf_offset << " count " << t.count
            << '\n';
    }
    for (const u64 key : env.missing) out << "missing_cbuf " << (key >> 32) << ":0x" << std::hex << static_cast<u32>(key) << std::dec << '\n';
}

Shader::Stage StageOf(const std::string& name, const DumpEnv& dump) {
    if (dump.stage) return static_cast<Shader::Stage>(*dump.stage);
    if (name.ends_with("_cs.ash")) return Shader::Stage::Compute;
    throw std::logic_error("the environment has no stage (dumped before S15.60)");
}
} // Anonymous namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s <out dir> <program.ash>...\n", argv[0]);
        return 2;
    }
    const std::filesystem::path out{argv[1]};
    std::filesystem::create_directories(out);
    for (int i = 2; i < argc; ++i) {
        const std::filesystem::path path{argv[i]};
        const std::string stem = path.stem().string();
        std::ofstream info(out / (stem + ".info"));
        try {
            std::ifstream env_file(std::filesystem::path{path}.replace_extension(".env"), std::ios::binary);
            if (!env_file) throw std::logic_error("no .env beside the program");
            const std::string text{std::istreambuf_iterator<char>{env_file}, {}};
            const auto parsed = VideoCommon::ShaderDumpEnv::Parse(text);
            if (!parsed.env) throw std::logic_error("env: " + parsed.error);
            const DumpEnv& dump = *parsed.env;
            const Shader::Stage stage = StageOf(path.filename().string(), dump);
            // The .ash starts at the environment's initial offset; trailing zero padding goes, the address map stays.
            std::ifstream file(path, std::ios::binary | std::ios::ate);
            const u32 start = dump.initial_offset;
            std::vector<u64> code(start / 8 + static_cast<size_t>(file.tellg()) / 8);
            file.seekg(0);
            file.read(reinterpret_cast<char*>(code.data() + start / 8), static_cast<std::streamsize>((code.size() - start / 8) * 8));
            while (code.size() > start / 8 && code.back() == 0 && !Shader::Ampere::HasNativeAddressMap(code)) code.pop_back();
            FixtureEnv env{code, dump, stage};
            // Graphics programs start past their header, as CreateGraphicsPipeline does; compute at the start address.
            const u32 cfg_start = dump.start_address +
                                  (stage == Shader::Stage::Compute ? 0U : static_cast<u32>(sizeof(Shader::ProgramHeader)));
            Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
            Shader::ObjectPool<IR::Inst> inst_pool;
            Shader::ObjectPool<IR::Block> block_pool;
            Shader::Maxwell::Flow::CFG cfg{env, flow_pool, cfg_start};
            auto program = Shader::Maxwell::TranslateProgram(inst_pool, block_pool, env, cfg, DesktopHost());
            std::ofstream(out / (stem + ".ir")) << IR::DumpProgram(program);
            std::ofstream flags(out / (stem + ".flags"));
            WriteFlags(program, flags);
            info << "stage " << static_cast<int>(stage) << '\n';
            WriteInfo(program, env, info);
            std::printf("%s OK\n", stem.c_str());
        } catch (const std::exception& error) {
            info << "FAIL " << error.what() << '\n';
            std::printf("%s FAIL %s\n", stem.c_str(), error.what());
        }
    }
}
