// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <bit>
#include <optional>
#include <queue>
#include <unordered_set>
#include "common/container/unordered_map.h"
#include <tuple>
#include <limits>
#include <boost/container/small_vector.hpp>
#include <fmt/format.h>
#include <string>

#include "common/log_budget.h"
#include "common/logging.h"
#include "common/scope_exit.h"
#include "common/settings.h"
#include "shader_recompiler/byte_addressed_image.h"
#include "shader_recompiler/environment.h"
#include "shader_recompiler/frontend/ir/basic_block.h"
#include "shader_recompiler/frontend/ir/breadth_first_search.h"
#include "shader_recompiler/frontend/ir/ir_emitter.h"
#include "shader_recompiler/host_translate_info.h"
#include "shader_recompiler/ir_opt/passes.h"
#include "shader_recompiler/ir_opt/buffer_texture.h"
#include "shader_recompiler/shader_info.h"

namespace Shader::Optimization {
namespace {
struct TextureInst {
    ConstBufferAddr cbuf;
    IR::Inst* inst;
    IR::Block* block;
};

using TextureInstVector = boost::container::small_vector<TextureInst, 24>;

const IR::Block* ConditionalHeader(const IR::Block* body) {
    const auto predecessors{body->ImmPredecessors()};
    const auto successors{body->ImmSuccessors()};
    if (predecessors.size() != 1 || successors.size() != 1) return nullptr;
    const IR::Block* const header{predecessors[0]};
    const auto targets{header->ImmSuccessors()};
    if (targets.size() != 2 || targets[0] != body || targets[1] != successors[0] ||
        targets[1]->ImmPredecessors().size() != 2 || header->empty() ||
        header->back().GetOpcode() != IR::Opcode::ConditionRef) {
        return nullptr;
    }
    return header;
}

std::pair<IR::Value, bool> Condition(IR::Value value) {
    bool negated{};
    while (const IR::Inst* inst = value.TryInstRecursive()) {
        if (inst->GetOpcode() == IR::Opcode::LogicalNot) negated = !negated;
        else if (inst->GetOpcode() != IR::Opcode::ConditionRef) break;
        value = inst->Arg(0);
    }
    return {value.Resolve(), negated};
}

IR::Value ResolveConditionalPhi(IR::Value value, const IR::Block* block) {
    if (!value.Resolve().IsPhi() || !(block = ConditionalHeader(block))) return value;
    const auto [condition, negated]{Condition(block->back().Arg(0))};
    boost::container::small_vector<const IR::Block*, 16> visited;
    while (value.Resolve().IsPhi() && std::ranges::find(visited, block) == visited.end()) {
        visited.push_back(block);
        const IR::Inst* const phi{value.InstRecursive()};
        const auto predecessors{block->ImmPredecessors()};
        if (predecessors.size() == 1) {
            block = predecessors[0];
            continue;
        }
        if (predecessors.size() != 2 || phi->NumArgs() != 2) break;
        const IR::Block* body{predecessors[0]};
        const IR::Block* header{ConditionalHeader(body)};
        if (header != predecessors[1]) {
            body = predecessors[1];
            header = ConditionalHeader(body);
            if (header != predecessors[0]) break;
        }
        const auto [other_condition, other_negated]{Condition(header->back().Arg(0))};
        if (condition == other_condition && (phi->PhiBlock(0) == header || phi->PhiBlock(0) == body)) {
            const IR::Block* const incoming{negated == other_negated ? body : header};
            value = phi->Arg(phi->PhiBlock(0) == incoming ? 0 : 1);
        }
        block = header;
    }
    return value;
}

constexpr u32 DESCRIPTOR_SIZE = 8;
constexpr u32 DESCRIPTOR_SIZE_SHIFT = u32(std::countr_zero(DESCRIPTOR_SIZE));
constexpr u32 DESCRIPTOR_MAX_COUNT = 1024;

std::optional<u32> AlignedDynamicOffsetShift(const IR::Value& root) {
    boost::container::small_vector<IR::Value, 16> pending{root.Resolve()};
    std::unordered_set<const IR::Inst*> visited;
    u32 common_shift = 31;
    bool found_dynamic = false;
    u32 budget = 64;
    while (!pending.empty()) {
        if (!budget--) {
            return std::nullopt;
        }
        const IR::Value cur = pending.back().Resolve();
        pending.pop_back();
        if (cur.IsImmediate()) {
            if (cur.Type() != IR::Type::U32) {
                return std::nullopt;
            }
            const u32 c = cur.U32();
            if (c == 0) {
                continue;
            }
            const u32 tz = static_cast<u32>(std::countr_zero(c));
            if (tz < DESCRIPTOR_SIZE_SHIFT) {
                return std::nullopt;
            }
            common_shift = (std::min)(common_shift, tz);
            continue;
        }
        const IR::Inst* const inst = cur.TryInstRecursive();
        if (!inst) {
            return std::nullopt;
        }
        switch (inst->GetOpcode()) {
        case IR::Opcode::UndefU32:
            continue;
        case IR::Opcode::Phi:
            if (!visited.insert(inst).second) {
                continue;
            }
            for (size_t i = 0; i < inst->NumArgs(); ++i) {
                pending.push_back(inst->Arg(i));
            }
            break;
        case IR::Opcode::ShiftLeftLogical32: {
            const IR::Value shift = inst->Arg(1).Resolve();
            if (!shift.IsImmediate() || shift.U32() < DESCRIPTOR_SIZE_SHIFT || shift.U32() >= 31) {
                return std::nullopt;
            }
            common_shift = (std::min)(common_shift, shift.U32());
            found_dynamic = true;
            break;
        }
        case IR::Opcode::IAdd32:
            if (!visited.insert(inst).second) {
                continue;
            }
            pending.push_back(inst->Arg(0));
            pending.push_back(inst->Arg(1));
            break;
        default:
            return std::nullopt;
        }
    }
    if (!found_dynamic || common_shift < DESCRIPTOR_SIZE_SHIFT || common_shift >= 31) {
        return std::nullopt;
    }
    return common_shift;
}

u32 DynamicDescriptorSizeShift(const IR::U32& dynamic_offset) {
    if (const auto shift = AlignedDynamicOffsetShift(dynamic_offset)) {
        return *shift;
    }
    return DESCRIPTOR_SIZE_SHIFT;
}

u32 DynamicDescriptorCount(u32 base_offset, u32 size_shift, u32 max_descriptors) {
    auto const descriptor_limit = (std::max)(1U, max_descriptors);
    auto const max_cbuf_bytes = 16 * descriptor_limit;
    if (size_shift >= 31 || base_offset >= max_cbuf_bytes)
        return 1;
    auto const stride = 1U << size_shift;
    auto const available = max_cbuf_bytes - base_offset;
    if (available < DESCRIPTOR_SIZE)
        return 1;
    auto const available_count = 1U + (available - DESCRIPTOR_SIZE) / stride;
    return std::min(descriptor_limit, available_count);
}

u32 SaturatingSub(u32 lhs, u32 rhs) {
    return lhs > rhs ? lhs - rhs : 0;
}

template <typename T>
[[nodiscard]] u32 StaticDescriptorCount(T const& descriptors) noexcept {
    return std::accumulate(descriptors.cbegin(), descriptors.cend(), 0U, [](auto const& acc, auto const& e) {
        return acc + (e.count <= 1 ? e.count : 0);
    });
}

u32 DynamicSampledTextureCap(const Info& info, const HostTranslateInfo& host_info, u32 dynamic_arrays) {
    auto const sampled_limit = (std::max)(1U, std::min(host_info.max_per_stage_descriptor_sampled_images,
                                                       host_info.max_descriptor_set_sampled_images));
    auto const resource_limit = (std::max)(1U, host_info.max_per_stage_resources);
    if (dynamic_arrays > 0) {
        auto const sampled_static_count = StaticDescriptorCount(info.texture_buffer_descriptors) + StaticDescriptorCount(info.texture_descriptors);
        auto const resource_static_count =
            NumDescriptors(info.constant_buffer_descriptors)
            + (info.dynamic_storage_pool_size > 0 ? 1U : 0U)
            + NumDescriptors(info.storage_buffers_descriptors)
            + info.dynamic_storage_pool_size
            + sampled_static_count + NumDescriptors(info.image_buffer_descriptors)
            + NumDescriptors(info.image_descriptors);
        auto const sampled_budget = SaturatingSub(sampled_limit, sampled_static_count);
        auto const resource_budget = SaturatingSub(resource_limit, resource_static_count);
        auto const sampled_cap = sampled_budget / dynamic_arrays;
        auto const resource_cap = resource_budget / dynamic_arrays;
        return (std::max)(1U, (std::min)(sampled_cap, resource_cap));
    }
    return (std::min)({DESCRIPTOR_MAX_COUNT, sampled_limit, resource_limit});
}

IR::Opcode IndexedInstruction(const IR::Inst& inst) {
    switch (inst.GetOpcode()) {
    case IR::Opcode::BindlessImageSampleImplicitLod:
    case IR::Opcode::BoundImageSampleImplicitLod:
        return IR::Opcode::ImageSampleImplicitLod;
    case IR::Opcode::BoundImageSampleExplicitLod:
    case IR::Opcode::BindlessImageSampleExplicitLod:
        return IR::Opcode::ImageSampleExplicitLod;
    case IR::Opcode::BoundImageSampleDrefImplicitLod:
    case IR::Opcode::BindlessImageSampleDrefImplicitLod:
        return IR::Opcode::ImageSampleDrefImplicitLod;
    case IR::Opcode::BoundImageSampleDrefExplicitLod:
    case IR::Opcode::BindlessImageSampleDrefExplicitLod:
        return IR::Opcode::ImageSampleDrefExplicitLod;
    case IR::Opcode::BindlessImageGather:
    case IR::Opcode::BoundImageGather:
        return IR::Opcode::ImageGather;
    case IR::Opcode::BindlessImageGatherDref:
    case IR::Opcode::BoundImageGatherDref:
        return IR::Opcode::ImageGatherDref;
    case IR::Opcode::BindlessImageFetch:
    case IR::Opcode::BoundImageFetch:
        return IR::Opcode::ImageFetch;
    case IR::Opcode::BoundImageQueryDimensions:
    case IR::Opcode::BindlessImageQueryDimensions:
        return IR::Opcode::ImageQueryDimensions;
    case IR::Opcode::BoundImageQueryLod:
    case IR::Opcode::BindlessImageQueryLod:
        return IR::Opcode::ImageQueryLod;
    case IR::Opcode::BoundImageGradient:
    case IR::Opcode::BindlessImageGradient:
        return IR::Opcode::ImageGradient;
    case IR::Opcode::BoundImageRead:
    case IR::Opcode::BindlessImageRead:
        return IR::Opcode::ImageRead;
    case IR::Opcode::BoundImageWrite:
    case IR::Opcode::BindlessImageWrite:
        return IR::Opcode::ImageWrite;
    case IR::Opcode::BoundImageAtomicIAdd32:
    case IR::Opcode::BindlessImageAtomicIAdd32:
        return IR::Opcode::ImageAtomicIAdd32;
    case IR::Opcode::BoundImageAtomicSMin32:
    case IR::Opcode::BindlessImageAtomicSMin32:
        return IR::Opcode::ImageAtomicSMin32;
    case IR::Opcode::BoundImageAtomicUMin32:
    case IR::Opcode::BindlessImageAtomicUMin32:
        return IR::Opcode::ImageAtomicUMin32;
    case IR::Opcode::BoundImageAtomicSMax32:
    case IR::Opcode::BindlessImageAtomicSMax32:
        return IR::Opcode::ImageAtomicSMax32;
    case IR::Opcode::BoundImageAtomicUMax32:
    case IR::Opcode::BindlessImageAtomicUMax32:
        return IR::Opcode::ImageAtomicUMax32;
    case IR::Opcode::BoundImageAtomicInc32:
    case IR::Opcode::BindlessImageAtomicInc32:
        return IR::Opcode::ImageAtomicInc32;
    case IR::Opcode::BoundImageAtomicDec32:
    case IR::Opcode::BindlessImageAtomicDec32:
        return IR::Opcode::ImageAtomicDec32;
    case IR::Opcode::BoundImageAtomicAnd32:
    case IR::Opcode::BindlessImageAtomicAnd32:
        return IR::Opcode::ImageAtomicAnd32;
    case IR::Opcode::BoundImageAtomicOr32:
    case IR::Opcode::BindlessImageAtomicOr32:
        return IR::Opcode::ImageAtomicOr32;
    case IR::Opcode::BoundImageAtomicXor32:
    case IR::Opcode::BindlessImageAtomicXor32:
        return IR::Opcode::ImageAtomicXor32;
    case IR::Opcode::BoundImageAtomicExchange32:
    case IR::Opcode::BindlessImageAtomicExchange32:
        return IR::Opcode::ImageAtomicExchange32;
    case IR::Opcode::BoundImageAtomicIAdd64:
    case IR::Opcode::BindlessImageAtomicIAdd64:
        return IR::Opcode::ImageAtomicIAdd64;
    case IR::Opcode::BoundImageAtomicSMin64:
    case IR::Opcode::BindlessImageAtomicSMin64:
        return IR::Opcode::ImageAtomicSMin64;
    case IR::Opcode::BoundImageAtomicUMin64:
    case IR::Opcode::BindlessImageAtomicUMin64:
        return IR::Opcode::ImageAtomicUMin64;
    case IR::Opcode::BoundImageAtomicSMax64:
    case IR::Opcode::BindlessImageAtomicSMax64:
        return IR::Opcode::ImageAtomicSMax64;
    case IR::Opcode::BoundImageAtomicUMax64:
    case IR::Opcode::BindlessImageAtomicUMax64:
        return IR::Opcode::ImageAtomicUMax64;
    case IR::Opcode::BoundImageAtomicAnd64:
    case IR::Opcode::BindlessImageAtomicAnd64:
        return IR::Opcode::ImageAtomicAnd64;
    case IR::Opcode::BoundImageAtomicOr64:
    case IR::Opcode::BindlessImageAtomicOr64:
        return IR::Opcode::ImageAtomicOr64;
    case IR::Opcode::BoundImageAtomicXor64:
    case IR::Opcode::BindlessImageAtomicXor64:
        return IR::Opcode::ImageAtomicXor64;
    case IR::Opcode::BoundImageAtomicExchange64:
    case IR::Opcode::BindlessImageAtomicExchange64:
        return IR::Opcode::ImageAtomicExchange64;
    default:
        return IR::Opcode::Void;
    }
}

bool IsImageAtomic64Opcode(IR::Opcode opcode) {
    switch (opcode) {
    case IR::Opcode::ImageAtomicIAdd64:
    case IR::Opcode::ImageAtomicSMin64:
    case IR::Opcode::ImageAtomicUMin64:
    case IR::Opcode::ImageAtomicSMax64:
    case IR::Opcode::ImageAtomicUMax64:
    case IR::Opcode::ImageAtomicAnd64:
    case IR::Opcode::ImageAtomicOr64:
    case IR::Opcode::ImageAtomicXor64:
    case IR::Opcode::ImageAtomicExchange64:
        return true;
    default:
        return false;
    }
}

bool IsStorageImageOpcode(IR::Opcode opcode) {
    switch (opcode) {
    case IR::Opcode::ImageRead:
    case IR::Opcode::ImageAtomicIAdd32:
    case IR::Opcode::ImageAtomicSMin32:
    case IR::Opcode::ImageAtomicUMin32:
    case IR::Opcode::ImageAtomicSMax32:
    case IR::Opcode::ImageAtomicUMax32:
    case IR::Opcode::ImageAtomicInc32:
    case IR::Opcode::ImageAtomicDec32:
    case IR::Opcode::ImageAtomicAnd32:
    case IR::Opcode::ImageAtomicOr32:
    case IR::Opcode::ImageAtomicXor32:
    case IR::Opcode::ImageAtomicExchange32:
    case IR::Opcode::ImageAtomicIAdd64:
    case IR::Opcode::ImageAtomicSMin64:
    case IR::Opcode::ImageAtomicUMin64:
    case IR::Opcode::ImageAtomicSMax64:
    case IR::Opcode::ImageAtomicUMax64:
    case IR::Opcode::ImageAtomicAnd64:
    case IR::Opcode::ImageAtomicOr64:
    case IR::Opcode::ImageAtomicXor64:
    case IR::Opcode::ImageAtomicExchange64:
    case IR::Opcode::ImageWrite:
        return true;
    default:
        return false;
    }
}

u32 DynamicSampledTextureArrayCount(const TextureInstVector& to_replace) {
    u32 count{};
    for (const TextureInst& inst : to_replace) {
        const auto flags{inst.inst->Flags<IR::TextureInstInfo>()};
        if (inst.cbuf.count > 1 && !IsStorageImageOpcode(IndexedInstruction(*inst.inst)) &&
            flags.type != TextureType::Buffer) {
            ++count;
        }
    }
    return count;
}

bool IsBindless(const IR::Inst& inst) {
    switch (inst.GetOpcode()) {
    case IR::Opcode::BindlessImageSampleImplicitLod:
    case IR::Opcode::BindlessImageSampleExplicitLod:
    case IR::Opcode::BindlessImageSampleDrefImplicitLod:
    case IR::Opcode::BindlessImageSampleDrefExplicitLod:
    case IR::Opcode::BindlessImageGather:
    case IR::Opcode::BindlessImageGatherDref:
    case IR::Opcode::BindlessImageFetch:
    case IR::Opcode::BindlessImageQueryDimensions:
    case IR::Opcode::BindlessImageQueryLod:
    case IR::Opcode::BindlessImageGradient:
    case IR::Opcode::BindlessImageRead:
    case IR::Opcode::BindlessImageWrite:
    case IR::Opcode::BindlessImageAtomicIAdd32:
    case IR::Opcode::BindlessImageAtomicSMin32:
    case IR::Opcode::BindlessImageAtomicUMin32:
    case IR::Opcode::BindlessImageAtomicSMax32:
    case IR::Opcode::BindlessImageAtomicUMax32:
    case IR::Opcode::BindlessImageAtomicInc32:
    case IR::Opcode::BindlessImageAtomicDec32:
    case IR::Opcode::BindlessImageAtomicAnd32:
    case IR::Opcode::BindlessImageAtomicOr32:
    case IR::Opcode::BindlessImageAtomicXor32:
    case IR::Opcode::BindlessImageAtomicExchange32:
    case IR::Opcode::BindlessImageAtomicIAdd64:
    case IR::Opcode::BindlessImageAtomicSMin64:
    case IR::Opcode::BindlessImageAtomicUMin64:
    case IR::Opcode::BindlessImageAtomicSMax64:
    case IR::Opcode::BindlessImageAtomicUMax64:
    case IR::Opcode::BindlessImageAtomicAnd64:
    case IR::Opcode::BindlessImageAtomicOr64:
    case IR::Opcode::BindlessImageAtomicXor64:
    case IR::Opcode::BindlessImageAtomicExchange64:
        return true;
    case IR::Opcode::BoundImageSampleImplicitLod:
    case IR::Opcode::BoundImageSampleExplicitLod:
    case IR::Opcode::BoundImageSampleDrefImplicitLod:
    case IR::Opcode::BoundImageSampleDrefExplicitLod:
    case IR::Opcode::BoundImageGather:
    case IR::Opcode::BoundImageGatherDref:
    case IR::Opcode::BoundImageFetch:
    case IR::Opcode::BoundImageQueryDimensions:
    case IR::Opcode::BoundImageQueryLod:
    case IR::Opcode::BoundImageGradient:
    case IR::Opcode::BoundImageRead:
    case IR::Opcode::BoundImageWrite:
    case IR::Opcode::BoundImageAtomicIAdd32:
    case IR::Opcode::BoundImageAtomicSMin32:
    case IR::Opcode::BoundImageAtomicUMin32:
    case IR::Opcode::BoundImageAtomicSMax32:
    case IR::Opcode::BoundImageAtomicUMax32:
    case IR::Opcode::BoundImageAtomicInc32:
    case IR::Opcode::BoundImageAtomicDec32:
    case IR::Opcode::BoundImageAtomicAnd32:
    case IR::Opcode::BoundImageAtomicOr32:
    case IR::Opcode::BoundImageAtomicXor32:
    case IR::Opcode::BoundImageAtomicExchange32:
    case IR::Opcode::BoundImageAtomicIAdd64:
    case IR::Opcode::BoundImageAtomicSMin64:
    case IR::Opcode::BoundImageAtomicUMin64:
    case IR::Opcode::BoundImageAtomicSMax64:
    case IR::Opcode::BoundImageAtomicUMax64:
    case IR::Opcode::BoundImageAtomicAnd64:
    case IR::Opcode::BoundImageAtomicOr64:
    case IR::Opcode::BoundImageAtomicXor64:
    case IR::Opcode::BoundImageAtomicExchange64:
        return false;
    default:
        throw InvalidArgument("Invalid opcode {}", inst.GetOpcode());
    }
}

bool IsTextureInstruction(const IR::Inst& inst) {
    return IndexedInstruction(inst) != IR::Opcode::Void;
}
// Per-pass caches

static inline u32 ReadCbufCached(Environment& env, u32 index, u32 offset) {
    const CbufWordKey k{index, offset};
    if (auto it = env.cbuf_word_cache.find(k); it != env.cbuf_word_cache.end())
        return it->second;
    const u32 v = env.ReadCbufValue(index, offset);
    env.cbuf_word_cache.emplace(k, v);
    return v;
}

static inline u32 GetTextureHandleCached(Environment& env, const ConstBufferAddr& cbuf) {
    // Must all be uniquely different variables
    // If has secondary, then it will be cbuf.secondary_{index|offset}, else its 0.
    // So we can just hand it out the raw variable without using sec_idx or sec_off
    // because comparing 0 against 0 will yield true.
    const HandleKey hk{cbuf.index, cbuf.offset, cbuf.shift_left, cbuf.secondary_index, cbuf.secondary_offset, cbuf.secondary_shift_left, cbuf.count, cbuf.has_secondary};
    if (auto it = env.handle_cache.find(hk); it != env.handle_cache.end())
        return it->second;
    const u32 sec_idx = cbuf.has_secondary ? cbuf.secondary_index  : cbuf.index;
    const u32 sec_off = cbuf.has_secondary ? cbuf.secondary_offset : cbuf.offset;
    const u32 lhs = ReadCbufCached(env, cbuf.index, cbuf.offset) << cbuf.shift_left;
    const u32 rhs = ReadCbufCached(env, sec_idx, sec_off) << cbuf.secondary_shift_left;
    const u32 handle = lhs | rhs;
    env.handle_cache.emplace(hk, handle);
    return handle;
}

// Cached variants of existing helpers
static inline TextureType ReadTextureTypeCached(Environment& env, const ConstBufferAddr& cbuf) {
    return env.ReadTextureType(GetTextureHandleCached(env, cbuf));
}
static inline TexturePixelFormat ReadTexturePixelFormatCached(Environment& env,
                                                                const ConstBufferAddr& cbuf) {
    return env.ReadTexturePixelFormat(GetTextureHandleCached(env, cbuf));
}
static inline bool IsTexturePixelFormatIntegerCached(Environment& env,
                                                        const ConstBufferAddr& cbuf) {
    return env.IsTexturePixelFormatInteger(GetTextureHandleCached(env, cbuf));
}


bool IsMemoryLoad(IR::Opcode opcode) {
    switch (opcode) {
    case IR::Opcode::LoadGlobalU8:
    case IR::Opcode::LoadGlobalS8:
    case IR::Opcode::LoadGlobalU16:
    case IR::Opcode::LoadGlobalS16:
    case IR::Opcode::LoadGlobal32:
    case IR::Opcode::LoadGlobal64:
    case IR::Opcode::LoadGlobal128:
    case IR::Opcode::LoadStorageU8:
    case IR::Opcode::LoadStorageS8:
    case IR::Opcode::LoadStorageU16:
    case IR::Opcode::LoadStorageS16:
    case IR::Opcode::LoadStorage32:
    case IR::Opcode::LoadStorage64:
    case IR::Opcode::LoadStorage128:
    case IR::Opcode::LoadLocal:
    case IR::Opcode::LoadSharedU8:
    case IR::Opcode::LoadSharedS8:
    case IR::Opcode::LoadSharedU16:
    case IR::Opcode::LoadSharedS16:
    case IR::Opcode::LoadSharedU32:
    case IR::Opcode::LoadSharedU64:
    case IR::Opcode::LoadSharedU128:
        return true;
    default:
        return false;
    }
}

bool IsFloatValue(const IR::Inst& inst) {
    constexpr IR::Type floats{IR::Type::F16 | IR::Type::F32 | IR::Type::F64 | IR::Type::F16x2 |
                              IR::Type::F16x3 | IR::Type::F16x4 | IR::Type::F32x2 |
                              IR::Type::F32x3 | IR::Type::F32x4 | IR::Type::F64x2 |
                              IR::Type::F64x3 | IR::Type::F64x4};
    return (inst.Type() & floats) != IR::Type::Void;
}

bool ReadsCbufAtDynamicOffset(const IR::Value& value) {
    const IR::Value resolved{value.Resolve()};
    if (resolved.IsImmediate()) {
        return false;
    }
    const IR::Inst* const inst{resolved.InstRecursive()};
    return inst->GetOpcode() == IR::Opcode::GetCbufU32 && !inst->Arg(1).Resolve().IsImmediate();
}

// Active combinators (BitwiseOr32/ShiftLeftLogical32/BitwiseAnd32) currently being tracked, so a
// cyclic Phi -> BitwiseOr32(Phi, sampler) cannot recurse infinitely.
thread_local std::unordered_set<const IR::Inst*> g_active_track;

struct TrackContext {
    bool hit_cycle{};
    bool block_dependent{};
};

bool IsSelectOpcode(IR::Opcode op) {
    switch (op) {
    case IR::Opcode::SelectU1:
    case IR::Opcode::SelectU8:
    case IR::Opcode::SelectU16:
    case IR::Opcode::SelectU32:
    case IR::Opcode::SelectU64:
    case IR::Opcode::SelectF16:
    case IR::Opcode::SelectF32:
    case IR::Opcode::SelectF64:
        return true;
    default:
        return false;
    }
}

std::optional<ConstBufferAddr> Track(const IR::Value& value, Environment& env, const HostTranslateInfo& host_info, const IR::Block* block, TrackContext& ctx);
static inline std::optional<ConstBufferAddr> TrackCached(const IR::Value& v, Environment& env, const HostTranslateInfo& host_info, const IR::Block* block, TrackContext* parent_ctx = nullptr) {
    const IR::Value resolved{ResolveConditionalPhi(v, block)};
    if (resolved != v && parent_ctx) {
        parent_ctx->block_dependent = true;
    }
    if (const IR::Inst* key = resolved.TryInstRecursive(); key && !resolved.Resolve().IsPhi()) {
        if (auto it = env.track_cache.find(key); it != env.track_cache.end()) {
            return it->second;
        }
        TrackContext local_ctx{};
        auto found = Track(resolved, env, host_info, block, local_ctx);
        if (parent_ctx) {
            parent_ctx->hit_cycle |= local_ctx.hit_cycle;
            parent_ctx->block_dependent |= local_ctx.block_dependent;
        }
        if (!local_ctx.hit_cycle && !local_ctx.block_dependent) {
            env.track_cache.emplace(key, found);
        }
        return found;
    }
    TrackContext local_ctx{};
    auto found = Track(resolved, env, host_info, block, local_ctx);
    if (parent_ctx) {
        parent_ctx->hit_cycle |= local_ctx.hit_cycle;
        parent_ctx->block_dependent |= local_ctx.block_dependent;
    }
    return found;
}

std::optional<ConstBufferAddr> TryGetConstBuffer(const IR::Inst* inst, Environment& env, const HostTranslateInfo& host_info, const IR::Block* block, TrackContext& ctx);

std::optional<ConstBufferAddr> Track(const IR::Value& value, Environment& env, const HostTranslateInfo& host_info, const IR::Block* block, TrackContext& ctx) {
    // S18-B2 + lichii texture_pass.cpp: a constant buffer read whose address is not handled, a
    // memory load (whose operands are an address, not a handle), a texture sample result, or
    // floating-point math is never descended into. When a register is reused across CFG arms in a
    // Phi (e.g. a cbuf handle on one arm and a storage load or float on another), skipping those
    // non-handle arms still resolves the cbuf handle without following load addresses.
    const IR::Value start{ResolveConditionalPhi(value, block)};
    if (start != value) {
        ctx.block_dependent = true;
    }
    if (start.IsImmediate()) {
        return std::nullopt;
    }
    const IR::Inst* const start_inst{start.InstRecursive()};
    if (start_inst->Type() == IR::Type::U1) {
        return std::nullopt;
    }
    std::unordered_set<const IR::Inst*> visited;
    std::queue<const IR::Inst*> queue;
    queue.push(start_inst);
    visited.insert(start_inst);
    const auto resolve_fn = [block](IR::Value operand) { return ResolveConditionalPhi(operand, block); };
    while (!queue.empty()) {
        const IR::Inst* const inst{queue.front()};
        queue.pop();
        if (g_active_track.contains(inst)) {
            ctx.hit_cycle = true;
            continue;
        }
        if (inst != start_inst && inst->GetOpcode() != IR::Opcode::Phi) {
            if (auto it = env.track_cache.find(inst); it != env.track_cache.end()) {
                if (it->second) {
                    return it->second;
                }
                continue;
            }
        }
        if (const std::optional result = TryGetConstBuffer(inst, env, host_info, block, ctx)) {
            return result;
        }
        // table[dynamic] | word or loaded_handle | word: the non-table word alone is not the handle.
        if (inst->GetOpcode() == IR::Opcode::BitwiseOr32) {
            if (ReadsCbufAtDynamicOffset(inst->Arg(0)) || ReadsCbufAtDynamicOffset(inst->Arg(1))) {
                return std::nullopt;
            }
            if (BufferTexture::ContainsLoadedHandle(inst->Arg(0), resolve_fn) ||
                BufferTexture::ContainsLoadedHandle(inst->Arg(1), resolve_fn)) {
                continue;
            }
        }
        if (inst->GetOpcode() == IR::Opcode::GetCbufU32 ||
            inst->GetOpcode() == IR::Opcode::GetCbufU32x2 ||
            IsMemoryLoad(inst->GetOpcode()) ||
            IsTextureInstruction(*inst) ||
            IsFloatValue(*inst) ||
            inst->Type() == IR::Type::U1) {
            continue;
        }
        const size_t first_arg = IsSelectOpcode(inst->GetOpcode()) ? 1 : 0;
        for (size_t arg = first_arg; arg < inst->NumArgs(); ++arg) {
            const IR::Value raw_arg{inst->Arg(arg)};
            const IR::Value arg_value{ResolveConditionalPhi(raw_arg, block)};
            if (arg_value != raw_arg) {
                ctx.block_dependent = true;
            }
            if (arg_value.IsImmediate()) {
                continue;
            }
            const IR::Inst* const arg_inst{arg_value.InstRecursive()};
            if (arg_inst->Type() == IR::Type::U1) {
                continue;
            }
            if (visited.insert(arg_inst).second) {
                queue.push(arg_inst);
            }
        }
    }
    return std::nullopt;
}

std::optional<u32> TryGetConstant(IR::Value& value, Environment& env) {
    const IR::Inst* inst = value.InstRecursive();
    if (inst->GetOpcode() != IR::Opcode::GetCbufU32) {
        return std::nullopt;
    }
    const IR::Value index{inst->Arg(0)};
    const IR::Value offset{inst->Arg(1)};
    if (!index.IsImmediate()) {
        return std::nullopt;
    }
    if (!offset.IsImmediate()) {
        return std::nullopt;
    }
    const auto index_number = index.U32();
    if (index_number != 1) {
        return std::nullopt;
    }
    const auto offset_number = offset.U32();
    return ReadCbufCached(env, index_number, offset_number);
}

std::optional<ConstBufferAddr> TryGetConstBuffer(const IR::Inst* inst, Environment& env, const HostTranslateInfo& host_info, const IR::Block* block, TrackContext& ctx) {
    switch (inst->GetOpcode()) {
    default:
        return std::nullopt;
    case IR::Opcode::BitwiseOr32: {
        if (!g_active_track.insert(inst).second) {
            ctx.hit_cycle = true;
            return std::nullopt;
        }
        SCOPE_EXIT { g_active_track.erase(inst); };
        std::optional lhs{TrackCached(inst->Arg(0), env, host_info, block, &ctx)};
        std::optional rhs{TrackCached(inst->Arg(1), env, host_info, block, &ctx)};
        if (!lhs || !rhs) {
            return std::nullopt;
        }
        if (lhs->has_secondary || rhs->has_secondary) {
            return std::nullopt;
        }
        if (lhs->count > 1 && rhs->count > 1) {
            return std::nullopt;
        }
        // Keep a dynamic array on the primary side and a fixed word (count == 1) on the secondary
        // side; all pipeline consumers read secondary as a single unindexed u32 (lichii texture_pass.cpp).
        if (rhs->count > 1 ||
            (lhs->count == 1 &&
             (lhs->shift_left > 0 || lhs->index > rhs->index || lhs->offset > rhs->offset))) {
            std::swap(lhs, rhs);
        }
        return ConstBufferAddr{
            .index = lhs->index,
            .offset = lhs->offset,
            .shift_left = lhs->shift_left,
            .secondary_index = rhs->index,
            .secondary_offset = rhs->offset,
            .secondary_shift_left = rhs->shift_left,
            .dynamic_offset = lhs->dynamic_offset,
            .count = lhs->count,
            .has_secondary = true,
        };
    }
    case IR::Opcode::ShiftLeftLogical32: {
        const IR::Value shift{inst->Arg(1)};
        if (!shift.IsImmediate()) {
            return std::nullopt;
        }
        if (!g_active_track.insert(inst).second) {
            ctx.hit_cycle = true;
            return std::nullopt;
        }
        SCOPE_EXIT { g_active_track.erase(inst); };
        std::optional lhs{TrackCached(inst->Arg(0), env, host_info, block, &ctx)};
        if (lhs) {
            lhs->shift_left = shift.U32();
        }
        return lhs;
    }
    case IR::Opcode::BitwiseAnd32: {
        IR::Value op1{inst->Arg(0)};
        IR::Value op2{inst->Arg(1)};
        if (op1.IsImmediate()) {
            std::swap(op1, op2);
        }
        if (!op2.IsImmediate() && !op1.IsImmediate()) {
            do {
                auto try_index = TryGetConstant(op1, env);
                if (try_index) {
                    op1 = op2;
                    op2 = IR::Value{*try_index};
                    break;
                }
                auto try_index_2 = TryGetConstant(op2, env);
                if (try_index_2) {
                    op2 = IR::Value{*try_index_2};
                    break;
                }
                return std::nullopt;
            } while (false);
        }
        if (!g_active_track.insert(inst).second) {
            ctx.hit_cycle = true;
            return std::nullopt;
        }
        SCOPE_EXIT { g_active_track.erase(inst); };
        std::optional lhs{TrackCached(op1, env, host_info, block, &ctx)};
        if (lhs) {
            lhs->shift_left = static_cast<u32>(std::countr_zero(op2.U32()));
        }
        return lhs;
    }
    case IR::Opcode::GetCbufU32x2:
    case IR::Opcode::GetCbufU32:
        break;
    }
    const IR::Value index{inst->Arg(0)};
    const IR::Value offset{inst->Arg(1)};
    if (!index.IsImmediate()) {
        // Reading a bindless texture from variable indices is valid
        // but not supported here at the moment
        return std::nullopt;
    }
    if (offset.IsImmediate()) {
        return ConstBufferAddr{
            .index = index.U32(),
            .offset = offset.U32(),
            .shift_left = 0,
            .secondary_index = 0,
            .secondary_offset = 0,
            .secondary_shift_left = 0,
            .dynamic_offset = {},
            .count = 1,
            .has_secondary = false,
        };
    }
    IR::Inst* const offset_inst{offset.InstRecursive()};
    u32 base_offset{};
    IR::U32 dynamic_offset{offset};
    // S18 D1: c[b][x << s] (or a Phi/sum of aligned dynamic offsets) is an array at offset 0 with a stride of 1 << s;
    // exact only for an immediate s the binding can step by (DynamicDescriptorSizeShift's range), else no array (S18-B2).
    if (offset_inst->GetOpcode() == IR::Opcode::ShiftLeftLogical32) {
        const IR::Value shift{offset_inst->Arg(1)};
        if (!shift.IsImmediate() || shift.U32() < DESCRIPTOR_SIZE_SHIFT || shift.U32() >= 31) {
            return std::nullopt;
        }
    } else if (offset_inst->GetOpcode() == IR::Opcode::Phi) {
        if (!AlignedDynamicOffsetShift(offset)) {
            return std::nullopt;
        }
    } else if (offset_inst->GetOpcode() == IR::Opcode::LoadSharedU32) {
        // Compute shaders may keep 4-byte-aligned cbuf texture-table offsets in shared memory
        // (base_offset 0, 4-byte stride via DESCRIPTOR_SIZE_SHIFT).
    } else if (offset_inst->GetOpcode() != IR::Opcode::IAdd32) {
        return std::nullopt;
    } else if (offset_inst->Arg(0).IsImmediate()) {
        base_offset = offset_inst->Arg(0).U32();
        dynamic_offset = IR::U32{offset_inst->Arg(1)};
    } else if (offset_inst->Arg(1).IsImmediate()) {
        base_offset = offset_inst->Arg(1).U32();
        dynamic_offset = IR::U32{offset_inst->Arg(0)};
    } else {
        return std::nullopt;
    }
    auto const size_shift = DynamicDescriptorSizeShift(dynamic_offset);
    auto const sampled_limit = (std::max)(1U, (std::min)(host_info.max_per_stage_descriptor_sampled_images,
                                                         host_info.max_descriptor_set_sampled_images));
    auto const resource_limit = (std::max)(1U, host_info.max_per_stage_resources);
    return ConstBufferAddr{
        .index = index.U32(),
        .offset = base_offset,
        .shift_left = 0,
        .secondary_index = 0,
        .secondary_offset = 0,
        .secondary_shift_left = 0,
        .dynamic_offset = dynamic_offset,
        .count = DynamicDescriptorCount(base_offset, size_shift, (std::min)({DESCRIPTOR_MAX_COUNT, sampled_limit, resource_limit})),
        .has_secondary = false,
    };
}

bool SupportsBindlessTextureHeap(const IR::Inst& inst) {
    const auto flags{inst.Flags<IR::TextureInstInfo>()};
    if (flags.type == TextureType::Buffer) {
        return false;
    }
    switch (inst.GetOpcode()) {
    case IR::Opcode::BindlessImageSampleImplicitLod:
    case IR::Opcode::BindlessImageSampleExplicitLod:
    case IR::Opcode::BindlessImageSampleDrefImplicitLod:
    case IR::Opcode::BindlessImageSampleDrefExplicitLod:
    case IR::Opcode::BindlessImageGather:
    case IR::Opcode::BindlessImageGatherDref:
    case IR::Opcode::BindlessImageFetch:
    case IR::Opcode::BindlessImageQueryDimensions:
    case IR::Opcode::BindlessImageQueryLod:
    case IR::Opcode::BindlessImageGradient:
        return true;
    default:
        return false;
    }
}

std::optional<TextureInst> MakeInst(Environment& env, IR::Program& program, IR::Block* block, IR::Inst& inst, const HostTranslateInfo& host_info, u32& buffer_references, u32& single_records, BufferTexture::Tracker& buffer_tracker) {
    ConstBufferAddr addr{};
    if (IsBindless(inst)) {
        const bool can_use_heap{host_info.support_bindless_texture_heap &&
                                SupportsBindlessTextureHeap(inst)};
        const IR::Value handle_value{ResolveConditionalPhi(inst.Arg(0), block)};
        if (const auto source = buffer_tracker.FindForUse(handle_value, block)) {
            if (!host_info.support_buffer_texture_handles)
                throw NotImplementedException("Buffer-backed textures on this renderer");
            auto flags = inst.Flags<IR::TextureInstInfo>();
            const bool query = inst.GetOpcode() == IR::Opcode::BindlessImageQueryDimensions;
            bool fallback_to_heap = false;
            if (query) {
                for (const auto* candidate : program.blocks) for (const auto& use : candidate->Instructions()) {
                    for (u32 arg = 0; arg < use.NumArgs(); ++arg) {
                        if (use.Arg(arg).Resolve() != IR::Value{&inst}) continue;
                        if (use.GetOpcode() == IR::Opcode::Identity) continue;
                        if (use.GetOpcode() != IR::Opcode::CompositeExtractU32x4 || arg != 0 ||
                            BufferTexture::Constant(use.Arg(1)) != 0U) {
                            if (can_use_heap) {
                                fallback_to_heap = true;
                                break;
                            }
                            throw NotImplementedException("Buffer-backed texture queries beyond width");
                        }
                    }
                    if (fallback_to_heap) break;
                }
                if (fallback_to_heap) return std::nullopt;
                flags.type.Assign(TextureType::Color2D);
                inst.SetFlags(flags);
            } else {
                switch (BufferTexture::Support(inst.GetOpcode(), flags.type, flags.is_depth != 0,
                                               host_info.support_null_descriptor)) {
                case BufferTexture::SampleSupport::Accepted:
                    break;
                case BufferTexture::SampleSupport::NeedsNullDescriptor:
                    if (can_use_heap) return std::nullopt;
                    throw NotImplementedException("Buffer-backed texture {} of type {}{} needs the null descriptor",
                                                  IR::NameOf(inst.GetOpcode()), static_cast<u32>(flags.type.Value()),
                                                  flags.is_depth ? " with depth" : "");
                case BufferTexture::SampleSupport::Refused:
                    if (can_use_heap) return std::nullopt;
                    throw NotImplementedException("Buffer-backed texture operation or type");
                }
            }
            if (source->cbuf_index >= Info::MAX_CBUFS || source->cbuf_offset > 0xfff0) {
                if (can_use_heap) return std::nullopt;
                throw NotImplementedException("Buffer-backed texture root descriptor bounds");
            }
            addr.index = source->cbuf_index;
            addr.offset = source->cbuf_offset;
            // S13c (native-shader-gaps.md S13.28): when the record index is made of constants and constant buffer words
            // it is the same for the whole draw, so the descriptor is one element and the pipeline reads the one record
            // the draw uses. The decision is by use, by UniformExpression of the index (the form mark of the Tracker is not
            // the proof) and by the size of its program; whatever else is a table, under a cap.
            u32 uniform_budget = 4096;
            std::vector<u32> index_code;
            u32 index_nodes = 0;
            if (BufferTexture::UniformExpression(source->index, uniform_budget) &&
                BufferTexture::BuildIndexProgram(source->index, index_code, index_nodes)) {
                auto& programs = program.info.index_programs;
                auto it = std::ranges::find(programs, index_code);
                if (it == programs.end()) it = programs.insert(programs.end(), std::move(index_code));
                addr.index_program = static_cast<u32>(it - programs.begin());
                addr.count = 1;
                // The size of the table is read at the draw, and is not part of what names the descriptor.
                addr.buffer_source = {source->offset, source->stride, 0, true, query};
                addr.buffer_source.handle_and_mask = source->handle_and_mask;
                addr.buffer_source.handle_umin = source->handle_umin;
                addr.buffer_source.handle_or_bits = source->handle_or_bits;
                addr.buffer_source.exclusions = buffer_tracker.Exclusions(*source, block,
                    [&](u32 bank, u32 offset) -> std::optional<u32> { return ReadCbufCached(env, bank, offset); });
                ++buffer_references;
                ++single_records;
                return TextureInst{addr, &inst, block};
            }
            const u32 size = ReadCbufCached(env, source->cbuf_index, source->cbuf_offset + 8);
            const u32 size_high = ReadCbufCached(env, source->cbuf_index, source->cbuf_offset + 12);
            // S13d (docs/native-shader-gaps.md S13.43, item 3): the table holds the records whose read words (the handle and
            // the active exclusion fields) end inside the buffer; the buffer may be shared with records of another stride,
            // so its size need not be a multiple of this one. The bind decodes each element against the same size, and an
            // element that is not a handle samples the null view (item 2). In 64 bits, narrowed only after every check.
            const auto exclusions = buffer_tracker.Exclusions(*source, block,
                [&](u32 bank, u32 offset) -> std::optional<u32> { return ReadCbufCached(env, bank, offset); });
            const auto table = BufferTexture::CountTableRecords(size, size_high, source->offset, source->stride, exclusions);
            const u64 elements = table.elements;
            const char* refusal = table.refusal;
            u32 limit = 0;
            const auto above = [&](u32 bound, const char* why) {
                if (refusal || elements <= bound) return;
                refusal = why;
                limit = bound;
            };
            above(host_info.max_buffer_texture_elements, "above the cap of table elements");
            above(host_info.max_per_stage_descriptor_sampled_images, "above the per-stage sampled image limit");
            above(host_info.max_descriptor_set_sampled_images, "above the descriptor set sampled image limit");
            above(host_info.max_descriptor_set_samplers, "above the descriptor set sampler limit");
            if (refusal) {
                if (can_use_heap) return std::nullopt;
                throw NotImplementedException("Buffer-backed texture array bounds or descriptor limits: table size {} bytes, stride {}, field {}, {} elements ({}{}); the record index is not the same for the whole draw",
                                              size, source->stride, source->offset, elements, refusal,
                                              limit ? fmt::format(", limit {}", limit) : std::string{});
            }
            addr.dynamic_offset = source->index;
            addr.count = static_cast<u32>(elements); // at most the cap, a u32
            addr.buffer_source = {source->offset, source->stride, size, true, query};
            addr.buffer_source.handle_and_mask = source->handle_and_mask;
            addr.buffer_source.handle_umin = source->handle_umin;
            addr.buffer_source.handle_or_bits = source->handle_or_bits;
            addr.buffer_source.exclusions = exclusions;
            ++buffer_references;
            return TextureInst{addr, &inst, block};
        }
        const auto format_handle_tree = [block](IR::Value root_val) {
            std::unordered_set<const IR::Inst*> seen;
            const auto fmt_node = [&](auto&& self, IR::Value v, u32 depth) -> std::string {
                v = ResolveConditionalPhi(v, block).Resolve();
                if (v.IsImmediate()) {
                    if (v.Type() == IR::Type::U32) return fmt::format("0x{:x}", v.U32());
                    if (v.Type() == IR::Type::U1) return v.U1() ? "true" : "false";
                    return "imm";
                }
                const auto* n = v.TryInstRecursive();
                if (!n) return "?";
                std::string name{IR::NameOf(n->GetOpcode())};
                if (depth == 0 || n->NumArgs() == 0) return name;
                if (!seen.insert(n).second) return name + "(...)";
                std::string out = name + "(";
                for (size_t i = 0; i < n->NumArgs() && i < 4; ++i) {
                    if (i != 0) out += ",";
                    out += self(self, n->Arg(i), depth - 1);
                }
                if (n->NumArgs() > 4) out += ",..";
                out += ")";
                return out;
            };
            return fmt_node(fmt_node, root_val, 8);
        };
        std::optional<ConstBufferAddr> track_addr;
        try {
            track_addr = TrackCached(handle_value, env, host_info, block);
        } catch (const NotImplementedException& error) {
            const auto* root = handle_value.TryInstRecursive();
            throw NotImplementedException("Texture handle expression {} after {} buffer references: {}",
                root ? IR::NameOf(root->GetOpcode()) : "immediate", buffer_references, error.what());
        }

        if (!track_addr) {
            if (can_use_heap) {
                return std::nullopt;
            }
            if (BufferTexture::ContainsLoadedHandle(
                    handle_value, [block](IR::Value v) { return ResolveConditionalPhi(v, block); })) {
                const auto& forms = buffer_tracker.Forms();
                throw NotImplementedException("Unresolved buffer-backed texture expression {} after {} references ({} recovered origins; forms acted on: {} next-record, {} uniform-wrapper, {} shift-product, {} address-select; wrappers refused for lack of a uniformity proof: {}; float arms accepted without an exclusion proof: {})",
                    format_handle_tree(handle_value), buffer_references, buffer_tracker.ResolvedCount(),
                    forms.next_record, forms.uniform_wrapper, forms.shift_product, forms.address_select, forms.refused_non_uniform,
                    forms.float_arms_accepted);
            }
            throw NotImplementedException("Failed to track bindless texture constant buffer ({})",
                                          format_handle_tree(handle_value));
        } else {
            addr = *track_addr;
        }
    } else {
        addr = ConstBufferAddr{
            .index = env.TextureBoundBuffer(),
            .offset = inst.Arg(0).U32(),
            .shift_left = 0,
            .secondary_index = 0,
            .secondary_offset = 0,
            .secondary_shift_left = 0,
            .dynamic_offset = {},
            .count = 1,
            .has_secondary = false,
        };
    }
    return TextureInst{
        .cbuf = addr,
        .inst = &inst,
        .block = block,
    };
}

u32 GetTextureHandle(Environment& env, const ConstBufferAddr& cbuf) {
    const u32 secondary_index{cbuf.has_secondary ? cbuf.secondary_index : cbuf.index};
    const u32 secondary_offset{cbuf.has_secondary ? cbuf.secondary_offset : cbuf.offset};
    const u32 lhs_raw{env.ReadCbufValue(cbuf.index, cbuf.offset) << cbuf.shift_left};
    const u32 rhs_raw{env.ReadCbufValue(secondary_index, secondary_offset)
                      << cbuf.secondary_shift_left};
    return lhs_raw | rhs_raw;
}

[[maybe_unused]] TextureType ReadTextureType(Environment& env, const ConstBufferAddr& cbuf) {
    return env.ReadTextureType(GetTextureHandle(env, cbuf));
}

[[maybe_unused]] TexturePixelFormat ReadTexturePixelFormat(Environment& env, const ConstBufferAddr& cbuf) {
    return env.ReadTexturePixelFormat(GetTextureHandle(env, cbuf));
}

[[maybe_unused]] bool IsTexturePixelFormatInteger(Environment& env, const ConstBufferAddr& cbuf) {
    return env.IsTexturePixelFormatInteger(GetTextureHandle(env, cbuf));
}

class Descriptors {
public:
    explicit Descriptors(TextureBufferDescriptors& texture_buffer_descriptors_,
                         ImageBufferDescriptors& image_buffer_descriptors_,
                         TextureDescriptors& texture_descriptors_,
                         ImageDescriptors& image_descriptors_)
        : texture_buffer_descriptors{texture_buffer_descriptors_},
          image_buffer_descriptors{image_buffer_descriptors_},
          texture_descriptors{texture_descriptors_}, image_descriptors{image_descriptors_} {}

