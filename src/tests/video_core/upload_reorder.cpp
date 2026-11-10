// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// T4.2: the upload reordering against the usage tracker (docs/t4-coherence-fix-plan.md, 10.5 and 10.5.13).
//
// Three layers, named in every case:
//   REAL    the code the emulator runs: UsageTracker (usage_tracker.h) and the flow of buffer_cache/upload_reorder_flow.h (permission,
//           choice of path, MarkUsage with the tick, the reset by IsFree, the sequences of MappedUploadMemory and
//           InlineMemoryImplementation, the command recipes A -> copy -> B, the reordered branch, the barrier before End, the
//           order [upload, main]).
//   MODEL   what the harness supplies: the queue of submissions, the barriers the recipes emit (the sinks below translate the
//           recipe's calls with the masks of the header), gpu_tick and IsFree driven by Complete(n), the scripted source of the
//           staging buffer, the scripted dirty/GPU-modified sets (SynchronizeBuffer, the public InlineMemory filter), and the detector.
//   READ    only read, compiled by the user's build: Buffer::MarkUsage's forwarding, CopyBuffer's null handles, statistics and Vulkan
//           calls, StagingBufferPool::Request/GetStreamBuffer, SubmitQueue, Refresh, the thread that runs Composite.
//
// One thread. The "D/W/G" labels in the H2a script are labels of the script, not concurrency.

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <random>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "common/common_types.h"
#include "video_core/buffer_cache/upload_reorder_flow.h"
#include "video_core/buffer_cache/usage_tracker.h"

#include "usage_tracker_flat.h"

