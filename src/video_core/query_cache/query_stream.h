// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <bit>
#include <cstdlib>
#include <deque>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <utility>

#include "common/common_types.h"
#include "video_core/query_cache/query_base.h"

namespace VideoCommon {

class StreamerInterface {
public:
    explicit StreamerInterface(size_t id_) : id{id_}, dependence_mask{}, dependent_mask{} {}
    virtual ~StreamerInterface() = default;

    virtual QueryBase* GetQuery(size_t id) = 0;

    /// Resource pressure may wait; call before taking cache locks, never from submission.
    virtual void PrepareCounter() {}

    virtual void StartCounter() {
        /* Do Nothing */
    }

    virtual void PauseCounter() {
        /* Do Nothing */
    }

    virtual void ResetCounter() {
        /* Do Nothing */
    }

    virtual void CloseCounter() {
        /* Do Nothing */
    }

    virtual bool HasPendingSync() const {
        return false;
    }

    virtual void PresyncWrites() {
        /* Do Nothing */
    }

    virtual void SyncWrites() {
        /* Do Nothing */
    }

    virtual size_t WriteCounter(VAddr address, bool has_timestamp, u32 value,
                                std::optional<u32> subreport = std::nullopt) = 0;

    virtual bool HasUnsyncedQueries() const {
        return false;
    }

    virtual void PushUnsyncedQueries() {
        /* Do Nothing */
    }

    virtual void PopUnsyncedQueries() {
        /* Do Nothing */
    }

    virtual void Free(size_t query_id) = 0;

    size_t GetId() const {
        return id;
    }

    u64 GetDependenceMask() const {
        return dependence_mask;
    }

    u64 GetDependentMask() const {
        return dependent_mask;
    }

    u64 GetAmendValue() const {
        return amend_value;
    }

    void SetAccumulationValue(u64 new_value) {
        accumulation_value = new_value;
    }

protected:
    void MakeDependent(StreamerInterface* depend_on) {
        dependence_mask |= 1ULL << depend_on->id;
        depend_on->dependent_mask |= 1ULL << id;
    }

    const size_t id;
    u64 dependence_mask;
    u64 dependent_mask;
    u64 amend_value{};
    u64 accumulation_value{};
};

template <typename QueryType>
class SimpleStreamer : public StreamerInterface {
public:
    explicit SimpleStreamer(size_t id_) : StreamerInterface{id_} {}
    SimpleStreamer(const SimpleStreamer&) = delete;
    SimpleStreamer& operator=(const SimpleStreamer&) = delete;

    ~SimpleStreamer() override {
        const size_t count = slot_count.load(std::memory_order_relaxed);
        size_t destroyed = 0;
        for (size_t chunk_index = 0; chunk_index < kMaxChunks; ++chunk_index) {
            QueryType* const chunk = chunks[chunk_index].load(std::memory_order_relaxed);
            if (chunk == nullptr) {
                continue;
            }
            const size_t chunk_cap = size_t{1} << (chunk_index + kBaseShift);
            const size_t in_chunk =
                destroyed < count ? (count - destroyed < chunk_cap ? count - destroyed : chunk_cap)
                                  : 0;
            for (size_t offset = 0; offset < in_chunk; ++offset) {
                std::destroy_at(chunk + offset);
            }
            destroyed += in_chunk;
            ::operator delete(chunk, std::align_val_t{alignof(QueryType)});
        }
    }

protected:
    // Fixed-directory power-of-2 chunks (64, 128, 256, ...): supports > 2^27 slots
    // (QueryLocation::query_id width) without reallocating an internal map while GetQuery
    // reads lock-free from another thread (e.g. GPUFencingThread).
    static constexpr size_t kBaseShift = 6;
    static constexpr size_t kBaseSize = size_t{1} << kBaseShift;
    static constexpr size_t kMaxChunks = 22;

    [[nodiscard]] static constexpr std::pair<size_t, size_t> ChunkAndOffset(
        size_t query_id) noexcept {
        const size_t shifted = query_id + kBaseSize;
        const size_t chunk_index = static_cast<size_t>(std::bit_width(shifted) - 1) - kBaseShift;
        const size_t offset = shifted - (size_t{1} << (chunk_index + kBaseShift));
        return {chunk_index, offset};
    }

    QueryType* SlotAtUnlocked(size_t query_id) noexcept {
        const auto [chunk_index, offset] = ChunkAndOffset(query_id);
        return chunks[chunk_index].load(std::memory_order_relaxed) + offset;
    }

    QueryType& SlotAt(size_t query_id) noexcept {
        const auto [chunk_index, offset] = ChunkAndOffset(query_id);
        return *(chunks[chunk_index].load(std::memory_order_acquire) + offset);
    }

    const QueryType& SlotAt(size_t query_id) const noexcept {
        const auto [chunk_index, offset] = ChunkAndOffset(query_id);
        return *(chunks[chunk_index].load(std::memory_order_acquire) + offset);
    }

    virtual QueryType* GetQuery(size_t query_id) override {
        if (query_id >= slot_count.load(std::memory_order_acquire)) {
            return nullptr;
        }
        const auto [chunk_index, offset] = ChunkAndOffset(query_id);
        QueryType* const chunk = chunks[chunk_index].load(std::memory_order_acquire);
        return chunk != nullptr ? chunk + offset : nullptr;
    }

    virtual void Free(size_t query_id) override {
        std::scoped_lock lk(guard);
        ReleaseQuery(query_id);
    }

    template <typename... Args, typename = decltype(QueryType(std::declval<Args>()...))>
    size_t BuildQuery(Args&&... args) {
        std::scoped_lock lk(guard);
        if (!old_queries.empty()) {
            const size_t new_id = old_queries.front();
            old_queries.pop_front();
            QueryType* const slot = SlotAtUnlocked(new_id);
            std::destroy_at(slot);
            std::construct_at(slot, std::forward<Args>(args)...);
            return new_id;
        }
        const size_t new_id = slot_count.load(std::memory_order_relaxed);
        const auto [chunk_index, offset] = ChunkAndOffset(new_id);
        if (chunk_index >= kMaxChunks) [[unlikely]] {
            std::abort();
        }
        QueryType* chunk = chunks[chunk_index].load(std::memory_order_relaxed);
        if (chunk == nullptr) {
            const size_t chunk_cap = size_t{1} << (chunk_index + kBaseShift);
            chunk = static_cast<QueryType*>(
                ::operator new(chunk_cap * sizeof(QueryType), std::align_val_t{alignof(QueryType)}));
            chunks[chunk_index].store(chunk, std::memory_order_release);
        }
        std::construct_at(chunk + offset, std::forward<Args>(args)...);
        slot_count.store(new_id + 1, std::memory_order_release);
        return new_id;
    }

    void ReleaseQuery(size_t query_id) {
        if (query_id < slot_count.load(std::memory_order_relaxed)) {
            old_queries.push_back(query_id);
            return;
        }
        std::abort();
    }

    std::mutex guard;
    std::array<std::atomic<QueryType*>, kMaxChunks> chunks{};
    std::atomic<size_t> slot_count{0};
    std::deque<size_t> old_queries;
};

} // namespace VideoCommon