    u32 Add(const TextureBufferDescriptor& desc) {
        return Add(texture_buffer_descriptors, desc, [&desc](const auto& existing) {
            return desc.cbuf_index == existing.cbuf_index &&
                   desc.cbuf_offset == existing.cbuf_offset &&
                   desc.shift_left == existing.shift_left &&
                   desc.secondary_cbuf_index == existing.secondary_cbuf_index &&
                   desc.secondary_cbuf_offset == existing.secondary_cbuf_offset &&
                   desc.secondary_shift_left == existing.secondary_shift_left &&
                   desc.count == existing.count && desc.size_shift == existing.size_shift &&
                   desc.has_secondary == existing.has_secondary;
        });
    }

    u32 Add(const ImageBufferDescriptor& desc) {
        const u32 index{Add(image_buffer_descriptors, desc, [&desc](const auto& existing) {
            return desc.format == existing.format && desc.cbuf_index == existing.cbuf_index &&
                   desc.cbuf_offset == existing.cbuf_offset && desc.count == existing.count &&
                   desc.size_shift == existing.size_shift;
        })};
        image_buffer_descriptors[index].is_written |= desc.is_written;
        image_buffer_descriptors[index].is_read |= desc.is_read;
        image_buffer_descriptors[index].is_integer |= desc.is_integer;
        return index;
    }