namespace {

namespace UF = VideoCommon::UploadFlow;
using UF::BarrierDesc;

// ---------------------------------------------------------------------------------------------------------------------------------
// Masks outside the header (accesses and stages the harness knows besides the ones the recipes use). Vulkan's numeric values.
namespace Vk {
constexpr u32 TopOfPipe = 0x1;
constexpr u32 AccessShaderRead = 0x20;
constexpr u32 AccessShaderWrite = 0x40;
constexpr u32 AccessIndirectRead = 0x1; // supported by nothing here: used to prove the rejection
} // namespace Vk

struct Unsupported : std::runtime_error {
    using std::runtime_error::runtime_error;
};

constexpr int kUpload = 0;
constexpr int kMain = 1;
constexpr int kStream = 1; // id of the stream buffer as a staging source

enum class Kind : u8 { Copy, Use, Barrier };

struct Cmd {
    Kind kind{};
    u32 stage = 0;
    u32 access = 0;
    bool write = false;
    int buffer = -1;
    u64 lo = 0;
    u64 hi = 0; // [lo, hi)
    int op = -1;
    int part = -1;
    std::vector<u8> payload; // Copy: the bytes; Use: the bytes the program order says it reads
    BarrierDesc b{};
    bool image = false;  // an image barrier: execution only, as far as a buffer is concerned
    bool ranged = false; // a buffer barrier with a range
    int bbuffer = -1;
    u64 blo = 0;
    u64 bhi = 0;
};

struct Sub {
    u64 tick = 0;
    bool sent = false;
    std::array<std::vector<Cmd>, 2> cb;
    std::array<int, 2> order{kUpload, kMain};
};

struct Queue {
    std::vector<Sub> subs;
    Sub& Add(u64 tick) {
        subs.push_back(Sub{});
        subs.back().tick = tick;
        return subs.back();
    }
};

// ---------------------------------------------------------------------------------------------------------------------------------
// The detector: the Vulkan rules for the subset this harness uses (docs 10.5.13, answer 1). Unsupported input is rejected, never
// accepted as "ordered".

constexpr std::array<u32, 4> kGraphicsStages{UF::Stage::VertexInput, UF::Stage::VertexShader, UF::Stage::FragmentShader,
                                            UF::Stage::ColorAttachmentOutput};
constexpr u32 kGraphicsMask = UF::Stage::VertexInput | UF::Stage::VertexShader | UF::Stage::FragmentShader |
                              UF::Stage::ColorAttachmentOutput;
constexpr u32 kConcreteStages = kGraphicsMask | UF::Stage::ComputeShader | UF::Stage::Transfer;
constexpr u32 kKnownStageMask = kConcreteStages | UF::Stage::AllGraphics | UF::Stage::AllCommands;
constexpr u32 kConcreteAccess = UF::Access::TransferRead | UF::Access::TransferWrite | Vk::AccessShaderRead | Vk::AccessShaderWrite;
constexpr u32 kKnownAccessMask = kConcreteAccess | UF::Access::MemoryRead | UF::Access::MemoryWrite;
constexpr u32 kWriteAccess = UF::Access::TransferWrite | Vk::AccessShaderWrite;

/// The stages of the ACCESS scope (memory dependency) of a mask: only the stages named, with the aliases ALL_GRAPHICS and ALL_COMMANDS
/// expanded. No logical widening: "access scopes do not interact with the logically earlier or later stages" (Vulkan, stage masks).
/// The widening below is for EXECUTION scopes only.
u32 AccessScopeStages(u32 mask) {
    if ((mask & UF::Stage::AllCommands) != 0) {
        return kConcreteStages;
    }
    u32 r = mask & kConcreteStages;
    if ((mask & UF::Stage::AllGraphics) != 0) {
        r |= kGraphicsMask;
    }
    return r;
}

/// True when the union of the intervals covers [lo, hi) (R2: several barriers can cover the bytes of one hazard between them).
bool UnionCovers(std::vector<std::pair<u64, u64>> iv, u64 lo, u64 hi) {
    std::sort(iv.begin(), iv.end());
    u64 at = lo;
    for (const auto& [a, b] : iv) {
        if (a > at) {
            break;
        }
        at = std::max(at, b);
        if (at >= hi) {
            return true;
        }
    }
    return at >= hi;
}

/// The stages of the FIRST scope of a barrier with this source mask: the stage and the logically earlier ones.
u32 ExpandSrc(u32 mask) {
    if ((mask & UF::Stage::AllCommands) != 0) {
        return kConcreteStages;
    }
    u32 r = 0;
    if ((mask & UF::Stage::AllGraphics) != 0) {
        r |= kGraphicsMask;
    }
    for (size_t i = 0; i < kGraphicsStages.size(); ++i) {
        if ((mask & kGraphicsStages[i]) != 0) {
            for (size_t k = 0; k <= i; ++k) {
                r |= kGraphicsStages[k];
            }
        }
    }
    r |= mask & (UF::Stage::ComputeShader | UF::Stage::Transfer);
    return r;
}

/// The stages of the SECOND scope: the stage and the logically later ones.
u32 ExpandDst(u32 mask) {
    if ((mask & UF::Stage::AllCommands) != 0) {
        return kConcreteStages;
    }
    u32 r = 0;
    if ((mask & UF::Stage::AllGraphics) != 0) {
        r |= kGraphicsMask;
    }
    for (size_t i = 0; i < kGraphicsStages.size(); ++i) {
        if ((mask & kGraphicsStages[i]) != 0) {
            for (size_t k = i; k < kGraphicsStages.size(); ++k) {
                r |= kGraphicsStages[k];
            }
        }
    }
    r |= mask & (UF::Stage::ComputeShader | UF::Stage::Transfer);
    return r;
}

bool AccessCovered(u32 mask, u32 access, bool write) {
    if ((mask & access) != 0) {
        return true;
    }
    return (mask & (write ? UF::Access::MemoryWrite : UF::Access::MemoryRead)) != 0;
}

void Validate(const Cmd& c) {
    if (c.kind == Kind::Barrier) {
        if ((c.b.src_stage & ~kKnownStageMask) != 0 || (c.b.dst_stage & ~kKnownStageMask) != 0 || c.b.src_stage == 0 ||
            c.b.dst_stage == 0) {
            throw Unsupported("barrier: a stage mask the harness does not model (or empty)");
        }
        if ((c.b.src_access & ~kKnownAccessMask) != 0 || (c.b.dst_access & ~kKnownAccessMask) != 0) {
            throw Unsupported("barrier: an access mask the harness does not model");
        }
        if (c.ranged && (c.bhi <= c.blo || c.bbuffer < 0)) {
            throw Unsupported("barrier: a buffer barrier with an empty range or no buffer");
        }
        return;
    }
    if (c.stage == 0 || (c.stage & (c.stage - 1)) != 0 || (c.stage & kConcreteStages) != c.stage) {
        throw Unsupported("access: the stage is not one concrete stage the harness models");
    }
    if (c.access == 0 || (c.access & ~kConcreteAccess) != 0) {
        throw Unsupported("access: an access the harness does not model");
    }
    if (c.hi <= c.lo) {
        throw Unsupported("access: empty range (VUID-VkBufferCopy-size-01988 requires size > 0)");
    }
}

struct Pair {
    int op_a, part_a, op_b, part_b; // the two accesses, by program identity, a <= b
    bool exec;                      // an execution dependency exists
    bool mem;                       // a memory dependency exists
    bool need_mem;                  // RAW or WAW
};

bool operator<(const Pair& a, const Pair& b) {
    return std::tie(a.op_a, a.part_a, a.op_b, a.part_b) < std::tie(b.op_a, b.part_a, b.op_b, b.part_b);
}

/// The unordered pairs of one queue: overlapping accesses to one buffer, at least one a write, with no dependency of the kind the
/// hazard needs (WAR: execution; RAW and WAW: execution and memory). Barriers order the commands in submission order of the queue,
/// across command buffers and submissions; a timeline signal orders nothing for the next submission (no wait is modelled).
std::vector<Pair> Analyze(const Queue& q) {
    std::vector<const Cmd*> L;
    for (const Sub& s : q.subs) {
        if (!s.sent) {
            for (const auto& v : s.cb) {
                if (!v.empty()) {
                    throw Unsupported("commands in a submission that was not sent");
                }
            }
            continue;
        }
        for (int cb : s.order) {
            for (const Cmd& c : s.cb[static_cast<size_t>(cb)]) {
                Validate(c);
                L.push_back(&c);
            }
        }
    }
    const size_t n = L.size();
    std::vector<size_t> barriers;
    for (size_t i = 0; i < n; ++i) {
        if (L[i]->kind == Kind::Barrier) {
            barriers.push_back(i);
        }
    }
    // Edges of the chains: b1 -> b2 when an OPERATION Z lies between them in the second scope of b1 and the first scope of b2.
    const size_t nb = barriers.size();
    std::vector<std::vector<bool>> edge(nb, std::vector<bool>(nb, false));
    for (size_t a = 0; a < nb; ++a) {
        for (size_t b = a + 1; b < nb; ++b) {
            const u32 dst = ExpandDst(L[barriers[a]]->b.dst_stage);
            const u32 src = ExpandSrc(L[barriers[b]]->b.src_stage);
            for (size_t z = barriers[a] + 1; z < barriers[b]; ++z) {
                if (L[z]->kind != Kind::Barrier && (L[z]->stage & dst & src) != 0) {
                    edge[a][b] = true;
                    break;
                }
            }
        }
    }
    const auto reach = [&](const std::vector<size_t>& starts) {
        std::vector<bool> seen(nb, false);
        std::vector<size_t> stack = starts;
        for (size_t s : starts) {
            seen[s] = true;
        }
        while (!stack.empty()) {
            const size_t a = stack.back();
            stack.pop_back();
            for (size_t b = a + 1; b < nb; ++b) {
                if (edge[a][b] && !seen[b]) {
                    seen[b] = true;
                    stack.push_back(b);
                }
            }
        }
        return seen;
    };
    // The bytes of [lo, hi) a barrier speaks for: an image barrier none (it makes no buffer write available), a buffer barrier its range
    // when it names the buffer, a memory barrier all of them.
    const auto barrier_span = [](const Cmd& bar, const Cmd& acc, u64 lo, u64 hi) {
        if (bar.image || (bar.ranged && bar.bbuffer != acc.buffer)) {
            return std::pair<u64, u64>{0, 0};
        }
        if (bar.ranged) {
            return std::pair<u64, u64>{std::max(lo, bar.blo), std::min(hi, bar.bhi)};
        }
        return std::pair<u64, u64>{lo, hi};
    };

    std::vector<Pair> out;
    for (size_t i = 0; i < n; ++i) {
        const Cmd& x = *L[i];
        if (x.kind == Kind::Barrier) {
            continue;
        }
        for (size_t j = i + 1; j < n; ++j) {
            const Cmd& y = *L[j];
            if (y.kind == Kind::Barrier || x.buffer != y.buffer || (!x.write && !y.write)) {
                continue;
            }
            const u64 lo = std::max(x.lo, y.lo);
            const u64 hi = std::min(x.hi, y.hi);
            if (lo >= hi) {
                continue;
            }
            const bool need_mem = x.write;
            std::vector<size_t> exec_starts;
            for (size_t k = 0; k < nb; ++k) {
                const Cmd& bar = *L[barriers[k]];
                if (barriers[k] > i && (ExpandSrc(bar.b.src_stage) & x.stage) != 0) {
                    exec_starts.push_back(k);
                }
            }
            // Execution: the stages are widened logically, and a chain goes through operations in both scopes.
            bool exec = false;
            {
                const std::vector<bool> seen = reach(exec_starts);
                for (size_t k = 0; k < nb && !exec; ++k) {
                    exec = seen[k] && barriers[k] < j && (ExpandDst(L[barriers[k]]->b.dst_stage) & y.stage) != 0;
                }
            }
            // Memory: availability from the access of x through the first barrier of a chain, visibility to the access of y through the
            // last one, each with the EXPLICIT stage (aliases expanded, nothing widened), the access and the range. The bytes of the hazard
            // may be covered by several chains between them.
            std::vector<std::pair<u64, u64>> covered;
            for (const size_t sk : exec_starts) {
                const Cmd& bs = *L[barriers[sk]];
                const auto sspan = barrier_span(bs, x, lo, hi);
                if (sspan.first >= sspan.second || (AccessScopeStages(bs.b.src_stage) & x.stage) == 0 ||
                    !AccessCovered(bs.b.src_access, x.access, x.write)) {
                    continue;
                }
                const std::vector<bool> seen = reach({sk});
                for (size_t ek = 0; ek < nb; ++ek) {
                    if (!seen[ek] || barriers[ek] > j) {
                        continue;
                    }
                    const Cmd& be = *L[barriers[ek]];
                    const auto espan = barrier_span(be, y, lo, hi);
                    if (espan.first >= espan.second || (ExpandDst(be.b.dst_stage) & y.stage) == 0 ||
                        (AccessScopeStages(be.b.dst_stage) & y.stage) == 0 || !AccessCovered(be.b.dst_access, y.access, y.write)) {
                        continue;
                    }
                    const u64 a = std::max(sspan.first, espan.first);
                    const u64 b = std::min(sspan.second, espan.second);
                    if (a < b) {
                        covered.emplace_back(a, b);
                    }
                }
            }
            const bool mem = UnionCovers(covered, lo, hi);
            if (!exec || (need_mem && !mem)) {
                Pair p{x.op, x.part, y.op, y.part, exec, mem, need_mem};
                if (std::tie(p.op_b, p.part_b) < std::tie(p.op_a, p.part_a)) {
                    std::swap(p.op_a, p.op_b);
                    std::swap(p.part_a, p.part_b);
                }
                out.push_back(p);
            }
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

using Ident = std::array<int, 4>;
std::vector<Ident> Idents(const std::vector<Pair>& pairs) {
    std::vector<Ident> v;
    for (const Pair& p : pairs) {
        v.push_back({p.op_a, p.part_a, p.op_b, p.part_b});
    }
    std::sort(v.begin(), v.end());
    return v;
}

/// The conflicting accesses (same buffer, overlap, at least one write) that the queue puts in the OPPOSITE order to the program's.
/// Independent of the barriers: it only compares the position in the queue with the op number the program gave each access.
std::vector<Ident> Inversions(const Queue& q) {
    std::vector<const Cmd*> L;
    for (const Sub& s : q.subs) {
        if (!s.sent) {
            continue;
        }
        for (int cb : s.order) {
            for (const Cmd& c : s.cb[static_cast<size_t>(cb)]) {
                if (c.kind != Kind::Barrier) {
                    L.push_back(&c);
                }
            }
        }
    }
    std::vector<Ident> out;
    for (size_t i = 0; i < L.size(); ++i) {
        for (size_t j = i + 1; j < L.size(); ++j) {
            const Cmd& x = *L[i];
            const Cmd& y = *L[j];
            if (x.buffer != y.buffer || (!x.write && !y.write) || std::max(x.lo, y.lo) >= std::min(x.hi, y.hi)) {
                continue;
            }
            if (x.op > y.op) {
                const int oa = y.op, pa = y.part, ob = x.op, pb = x.part;
                out.push_back({oa, pa, ob, pb});
            }
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

// ---------------------------------------------------------------------------------------------------------------------------------
// The execution of the queue in submission order, for the bytes. A serial execution is NOT a proof of what the GPU does: the races
// only show in the detector (docs 10.5.13, decision 4).

struct RunResult {
    std::vector<std::vector<u8>> bytes;
    std::map<int, std::vector<u8>> reads; // op -> the bytes a Use read when the queue ran
};

RunResult Run(const Queue& q, size_t buffers, size_t size) {
    RunResult r;
    r.bytes.assign(buffers, std::vector<u8>(size, 0));
    for (const Sub& s : q.subs) {
        if (!s.sent) {
            continue;
        }
        for (int cb : s.order) {
            for (const Cmd& c : s.cb[static_cast<size_t>(cb)]) {
                Validate(c);
                if (c.kind == Kind::Copy) {
                    std::memcpy(r.bytes[static_cast<size_t>(c.buffer)].data() + c.lo, c.payload.data(), c.hi - c.lo);
                } else if (c.kind == Kind::Use) {
                    const auto& b = r.bytes[static_cast<size_t>(c.buffer)];
                    r.reads[c.op] = std::vector<u8>(b.begin() + static_cast<std::ptrdiff_t>(c.lo),
                                                    b.begin() + static_cast<std::ptrdiff_t>(c.hi));
                }
            }
        }
    }
    return r;
}

// ---------------------------------------------------------------------------------------------------------------------------------
// The world: buffers with the REAL tracker, the queue, ticks, scripted guest memory.

struct TBuffer {
    int id;
    u64 cpu_addr;
    u64 size;
    VideoCommon::UsageTracker tracker;
    u64 last_usage_tick = 0;
    int resets = 0;

    TBuffer(int id_, u64 cpu_addr_, u64 size_) : id{id_}, cpu_addr{cpu_addr_}, size{size_}, tracker{size_} {}
    bool IsRegionUsed(u64 offset, u64 s) const noexcept {
        return tracker.IsUsed(offset, s);
    }
    // Called only by UploadFlow::ResetFreeBuffers (run.sh checks that this is the only mention of the name in this file).
    void ResetUsageTracking() noexcept {
        tracker.Reset();
        ++resets;
    }
    u64 LastUsageTick() const noexcept {
        return last_usage_tick;
    }
    u64 Offset(u64 addr) const {
        return addr - cpu_addr;
    }
    u64 CpuAddr() const {
        return cpu_addr;
    }
};

struct BufferCopy {
    u64 src_offset;
    u64 dst_offset;
    size_t size;
};

struct Staging {
    int buffer;
    u64 offset;
    std::span<u8> mapped_span;
};

constexpr u64 kBase = 0x100000; // device address of buffer 0
constexpr u64 kBufSize = 0x4000;
constexpr size_t kMemSize = 0x400000;

struct Step {
    std::string thread;
    std::string lock;
    u64 current_tick;
    u64 gpu_tick;
    std::string what;
    bool operator==(const Step& o) const {
        return thread == o.thread && lock == o.lock && current_tick == o.current_tick && gpu_tick == o.gpu_tick && what == o.what;
    }
};

struct World {
    std::deque<TBuffer> buffers;
    Queue q;
    u64 current_tick = 1;
    u64 gpu_tick = 0;
    bool disable_reorder = false;
    bool stream_busy = false;
    u64 region_size = 0x1000;

    std::vector<u8> guest = std::vector<u8>(kMemSize, 0);
    std::vector<bool> gpu_mod = std::vector<bool>(kMemSize, false);
    std::vector<bool> cpu_dirty = std::vector<bool>(kMemSize >> 12, false); // PAGES of 4 KiB, as the real WordManager returns them
    struct SyncRec {
        std::vector<std::pair<u64, u64>> parts; // (dst offset in the buffer, size) of each copy
        u64 total = 0;
    };
    std::vector<SyncRec> syncs;
    std::vector<std::vector<u8>> oracle;

    std::vector<u8> stream_mem = std::vector<u8>(1 << 20, 0);
    u64 stream_next = 0;
    std::deque<std::vector<u8>> fallback_mem;

    /// T4.3 M1: each MarkWritten the sequences issued, with how many permissions were asked and how many copy paths recorded by then.
    struct MarkRec {
        int buffer;
        u64 offset;
        u64 size;
        u64 tick;
        size_t permissions_before;
        size_t paths_before;
    };
    std::vector<MarkRec> marks;
    std::vector<std::string> trace;     // the recipe-level trace
    std::vector<bool> permissions;      // each permission asked, in order
    std::vector<std::string> paths;     // "reordered" | "in_order" per CopyBuffer call
    std::vector<Step> script;
    /// T4.3 M2, the WORKER (MODEL of Scheduler::WorkerThread / AllocateWorkerCommandBuffer, which are READ code). The producer records commands
    /// into `pending`; the worker runs them in order. A command records into the command buffers of `worker_sub`, the submission the worker
    /// is filling, which can be BEHIND the producer's open one when `worker_lag` is set. The gate is the REAL class, owned by the worker.
    std::deque<std::function<void()>> pending;
    bool worker_lag = false;
    size_t worker_sub = 0;
    UF::UploadBeginGate gate;
    int begin_barriers = 0; ///< begin barriers the worker recorded (the `upload_begin_barriers` statistic)
    std::array<int, 2> last_order{-1, -1};
    int next_op = 0;
    int cur_op = -1;

    World() {
        q.Add(1);
        buffers.emplace_back(0, kBase, kBufSize);
        oracle.emplace_back(kBufSize, 0);
    }

    Sub& Open() {
        return q.subs.back();
    }

    // ---- the worker
    void PushWorker(std::function<void()> command) {
        pending.push_back(std::move(command));
        if (!worker_lag) {
            RunWorker();
        }
    }
    /// The worker catches up: it runs every command the producer queued, in order.
    void RunWorker() {
        while (!pending.empty()) {
            const std::function<void()> command = std::move(pending.front());
            pending.pop_front();
            command();
        }
    }
    /// The worker runs only the next `n` queued commands (it is in the MIDDLE of a command buffer when it stops).
    void RunWorkerSome(size_t n) {
        for (; n > 0 && !pending.empty(); --n) {
            const std::function<void()> command = std::move(pending.front());
            pending.pop_front();
            command();
        }
    }
    /// The end of a chunk that was NOT a submission: the worker takes the next chunk and nothing else happens (a rearm here would be wrong).
    void Dispatch() {
        PushWorker([this] {
            // The capture is for the mutation model-gate-rearmed-every-chunk (mutants.sh puts `gate.Rearm();` on the next line); this use
            // keeps MSVC's C5233 (unused explicit capture of `this`, an error with the project's /we5233) quiet in the unmutated build.
            static_cast<void>(this);
            // CHUNK-END-POINT
        });
    }
    /// MODEL of Scheduler::AllocateWorkerCommandBuffer: a new upload command buffer, and the gate is rearmed HERE and nowhere else.
    void WorkerAllocateCommandBuffer() {
        ++worker_sub;
        gate.Rearm();
        // ALLOC-EXTRA-POINT
    }

    int AddBuffer(u64 cpu_addr, u64 size, bool born_marked) {
        const int id = static_cast<int>(buffers.size());
        buffers.emplace_back(id, cpu_addr, size);
        oracle.emplace_back(size, 0);
        if (born_marked) {
            // PREPARATION (modelled): CreateBuffer marks the whole buffer (buffer_cache.h:1927). Not run as CreateBuffer.
            MarkUsage(buffers.back(), 0, size);
        }
        return id;
    }

    // ---- guest memory and the scripted dirty/GPU-modified sets
    void SetGuest(u64 addr, u64 size, u8 pattern) {
        std::memset(guest.data() + addr, pattern, size);
    }
    /// A CPU write dirties the 4 KiB pages it touches (MemoryTrackerBase/WordManager, memory_tracker_base.h:141, word_manager.h:70).
    void MarkCpuDirty(u64 addr, u64 size) {
        for (u64 pg = addr >> 12; pg <= (addr + size - 1) >> 12; ++pg) {
            cpu_dirty[pg] = true;
        }
    }
    void MarkGpuModified(u64 addr, u64 size) {
        for (u64 i = 0; i < size; ++i) {
            gpu_mod[addr + i] = true;
        }
    }
    bool PageHasGpuModified(u64 addr, u64 size) const {
        const u64 lo = addr & ~u64{0xFFF};
        const u64 hi = (addr + size + 0xFFF) & ~u64{0xFFF};
        for (u64 a = lo; a < hi; ++a) {
            if (gpu_mod[a]) {
                return true;
            }
        }
        return false;
    }

    // ---- the runtime
    u64 CurrentTick() const {
        return current_tick;
    }
    bool IsFree(u64 tick) const {
        return gpu_tick >= tick;
    }

    void MarkUsage(TBuffer& b, u64 offset, u64 size) {
        UF::MarkUsage(b.tracker, b.last_usage_tick, CurrentTick(), offset, size);
    }

    /// A draw that reads [offset, offset + size): MarkUsage, and the read in the main command buffer.
    int Use(int buf, u64 offset, u64 size) {
        TBuffer& b = buffers[static_cast<size_t>(buf)];
        MarkUsage(b, offset, size);
        Cmd c;
        c.kind = Kind::Use;
        c.stage = UF::Stage::FragmentShader;
        c.access = Vk::AccessShaderRead;
        c.write = false;
        c.buffer = buf;
        c.lo = offset;
        c.hi = offset + size;
        c.op = next_op++;
        c.part = 0;
        const auto& o = oracle[static_cast<size_t>(buf)];
        c.payload.assign(o.begin() + static_cast<std::ptrdiff_t>(offset), o.begin() + static_cast<std::ptrdiff_t>(offset + size));
        Open().cb[kMain].push_back(c);
        return c.op;
    }

    void TickFrame() {
        UF::ResetFreeBuffers(buffers.begin(), buffers.end(), [this](u64 tick) { return IsFree(tick); });
        trace.push_back("tick_frame");
    }

    u64 Flush() {
        Sub& s = Open();
        s.order = UF::SubmitOrder<int>(kUpload, kMain);
        last_order = s.order;
        s.sent = true;
        const u64 tick = s.tick;
        ++current_tick;
        q.Add(current_tick);
        // PRODUCER-POINT: the producer rearms nothing here (a rearm belongs to the worker's allocation of the next command buffer)
        // The submit command, as the worker runs it: the end of the submission in its two command buffers, then it allocates the next ones.
        PushWorker([this] {
            Sub& done = q.subs[worker_sub];
            struct EndSink {
                World& w;
                Sub& s;
                void UploadEndBarrier() {
                    Cmd c;
                    c.kind = Kind::Barrier;
                    c.b = UF::kBarrierUploadEnd;
                    s.cb[kUpload].push_back(c);
                    w.trace.push_back("upload_end_barrier");
                }
                void EndUpload() {
                    w.trace.push_back("end_upload");
                }
                void EndMain() {
                    w.trace.push_back("end_main");
                }
            } sink{*this, done};
            UF::EmitSubmissionEnd(sink);
            WorkerAllocateCommandBuffer();
        });
        return tick;
    }

    /// The GPU finished submission n and everything before it. Only a submission that was sent; monotonic.
    void Complete(u64 n) {
        if (n == 0 || n >= current_tick) {
            throw Unsupported("Complete: not a submission that was sent");
        }
        if (n < gpu_tick) {
            throw Unsupported("Complete: not monotonic");
        }
        gpu_tick = n;
    }

    void Note(const char* thread, const char* lock, const char* what) {
        script.push_back(Step{thread, lock, current_tick, gpu_tick, what});
    }

    // ---- BufferCacheRuntime::CopyBuffer: the adapter is READ; the branches and the recipe are the REAL ones
    void CopyBuffer(TBuffer& dst, const Staging& src, std::span<const BufferCopy> copies, bool barrier, bool can_reorder) {
        const int op = next_op++;
        struct Recorder {
            World& w;
            TBuffer& dst;
            const Staging& src;
            std::span<const BufferCopy> copies;
            int op;

            std::vector<Cmd> Copies() {
                std::vector<Cmd> out;
                int part = 0;
                for (const BufferCopy& c : copies) {
                    Cmd cmd;
                    cmd.kind = Kind::Copy;
                    cmd.stage = UF::Stage::Transfer;
                    cmd.access = UF::Access::TransferWrite;
                    cmd.write = true;
                    cmd.buffer = dst.id;
                    cmd.lo = c.dst_offset;
                    cmd.hi = c.dst_offset + c.size;
                    cmd.op = op;
                    cmd.part = part++;
                    cmd.payload = w.StagingBytes(src.buffer, c.src_offset, c.size);
                    out.push_back(cmd);
                }
                return out;
            }
            void RecordReordered() {
                w.paths.push_back("reordered");
                // The command the producer queues; the worker runs the REAL recipe against the gate of the command buffer it is filling.
                w.PushWorker([wp = &w, cmds = Copies()] {
                    World& world = *wp;
                    struct Sink {
                        World& w;
                        const std::vector<Cmd>& cmds;
                        bool ClaimUploadBegin() {
                            return w.gate.Claim();
                        }
                        void UploadBeginBarrier() {
                            Cmd c;
                            c.kind = Kind::Barrier;
                            c.b = UF::kBarrierUploadBegin;
                            w.q.subs[w.worker_sub].cb[kUpload].push_back(c);
                            w.trace.push_back("upload_begin_barrier");
                            ++w.begin_barriers;
                        }
                        void Copy() {
                            for (const Cmd& c : cmds) {
                                w.q.subs[w.worker_sub].cb[kUpload].push_back(c);
                            }
                            w.trace.push_back("reordered_copy");
                        }
                    } sink{world, cmds};
                    UF::EmitReorderedCopy(sink);
                });
            }
            void RequestOutsideRenderPass() {
                w.trace.push_back("outside_render_pass");
            }
            void RecordInOrder(bool barrier_) {
                w.paths.push_back("in_order");
                struct Sink {
                    Recorder& r;
                    void BarrierA() {
                        Cmd c;
                        c.kind = Kind::Barrier;
                        c.b = UF::kBarrierA;
                        r.w.Open().cb[kMain].push_back(c);
                        r.w.trace.push_back("A");
                    }
                    void Copy() {
                        for (Cmd& c : r.Copies()) {
                            r.w.Open().cb[kMain].push_back(c);
                        }
                        r.w.trace.push_back("copy");
                    }
                    void BarrierB() {
                        Cmd c;
                        c.kind = Kind::Barrier;
                        c.b = UF::kBarrierB;
                        r.w.Open().cb[kMain].push_back(c);
                        r.w.trace.push_back("B");
                    }
                } sink{*this};
                UF::EmitInOrderCopy(sink, barrier_);
            }
        } rec{*this, dst, src, copies, op};
        // The program order of the bytes, independent of the queue.
        for (const BufferCopy& c : copies) {
            const auto bytes = StagingBytes(src.buffer, c.src_offset, c.size);
            if (c.size != 0) { // an empty copy is invalid input for the detector; the oracle simply has nothing to write
                std::memcpy(oracle[static_cast<size_t>(dst.id)].data() + c.dst_offset, bytes.data(), c.size);
            }
        }
        UF::RecordCopyPath(rec, src.buffer == kStream, can_reorder, barrier);
    }

    std::vector<u8> StagingBytes(int buffer, u64 src_offset, u64 size) const {
        if (buffer == kStream) {
            return std::vector<u8>(stream_mem.begin() + static_cast<std::ptrdiff_t>(src_offset),
                                   stream_mem.begin() + static_cast<std::ptrdiff_t>(src_offset + size));
        }
        const auto& m = fallback_mem[static_cast<size_t>(buffer - 100)];
        return std::vector<u8>(m.begin() + static_cast<std::ptrdiff_t>(src_offset),
                               m.begin() + static_cast<std::ptrdiff_t>(src_offset + size));
    }

    // ---- the environment of the REAL sequences
    struct Env {
        static constexpr bool kUploadsUseMemoryMaps = true;
        using Copy = BufferCopy;
        World& w;

        /// MODEL of StagingBufferPool::Request (vk_staging_buffer_pool.cpp:102-107): the stream buffer only when the total fits the
        /// region AND the stream is not busy (the busy flag stands for GetStreamBuffer's fallback, `:151-154`).
        Staging UploadStaging(u64 total) {
            if (!w.stream_busy && total <= w.region_size) {
                const u64 off = w.stream_next;
                w.stream_next += (total + 0xFF) & ~u64{0xFF};
                return Staging{kStream, off, std::span<u8>(w.stream_mem).subspan(off, total)};
            }
            w.fallback_mem.emplace_back(total, 0);
            return Staging{100 + static_cast<int>(w.fallback_mem.size()) - 1, 0, std::span<u8>(w.fallback_mem.back())};
        }
        void ReadGuest(TBuffer& b, const BufferCopy& copy, u8* dst) {
            std::memcpy(dst, w.guest.data() + b.CpuAddr() + copy.dst_offset, copy.size);
        }
        template <class Copies>
        bool CanReorder(TBuffer& b, const Copies& copies) {
            return UF::CanReorderUpload(w.disable_reorder, b, copies);
        }
        void NotePermission(bool can_reorder, u64) {
            w.permissions.push_back(can_reorder);
        }
        template <class Copies>
        void RecordCopy(TBuffer& b, const Staging& s, const Copies& copies, bool barrier, bool can_reorder) {
            w.CopyBuffer(b, s, std::span<const BufferCopy>(copies.data(), copies.size()), barrier, can_reorder);
        }
        /// T4.3 M1: BufferCache::UploadEnv::MarkWritten forwards to Buffer::MarkUsage (the tick of the open submission).
        void MarkWritten(TBuffer& b, u64 offset, u64 size) {
            w.marks.push_back(MarkRec{b.id, offset, size, w.CurrentTick(), w.permissions.size(), w.paths.size()});
            w.MarkUsage(b, offset, size);
        }
        void BlkcmpFirst(u64, size_t, std::span<const u8>) {
            w.trace.push_back("blkcmp_first");
        }
        void ClearDownload(u64, size_t) {
            w.trace.push_back("clear_download");
        }
        void SubtractGpuModified(u64 addr, size_t size) {
            for (size_t i = 0; i < size; ++i) {
                w.gpu_mod[addr + i] = false;
            }
            w.trace.push_back("subtract_gpu_modified");
        }
        TBuffer& FindBuffer(u64 addr, u32) {
            for (TBuffer& b : w.buffers) {
                if (addr >= b.cpu_addr && addr < b.cpu_addr + b.size) {
                    return b;
                }
            }
            throw Unsupported("FindBuffer: no buffer holds the address");
        }
        /// MODEL of SynchronizeBuffer (buffer_cache.h:1982-2025), in its two steps:
        ///  1. ForEachUploadRange (memory_tracker_base.h:141, word_manager.h:70, :164): the dirty PAGES of 4 KiB that the request touches,
        ///     contiguous pages merged, whole pages even beyond the request; the pages returned are cleared;
        ///  2. SynchronizeBuffer subtracts the GPU-modified ranges (buffer_cache.h:2006) and uploads what is left.
        /// The copies go through the REAL MappedUpload sequence.
        void Synchronize(TBuffer& b, u64 addr, u32 size) {
            const u64 req_lo = addr;
            const u64 req_hi = addr + size;
            const u64 b_end = b.cpu_addr + b.size;
            std::vector<std::pair<u64, u64>> ranges; // step 1
            for (u64 pg = req_lo >> 12; pg <= (req_hi - 1) >> 12; ++pg) {
                if (!w.cpu_dirty[pg]) {
                    continue;
                }
                w.cpu_dirty[pg] = false;
                const u64 lo = std::max<u64>(b.cpu_addr, pg << 12);
                const u64 hi = std::min<u64>(b_end, (pg + 1) << 12);
                if (!ranges.empty() && ranges.back().second == lo) {
                    ranges.back().second = hi;
                } else {
                    ranges.emplace_back(lo, hi);
                }
            }
            const auto is_gpu = [&](u64 a) { return w.gpu_mod[a]; };
            std::vector<BufferCopy> copies; // step 2
            u64 total = 0;
            const auto add = [&](u64 lo, u64 hi) {
                if (lo >= hi) {
                    return;
                }
                copies.push_back(BufferCopy{total, lo - b.cpu_addr, static_cast<size_t>(hi - lo)});
                total += hi - lo;
            };
            for (const auto& [lo, hi] : ranges) {
                u64 start = lo;
                for (u64 a = lo; a < hi; ++a) {
                    if (is_gpu(a)) {
                        add(start, a);
                        while (a < hi && is_gpu(a)) {
                            ++a;
                        }
                        start = a;
                        --a;
                    }
                }
                add(start, hi);
            }
            w.trace.push_back("synchronize");
            World::SyncRec rec;
            for (const BufferCopy& c : copies) {
                rec.parts.emplace_back(c.dst_offset, c.size);
            }
            rec.total = total;
            w.syncs.push_back(rec);
            if (copies.empty()) {
                return;
            }
            UF::RunMappedUpload(*this, b, total, std::span<BufferCopy>(copies));
        }
    };

    Env env() {
        return Env{*this};
    }

    /// The Synchronize of a bind or of ObtainCPUBuffer: uploads, and does NOT mark.
    void SynchronizeOnly(int buf, u64 offset, u64 size) {
        Env e = env();
        e.Synchronize(buffers[static_cast<size_t>(buf)], buffers[static_cast<size_t>(buf)].cpu_addr + offset, static_cast<u32>(size));
    }

    /// The bind of a draw: synchronize, THEN mark (buffer_cache.h:894 and :902).
    void Bind(int buf, u64 offset, u64 size) {
        SynchronizeOnly(buf, offset, size);
        MarkUsage(buffers[static_cast<size_t>(buf)], offset, size);
    }

    /// MODEL of the public filter of InlineMemory (buffer_cache.h:2105-2111): the page must still have GPU-modified bytes. The body is the
    /// REAL InlineMemoryImplementation sequence.
    bool InlineMemory(u64 addr, std::span<const u8> bytes) {
        if (!PageHasGpuModified(addr, bytes.size())) {
            return false;
        }
        Env e = env();
        UF::RunInlineMemory(e, addr, bytes.size(), bytes);
        return true;
    }
    bool InlineMemory(u64 addr, size_t size, u8 pattern) {
        std::vector<u8> v(size, pattern);
        return InlineMemory(addr, std::span<const u8>(v));
    }

    // ---- results
    RunResult Execute() {
        RunWorker();
        return Run(q, buffers.size(), kBufSize);
    }
    std::vector<Pair> Pairs() {
        RunWorker();
        return Analyze(q);
    }
    u8 ExecAt(const RunResult& r, int buf, u64 off) const {
        return r.bytes[static_cast<size_t>(buf)][off];
    }
    bool BytesEqualOracle(const RunResult& r, int buf, u64 lo, u64 hi) const {
        return std::equal(r.bytes[static_cast<size_t>(buf)].begin() + static_cast<std::ptrdiff_t>(lo),
                          r.bytes[static_cast<size_t>(buf)].begin() + static_cast<std::ptrdiff_t>(hi),
                          oracle[static_cast<size_t>(buf)].begin() + static_cast<std::ptrdiff_t>(lo));
    }
};

using Trace = std::vector<std::string>;

// Ranges of the standard layout: page 0 of buffer 0 holds R (the range under test), a neighbour N that the GPU modified (so that the
// public filter of InlineMemory still passes after R is subtracted), and a separate region S.
constexpr u64 kR = 0x100;    // R = [0x100, 0x200)
constexpr u64 kRSize = 0x100;
constexpr u64 kN = 0x800;    // N = [0x800, 0x900), GPU-modified
constexpr u64 kS = 0x300;    // S = [0x300, 0x400), another 64-byte blocks than R

void StandardLayout(World& w) {
    w.MarkGpuModified(kBase + kN, 0x100);
}

constexpr u8 kP1 = 0xA1;
constexpr u8 kP2 = 0xB2;
constexpr u8 kG = 0xC3; // guest bytes of a synchronization



// ---------------------------------------------------------------------------------------------------------------------------------
// Helpers of the cases

std::vector<Ident> I(std::initializer_list<Ident> l) {
    std::vector<Ident> v(l);
    std::sort(v.begin(), v.end());
    return v;
}

Trace Tail(const Trace& t, size_t n) {
    return Trace(t.end() - static_cast<std::ptrdiff_t>(std::min(n, t.size())), t.end());
}

[[maybe_unused]] bool Contains(const Trace& t, const std::string& s) {
    return std::find(t.begin(), t.end(), s) != t.end();
}

/// A buffer of this world in the standard layout.
World MakeWorld() {
    World w;
    StandardLayout(w);
    return w;
}

/// An in-order stream staging request with fixed bytes, for the cases that call CopyBuffer directly.
Staging StreamFill(World& w, size_t size, u8 pattern) {
    World::Env e = w.env();
    Staging s = e.UploadStaging(size);
    REQUIRE(s.buffer == kStream);
    std::memset(s.mapped_span.data(), pattern, size);
    return s;
}

// ---------------------------------------------------------------------------------------------------------------------------------
// The command recipes (REAL), with traces written here as literals, not generated by the recipes (10.5.13, decision 3)

TEST_CASE("upload reorder: recipe, the in-order copy is A, copy, B and asks for a context outside the render pass", "[upload-reorder][recipe]") {
    World w = MakeWorld();
    const Staging s = StreamFill(w, 0x40, kP1);
    const std::array copies{BufferCopy{s.offset, 0x100, 0x40}};
    w.CopyBuffer(w.buffers[0], s, copies, true, false);
    CHECK(w.trace == Trace{"outside_render_pass", "A", "copy", "B"});
    w.Flush();
    const Queue& q = w.q;
    // The queue holds, in the main command buffer, exactly the barrier A, the copy and the barrier B, with the masks of the header.
    REQUIRE(q.subs[0].cb[kMain].size() == 3);
    CHECK(q.subs[0].cb[kMain][0].kind == Kind::Barrier);
    CHECK(q.subs[0].cb[kMain][1].kind == Kind::Copy);
    CHECK(q.subs[0].cb[kMain][2].kind == Kind::Barrier);
    CHECK(q.subs[0].cb[kMain][0].b.dst_stage == UF::Stage::Transfer);
    CHECK(q.subs[0].cb[kMain][2].b.dst_stage == UF::Stage::GraphicsCompute);
}

TEST_CASE("upload reorder: recipe, barrier = false records the copy alone, still outside the render pass", "[upload-reorder][recipe]") {
    World w = MakeWorld();
    const Staging s = StreamFill(w, 0x40, kP1);
    const std::array copies{BufferCopy{s.offset, 0x100, 0x40}};
    w.CopyBuffer(w.buffers[0], s, copies, false, false);
    CHECK(w.trace == Trace{"outside_render_pass", "copy"});
    w.Flush();
    CHECK(w.q.subs[0].cb[kMain].size() == 1);
}

TEST_CASE("upload reorder: recipe, the reordered branch is the begin barrier then the copy, with no A, no B and no render-pass request",
          "[upload-reorder][recipe]") {
    World w = MakeWorld();
    const Staging s = StreamFill(w, 0x40, kP1);
    const std::array copies{BufferCopy{s.offset, 0x100, 0x40}};
    w.CopyBuffer(w.buffers[0], s, copies, true, true);
    CHECK(w.trace == Trace{"upload_begin_barrier", "reordered_copy"});
    CHECK(w.Open().cb[kMain].empty());
    REQUIRE(w.Open().cb[kUpload].size() == 2);
    CHECK(w.Open().cb[kUpload][0].kind == Kind::Barrier);
    CHECK(w.Open().cb[kUpload][0].b.src_stage == UF::Stage::Transfer);
    CHECK(w.Open().cb[kUpload][0].b.src_access == UF::Access::TransferWrite);
    CHECK(w.Open().cb[kUpload][0].b.dst_stage == UF::Stage::Transfer);
    CHECK(w.Open().cb[kUpload][0].b.dst_access == (UF::Access::TransferRead | UF::Access::TransferWrite));
    CHECK(w.Open().cb[kUpload][1].kind == Kind::Copy);
}

TEST_CASE("upload reorder: recipe, a source that is not the stream buffer goes in order even with permission", "[upload-reorder][recipe]") {
    World w = MakeWorld();
    w.stream_busy = true;
    World::Env e = w.env();
    Staging s = e.UploadStaging(0x40);
    REQUIRE(s.buffer != kStream);
    std::memset(s.mapped_span.data(), kP1, 0x40);
    const std::array copies{BufferCopy{s.offset, 0x100, 0x40}};
    w.CopyBuffer(w.buffers[0], s, copies, true, true);
    CHECK(w.trace == Trace{"outside_render_pass", "A", "copy", "B"});
}

TEST_CASE("upload reorder: recipe, the end of a submission is barrier, End of upload, End of main, and the upload runs first", "[upload-reorder][recipe]") {
    World w = MakeWorld();
    w.Flush();
    CHECK(w.trace == Trace{"upload_end_barrier", "end_upload", "end_main"});
    CHECK(w.last_order == std::array<int, 2>{kUpload, kMain});
    REQUIRE(w.q.subs[0].cb[kUpload].size() == 1);
    CHECK(w.q.subs[0].cb[kUpload][0].b.dst_stage == UF::Stage::AllCommands);
    CHECK(w.q.subs[0].cb[kUpload][0].b.src_stage == UF::Stage::Transfer);
}

TEST_CASE("upload reorder: recipe, a reordered upload is ordered before the draw that reads it by the barrier at the end of the upload buffer",
          "[upload-reorder][recipe]") {
    // The end barrier is the only dependency from the upload command buffer to the main one. RAW, no A in between.
    World w = MakeWorld();
    REQUIRE(w.InlineMemory(kBase + kS, 0x100, kP1));
    REQUIRE(w.permissions.back());
    CHECK(Tail(w.trace, 1) == Trace{"reordered_copy"});
    w.Use(0, kS, 0x100);
    w.Flush();
    CHECK(w.Pairs().empty());
    const RunResult r = w.Execute();
    CHECK(r.reads.at(1) == std::vector<u8>(0x100, kP1)); // the draw reads the upload
}

// ---------------------------------------------------------------------------------------------------------------------------------
// 10.2: the three minimal cases

TEST_CASE("upload reorder: 10.2-1, an upload over bytes a draw used does not pass ahead of it", "[upload-reorder][t42]") {
    World w = MakeWorld();
    const int use = w.Use(0, kR, kRSize);
    REQUIRE(w.InlineMemory(kBase + kR, 0x100, kP2));
    CHECK_FALSE(w.permissions.back());
    CHECK(Tail(w.trace, 4) == Trace{"outside_render_pass", "A", "copy", "B"});
    w.Flush();
    CHECK(w.Pairs().empty());
    const RunResult r = w.Execute();
    CHECK(r.reads.at(use) == std::vector<u8>(0x100, 0)); // the draw saw the old bytes
    CHECK(w.ExecAt(r, 0, kR) == kP2);
}

TEST_CASE("upload reorder: 10.2-2, an independent region stays eligible (this case does not pass with never reordering)", "[upload-reorder][t42]") {
    World w = MakeWorld();
    w.Use(0, kR, kRSize);
    REQUIRE(w.InlineMemory(kBase + kS, 0x100, kP2)); // other 64-byte blocks of the same 4 KiB word
    CHECK(w.permissions.back());
    CHECK(Tail(w.trace, 1) == Trace{"reordered_copy"});
    CHECK(w.paths.back() == "reordered");
    w.Flush();
    CHECK(w.Pairs().empty());
}

TEST_CASE("upload reorder: 10.2-3, the boundary of submissions: a use at t, an upload at t+1 without a reset", "[upload-reorder][t42]") {
    World w = MakeWorld();
    w.Use(0, kR, kRSize);
    CHECK(w.Flush() == 1);
    REQUIRE(w.InlineMemory(kBase + kR, 0x100, kP2));
    CHECK_FALSE(w.permissions.back());
    CHECK(w.buffers[0].resets == 0);
    CHECK(w.buffers[0].last_usage_tick == 2); // T4.3 M1: the upload's own mark carries the tick of the submission it was recorded in
    CHECK(w.CurrentTick() == 2);
    w.Flush();
    CHECK(w.Pairs().empty());
}

TEST_CASE("upload reorder: 10.2-3, the reset before IsFree keeps the marks, at the limit and after it clears them", "[upload-reorder][t42]") {
    World w = MakeWorld();
    w.Use(0, kR, kRSize); // tick 1
    w.Flush();
    w.TickFrame(); // gpu_tick = 0: before
    CHECK(w.buffers[0].resets == 0);
    CHECK(w.buffers[0].IsRegionUsed(kR, kRSize));
    w.Use(0, kR, kRSize); // tick 2
    w.Flush();
    w.Complete(1);
    w.TickFrame(); // gpu_tick = 1 < last_usage_tick = 2: still before
    CHECK(w.buffers[0].resets == 0);
    CHECK(w.buffers[0].IsRegionUsed(kR, kRSize));
    w.Complete(2); // the limit: gpu_tick == last_usage_tick
    w.TickFrame();
    CHECK(w.buffers[0].resets == 1);
    CHECK_FALSE(w.buffers[0].IsRegionUsed(kR, kRSize));
    REQUIRE(w.InlineMemory(kBase + kR, 0x100, kP2));
    CHECK(w.permissions.back());
    CHECK(Tail(w.trace, 1) == Trace{"reordered_copy"});
    w.Complete(2); // a repeated value is allowed (monotonic, not strictly increasing)
    w.Flush();
    w.Complete(3);
    w.TickFrame(); // after again: IsFree(2) holds, so the buffer is reset once more (nothing was marked meanwhile)
    CHECK(w.buffers[0].resets == 2);
}

TEST_CASE("upload reorder: Complete is for a submission that was sent, monotonic, and nothing resets by hand", "[upload-reorder][t42]") {
    World w = MakeWorld();
    CHECK_THROWS_AS(w.Complete(1), Unsupported); // tick 1 is still open
    CHECK_THROWS_AS(w.Complete(0), Unsupported);
    w.Flush();
    w.Flush();
    w.Complete(2);
    CHECK_THROWS_AS(w.Complete(1), Unsupported); // backwards
    CHECK_THROWS_AS(w.Complete(3), Unsupported); // the open one
    CHECK(w.gpu_tick == 2);
    CHECK(w.buffers[0].resets == 0); // Complete did not reset anything
    CHECK(w.IsFree(2));
    CHECK_FALSE(w.IsFree(3));
}

TEST_CASE("upload reorder: a buffer is born marked (preparation modelled) and eligible only after the first reset", "[upload-reorder][t42]") {
    World w = MakeWorld();
    const int b = w.AddBuffer(kBase + 0x10000, 0x2000, true);
    w.MarkGpuModified(kBase + 0x10000 + 0x800, 0x100);
    REQUIRE(w.buffers[static_cast<size_t>(b)].last_usage_tick == 1);
    REQUIRE(w.InlineMemory(kBase + 0x10000 + 0x100, 0x40, kP1));
    CHECK_FALSE(w.permissions.back());
    w.Flush();
    w.Complete(1);
    w.TickFrame();
    REQUIRE(w.InlineMemory(kBase + 0x10000 + 0x100, 0x40, kP2));
    CHECK(w.permissions.back());
}

// ---------------------------------------------------------------------------------------------------------------------------------
// Smaller contracts of the flow

TEST_CASE("upload reorder: size zero marks nothing but still refreshes the tick, and the permission of an empty copy is separate",
          "[upload-reorder][t42]") {
    World w = MakeWorld();
    w.Flush(); // tick 2 open
    w.MarkUsage(w.buffers[0], 0x100, 0);
    CHECK(w.buffers[0].last_usage_tick == 2);
    CHECK_FALSE(w.buffers[0].IsRegionUsed(0x100, 0x10));
    w.Use(0, kR, kRSize);
    const std::array empty{BufferCopy{0, kS, 0}};
    CHECK(UF::CanReorderUpload(false, w.buffers[0], empty)); // IsUsed(.., 0) is false: eligible
    CHECK_FALSE(UF::CanReorderUpload(true, w.buffers[0], empty));
}

TEST_CASE("upload reorder: an empty copy is invalid input for the model (VUID-VkBufferCopy-size-01988), not a valid operation", "[upload-reorder][t42]") {
    World w = MakeWorld();
    const Staging s = StreamFill(w, 0x40, kP1);
    const std::array empty{BufferCopy{s.offset, 0x100, 0}};
    w.CopyBuffer(w.buffers[0], s, empty, true, true);
    w.Flush();
    CHECK_THROWS_AS(w.Pairs(), Unsupported);
    CHECK_THROWS_AS(w.Execute(), Unsupported);
}

TEST_CASE("upload reorder: a range that crosses the 4 KiB word of the tracker", "[upload-reorder][t42]") {
    World w = MakeWorld();
    w.Use(0, 0xF80, 0x100); // [0xF80, 0x1080)
    const auto used = [&](u64 off, u64 size) { return w.buffers[0].IsRegionUsed(off, size); };
    CHECK(used(0xFC0, 0x80));
    CHECK(used(0x1000, 0x10));
    CHECK_FALSE(used(0xF00, 0x40)); // the block before
    CHECK_FALSE(used(0x1080, 0x40)); // the block after
    w.MarkGpuModified(kBase + 0x1000, 0x10);
    REQUIRE(w.InlineMemory(kBase + 0x1080, 0x40, kP1));
    CHECK(w.permissions.back());
}

TEST_CASE("upload reorder: disable_buffer_reorder sends everything in order", "[upload-reorder][t42]") {
    World w = MakeWorld();
    w.disable_reorder = true;
    REQUIRE(w.InlineMemory(kBase + kS, 0x100, kP1)); // an independent region
    CHECK_FALSE(w.permissions.back());
    CHECK(Tail(w.trace, 4) == Trace{"outside_render_pass", "A", "copy", "B"});
    w.Flush();
    CHECK(w.q.subs[0].cb[kUpload].size() == 1); // only the end barrier: no upload copy
}

using Parts = std::vector<std::pair<u64, u64>>;

TEST_CASE("upload reorder: the staging limit is on the TOTAL of the copies, not on each", "[upload-reorder][t42]") {
    {
        World w = MakeWorld(); // one dirty page: total == region_size, still the stream
        w.SetGuest(kBase + 0x1000, 0x1000, kG);
        w.MarkCpuDirty(kBase + 0x1100, 0x40);
        w.SynchronizeOnly(0, 0x1100, 0x40);
        CHECK(w.syncs.back().parts == Parts{{0x1000, 0x1000}});
        CHECK(w.syncs.back().total == w.region_size);
        CHECK(w.permissions.back());
        CHECK(w.paths.back() == "reordered");
    }
    {
        World w = MakeWorld(); // two pages that are not contiguous: each copy fits the region, the total does not
        w.SetGuest(kBase + 0x1000, 0x1000, kG);
        w.SetGuest(kBase + 0x3000, 0x1000, kG);
        w.MarkCpuDirty(kBase + 0x1100, 0x40);
        w.MarkCpuDirty(kBase + 0x3100, 0x40);
        w.SynchronizeOnly(0, 0x1000, 0x3000);
        CHECK(w.syncs.back().parts == Parts{{0x1000, 0x1000}, {0x3000, 0x1000}});
        CHECK(w.syncs.back().total == 2 * w.region_size);
        CHECK(w.permissions.back()); // nothing marked
        CHECK(w.paths.back() == "in_order"); // permission true, source not the stream
    }
}

TEST_CASE("upload reorder: the CPU dirtiness is per 4 KiB page and the GPU ranges are subtracted afterwards (SynchronizeBuffer)",
          "[upload-reorder][t42]") {
    {
        World w = MakeWorld(); // R dirty, N (GPU-modified) in the same page: the page minus N, not the bytes of R
        w.MarkCpuDirty(kBase + kR, kRSize);
        w.SynchronizeOnly(0, kR, kRSize);
        CHECK(w.syncs.back().parts == Parts{{0, 0x800}, {0x900, 0x700}});
        CHECK(w.syncs.back().total == 0xF00);
        w.MarkGpuModified(kBase + 0x2000, 0x40); // and the clear is by page too: the page is clean now
        w.SynchronizeOnly(0, 0x600, 0x40);
        CHECK(w.syncs.back().parts.empty());
    }
    {
        World w = MakeWorld(); // the request is a few bytes, the range returned is the whole page, beyond the request
        w.MarkCpuDirty(kBase + 0x1100, 0x80);
        w.SynchronizeOnly(0, 0x1100, 0x100);
        CHECK(w.syncs.back().parts == Parts{{0x1000, 0x1000}});
    }
    {
        World w = MakeWorld(); // contiguous dirty pages are one range
        w.MarkCpuDirty(kBase + 0x1100, 0x10);
        w.MarkCpuDirty(kBase + 0x2100, 0x10);
        w.SynchronizeOnly(0, 0x1000, 0x2000);
        CHECK(w.syncs.back().parts == Parts{{0x1000, 0x2000}});
    }
    {
        World w = MakeWorld(); // two dirty pages, the first with N: 0x1f00 as the reviewer measured, above region_size
        w.MarkCpuDirty(kBase + 0x100, 0x10);
        w.MarkCpuDirty(kBase + 0x1100, 0x10);
        w.SynchronizeOnly(0, 0, 0x2000);
        CHECK(w.syncs.back().parts == Parts{{0, 0x800}, {0x900, 0x1700}});
        CHECK(w.syncs.back().total == 0x1F00);
        CHECK(w.syncs.back().total > w.region_size);
        CHECK(w.paths.back() == "in_order");
    }
}

TEST_CASE("upload reorder: the staging offset of a mapped upload is applied to every copy", "[upload-reorder][t42]") {
    World w = MakeWorld();
    w.SetGuest(kBase + 0x1000, 0x1000, 0x21);
    w.SetGuest(kBase + 0x2000, 0x1000, 0x22);
    w.MarkCpuDirty(kBase + 0x1100, 0x40);
    w.SynchronizeOnly(0, 0x1100, 0x40); // stream offset 0
    w.MarkCpuDirty(kBase + 0x2400, 0x40);
    w.SynchronizeOnly(0, 0x2400, 0x40); // stream offset > 0: the bytes come from there
    REQUIRE(w.paths.size() == 2);
    w.Flush();
    const RunResult r = w.Execute();
    CHECK(w.ExecAt(r, 0, 0x1100) == 0x21);
    CHECK(w.ExecAt(r, 0, 0x2400) == 0x22);
    CHECK(w.BytesEqualOracle(r, 0, 0, 0x3000));
}

TEST_CASE("upload reorder: the order of the calls of InlineMemory is the diagnostic first, then the subtraction, then the synchronization",
          "[upload-reorder][t42]") {
    World w = MakeWorld();
    REQUIRE(w.InlineMemory(kBase + kS, 0x40, kP1));
    REQUIRE(w.trace.size() >= 4);
    CHECK(w.trace[0] == "blkcmp_first");
    CHECK(w.trace[1] == "clear_download");
    CHECK(w.trace[2] == "subtract_gpu_modified");
    CHECK(w.trace[3] == "synchronize");
}

// ---------------------------------------------------------------------------------------------------------------------------------
// T4.3 M1: every copy of an upload marks its destination, after the permission and the record (docs 11.5.2, 11.5.11)

TEST_CASE("upload reorder: M1, a mapped upload marks the destination of each copy, not the staging offsets, after the permission and the record",
          "[upload-reorder][m1]") {
    World w = MakeWorld();
    w.SetGuest(kBase + 0x3000, 0x1000, 0x31);
    w.SetGuest(kBase + 0x2000, 0x1000, 0x21);
    w.MarkCpuDirty(kBase + 0x3100, 0x40);
    w.SynchronizeOnly(0, 0x3100, 0x40); // staging offset 0, destination page 0x3000
    w.Flush();                          // the next marks carry tick 2
    w.MarkCpuDirty(kBase + 0x2400, 0x40);
    const size_t marks_before = w.marks.size();
    w.SynchronizeOnly(0, 0x2400, 0x40); // staging offset 0x1000, destination page 0x2000
    REQUIRE(w.syncs.back().parts == Parts{{0x2000, 0x1000}});
    REQUIRE(w.marks.size() == marks_before + 1);
    const World::MarkRec& m = w.marks.back();
    CHECK(m.buffer == 0);
    CHECK(m.offset == 0x2000);
    CHECK(m.size == 0x1000);
    CHECK(m.tick == 2);
    CHECK(w.buffers[0].last_usage_tick == 2);
    // after the permission (asked once for this upload, answered true) and after the copy was recorded (one path more)
    CHECK(m.permissions_before == w.permissions.size());
    CHECK(w.permissions.back());
    CHECK(m.paths_before == w.paths.size());
    CHECK(w.paths.back() == "reordered"); // the first copy of the batch was still eligible: the mark did not block its own upload
    CHECK(w.buffers[0].IsRegionUsed(0x2000, 0x1000));
    // the staging offset 0x1000 is the destination 0x1000 of nothing: it must stay unmarked
    CHECK_FALSE(w.buffers[0].IsRegionUsed(0x1000, 0x1000));
}

TEST_CASE("upload reorder: M1, every copy of a batch marks its own destination", "[upload-reorder][m1]") {
    World w = MakeWorld();
    w.SetGuest(kBase, 0x1000, kG);
    w.MarkCpuDirty(kBase + kR, kRSize); // page 0 minus N: two copies, {0, 0x800} and {0x900, 0x700}
    const size_t marks_before = w.marks.size();
    w.SynchronizeOnly(0, kR, kRSize);
    REQUIRE(w.syncs.back().parts == Parts{{0, 0x800}, {0x900, 0x700}});
    REQUIRE(w.marks.size() == marks_before + 2);
    CHECK(w.marks[marks_before].offset == 0);
    CHECK(w.marks[marks_before].size == 0x800);
    CHECK(w.marks[marks_before + 1].offset == 0x900);
    CHECK(w.marks[marks_before + 1].size == 0x700);
    CHECK(w.buffers[0].IsRegionUsed(0, 0x800));
    CHECK(w.buffers[0].IsRegionUsed(0x900, 0x700));
    CHECK_FALSE(w.buffers[0].IsRegionUsed(kN, 0x100)); // the GPU-modified range was subtracted: not written, not marked
}

TEST_CASE("upload reorder: M1, InlineMemory marks the payload on the reordered branch and on the in-order ones", "[upload-reorder][m1]") {
    {
        World w = MakeWorld(); // reordered
        REQUIRE(w.InlineMemory(kBase + kS, 0x100, kP1));
        REQUIRE(w.permissions.back());
        REQUIRE(w.paths.back() == "reordered");
        REQUIRE(w.marks.size() == 1);
        CHECK(w.marks[0].offset == kS);
        CHECK(w.marks[0].size == 0x100);
        CHECK(w.marks[0].tick == 1);
        CHECK(w.marks[0].permissions_before == 1);
        CHECK(w.marks[0].paths_before == 1);
        CHECK(w.buffers[0].IsRegionUsed(kS, 0x100));
    }
    {
        World w = MakeWorld(); // in order by the permission
        w.Use(0, kR, kRSize);
        REQUIRE(w.InlineMemory(kBase + kR, 0x100, kP1));
        REQUIRE_FALSE(w.permissions.back());
        REQUIRE(w.paths.back() == "in_order");
        REQUIRE(w.marks.size() == 1);
        CHECK(w.marks[0].offset == kR);
        CHECK(w.marks[0].size == 0x100);
    }
    {
        World w = MakeWorld(); // out of the stream although the permission is true (fallback staging)
        w.stream_busy = true;
        REQUIRE(w.InlineMemory(kBase + kS, 0x100, kP1));
        REQUIRE(w.permissions.back());
        REQUIRE(w.paths.back() == "in_order");
        REQUIRE(w.marks.size() == 1);
        CHECK(w.marks[0].offset == kS);
        CHECK(w.buffers[0].IsRegionUsed(kS, 0x100));
    }
}

TEST_CASE("upload reorder: M1, the reset waits for the pending write and the next upload goes in order (H2a, minimal)", "[upload-reorder][m1]") {
    World w = MakeWorld();
    w.Use(0, kR, kRSize); // tick 1
    w.Flush();
    REQUIRE(w.InlineMemory(kBase + kR, 0x100, kP1)); // tick 2: in order, marks
    REQUIRE_FALSE(w.permissions.back());
    w.Flush();
    w.Complete(1); // the use finished; the write (submission 2) is still pending
    w.TickFrame();
    CHECK(w.buffers[0].resets == 0);
    CHECK(w.buffers[0].last_usage_tick == 2);
    CHECK(w.buffers[0].IsRegionUsed(kR, kRSize));
    REQUIRE(w.InlineMemory(kBase + kR, 0x100, kP2));
    CHECK_FALSE(w.permissions.back());
    CHECK(w.paths.back() == "in_order");
    CHECK(w.buffers[0].last_usage_tick == 3); // the second write renewed the tick
    w.Flush();
    w.Complete(2);
    w.TickFrame();
    CHECK(w.buffers[0].resets == 0); // submission 3 (the second write) is still pending
    w.Complete(3); // both writes finished: now the reset is legitimate
    w.TickFrame();
    CHECK(w.buffers[0].resets == 1);
}

TEST_CASE("upload reorder: M1, regions of other blocks in the same submission are both reordered (the mark of one does not block the other)",
          "[upload-reorder][m1]") {
    World w = MakeWorld();
    REQUIRE(w.InlineMemory(kBase + kS, 0x100, kP1));
    REQUIRE(w.permissions.back());
    REQUIRE(w.InlineMemory(kBase + 0x500, 0x100, kP2));
    CHECK(w.permissions.back());
    CHECK(w.paths == std::vector<std::string>{"reordered", "reordered"});
    CHECK(w.marks.size() == 2);
    w.Flush();
    CHECK(w.Pairs().empty());
    CHECK(w.q.subs[0].cb[kUpload].size() == 4); // the begin barrier, both copies and the end barrier
}

// ---------------------------------------------------------------------------------------------------------------------------------
// T4.3 M2: the begin barrier of the upload command buffer, claimed on the worker and rearmed only by a new command buffer (docs 11.5.11).
// The traces are literals; the sequence claim -> barrier -> copy is the REAL recipe EmitReorderedCopy, the cycle of the command buffers
// (the worker's allocation) is the MODEL of the READ code Scheduler::AllocateWorkerCommandBuffer.

/// A reordered copy of one 64-byte block at `dst`, straight through CopyBuffer (the permission is given by the caller of the case).
void ReorderedCopy(World& w, u64 dst, u8 pattern) {
    const Staging st = StreamFill(w, 0x40, pattern);
    const std::array copies{BufferCopy{st.offset, dst, 0x40}};
    w.CopyBuffer(w.buffers[0], st, copies, true, true);
}

/// An in-order copy (barrier A, copy, barrier B) of one 64-byte block.
void InOrderCopy(World& w, u64 dst, u8 pattern) {
    const Staging st = StreamFill(w, 0x40, pattern);
    const std::array copies{BufferCopy{st.offset, dst, 0x40}};
    w.CopyBuffer(w.buffers[0], st, copies, true, false);
}

/// The number of begin barriers in a command buffer, and whether each is immediately followed by a copy.
size_t BeginBarriersIn(const std::vector<Cmd>& cb) {
    size_t n = 0;
    for (size_t i = 0; i < cb.size(); ++i) {
        const Cmd& c = cb[i];
        if (c.kind == Kind::Barrier && c.b.src_stage == UF::kBarrierUploadBegin.src_stage &&
            c.b.src_access == UF::kBarrierUploadBegin.src_access && c.b.dst_stage == UF::kBarrierUploadBegin.dst_stage &&
            c.b.dst_access == UF::kBarrierUploadBegin.dst_access) {
            ++n;
            REQUIRE(i + 1 < cb.size());
            REQUIRE(cb[i + 1].kind == Kind::Copy); // begin -> copy, with nothing in between
        }
    }
    return n;
}

TEST_CASE("upload reorder: begin barrier, the descriptor has the masks of the design with Vulkan's numeric values", "[upload-reorder][begin]") {
    CHECK(UF::kBarrierUploadBegin.src_stage == 0x00001000);  // VK_PIPELINE_STAGE_TRANSFER_BIT
    CHECK(UF::kBarrierUploadBegin.src_access == 0x00001000); // VK_ACCESS_TRANSFER_WRITE_BIT
    CHECK(UF::kBarrierUploadBegin.dst_stage == 0x00001000);
    CHECK(UF::kBarrierUploadBegin.dst_access == 0x00001800); // TRANSFER_READ | TRANSFER_WRITE
}

TEST_CASE("upload reorder: begin barrier, the gate claims once and is rearmed only by Rearm", "[upload-reorder][begin]") {
    UF::UploadBeginGate g;
    CHECK(g.Claim());
    CHECK_FALSE(g.Claim());
    CHECK_FALSE(g.Claim());
    g.Rearm();
    CHECK(g.Claim());
    CHECK_FALSE(g.Claim());
    g.Rearm();
    g.Rearm(); // idempotent
    CHECK(g.Claim());
    CHECK_FALSE(g.Claim());
}

TEST_CASE("upload reorder: begin barrier, the first reordered copy of a command buffer is begin then copy and the rest do not repeat it",
          "[upload-reorder][begin]") {
    World w = MakeWorld();
    ReorderedCopy(w, 0x100, kP1);
    CHECK(w.trace == Trace{"upload_begin_barrier", "reordered_copy"});
    ReorderedCopy(w, 0x300, kP2);
    ReorderedCopy(w, 0x500, kP1);
    CHECK(w.trace == Trace{"upload_begin_barrier", "reordered_copy", "reordered_copy", "reordered_copy"});
    CHECK(w.begin_barriers == 1);
    REQUIRE(w.Open().cb[kUpload].size() == 4);
    CHECK(w.Open().cb[kUpload][0].kind == Kind::Barrier);
    CHECK(w.Open().cb[kUpload][1].kind == Kind::Copy);
    CHECK(w.Open().cb[kUpload][2].kind == Kind::Copy);
    CHECK(w.Open().cb[kUpload][3].kind == Kind::Copy);
}

TEST_CASE("upload reorder: begin barrier, chunks and dispatches without a submission do not rearm it", "[upload-reorder][begin]") {
    World w = MakeWorld();
    ReorderedCopy(w, 0x100, kP1);
    w.Dispatch();
    w.Dispatch();
    ReorderedCopy(w, 0x300, kP2);
    w.Dispatch();
    ReorderedCopy(w, 0x500, kP1);
    CHECK(w.trace == Trace{"upload_begin_barrier", "reordered_copy", "reordered_copy", "reordered_copy"});
    CHECK(w.begin_barriers == 1);
    CHECK(w.worker_sub == 0);
}

TEST_CASE("upload reorder: begin barrier, a new command buffer after a submission carries it again, one per command buffer",
          "[upload-reorder][begin]") {
    World w = MakeWorld();
    ReorderedCopy(w, 0x100, kP1);
    ReorderedCopy(w, 0x300, kP2);
    w.Flush();
    CHECK(w.worker_sub == 1);
    ReorderedCopy(w, 0x500, kP1);
    ReorderedCopy(w, 0x700, kP2);
    w.Flush();
    ReorderedCopy(w, 0x900, kP1);
    CHECK(w.trace == Trace{"upload_begin_barrier", "reordered_copy", "reordered_copy", "upload_end_barrier", "end_upload", "end_main",
                           "upload_begin_barrier", "reordered_copy", "reordered_copy", "upload_end_barrier", "end_upload", "end_main",
                           "upload_begin_barrier", "reordered_copy"});
    CHECK(w.begin_barriers == 3);
    CHECK(BeginBarriersIn(w.q.subs[0].cb[kUpload]) == 1);
    CHECK(BeginBarriersIn(w.q.subs[1].cb[kUpload]) == 1);
    CHECK(BeginBarriersIn(w.q.subs[2].cb[kUpload]) == 1);
}

TEST_CASE("upload reorder: begin barrier, a submission without a reordered upload records none, neither the in-order one nor the empty one",
          "[upload-reorder][begin]") {
    World w = MakeWorld();
    w.Flush(); // empty submission
    InOrderCopy(w, 0x100, kP1);
    w.Flush(); // only an in-order copy
    CHECK(w.begin_barriers == 0);
    CHECK(w.trace == Trace{"upload_end_barrier", "end_upload", "end_main", "outside_render_pass", "A", "copy", "B", "upload_end_barrier",
                           "end_upload", "end_main"});
    CHECK(w.q.subs[0].cb[kUpload].size() == 1); // the end barrier only
    CHECK(w.q.subs[1].cb[kUpload].size() == 1);
    // and the first reordered copy afterwards still gets it: an earlier submission without upload did not consume the gate
    ReorderedCopy(w, 0x300, kP2);
    CHECK(w.begin_barriers == 1);
    CHECK(Tail(w.trace, 2) == Trace{"upload_begin_barrier", "reordered_copy"});
}

TEST_CASE("upload reorder: begin barrier, the producer closes the submission while the worker is in the middle of its command buffer: no second barrier",
          "[upload-reorder][begin]") {
    World w = MakeWorld();
    w.worker_lag = true;
    ReorderedCopy(w, 0x100, kP1);
    w.RunWorkerSome(1); // the worker recorded the first copy (barrier + copy) and stops there
    CHECK(w.begin_barriers == 1);
    ReorderedCopy(w, 0x300, kP2); // same submission, still queued
    w.Flush();                    // the producer submits: nothing about the worker's gate may change here
    w.RunWorkerSome(1);           // the worker records the second copy into the SAME command buffer
    CHECK(w.begin_barriers == 1);
    CHECK(BeginBarriersIn(w.q.subs[0].cb[kUpload]) == 1);
    w.RunWorker(); // the submit command: End, then the allocation that rearms
    ReorderedCopy(w, 0x500, kP1);
    w.RunWorker();
    CHECK(w.begin_barriers == 2);
    CHECK(BeginBarriersIn(w.q.subs[1].cb[kUpload]) == 1);
    w.Flush();
    CHECK(w.Pairs().empty());
}

TEST_CASE("upload reorder: begin barrier, a producer that records ahead of a lagging worker still gets one barrier in each right command buffer",
          "[upload-reorder][begin]") {
    World w = MakeWorld();
    w.worker_lag = true;
    ReorderedCopy(w, 0x100, kP1);
    ReorderedCopy(w, 0x300, kP2);
    w.Flush(); // the producer is in submission 2 while the worker has not run anything
    ReorderedCopy(w, 0x500, kP1);
    w.Flush();
    ReorderedCopy(w, 0x700, kP2);
    w.Flush();
    InOrderCopy(w, 0x900, kP1); // submission 4: only an in-order copy
    w.Flush();
    // the producer is four submissions ahead: nothing has been recorded into any upload command buffer, no barrier claimed
    CHECK(w.begin_barriers == 0);
    CHECK(w.worker_sub == 0);
    CHECK(w.q.subs[0].cb[kUpload].empty());
    CHECK(w.q.subs[1].cb[kUpload].empty());
    w.RunWorker(); // the worker catches up
    CHECK(w.worker_sub == 4);
    CHECK(w.begin_barriers == 3);
    CHECK(BeginBarriersIn(w.q.subs[0].cb[kUpload]) == 1); // copies 1 and 2: one barrier
    CHECK(BeginBarriersIn(w.q.subs[1].cb[kUpload]) == 1);
    CHECK(BeginBarriersIn(w.q.subs[2].cb[kUpload]) == 1);
    CHECK(BeginBarriersIn(w.q.subs[3].cb[kUpload]) == 0); // the in-order submission has none
    CHECK(w.q.subs[0].cb[kUpload].size() == 4);           // barrier, two copies, end barrier
    CHECK(w.q.subs[3].cb[kUpload].size() == 1);
    CHECK(w.Pairs().empty());
}

// ---------------------------------------------------------------------------------------------------------------------------------
// The detector: normative self-tests (Vulkan's rules; docs 10.5.13, answer 1). Queues built by hand, with literal masks.

namespace Hand {
Cmd Write(int op, u32 stage, u64 lo, u64 hi, int buffer = 0) {
    Cmd c;
    c.kind = Kind::Copy;
    c.stage = stage;
    c.access = (stage == UF::Stage::Transfer) ? UF::Access::TransferWrite : Vk::AccessShaderWrite;
    c.write = true;
    c.buffer = buffer;
    c.lo = lo;
    c.hi = hi;
    c.op = op;
    c.part = 0;
    c.payload.assign(hi - lo, static_cast<u8>(op + 1));
    return c;
}
Cmd Read(int op, u32 stage, u64 lo, u64 hi, int buffer = 0) {
    Cmd c;
    c.kind = Kind::Use;
    c.stage = stage;
    c.access = (stage == UF::Stage::Transfer) ? UF::Access::TransferRead : Vk::AccessShaderRead;
    c.write = false;
    c.buffer = buffer;
    c.lo = lo;
    c.hi = hi;
    c.op = op;
    c.part = 0;
    c.payload.assign(hi - lo, 0);
    return c;
}
Cmd Bar(BarrierDesc b) {
    Cmd c;
    c.kind = Kind::Barrier;
    c.b = b;
    return c;
}
Cmd BufBar(BarrierDesc b, int buffer, u64 lo, u64 hi) {
    Cmd c = Bar(b);
    c.ranged = true;
    c.bbuffer = buffer;
    c.blo = lo;
    c.bhi = hi;
    return c;
}
Sub& S(Queue& q) {
    Sub& s = q.Add(q.subs.size() + 1);
    s.sent = true;
    return s;
}
std::vector<Pair> Go(const Queue& q) {
    return Analyze(q);
}
} // namespace Hand

TEST_CASE("detector: a transfer write followed by a barrier whose destination excludes TRANSFER leaves the next transfer write unordered",
          "[upload-reorder][detector]") {
    Queue q;
    Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0, 64), Hand::Bar(UF::kBarrierB)};
    Hand::S(q).cb[kUpload] = {Hand::Write(1, UF::Stage::Transfer, 0, 64)};
    const auto p = Hand::Go(q);
    REQUIRE(p.size() == 1);
    CHECK(Idents(p) == I({{0, 0, 1, 0}}));
    CHECK_FALSE(p[0].exec);
    CHECK_FALSE(p[0].mem);
    CHECK(p[0].need_mem);
}

TEST_CASE("detector: the same trace with a barrier whose destination includes TRANSFER is ordered", "[upload-reorder][detector]") {
    Queue q;
    BarrierDesc ok = UF::kBarrierB;
    ok.dst_stage |= UF::Stage::Transfer;
    ok.dst_access |= UF::Access::TransferWrite;
    Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0, 64), Hand::Bar(ok)};
    Hand::S(q).cb[kUpload] = {Hand::Write(1, UF::Stage::Transfer, 0, 64)};
    CHECK(Hand::Go(q).empty());
}

TEST_CASE("detector: a chain through an operation in both scopes is ordered", "[upload-reorder][detector]") {
    Queue q;
    const BarrierDesc b1{UF::Stage::Transfer, UF::Access::TransferWrite, UF::Stage::ComputeShader, UF::Access::MemoryRead | UF::Access::MemoryWrite};
    const BarrierDesc b2{UF::Stage::ComputeShader, UF::Access::MemoryWrite, UF::Stage::Transfer, UF::Access::TransferWrite};
    // Z is a compute operation on ANOTHER buffer: it only provides the operation of the intersection.
    Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0, 64), Hand::Bar(b1), Hand::Write(9, UF::Stage::ComputeShader, 0, 8, 1),
                            Hand::Bar(b2), Hand::Write(1, UF::Stage::Transfer, 0, 64)};
    const auto p = Hand::Go(q);
    CHECK(p.empty());
}

TEST_CASE("detector: a chain without an operation in the intersection is not ordered", "[upload-reorder][detector]") {
    const BarrierDesc b1{UF::Stage::Transfer, UF::Access::TransferWrite, UF::Stage::ComputeShader, UF::Access::MemoryRead | UF::Access::MemoryWrite};
    const BarrierDesc b2{UF::Stage::ComputeShader, UF::Access::MemoryWrite, UF::Stage::Transfer, UF::Access::TransferWrite};
    {
        Queue q; // no operation between the barriers at all
        Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0, 64), Hand::Bar(b1), Hand::Bar(b2), Hand::Write(1, UF::Stage::Transfer, 0, 64)};
        const auto p = Hand::Go(q);
        REQUIRE(p.size() == 1);
        CHECK_FALSE(p[0].exec);
    }
    {
        Queue q; // an operation, but in a stage outside the intersection (fragment, not compute)
        Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0, 64), Hand::Bar(b1), Hand::Read(9, UF::Stage::FragmentShader, 0, 8, 1),
                                Hand::Bar(b2), Hand::Write(1, UF::Stage::Transfer, 0, 64)};
        const auto p = Hand::Go(q);
        REQUIRE(p.size() == 1);
        CHECK_FALSE(p[0].exec);
    }
}

