// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <deque>
#include <optional>
#include <utility>
#include <vector>
#include "common/common_types.h"

namespace Service::AM {

struct NativeVideoPendingInput {
    std::vector<u8> bytes;
    u64 submission_id{};
    u64 timestamp{};
    bool eos{};
};

/// Bounded input queue for INativeVideoCodec.
///
/// Refuses non-EOS submissions with busy (0x1c266f) once RefuseAt packets or max_bytes are queued,
/// holding the refused packet until the next submission (ported from zortos293/lichii nx2
/// cc549b0, src/core/hle/service/nx2_video_input_queue.h):
/// - Clients that wait on the submission event and retry the same packet drop the duplicate.
/// - Clients that ignore busy and submit the next packet have the held packet queued ahead of it
///   so inter-frame codecs (VP9/H.264/AV1) do not lose reference frames.
class NativeVideoInputQueue {
public:
    static constexpr size_t RefuseAt = 24;

    bool Submit(std::vector<u8> bytes, u64 timestamp, bool eos, u64 max_bytes,
                u64& next_submission_id, u64& assigned_id, bool& promoted_held) {
        promoted_held = false;
        assigned_id = 0;
        if (held) {
            if (held->timestamp != timestamp || held->eos != eos || held->bytes != bytes) {
                held->submission_id = next_submission_id++;
                pending_bytes += held->bytes.size();
                inputs.push_back(std::move(*held));
                ++preserved_refused;
                promoted_held = true;
            }
            held.reset();
        }
        if (!eos && (inputs.size() >= RefuseAt || pending_bytes + bytes.size() > max_bytes)) {
            held = NativeVideoPendingInput{std::move(bytes), 0, timestamp, false};
            return false;
        }
        assigned_id = next_submission_id++;
        pending_bytes += bytes.size();
        inputs.push_back(NativeVideoPendingInput{std::move(bytes), assigned_id, timestamp, eos});
        return true;
    }

    const NativeVideoPendingInput& Front() const {
        return inputs.front();
    }

    NativeVideoPendingInput Pop() {
        auto input = std::move(inputs.front());
        inputs.pop_front();
        pending_bytes -= input.bytes.size();
        return input;
    }

    void Clear() {
        inputs.clear();
        pending_bytes = 0;
        held.reset();
    }

    bool Empty() const {
        return inputs.empty();
    }

    size_t Size() const {
        return inputs.size();
    }

    u64 PendingBytes() const {
        return pending_bytes;
    }

    bool HasRoom(u64 max_bytes) const {
        return inputs.size() < RefuseAt && pending_bytes < max_bytes;
    }

    u64 PreservedRefusedCount() const {
        return preserved_refused;
    }

private:
    std::deque<NativeVideoPendingInput> inputs;
    u64 pending_bytes{};
    std::optional<NativeVideoPendingInput> held;
    u64 preserved_refused{};
};

} // namespace Service::AM