    u32 Add(const TextureDescriptor& desc) {
        const u32 index{Add(texture_descriptors, desc, [&desc](const auto& existing) {
            auto source = desc.buffer_source;
            auto existing_source = existing.buffer_source;
            source.exclusions = {};
            existing_source.exclusions = {};
            return desc.type == existing.type && desc.is_depth == existing.is_depth &&
                   desc.has_secondary == existing.has_secondary &&
                   desc.cbuf_index == existing.cbuf_index &&
                   desc.cbuf_offset == existing.cbuf_offset &&
                   desc.shift_left == existing.shift_left &&
                   desc.secondary_cbuf_index == existing.secondary_cbuf_index &&
                   desc.secondary_cbuf_offset == existing.secondary_cbuf_offset &&
                   desc.secondary_shift_left == existing.secondary_shift_left &&
                   desc.count == existing.count && desc.size_shift == existing.size_shift &&
                   desc.index_program == existing.index_program && source == existing_source;
        })};
        // A shared descriptor may exclude only records excluded by every use.
        for (auto& exclusion : texture_descriptors[index].buffer_source.exclusions) {
            if (std::ranges::find(desc.buffer_source.exclusions, exclusion) == desc.buffer_source.exclusions.end())
                exclusion = {};
        }
        // TODO: Read this from TIC
        texture_descriptors[index].is_multisample |= desc.is_multisample;
        texture_descriptors[index].is_integer |= desc.is_integer;
        return index;
    }