TEST_CASE("detector: the same stages with insufficient accesses still report RAW and WAW", "[upload-reorder][detector]") {
    // Transfer -> transfer, but the source access is TRANSFER_READ: nothing is made available for the earlier write.
    const BarrierDesc weak{UF::Stage::Transfer, UF::Access::TransferRead, UF::Stage::Transfer, UF::Access::TransferRead | UF::Access::TransferWrite};
    {
        Queue q; // WAW
        Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0, 64), Hand::Bar(weak), Hand::Write(1, UF::Stage::Transfer, 0, 64)};
        const auto p = Hand::Go(q);
        REQUIRE(p.size() == 1);
        CHECK(p[0].exec);
        CHECK_FALSE(p[0].mem);
    }
    {
        Queue q; // RAW: a transfer write, then a transfer read
        Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0, 64), Hand::Bar(weak), Hand::Read(1, UF::Stage::Transfer, 0, 64)};
        const auto p = Hand::Go(q);
        REQUIRE(p.size() == 1);
        CHECK(p[0].exec);
        CHECK_FALSE(p[0].mem);
    }
}

TEST_CASE("detector: a WAR hazard needs only an execution dependency", "[upload-reorder][detector]") {
    const BarrierDesc exec_only{UF::Stage::FragmentShader, 0, UF::Stage::Transfer, 0};
    Queue q;
    Hand::S(q).cb[kMain] = {Hand::Read(0, UF::Stage::FragmentShader, 0, 64), Hand::Bar(exec_only), Hand::Write(1, UF::Stage::Transfer, 0, 64)};
    CHECK(Hand::Go(q).empty());
    Queue q2; // without the barrier the WAR is reported, with exec = false
    Hand::S(q2).cb[kMain] = {Hand::Read(0, UF::Stage::FragmentShader, 0, 64), Hand::Write(1, UF::Stage::Transfer, 0, 64)};
    const auto p = Hand::Go(q2);
    REQUIRE(p.size() == 1);
    CHECK_FALSE(p[0].exec);
    CHECK_FALSE(p[0].need_mem);
}

