// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <array>
#include <bit>
#include <climits>

#include <boost/container/static_vector.hpp>

#include <fmt/ranges.h>

#include "common/common_types.h"
#include "common/div_ceil.h"
#include "shader_recompiler/backend/spirv/emit_spirv.h"
#include "shader_recompiler/backend/spirv/spirv_emit_context.h"
#include "shader_recompiler/backend/nvn_storage_descriptor.h"

namespace Shader::Backend::SPIRV {
namespace {
enum class Operation {
    Increment,
    Decrement,
    FPAdd,
    FPMin,
    FPMax,
};

Id ImageType(EmitContext& ctx, const TextureDescriptor& desc) {
    const spv::ImageFormat format{spv::ImageFormat::Unknown};
    const Id type{desc.is_integer ? ctx.U32[1] : ctx.F32[1]};
    const bool depth{desc.is_depth};
    const bool ms{desc.is_multisample};
    switch (desc.type) {
    case TextureType::Color1D:
        return ctx.TypeImage(type, spv::Dim::Dim1D, depth, false, false, 1, format);
    case TextureType::ColorArray1D:
        return ctx.TypeImage(type, spv::Dim::Dim1D, depth, true, false, 1, format);
    case TextureType::Color2D:
    case TextureType::Color2DRect:
        return ctx.TypeImage(type, spv::Dim::Dim2D, depth, false, ms, 1, format);
    case TextureType::ColorArray2D:
        return ctx.TypeImage(type, spv::Dim::Dim2D, depth, true, ms, 1, format);
    case TextureType::Color3D:
        return ctx.TypeImage(type, spv::Dim::Dim3D, depth, false, false, 1, format);
    case TextureType::ColorCube:
        return ctx.TypeImage(type, spv::Dim::Cube, depth, false, false, 1, format);
    case TextureType::ColorArrayCube:
        return ctx.TypeImage(type, spv::Dim::Cube, depth, true, false, 1, format);
    case TextureType::Buffer:
        break;
    }
    throw InvalidArgument("Invalid texture type {}", desc.type);
}

spv::ImageFormat GetImageFormat(ImageFormat format) {
    switch (format) {
    case ImageFormat::Typeless:
        return spv::ImageFormat::Unknown;
    case ImageFormat::R8_UINT:
        return spv::ImageFormat::R8ui;
    case ImageFormat::R8_SINT:
        return spv::ImageFormat::R8i;
    case ImageFormat::R16_UINT:
        return spv::ImageFormat::R16ui;
    case ImageFormat::R16_SINT:
        return spv::ImageFormat::R16i;
    case ImageFormat::R32_UINT:
        return spv::ImageFormat::R32ui;
    case ImageFormat::R32G32_UINT:
        return spv::ImageFormat::Rg32ui;
    case ImageFormat::R32G32B32A32_UINT:
        return spv::ImageFormat::Rgba32ui;
    case ImageFormat::R64_UINT:
        return spv::ImageFormat::R64ui;
    }
    throw InvalidArgument("Invalid image format {}", format);
}

Id ImageType(EmitContext& ctx, const ImageDescriptor& desc, Id sampled_type) {
    const spv::ImageFormat format{GetImageFormat(desc.format)};
    switch (desc.type) {
    case TextureType::Color1D:
        return ctx.TypeImage(sampled_type, spv::Dim::Dim1D, false, false, false, 2, format);
    case TextureType::ColorArray1D:
        return ctx.TypeImage(sampled_type, spv::Dim::Dim1D, false, true, false, 2, format);
    case TextureType::Color2D:
        return ctx.TypeImage(sampled_type, spv::Dim::Dim2D, false, false, false, 2, format);
    case TextureType::ColorArray2D:
        return ctx.TypeImage(sampled_type, spv::Dim::Dim2D, false, true, false, 2, format);
    case TextureType::Color3D:
        return ctx.TypeImage(sampled_type, spv::Dim::Dim3D, false, false, false, 2, format);
    case TextureType::Buffer:
        throw NotImplementedException("Image buffer");
    default:
        break;
    }
    throw InvalidArgument("Invalid texture type {}", desc.type);
}

Id DefineVariable(EmitContext& ctx, Id type, std::optional<spv::BuiltIn> builtin,
                  spv::StorageClass storage_class, std::optional<Id> initializer = std::nullopt) {
    const Id pointer_type{ctx.TypePointer(storage_class, type)};
    const Id id{ctx.AddGlobalVariable(pointer_type, storage_class, initializer)};
    if (builtin) {
        ctx.Decorate(id, spv::Decoration::BuiltIn, *builtin);
    }
    ctx.interfaces.push_back(id);
    return id;
}

u32 NumVertices(InputTopology input_topology) {
    switch (input_topology) {
    case InputTopology::Points:
        return 1;
    case InputTopology::Lines:
        return 2;
    case InputTopology::LinesAdjacency:
        return 4;
    case InputTopology::Triangles:
        return 3;
    case InputTopology::TrianglesAdjacency:
        return 6;
    }
    throw InvalidArgument("Invalid input topology {}", input_topology);
}

Id DefineInput(EmitContext& ctx, Id type, bool per_invocation,
               std::optional<spv::BuiltIn> builtin = std::nullopt) {
    switch (ctx.stage) {
    case Stage::TessellationControl:
    case Stage::TessellationEval:
        if (per_invocation) {
            type = ctx.TypeArray(type, ctx.Const(32u));
        }
        break;
    case Stage::Geometry:
        if (per_invocation) {
            const u32 num_vertices{NumVertices(ctx.runtime_info.input_topology)};
            type = ctx.TypeArray(type, ctx.Const(num_vertices));
        }
        break;
    default:
        break;
    }
    return DefineVariable(ctx, type, builtin, spv::StorageClass::Input);
}

Id DefineOutput(EmitContext& ctx, Id type, std::optional<u32> invocations,
                std::optional<spv::BuiltIn> builtin = std::nullopt,
                std::optional<Id> initializer = std::nullopt) {
    if (invocations && ctx.stage == Stage::TessellationControl) {
        type = ctx.TypeArray(type, ctx.Const(*invocations));
    }
    return DefineVariable(ctx, type, builtin, spv::StorageClass::Output, initializer);
}

void DefineGenericOutput(EmitContext& ctx, size_t index, std::optional<u32> invocations) {
    static constexpr std::string_view swizzle{"xyzw"};
    const size_t base_attr_index{static_cast<size_t>(IR::Attribute::Generic0X) + index * 4};
    u32 element{0};
    while (element < 4) {
        const u32 remainder{4 - element};
        const TransformFeedbackVarying* xfb_varying{};
        const size_t xfb_varying_index{base_attr_index + element};
        if (xfb_varying_index < ctx.runtime_info.xfb_count) {
            xfb_varying = &ctx.runtime_info.xfb_varyings[xfb_varying_index];
            xfb_varying = xfb_varying->components > 0 ? xfb_varying : nullptr;
        }
        const u32 num_components{xfb_varying ? xfb_varying->components : remainder};

        const Id id{DefineOutput(ctx, ctx.F32[num_components], invocations)};
        ctx.Decorate(id, spv::Decoration::Location, static_cast<u32>(index));
        if (element > 0) {
            ctx.Decorate(id, spv::Decoration::Component, element);
        }
        if (xfb_varying) {
            ctx.Decorate(id, spv::Decoration::XfbBuffer, xfb_varying->buffer);
            ctx.Decorate(id, spv::Decoration::XfbStride, xfb_varying->stride);
            ctx.Decorate(id, spv::Decoration::Offset, xfb_varying->offset);
            if (ctx.stage == Stage::Geometry && xfb_varying->stream != 0) {
                ctx.Decorate(id, spv::Decoration::Stream, xfb_varying->stream);
            }
        }
        if (num_components < 4 || element > 0) {
            const std::string_view subswizzle{swizzle.substr(element, num_components)};
            ctx.Name(id, fmt::format("out_attr{}_{}", index, subswizzle));
        } else {
            ctx.Name(id, fmt::format("out_attr{}", index));
        }
        const GenericElementInfo info{
            .id = id,
            .first_element = element,
            .num_components = num_components,
        };
        std::fill_n(ctx.output_generics[index].begin() + element, num_components, info);
        element += num_components;
    }
}

Id GetAttributeType(EmitContext& ctx, AttributeType type) {
    switch (type) {
    case AttributeType::Float:
        return ctx.F32[4];
    case AttributeType::SignedInt:
        return ctx.TypeVector(ctx.TypeInt(32, true), 4);
    case AttributeType::UnsignedInt:
        return ctx.U32[4];
    case AttributeType::SignedScaled:
        return ctx.profile.support_scaled_attributes ? ctx.F32[4]
                                                     : ctx.TypeVector(ctx.TypeInt(32, true), 4);
    case AttributeType::UnsignedScaled:
        return ctx.profile.support_scaled_attributes ? ctx.F32[4] : ctx.U32[4];
    case AttributeType::Disabled:
        break;
    }
    throw InvalidArgument("Invalid attribute type {}", type);
}

InputGenericInfo GetAttributeInfo(EmitContext& ctx, AttributeType type, Id id) {
    switch (type) {
    case AttributeType::Float:
        return InputGenericInfo{id, ctx.input_f32, ctx.F32[1], InputGenericLoadOp::None};
    case AttributeType::UnsignedInt:
        return InputGenericInfo{id, ctx.input_u32, ctx.U32[1], InputGenericLoadOp::Bitcast};
    case AttributeType::SignedInt:
        return InputGenericInfo{id, ctx.input_s32, ctx.TypeInt(32, true),
                                InputGenericLoadOp::Bitcast};
    case AttributeType::SignedScaled:
        return ctx.profile.support_scaled_attributes
                   ? InputGenericInfo{id, ctx.input_f32, ctx.F32[1], InputGenericLoadOp::None}
                   : InputGenericInfo{id, ctx.input_s32, ctx.TypeInt(32, true),
                                      InputGenericLoadOp::SToF};
    case AttributeType::UnsignedScaled:
        return ctx.profile.support_scaled_attributes
                   ? InputGenericInfo{id, ctx.input_f32, ctx.F32[1], InputGenericLoadOp::None}
                   : InputGenericInfo{id, ctx.input_u32, ctx.U32[1], InputGenericLoadOp::UToF};
    case AttributeType::Disabled:
        return InputGenericInfo{};
    }
    throw InvalidArgument("Invalid attribute type {}", type);
}

std::string_view StageName(Stage stage) {
    switch (stage) {
    case Stage::VertexA:
        return "vs_a";
    case Stage::VertexB:
        return "vs";
    case Stage::TessellationControl:
        return "tcs";
    case Stage::TessellationEval:
        return "tes";
    case Stage::Geometry:
        return "gs";
    case Stage::Fragment:
        return "fs";
    case Stage::Compute:
        return "cs";
    case Stage::Task:
        return "ts";
    case Stage::Mesh:
        return "ms"; // the names of the reference (S15.58 item 1: the step 2 stub threw here for every real program)
    }
    throw InvalidArgument("Invalid stage {}", stage);
}

template <typename... Args>
void Name(EmitContext& ctx, Id object, std::string_view format_str, Args&&... args) {
    ctx.Name(object, fmt::format(fmt::runtime(format_str), StageName(ctx.stage),
                                 std::forward<Args>(args)...)
                         .c_str());
}

void DefineConstBuffers(EmitContext& ctx, const Info& info, Id UniformDefinitions::*member_type,
                        u32 binding, Id type, char type_char, u32 element_size) {
    const Id array_type{ctx.TypeArray(type, ctx.Const(65536U / element_size))};
    ctx.Decorate(array_type, spv::Decoration::ArrayStride, element_size);

    const Id struct_type{ctx.TypeStruct(array_type)};
    Name(ctx, struct_type, "{}_cbuf_block_{}{}", ctx.stage, type_char, element_size * CHAR_BIT);
    ctx.Decorate(struct_type, spv::Decoration::Block);
    ctx.MemberName(struct_type, 0, "data");
    ctx.MemberDecorate(struct_type, 0, spv::Decoration::Offset, 0U);

    const Id struct_pointer_type{ctx.TypePointer(spv::StorageClass::Uniform, struct_type)};
    const Id uniform_type{ctx.TypePointer(spv::StorageClass::Uniform, type)};
    ctx.uniform_types.*member_type = uniform_type;

    for (const ConstantBufferDescriptor& desc : info.constant_buffer_descriptors) {
        const Id id{ctx.AddGlobalVariable(struct_pointer_type, spv::StorageClass::Uniform)};
        ctx.Decorate(id, spv::Decoration::Binding, binding);
        ctx.Decorate(id, spv::Decoration::DescriptorSet, 0U);
        ctx.Name(id, fmt::format("c{}", desc.index));
        for (size_t i = 0; i < desc.count; ++i) {
            ctx.cbufs[desc.index + i].*member_type = id;
        }
        if (ctx.profile.supported_spirv >= 0x00010400) {
            ctx.interfaces.push_back(id);
        }
        binding += desc.count;
    }
}

void DefineSsbos(EmitContext& ctx, StorageTypeDefinition& type_def,
                 Id StorageDefinitions::*member_type, const Info& info, u32 binding, Id type,
                 u32 stride) {
    const Id array_type{ctx.TypeRuntimeArray(type)};
    ctx.Decorate(array_type, spv::Decoration::ArrayStride, stride);

    const Id struct_type{ctx.TypeStruct(array_type)};
    ctx.Decorate(struct_type, spv::Decoration::Block);
    ctx.MemberDecorate(struct_type, 0, spv::Decoration::Offset, 0U);
    if (info.requires_coherent_global_memory) {
        ctx.MemberDecorate(struct_type, 0, spv::Decoration::Coherent);
    }

    const Id struct_pointer{ctx.TypePointer(spv::StorageClass::StorageBuffer, struct_type)};
    type_def.array = struct_pointer;
    type_def.element = ctx.TypePointer(spv::StorageClass::StorageBuffer, type);

    u32 index{};
    for (const StorageBufferDescriptor& desc : info.storage_buffers_descriptors) {
        const Id id{ctx.AddGlobalVariable(struct_pointer, spv::StorageClass::StorageBuffer)};
        ctx.Decorate(id, spv::Decoration::Binding, binding);
        ctx.Decorate(id, spv::Decoration::DescriptorSet, 0U);
        ctx.Name(id, fmt::format("ssbo{}", index));
        if (ctx.profile.supported_spirv >= 0x00010400) {
            ctx.interfaces.push_back(id);
        }
        for (size_t i = 0; i < desc.count; ++i) {
            ctx.ssbos[index + i].*member_type = id;
        }
        index += desc.count;
        binding += desc.count;
    }
    for (u32 slot = 0; slot < info.dynamic_storage_pool_size; ++slot) {
        const Id id{ctx.AddGlobalVariable(struct_pointer, spv::StorageClass::StorageBuffer)};
        ctx.Decorate(id, spv::Decoration::Binding, binding);
        ctx.Decorate(id, spv::Decoration::DescriptorSet, 0U);
        ctx.Name(id, fmt::format("ssbo_pool{}", slot));
        if (ctx.profile.supported_spirv >= 0x00010400) {
            ctx.interfaces.push_back(id);
        }
        ctx.ssbos[index].*member_type = id;
        ++index;
        ++binding;
    }
}

Id CasFunction(EmitContext& ctx, Operation operation, Id value_type) {
    const Id func_type{ctx.TypeFunction(value_type, value_type, value_type)};
    const Id func{ctx.OpFunction(value_type, spv::FunctionControlMask::MaskNone, func_type)};
    const Id op_a{ctx.OpFunctionParameter(value_type)};
    const Id op_b{ctx.OpFunctionParameter(value_type)};
    ctx.AddLabel();
    Id result{};
    switch (operation) {
    case Operation::Increment: {
        const Id pred{ctx.OpUGreaterThanEqual(ctx.U1, op_a, op_b)};
        const Id incr{ctx.OpIAdd(value_type, op_a, ctx.Constant(value_type, 1))};
        result = ctx.OpSelect(value_type, pred, ctx.u32_zero_value, incr);
        break;
    }
    case Operation::Decrement: {
        const Id lhs{ctx.OpIEqual(ctx.U1, op_a, ctx.Constant(value_type, 0u))};
        const Id rhs{ctx.OpUGreaterThan(ctx.U1, op_a, op_b)};
        const Id pred{ctx.OpLogicalOr(ctx.U1, lhs, rhs)};
        const Id decr{ctx.OpISub(value_type, op_a, ctx.Constant(value_type, 1))};
        result = ctx.OpSelect(value_type, pred, op_b, decr);
        break;
    }
    case Operation::FPAdd:
        result = ctx.OpFAdd(value_type, op_a, op_b);
        break;
    case Operation::FPMin:
        result = ctx.OpNMin(value_type, op_a, op_b);
        break;
    case Operation::FPMax:
        result = ctx.OpNMax(value_type, op_a, op_b);
        break;
    default:
        ctx.Degrade(Degradation::UnknownCase);
        break;
    }
    ctx.OpReturnValue(result);
    ctx.OpFunctionEnd();
    return func;
}

/// A compare-exchange loop on the 32-bit word at `word_pointer`; `make_desired` turns the expected word into the word
/// to store. The word the next exchange expects is the one the previous exchange returned, carried in `expected_var`
/// (a Function variable of U32 declared in the function's first block): memory is read once, before the loop. A plain
/// load inside the loop may be served from a cache the atomics do not invalidate (AMD's scalar cache, for an address
/// uniform across the wave); the exchange then never matches and the loop never ends (a GPU hang, then the device is
/// lost). Emitted from the current block; returns the word the successful exchange found, in the merge block.
template <typename MakeDesired>
Id EmitCasLoopBody(EmitContext& ctx, Id expected_var, Id word_pointer, Id scope_id, MakeDesired&& make_desired) {
    const Id loop_header{ctx.OpLabel()};
    const Id continue_block{ctx.OpLabel()};
    const Id merge_block{ctx.OpLabel()};
    ctx.OpStore(expected_var, ctx.OpLoad(ctx.U32[1], word_pointer));
    ctx.OpBranch(loop_header);
    ctx.AddLabel(loop_header);
    ctx.OpLoopMerge(merge_block, continue_block, spv::LoopControlMask::MaskNone);
    ctx.OpBranch(continue_block);

    ctx.AddLabel(continue_block);
    const Id expected{ctx.OpLoad(ctx.U32[1], expected_var)};
    const Id desired{make_desired(expected)};
    const Id zero{ctx.u32_zero_value};
    const Id actual{ctx.OpAtomicCompareExchange(ctx.U32[1], word_pointer, scope_id, zero, zero, desired, expected)};
    ctx.OpStore(expected_var, actual);
    ctx.OpBranchConditional(ctx.OpIEqual(ctx.U1, actual, expected), merge_block, loop_header);

    ctx.AddLabel(merge_block);
    return actual;
}

Id AddCasExpectedVariable(EmitContext& ctx) {
    return ctx.AddLocalVariable(ctx.TypePointer(spv::StorageClass::Function, ctx.U32[1]),
                                spv::StorageClass::Function);
}

/// `value_type` is what the operation computes on; the word in memory is always U32 (the storage and shared word
/// pointers are U32), reinterpreted: unpacked for F32x2 (two halves), bitcast otherwise.
Id CasLoop(EmitContext& ctx, Operation operation, Id array_pointer, Id element_pointer,
           Id value_type, [[maybe_unused]] Id memory_type, spv::Scope scope) {
    const bool is_shared{scope == spv::Scope::Workgroup};
    const bool is_struct{!is_shared || ctx.uses_explicit_workgroup_layout};
    const Id cas_func{CasFunction(ctx, operation, value_type)};
    const Id zero{ctx.u32_zero_value};
    const Id scope_id{ctx.Const(static_cast<u32>(scope))};

    const Id func_type{is_shared
                           ? ctx.TypeFunction(value_type, ctx.U32[1], value_type)
                           : ctx.TypeFunction(value_type, ctx.U32[1], value_type, array_pointer)};

    const Id func{ctx.OpFunction(value_type, spv::FunctionControlMask::MaskNone, func_type)};
    const Id index{ctx.OpFunctionParameter(ctx.U32[1])};
    const Id op_b{ctx.OpFunctionParameter(value_type)};
    const Id base{is_shared ? ctx.shared_memory_u32 : ctx.OpFunctionParameter(array_pointer)};
    ctx.AddLabel();
    const Id expected_var{AddCasExpectedVariable(ctx)};
    const Id word_pointer{is_struct ? ctx.OpAccessChain(element_pointer, base, zero, index)
                                    : ctx.OpAccessChain(element_pointer, base, index)};
    const bool packed_half{value_type.value == ctx.F32[2].value};
    const bool is_u32{value_type.value == ctx.U32[1].value};
    const Id found{EmitCasLoopBody(ctx, expected_var, word_pointer, scope_id, [&](Id expected) {
        if (packed_half) {
            const Id value{ctx.OpUnpackHalf2x16(ctx.F32[2], expected)};
            return ctx.OpPackHalf2x16(ctx.U32[1], ctx.OpFunctionCall(value_type, cas_func, value, op_b));
        }
        const Id value{is_u32 ? expected : ctx.OpBitcast(value_type, expected)};
        const Id result{ctx.OpFunctionCall(value_type, cas_func, value, op_b)};
        return is_u32 ? result : ctx.OpBitcast(ctx.U32[1], result);
    })};
    if (packed_half) {
        ctx.OpReturnValue(ctx.OpUnpackHalf2x16(ctx.F32[2], found));
    } else {
        ctx.OpReturnValue(is_u32 ? found : ctx.OpBitcast(value_type, found));
    }
    ctx.OpFunctionEnd();
    return func;
}

template <typename Desc>
std::string NameOf(Stage stage, const Desc& desc, std::string_view prefix) {
    if (desc.count > 1) {
        return fmt::format("{}_{}{}_{:02x}x{}", StageName(stage), prefix, desc.cbuf_index,
                           desc.cbuf_offset, desc.count);
    } else {
        return fmt::format("{}_{}{}_{:02x}", StageName(stage), prefix, desc.cbuf_index,
                           desc.cbuf_offset);
    }
}

Id DescType(EmitContext& ctx, Id sampled_type, Id pointer_type, u32 count) {
    if (count > 1) {
        const Id array_type{ctx.TypeArray(sampled_type, ctx.Const(count))};
        return ctx.TypePointer(spv::StorageClass::UniformConstant, array_type);
    } else {
        return pointer_type;
    }
}
} // Anonymous namespace

void VectorTypes::Define(Sirit::Module& sirit_ctx, Id base_type, std::string_view name) {
    defs[0] = sirit_ctx.Name(base_type, name);

    std::array<char, 6> def_name;
    for (int i = 1; i < 4; ++i) {
        const std::string_view def_name_view(
            def_name.data(),
            fmt::format_to_n(def_name.data(), def_name.size(), "{}x{}", name, i + 1).size);
        defs[static_cast<size_t>(i)] =
            sirit_ctx.Name(sirit_ctx.TypeVector(base_type, i + 1), def_name_view);
    }
}

EmitContext::EmitContext(const Profile& profile_, const RuntimeInfo& runtime_info_,
                         IR::Program& program, Bindings& bindings)
    : Sirit::Module(profile_.supported_spirv), profile{profile_}, runtime_info{runtime_info_},
      stage{program.stage}, degradations{program.info.degradations},
      texture_rescaling_index{bindings.texture_scaling_index},
      image_rescaling_index{bindings.image_scaling_index} {
    const Info& written{program.info};
    writes_global_memory =
        written.stores_global_memory ||
        std::ranges::any_of(written.storage_buffers_descriptors, [](const auto& desc) { return desc.is_written; }) ||
        std::ranges::any_of(written.dynamic_pointer_arrays, [](const auto& arr) { return arr.is_written; });
    writes_image_memory =
        std::ranges::any_of(written.image_descriptors, [](const auto& desc) { return desc.is_written; }) ||
        std::ranges::any_of(written.image_buffer_descriptors, [](const auto& desc) { return desc.is_written; });
    writes_device_memory = writes_global_memory || writes_image_memory;
    requires_coherent_global_memory = program.info.requires_coherent_global_memory;
    requires_coherent_image_memory = program.info.requires_coherent_image_memory;
    const bool is_unified{profile.unified_descriptor_binding};
    u32& uniform_binding{is_unified ? bindings.unified : bindings.uniform_buffer};
    u32& storage_binding{is_unified ? bindings.unified : bindings.storage_buffer};
    u32& texture_binding{is_unified ? bindings.unified : bindings.texture};
    u32& image_binding{is_unified ? bindings.unified : bindings.image};
    AddCapability(spv::Capability::Shader);
    DefineCommonTypes(program.info);
    DefineCommonConstants();
    DefineInterfaces(program);
    DefineMesh(program);
    DefineLocalMemory(program);
    DefineSharedMemory(program);
    DefineSharedMemoryFunctions(program);
    DefineConstantBuffers(program.info, uniform_binding);
    DefineConstantBufferIndirectFunctions(program.info);
    DefineStorageBuffers(program.info, storage_binding);
    DefineTextureBuffers(program.info, texture_binding);
    DefineImageBuffers(program.info, image_binding);
    DefineTextures(program.info, texture_binding, bindings.texture_scaling_index);
    DefineBindlessTextureHeap(program.info);
    DefineImages(program.info, image_binding, bindings.image_scaling_index);
    DefineAttributeMemAccess(program.info);
    DefineWriteStorageCasLoopFunction(program.info);
    DefineGlobalMemoryFunctions(program.info);
    DefineRescalingInput(program.info);
    DefineRenderArea(program.info);
    DefineOcclFlag();
}

EmitContext::~EmitContext() = default;

Id EmitContext::Def(const IR::Value& value) {
    if (!value.IsImmediate()) {
        return value.InstRecursive()->Definition<Id>();
    }
    switch (value.Type()) {
    case IR::Type::Void:
        // Void instructions are used for optional arguments (e.g. texture offsets)
        // They are not meant to be used in the SPIR-V module
        return Id{};
    case IR::Type::U1:
        return value.U1() ? true_value : false_value;
    case IR::Type::U32:
        return Const(value.U32());
    case IR::Type::U64:
        return Constant(U64, value.U64());
    case IR::Type::F32:
        return Const(value.F32());
    case IR::Type::F64:
        return Constant(F64[1], value.F64());
    default:
        throw NotImplementedException("Immediate type {}", value.Type());
    }
}

Id EmitContext::BitOffset8(const IR::Value& offset) {
    if (offset.IsImmediate()) {
        return Const((offset.U32() % 4) * 8);
    }
    return OpBitwiseAnd(U32[1], OpShiftLeftLogical(U32[1], Def(offset), Const(3u)), Const(24u));
}

Id EmitContext::BitOffset16(const IR::Value& offset) {
    if (offset.IsImmediate()) {
        return Const(((offset.U32() / 2) % 2) * 16);
    }
    return OpBitwiseAnd(U32[1], OpShiftLeftLogical(U32[1], Def(offset), Const(3u)), Const(16u));
}

void EmitContext::DefineCommonTypes(const Info& info) {
    void_id = TypeVoid();

    U1 = Name(TypeBool(), "u1");

    F32.Define(*this, TypeFloat(32), "f32");
    U32.Define(*this, TypeInt(32, false), "u32");
    S32.Define(*this, TypeInt(32, true), "s32");

    private_u32 = Name(TypePointer(spv::StorageClass::Private, U32[1]), "private_u32");

    input_f32 = Name(TypePointer(spv::StorageClass::Input, F32[1]), "input_f32");
    input_u32 = Name(TypePointer(spv::StorageClass::Input, U32[1]), "input_u32");
    input_s32 = Name(TypePointer(spv::StorageClass::Input, TypeInt(32, true)), "input_s32");

    output_f32 = Name(TypePointer(spv::StorageClass::Output, F32[1]), "output_f32");
    output_u32 = Name(TypePointer(spv::StorageClass::Output, U32[1]), "output_u32");

    if (info.uses_int8 && profile.support_int8) {
        AddCapability(spv::Capability::Int8);
        U8 = Name(TypeInt(8, false), "u8");
        S8 = Name(TypeInt(8, true), "s8");
    }
    if (info.uses_int16 && profile.support_int16) {
        AddCapability(spv::Capability::Int16);
        U16 = Name(TypeInt(16, false), "u16");
        S16 = Name(TypeInt(16, true), "s16");
    }
    if (info.uses_int64 && profile.support_int64) {
        AddCapability(spv::Capability::Int64);
        U64 = Name(TypeInt(64, false), "u64");
    }
    if (info.uses_fp16) {
        AddCapability(spv::Capability::Float16);
        F16.Define(*this, TypeFloat(16), "f16");
    }
    if (info.uses_fp64) {
        AddCapability(spv::Capability::Float64);
        F64.Define(*this, TypeFloat(64), "f64");
    }
}

void EmitContext::DefineCommonConstants() {
    true_value = ConstantTrue(U1);
    false_value = ConstantFalse(U1);
    u32_zero_value = Const(0U);
    f32_zero_value = Const(0.0f);
}

void EmitContext::DefineInterfaces(const IR::Program& program) {
    DefineInputs(program);
    DefineOutputs(program);
}

void EmitContext::DefineMesh(const IR::Program& program) {
    if (stage != Stage::Task && stage != Stage::Mesh) {
        return;
    }
    // Workgroup and task payload variables must be in the entry point interface, which SPIR-V allows from 1.4
    // (S15.37, "Alvo de Vulkan": VK_EXT_mesh_shader on Vulkan 1.3).
    if (profile.supported_spirv < 0x00010400) {
        throw NotImplementedException("Task and mesh modules need SPIR-V 1.4, the device offers {:#x}",
                                      profile.supported_spirv);
    }
    AddExtension("SPV_EXT_mesh_shader");
    AddCapability(spv::Capability::MeshShadingEXT);
    mesh_info = program.mesh;
    mesh_threads = program.workgroup_size[0];
    // The task's output region, which its mesh workgroups read as their input region.
    mesh_payload = DefineVariable(*this, TypeArray(U32[1], Const(mesh_info.payload_words)), std::nullopt,
                                  spv::StorageClass::TaskPayloadWorkgroupEXT);
    Name(mesh_payload, "task_payload");
    mesh_payload_u32 = TypePointer(spv::StorageClass::TaskPayloadWorkgroupEXT, U32[1]);
    if (stage == Stage::Task) {
        return;
    }
    // Output attribute region: groups of 32 vertices, then groups of 32 primitives, one 32-word line per attribute,
    // with every line the headers name (the canonical layout; P1 prunes outputs and copies, never lines). The map
    // region keeps one map byte per word (P4: the 8-bit form waits for a measure).
    const u32 vertex_lines{static_cast<u32>(mesh_info.vertex_lines.size())};
    const u32 primitive_lines{static_cast<u32>(mesh_info.primitive_lines.size())};
    mesh_primitive_base = Common::DivCeil(mesh_info.max_vertices, 32U) * vertex_lines * 32;
    mesh_attribute_words = (std::max)(
        mesh_primitive_base + Common::DivCeil(mesh_info.max_primitives, 32U) * primitive_lines * 32, 1U);
    mesh_map_bytes = 4 + mesh_info.PrimitiveVertices() * mesh_info.max_primitives;
    mesh_shared_u32 = TypePointer(spv::StorageClass::Workgroup, U32[1]);
    mesh_attributes = DefineVariable(*this, TypeArray(U32[1], Const(mesh_attribute_words)), std::nullopt,
                                     spv::StorageClass::Workgroup);
    Name(mesh_attributes, "isbe_attributes");
    mesh_map = DefineVariable(*this, TypeArray(U32[1], Const(mesh_map_bytes)), std::nullopt,
                              spv::StorageClass::Workgroup);
    Name(mesh_map, "isbe_map");
    mesh_primitive_count = DefineVariable(*this, U32[1], std::nullopt, spv::StorageClass::Workgroup);
    Name(mesh_primitive_count, "isbe_primitive_count");

    const Id vertex_count{Const(mesh_info.max_vertices)};
    const Id primitive_count{Const(mesh_info.max_primitives)};
    const u32 primitive_vertices{mesh_info.PrimitiveVertices()};
    mesh_primitive_indices = DefineVariable(*this, TypeArray(U32[primitive_vertices], primitive_count),
                                            primitive_vertices == 1   ? spv::BuiltIn::PrimitivePointIndicesEXT
                                            : primitive_vertices == 2 ? spv::BuiltIn::PrimitiveLineIndicesEXT
                                                                      : spv::BuiltIn::PrimitiveTriangleIndicesEXT,
                                            spv::StorageClass::Output);
    if (primitive_vertices == 1) {
        mesh_point_size = DefineVariable(*this, TypeArray(F32[1], vertex_count), spv::BuiltIn::PointSize,
                                         spv::StorageClass::Output);
        ++mesh_vertex_locations;
    }
    // P1 (S15.44, with S15-B5 and S15-D19 in S15.48): what the consumer cannot see is neither declared nor copied.
    // Kept: the generics the fragment reads, the builtins the rasterizer consumes (position, point size, layer,
    // viewport) and the builtins the fragment reads (PrimitiveId, per primitive).
    const VaryingState& consumer{runtime_info.mesh_consumer_loads};
    std::array<Id, IR::NUM_GENERICS> generics[2]{};
    Id primitive_layer{}, primitive_viewport{}, primitive_id_output{};
    const auto per_primitive_builtin = [&](Id& variable, spv::BuiltIn builtin) {
        if (!Sirit::ValidId(variable)) {
            variable = DefineVariable(*this, TypeArray(U32[1], primitive_count), builtin, spv::StorageClass::Output);
            Decorate(variable, spv::Decoration::PerPrimitiveEXT);
            ++mesh_primitive_locations;
        }
        return MeshLineTarget{variable, ~0U, false};
    };
    const auto target = [&](u32 line, bool per_primitive) -> MeshLineTarget {
        const IR::Attribute attribute{line};
        if (IR::IsGeneric(attribute)) {
            if (!consumer[attribute]) {
                return {};
            }
            const u32 index{IR::GenericAttributeIndex(attribute)};
            Id& variable{generics[per_primitive][index]};
            if (!Sirit::ValidId(variable)) {
                variable = DefineVariable(*this, TypeArray(F32[4], per_primitive ? primitive_count : vertex_count),
                                          std::nullopt, spv::StorageClass::Output);
                Decorate(variable, spv::Decoration::Location, index);
                if (per_primitive) {
                    Decorate(variable, spv::Decoration::PerPrimitiveEXT);
                }
                ++(per_primitive ? mesh_primitive_locations : mesh_vertex_locations);
            }
            return {variable, IR::GenericAttributeElement(attribute), true};
        }
        // The translation refused every other system value (AddMeshLines), so each one here has a target.
        if (per_primitive) {
            switch (attribute) {
            case IR::Attribute::PrimitiveId:
                if (!consumer[attribute]) {
                    return {};
                }
                return per_primitive_builtin(primitive_id_output, spv::BuiltIn::PrimitiveId);
            case IR::Attribute::Layer:
                return per_primitive_builtin(primitive_layer, spv::BuiltIn::Layer);
            case IR::Attribute::ViewportIndex:
                return per_primitive_builtin(primitive_viewport, spv::BuiltIn::ViewportIndex);
            case IR::Attribute::PointSize:
            case IR::Attribute::PositionX:
            case IR::Attribute::PositionY:
            case IR::Attribute::PositionZ:
            case IR::Attribute::PositionW:
                return {}; // S15-D23: kept in the layout, no per-primitive output
            default:
                break;
            }
        } else {
            switch (attribute) {
            case IR::Attribute::PositionX:
            case IR::Attribute::PositionY:
            case IR::Attribute::PositionZ:
            case IR::Attribute::PositionW:
                if (!Sirit::ValidId(output_position)) {
                    output_position = DefineVariable(*this, TypeArray(F32[4], vertex_count), spv::BuiltIn::Position,
                                                     spv::StorageClass::Output);
                    ++mesh_vertex_locations;
                }
                return {output_position,
                        static_cast<u32>(attribute) - static_cast<u32>(IR::Attribute::PositionX), true};
            case IR::Attribute::PointSize:
                if (!Sirit::ValidId(mesh_point_size)) {
                    mesh_point_size = DefineVariable(*this, TypeArray(F32[1], vertex_count), spv::BuiltIn::PointSize,
                                                     spv::StorageClass::Output);
                    ++mesh_vertex_locations;
                }
                return {mesh_point_size, ~0U, true};
            case IR::Attribute::PrimitiveId:
            case IR::Attribute::Layer:
            case IR::Attribute::ViewportIndex:
                return {}; // S15-D23: kept in the layout, no per-vertex output
            default:
                break;
            }
        }
        throw LogicError("Mesh {} line {} has no output", per_primitive ? "primitive" : "vertex", attribute);
    };
    for (const u32 line : mesh_info.vertex_lines) {
        mesh_vertex_targets.push_back(target(line, false));
    }
    for (const u32 line : mesh_info.primitive_lines) {
        mesh_primitive_targets.push_back(target(line, true));
    }
}

void EmitContext::DefineLocalMemory(const IR::Program& program) {
    if (program.local_memory_size == 0) {
        return;
    }
    const u32 num_elements{Common::DivCeil(program.local_memory_size, 4U)};
    const Id element_type{TypeStruct(U32[1])};
    const Id type{TypeArray(element_type, Const(num_elements))};
    const Id pointer{TypePointer(spv::StorageClass::Private, type)};
    local_memory = AddGlobalVariable(pointer, spv::StorageClass::Private);
    if (profile.supported_spirv >= 0x00010400) {
        interfaces.push_back(local_memory);
    }
}

void EmitContext::DefineSharedMemory(const IR::Program& program) {
    uses_explicit_workgroup_layout =
        profile.support_explicit_workgroup_layout &&
        (!program.info.uses_int8 || profile.support_workgroup_layout_8bit_access) &&
        (!program.info.uses_int16 || profile.support_workgroup_layout_16bit_access);
    if (program.shared_memory_size == 0) {
        return;
    }
    const auto make{[&](Id element_type, u32 element_size) {
        const u32 num_elements{Common::DivCeil(program.shared_memory_size, element_size)};
        const Id array_type{TypeArray(element_type, Const(num_elements))};
        Decorate(array_type, spv::Decoration::ArrayStride, element_size);

        const Id struct_type{TypeStruct(array_type)};
        MemberDecorate(struct_type, 0U, spv::Decoration::Offset, 0U);
        Decorate(struct_type, spv::Decoration::Block);

        const Id pointer{TypePointer(spv::StorageClass::Workgroup, struct_type)};
        const Id element_pointer{TypePointer(spv::StorageClass::Workgroup, element_type)};
        const Id variable{AddGlobalVariable(pointer, spv::StorageClass::Workgroup)};
        Decorate(variable, spv::Decoration::Aliased);
        interfaces.push_back(variable);

        return std::make_tuple(variable, element_pointer, pointer);
    }};
    if (uses_explicit_workgroup_layout) {
        AddExtension("SPV_KHR_workgroup_memory_explicit_layout");
        AddCapability(spv::Capability::WorkgroupMemoryExplicitLayoutKHR);
        if (program.info.uses_int8 && profile.support_int8) {
            AddCapability(spv::Capability::WorkgroupMemoryExplicitLayout8BitAccessKHR);
            std::tie(shared_memory_u8, shared_u8, std::ignore) = make(U8, 1);
        }
        if (program.info.uses_int16 && profile.support_int16) {
            AddCapability(spv::Capability::WorkgroupMemoryExplicitLayout16BitAccessKHR);
            std::tie(shared_memory_u16, shared_u16, std::ignore) = make(U16, 2);
        }
        if (program.info.uses_int64 && profile.support_int64) {
            std::tie(shared_memory_u64, shared_u64, std::ignore) = make(U64, 8);
        }
        std::tie(shared_memory_u32, shared_u32, shared_memory_u32_type) = make(U32[1], 4);
        std::tie(shared_memory_u32x2, shared_u32x2, std::ignore) = make(U32[2], 8);
        std::tie(shared_memory_u32x4, shared_u32x4, std::ignore) = make(U32[4], 16);
        return;
    }
    const u32 num_elements{Common::DivCeil(program.shared_memory_size, 4U)};
    const Id type{TypeArray(U32[1], Const(num_elements))};
    shared_memory_u32_type = TypePointer(spv::StorageClass::Workgroup, type);

    shared_u32 = TypePointer(spv::StorageClass::Workgroup, U32[1]);
    shared_memory_u32 = AddGlobalVariable(shared_memory_u32_type, spv::StorageClass::Workgroup);
    interfaces.push_back(shared_memory_u32);

    const Id func_type{TypeFunction(void_id, U32[1], U32[1])};
    const auto make_function{[&](u32 mask, u32 size) {
        const Id func{OpFunction(void_id, spv::FunctionControlMask::MaskNone, func_type)};
        const Id offset{OpFunctionParameter(U32[1])};
        const Id insert_value{OpFunctionParameter(U32[1])};
        AddLabel();
        const Id expected_var{AddCasExpectedVariable(*this)};
        const Id word_offset{OpShiftRightArithmetic(U32[1], offset, Const(2U))};
        const Id shift_offset{OpShiftLeftLogical(U32[1], offset, Const(3U))};
        const Id bit_offset{OpBitwiseAnd(U32[1], shift_offset, Const(mask))};
        const Id count{Const(size)};
        const Id word_pointer{OpAccessChain(shared_u32, shared_memory_u32, word_offset)};
        EmitCasLoopBody(*this, expected_var, word_pointer, Const(1U), [&](Id expected) {
            return OpBitFieldInsert(U32[1], expected, insert_value, bit_offset, count);
        });
        OpReturn();
        OpFunctionEnd();
        return func;
    }};
    if (program.info.uses_int8) {
        shared_store_u8_func = make_function(24, 8);
    }
    if (program.info.uses_int16) {
        shared_store_u16_func = make_function(16, 16);
    }
}

void EmitContext::DefineSharedMemoryFunctions(const IR::Program& program) {
    if (program.info.uses_shared_increment) {
        increment_cas_shared = CasLoop(*this, Operation::Increment, shared_memory_u32_type,
                                       shared_u32, U32[1], U32[1], spv::Scope::Workgroup);
    }
    if (program.info.uses_shared_decrement) {
        decrement_cas_shared = CasLoop(*this, Operation::Decrement, shared_memory_u32_type,
                                       shared_u32, U32[1], U32[1], spv::Scope::Workgroup);
    }
}

void EmitContext::DefineAttributeMemAccess(const Info& info) {
    const auto make_load{[&] {
        const bool is_array{stage == Stage::Geometry};
        const Id end_block{OpLabel()};
        const Id default_label{OpLabel()};

        const Id func_type_load{is_array ? TypeFunction(F32[1], U32[1], U32[1])
                                         : TypeFunction(F32[1], U32[1])};
        const Id func{OpFunction(F32[1], spv::FunctionControlMask::MaskNone, func_type_load)};
        const Id offset{OpFunctionParameter(U32[1])};
        const Id vertex{is_array ? OpFunctionParameter(U32[1]) : Id{}};

        AddLabel();
        const Id base_index{OpShiftRightArithmetic(U32[1], offset, Const(2U))};
        const Id masked_index{OpBitwiseAnd(U32[1], base_index, Const(3U))};
        const Id compare_index{OpShiftRightArithmetic(U32[1], base_index, Const(2U))};
        std::vector<Sirit::Literal> literals;
        std::vector<Id> labels;
        if (info.loads.AnyComponent(IR::Attribute::PositionX)) {
            literals.push_back(static_cast<u32>(IR::Attribute::PositionX) >> 2);
            labels.push_back(OpLabel());
        }
        const u32 base_attribute_value = static_cast<u32>(IR::Attribute::Generic0X) >> 2;
        for (u32 index = 0; index < static_cast<u32>(IR::NUM_GENERICS); ++index) {
            if (!info.loads.Generic(index)) {
                continue;
            }
            literals.push_back(base_attribute_value + index);
            labels.push_back(OpLabel());
        }
        OpSelectionMerge(end_block, spv::SelectionControlMask::MaskNone);
        OpSwitch(compare_index, default_label, literals, labels);
        AddLabel(default_label);
        OpReturnValue(Const(0.0f));
        size_t label_index{0};
        if (info.loads.AnyComponent(IR::Attribute::PositionX)) {
            AddLabel(labels[label_index]);
            const Id pointer{[&]() {
                if (need_input_position_indirect) {
                    if (is_array)
                        return OpAccessChain(input_f32, input_position, vertex, u32_zero_value,
                                             masked_index);
                    else
                        return OpAccessChain(input_f32, input_position, u32_zero_value,
                                             masked_index);
                } else {
                    if (is_array)
                        return OpAccessChain(input_f32, input_position, vertex, masked_index);
                    else
                        return OpAccessChain(input_f32, input_position, masked_index);
                }
            }()};
            const Id result{OpLoad(F32[1], pointer)};
            OpReturnValue(result);
            ++label_index;
        }
        for (size_t index = 0; index < IR::NUM_GENERICS; ++index) {
            if (!info.loads.Generic(index)) {
                continue;
            }
            AddLabel(labels[label_index]);
            const auto& generic{input_generics.at(index)};
            const Id generic_id{generic.id};
            if (!ValidId(generic_id)) {
                OpReturnValue(Const(0.0f));
                ++label_index;
                continue;
            }
            const Id pointer{
                is_array ? OpAccessChain(generic.pointer_type, generic_id, vertex, masked_index)
                         : OpAccessChain(generic.pointer_type, generic_id, masked_index)};
            const Id value{OpLoad(generic.component_type, pointer)};
            const Id result{[this, generic, value]() {
                switch (generic.load_op) {
                case InputGenericLoadOp::Bitcast:
                    return OpBitcast(F32[1], value);
                case InputGenericLoadOp::SToF:
                    return OpConvertSToF(F32[1], value);
                case InputGenericLoadOp::UToF:
                    return OpConvertUToF(F32[1], value);
                default:
                    return value;
                };
            }()};
            OpReturnValue(result);
            ++label_index;
        }
        AddLabel(end_block);
        OpUnreachable();
        OpFunctionEnd();
        return func;
    }};
    const auto make_store{[&] {
        const Id end_block{OpLabel()};
        const Id default_label{OpLabel()};

        const Id func_type_store{TypeFunction(void_id, U32[1], F32[1])};
        const Id func{OpFunction(void_id, spv::FunctionControlMask::MaskNone, func_type_store)};
        const Id offset{OpFunctionParameter(U32[1])};
        const Id store_value{OpFunctionParameter(F32[1])};
        AddLabel();
        const Id base_index{OpShiftRightArithmetic(U32[1], offset, Const(2U))};
        const Id masked_index{OpBitwiseAnd(U32[1], base_index, Const(3U))};
        const Id compare_index{OpShiftRightArithmetic(U32[1], base_index, Const(2U))};
        std::vector<Sirit::Literal> literals;
        std::vector<Id> labels;
        if (info.stores.AnyComponent(IR::Attribute::PositionX)) {
            literals.push_back(static_cast<u32>(IR::Attribute::PositionX) >> 2);
            labels.push_back(OpLabel());
        }
        const u32 base_attribute_value = static_cast<u32>(IR::Attribute::Generic0X) >> 2;
        for (size_t index = 0; index < IR::NUM_GENERICS; ++index) {
            if (!info.stores.Generic(index)) {
                continue;
            }
            literals.push_back(base_attribute_value + static_cast<u32>(index));
            labels.push_back(OpLabel());
        }
        if (info.stores.ClipDistances() && !runtime_info.clip_distance_varying_output) {
            if (profile.max_user_clip_distances >= 4) {
                literals.push_back(static_cast<u32>(IR::Attribute::ClipDistance0) >> 2);
                labels.push_back(OpLabel());
            }
            if (profile.max_user_clip_distances >= 8) {
                literals.push_back(static_cast<u32>(IR::Attribute::ClipDistance4) >> 2);
                labels.push_back(OpLabel());
            }
        }
        OpSelectionMerge(end_block, spv::SelectionControlMask::MaskNone);
        OpSwitch(compare_index, default_label, literals, labels);
        AddLabel(default_label);
        OpReturn();
        size_t label_index{0};
        if (info.stores.AnyComponent(IR::Attribute::PositionX)) {
            AddLabel(labels[label_index]);
            const Id pointer{OpAccessChain(output_f32, output_position, masked_index)};
            OpStore(pointer, store_value);
            OpReturn();
            ++label_index;
        }
        for (size_t index = 0; index < IR::NUM_GENERICS; ++index) {
            if (!info.stores.Generic(index)) {
                continue;
            }
            if (output_generics[index][0].num_components != 4) {
                throw NotImplementedException("Physical stores and transform feedbacks");
            }
            AddLabel(labels[label_index]);
            const Id generic_id{output_generics[index][0].id};
            const Id pointer{OpAccessChain(output_f32, generic_id, masked_index)};
            OpStore(pointer, store_value);
            OpReturn();
            ++label_index;
        }
        if (info.stores.ClipDistances() && !runtime_info.clip_distance_varying_output) {
            if (profile.max_user_clip_distances >= 4) {
                AddLabel(labels[label_index]);
                const Id pointer{OpAccessChain(output_f32, clip_distances, masked_index)};
                OpStore(pointer, store_value);
                OpReturn();
                ++label_index;
            }
            if (profile.max_user_clip_distances >= 8) {
                AddLabel(labels[label_index]);
                const Id fixed_index{OpIAdd(U32[1], masked_index, Const(4U))};
                const Id pointer{OpAccessChain(output_f32, clip_distances, fixed_index)};
                OpStore(pointer, store_value);
                OpReturn();
                ++label_index;
            }
        }
        AddLabel(end_block);
        OpUnreachable();
        OpFunctionEnd();
        return func;
    }};
    if (info.loads_indexed_attributes) {
        // S16.16 M-9: an index that matches no declared attribute reads 0.0.
        Degrade(Degradation::IndexedAttributeAccess);
        indexed_load_func = make_load();
    }
    if (info.stores_indexed_attributes) {
        // S16.16 M-9: an index that matches no declared attribute drops the store.
        Degrade(Degradation::IndexedAttributeAccess);
        indexed_store_func = make_store();
    }
}

void EmitContext::DefineWriteStorageCasLoopFunction(const Info& info) {
    if (profile.support_int8 && profile.support_int16) {
        return;
    }
    if (!info.uses_int8 && !info.uses_int16) {
        return;
    }

    AddCapability(spv::Capability::VariablePointersStorageBuffer);

    const Id ptr_type{TypePointer(spv::StorageClass::StorageBuffer, U32[1])};
    const Id func_type{TypeFunction(void_id, ptr_type, U32[1], U32[1], U32[1])};
    const Id func{OpFunction(void_id, spv::FunctionControlMask::MaskNone, func_type)};
    const Id pointer{OpFunctionParameter(ptr_type)};
    const Id value{OpFunctionParameter(U32[1])};
    const Id bit_offset{OpFunctionParameter(U32[1])};
    const Id bit_count{OpFunctionParameter(U32[1])};

    AddLabel();
    const Id expected_var{AddCasExpectedVariable(*this)};
    EmitCasLoopBody(*this, expected_var, pointer, Const(1u), [&](Id expected) {
        return OpBitFieldInsert(U32[1], expected, value, bit_offset, bit_count);
    });
    OpReturn();

    OpFunctionEnd();

    write_storage_cas_loop_func = func;
}

void EmitContext::DefineGlobalMemoryFunctions(const Info& info) {
    if (!info.uses_global_memory || !profile.support_int64) {
        return;
    }
    using DefPtr = Id StorageDefinitions::*;
    const Id zero{u32_zero_value};
    // A body with a compare-exchange loop asks for its expected-word variable, which must be in the first block.
    bool body_needs_cas_var{false};
    Id body_cas_var{};
    const auto define_body{[&](DefPtr ssbo_member, Id addr, Id element_pointer, u32 shift,
                               auto&& callback) {
        AddLabel();
        if (body_needs_cas_var) {
            body_cas_var = AddCasExpectedVariable(*this);
        }
        const size_t num_buffers{info.storage_buffers_descriptors.size()};
        const u64 ssbo_align_mask{~(profile.min_ssbo_alignment - 1U)};
        // S15-I3 (docs/native-shader-gaps.md S15.51 and S15.52): words of the constant buffer that holds a storage
        // buffer's address and size, through the view the module declared. Without descriptor aliasing only the
        // 16-byte view exists (DefineConstantBuffers), and the 8- and 4-byte views used to be read through an undefined
        // type (an id of 0 in Release builds: invalid SPIR-V).
        const auto cbuf_word{[&](u32 cbuf_index, u32 byte_offset) {
            if (Sirit::ValidId(cbufs[cbuf_index].U32)) {
                return OpLoad(U32[1], OpAccessChain(uniform_types.U32, cbufs[cbuf_index].U32, zero,
                                                    Const(byte_offset / 4)));
            }
            if (!Sirit::ValidId(cbufs[cbuf_index].U32x4)) {
                throw LogicError("Constant buffer {} has no view for a storage buffer descriptor", cbuf_index);
            }
            const Id vector{OpLoad(U32[4], OpAccessChain(uniform_types.U32x4, cbufs[cbuf_index].U32x4, zero,
                                                         Const(byte_offset / 16)))};
            return OpCompositeExtract(U32[1], vector, (byte_offset % 16) / 4);
        }};
        // Inventory 7.9.42 (ported from zortos293/lichii 87d84d5, DefineGlobalMemoryFunctions): the base of a table
        // entry is the pointer the entry holds, read through the buffer bound for its holder (the descriptor of the same
        // constant buffer word without an indirect offset): two words at (holder & (alignment - 1)) + indirect offset,
        // the holder's offset inside its aligned binding. Without that descriptor the base is ~0, never chosen.
        const auto table_entry_address{[&](const StorageBufferDescriptor& ssbo) {
            const auto holder{std::ranges::find_if(info.storage_buffers_descriptors, [&ssbo](const auto& desc) {
                return desc.cbuf_index == ssbo.cbuf_index && desc.cbuf_offset == ssbo.cbuf_offset &&
                       desc.indirect_offset == ~0U && !desc.is_bindless_cbuf;
            })};
            if (holder == info.storage_buffers_descriptors.end()) {
                return Constant(U64, ~u64{0});
            }
            const size_t holder_index{
                static_cast<size_t>(std::distance(info.storage_buffers_descriptors.begin(), holder))};
            const Id holder_low{cbuf_word(ssbo.cbuf_index, ssbo.cbuf_offset)};
            const Id byte{OpIAdd(U32[1],
                                 OpBitwiseAnd(U32[1], holder_low,
                                              Const(static_cast<u32>(profile.min_ssbo_alignment - 1))),
                                 Const(ssbo.indirect_offset))};
            const Id word_index{OpShiftRightLogical(U32[1], byte, Const(2U))};
            const Id storage{ssbos[holder_index].U32};
            const auto load_word{[&](Id word) {
                return OpLoad(U32[1], OpAccessChain(storage_types.U32.element, storage, zero, word));
            }};
            const Id pointer_words{OpCompositeConstruct(
                U32[2], load_word(word_index), load_word(OpIAdd(U32[1], word_index, Const(1U))))};
            return OpBitwiseAnd(U64, OpBitcast(U64, pointer_words), Constant(U64, ssbo_align_mask));
        }};
        const auto base_address{[&](size_t index) {
            const auto& ssbo{info.storage_buffers_descriptors[index]};
            if (ssbo.indirect_offset != ~0U) {
                return table_entry_address(ssbo);
            }
            Id words{};
            if (Sirit::ValidId(cbufs[ssbo.cbuf_index].U32x2)) {
                const Id ssbo_addr_pointer{OpAccessChain(uniform_types.U32x2, cbufs[ssbo.cbuf_index].U32x2,
                                                         zero, Const(ssbo.cbuf_offset / 8))};
                words = OpLoad(U32[2], ssbo_addr_pointer);
            } else {
                words = OpCompositeConstruct(U32[2], cbuf_word(ssbo.cbuf_index, ssbo.cbuf_offset),
                                             cbuf_word(ssbo.cbuf_index, ssbo.cbuf_offset + 4));
            }
            Id unaligned_addr{OpBitcast(U64, words)};
            if (ssbo.is_bindless_cbuf) {
                unaligned_addr = OpShiftLeftLogical(
                    U64, OpBitwiseAnd(U64, unaligned_addr, Constant(U64, (u64{1} << 45) - 1)),
                    Constant(U64, 4U));
            }
            return OpBitwiseAnd(U64, unaligned_addr, Constant(U64, ssbo_align_mask));
        }};
        const auto access{[&](size_t index, Id ssbo_addr, Id cond) {
            const Id then_label{OpLabel()};
            const Id else_label{OpLabel()};
            OpSelectionMerge(else_label, spv::SelectionControlMask::MaskNone);
            OpBranchConditional(cond, then_label, else_label);
            AddLabel(then_label);
            const Id ssbo_id{ssbos[index].*ssbo_member};
            const Id ssbo_offset{OpUConvert(U32[1], OpISub(U64, addr, ssbo_addr))};
            const Id ssbo_index{OpShiftRightLogical(U32[1], ssbo_offset, Const(shift))};
            const Id ssbo_pointer{OpAccessChain(element_pointer, ssbo_id, zero, ssbo_index)};
            callback(ssbo_pointer, ssbo_id, ssbo_index);
            AddLabel(else_label);
        }};
        if (info.dynamic_storage_pool_size > 0) {
            // Runtime-coalesced dynamic pointer array pool: exact [base, end) range check per slot.
            // Unused slots carry {0, 0} so addr < end is always false.
            for (u32 slot = 0; slot < info.dynamic_storage_pool_size; ++slot) {
                const Id range_ptr{OpAccessChain(dynamic_storage_meta_elem_ptr, dynamic_storage_meta,
                                                 zero, Const(slot))};
                const Id range_vec{OpLoad(U32[4], range_ptr)};
                const Id base_words{OpCompositeConstruct(
                    U32[2], OpCompositeExtract(U32[1], range_vec, 0U),
                    OpCompositeExtract(U32[1], range_vec, 1U))};
                const Id end_words{OpCompositeConstruct(
                    U32[2], OpCompositeExtract(U32[1], range_vec, 2U),
                    OpCompositeExtract(U32[1], range_vec, 3U))};
                const Id pool_base{OpBitcast(U64, base_words)};
                const Id pool_end{OpBitcast(U64, end_words)};
                const Id cond{OpLogicalAnd(U1, OpUGreaterThanEqual(U1, addr, pool_base),
                                           OpULessThan(U1, addr, pool_end))};
                access(num_buffers + slot, pool_base, cond);
            }
        }
        if (num_buffers == 0) {
            return;
        }
        if (info.native_global_bounds) {
            // Native pointers carry no NVN size word. The address belongs to the candidate buffer
            // whose non-zero base is the closest one at or below it (bounds are enforced by the binding).
            std::vector<Id> bases(num_buffers);
            Id best_index{Const(~0U)};
            Id best_distance{Constant(U64, ~u64{0})};
            const Id zero_u64{Constant(U64, u64{0})};
            for (size_t index = 0; index < num_buffers; ++index) {
                bases[index] = base_address(index);
                const Id distance{OpISub(U64, addr, bases[index])};
                const Id nonzero{OpINotEqual(U1, bases[index], zero_u64)};
                const Id in_order{OpLogicalAnd(U1, nonzero, OpUGreaterThanEqual(U1, addr, bases[index]))};
                const Id better{OpLogicalAnd(U1, in_order, OpULessThan(U1, distance, best_distance))};
                best_distance = OpSelect(U64, better, distance, best_distance);
                best_index = OpSelect(U32[1], better, Const(static_cast<u32>(index)), best_index);
            }
            for (size_t index = 0; index < num_buffers; ++index) {
                access(index, bases[index], OpIEqual(U1, best_index, Const(static_cast<u32>(index))));
            }
            return;
        }
        for (size_t index = 0; index < num_buffers; ++index) {
            const auto& ssbo{info.storage_buffers_descriptors[index]};
            if (!UsesNvnStorageDescriptor(info, ssbo)) {
                continue;
            }
            const Id ssbo_addr{base_address(index)};
            const Id ssbo_size{OpUConvert(U64, cbuf_word(ssbo.cbuf_index, ssbo.cbuf_offset + 8))};
            const Id ssbo_end{OpIAdd(U64, ssbo_addr, ssbo_size)};
            const Id cond{OpLogicalAnd(U1, OpUGreaterThanEqual(U1, addr, ssbo_addr),
                                       OpULessThan(U1, addr, ssbo_end))};
            access(index, ssbo_addr, cond);
        }
    }};
    const auto define_load{[&](DefPtr ssbo_member, Id element_pointer, Id type, u32 shift) {
        const Id function_type{TypeFunction(type, U64)};
        const Id func_id{OpFunction(type, spv::FunctionControlMask::MaskNone, function_type)};
        const Id addr{OpFunctionParameter(U64)};
        define_body(ssbo_member, addr, element_pointer, shift,
                    [&](Id ssbo_pointer, Id, Id) { OpReturnValue(OpLoad(type, ssbo_pointer)); });
        OpReturnValue(ConstantNull(type));
        OpFunctionEnd();
        return func_id;
    }};
    const auto define_write{[&](DefPtr ssbo_member, Id element_pointer, Id type, u32 shift) {
        const Id function_type{TypeFunction(void_id, U64, type)};
        const Id func_id{OpFunction(void_id, spv::FunctionControlMask::MaskNone, function_type)};
        const Id addr{OpFunctionParameter(U64)};
        const Id data{OpFunctionParameter(type)};
        define_body(ssbo_member, addr, element_pointer, shift, [&](Id ssbo_pointer, Id, Id) {
            OpStore(ssbo_pointer, data);
            OpReturn();
        });
        OpReturn();
        OpFunctionEnd();
        return func_id;
    }};
    // S15-I3: without descriptor aliasing only the 32-bit storage view exists (DefineStorageBuffers), so the 64- and
    // 128-bit functions read and write their words through it instead of an undefined element type.
    const auto define_words{[&](Id type, u32 words) {
        const Id element_pointer{storage_types.U32.element};
        const Id load_type{TypeFunction(type, U64)};
        const Id load_func{OpFunction(type, spv::FunctionControlMask::MaskNone, load_type)};
        const Id load_addr{OpFunctionParameter(U64)};
        define_body(&StorageDefinitions::U32, load_addr, element_pointer, 2, [&](Id, Id ssbo_id, Id word) {
            std::array<Id, 4> values{};
            for (u32 element = 0; element < words; ++element) {
                const Id index{OpIAdd(U32[1], word, Const(element))};
                values[element] = OpLoad(U32[1], OpAccessChain(element_pointer, ssbo_id, zero, index));
            }
            OpReturnValue(OpCompositeConstruct(type, std::span<const Id>(values.data(), words)));
        });
        OpReturnValue(ConstantNull(type));
        OpFunctionEnd();
        const Id write_type{TypeFunction(void_id, U64, type)};
        const Id write_func{OpFunction(void_id, spv::FunctionControlMask::MaskNone, write_type)};
        const Id write_addr{OpFunctionParameter(U64)};
        const Id data{OpFunctionParameter(type)};
        define_body(&StorageDefinitions::U32, write_addr, element_pointer, 2, [&](Id, Id ssbo_id, Id word) {
            for (u32 element = 0; element < words; ++element) {
                const Id index{OpIAdd(U32[1], word, Const(element))};
                OpStore(OpAccessChain(element_pointer, ssbo_id, zero, index),
                        OpCompositeExtract(U32[1], data, element));
            }
            OpReturn();
        });
        OpReturn();
        OpFunctionEnd();
        return std::make_pair(load_func, write_func);
    }};
    const auto define{
        [&](DefPtr ssbo_member, const StorageTypeDefinition& type_def, Id type, size_t size) {
            if (!Sirit::ValidId(type_def.element)) {
                return define_words(type, static_cast<u32>(size / sizeof(u32)));
            }
            const Id element_type{type_def.element};
            const u32 shift{static_cast<u32>(std::countr_zero(size))};
            const Id load_func{define_load(ssbo_member, element_type, type, shift)};
            const Id write_func{define_write(ssbo_member, element_type, type, shift)};
            return std::make_pair(load_func, write_func);
        }};
    std::tie(load_global_func_u32, write_global_func_u32) =
        define(&StorageDefinitions::U32, storage_types.U32, U32[1], sizeof(u32));
    std::tie(load_global_func_u32x2, write_global_func_u32x2) =
        define(&StorageDefinitions::U32x2, storage_types.U32x2, U32[2], sizeof(u32[2]));
    std::tie(load_global_func_u32x4, write_global_func_u32x4) =
        define(&StorageDefinitions::U32x4, storage_types.U32x4, U32[4], sizeof(u32[4]));
    if (info.uses_global_atomics) {
        // 32-bit atomics through a raw 64-bit address apply to the tracked storage buffer that holds it.
        using Atomic = Id (Sirit::Module::*)(Id, Id, Id, Id, Id);
        const std::array<Atomic, 9> operations{
            &Sirit::Module::OpAtomicIAdd, &Sirit::Module::OpAtomicSMin, &Sirit::Module::OpAtomicUMin,
            &Sirit::Module::OpAtomicSMax, &Sirit::Module::OpAtomicUMax, &Sirit::Module::OpAtomicAnd,
            &Sirit::Module::OpAtomicOr,   &Sirit::Module::OpAtomicXor,  &Sirit::Module::OpAtomicExchange,
        };
        const Id scope{Const(static_cast<u32>(spv::Scope::Device))};
        const Id increment_function{CasFunction(*this, Operation::Increment, U32[1])};
        const Id decrement_function{CasFunction(*this, Operation::Decrement, U32[1])};
        for (size_t kind = 0; kind < global_atomic_funcs.size(); ++kind) {
            const bool add_f32{kind == GLOBAL_ATOMIC_ADD_F32};
            const Id type{add_f32 ? F32[1] : U32[1]};
            const Id function_type{TypeFunction(type, U64, type)};
            global_atomic_funcs[kind] = OpFunction(type, spv::FunctionControlMask::MaskNone, function_type);
            const Id addr{OpFunctionParameter(U64)};
            const Id data{OpFunctionParameter(type)};
            body_needs_cas_var = add_f32 || kind >= operations.size();
            define_body(&StorageDefinitions::U32, addr, storage_types.U32.element, 2, [&](Id ssbo_pointer, Id, Id) {
                if (add_f32) {
                    // No float atomic is assumed: compare-exchange loop over the word's bits.
                    const Id previous{EmitCasLoopBody(*this, body_cas_var, ssbo_pointer, scope, [&](Id expected) {
                        return OpBitcast(U32[1], OpFAdd(F32[1], OpBitcast(F32[1], expected), data));
                    })};
                    OpReturnValue(OpBitcast(F32[1], previous));
                    return;
                }
                if (kind < operations.size()) {
                    OpReturnValue((this->*operations[kind])(U32[1], ssbo_pointer, scope, u32_zero_value, data));
                    return;
                }
                // Wrapping increment and decrement have no atomic instruction: compare-exchange loop.
                const Id operation_function{kind == 9 ? increment_function : decrement_function};
                const Id previous{EmitCasLoopBody(*this, body_cas_var, ssbo_pointer, scope, [&](Id expected) {
                    return OpFunctionCall(U32[1], operation_function, expected, data);
                })};
                OpReturnValue(previous);
            });
            // No tracked buffer holds the address: the old value reads as zero, as for the other global atomics.
            OpReturnValue(add_f32 ? f32_zero_value : u32_zero_value);
            OpFunctionEnd();
        }
        body_needs_cas_var = false;
        {
            const Id function_type{TypeFunction(U32[1], U64, U32[1], U32[1])};
            global_atomic_cas_u32_func = OpFunction(U32[1], spv::FunctionControlMask::MaskNone, function_type);
            const Id addr{OpFunctionParameter(U64)};
            const Id compare{OpFunctionParameter(U32[1])};
            const Id value{OpFunctionParameter(U32[1])};
            define_body(&StorageDefinitions::U32, addr, storage_types.U32.element, 2, [&](Id ssbo_pointer, Id, Id) {
                OpReturnValue(OpAtomicCompareExchange(U32[1], ssbo_pointer, scope, u32_zero_value,
                                                      u32_zero_value, value, compare));
            });
            OpReturnValue(u32_zero_value);
            OpFunctionEnd();
        }
    }
    if (info.uses_global_subword_write) {
        // 8 and 16 bit stores through a raw address replace the field inside the containing aligned
        // word with a compare-exchange loop, so neighbouring invocations cannot lose each other's bytes.
        const Id function_type{TypeFunction(void_id, U64, U32[1], U32[1], U32[1])};
        write_global_subword_func = OpFunction(void_id, spv::FunctionControlMask::MaskNone, function_type);
        const Id addr{OpFunctionParameter(U64)};
        const Id value{OpFunctionParameter(U32[1])};
        const Id bit_offset{OpFunctionParameter(U32[1])};
        const Id bit_count{OpFunctionParameter(U32[1])};
        body_needs_cas_var = true;
        define_body(&StorageDefinitions::U32, addr, storage_types.U32.element, 2, [&](Id ssbo_pointer, Id, Id) {
            EmitCasLoopBody(*this, body_cas_var, ssbo_pointer, Const(1u), [&](Id expected) {
                return OpBitFieldInsert(U32[1], expected, value, bit_offset, bit_count);
            });
            OpReturn();
        });
        body_needs_cas_var = false;
        OpReturn();
        OpFunctionEnd();
    }
}

void EmitContext::DefineRescalingInput(const Info& info) {
    if (!info.uses_rescaling_uniform) {
        return;
    }
    if (profile.unified_descriptor_binding) {
        DefineRescalingInputPushConstant();
    } else {
        DefineRescalingInputUniformConstant();
    }
}

void EmitContext::DefineRescalingInputPushConstant() {
    boost::container::static_vector<Id, 4> members{};
    u32 member_index{0};

    rescaling_textures_type = TypeArray(U32[1], Const(4u));
    Decorate(rescaling_textures_type, spv::Decoration::ArrayStride, 4u);
    members.push_back(rescaling_textures_type);
    rescaling_textures_member_index = member_index++;

    rescaling_images_type = TypeArray(U32[1], Const(NUM_IMAGE_SCALING_WORDS));
    Decorate(rescaling_images_type, spv::Decoration::ArrayStride, 4u);
    members.push_back(rescaling_images_type);
    rescaling_images_member_index = member_index++;

    if (stage != Stage::Compute) {
        members.push_back(F32[1]);
        rescaling_downfactor_member_index = member_index++;
    }
    const bool occl_flag{UsesOcclFlagStore()};
    if (occl_flag) {
        members.push_back(TypeInt(64, false));
        occl_flag_member_index = member_index++;
    }
    const Id push_constant_struct{TypeStruct(std::span(members.data(), members.size()))};
    Decorate(push_constant_struct, spv::Decoration::Block);
    Name(push_constant_struct, "ResolutionInfo");
    if (occl_flag) {
        MemberDecorate(push_constant_struct, occl_flag_member_index, spv::Decoration::Offset,
                       OCCL_FLAG_PUSH_OFFSET);
        MemberName(push_constant_struct, occl_flag_member_index, "occl_flag_slot");
    }

    MemberDecorate(push_constant_struct, rescaling_textures_member_index, spv::Decoration::Offset,
                   static_cast<u32>(offsetof(RescalingLayout, rescaling_textures)));
    MemberName(push_constant_struct, rescaling_textures_member_index, "rescaling_textures");

    MemberDecorate(push_constant_struct, rescaling_images_member_index, spv::Decoration::Offset,
                   static_cast<u32>(offsetof(RescalingLayout, rescaling_images)));
    MemberName(push_constant_struct, rescaling_images_member_index, "rescaling_images");

    if (stage != Stage::Compute) {
        MemberDecorate(push_constant_struct, rescaling_downfactor_member_index,
                       spv::Decoration::Offset,
                       static_cast<u32>(offsetof(RescalingLayout, down_factor)));
        MemberName(push_constant_struct, rescaling_downfactor_member_index, "down_factor");
    }
    const Id pointer_type{TypePointer(spv::StorageClass::PushConstant, push_constant_struct)};
    rescaling_push_constants = AddGlobalVariable(pointer_type, spv::StorageClass::PushConstant);
    Name(rescaling_push_constants, "rescaling_push_constants");
    if (occl_flag) {
        occl_flag_push_constant = rescaling_push_constants;
    }

    if (profile.supported_spirv >= 0x00010400) {
        interfaces.push_back(rescaling_push_constants);
    }
}

void EmitContext::DefineRescalingInputUniformConstant() {
    const Id pointer_type{TypePointer(spv::StorageClass::UniformConstant, F32[4])};
    rescaling_uniform_constant =
        AddGlobalVariable(pointer_type, spv::StorageClass::UniformConstant);
    Decorate(rescaling_uniform_constant, spv::Decoration::Location, 0u);

    if (profile.supported_spirv >= 0x00010400) {
        interfaces.push_back(rescaling_uniform_constant);
    }
}

void EmitContext::DefineRenderArea(const Info& info) {
    if (!info.uses_render_area) {
        return;
    }

    if (profile.unified_descriptor_binding) {
        boost::container::static_vector<Id, 2> members{};
        u32 member_index{0};

        members.push_back(F32[4]);
        render_are_member_index = member_index++;
        const bool occl_flag{UsesOcclFlagStore() && !Sirit::ValidId(occl_flag_push_constant)};
        if (occl_flag) {
            members.push_back(TypeInt(64, false));
            occl_flag_member_index = member_index++;
        }

        const Id push_constant_struct{TypeStruct(std::span(members.data(), members.size()))};
        Decorate(push_constant_struct, spv::Decoration::Block);
        Name(push_constant_struct, "RenderAreaInfo");
        if (occl_flag) {
            MemberDecorate(push_constant_struct, occl_flag_member_index, spv::Decoration::Offset,
                           OCCL_FLAG_PUSH_OFFSET);
            MemberName(push_constant_struct, occl_flag_member_index, "occl_flag_slot");
        }

        MemberDecorate(push_constant_struct, render_are_member_index, spv::Decoration::Offset, 0);
        MemberName(push_constant_struct, render_are_member_index, "render_area");

        const Id pointer_type{TypePointer(spv::StorageClass::PushConstant, push_constant_struct)};
        render_area_push_constant =
            AddGlobalVariable(pointer_type, spv::StorageClass::PushConstant);
        Name(render_area_push_constant, "render_area_push_constants");
        if (occl_flag) {
            occl_flag_push_constant = render_area_push_constant;
        }

        if (profile.supported_spirv >= 0x00010400) {
            interfaces.push_back(render_area_push_constant);
        }
    }
}

void EmitContext::DefineOcclFlag() {
    if (!UsesOcclFlagStore()) {
        return;
    }
    AddCapability(spv::Capability::PhysicalStorageBufferAddresses);
    AddCapability(spv::Capability::Int64);
    if (profile.supported_spirv < 0x00010500) {
        AddExtension("SPV_KHR_physical_storage_buffer");
    }
    SetMemoryModel(spv::AddressingModel::PhysicalStorageBuffer64, spv::MemoryModel::GLSL450);
    occl_flag_u64 = TypeInt(64, false);
    occl_flag_slot_pointer = TypePointer(spv::StorageClass::PhysicalStorageBuffer, U32[2]);
    if (!Sirit::ValidId(occl_flag_push_constant)) {
        const Id push_constant_struct{TypeStruct(occl_flag_u64)};
        Decorate(push_constant_struct, spv::Decoration::Block);
        Name(push_constant_struct, "OcclFlagInfo");
        MemberDecorate(push_constant_struct, 0, spv::Decoration::Offset, OCCL_FLAG_PUSH_OFFSET);
        MemberName(push_constant_struct, 0, "occl_flag_slot");
        occl_flag_member_index = 0;
        const Id pointer_type{TypePointer(spv::StorageClass::PushConstant, push_constant_struct)};
        occl_flag_push_constant =
            AddGlobalVariable(pointer_type, spv::StorageClass::PushConstant);
        Name(occl_flag_push_constant, "occl_flag_push_constants");
        if (profile.supported_spirv >= 0x00010400) {
            interfaces.push_back(occl_flag_push_constant);
        }
    }
    // Check before store so surviving pixels of large draws stay L1-shared instead of thrashing VRAM writes.
    occl_flag_store_function =
        OpFunction(void_id, spv::FunctionControlMask::MaskNone, TypeFunction(void_id));
    AddLabel();
    const Id push_pointer{TypePointer(spv::StorageClass::PushConstant, occl_flag_u64)};
    const Id address{OpLoad(occl_flag_u64, OpAccessChain(push_pointer, occl_flag_push_constant,
                                                         Const(occl_flag_member_index)))};
    const Id slot{OpConvertUToPtr(occl_flag_slot_pointer, address)};
    const Id current{OpLoad(U32[2], slot, spv::MemoryAccessMask::Aligned, 8u)};
    const Id unset{OpIEqual(U1, OpCompositeExtract(U32[1], current, 0u), u32_zero_value)};
    const Id store_label{OpLabel()};
    const Id merge_label{OpLabel()};
    OpSelectionMerge(merge_label, spv::SelectionControlMask::MaskNone);
    OpBranchConditional(unset, store_label, merge_label);
    AddLabel(store_label);
    OpStore(slot, Const(4096u, 0u), spv::MemoryAccessMask::Aligned, 8u);
    OpBranch(merge_label);
    AddLabel(merge_label);
    OpReturn();
    OpFunctionEnd();
    Name(occl_flag_store_function, "occl_flag_store");
}

void EmitContext::DefineConstantBuffers(const Info& info, u32& binding) {
    if (!info.constant_buffer_descriptors.empty()) {
        if (!profile.support_descriptor_aliasing) {
            DefineConstBuffers(*this, info, &UniformDefinitions::U32x4, binding, U32[4], 'u',
                               sizeof(u32[4]));
            for (const ConstantBufferDescriptor& desc : info.constant_buffer_descriptors) {
                binding += desc.count;
            }
        } else {
            IR::Type types{info.used_constant_buffer_types | info.used_indirect_cbuf_types};
            if (True(types & IR::Type::U8)) {
                if (profile.support_int8 && profile.support_uniform_and_storage_buffer_8bit) {
                    DefineConstBuffers(*this, info, &UniformDefinitions::U8, binding, U8, 'u', sizeof(u8));
                    DefineConstBuffers(*this, info, &UniformDefinitions::S8, binding, S8, 's', sizeof(s8));
                } else {
                    types |= IR::Type::U32;
                }
            }
            if (True(types & IR::Type::U16)) {
                if (profile.support_int16 && profile.support_uniform_and_storage_buffer_16bit) {
                    DefineConstBuffers(*this, info, &UniformDefinitions::U16, binding, U16, 'u',
                                       sizeof(u16));
                    DefineConstBuffers(*this, info, &UniformDefinitions::S16, binding, S16, 's',
                                       sizeof(s16));
                } else {
                    types |= IR::Type::U32;
                }
            }
            if (True(types & IR::Type::U32)) {
                DefineConstBuffers(*this, info, &UniformDefinitions::U32, binding, U32[1], 'u',
                                   sizeof(u32));
            }
            if (True(types & IR::Type::F32)) {
                DefineConstBuffers(*this, info, &UniformDefinitions::F32, binding, F32[1], 'f',
                                   sizeof(f32));
            }
            if (True(types & IR::Type::U32x2)) {
                DefineConstBuffers(*this, info, &UniformDefinitions::U32x2, binding, U32[2], 'u',
                                   sizeof(u32[2]));
            }
            binding += static_cast<u32>(info.constant_buffer_descriptors.size());
        }
    }
    if (info.dynamic_storage_pool_size > 0) {
        const Id array_type{TypeArray(U32[4], Const(info.dynamic_storage_pool_size))};
        Decorate(array_type, spv::Decoration::ArrayStride, 16U);
        const Id struct_type{TypeStruct(array_type)};
        Name(struct_type, fmt::format("{}_dyn_pool_meta", StageName(stage)));
        Decorate(struct_type, spv::Decoration::Block);
        MemberName(struct_type, 0, "ranges");
        MemberDecorate(struct_type, 0, spv::Decoration::Offset, 0U);
        const Id struct_ptr{TypePointer(spv::StorageClass::Uniform, struct_type)};
        dynamic_storage_meta_elem_ptr = TypePointer(spv::StorageClass::Uniform, U32[4]);
        dynamic_storage_meta = AddGlobalVariable(struct_ptr, spv::StorageClass::Uniform);
        Decorate(dynamic_storage_meta, spv::Decoration::Binding, binding);
        Decorate(dynamic_storage_meta, spv::Decoration::DescriptorSet, 0U);
        Name(dynamic_storage_meta, "dyn_pool_meta");
        if (profile.supported_spirv >= 0x00010400) {
            interfaces.push_back(dynamic_storage_meta);
        }
        ++binding;
    }
}

void EmitContext::DefineConstantBufferIndirectFunctions(const Info& info) {
    if (!info.uses_cbuf_indirect) {
        return;
    }
    const auto make_accessor{[&](Id buffer_type, Id UniformDefinitions::*member_ptr) {
        const Id func_type{TypeFunction(buffer_type, U32[1], U32[1])};
        const Id func{OpFunction(buffer_type, spv::FunctionControlMask::MaskNone, func_type)};
        const Id binding{OpFunctionParameter(U32[1])};
        const Id offset{OpFunctionParameter(U32[1])};

        AddLabel();

        const Id merge_label{OpLabel()};
        const Id uniform_type{uniform_types.*member_ptr};

        std::array<Id, Info::MAX_INDIRECT_CBUFS> buf_labels;
        std::array<Sirit::Literal, Info::MAX_INDIRECT_CBUFS> buf_literals;
        for (u32 i = 0; i < Info::MAX_INDIRECT_CBUFS; i++) {
            buf_labels[i] = OpLabel();
            buf_literals[i] = Sirit::Literal{i};
        }
        OpSelectionMerge(merge_label, spv::SelectionControlMask::MaskNone);
        OpSwitch(binding, buf_labels[0], buf_literals, buf_labels);
        for (u32 i = 0; i < Info::MAX_INDIRECT_CBUFS; i++) {
            AddLabel(buf_labels[i]);
            const Id cbuf{cbufs[i].*member_ptr};
            const Id access_chain{OpAccessChain(uniform_type, cbuf, u32_zero_value, offset)};
            const Id result{OpLoad(buffer_type, access_chain)};
            OpReturnValue(result);
        }
        AddLabel(merge_label);
        OpUnreachable();
        OpFunctionEnd();
        return func;
    }};
    IR::Type types{info.used_indirect_cbuf_types};
    bool supports_aliasing = profile.support_descriptor_aliasing;
    if (supports_aliasing && True(types & IR::Type::U8)) {
        if (profile.support_int8 && profile.support_uniform_and_storage_buffer_8bit) {
            load_const_func_u8 = make_accessor(U8, &UniformDefinitions::U8);
        } else {
            types |= IR::Type::U32;
        }
    }
    if (supports_aliasing && True(types & IR::Type::U16)) {
        if (profile.support_int16 && profile.support_uniform_and_storage_buffer_16bit) {
            load_const_func_u16 = make_accessor(U16, &UniformDefinitions::U16);
        } else {
            types |= IR::Type::U32;
        }
    }
    if (supports_aliasing && True(types & IR::Type::F32)) {
        load_const_func_f32 = make_accessor(F32[1], &UniformDefinitions::F32);
    }
    if (supports_aliasing && True(types & IR::Type::U32)) {
        load_const_func_u32 = make_accessor(U32[1], &UniformDefinitions::U32);
    }
    if (supports_aliasing && True(types & IR::Type::U32x2)) {
        load_const_func_u32x2 = make_accessor(U32[2], &UniformDefinitions::U32x2);
    }
    if (!supports_aliasing || True(types & IR::Type::U32x4)) {
        load_const_func_u32x4 = make_accessor(U32[4], &UniformDefinitions::U32x4);
    }
}

void EmitContext::DefineStorageBuffers(const Info& info, u32& binding) {
    if (info.storage_buffers_descriptors.empty() && info.dynamic_storage_pool_size == 0) {
        return;
    }
    AddExtension("SPV_KHR_storage_buffer_storage_class");

    IR::Type used_types{profile.support_descriptor_aliasing ? info.used_storage_buffer_types
                                                            : IR::Type::U32};
    used_types |= IR::Type::U32;
    if (profile.support_int8 && profile.support_storage_buffer_8bit &&
        True(used_types & IR::Type::U8)) {
        DefineSsbos(*this, storage_types.U8, &StorageDefinitions::U8, info, binding, U8,
                    sizeof(u8));
        DefineSsbos(*this, storage_types.S8, &StorageDefinitions::S8, info, binding, S8,
                    sizeof(u8));
    }
    if (profile.support_int16 && profile.support_storage_buffer_16bit &&
        True(used_types & IR::Type::U16)) {
        DefineSsbos(*this, storage_types.U16, &StorageDefinitions::U16, info, binding, U16,
                    sizeof(u16));
        DefineSsbos(*this, storage_types.S16, &StorageDefinitions::S16, info, binding, S16,
                    sizeof(u16));
    }
    if (True(used_types & IR::Type::U32)) {
        DefineSsbos(*this, storage_types.U32, &StorageDefinitions::U32, info, binding, U32[1],
                    sizeof(u32));
    }
    if (True(used_types & IR::Type::F32)) {
        DefineSsbos(*this, storage_types.F32, &StorageDefinitions::F32, info, binding, F32[1],
                    sizeof(f32));
    }
    if (True(used_types & IR::Type::U64)) {
        DefineSsbos(*this, storage_types.U64, &StorageDefinitions::U64, info, binding, U64,
                    sizeof(u64));
    }
    if (True(used_types & IR::Type::U32x2)) {
        DefineSsbos(*this, storage_types.U32x2, &StorageDefinitions::U32x2, info, binding, U32[2],
                    sizeof(u32[2]));
    }
    if (True(used_types & IR::Type::U32x4)) {
        DefineSsbos(*this, storage_types.U32x4, &StorageDefinitions::U32x4, info, binding, U32[4],
                    sizeof(u32[4]));
    }
    for (const StorageBufferDescriptor& desc : info.storage_buffers_descriptors) {
        binding += desc.count;
    }
    binding += info.dynamic_storage_pool_size;
    const bool needs_function{
        info.uses_global_increment || info.uses_global_decrement || info.uses_atomic_f32_add ||
        info.uses_atomic_f16x2_add || info.uses_atomic_f16x2_min || info.uses_atomic_f16x2_max ||
        info.uses_atomic_f32x2_add || info.uses_atomic_f32x2_min || info.uses_atomic_f32x2_max};
    if (needs_function) {
        AddCapability(spv::Capability::VariablePointersStorageBuffer);
    }
    if (info.uses_global_increment) {
        increment_cas_ssbo = CasLoop(*this, Operation::Increment, storage_types.U32.array,
                                     storage_types.U32.element, U32[1], U32[1], spv::Scope::Device);
    }
    if (info.uses_global_decrement) {
        decrement_cas_ssbo = CasLoop(*this, Operation::Decrement, storage_types.U32.array,
                                     storage_types.U32.element, U32[1], U32[1], spv::Scope::Device);
    }
    if (info.uses_atomic_f32_add) {
        f32_add_cas = CasLoop(*this, Operation::FPAdd, storage_types.U32.array,
                              storage_types.U32.element, F32[1], U32[1], spv::Scope::Device);
    }
    if (info.uses_atomic_f16x2_add) {
        f16x2_add_cas = CasLoop(*this, Operation::FPAdd, storage_types.U32.array,
                                storage_types.U32.element, F16[2], F16[2], spv::Scope::Device);
    }
    if (info.uses_atomic_f16x2_min) {
        f16x2_min_cas = CasLoop(*this, Operation::FPMin, storage_types.U32.array,
                                storage_types.U32.element, F16[2], F16[2], spv::Scope::Device);
    }
    if (info.uses_atomic_f16x2_max) {
        f16x2_max_cas = CasLoop(*this, Operation::FPMax, storage_types.U32.array,
                                storage_types.U32.element, F16[2], F16[2], spv::Scope::Device);
    }
    if (info.uses_atomic_f32x2_add) {
        f32x2_add_cas = CasLoop(*this, Operation::FPAdd, storage_types.U32.array,
                                storage_types.U32.element, F32[2], F32[2], spv::Scope::Device);
    }
    if (info.uses_atomic_f32x2_min) {
        f32x2_min_cas = CasLoop(*this, Operation::FPMin, storage_types.U32.array,
                                storage_types.U32.element, F32[2], F32[2], spv::Scope::Device);
    }
    if (info.uses_atomic_f32x2_max) {
        f32x2_max_cas = CasLoop(*this, Operation::FPMax, storage_types.U32.array,
                                storage_types.U32.element, F32[2], F32[2], spv::Scope::Device);
    }
}

void EmitContext::DefineTextureBuffers(const Info& info, u32& binding) {
    if (info.texture_buffer_descriptors.empty()) {
        return;
    }
    const spv::ImageFormat format{spv::ImageFormat::Unknown};
    image_buffer_type = TypeImage(F32[1], spv::Dim::Buffer, 0U, false, false, 1, format);

    const Id type{TypePointer(spv::StorageClass::UniformConstant, image_buffer_type)};
    texture_buffers.reserve(info.texture_buffer_descriptors.size());
    for (const TextureBufferDescriptor& desc : info.texture_buffer_descriptors) {
        if (desc.count != 1) {
            throw NotImplementedException("Array of texture buffers");
        }
        const Id id{AddGlobalVariable(type, spv::StorageClass::UniformConstant)};
        Decorate(id, spv::Decoration::Binding, binding);
        Decorate(id, spv::Decoration::DescriptorSet, 0U);
        Name(id, NameOf(stage, desc, "texbuf"));
        texture_buffers.push_back({
            .id = id,
            .count = desc.count,
        });
        if (profile.supported_spirv >= 0x00010400) {
            interfaces.push_back(id);
        }
        ++binding;
    }
}

void EmitContext::DefineImageBuffers(const Info& info, u32& binding) {
    image_buffers.reserve(info.image_buffer_descriptors.size());
    for (const ImageBufferDescriptor& desc : info.image_buffer_descriptors) {
        const spv::ImageFormat format{GetImageFormat(desc.format)};
        const Id sampled_type{desc.format == ImageFormat::R64_UINT ? U64 : desc.is_integer ? U32[1] : F32[1]};
        const Id image_type{
            TypeImage(sampled_type, spv::Dim::Buffer, false, false, false, 2, format)};
        const Id pointer_type{TypePointer(spv::StorageClass::UniformConstant, image_type)};
        const Id id{AddGlobalVariable(pointer_type, spv::StorageClass::UniformConstant)};
        Decorate(id, spv::Decoration::Binding, binding);
        Decorate(id, spv::Decoration::DescriptorSet, 0U);
        Name(id, NameOf(stage, desc, "imgbuf"));
        if (info.requires_coherent_image_memory) {
            Decorate(id, spv::Decoration::Coherent);
        }
        image_buffers.push_back({
            .id = id,
            .image_type = image_type,
            .pointer_type = pointer_type,
            .count = desc.count,
            .is_integer = desc.is_integer,
        });
        if (profile.supported_spirv >= 0x00010400) {
            interfaces.push_back(id);
        }
        ++binding;
    }
}

void EmitContext::DefineTextures(const Info& info, u32& binding, u32& scaling_index) {
    textures.reserve(info.texture_descriptors.size());
    for (const TextureDescriptor& desc : info.texture_descriptors) {
        const Id image_type{ImageType(*this, desc)};
        const Id sampled_type{TypeSampledImage(image_type)};
        const Id pointer_type{TypePointer(spv::StorageClass::UniformConstant, sampled_type)};
        const Id desc_type{DescType(*this, sampled_type, pointer_type, desc.count)};
        const Id id{AddGlobalVariable(desc_type, spv::StorageClass::UniformConstant)};
        Decorate(id, spv::Decoration::Binding, binding);
        Decorate(id, spv::Decoration::DescriptorSet, 0U);
        Name(id, NameOf(stage, desc, "tex"));
        textures.push_back({
            .id = id,
            .sampled_type = sampled_type,
            .pointer_type = pointer_type,
            .image_type = image_type,
            .count = desc.count,
            .is_multisample = desc.is_multisample,
            .is_integer = desc.is_integer,
        });
        if (profile.supported_spirv >= 0x00010400) {
            interfaces.push_back(id);
        }
        ++binding;
        ++scaling_index;
    }
    if (info.uses_atomic_image_u32) {
        image_u32 = TypePointer(spv::StorageClass::Image, U32[1]);
    }
    if (info.uses_atomic_image_u64) {
        image_u64 = TypePointer(spv::StorageClass::Image, U64);
    }
}

void EmitContext::DefineBindlessTextureHeap(const Info& info) {
    if (!info.uses_bindless_texture_heap) {
        return;
    }
    if (!profile.support_bindless_texture_heap) {
        throw NotImplementedException("Global bindless texture heap is not supported by host");
    }
    if (info.uses_bindless_heap_samplers) {
        bindless_sampler_type = TypeSampler();
        bindless_sampler_pointer_type =
            TypePointer(spv::StorageClass::UniformConstant, bindless_sampler_type);
        const Id array_type{TypeArray(bindless_sampler_type, Const(Info::BINDLESS_SAMPLER_COUNT))};
        const Id ptr_array_type{TypePointer(spv::StorageClass::UniformConstant, array_type)};
        bindless_samplers_id = AddGlobalVariable(ptr_array_type, spv::StorageClass::UniformConstant);
        Decorate(bindless_samplers_id, spv::Decoration::DescriptorSet, Info::BINDLESS_HEAP_SET);
        Decorate(bindless_samplers_id, spv::Decoration::Binding, 0U);
        Name(bindless_samplers_id, "bindless_samplers");
        if (profile.supported_spirv >= 0x00010400) {
            interfaces.push_back(bindless_samplers_id);
        }
    }
    struct BindingSpec {
        TextureType type;
        u32 binding;
        spv::Dim dim;
        bool arrayed;
        const char* name;
    };
    static constexpr std::array<BindingSpec, Info::BINDLESS_TEXTURE_BINDINGS> SPECS{{
        {TextureType::Color1D, 1U, spv::Dim::Dim1D, false, "bindless_tex_1d"},
        {TextureType::Color2D, 2U, spv::Dim::Dim2D, false, "bindless_tex_2d"},
        {TextureType::Color3D, 3U, spv::Dim::Dim3D, false, "bindless_tex_3d"},
        {TextureType::ColorCube, 4U, spv::Dim::Cube, false, "bindless_tex_cube"},
        {TextureType::ColorArray1D, 5U, spv::Dim::Dim1D, true, "bindless_tex_1d_array"},
        {TextureType::ColorArray2D, 6U, spv::Dim::Dim2D, true, "bindless_tex_2d_array"},
        {TextureType::ColorArrayCube, 7U, spv::Dim::Cube, true, "bindless_tex_cube_array"},
    }};
    for (const auto& spec : SPECS) {
        if ((info.bindless_heap_types_mask & (1U << static_cast<u32>(spec.type))) == 0) {
            continue;
        }
        // Depth = 2 ("unknown") allows both normal color sampling and shadow Dref sampling.
        const Id image_type{
            TypeImage(F32[1], spec.dim, 2, spec.arrayed, false, 1, spv::ImageFormat::Unknown)};
        const Id sampled_type{TypeSampledImage(image_type)};
        const Id pointer_type{TypePointer(spv::StorageClass::UniformConstant, image_type)};
        const Id array_type{TypeArray(image_type, Const(Info::BINDLESS_TEXTURE_COUNT))};
        const Id ptr_array_type{TypePointer(spv::StorageClass::UniformConstant, array_type)};
        const Id id{AddGlobalVariable(ptr_array_type, spv::StorageClass::UniformConstant)};
        Decorate(id, spv::Decoration::DescriptorSet, Info::BINDLESS_HEAP_SET);
        Decorate(id, spv::Decoration::Binding, spec.binding);
        Name(id, spec.name);
        if (profile.supported_spirv >= 0x00010400) {
            interfaces.push_back(id);
        }
        bindless_heap_images[static_cast<size_t>(spec.type)] = {
            .id = id,
            .image_type = image_type,
            .pointer_type = pointer_type,
            .sampled_type = sampled_type,
        };
        if (spec.type == TextureType::Color2D) {
            bindless_heap_images[static_cast<size_t>(TextureType::Color2DRect)] =
                bindless_heap_images[static_cast<size_t>(TextureType::Color2D)];
        }
    }
}

void EmitContext::DefineImages(const Info& info, u32& binding, u32& scaling_index) {
    images.reserve(info.image_descriptors.size());
    for (const ImageDescriptor& desc : info.image_descriptors) {
        const Id sampled_type{desc.format == ImageFormat::R64_UINT ? U64 : desc.is_integer ? U32[1] : F32[1]};
        const Id image_type{ImageType(*this, desc, sampled_type)};
        const Id pointer_type{TypePointer(spv::StorageClass::UniformConstant, image_type)};
        const Id id{AddGlobalVariable(pointer_type, spv::StorageClass::UniformConstant)};
        Decorate(id, spv::Decoration::Binding, binding);
        Decorate(id, spv::Decoration::DescriptorSet, 0U);
        Name(id, NameOf(stage, desc, "img"));
        if (info.requires_coherent_image_memory) {
            Decorate(id, spv::Decoration::Coherent);
        }
        images.push_back({
            .id = id,
            .image_type = image_type,
            .pointer_type = pointer_type,
            .count = desc.count,
            .is_integer = desc.is_integer,
        });
        if (profile.supported_spirv >= 0x00010400) {
            interfaces.push_back(id);
        }
        ++binding;
        ++scaling_index;
    }
}

void EmitContext::DefineInputs(const IR::Program& program) {
    const Info& info{program.info};
    const VaryingState loads{info.loads.mask | info.passthrough.mask};

    if (info.uses_workgroup_id) {
        workgroup_id = DefineInput(*this, U32[3], false, spv::BuiltIn::WorkgroupId);
    }
    if (info.uses_local_invocation_id) {
        local_invocation_id = DefineInput(*this, U32[3], false, spv::BuiltIn::LocalInvocationId);
    }
    if (info.uses_invocation_id) {
        invocation_id = DefineInput(*this, U32[1], false, spv::BuiltIn::InvocationId);
    }
    if (info.uses_invocation_info &&
        (stage == Shader::Stage::TessellationControl || stage == Shader::Stage::TessellationEval)) {
        patch_vertices_in = DefineInput(*this, U32[1], false, spv::BuiltIn::PatchVertices);
    }
    if (info.uses_sample_id) {
        sample_id = DefineInput(*this, U32[1], false, spv::BuiltIn::SampleId);
        if (stage == Stage::Fragment) {
            Decorate(sample_id, spv::Decoration::Flat);
        }
    }
    if (info.uses_is_helper_invocation) {
        is_helper_invocation = DefineInput(*this, U1, false, spv::BuiltIn::HelperInvocation);
    }
    if (info.uses_subgroup_mask && profile.SupportsSubgroupStage(stage)) {
        subgroup_mask_eq = DefineInput(*this, U32[4], false, spv::BuiltIn::SubgroupEqMaskKHR);
        subgroup_mask_lt = DefineInput(*this, U32[4], false, spv::BuiltIn::SubgroupLtMaskKHR);
        subgroup_mask_le = DefineInput(*this, U32[4], false, spv::BuiltIn::SubgroupLeMaskKHR);
        subgroup_mask_gt = DefineInput(*this, U32[4], false, spv::BuiltIn::SubgroupGtMaskKHR);
        subgroup_mask_ge = DefineInput(*this, U32[4], false, spv::BuiltIn::SubgroupGeMaskKHR);
        if (stage == Stage::Fragment) {
            Decorate(subgroup_mask_eq, spv::Decoration::Flat);
            Decorate(subgroup_mask_lt, spv::Decoration::Flat);
            Decorate(subgroup_mask_le, spv::Decoration::Flat);
            Decorate(subgroup_mask_gt, spv::Decoration::Flat);
            Decorate(subgroup_mask_ge, spv::Decoration::Flat);
        }
    }
    if ((info.uses_fswzadd || info.uses_subgroup_invocation_id || info.uses_subgroup_shuffles ||
         (profile.UseSubgroupBallotReduction() && info.uses_subgroup_vote) ||
         (profile.warp_size_potentially_larger_than_guest &&
          (info.uses_subgroup_vote || info.uses_subgroup_mask))) &&
        profile.SupportsSubgroupStage(stage)) {
        AddCapability(spv::Capability::GroupNonUniform);
        subgroup_local_invocation_id =
            DefineInput(*this, U32[1], false, spv::BuiltIn::SubgroupLocalInvocationId);
        if (stage == Stage::Fragment) {
            Decorate(subgroup_local_invocation_id, spv::Decoration::Flat);
        }
    }
    if (info.uses_fswzadd) {
        const Id f32_one{Const(1.0f)};
        const Id f32_minus_one{Const(-1.0f)};
        const Id f32_zero{Const(0.0f)};
        fswzadd_lut_a = ConstantComposite(F32[4], f32_minus_one, f32_one, f32_minus_one, f32_zero);
        fswzadd_lut_b =
            ConstantComposite(F32[4], f32_minus_one, f32_minus_one, f32_one, f32_minus_one);
    }
    if (loads[IR::Attribute::PrimitiveId]) {
        primitive_id = DefineInput(*this, U32[1], false, spv::BuiltIn::PrimitiveId);
        if (stage == Stage::Fragment) {
            Decorate(primitive_id, spv::Decoration::Flat);
        }
    }
    if (loads[IR::Attribute::Layer]) {
        AddCapability(spv::Capability::Geometry);
        layer = DefineInput(*this, U32[1], false, spv::BuiltIn::Layer);
        Decorate(layer, spv::Decoration::Flat);
    }
    if (loads.AnyComponent(IR::Attribute::PositionX)) {
        const bool is_fragment{stage == Stage::Fragment};
        if (!is_fragment && profile.has_broken_spirv_position_input) {
            need_input_position_indirect = true;

            const Id input_position_struct = TypeStruct(F32[4]);
            input_position = DefineInput(*this, input_position_struct, true);

            MemberDecorate(input_position_struct, 0, spv::Decoration::BuiltIn,
                           static_cast<unsigned>(spv::BuiltIn::Position));
            Decorate(input_position_struct, spv::Decoration::Block);
        } else {
            const spv::BuiltIn built_in{is_fragment ? spv::BuiltIn::FragCoord
                                                    : spv::BuiltIn::Position};
            input_position = DefineInput(*this, F32[4], true, built_in);

            if (profile.support_geometry_shader_passthrough) {
                if (info.passthrough.AnyComponent(IR::Attribute::PositionX)) {
                    Decorate(input_position, spv::Decoration::PassthroughNV);
                }
            }
        }
    }
    if (runtime_info.clip_distance_varying_input) {
        for (size_t i = 0; i < input_clip_distance_varyings.size(); ++i) {
            const Id varying = DefineInput(*this, F32[4], true);
            Decorate(varying, spv::Decoration::Location, runtime_info.clip_distance_locations[i]);
            input_clip_distance_varyings[i] = varying;
        }
    }
    if (loads[IR::Attribute::InstanceId]) {
        if (profile.support_vertex_instance_id) {
            instance_id = DefineInput(*this, U32[1], true, spv::BuiltIn::InstanceId);
            if (loads[IR::Attribute::BaseInstance]) {
                base_instance = DefineInput(*this, U32[1], true, spv::BuiltIn::BaseInstance);
            }
        } else {
            instance_index = DefineInput(*this, U32[1], true, spv::BuiltIn::InstanceIndex);
            base_instance = DefineInput(*this, U32[1], true, spv::BuiltIn::BaseInstance);
        }
    } else if (loads[IR::Attribute::BaseInstance]) {
        base_instance = DefineInput(*this, U32[1], true, spv::BuiltIn::BaseInstance);
    }
    if (loads[IR::Attribute::VertexId]) {
        if (profile.support_vertex_instance_id) {
            vertex_id = DefineInput(*this, U32[1], true, spv::BuiltIn::VertexId);
            if (loads[IR::Attribute::BaseVertex]) {
                base_vertex = DefineInput(*this, U32[1], true, spv::BuiltIn::BaseVertex);
            }
        } else {
            vertex_index = DefineInput(*this, U32[1], true, spv::BuiltIn::VertexIndex);
            base_vertex = DefineInput(*this, U32[1], true, spv::BuiltIn::BaseVertex);
        }
    } else if (loads[IR::Attribute::BaseVertex]) {
        base_vertex = DefineInput(*this, U32[1], true, spv::BuiltIn::BaseVertex);
    }
    if (loads[IR::Attribute::DrawID]) {
        draw_index = DefineInput(*this, U32[1], true, spv::BuiltIn::DrawIndex);
    }
    if (loads[IR::Attribute::FrontFace]) {
        front_face = DefineInput(*this, U1, true, spv::BuiltIn::FrontFacing);
    }
    if (loads[IR::Attribute::PointSpriteS] || loads[IR::Attribute::PointSpriteT]) {
        point_coord = DefineInput(*this, F32[2], true, spv::BuiltIn::PointCoord);
    }
    if (loads[IR::Attribute::TessellationEvaluationPointU] ||
        loads[IR::Attribute::TessellationEvaluationPointV]) {
        tess_coord = DefineInput(*this, F32[3], false, spv::BuiltIn::TessCoord);
    }
    for (size_t index = 0; index < IR::NUM_GENERICS; ++index) {
        const AttributeType input_type{runtime_info.generic_input_types[index]};
        if (!runtime_info.previous_stage_stores.Generic(index)) {
            continue;
        }
        if (!loads.Generic(index)) {
            continue;
        }
        if (input_type == AttributeType::Disabled) {
            continue;
        }
        const Id type{GetAttributeType(*this, input_type)};
        const Id id{DefineInput(*this, type, true)};
        Decorate(id, spv::Decoration::Location, static_cast<u32>(index));
        Name(id, fmt::format("in_attr{}", index));
        input_generics[index] = GetAttributeInfo(*this, input_type, id);

        if (info.passthrough.Generic(index) && profile.support_geometry_shader_passthrough) {
            Decorate(id, spv::Decoration::PassthroughNV);
        }
        if (stage != Stage::Fragment) {
            continue;
        }
        const bool is_integer = input_type == AttributeType::SignedInt ||
                                input_type == AttributeType::UnsignedInt;
        input_generics[index].flat = is_integer || info.interpolation[index] == Interpolation::Flat;
        if (runtime_info.per_primitive_generics.test(index)) {
            // Written per primitive by a mesh program (B4, S15.44 5c): constant over the primitive, no interpolation.
            // Only this case adds the capability, so a fragment after a vertex or geometry program is unchanged.
            AddExtension("SPV_EXT_mesh_shader");
            AddCapability(spv::Capability::MeshShadingEXT);
            Decorate(id, spv::Decoration::PerPrimitiveEXT);
            if (is_integer) {
                Decorate(id, spv::Decoration::Flat);
            }
            continue;
        }
        if (is_integer) {
            Decorate(id, spv::Decoration::Flat);
        } else {
            switch (info.interpolation[index]) {
            case Interpolation::Smooth:
                break;
            case Interpolation::NoPerspective:
                Decorate(id, spv::Decoration::NoPerspective);
                break;
            case Interpolation::Flat:
                Decorate(id, spv::Decoration::Flat);
                break;
            }
        }
    }
    if (stage == Stage::TessellationEval) {
        if (info.loads_tess_level_outer) {
            const Id type{TypeArray(F32[1], Const(4U))};
            input_tess_level_outer = DefineInput(*this, type, false, spv::BuiltIn::TessLevelOuter);
            Decorate(input_tess_level_outer, spv::Decoration::Patch);
        }
        if (info.loads_tess_level_inner) {
            const Id type{TypeArray(F32[1], Const(2U))};
            input_tess_level_inner = DefineInput(*this, type, false, spv::BuiltIn::TessLevelInner);
            Decorate(input_tess_level_inner, spv::Decoration::Patch);
        }
        for (size_t index = 0; index < info.uses_patches.size(); ++index) {
            if (!info.uses_patches[index]) {
                continue;
            }
            const Id id{DefineInput(*this, F32[4], false)};
            Decorate(id, spv::Decoration::Patch);
            Decorate(id, spv::Decoration::Location, static_cast<u32>(index));
            patches[index] = id;
        }
    }
}

void EmitContext::DefineOutputs(const IR::Program& program) {
    const Info& info{program.info};
    if (stage == Stage::Task || stage == Stage::Mesh) {
        return; // DefineMesh
    }
    const std::optional<u32> invocations{program.invocations};
    if (runtime_info.convert_depth_mode || info.stores.AnyComponent(IR::Attribute::PositionX) ||
        stage == Stage::VertexB) {
        output_position = DefineOutput(*this, F32[4], invocations, spv::BuiltIn::Position);
    }
    if (info.stores[IR::Attribute::PointSize] || runtime_info.fixed_state_point_size) {
        if (stage == Stage::Fragment) {
            throw NotImplementedException("Storing PointSize in fragment stage");
        }
        output_point_size = DefineOutput(*this, F32[1], invocations, spv::BuiltIn::PointSize);
    }
    if (info.stores.ClipDistances()) {
        if (stage == Stage::Fragment) {
            throw NotImplementedException("Storing ClipDistance in fragment stage");
        }
        if (runtime_info.clip_distance_varying_output) {
            const Id zero_vector = ConstantComposite(
                F32[4], f32_zero_value, f32_zero_value, f32_zero_value, f32_zero_value);
            for (size_t i = 0; i < output_clip_distance_varyings.size(); ++i) {
                const std::optional<Id> initializer =
                    stage == Stage::TessellationControl ? std::nullopt : std::optional{zero_vector};
                const Id varying = DefineOutput(*this, F32[4], invocations, {}, initializer);
                Decorate(varying, spv::Decoration::Location,
                         runtime_info.clip_distance_locations[i]);
                output_clip_distance_varyings[i] = varying;
            }
        } else if (profile.max_user_clip_distances > 0) {
            AddCapability(spv::Capability::ClipDistance);
            const u32 used{(std::min)(profile.max_user_clip_distances, 8u)};
            const std::array<Id, 8> zero{f32_zero_value, f32_zero_value, f32_zero_value,
                                         f32_zero_value, f32_zero_value, f32_zero_value,
                                         f32_zero_value, f32_zero_value};
            const Id type{TypeArray(F32[1], Const(used))};
            const std::optional<Id> initializer =
                stage == Stage::TessellationControl
                    ? std::nullopt
                    : std::optional{ConstantComposite(type, std::span(zero).first(used))};
            clip_distances =
                DefineOutput(*this, type, invocations, spv::BuiltIn::ClipDistance, initializer);
        }
    }
    if (info.stores[IR::Attribute::Layer] &&
        (profile.support_viewport_index_layer_non_geometry || stage == Stage::Geometry)) {
        if (stage == Stage::Fragment) {
            throw NotImplementedException("Storing Layer in fragment stage");
        }
        layer = DefineOutput(*this, U32[1], invocations, spv::BuiltIn::Layer);
    }
    if (info.stores[IR::Attribute::ViewportIndex] &&
        (profile.support_viewport_index_layer_non_geometry || stage == Stage::Geometry)) {
        if (stage == Stage::Fragment) {
            throw NotImplementedException("Storing ViewportIndex in fragment stage");
        }
        viewport_index = DefineOutput(*this, U32[1], invocations, spv::BuiltIn::ViewportIndex);
    }
    if (info.stores[IR::Attribute::ViewportMask] && profile.support_viewport_mask) {
        viewport_mask = DefineOutput(*this, TypeArray(U32[1], Const(1u)), std::nullopt,
                                     spv::BuiltIn::ViewportMaskNV);
    }
    for (size_t index = 0; index < IR::NUM_GENERICS; ++index) {
        if (info.stores.Generic(index)) {
            DefineGenericOutput(*this, index, invocations);
        }
    }
    switch (stage) {
    case Stage::TessellationControl:
        if (info.stores_tess_level_outer || info.loads_tess_level_outer) {
            const Id type{TypeArray(F32[1], Const(4U))};
            output_tess_level_outer =
                DefineOutput(*this, type, std::nullopt, spv::BuiltIn::TessLevelOuter);
            Decorate(output_tess_level_outer, spv::Decoration::Patch);
        }
        if (info.stores_tess_level_inner || info.loads_tess_level_inner) {
            const Id type{TypeArray(F32[1], Const(2U))};
            output_tess_level_inner =
                DefineOutput(*this, type, std::nullopt, spv::BuiltIn::TessLevelInner);
            Decorate(output_tess_level_inner, spv::Decoration::Patch);
        }
        for (size_t index = 0; index < info.uses_patches.size(); ++index) {
            if (!info.uses_patches[index]) {
                continue;
            }
            const Id id{DefineOutput(*this, F32[4], std::nullopt)};
            Decorate(id, spv::Decoration::Patch);
            Decorate(id, spv::Decoration::Location, static_cast<u32>(index));
            patches[index] = id;
        }
        break;
    case Stage::Fragment:
        for (u32 index = 0; index < 8; ++index) {
            const bool need_dual_source = runtime_info.dual_source_blend && index <= 1;
            if (!need_dual_source && !info.stores_frag_color[index] &&
                !profile.need_declared_frag_colors) {
                continue;
            }
            const Id type{GetAttributeType(*this, runtime_info.color_output_types[index])};
            frag_color[index] = DefineOutput(*this, type, std::nullopt);
            // Correct mapping for dual-source blending
            if (runtime_info.dual_source_blend && index <= 1) {
                Decorate(frag_color[index], spv::Decoration::Location, 0u);
                Decorate(frag_color[index], spv::Decoration::Index, index);
                Name(frag_color[index], index == 0 ? "frag_color0" : "frag_color0_secondary");
            } else {
                Decorate(frag_color[index], spv::Decoration::Location, index);
                Name(frag_color[index], fmt::format("frag_color{}", index));
            }
        }
        if (info.stores_frag_depth) {
            frag_depth = DefineOutput(*this, F32[1], std::nullopt);
            Decorate(frag_depth, spv::Decoration::BuiltIn, spv::BuiltIn::FragDepth);
        }
        if (info.stores_sample_mask) {
            const Id array_type{TypeArray(U32[1], Const(1U))};
            sample_mask = DefineOutput(*this, array_type, std::nullopt);
            Decorate(sample_mask, spv::Decoration::BuiltIn, spv::BuiltIn::SampleMask);
        }
        break;
    default:
        break;
    }
}

} // namespace Shader::Backend::SPIRV