    u32 Add(const ImageDescriptor& desc) {
        const u32 index{Add(image_descriptors, desc, [&desc](const auto& existing) {
            return desc.type == existing.type && desc.format == existing.format &&
                   desc.cbuf_index == existing.cbuf_index &&
                   desc.cbuf_offset == existing.cbuf_offset && desc.count == existing.count &&
                   desc.size_shift == existing.size_shift;
        })};
        image_descriptors[index].is_written |= desc.is_written;
        image_descriptors[index].is_read |= desc.is_read;
        image_descriptors[index].is_integer |= desc.is_integer;
        image_descriptors[index].is_byte_addressed |= desc.is_byte_addressed;
        return index;
    }

private:
    template <typename Descriptors, typename Descriptor, typename Func>
    static u32 Add(Descriptors& descriptors, const Descriptor& desc, Func&& pred) {
        // TODO: Handle arrays
        const auto it{std::ranges::find_if(descriptors, pred)};
        if (it != descriptors.end()) {
            return static_cast<u32>(std::distance(descriptors.begin(), it));
        }
        descriptors.push_back(desc);
        return static_cast<u32>(descriptors.size()) - 1;
    }

    TextureBufferDescriptors& texture_buffer_descriptors;
    ImageBufferDescriptors& image_buffer_descriptors;
    TextureDescriptors& texture_descriptors;
    ImageDescriptors& image_descriptors;
};

// Expects the sample's descriptor to be assigned: the size query reads the same texture (and
// the same element of a descriptor array).
void PatchImageSampleImplicitLod(IR::Block& block, IR::Inst& inst) {
    IR::IREmitter ir{block, IR::Block::InstructionList::s_iterator_to(inst)};
    const auto info{inst.Flags<IR::TextureInstInfo>()};
    const IR::Value coord(inst.Arg(1));
    const IR::Value handle(inst.Arg(0).IsEmpty() ? IR::Value{ir.Imm32(0)} : inst.Arg(0));
    const IR::U32 lod{ir.Imm32(0)};
    const IR::U1 skip_mips{ir.Imm1(true)};
    const IR::Value texture_size = ir.ImageQueryDimension(handle, lod, skip_mips, info);
    inst.SetArg(
        1, ir.CompositeConstruct(
               ir.FPMul(IR::F32(ir.CompositeExtract(coord, 0)),
                        ir.FPRecip(ir.ConvertUToF(32, 32, ir.CompositeExtract(texture_size, 0)))),
               ir.FPMul(IR::F32(ir.CompositeExtract(coord, 1)),
                        ir.FPRecip(ir.ConvertUToF(32, 32, ir.CompositeExtract(texture_size, 1))))));
}

bool IsPixelFormatSNorm(TexturePixelFormat pixel_format) {
    switch (pixel_format) {
    case TexturePixelFormat::A8B8G8R8_SNORM:
    case TexturePixelFormat::R8G8_SNORM:
    case TexturePixelFormat::R8_SNORM:
    case TexturePixelFormat::R16G16B16A16_SNORM:
    case TexturePixelFormat::R16G16_SNORM:
    case TexturePixelFormat::R16_SNORM:
        return true;
    default:
        return false;
    }
}

void PatchTexelFetch(IR::Block& block, IR::Inst& inst, TexturePixelFormat pixel_format) {
    const auto it{IR::Block::InstructionList::s_iterator_to(inst)};
    IR::IREmitter ir{block, IR::Block::InstructionList::s_iterator_to(inst)};
    auto get_max_value = [pixel_format]() -> float {
        switch (pixel_format) {
        case TexturePixelFormat::A8B8G8R8_SNORM:
        case TexturePixelFormat::R8G8_SNORM:
        case TexturePixelFormat::R8_SNORM:
            return 1.f / (std::numeric_limits<char>::max)();
        case TexturePixelFormat::R16G16B16A16_SNORM:
        case TexturePixelFormat::R16G16_SNORM:
        case TexturePixelFormat::R16_SNORM:
            return 1.f / (std::numeric_limits<short>::max)();
        default:
            throw InvalidArgument("Invalid texture pixel format");
        }
    };

    const IR::Value new_inst{&*block.PrependNewInst(it, inst)};
    const IR::F32 x(ir.CompositeExtract(new_inst, 0));
    const IR::F32 y(ir.CompositeExtract(new_inst, 1));
    const IR::F32 z(ir.CompositeExtract(new_inst, 2));
    const IR::F32 w(ir.CompositeExtract(new_inst, 3));
    const IR::F16F32F64 max_value(ir.Imm32(get_max_value()));
    const IR::Value converted =
        ir.CompositeConstruct(ir.FPMul(ir.ConvertSToF(32, 32, ir.BitCast<IR::U32>(x)), max_value),
                              ir.FPMul(ir.ConvertSToF(32, 32, ir.BitCast<IR::U32>(y)), max_value),
                              ir.FPMul(ir.ConvertSToF(32, 32, ir.BitCast<IR::U32>(z)), max_value),
                              ir.FPMul(ir.ConvertSToF(32, 32, ir.BitCast<IR::U32>(w)), max_value));
    inst.ReplaceUsesWith(converted);
}

/// S13.2: the forms of buffer-backed handles that acted in this program, once per program and only when one did. A
/// refused program always says so; a resolved one goes through a budget (the first 8, then powers of two, the count in
/// the line), since one line per program filled the default log while shaders load (229 lines in a Bananza session).
void ReportBufferTextureForms(const BufferTexture::Tracker& tracker, u32 buffer_references, u32 single_records,
                              const char* outcome, bool refused) {
    const auto& forms = tracker.Forms();
    if (!forms.Any() && !buffer_references) {
        return;
    }
    static Common::LogBudget resolved_budget;
    u64 resolved_total = 0;
    if (!refused) {
        const auto note = resolved_budget.Next();
        if (!note.log) {
            return;
        }
        resolved_total = note.total;
    }
    LOG_INFO(Shader,
             "[BufferTexture] {} (program #{} with buffer handles resolved in this session; 0: refused): handle uses "
             "resolved through next-record {}, uniform-wrapper {}, shift-product {}, "
             "address-select {}; uniform wrappers refused for lack of a proof {}; float arms accepted without an exclusion "
             "proof {} (policy texture_handle_float_arm); {} of {} uses are one record read for each draw (S13c), the rest "
             "tables; tag exclusion searches stopped at a ceiling: candidates {}, full list {}, walk {}, evaluation {}",
             outcome, resolved_total, forms.next_record, forms.uniform_wrapper, forms.shift_product, forms.address_select,
             forms.refused_non_uniform, forms.float_arms_accepted, single_records, buffer_references,
             forms.exclusion_candidates_capped, forms.exclusion_list_full, forms.exclusion_walk_capped,
             forms.exclusion_evaluation_capped);
}
} // Anonymous namespace

void TexturePass(Environment& env, IR::Program& program, const HostTranslateInfo& host_info) {
    // reset per-pass caches
    env.cbuf_word_cache.clear();
    env.handle_cache.clear();
    env.track_cache.clear();
    TextureInstVector to_replace;
    u32 buffer_references{};
    u32 single_records{};
    u32 bindless_heap_uses{};
    // Policy texture_handle_float_arm (native-shader-gaps.md S15.21, S15.25): the host decides; off unless it says.
    BufferTexture::Tracker buffer_tracker{program, host_info.accept_float_handle_arm};
    for (IR::Block* const block : program.post_order_blocks) {
        env.track_cache.clear();
        for (IR::Inst& inst : block->Instructions()) {
            if (!IsTextureInstruction(inst)) {
                continue;
            }
            try {
                if (auto resolved = MakeInst(env, program, block, inst, host_info, buffer_references, single_records, buffer_tracker)) {
                    to_replace.push_back(std::move(*resolved));
                } else {
                    ++bindless_heap_uses;
                }
            } catch (...) {
                ReportBufferTextureForms(buffer_tracker, buffer_references, single_records, "program refused", true);
                throw;
            }
        }
    }
    if (bindless_heap_uses > 0) {
        static Common::LogBudget heap_budget;
        if (const auto note = heap_budget.Next(); note.log) {
            LOG_INFO(Shader,
                     "[BindlessHeap] program #{} routed {} unresolved bindless texture op(s) to Set 1 heap",
                     note.total, bindless_heap_uses);
        }
    }
    ReportBufferTextureForms(buffer_tracker, buffer_references, single_records, "handles resolved", false);
    // Sort instructions to visit textures by constant buffer index, then by offset
    std::ranges::sort(to_replace, [](const auto& a, const auto& b) {
        if (a.cbuf.index != b.cbuf.index) return a.cbuf.index < b.cbuf.index;
        return a.cbuf.offset < b.cbuf.offset;
    });
    Descriptors descriptors{
        program.info.texture_buffer_descriptors,
        program.info.image_buffer_descriptors,
        program.info.texture_descriptors,
        program.info.image_descriptors,
    };
    const u32 sampled_dynamic_cap = DynamicSampledTextureCap(program.info, host_info, DynamicSampledTextureArrayCount(to_replace));
    bool has_last_is_integer{false};
    u32 last_cbuf_index{};
    u32 last_cbuf_offset{};
    bool last_is_integer{false};
    const auto is_texture_pixel_format_integer{[&](const ConstBufferAddr& cbuf_addr) {
        if (has_last_is_integer && last_cbuf_index == cbuf_addr.index &&
            last_cbuf_offset == cbuf_addr.offset) {
            return last_is_integer;
        }
        last_is_integer = IsTexturePixelFormatIntegerCached(env, cbuf_addr);
        last_cbuf_index = cbuf_addr.index;
        last_cbuf_offset = cbuf_addr.offset;
        has_last_is_integer = true;
        return last_is_integer;
    }};
    for (TextureInst& texture_inst : to_replace) {
        // TODO: Handle arrays
        IR::Inst* const inst{texture_inst.inst};
        inst->ReplaceOpcode(IndexedInstruction(*inst));

        const auto& cbuf{texture_inst.cbuf};
        auto flags{inst->Flags<IR::TextureInstInfo>()};
        bool is_multisample{false};
        bool is_rect_sample{false};
        switch (inst->GetOpcode()) {
        case IR::Opcode::ImageQueryDimensions:
            if (!cbuf.buffer_source.enabled) flags.type.Assign(ReadTextureTypeCached(env, cbuf));
            inst->SetFlags(flags);
            break;
        case IR::Opcode::ImageSampleImplicitLod:
            if (flags.type != TextureType::Color2D) {
                break;
            }
            // Normalized once the descriptor is known (below).
            is_rect_sample = !cbuf.buffer_source.enabled &&
                             ReadTextureTypeCached(env, cbuf) == TextureType::Color2DRect;
            break;
        case IR::Opcode::ImageFetch:
            if (flags.type == TextureType::Color2D || flags.type == TextureType::Color2DRect ||
                flags.type == TextureType::ColorArray2D) {
                is_multisample = !inst->Arg(4).IsEmpty();
            } else {
                inst->SetArg(4, IR::U32{});
            }
            if (flags.type != TextureType::Color1D) {
                break;
            }
            if (ReadTextureTypeCached(env, cbuf) == TextureType::Buffer) {
                // Replace with the bound texture type only when it's a texture buffer
                // If the instruction is 1D and the bound type is 2D, don't change the code and let
                // the rasterizer robustness handle it
                // This happens on Fire Emblem: Three Houses
                flags.type.Assign(TextureType::Buffer);
            }
            break;
        default:
            break;
        }
        u32 index;
        u32 size_shift = cbuf.buffer_source.enabled ? 0U : cbuf.count > 1 ? DynamicDescriptorSizeShift(cbuf.dynamic_offset) : DESCRIPTOR_SIZE_SHIFT;
        u32 count = cbuf.count;
        switch (inst->GetOpcode()) {
        case IR::Opcode::ImageRead:
        case IR::Opcode::ImageAtomicIAdd32:
        case IR::Opcode::ImageAtomicSMin32:
        case IR::Opcode::ImageAtomicUMin32:
        case IR::Opcode::ImageAtomicSMax32:
        case IR::Opcode::ImageAtomicUMax32:
        case IR::Opcode::ImageAtomicInc32:
        case IR::Opcode::ImageAtomicDec32:
        case IR::Opcode::ImageAtomicAnd32:
        case IR::Opcode::ImageAtomicOr32:
        case IR::Opcode::ImageAtomicXor32:
        case IR::Opcode::ImageAtomicExchange32:
        case IR::Opcode::ImageAtomicIAdd64:
        case IR::Opcode::ImageAtomicSMin64:
        case IR::Opcode::ImageAtomicUMin64:
        case IR::Opcode::ImageAtomicSMax64:
        case IR::Opcode::ImageAtomicUMax64:
        case IR::Opcode::ImageAtomicAnd64:
        case IR::Opcode::ImageAtomicOr64:
        case IR::Opcode::ImageAtomicXor64:
        case IR::Opcode::ImageAtomicExchange64:
        case IR::Opcode::ImageWrite: {
            if (cbuf.has_secondary) {
                throw NotImplementedException("Unexpected separate sampler");
            }
            const bool is_written{inst->GetOpcode() != IR::Opcode::ImageRead};
            const bool is_read{inst->GetOpcode() != IR::Opcode::ImageWrite};
            if (flags.image_byte_address != 0) {
                if (inst->GetOpcode() != IR::Opcode::ImageWrite ||
                    flags.image_format != ImageFormat::R32_UINT ||
                    flags.type != TextureType::Color2D || count != 1) {
                    throw NotImplementedException("Byte-addressed image store descriptor mode");
                }
                const auto pixel_format{ReadTexturePixelFormatCached(env, cbuf)};
                const auto texture_type{ReadTextureTypeCached(env, cbuf)};
                const bool packed_r16{host_info.support_byte_addressed_r16 &&
                                      pixel_format == TexturePixelFormat::R16_FLOAT &&
                                      program.stage == Stage::Compute};
                if ((!IsByteAddressed32BitColorFormat(pixel_format) && !packed_r16) ||
                    (texture_type != TextureType::Color2D &&
                     texture_type != TextureType::Color2DRect)) {
                    throw NotImplementedException(
                        "Byte-addressed B32 image store format {} type {} cbuf {} offset {:#x} raw_handle {:#010x}",
                        static_cast<u32>(pixel_format), static_cast<u32>(texture_type),
                        cbuf.index, cbuf.offset, GetTextureHandleCached(env, cbuf));
                }
                IR::IREmitter ir{*texture_inst.block,
                                 IR::Block::InstructionList::s_iterator_to(*inst)};
                const auto coords{inst->Arg(1)};
                const IR::U32 x{ir.CompositeExtract(coords, 0)};
                const IR::U32 y{ir.CompositeExtract(coords, 1)};
                inst->SetArg(1, ir.CompositeConstruct(ir.ShiftRightArithmetic(x, ir.Imm32(2)), y));
            }
            const bool is_atomic_64{IsImageAtomic64Opcode(inst->GetOpcode())};
            const ImageFormat desc_format{is_atomic_64 ? ImageFormat::R64_UINT
                                                       : flags.image_format.Value()};
            const bool is_integer{is_atomic_64 || flags.image_byte_address != 0 ||
                                  is_texture_pixel_format_integer(cbuf)};
            if (flags.type == TextureType::Buffer) {
                index = descriptors.Add(ImageBufferDescriptor{
                    .format = desc_format,
                    .is_written = is_written,
                    .is_read = is_read,
                    .is_integer = is_integer,
                    .cbuf_index = cbuf.index,
                    .cbuf_offset = cbuf.offset,
                    .count = count,
                    .size_shift = size_shift,
                });
            } else {
                index = descriptors.Add(ImageDescriptor{
                    .type = flags.type,
                    .format = desc_format,
                    .is_written = is_written,
                    .is_read = is_read,
                    .is_integer = is_integer,
                    .is_byte_addressed = flags.image_byte_address != 0,
                    .cbuf_index = cbuf.index,
                    .cbuf_offset = cbuf.offset,
                    .count = count,
                    .size_shift = size_shift,
                });
            }
            break;
        }
        default:
            if (flags.type == TextureType::Buffer) {
                index = descriptors.Add(TextureBufferDescriptor{
                    .has_secondary = cbuf.has_secondary,
                    .cbuf_index = cbuf.index,
                    .cbuf_offset = cbuf.offset,
                    .shift_left = cbuf.shift_left,
                    .secondary_cbuf_index = cbuf.secondary_index,
                    .secondary_cbuf_offset = cbuf.secondary_offset,
                    .secondary_shift_left = cbuf.secondary_shift_left,
                    .count = count,
                    .size_shift = size_shift,
                });
            } else {
                if (!cbuf.buffer_source.enabled && count > sampled_dynamic_cap) {
                    // S16.16 M-4: an index past the host's cap reads the last element (the clamp below).
                    program.info.degradations.Record(Degradation::TextureArrayCapped);
                    count = sampled_dynamic_cap;
                }
                const bool is_integer{!cbuf.buffer_source.enabled && is_texture_pixel_format_integer(cbuf)};
                index = descriptors.Add(TextureDescriptor{
                    .type = flags.type,
                    .is_depth = flags.is_depth != 0,
                    .is_multisample = is_multisample,
                    .is_integer = is_integer,
                    .has_secondary = cbuf.has_secondary,
                    .cbuf_index = cbuf.index,
                    .cbuf_offset = cbuf.offset,
                    .shift_left = cbuf.shift_left,
                    .secondary_cbuf_index = cbuf.secondary_index,
                    .secondary_cbuf_offset = cbuf.secondary_offset,
                    .secondary_shift_left = cbuf.secondary_shift_left,
                    .count = count,
                    .size_shift = size_shift,
                    .buffer_source = cbuf.buffer_source,
                    .index_program = cbuf.index_program,
                });
                flags.is_integer.Assign(is_integer ? 1 : 0);
            }
            break;
        }
        flags.descriptor_index.Assign(index);
        inst->SetFlags(flags);

        if (count > 1) {
            program.info.degradations.Record(Degradation::DynamicTextureIndexClamped);
            const auto insert_point{IR::Block::InstructionList::s_iterator_to(*inst)};
            IR::IREmitter ir{*texture_inst.block, insert_point};
            const IR::U32 shift{ir.Imm32(size_shift)};
            // A buffer-backed table is indexed by the record number itself (no shift). It is clamped to the last element
            // as the classic array is: an index past the table reads the last element instead of indexing past the
            // descriptor array (undefined in Vulkan). That is a defined choice of the host, not what the console does
            // with such an index (docs/native-shader-gaps.md S13.43, item 1).
            inst->SetArg(0, cbuf.buffer_source.enabled ?
                IR::Value{ir.UMin(cbuf.dynamic_offset, ir.Imm32(count - 1))} :
                IR::Value{ir.UMin(ir.ShiftRightLogical(cbuf.dynamic_offset, shift), ir.Imm32(count - 1))});
        } else {
            inst->SetArg(0, IR::Value{});
        }
        if (is_rect_sample) {
            PatchImageSampleImplicitLod(*texture_inst.block, *texture_inst.inst);
        }

        if (!host_info.support_snorm_render_buffer && inst->GetOpcode() == IR::Opcode::ImageFetch &&
            flags.type == TextureType::Buffer) {
            const auto pixel_format = ReadTexturePixelFormatCached(env, cbuf);
            if (IsPixelFormatSNorm(pixel_format)) {
                PatchTexelFetch(*texture_inst.block, *texture_inst.inst, pixel_format);
            }
        }
    }
    if (std::ranges::any_of(program.info.texture_descriptors, [](const auto& desc) { return desc.buffer_source.enabled; })) {
        const u32 sampled = NumDescriptors(program.info.texture_descriptors) + NumDescriptors(program.info.texture_buffer_descriptors);
        const u32 resources = sampled + NumDescriptors(program.info.image_descriptors) +
            NumDescriptors(program.info.image_buffer_descriptors) + NumDescriptors(program.info.storage_buffers_descriptors) +
            program.info.dynamic_storage_pool_size + (program.info.dynamic_storage_pool_size > 0 ? 1U : 0U) + Info::MAX_CBUFS;
        if (sampled > host_info.max_per_stage_descriptor_sampled_images ||
            sampled > host_info.max_descriptor_set_sampled_images || sampled > host_info.max_descriptor_set_samplers ||
            resources > host_info.max_per_stage_resources)
            throw NotImplementedException("Buffer-backed texture aggregate descriptor limits");
    }
}

void JoinTextureInfo(Info& base, Info& source) {
    Descriptors descriptors{
        base.texture_buffer_descriptors,
        base.image_buffer_descriptors,
        base.texture_descriptors,
        base.image_descriptors,
    };
    for (auto& desc : source.texture_buffer_descriptors) {
        descriptors.Add(desc);
    }
    for (auto& desc : source.image_buffer_descriptors) {
        descriptors.Add(desc);
    }
    for (u32 source_index = 0; source_index < source.texture_descriptors.size(); ++source_index) {
        const auto& desc = source.texture_descriptors[source_index];
        // The index program of a one-element buffer-backed descriptor is numbered in its own Info: it goes into the base
        // (once, whatever its number there) and the copy of the descriptor names it by the base's number (S13.28).
        TextureDescriptor joined = desc;
        if (desc.index_program != ~0U) {
            const auto& code = source.index_programs.at(desc.index_program);
            auto it = std::ranges::find(base.index_programs, code);
            if (it == base.index_programs.end()) it = base.index_programs.insert(base.index_programs.end(), code);
            joined.index_program = static_cast<u32>(it - base.index_programs.begin());
        }
        const u32 joined_index = descriptors.Add(joined);
        // The instructions of the source keep the descriptor numbers of their own program (nothing renumbers them when
        // the two vertex programs are merged), so a one-record descriptor that lands on another number would have its
        // uses sample the record of whatever descriptor has the old number: two uses of one table with indexes 2 and 7
        // would both read record 2. Refused until the instructions are renumbered (S13.33, S13c-B3); a descriptor that
        // keeps its number (the base had none before it, or had the same ones) is served by the same descriptor.
        if (desc.index_program != ~0U && joined_index != source_index) {
            LOG_INFO(Shader,
                     "[BufferTexture] program refused: joining two vertex programs moves the one-record descriptor {} "
                     "(CB{}+{:#x}, field {:#x}, stride {}) of the second to {}, and its uses are not renumbered",
                     source_index, desc.cbuf_index, desc.cbuf_offset, desc.buffer_source.offset, desc.buffer_source.stride,
                     joined_index);
            throw NotImplementedException("Buffer-backed texture one-record descriptor {} of vertex B moves to {} when "
                                          "joined with vertex A (its uses are not renumbered)", source_index, joined_index);
        }
        // The mirror of it (S13.35): a buffer-backed table of the source that moves leaves its old number to a descriptor
        // of the base, and when that one is a one-record descriptor the table's uses, whose index changes inside the draw,
        // would index a descriptor of one element. The old number is the base's as it is now: a descriptor of the source
        // added later lands past it, or moves and is refused on its own. A table whose old number holds another table is
        // the older gap of the join (S13.29, item 7), not refused here.
        const bool onto_one_record = joined_index != source_index && desc.buffer_source.enabled &&
                                     source_index < base.texture_descriptors.size() &&
                                     base.texture_descriptors[source_index].index_program != ~0U;
        if (onto_one_record) {
            LOG_INFO(Shader,
                     "[BufferTexture] program refused: joining two vertex programs moves the buffer-backed descriptor {} "
                     "(CB{}+{:#x}, field {:#x}, stride {}) of the second to {} and leaves its number to a one-record "
                     "descriptor, and its uses are not renumbered",
                     source_index, desc.cbuf_index, desc.cbuf_offset, desc.buffer_source.offset, desc.buffer_source.stride,
                     joined_index);
            throw NotImplementedException("Buffer-backed texture descriptor {} of vertex B moves to {} when joined with "
                                          "vertex A and a one-record descriptor has its number (its uses are not renumbered)",
                                          source_index, joined_index);
        }
    }
    for (auto& desc : source.image_descriptors) {
        descriptors.Add(desc);
    }
    base.requires_coherent_image_memory |= source.requires_coherent_image_memory;
}

} // namespace Shader::Optimization