TEST_CASE("detector: a barrier on another buffer range gives the execution dependency but not the memory one", "[upload-reorder][detector]") {
    Cmd other = Hand::Bar(BarrierDesc{UF::Stage::Transfer, UF::Access::TransferWrite, UF::Stage::Transfer, UF::Access::TransferWrite});
    other.ranged = true;
    other.bbuffer = 0;
    other.blo = 0x1000;
    other.bhi = 0x1100;
    {
        Queue q;
        Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0, 64), other, Hand::Write(1, UF::Stage::Transfer, 0, 64)};
        const auto p = Hand::Go(q);
        REQUIRE(p.size() == 1);
        CHECK(p[0].exec);
        CHECK_FALSE(p[0].mem);
    }
    other.blo = 0;
    other.bhi = 0x100; // covers the hazard
    {
        Queue q;
        Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0, 64), other, Hand::Write(1, UF::Stage::Transfer, 0, 64)};
        CHECK(Hand::Go(q).empty());
    }
    other.bbuffer = 1; // the right range of ANOTHER buffer
    {
        Queue q;
        Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0, 64), other, Hand::Write(1, UF::Stage::Transfer, 0, 64)};
        const auto p = Hand::Go(q);
        REQUIRE(p.size() == 1);
        CHECK_FALSE(p[0].mem);
    }
}

