// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <atomic>
#include <string_view>

#include "common/common_types.h"
#include "video_core/buffer_cache/storage_buffer_size.h"

namespace VideoCommon {

/// CQ2 (docs/gpu-contract-inventory.md 7.9.37, closed in 7.9.40): the memo of one binding position. It keeps the last
/// result computed for a key and gives it back only for an equal key. Every input of the computation that is not
/// constant for the cache is in the key; a key field that can change behind the cache's back (the mapping) is a
/// generation read BEFORE the computation (video_core/map_generation.h, reader protocol). Owned by the thread that binds
/// and updates the buffers (the GPU back thread, under the buffer cache mutex): no synchronization of its own.
template <class Key, class Value>
class BindingMemo {
public:
    [[nodiscard]] const Value* Find(const Key& key) const {
        return valid && stored_key == key ? &stored_value : nullptr;
    }

    void Store(const Key& key, const Value& value) {
        stored_key = key;
        stored_value = value;
        valid = true;
    }

    void Clear() {
        valid = false;
    }

    /// The key kept, or nullptr (docs/speed-round.md V10.3 item 2: why a lookup missed; statistics only).
    [[nodiscard]] const Key* StoredKey() const {
        return valid ? &stored_key : nullptr;
    }

private:
    Key stored_key{};
    Value stored_value{};
    bool valid{};
};

/// P2: the key of a native storage binding (BufferCache::NativeStorageBindingAt). Left out, with the reason (7.9-D18):
/// the native storage caps (read once in the cache constructor), the storage alignment and the maximum storage range
/// (device limits), and the cbuf index (it only appears in the log of a null binding, and a null result is never kept).
struct NativeStorageMemoKey {
    const void* channel{};
    size_t address_space{};
    u64 generation{}; ///< MemoryManager::CommandMapGeneration() read before the computation
    GPUVAddr pointer{};
    bool is_written{};
    NativeWriteReach::State reach_state{};
    u64 reach_bytes{};

    bool operator==(const NativeStorageMemoKey&) const = default;
};

/// P3: the key of the resolution of a storage binding (BufferCache::ResolveStorageBinding). The epoch is the
/// binding_epoch of the cache: looked up with the current one and stored with the one after the resolution (a buffer
/// it created is part of what is kept).
struct StorageResolveMemoKey {
    const void* channel{};
    size_t address_space{};
    u64 generation{}; ///< read before the resolution
    u64 epoch{};
    DAddr device_addr{};
    GPUVAddr gpu_addr{};
    u32 size{};
    bool is_written{};

    bool operator==(const StorageResolveMemoKey&) const = default;
};

/// P4: the key of a uniform buffer binding (BufferCache::BindGraphicsUniformBuffer). The kept value is the device
/// address; a hit also needs the binding to be still the one the memo left (checked by the caller).
struct UniformBindMemoKey {
    const void* channel{};
    size_t address_space{};
    u64 generation{}; ///< read before the translation
    u64 epoch{};
    GPUVAddr gpu_addr{};
    u32 size{};

    bool operator==(const UniformBindMemoKey&) const = default;
};

/// P4 (declared change of 7.9.37): uniform bindings whose GPU address does not translate, bound as null. Before CQ2 the
/// empty optional was dereferenced. The first 16 and then one in 4096 are logged.
inline std::atomic<u64> uniform_binding_unmapped{};
[[nodiscard]] inline bool ShouldLogUniformUnmapped(u64 total) {
    return total <= 16 || total % 4096 == 0;
}

/// P2 (7.9-D19): everything a native storage binding does besides its result, recorded by the computation and applied
/// by one function (BufferCache::ApplyNativeStorageEffects) on the computation and on a memo hit alike: the statistics
/// native_ssbo_*, the clip counter and its limited warning, and for a null result its counter and warning.
struct NativeStorageEffects {
    GPUVAddr gpu_addr{};
    u64 mapped_size{};
    u64 contiguous{};
    u64 limit{};
    u64 binding_size{}; ///< What is bound (FitNativeStorageRange::binding_size)
    u64 mark_size{};    ///< What a written binding marks
    bool is_written{};
    bool clipped{};
    bool by_extent{}; ///< The mark is the resolved write reach
    NativeWriteReach::State reach_state{};
    bool is_null{};
    NativeStorageNull null_reason{};

    bool operator==(const NativeStorageEffects&) const = default;
};

/// D24: which memo a verified hit (EDEN_BACK_THREAD_STATS=...,verify) found different from the computation.
enum class BindingMemoKind : u8 {
    NativeStorage,
    StorageResolution,
    Uniform,
    Count,
};

[[nodiscard]] constexpr std::string_view Name(BindingMemoKind kind) {
    switch (kind) {
    case BindingMemoKind::NativeStorage:
        return "native storage binding";
    case BindingMemoKind::StorageResolution:
        return "storage resolution";
    case BindingMemoKind::Uniform:
        return "uniform binding";
    case BindingMemoKind::Count:
        break;
    }
    return "unknown";
}

/// Process totals of verified hits that differed from the computation, by memo (shown in "Native storage bindings").
inline std::array<std::atomic<u64>, static_cast<size_t>(BindingMemoKind::Count)> binding_memo_mismatches{};

/// Counts one mismatch and returns whether it is the first of its memo (the only one logged in full).
[[nodiscard]] inline bool NoteBindingMemoMismatch(BindingMemoKind kind) {
    return ++binding_memo_mismatches[static_cast<size_t>(kind)] == 1;
}

} // namespace VideoCommon