TEST_CASE("detector: an image barrier does not make the writes of a buffer available", "[upload-reorder][detector]") {
    Cmd img = Hand::Bar(BarrierDesc{UF::Stage::Transfer, UF::Access::MemoryWrite, UF::Stage::Transfer, UF::Access::MemoryRead | UF::Access::MemoryWrite});
    img.image = true;
    Queue q;
    Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0, 64), img, Hand::Write(1, UF::Stage::Transfer, 0, 64)};
    const auto p = Hand::Go(q);
    REQUIRE(p.size() == 1);
    CHECK(p[0].exec);
    CHECK_FALSE(p[0].mem);
}

TEST_CASE("detector: two uploads are not ordered by a barrier that comes after both", "[upload-reorder][detector]") {
    Queue q;
    Hand::S(q).cb[kUpload] = {Hand::Write(0, UF::Stage::Transfer, 0, 64), Hand::Write(1, UF::Stage::Transfer, 0, 64),
                              Hand::Bar(UF::kBarrierUploadEnd)};
    const auto p = Hand::Go(q);
    REQUIRE(p.size() == 1);
    CHECK_FALSE(p[0].exec);
}

TEST_CASE("detector: a barrier before the first access orders nothing", "[upload-reorder][detector]") {
    Queue q;
    Hand::S(q).cb[kMain] = {Hand::Bar(UF::kBarrierA), Hand::Write(0, UF::Stage::Transfer, 0, 64), Hand::Write(1, UF::Stage::Transfer, 0, 64)};
    CHECK(Hand::Go(q).size() == 1);
}

TEST_CASE("detector: ALL_COMMANDS expands, MEMORY_WRITE covers a write and MEMORY_READ does not", "[upload-reorder][detector]") {
    {
        Queue q;
        Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0, 64),
                                Hand::Bar(BarrierDesc{UF::Stage::AllCommands, UF::Access::MemoryWrite, UF::Stage::AllCommands, UF::Access::MemoryRead | UF::Access::MemoryWrite}),
                                Hand::Write(1, UF::Stage::ComputeShader, 0, 64)};
        CHECK(Hand::Go(q).empty());
    }
    {
        Queue q; // MEMORY_READ as the source does not make a write available
        Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0, 64),
                                Hand::Bar(BarrierDesc{UF::Stage::AllCommands, UF::Access::MemoryRead, UF::Stage::AllCommands, UF::Access::MemoryRead | UF::Access::MemoryWrite}),
                                Hand::Write(1, UF::Stage::ComputeShader, 0, 64)};
        const auto p = Hand::Go(q);
        REQUIRE(p.size() == 1);
        CHECK(p[0].exec);
        CHECK_FALSE(p[0].mem);
    }
}

TEST_CASE("detector: a barrier orders across command buffers and across submissions of the queue", "[upload-reorder][detector]") {
    Queue q;
    Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0, 64), Hand::Bar(UF::kBarrierA)};
    Hand::S(q);
    Hand::S(q).cb[kUpload] = {Hand::Write(1, UF::Stage::Transfer, 0, 64)};
    CHECK(Hand::Go(q).empty()); // A: source includes TRANSFER, destination TRANSFER, positions between the two
}

TEST_CASE("detector: logical stages, a source fragment stage covers earlier vertex work", "[upload-reorder][detector]") {
    Queue q;
    const BarrierDesc b{UF::Stage::FragmentShader, 0, UF::Stage::Transfer, 0};
    Hand::S(q).cb[kMain] = {Hand::Read(0, UF::Stage::VertexShader, 0, 64), Hand::Bar(b), Hand::Write(1, UF::Stage::Transfer, 0, 64)};
    CHECK(Hand::Go(q).empty());
    Queue q2; // the source vertex stage does NOT cover a later fragment read
    const BarrierDesc b2{UF::Stage::VertexShader, 0, UF::Stage::Transfer, 0};
    Hand::S(q2).cb[kMain] = {Hand::Read(0, UF::Stage::FragmentShader, 0, 64), Hand::Bar(b2), Hand::Write(1, UF::Stage::Transfer, 0, 64)};
    CHECK(Hand::Go(q2).size() == 1);
}

// ---- R1: the scope of MEMORY is the explicit stages (aliases expanded); only EXECUTION widens logically. Both counter-examples of the
// review (history/reviewer-2026-11.md 3) are the first two cases; the others are positive and negative controls at both ends.

TEST_CASE("detector R1: a write at the vertex stage is not made available by a barrier whose source is only the fragment stage",
          "[upload-reorder][detector]") {
    Queue q;
    Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::VertexShader, 0, 64),
                            Hand::Bar(BarrierDesc{UF::Stage::FragmentShader, UF::Access::MemoryWrite, UF::Stage::Transfer, UF::Access::TransferWrite}),
                            Hand::Write(1, UF::Stage::Transfer, 0, 64)};
    const auto p = Hand::Go(q);
    REQUIRE(p.size() == 1);
    CHECK(Idents(p) == I({{0, 0, 1, 0}}));
    CHECK(p[0].exec); // the execution scope widens to the earlier stage
    CHECK_FALSE(p[0].mem); // the access scope does not
}

TEST_CASE("detector R1: a barrier whose destination is only the vertex stage does not make the write visible to a fragment read",
          "[upload-reorder][detector]") {
    Queue q;
    Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0, 64),
                            Hand::Bar(BarrierDesc{UF::Stage::Transfer, UF::Access::TransferWrite, UF::Stage::VertexShader, Vk::AccessShaderRead}),
                            Hand::Read(1, UF::Stage::FragmentShader, 0, 64)};
    const auto p = Hand::Go(q);
    REQUIRE(p.size() == 1);
    CHECK(Idents(p) == I({{0, 0, 1, 0}}));
    CHECK(p[0].exec);
    CHECK_FALSE(p[0].mem);
}

TEST_CASE("detector R1: the same stage named explicitly at the source, or by ALL_GRAPHICS or ALL_COMMANDS, makes the write available",
          "[upload-reorder][detector]") {
    for (const u32 src : {UF::Stage::VertexShader, UF::Stage::AllGraphics, UF::Stage::AllCommands}) {
        Queue q;
        Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::VertexShader, 0, 64),
                                Hand::Bar(BarrierDesc{src, UF::Access::MemoryWrite, UF::Stage::Transfer, UF::Access::TransferWrite}),
                                Hand::Write(1, UF::Stage::Transfer, 0, 64)};
        INFO("source stage mask " << src);
        CHECK(Hand::Go(q).empty());
    }
}

TEST_CASE("detector R1: the same stage named explicitly at the destination, or by ALL_GRAPHICS or ALL_COMMANDS, makes the write visible",
          "[upload-reorder][detector]") {
    for (const u32 dst : {UF::Stage::FragmentShader, UF::Stage::AllGraphics, UF::Stage::AllCommands}) {
        Queue q;
        Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0, 64),
                                Hand::Bar(BarrierDesc{UF::Stage::Transfer, UF::Access::TransferWrite, dst, Vk::AccessShaderRead}),
                                Hand::Read(1, UF::Stage::FragmentShader, 0, 64)};
        INFO("destination stage mask " << dst);
        CHECK(Hand::Go(q).empty());
    }
}

TEST_CASE("detector R1: a compute stage in the source does not make a fragment write available (no alias reaches it)", "[upload-reorder][detector]") {
    Queue q;
    Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::FragmentShader, 0, 64),
                            Hand::Bar(BarrierDesc{UF::Stage::ComputeShader, UF::Access::MemoryWrite, UF::Stage::Transfer, UF::Access::TransferWrite}),
                            Hand::Write(1, UF::Stage::Transfer, 0, 64)};
    const auto p = Hand::Go(q);
    REQUIRE(p.size() == 1);
    CHECK_FALSE(p[0].exec); // compute is not logically earlier than fragment
    CHECK_FALSE(p[0].mem);
}

TEST_CASE("detector R1: WAR with only the logical widening of the execution scope is accepted at both ends", "[upload-reorder][detector]") {
    {
        Queue q; // source: the barrier names fragment, the read happened at vertex
        Hand::S(q).cb[kMain] = {Hand::Read(0, UF::Stage::VertexShader, 0, 64),
                                Hand::Bar(BarrierDesc{UF::Stage::FragmentShader, 0, UF::Stage::Transfer, 0}),
                                Hand::Write(1, UF::Stage::Transfer, 0, 64)};
        CHECK(Hand::Go(q).empty());
    }
    {
        Queue q; // destination: the barrier names vertex, the write happens at fragment
        Hand::S(q).cb[kMain] = {Hand::Read(0, UF::Stage::Transfer, 0, 64),
                                Hand::Bar(BarrierDesc{UF::Stage::Transfer, 0, UF::Stage::VertexShader, 0}),
                                Hand::Write(1, UF::Stage::FragmentShader, 0, 64)};
        CHECK(Hand::Go(q).empty());
    }
}

TEST_CASE("detector R1: the access and the range are checked at BOTH ends of the memory dependency", "[upload-reorder][detector]") {
    {
        Queue q; // the destination access does not cover a write
        Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0, 64),
                                Hand::Bar(BarrierDesc{UF::Stage::Transfer, UF::Access::TransferWrite, UF::Stage::Transfer, UF::Access::TransferRead}),
                                Hand::Write(1, UF::Stage::Transfer, 0, 64)};
        const auto p = Hand::Go(q);
        REQUIRE(p.size() == 1);
        CHECK(p[0].exec);
        CHECK_FALSE(p[0].mem);
    }
    {
        Queue q; // a chain: the first barrier covers the range of the source access, the last one does not cover the destination's
        const BarrierDesc d1{UF::Stage::Transfer, UF::Access::TransferWrite, UF::Stage::ComputeShader, UF::Access::MemoryRead | UF::Access::MemoryWrite};
        const BarrierDesc d2{UF::Stage::ComputeShader, UF::Access::MemoryWrite, UF::Stage::Transfer, UF::Access::TransferWrite};
        Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0, 64), Hand::BufBar(d1, 0, 0, 64),
                                Hand::Write(9, UF::Stage::ComputeShader, 0, 8, 1), Hand::BufBar(d2, 0, 64, 128),
                                Hand::Write(1, UF::Stage::Transfer, 0, 64)};
        const auto p = Hand::Go(q);
        REQUIRE(p.size() == 1);
        CHECK(p[0].exec);
        CHECK_FALSE(p[0].mem);
    }
    {
        Queue q; // the same chain with the end barrier on the right range: ordered
        const BarrierDesc d1{UF::Stage::Transfer, UF::Access::TransferWrite, UF::Stage::ComputeShader, UF::Access::MemoryRead | UF::Access::MemoryWrite};
        const BarrierDesc d2{UF::Stage::ComputeShader, UF::Access::MemoryWrite, UF::Stage::Transfer, UF::Access::TransferWrite};
        Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0, 64), Hand::BufBar(d1, 0, 0, 64),
                                Hand::Write(9, UF::Stage::ComputeShader, 0, 8, 1), Hand::BufBar(d2, 0, 0, 64),
                                Hand::Write(1, UF::Stage::Transfer, 0, 64)};
        CHECK(Hand::Go(q).empty());
    }
    {
        Queue q; // a chain whose last barrier names the vertex stage: a fragment read is not visible through it
        const BarrierDesc d1{UF::Stage::Transfer, UF::Access::TransferWrite, UF::Stage::ComputeShader, UF::Access::MemoryRead | UF::Access::MemoryWrite};
        const BarrierDesc d2{UF::Stage::ComputeShader, UF::Access::MemoryWrite, UF::Stage::VertexShader, Vk::AccessShaderRead};
        Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0, 64), Hand::Bar(d1), Hand::Write(9, UF::Stage::ComputeShader, 0, 8, 1),
                                Hand::Bar(d2), Hand::Read(1, UF::Stage::FragmentShader, 0, 64)};
        const auto p = Hand::Go(q);
        REQUIRE(p.size() == 1);
        CHECK(p[0].exec);
        CHECK_FALSE(p[0].mem);
    }
}

// ---- R2: the bytes of a hazard may be covered by SEVERAL barriers between them; the union of their ranges is what counts.

TEST_CASE("detector R2: two buffer barriers that cover the two halves of a 64-byte hazard between them synchronize it", "[upload-reorder][detector]") {
    const BarrierDesc b{UF::Stage::Transfer, UF::Access::TransferWrite, UF::Stage::Transfer, UF::Access::TransferRead};
    Queue q;
    Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0, 64), Hand::BufBar(b, 0, 0, 32), Hand::BufBar(b, 0, 32, 64),
                            Hand::Read(1, UF::Stage::Transfer, 0, 64)};
    CHECK(Hand::Go(q).empty());
}

TEST_CASE("detector R2: a gap of one byte between the barriers leaves a hazard without memory dependency", "[upload-reorder][detector]") {
    const BarrierDesc b{UF::Stage::Transfer, UF::Access::TransferWrite, UF::Stage::Transfer, UF::Access::TransferRead};
    {
        Queue q;
        Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0, 64), Hand::BufBar(b, 0, 0, 32), Hand::BufBar(b, 0, 33, 64),
                                Hand::Read(1, UF::Stage::Transfer, 0, 64)};
        const auto p = Hand::Go(q);
        REQUIRE(p.size() == 1);
        CHECK(p[0].exec);
        CHECK_FALSE(p[0].mem);
    }
    {
        Queue q; // overlapping ranges are fine
        Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0, 64), Hand::BufBar(b, 0, 0, 40), Hand::BufBar(b, 0, 24, 64),
                                Hand::Read(1, UF::Stage::Transfer, 0, 64)};
        CHECK(Hand::Go(q).empty());
    }
}

TEST_CASE("detector R2: only the bytes the two accesses share must be covered", "[upload-reorder][detector]") {
    const BarrierDesc b{UF::Stage::Transfer, UF::Access::TransferWrite, UF::Stage::Transfer, UF::Access::TransferRead};
    Queue q; // the write is [0,64), the read [32,96): the shared bytes are [32,64)
    Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0, 64), Hand::BufBar(b, 0, 32, 48), Hand::BufBar(b, 0, 48, 64),
                            Hand::Read(1, UF::Stage::Transfer, 32, 96)};
    CHECK(Hand::Go(q).empty());
}

TEST_CASE("detector R2: a memory barrier covers all bytes, a buffer barrier of another buffer none, and an empty range is rejected", "[upload-reorder][detector]") {
    const BarrierDesc b{UF::Stage::Transfer, UF::Access::TransferWrite, UF::Stage::Transfer, UF::Access::TransferRead};
    {
        Queue q; // half of the bytes by a buffer barrier, the rest by a global memory barrier
        Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0, 64), Hand::BufBar(b, 0, 0, 16), Hand::Bar(b),
                                Hand::Read(1, UF::Stage::Transfer, 0, 64)};
        CHECK(Hand::Go(q).empty());
    }
    {
        Queue q; // [32,64) comes from a barrier on ANOTHER buffer
        Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0, 64), Hand::BufBar(b, 0, 0, 32), Hand::BufBar(b, 1, 32, 64),
                                Hand::Read(1, UF::Stage::Transfer, 0, 64)};
        const auto p = Hand::Go(q);
        REQUIRE(p.size() == 1);
        CHECK_FALSE(p[0].mem);
    }
    {
        Queue q;
        Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0, 64), Hand::BufBar(b, 0, 32, 32), Hand::Read(1, UF::Stage::Transfer, 0, 64)};
        CHECK_THROWS_AS(Hand::Go(q), Unsupported);
    }
}

TEST_CASE("detector: unsupported input is rejected, not accepted as ordered", "[upload-reorder][detector]") {
    {
        Queue q;
        Hand::S(q).cb[kMain] = {Hand::Bar(BarrierDesc{Vk::TopOfPipe, 0, UF::Stage::Transfer, 0})};
        CHECK_THROWS_AS(Hand::Go(q), Unsupported);
    }
    {
        Queue q;
        Hand::S(q).cb[kMain] = {Hand::Bar(BarrierDesc{UF::Stage::Transfer, Vk::AccessIndirectRead, UF::Stage::Transfer, 0}),
                                Hand::Write(0, UF::Stage::Transfer, 0, 64)};
        CHECK_THROWS_AS(Hand::Go(q), Unsupported);
    }
    {
        Queue q; // an access whose stage is not concrete
        Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::AllCommands, 0, 64)};
        CHECK_THROWS_AS(Hand::Go(q), Unsupported);
    }
    {
        Queue q; // an empty range
        Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 64, 64)};
        CHECK_THROWS_AS(Hand::Go(q), Unsupported);
    }
    {
        Queue q; // commands in a submission that was not sent
        Hand::S(q);
        Sub& open = q.Add(2);
        open.cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0, 64)};
        CHECK_THROWS_AS(Hand::Go(q), Unsupported);
    }
}


// ---- T4.3 M2: what the begin barrier orders in the detector (queues built by hand with literal descriptors)

TEST_CASE("detector: the begin barrier orders a TRANSFER write of the previous submission before the first transfer of the next upload buffer",
          "[upload-reorder][detector][begin]") {
    Queue q;
    Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0x100, 0x200)}; // submission 1, main
    Sub& s2 = Hand::S(q);
    s2.cb[kUpload] = {Hand::Bar(UF::kBarrierUploadBegin), Hand::Write(1, UF::Stage::Transfer, 0x100, 0x200)};
    CHECK(Hand::Go(q).empty());
}

TEST_CASE("detector: without the begin barrier the same two transfer writes are unordered (the model counts no dependency from the host)",
          "[upload-reorder][detector][begin]") {
    Queue q;
    Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0x100, 0x200)};
    Hand::S(q).cb[kUpload] = {Hand::Write(1, UF::Stage::Transfer, 0x100, 0x200)};
    const auto pairs = Hand::Go(q);
    REQUIRE(pairs.size() == 1);
    CHECK_FALSE(pairs[0].exec);
    CHECK_FALSE(pairs[0].mem);
}

TEST_CASE("detector: a begin barrier whose source access is only TRANSFER_READ does not make the write available", "[upload-reorder][detector][begin]") {
    const BarrierDesc weak{UF::Stage::Transfer, UF::Access::TransferRead, UF::Stage::Transfer,
                           UF::Access::TransferRead | UF::Access::TransferWrite};
    Queue q;
    Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0x100, 0x200)};
    Hand::S(q).cb[kUpload] = {Hand::Bar(weak), Hand::Write(1, UF::Stage::Transfer, 0x100, 0x200)};
    const auto pairs = Hand::Go(q);
    REQUIRE(pairs.size() == 1);
    CHECK(pairs[0].exec);
    CHECK_FALSE(pairs[0].mem);
}

TEST_CASE("detector: a begin barrier whose destination access is only TRANSFER_READ does not make a transfer WRITE visible",
          "[upload-reorder][detector][begin]") {
    const BarrierDesc weak{UF::Stage::Transfer, UF::Access::TransferWrite, UF::Stage::Transfer, UF::Access::TransferRead};
    Queue q;
    Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0x100, 0x200)};
    Hand::S(q).cb[kUpload] = {Hand::Bar(weak), Hand::Write(1, UF::Stage::Transfer, 0x100, 0x200)};
    const auto pairs = Hand::Go(q);
    REQUIRE(pairs.size() == 1);
    CHECK(pairs[0].exec);
    CHECK_FALSE(pairs[0].mem);
}

TEST_CASE("detector: the begin barrier does not cover a SHADER write of the previous submission (declared residue, docs 11.5.1)",
          "[upload-reorder][detector][begin]") {
    Queue q;
    Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::FragmentShader, 0x100, 0x200)};
    Hand::S(q).cb[kUpload] = {Hand::Bar(UF::kBarrierUploadBegin), Hand::Write(1, UF::Stage::Transfer, 0x100, 0x200)};
    const auto pairs = Hand::Go(q);
    REQUIRE(pairs.size() == 1);
    CHECK_FALSE(pairs[0].exec);
}

TEST_CASE("detector: the begin barrier is placed before the copy, not after it", "[upload-reorder][detector][begin]") {
    Queue q;
    Hand::S(q).cb[kMain] = {Hand::Write(0, UF::Stage::Transfer, 0x100, 0x200)};
    Hand::S(q).cb[kUpload] = {Hand::Write(1, UF::Stage::Transfer, 0x100, 0x200), Hand::Bar(UF::kBarrierUploadBegin)};
    CHECK(Hand::Go(q).size() == 1);
}

// ---------------------------------------------------------------------------------------------------------------------------------
// The directed scenarios of H1, H2a, H2b and H3 (docs 10.5.2 to 10.5.5, with the assembly of 10.5.13). Each builder issues the program
// in order, asserts its own PRE-CONDITIONS with normal REQUIREs (so that an error of assembly cannot hide in the expected failure) and
// returns the identities of the accesses it issued, taken from the program, not from the detector.

struct Params {
    u64 off = kR;
    u64 size = kRSize;
    u8 p1 = kP1;
    u8 p2 = kP2;
    u8 g = kG;
    int gap = 1; // submissions between the older write and the newer upload (1 = adjacent)
};

struct Ops {
    int older = -1; // the older write (program order)
    int newer = -1; // the newer upload
    int part_older = 0;
    int part_newer = 0;
    std::vector<Ident> expect; // the pairs the rule of the family says are unordered (no dependency)
    std::vector<Ident> inv;    // the pairs the queue runs in the opposite order to the program's
};

[[maybe_unused]] Ident Id(int a, int pa, int b, int pb) {
    if (std::tie(b, pb) < std::tie(a, pa)) {
        return {b, pb, a, pa};
    }
    return {a, pa, b, pb};
}

/// A first synchronization whose total exceeds the staging region: [R] plus a far range D2 (a bind-less Synchronize: ObtainCPUBuffer's
/// pattern). Source of the write: not the stream buffer, so it goes in order although nothing was marked (H1, size-driven).
void BigSync(World& w, const Params& p) {
    w.SetGuest(kBase, 0x1000, p.g);          // page 0: R, and N inside the same page
    w.SetGuest(kBase + 0x2000, 0x1000, p.g); // page 2
    w.MarkCpuDirty(kBase + p.off, p.size);   // the CPU dirtied R: its whole page is dirty
    w.MarkCpuDirty(kBase + 0x2000, 0x10);    // and one far page
    const size_t before = w.syncs.size();
    w.SynchronizeOnly(0, 0, 0x3000);
    REQUIRE(w.syncs.size() == before + 1);
    // pages, then N subtracted: the copy that covers R is part 0
    REQUIRE(w.syncs.back().parts == Parts{{0, 0x800}, {0x900, 0x700}, {0x2000, 0x1000}});
    REQUIRE(w.syncs.back().total == 0x1F00);
    REQUIRE(w.syncs.back().total > w.region_size);
    for (const auto& part : w.syncs.back().parts) {
        REQUIRE(part.second <= w.region_size);
    }
    REQUIRE(p.off + p.size <= 0x800);
}

void RequirePrecondUnmarked(const World& w, const Params& p) {
    REQUIRE_FALSE(w.buffers[0].IsRegionUsed(p.off, p.size));
    REQUIRE(w.PageHasGpuModified(kBase + p.off, p.size));
}

/// H1, size-driven: W1 (op0) in order (its source is not the stream) over unmarked bytes, then U2 (op1) in the same submission.
/// T4.3 M1: W1's mark, made after its permission, blocks U2's reordering, so U2 goes in order too and the program order holds.
/// Before M1 U2 was reordered and inverted with W1 (docs 10.5.2); that defect is proved by the mutations, not asserted here.
Ops BuildH1Size(World& w, const Params& p) {
    const int base = w.next_op;
    [[maybe_unused]] const size_t pb = w.permissions.size();
    RequirePrecondUnmarked(w, p);
    BigSync(w, p);
    REQUIRE(w.permissions.size() == pb + 1);
    REQUIRE(w.permissions[pb]);                       // permission true: nothing was marked when it was computed
    REQUIRE(w.paths[pb] == "in_order");               // but the source is not the stream buffer
    REQUIRE(w.buffers[0].IsRegionUsed(p.off, p.size)); // M1: marked after the permission
    REQUIRE(w.buffers[0].last_usage_tick == w.CurrentTick());
    REQUIRE(w.InlineMemory(kBase + p.off, p.size, p.p2));
    REQUIRE(w.permissions.size() == pb + 2);
    REQUIRE_FALSE(w.permissions[pb + 1]);
    REQUIRE(w.paths[pb + 1] == "in_order");
    REQUIRE(w.CurrentTick() == 1); // the same submission
    w.Flush();
    return Ops{base, base + 1, 0, 0, {}, {}};
}

/// H1, alternative by occupancy (the frequency is unknown): the stream is busy for W1, free for U2. With M1, U2 goes in order.
Ops BuildH1Occupancy(World& w, const Params& p) {
    const int base = w.next_op;
    [[maybe_unused]] const size_t pb = w.permissions.size();
    RequirePrecondUnmarked(w, p);
    w.stream_busy = true;
    REQUIRE(w.InlineMemory(kBase + p.off, p.size, p.p1));
    w.stream_busy = false;
    REQUIRE(w.permissions[pb]);
    REQUIRE(w.paths[pb] == "in_order");
    REQUIRE(w.buffers[0].IsRegionUsed(p.off, p.size)); // T4.3 M1
    REQUIRE(w.InlineMemory(kBase + p.off, p.size, p.p2));
    REQUIRE_FALSE(w.permissions[pb + 1]);
    REQUIRE(w.paths[pb + 1] == "in_order");
    REQUIRE(w.CurrentTick() == 1);
    w.Flush();
    return Ops{base, base + 1, 0, 0, {}, {}};
}

/// H1 control: a bind marks the range right after its synchronization, so the next upload is blocked.
Ops BuildH1BindControl(World& w, const Params& p) {
    const int base = w.next_op;
    [[maybe_unused]] const size_t pb = w.permissions.size();
    BigSync(w, p);
    REQUIRE(w.paths[pb] == "in_order");
    w.MarkUsage(w.buffers[0], p.off, p.size); // the bind's MarkUsage
    REQUIRE(w.buffers[0].IsRegionUsed(p.off, p.size));
    REQUIRE(w.InlineMemory(kBase + p.off, p.size, p.p2));
    REQUIRE_FALSE(w.permissions.back());
    REQUIRE(w.paths.back() == "in_order");
    w.Flush();
    return Ops{base, base + 1, 0, 0, {}, {}};
}

/// H2a (docs 10.5.3): the use at t, the in-order write at t+1 that does not mark, the Composite flush, the completion of t, the reset,
/// the next upload. `inline_write` false is the control: W1 comes from a bind (synchronize, then mark).
/// `extra_flushes` empty submissions between the reset and the upload.
Ops BuildH2a(World& w, const Params& p, bool inline_write, int extra_flushes = 0) {
    const int base = w.next_op;
    [[maybe_unused]] const size_t pb = w.permissions.size();
    RequirePrecondUnmarked(w, p);
    const int use = w.Use(0, p.off, p.size); // op0: tick 1
    w.Note("D", "buffer_cache.mutex", "draw binds R: MarkUsage, last_usage_tick = 1");
    w.Flush();
    w.Note("D", "", "mid-frame Flush closes submission 1");
    REQUIRE(use == base);
    REQUIRE(w.buffers[0].last_usage_tick == 1);
    int w1_op;
    if (inline_write) {
        REQUIRE(w.InlineMemory(kBase + p.off, p.size, p.p1));
        w1_op = base + 1;
        REQUIRE(w.buffers[0].IsRegionUsed(p.off, p.size));
    } else {
        w.SetGuest(kBase + p.off, p.size, p.p1);
        w.MarkCpuDirty(kBase + p.off, p.size);
        w.Bind(0, p.off, p.size);
        w1_op = base + 1;
    }
    w.Note("D", "buffer_cache.mutex", inline_write ? "inline write W1: in order, MarkWritten renews the tick" : "bind: synchronize W1, then MarkUsage");
    REQUIRE_FALSE(w.permissions.back()); // marked by the use at tick 1: the write goes in order
    REQUIRE(w.paths.back() == "in_order");
    REQUIRE(w.buffers[0].last_usage_tick == 2u); // T4.3 M1: both the bind and the inline write carry the tick of the write's submission
    w.Flush();
    w.Note("D", "", "Composite Flush closes submission 2 (W1)");
    w.Complete(1);
    w.Note("G", "", "the GPU finishes submission 1; submission 2 is pending");
    w.Note("W", "execution_mutex", "Refresh may observe tick 1 (possibility, not an automatic step)");
    REQUIRE(w.gpu_tick == 1);
    w.TickFrame();
    w.Note("D", "buffer_cache.mutex", "TickFrame: IsFree(last_usage_tick) decides the reset (it waits for submission 2)");
    // gpu_tick 1 < last_usage_tick 2: the write is still pending, so the reset waits (the bind always did; M1 makes the inline write do it)
    REQUIRE(w.buffers[0].resets == 0);
    REQUIRE(w.buffers[0].IsRegionUsed(p.off, p.size));
    for (int i = 0; i < extra_flushes; ++i) {
        w.Flush();
    }
    REQUIRE(w.InlineMemory(kBase + p.off, p.size, p.p2));
    const int u2_op = w1_op + 1;
    w.Note("D", "buffer_cache.mutex", "upload U2 over R");
    REQUIRE_FALSE(w.permissions.back());
    REQUIRE(w.paths.back() == "in_order");
    w.Flush();
    w.Note("D", "", "Flush of the submission of U2");
    // The rule of the family: W1's mark is alive, so U2 is in order and A orders it after W1. No gap, in either variant.
    return Ops{w1_op, u2_op, 0, 0, {}, {}};
}

/// H2b: W1 in order (H1's size-driven assembly) in submission 1, U2 in submission 1 + gap. T4.3 M1: W1's mark holds, U2 goes in order.
Ops BuildH2b(World& w, const Params& p) {
    const int base = w.next_op;
    [[maybe_unused]] const size_t pb = w.permissions.size();
    RequirePrecondUnmarked(w, p);
    BigSync(w, p);
    REQUIRE(w.permissions[pb]);
    REQUIRE(w.paths[pb] == "in_order");
    REQUIRE(w.buffers[0].IsRegionUsed(p.off, p.size)); // T4.3 M1
    for (int i = 0; i < p.gap; ++i) {
        w.Flush();
    }
    // no TickFrame, no Complete: the mark of W1 is alive, so U2 goes in order whatever the gap (the legitimate reset is H2c)
    REQUIRE(w.InlineMemory(kBase + p.off, p.size, p.p2));
    REQUIRE_FALSE(w.permissions.back());
    REQUIRE(w.paths.back() == "in_order");
    REQUIRE(w.CurrentTick() == static_cast<u64>(1 + p.gap));
    w.Flush();
    return Ops{base, base + 1, 0, 0, {}, {}};
}

/// H2c with a closing barrier: the legitimate reset (see BuildH2c), but an in-order copy of ANOTHER buffer after W1 in the same submission:
/// its barrier A (TRANSFER on both sides) lies between W1 and U2 in the queue, so the gap is closed by it and not by the begin barrier of M2.
Ops BuildH2cInterveningA(World& w, const Params& p) {
    const int base = w.next_op;
    [[maybe_unused]] const size_t pb = w.permissions.size();
    RequirePrecondUnmarked(w, p);
    BigSync(w, p);
    REQUIRE(w.paths[pb] == "in_order");
    const int other = w.AddBuffer(kBase + 0x10000, 0x2000, false);
    w.MarkUsage(w.buffers[static_cast<size_t>(other)], 0x100, 0x40);
    w.SetGuest(kBase + 0x10000 + 0x100, 0x40, 0x77);
    w.MarkCpuDirty(kBase + 0x10000 + 0x100, 0x40);
    w.SynchronizeOnly(other, 0x100, 0x40);
    REQUIRE_FALSE(w.permissions.back());
    REQUIRE(w.paths.back() == "in_order");
    w.Flush(); // submission 1 closes with W1 and the copy of the other buffer
    w.Complete(1);
    w.TickFrame();
    REQUIRE(w.buffers[0].resets == 1);
    REQUIRE_FALSE(w.buffers[0].IsRegionUsed(p.off, p.size));
    REQUIRE(w.InlineMemory(kBase + p.off, p.size, p.p2));
    REQUIRE(w.permissions.back());
    REQUIRE(w.paths.back() == "reordered");
    w.Flush();
    return Ops{base, base + 2, 0, 0, {}, {}};
}

/// H2b protected: in order, then in order again on the same bytes in the next submission.
Ops BuildH2bInOrderToInOrder(World& w, const Params& p) {
    const int base = w.next_op;
    [[maybe_unused]] const size_t pb = w.permissions.size();
    w.MarkUsage(w.buffers[0], p.off, p.size);
    REQUIRE(w.PageHasGpuModified(kBase + p.off, p.size));
    REQUIRE(w.InlineMemory(kBase + p.off, p.size, p.p1));
    REQUIRE_FALSE(w.permissions.back());
    w.Flush();
    REQUIRE(w.InlineMemory(kBase + p.off, p.size, p.p2));
    REQUIRE_FALSE(w.permissions.back());
    REQUIRE(w.paths.back() == "in_order");
    w.Flush();
    return Ops{base, base + 1, 0, 0, {}, {}};
}

/// H2b protected: a reordered upload, then an in-order write in the next submission.
Ops BuildH2bUploadToLater(World& w, const Params& p) {
    const int base = w.next_op;
    [[maybe_unused]] const size_t pb = w.permissions.size();
    REQUIRE(w.InlineMemory(kBase + p.off, p.size, p.p1));
    REQUIRE(w.permissions.back());
    REQUIRE(w.paths.back() == "reordered");
    w.Flush();
    w.MarkUsage(w.buffers[0], p.off, p.size);
    REQUIRE(w.InlineMemory(kBase + p.off, p.size, p.p2));
    REQUIRE_FALSE(w.permissions.back());
    REQUIRE(w.paths.back() == "in_order");
    w.Flush();
    return Ops{base, base + 1, 0, 0, {}, {}};
}

/// The barriers between two copies in the order the queue runs them, as descriptors, except the begin barrier of M2.
std::vector<BarrierDesc> BarriersBetween(const Queue& q, int op_from, int op_to) {
    std::vector<BarrierDesc> out;
    bool inside = false;
    for (const Sub& sub : q.subs) {
        if (!sub.sent) {
            continue;
        }
        for (int cb : sub.order) {
            for (const Cmd& c : sub.cb[static_cast<size_t>(cb)]) {
                if (c.kind == Kind::Copy && c.op == op_to) {
                    return out;
                }
                if (inside && c.kind == Kind::Barrier) {
                    const BarrierDesc& d = UF::kBarrierUploadBegin;
                    if (!(c.b.src_stage == d.src_stage && c.b.src_access == d.src_access && c.b.dst_stage == d.dst_stage &&
                          c.b.dst_access == d.dst_access)) {
                        out.push_back(c.b);
                    }
                }
                if (c.kind == Kind::Copy && c.op == op_from) {
                    inside = true;
                }
            }
        }
    }
    return out;
}

/// H2c (docs 11.5.6 and 11.5.11): W1 in order at submission s, the GPU finishes s, the legitimate reset clears the mark (TickFrame by
/// IsFree only), and U2 is reordered into the upload buffer of s+1, adjacent. The only dependency the model can count between them is the
/// begin barrier of M2: B (after W1) has no TRANSFER at the destination. The builder asserts that nothing else lies between W1 and U2.
Ops BuildH2c(World& w, const Params& p) {
    const int base = w.next_op;
    [[maybe_unused]] const size_t pb = w.permissions.size();
    RequirePrecondUnmarked(w, p);
    w.stream_busy = true; // W1's source is not the stream buffer: in order although the permission is true
    REQUIRE(w.InlineMemory(kBase + p.off, p.size, p.p1));
    w.stream_busy = false;
    REQUIRE(w.permissions[pb]);
    REQUIRE(w.paths[pb] == "in_order");
    REQUIRE(w.buffers[0].IsRegionUsed(p.off, p.size)); // M1: marked by the write
    REQUIRE(w.CurrentTick() == 1);
    w.Flush();     // submission s = 1 holds W1
    w.Complete(1); // the GPU finished it
    w.TickFrame(); // the reset is legitimate: the write is done
    REQUIRE(w.buffers[0].resets == 1);
    REQUIRE_FALSE(w.buffers[0].IsRegionUsed(p.off, p.size));
    REQUIRE(w.InlineMemory(kBase + p.off, p.size, p.p2));
    REQUIRE(w.permissions.back()); // U2 is eligible after the reset...
    REQUIRE(w.paths.back() == "reordered"); // ...and goes to the upload buffer of submission 2, adjacent
    REQUIRE(w.CurrentTick() == 2);
    w.Flush();
    // nothing orders W1 before U2 except the barrier B after W1 (whose destination excludes TRANSFER) and, with M2, the begin barrier
    const std::vector<BarrierDesc> between = BarriersBetween(w.q, base, base + 1);
    REQUIRE(between.size() == 1);
    REQUIRE(between[0].src_stage == UF::kBarrierB.src_stage);
    REQUIRE(between[0].dst_stage == UF::kBarrierB.dst_stage);
    REQUIRE(between[0].dst_access == UF::kBarrierB.dst_access);
    return Ops{base, base + 1, 0, 0, {}, {}};
}

/// H3, one call: the synchronization of InlineMemoryImplementation uploads the CPU-dirty bytes of R after the subtraction of the
/// GPU-modified ones, and the payload covers the same bytes.
Ops BuildH3Single(World& w, const Params& p) {
    const int base = w.next_op;
    [[maybe_unused]] const size_t pb = w.permissions.size();
    w.SetGuest(kBase, 0x1000, p.g);
    w.MarkCpuDirty(kBase + p.off, 4); // a CPU write of a few bytes dirties the page
    RequirePrecondUnmarked(w, p);
    const size_t sb = w.syncs.size();
    REQUIRE(w.InlineMemory(kBase + p.off, p.size, p.p2));
    // the synchronization of the call uploads the page minus N, which overlaps the payload (part 0); after the subtraction of R
    REQUIRE(w.syncs.size() == sb + 1);
    REQUIRE(w.syncs.back().parts == Parts{{0, 0x800}, {0x900, 0x700}});
    REQUIRE(p.off + p.size <= 0x800);
    REQUIRE(w.permissions.size() == pb + 2); // the synchronization's upload, then the payload
    REQUIRE(w.permissions[pb]);
    REQUIRE(w.paths[pb] == "reordered");
    // T4.3 M1: the synchronization's copies mark R after the permission, so the payload (second permission) goes in order
    REQUIRE_FALSE(w.permissions[pb + 1]);
    REQUIRE(w.paths[pb + 1] == "in_order");
    REQUIRE(w.CurrentTick() == 1);
    w.Flush();
    return Ops{base, base + 1, 0, 0, {}, {}};
}

/// H3, two calls over the same bytes, nothing marked in between.
Ops BuildH3TwoCalls(World& w, const Params& p) {
    const int base = w.next_op;
    [[maybe_unused]] const size_t pb = w.permissions.size();
    RequirePrecondUnmarked(w, p);
    REQUIRE(w.InlineMemory(kBase + p.off, p.size, p.p1));
    REQUIRE(w.PageHasGpuModified(kBase + p.off, p.size)); // the public filter still passes
    REQUIRE(w.InlineMemory(kBase + p.off, p.size, p.p2));
    REQUIRE(w.permissions[pb]);
    REQUIRE(w.paths[pb] == "reordered");
    REQUIRE_FALSE(w.permissions[pb + 1]); // T4.3 M1: the first upload marked R
    REQUIRE(w.paths[pb + 1] == "in_order");
    w.Flush();
    return Ops{base, base + 1, 0, 0, {}, {}};
}

/// H3 control: a use marks R between the two uploads.
Ops BuildH3Control(World& w, const Params& p) {
    const int base = w.next_op;
    [[maybe_unused]] const size_t pb = w.permissions.size();
    REQUIRE(w.InlineMemory(kBase + p.off, p.size, p.p1));
    REQUIRE(w.paths[pb] == "reordered");
    w.MarkUsage(w.buffers[0], p.off, p.size);
    REQUIRE(w.InlineMemory(kBase + p.off, p.size, p.p2));
    REQUIRE_FALSE(w.permissions.back());
    REQUIRE(w.paths.back() == "in_order");
    w.Flush();
    return Ops{base, base + 1, 0, 0, {}, {}};
}

// ---- H1

TEST_CASE("upload reorder: H1 sibling, the write in order marks its bytes and the upload of the same submission follows it in order", "[upload-reorder][h1]") {
    World w = MakeWorld();
    const Params p;
    const Ops o = BuildH1Size(w, p); // asserts: W1 permission true, in order, mark alive after it; U2 permission false, in order
    CHECK(o.inv.empty());
    CHECK(Inversions(w.q) == o.inv);
    CHECK(w.Pairs().empty());
    // both writes sit in the main command buffer, A and B around each; nothing in the upload command buffer but the end barrier
    CHECK(w.q.subs[0].cb[kUpload].size() == 1);
    const RunResult r = w.Execute();
    CHECK(w.ExecAt(r, 0, p.off) == p.p2);
    CHECK(w.oracle[0][p.off] == p.p2);
}

TEST_CASE("upload reorder: H1 the final bytes follow the program order", "[upload-reorder][h1]") {
    World w = MakeWorld();
    const Params p;
    BuildH1Size(w, p);
    const RunResult r = w.Execute();
    REQUIRE(w.BytesEqualOracle(r, 0, p.off, p.off + p.size));
}

TEST_CASE("upload reorder: H1 by occupancy of the stream (frequency unknown) keeps the program order too", "[upload-reorder][h1]") {
    World w = MakeWorld();
    const Params p;
    const Ops o = BuildH1Occupancy(w, p);
    CHECK(Idents(w.Pairs()).empty());
    CHECK(Inversions(w.q) == o.inv);
    CHECK(o.inv.empty());
    const RunResult r = w.Execute();
    CHECK(w.ExecAt(r, 0, p.off) == p.p2);
    CHECK(w.BytesEqualOracle(r, 0, p.off, p.off + p.size));
}

TEST_CASE("upload reorder: H1 control, a bind marks right after its synchronization and the next upload is blocked", "[upload-reorder][h1]") {
    World w = MakeWorld();
    const Params p;
    BuildH1BindControl(w, p);
    CHECK(w.Pairs().empty());
    const RunResult r = w.Execute();
    CHECK(w.BytesEqualOracle(r, 0, p.off, p.off + p.size));
    CHECK(w.ExecAt(r, 0, p.off) == p.p2);
}

// ---- H2a (later submission; the variant in the SAME submission stays a hypothesis that depends on the thread premise of 10.5.13,
// decision 1: no case, no [!shouldfail], no invented concurrency)

TEST_CASE("upload reorder: H2a sibling, the write's mark carries its tick, the reset waits for the pending write and U2 goes in order",
          "[upload-reorder][h2a]") {
    World w = MakeWorld();
    const Params p;
    const Ops o = BuildH2a(w, p, true);
    // the script of docs 10.5.3 with the ticks after each action
    const std::vector<Step> expect{
        {"D", "buffer_cache.mutex", 1, 0, "draw binds R: MarkUsage, last_usage_tick = 1"},
        {"D", "", 2, 0, "mid-frame Flush closes submission 1"},
        {"D", "buffer_cache.mutex", 2, 0, "inline write W1: in order, MarkWritten renews the tick"},
        {"D", "", 3, 0, "Composite Flush closes submission 2 (W1)"},
        {"G", "", 3, 1, "the GPU finishes submission 1; submission 2 is pending"},
        {"W", "execution_mutex", 3, 1, "Refresh may observe tick 1 (possibility, not an automatic step)"},
        {"D", "buffer_cache.mutex", 3, 1, "TickFrame: IsFree(last_usage_tick) decides the reset (it waits for submission 2)"},
        {"D", "buffer_cache.mutex", 3, 1, "upload U2 over R"},
        {"D", "", 4, 1, "Flush of the submission of U2"},
    };
    CHECK(w.script == expect);
    CHECK(o.expect.empty());
    CHECK(w.Pairs().empty());
    // W1 sits in the main buffer of submission 2 (A, copy, B); U2 is in order too, in the main buffer of submission 3, and the upload
    // command buffers hold only their end barriers
    CHECK(w.q.subs[1].cb[kMain].size() == 3);
    CHECK(w.q.subs[2].cb[kMain].size() == 3);
    CHECK(w.q.subs[2].cb[kUpload].size() == 1);
    const RunResult r = w.Execute();
    CHECK(w.BytesEqualOracle(r, 0, p.off, p.off + p.size));
}

TEST_CASE("upload reorder: H2a no pair of accesses without a dependency", "[upload-reorder][h2a]") {
    World w = MakeWorld();
    const Params p;
    BuildH2a(w, p, true);
    REQUIRE(w.Pairs().empty());
}

TEST_CASE("upload reorder: H2a control, a write from a bind renews the tick and the reset waits for it", "[upload-reorder][h2a]") {
    World w = MakeWorld();
    const Params p;
    const Ops o = BuildH2a(w, p, false);
    CHECK(o.expect.empty());
    CHECK(w.Pairs().empty());
    const RunResult r = w.Execute();
    CHECK(w.BytesEqualOracle(r, 0, p.off, p.off + p.size));
    CHECK(w.ExecAt(r, 0, p.off) == p.p2);
}

TEST_CASE("upload reorder: H2a, an intervening submission closes the gap (its end barrier lies between the two)", "[upload-reorder][h2a]") {
    World w = MakeWorld();
    const Params p;
    const Ops o = BuildH2a(w, p, true, 1);
    CHECK(o.expect.empty());
    CHECK(w.Pairs().empty());
}

// ---- H2b

TEST_CASE("upload reorder: H2b sibling, an in-order write marks its bytes, so the upload of the next submission goes in order after it", "[upload-reorder][h2b]") {
    World w = MakeWorld();
    const Params p;
    const Ops o = BuildH2b(w, p); // asserts: W1 permission true and in order, mark alive; no reset; U2 permission false and in order
    CHECK(o.expect.empty());
    CHECK(w.Pairs().empty());
    CHECK(w.q.subs[1].cb[kUpload].size() == 1); // only the end barrier: U2 is not in the upload command buffer
    const RunResult r = w.Execute();
    CHECK(w.BytesEqualOracle(r, 0, p.off, p.off + p.size));
    CHECK(w.ExecAt(r, 0, p.off) == p.p2);
}

TEST_CASE("upload reorder: H2b no pair of transfer writes without a dependency", "[upload-reorder][h2b]") {
    World w = MakeWorld();
    BuildH2b(w, Params{});
    REQUIRE(w.Pairs().empty());
}

TEST_CASE("upload reorder: H2b, one more submission in between keeps the mark and the order", "[upload-reorder][h2b]") {
    World w = MakeWorld();
    Params p;
    p.gap = 2;
    const Ops o = BuildH2b(w, p);
    CHECK(o.expect.empty());
    CHECK(w.Pairs().empty());
}

TEST_CASE("upload reorder: H2c control, the barrier A of another in-order copy between the two closes the gap without the begin barrier", "[upload-reorder][h2c]") {
    World w = MakeWorld();
    BuildH2cInterveningA(w, Params{});
    CHECK(w.Pairs().empty());
}

TEST_CASE("upload reorder: H2b protected, in order to in order on the same bytes in the next submission", "[upload-reorder][h2b]") {
    World w = MakeWorld();
    BuildH2bInOrderToInOrder(w, Params{});
    CHECK(w.Pairs().empty());
    const RunResult r = w.Execute();
    CHECK(w.ExecAt(r, 0, kR) == kP2);
}

TEST_CASE("upload reorder: H2b protected, a reordered upload and the next submission's write", "[upload-reorder][h2b]") {
    World w = MakeWorld();
    BuildH2bUploadToLater(w, Params{});
    CHECK(w.Pairs().empty());
}

// ---- H2c (the case that isolates M2: the mark was reset legitimately, so only the explicit dependency orders W1 before U2)

TEST_CASE("upload reorder: H2c, a completed in-order write, the legitimate reset and a reordered upload in the next submission are ordered by the begin barrier",
          "[upload-reorder][h2c]") {
    World w = MakeWorld();
    const Params p;
    const Ops o = BuildH2c(w, p);
    CHECK(o.expect.empty());
    CHECK(Inversions(w.q) == o.inv);
    CHECK(w.Pairs().empty());
    // U2 is the first copy of the upload command buffer of submission 2 and the begin barrier is right before it
    REQUIRE(w.q.subs[1].cb[kUpload].size() == 3); // begin barrier, U2, end barrier
    CHECK(w.q.subs[1].cb[kUpload][0].kind == Kind::Barrier);
    CHECK(w.q.subs[1].cb[kUpload][1].kind == Kind::Copy);
    CHECK(w.begin_barriers == 1);
    const RunResult r = w.Execute();
    CHECK(w.BytesEqualOracle(r, 0, p.off, p.off + p.size));
    CHECK(w.ExecAt(r, 0, p.off) == p.p2);
}

TEST_CASE("upload reorder: H2c no pair of transfer writes without a dependency", "[upload-reorder][h2c]") {
    World w = MakeWorld();
    BuildH2c(w, Params{});
    REQUIRE(w.Pairs().empty());
}

TEST_CASE("upload reorder: H2c, two submissions later the end barrier of the intervening one closes the gap with or without the begin barrier",
          "[upload-reorder][h2c]") {
    World w = MakeWorld();
    const Params p;
    RequirePrecondUnmarked(w, p);
    w.stream_busy = true;
    REQUIRE(w.InlineMemory(kBase + p.off, p.size, p.p1));
    w.stream_busy = false;
    w.Flush();
    w.Complete(1);
    w.TickFrame();
    REQUIRE(w.buffers[0].resets == 1);
    w.Flush(); // an empty submission in between: its end barrier is in ITS upload buffer, which runs before its (empty) main one
    REQUIRE(w.InlineMemory(kBase + p.off, p.size, p.p2));
    REQUIRE(w.paths.back() == "reordered");
    w.Flush();
    CHECK(w.Pairs().empty());
}

// ---- H3

TEST_CASE("upload reorder: H3 sibling, one InlineMemory call: the synchronization's copies mark R and the payload goes in order", "[upload-reorder][h3]") {
    World w = MakeWorld();
    const Params p;
    const Ops o = BuildH3Single(w, p); // asserts: first permission true and reordered, second false and in order
    CHECK(o.expect.empty());
    CHECK(w.Pairs().empty());
    // the begin barrier, the two copies of the synchronization and the end barrier in the upload buffer; the payload in the main one
    CHECK(w.q.subs[0].cb[kUpload].size() == 4);
    CHECK(w.q.subs[0].cb[kMain].size() == 3);
    const RunResult r = w.Execute();
    CHECK(w.BytesEqualOracle(r, 0, p.off, p.off + p.size));
    CHECK(w.ExecAt(r, 0, p.off) == p.p2);
}

TEST_CASE("upload reorder: H3 no pair of overlapping transfer writes in the upload buffer, one call", "[upload-reorder][h3]") {
    World w = MakeWorld();
    BuildH3Single(w, Params{});
    REQUIRE(w.Pairs().empty());
}

TEST_CASE("upload reorder: H3 sibling, two calls over the same bytes: the second goes in order", "[upload-reorder][h3]") {
    World w = MakeWorld();
    const Params p;
    const Ops o = BuildH3TwoCalls(w, p);
    CHECK(o.expect.empty());
    CHECK(Idents(w.Pairs()) == o.expect);
    CHECK(w.q.subs[0].cb[kUpload].size() == 3); // the begin barrier, the first upload and the end barrier
    const RunResult r = w.Execute();
    CHECK(w.BytesEqualOracle(r, 0, p.off, p.off + p.size));
}

TEST_CASE("upload reorder: H3 no pair of overlapping transfer writes in the upload buffer, two calls", "[upload-reorder][h3]") {
    World w = MakeWorld();
    BuildH3TwoCalls(w, Params{});
    REQUIRE(w.Pairs().empty());
}

TEST_CASE("upload reorder: H3 control, a mark between the two uploads sends the second in order", "[upload-reorder][h3]") {
    World w = MakeWorld();
    BuildH3Control(w, Params{});
    CHECK(w.Pairs().empty());
}

// ---------------------------------------------------------------------------------------------------------------------------------
// The random case, by FAMILIES (docs 10.5.13, decision 4). Each iteration builds one of the directed assemblies with varied ranges,
// payloads, gaps and noise on another buffer; the unordered pairs expected come from the RULE OF THE FAMILY written above (T4.3: the
// mark of every upload write and the begin barrier of the upload command buffer leave NO pair and NO inversion in any family), never
// from the detector. The sets are compared exactly, with cardinality and identities. Bytes: the independent oracle of program order.

u64 EnvU64(const char* name, u64 fallback) {
    const char* v = std::getenv(name);
    return v != nullptr ? static_cast<u64>(std::strtoull(v, nullptr, 10)) : fallback;
}

/// Reads and uploads on a SECOND buffer, on fresh disjoint ranges: they add accesses and no barrier that could close a gap, and no hazard.
/// Returns the number of uploads it really emitted (the filter of InlineMemory needs a GPU-modified byte in the page).
int Noise(World& w, std::mt19937_64& rng, int buf, u64& next) {
    const int kind = static_cast<int>(rng() % 3);
    const u64 len = 0x40 * (1 + rng() % 3);
    if (next + len > 0x1800) {
        return 0;
    }
    int uploads = 0;
    if (kind == 0) {
        w.Use(buf, next, len);
    } else if (kind == 1) {
        const bool done = w.InlineMemory(w.buffers[static_cast<size_t>(buf)].cpu_addr + next, len, static_cast<u8>(0x10 + rng() % 0x60));
        REQUIRE(done); // a noise upload that the filter rejected would be no variation at all
        uploads = 1;
    }
    next += len + 0x40;
    return uploads;
}

TEST_CASE("upload reorder: random by families against the enumerated pairs and the program-order oracle", "[upload-reorder][random]") {
    const u64 seed = EnvU64("UPLOAD_REORDER_SEED", 1);
    const u64 iters = EnvU64("UPLOAD_REORDER_ITERS", 300);
    std::mt19937_64 rng(seed);
    std::array<int, 10> seen{};
    int noise_uploads = 0;
    for (u64 it = 0; it < iters; ++it) {
        INFO("seed " << seed << " iteration " << it);
        World w = MakeWorld();
        Params p;
        p.off = 0x100 + 4 * (rng() % 0x100);          // [0x100, 0x500)
        p.size = 0x80 + 4 * (rng() % 0x40);           // [0x80, 0x180)
        p.p1 = static_cast<u8>(0x11 + rng() % 0x30);
        p.p2 = static_cast<u8>(0x51 + rng() % 0x30);
        p.g = static_cast<u8>(0x91 + rng() % 0x30);
        const int other = w.AddBuffer(kBase + 0x10000, 0x2000, false);
        w.MarkGpuModified(kBase + 0x10000 + 0x1900, 0x100); // page 1 of the noise buffer
        w.MarkGpuModified(kBase + 0x10000 + 0x900, 0x100);  // page 0, where the noise starts
        u64 next = 0x100;
        if (rng() % 2 == 0) {
            noise_uploads += Noise(w, rng, other, next); // before the family: touches buffer 1 only
        }
        const int family = static_cast<int>(rng() % 10);
        ++seen[static_cast<size_t>(family)];
        Ops o;
        switch (family) {
        case 0:
            o = BuildH1Size(w, p);
            break;
        case 1:
            o = BuildH1Occupancy(w, p);
            break;
        case 2:
            o = BuildH1BindControl(w, p);
            break;
        case 3:
            o = BuildH2a(w, p, true, static_cast<int>(rng() % 3));
            break;
        case 4:
            o = BuildH2a(w, p, false, static_cast<int>(rng() % 3));
            break;
        case 5:
            p.gap = 1 + static_cast<int>(rng() % 3);
            o = BuildH2b(w, p);
            break;
        case 6:
            o = BuildH3Single(w, p);
            break;
        case 7:
            o = BuildH3TwoCalls(w, p);
            break;
        case 8:
            o = (rng() % 2 == 0) ? BuildH3Control(w, p) : BuildH2bUploadToLater(w, p);
            break;
        default: // 9: H2c, the family that needs the begin barrier (the expectation is empty by rule: the barrier orders W1 before U2)
            o = BuildH2c(w, p);
            break;
        }
        // The identities come from the ops the builder issued (numbered from the start of the program, noise included), with the rule of
        // the family; the detector's output is only compared against them.
        const auto pairs = w.Pairs();
        INFO("family " << family);
        CHECK(Inversions(w.q) == o.inv);
        CHECK(Idents(pairs).size() == o.expect.size());
        CHECK(Idents(pairs) == std::vector<Ident>(o.expect.begin(), o.expect.end()));
        const RunResult r = w.Execute();
        // every draw read what the program order says it read (the snapshot taken by Use), by identity
        for (const Sub& sub : w.q.subs) {
            for (const auto& cbuf : sub.cb) {
                for (const Cmd& c : cbuf) {
                    if (c.kind == Kind::Use) {
                        CHECK(r.reads.at(c.op) == c.payload);
                    }
                }
            }
        }
        // T4.3: every family ends with the bytes of the program order (the H1 inversion no longer happens)
        CHECK(w.BytesEqualOracle(r, 0, p.off, p.off + p.size));
        if (rng() % 2 == 0) {
            // noise leaves the buffer it touched equal to program order, whatever the family
            CHECK(w.BytesEqualOracle(r, other, 0, 0x1800));
        }
    }
    for (int f = 0; f < 10; ++f) {
        CHECK(seen[static_cast<size_t>(f)] > 0);
    }
    if (iters >= 100) {
        CHECK(noise_uploads > 0); // the noise really emitted uploads
    }
}

// ---------------------------------------------------------------------------------------------------------------------------------
// E1-B (docs/gpu-contract-inventory.md, 7.9.11): the whole words in the middle of a tracked range live in a summary, one bit per
// word, instead of being filled. REAL: UsageTracker. The reference is the FROZEN tracker that fills every word (usage_tracker_flat.h).

using Flat = VideoCommon::Tests::UsageTrackerFlat;
constexpr u64 kWordBytes = 4096; // one 64-bit word of the tracker

TEST_CASE("upload reorder: usage tracker, a word that is only in the summary is used until the reset", "[upload-reorder][usage-summary]") {
    VideoCommon::UsageTracker tracker{16 * kWordBytes};
    tracker.Track(0, 3 * kWordBytes); // words 0 and 2 are the edges; word 1 is whole
    CHECK(tracker.IsUsed(kWordBytes, 1));
    CHECK(tracker.IsUsed(kWordBytes + 64 * 5, 64));
    CHECK(tracker.IsUsed(2 * kWordBytes - 1, 1));
    CHECK_FALSE(tracker.IsUsed(3 * kWordBytes, 1));
    tracker.Reset();
    CHECK_FALSE(tracker.IsUsed(kWordBytes, 1));
    CHECK_FALSE(tracker.IsUsed(0, 3 * kWordBytes));
}

TEST_CASE("upload reorder: usage tracker, a query of several words that starts on a word only in the summary", "[upload-reorder][usage-summary]") {
    VideoCommon::UsageTracker tracker{16 * kWordBytes};
    tracker.Track(0, 5 * kWordBytes); // words 1, 2 and 3 are whole
    CHECK(tracker.IsUsed(kWordBytes + 100, kWordBytes));  // words 1 and 2: no edge of the Track in the query
    CHECK(tracker.IsUsed(kWordBytes, 3 * kWordBytes - 1)); // words 1 to 3, with one in the middle
    CHECK(tracker.IsUsed(3 * kWordBytes + 64, 4 * kWordBytes)); // starts whole, ends past the Track
    CHECK_FALSE(tracker.IsUsed(5 * kWordBytes, 2 * kWordBytes));
    tracker.Reset();
    CHECK_FALSE(tracker.IsUsed(kWordBytes + 100, kWordBytes));
    CHECK_FALSE(tracker.IsUsed(kWordBytes, 3 * kWordBytes - 1));
}

TEST_CASE("upload reorder: usage tracker, more than 64 whole words cross from one word of the summary to the next",
          "[upload-reorder][usage-summary]") {
    VideoCommon::UsageTracker tracker{200 * kWordBytes};
    Flat flat{200 * kWordBytes};
    const auto same = [&](u64 offset, u64 size) {
        INFO("offset " << offset << " size " << size);
        CHECK(tracker.IsUsed(offset, size) == flat.IsUsed(offset, size));
        return tracker.IsUsed(offset, size);
    };
    const auto track = [&](u64 offset, u64 size) {
        tracker.Track(offset, size);
        flat.Track(offset, size);
    };
    track(100, 70 * kWordBytes); // edges on the words 0 and 70; 1 to 69 are whole
    for (const u64 word : {u64{1}, u64{62}, u64{63}, u64{64}, u64{65}, u64{69}}) {
        CHECK(same(word * kWordBytes, 1));
        CHECK(same(word * kWordBytes + 4032, 64));
    }
    CHECK(same(63 * kWordBytes + 8, 2 * kWordBytes)); // words 63 to 65
    CHECK_FALSE(same(70 * kWordBytes + 128, 64));      // the last word, past the last block
    CHECK_FALSE(same(71 * kWordBytes, kWordBytes));
    CHECK_FALSE(same(0, 64));                           // the first word, before the first block
    tracker.Reset();
    flat.Reset();
    for (const u64 word : {u64{1}, u64{63}, u64{64}, u64{65}, u64{69}}) {
        CHECK_FALSE(same(word * kWordBytes, 1));
    }
    // The whole words are exactly 1 to 64: the last bit of the first word of the summary and the first of the second.
    track(64, 65 * kWordBytes);
    CHECK(same(63 * kWordBytes, 1));
    CHECK(same(64 * kWordBytes, 1));
    CHECK(same(64 * kWordBytes + 4032, 64));
    CHECK(same(65 * kWordBytes, 64));
    CHECK_FALSE(same(65 * kWordBytes + 128, 64));
    CHECK_FALSE(same(66 * kWordBytes, 1));
    // The whole words start at 128, the first bit of the third word of the summary; 127 is the edge.
    track(127 * kWordBytes + 2048, 10 * kWordBytes);
    CHECK_FALSE(same(127 * kWordBytes, 2048));
    CHECK(same(128 * kWordBytes, 1));
    CHECK_FALSE(same(126 * kWordBytes, kWordBytes));
}

TEST_CASE("upload reorder: usage tracker, the summary answers what the tracker that fills every word answers (random)",
          "[upload-reorder][usage-summary]") {
    // Not multiples of 4 KiB on purpose; 0 has a single word, the largest ones several words of the summary.
    static constexpr std::array<u64, 9> extents{0, 1, 4095, 4097, 100'003, 262'144 + 17, (1u << 20) + 123, (3u << 20) + 777, (5u << 20) + 4031};
    u64 answers_true = 0;
    u64 answers_false = 0;
    for (const u32 seed : {1u, 2u, 3u, 5u, 8u, 13u}) {
        std::mt19937_64 rng{seed};
        for (const u64 extent : extents) {
            VideoCommon::UsageTracker tracker{extent};
            Flat flat{extent};
            const auto pick = [&rng](u64 bound) { return bound == 0 ? u64{0} : rng() % bound; };
            const auto range = [&]() -> std::pair<u64, u64> {
                switch (pick(10)) {
                case 0: // small
                case 1:
                    return {pick(extent + 1), 1 + pick(300)};
                case 2: // large
                    return {pick(extent + 1), 1 + pick(extent + 1)};
                case 3: // aligned to 4 KiB
                    return {pick(extent / kWordBytes + 2) * kWordBytes, (1 + pick(extent / kWordBytes + 2)) * kWordBytes};
                case 4: { // a suffix up to the end of the extent
                    const u64 offset = pick(extent + 1);
                    return {offset, extent - offset};
                }
                case 5: // crosses the end of the extent
                    return {extent - pick(extent + 1), 1 + pick(3 * kWordBytes)};
                case 6: // past the extent
                    return {extent + pick(3 * kWordBytes), 1 + pick(2 * kWordBytes)};
                case 7: // a few words
                    return {pick(extent + 1), 1 + pick(6 * kWordBytes)};
                case 8: // tens of words: whole words of the summary, when the extent has them
                    return {pick(extent + 1), 1 + pick(140 * kWordBytes)};
                default: // empty, or as large as a size can be
                    return {pick(extent + 1), pick(2) == 0 ? u64{0} : ~u64{0}};
                }
            };
            for (int step = 0; step < 6000; ++step) {
                const auto [offset, size] = range();
                const u64 op = pick(100);
                if (op < 12) {
                    tracker.Track(offset, size);
                    flat.Track(offset, size);
                } else if (op < 16) {
                    tracker.Reset();
                    flat.Reset();
                } else {
                    const bool used = tracker.IsUsed(offset, size);
                    if (used != flat.IsUsed(offset, size)) {
                        INFO("seed " << seed << " extent " << extent << " step " << step << " offset " << offset << " size " << size);
                        REQUIRE(used == flat.IsUsed(offset, size));
                    }
                    ++(used ? answers_true : answers_false);
                }
            }
        }
    }
    // Both answers happen, in quantity: a tracker that says always the same would not pass by accident.
    CHECK(answers_true > 20'000);
    CHECK(answers_false > 20'000);
}

} // namespace
