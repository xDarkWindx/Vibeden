<!-- Relato de um subagente de leitura (2026-11-14), guardado como chegou. Pedido e uso: docs/speed-round.md V2. Grau: o que ele marca V foi lido por ele no diff ou no código; o planejador conferiu só o que speed-round.md diz ter conferido. Os caminhos em /tmp são da sessão e não existem mais; os patches estão em docs/reference/fritchii-v5.8.4-4f5c531/patches-since-2026-10-01.txt.xz. -->

# Speed-fix survey: reference fork's small performance fixes against our tree

Read-only. Nothing was written in any repository. Grades: V = verified in diff or code, M = from commit message only, NV = not verified.

Source labels:
- "ref tip" = `tree.tar.xz` (v5.8.4, `4f5c531`) at `/tmp/claude-0/-home-user/0bdbe5e0-344c-54ad-8cfc-fd4e0fda732e/scratchpad/speedsurvey/tree/`.
- "Lichii" = `/home/user/xlichx`, HEAD `87d84d5`.
- "ours" = `/home/user/Vibeden-refactor`.
- Default-on states at the ref tip come from the kept-defaults block of `nx2_debug_control.h` (`LoadExperiments`, lines 367-436).
- Default-ON at the ref tip: EXP8=15, 9=3, 10=1, 14=1, 18=4, 21=1, 29=6, 34=1, 35=2, 39=3, 42=1, 43=3, 49=1, 56=1, 58=1, 61=1.
- Everything else, including EXP3, 30, 53, 57, 60, 62, 63, 48, is OFF at the tip.
- Patches are in `/tmp/claude-0/-home-user/0bdbe5e0-344c-54ad-8cfc-fd4e0fda732e/scratchpad/speedsurvey/` as `<sha10>.patch`.

## 1. Ranking table

"Port size" is my estimate of lines to write in our tree, not the reference diff size. Best value first, judged on cited gain times cheapness. Candidates with no cited gain, or that we already have, sit lower.

| # | Candidate | Gain cited (scene, card) | Our verdict | Port size | Risk class |
|---|---|---|---|---|---|
| 1 | c338269b / 0d9dc6e3: no empty submit in FlushCommands | submits 4,600 to 145 per s; 43.0 to 45.6 fps, Castle Town (card not named) | Do not have. Our double-submit path is confirmed in code | ~20 lines | small-local |
| 15a | dbd9572a: image delete without stamping every channel entry, lazy table invalidate | 362 us to 3.7 us per deleted image, Mario Kart World title screen | Do not have; Lichii has it | ~25 lines | small-local |
| 15b | 3871de9d: reverse index `image_view_descriptors`, no scan on delete | 50-130 us per deleted image | Do not have; Lichii has it | ~50 lines | small-local |
| 15c | 75385e99 + 446c34aa: free deleted image when the GPU passes it; bytes left out of the usage figure | VRAM 6.75 to 6.34 GB; frames over 100 ms 22 to 15, Mario Kart World, 8 GB card | Do not have; Lichii and ref tip have it | ~70 lines | small-local (medium for the Vulkan runtime tick hooks) |
| 9 | 7d75f913 EXP8 bit 1: keep idle upload staging buffers | Hyrule Field 1% low 30.3 to 35.1 (all EXP8 bits together) | Bit 2 (alias copy) we have as P-2a; bit 1 we do not have; bit 8 not applicable | ~20 lines (bit 1) | small-local |
| 6a | f93124a6 EXP56: no upload for a cleared depth target larger than the colour targets | 41.3 to 43.8 fps, clear zone 54.7 to 36.3 ms/s, Castle Town | Partly: we count it (`render_targets_depth_larger_than_area`), we do not act | ~15 lines | small-local |
| 2 | 3965ffbd / 5944a098 / ed74cb00: reports and fences without allocation | 45 to 50 fps in Castle Town, from the ledger and attributed to Lichii #1161 plus c338269b; the three commit messages quote no number (M) | Do not have; allocations confirmed. Lichii has its own forms | ~120 lines for all three | small-local to medium |
| 3 | 0d8c7444 EXP3: skip the fence-release drain when the back is quiet | ~2,350 drains/s, ~280 ms/s of the front, Ocarina. No fps. OFF at tip | Do not have the drain it skips. Our site is `ReleaseFences(true)` in the native acquire | ~120 lines | contract-between-threads |
| 5 | bc83af56 EXP29: TickWork atomic check | no number | Do not have | ~12 lines | small-local |
| 13 | e976a8b6 EXP30, 1c8474ee EXP53, 274ce2d1 revert, EXP10 final | EXP10 on: front waits 364/372 to 326/349 ms/s. EXP30 and EXP53: no fps | Do not have any; we drain on every macro memory read | 80 to 900 lines | contract-between-threads |
| 14 | a34e72fe / e423d1bd / c737012e / e0c4c8e9: guest reads/writes without cache mutexes | guest-core lock spin 11.6% to 7.6%; 43.0 to 45.3 fps, Castle Town | Do not have; also lack the page bitmap it depends on | ~250 lines | contract-between-threads |
| 7 | 8921f9ba EXP58 / 39b54e91 | VRAM 7.8-10.5 to 5.2-5.7 GB; 42.2 to 46.9 fps median, Castle Town | Do not have; needs the cold-sweep machinery we lack | 400+ lines | medium to contract |
| 15d | Texture-collector ceilings: 669751e2 / 78f38e07 (raise on big cards) and c43b2932 / 5b970411 (lower, commit-based) | Kokiri RX 6700 XT 1% low 21.8 to 30.8; Mario Kart World RTX 5080 53.0 to 58.7 fps; 5b970411: VRAM 10 to ~6 GB | Do not have any | ~60 lines for the two raises | small-local |
| 11 | 5e8db75a: high-resolution timer on the timing thread (Windows) | player report ~30-40 to 50 fps (M) | Do not have | ~70 lines | small-local |
| 12 | f00e2692 EXP49: async read-back | Stalchild fight 51.9 to 56.9 fps, flipped live | Do not have | ~800 lines | contract-between-threads |
| 4 | 9b8b6fdd EXP14 | front macro 250 to 236 ms/s | Have (our own, equal) | 0 | none |
| 8 | 9479d8fa / e3d8e9c6 | Bananza 114-139k waits/s | Not applicable: we never had a per-entry drain | 0 | none |
| 10 | e1c7514d / 28a71116 | OoT slept 36-151 ms at boot and area loads | Not applicable: no pacing exists in ours | 0 | none |

## 2. Per-candidate details

### 1. c338269b (default in 0d9dc6e3): FlushCommands skips an empty submit

**(a) Mechanism (V).**
- Files: `vk_scheduler.h`, `vk_scheduler.cpp`, `vk_rasterizer.cpp`.
- `Scheduler::Record` bumps `record_serial`.
- `Flush` and `Finish` set `submitted_serial = record_serial` after `AllocateNewContext`.
- `RasterizerVulkan::FlushCommands` returns when `!scheduler.RecordedSinceSubmit()`.
- The sequence it removes: `InnerFence::Queue` flushes, then `SignalFence`'s `FlushCommands` flushed an empty command buffer again.

```cpp
if (VideoCore::Nx2Debug::Experiment(61) != 0 && !scheduler.RecordedSinceSubmit()) { return; }
...
[[nodiscard]] bool RecordedSinceSubmit() const noexcept { return record_serial != submitted_serial; }
```

**(b) Tip.**
- EXP61=1 default (`0d9dc6e3`). No later revert (V, grep of all patches).
- A later commit, `25892ea1`, adds `uploads_pending ||` to `RecordedSinceSubmit`, because batched uploads count as recorded work. This matters only if we port the upload batch.
- Lichii has it without a switch (`vk_rasterizer.cpp:3175`) plus `Scheduler::CountSkippedFlush()`. Its `FlushCommands` guard is `draw_counter == 0 && !pending_native_work`.

**(c) Gain.** "empty submits at vk_rasterizer.cpp FlushCommands 4,600 -> 145 a second, 43.0 -> 45.6 fps (3 of 4 pairs, the 4th a tie), GPU thread split drain 432 -> 396 ms/s." Scene: Castle Town, Ocarina. The card is not named in the message.

**(d) Ours: do not have (V).**
- Searched `RecordedSinceSubmit`, `record_serial`, `submitted_serial`, `SkippedFlush`; no hits.
- Our `RasterizerVulkan::FlushCommands` (`vk_rasterizer.cpp:1553`) returns only on `draw_counter == 0`, then calls `scheduler.Flush()`.
- Our `InnerFence::Queue` (`vk_fence_manager.cpp:20`) calls `scheduler.Flush()` unconditionally.
- `FenceManager::SignalFence` (`fence_manager.h:125-157`) runs `QueueFence`, then `rasterizer.FlushCommands()`.
- `draw_counter` is not reset by `Queue`'s flush, so a fence with pending draws gives two submits. This matches the 4,840 submits/s noted in the ledger. Our `Scheduler::Flush` (`vk_scheduler.cpp:64`) has no emptiness check.

**(e) Port.**
- Touch: `vk_scheduler.h` (two counters, `RecordedSinceSubmit`, `++record_serial` in `Record`/`RecordWithUploadBuffer`), `vk_scheduler.cpp` (`Flush` and `Finish`), `vk_rasterizer.cpp` `FlushCommands`. About 20 lines.
- Per-fence path, not per-draw, but `Record` gets a per-command increment.
- Threads: `Record` runs on the recording thread and `FlushCommands` on the back. Both are the same thread under the split (the back). No contract change.
- Check that `record_serial` is incremented on every path that records, including our deferred-clear and render-pass commands.
- Dependencies: none.

**(f) Counters.**
- Reference: `Scheduler::CountSkippedFlush` and the profile line, in Lichii (`vk_scheduler.cpp:44, 78, 188`). The Fritchii message gets the 4,600 from a "submits by site" profile.
- Ours: `BackStats::shared.submits`, printed as "N submits/s" in the "Vulkan worker:" line (`back_thread_stats.cpp:596-611`). It counts all submits, including the empty ones. A skipped-flush counter would need adding.

### 2. 3965ffbd, 5944a098, ed74cb00: reports and fences without allocation

**(a) Mechanism (V).**
- `3965ffbd` (`query_cache.h`): the per-report lambda was ~104 bytes plus a `shared_ptr<Nx2AsyncReport>` (two allocations per report). It becomes a 40-byte `ReportOperation` functor with a static_assert on size, a nothrow move, and host pointers looked up when it runs.
- `5944a098` (`query_stream.h`): `old_queries` goes from a `deque<size_t>` to a vector FIFO with a head index.
- `ed74cb00` (`fence_manager.h`): the operation lists go from `deque<function>` to `vector<function>`. A spare pool of 32 lists keeps capacity (`TakeUncommittedOperations`, `KeepSpareOperations`).
- The first one is Nx2-specific. `ReportOperation` carries the EXP30 "owed" bit, which we do not have.

```cpp
OperationList TakeUncommittedOperations() { OperationList taken = std::move(uncommitted_operations);
  if (!spare_operations.empty()) { uncommitted_operations = std::move(spare_operations.back()); spare_operations.pop_back(); }
  else { uncommitted_operations = OperationList{}; uncommitted_operations.reserve(64); } return taken; }
```

**(b) Tip.** No switch, always on. No later revert (V). Lichii (xlichx) has its own forms:
- `ReportOp` struct, a ~40-byte POD, in `query_cache.h:297-320`.
- `OperationList` and `spare_operations` in `fence_manager.h`.
- A batched `reusable` free list in `query_stream.h:141-165` (one lock per batch).

**(c) Gain.** The three commit messages quote no number (M). The ledger's "45 to 50 in Castle Town" is not in these messages; it appears to come from combining them with c338269b. Treat the gain as unmeasured.

**(d) Ours: do not have (V).**
- `query_cache.h:280`: `std::function<void()> operation([this, is_synced, streamer, query_base, query_location, pointer, pointer_timestamp, early_page, early_offset] ...)`. That is about 64-72 bytes of captures, so it allocates on MSVC.
- No `shared_ptr` in the report path.
- `query_stream.h:152-153`: `deque<QueryType> slot_queries` and `deque<size_t> old_queries`.
- `fence_manager.h:350-351`: `deque<function>` and `deque<deque<function>>`.
- The `FinishReport` publication contract (`VideoCommon::QueryPublication`) differs from theirs, so the functor is our own design.

**(e) Port.**
- `fence_manager.h`: sites `:283` (`current_operations`), `:350-351`, and `SignalFence` `:125-157`. About 50 lines.
- `query_stream.h` `BuildQuery` / `ReleaseQuery`. About 20 lines.
- `query_cache.h` `CounterReport`: move `pointer` and `pointer_timestamp` into the body and pack the rest into a struct under 48 bytes with a `static_assert`. About 50 lines, and it must preserve the `FinishReport` / `pending_unregister` semantics.
- Per-report path (one report per draw in Ocarina). Threads: the operation lists are touched under `uncommitted_guard` by the back and the fence thread, already guarded in ours.
- Dependencies: none.

**(f) Counters.** None in the reference. For ours, `BackStats::shared.fences_signaled` (`back_thread_stats.cpp:171`) gives the volume. No allocation counter exists.

### 3. 0d8c7444 (EXP3): the puller skips the FenceRelease drain when the back found nothing to release

**(a) Mechanism (V).**
- Files: `puller.cpp`, `fence_manager.h`, `gpu_split.{h,cpp}`, `rasterizer_interface.h`, `vk_rasterizer.{h,cpp}`.
- `FenceManager::FencesQuiet(strict, epoch)` checks:
  - no `fences_in_flight`;
  - no uncommitted fence operations;
  - no async flush work in the texture cache;
  - no uncommitted flushes in the buffer cache;
  - no uncommitted query flushes;
  - no pending query fence work.
- `work_epoch` is bumped by every fence and fence operation added.
- The back publishes the quiet position through `GpuSplit::CheckFencesQuiet` after it idles.
- The front, in `ReleaseFences`, skips `split.Run(... ReleaseFences ...)` when the quiet position equals its own position and the epoch is unchanged. It still queues `InvalidateGPUCache` on the back.

```cpp
const auto state = split.FencesQuietNow(epoch);
const bool skip = state == FenceQuiet::Quiet && dma_pusher.rasterizer->FenceWorkEpoch() == epoch;
if (skip) { OnBack([r = dma_pusher.rasterizer]{ r->InvalidateGPUCache(); }); return; }
```

**(b) Tip.** Behind `EDEN_NX2_EXP3` (1, or 2 for pending fences), and it is not in the kept-defaults block, so OFF. No fix or revert after it (V). Lichii does not have it (`FencesQuiet` absent).

**(c) Gain.** "Ocarina of Time: ~2,350 a second, ~280 ms/s of the front" (the drains). No fps is cited.

**(d) Ours: do not have the drain it skips; partly analogous (V).**
- Our `ProcessFenceActionMethod` Acquire is already `OnBack([...]{ ReleaseFences(); })` (`puller.cpp:139`), an asynchronous enqueue.
- Our blocking cost is elsewhere:
  - `puller.cpp:262`: `ReleaseFences(true)` on the front after an unmet native acquire, following the `DrainSemaphoreAcquire` drain. This is ledger C-1, 5.6 ms per frame, 185-197 per s.
  - `ProcessSemaphoreAcquire` (`:336`): `DrainBack(DrainAcquire)` followed by `ReleaseFences()` in a loop.
- `FenceManager::WaitPendingFences(true)` (`fence_manager.h:171`) makes a fence and blocks.
- We already have the quiet predicates as D5 statistics: `FenceManager::DiagnosticFenceWork()` (`fence_manager.h:203`) returns `fences_in_flight`, `uncommitted_operations`, `committed_flushes`, `uncommitted_flushes`, `coalesced_pending`.
- Searched `FencesQuiet`, `FenceWorkEpoch`, `work_epoch`; no hits.
- Our ledger says the wait is never useful for the semaphore ("ready after releasing fences 0/s").

**(e) Port.** An adaptation, not a copy. The skip would apply at `puller.cpp:262` (and `:336`). It needs:
- `work_epoch` and `fences_in_flight` atomics in `fence_manager.h`;
- a quiet check run on the back and published in the ring (`gpu_split.cpp` `BackLoop`);
- the skip decision on the front.

Also needed: `FenceWorkEpoch` / `FencesQuiet` virtuals on `rasterizer_interface.h` and `vk_rasterizer`. Our existing `DiagnosticFenceWork` is not thread-safe for this ("owner thread only"), so the atomic version is new code. About 120 lines.

This is a contract between the front and the back (the quiet publication ordering) and touches the ring. Our notes say the wait also delivers pending downloads (75 MiB/s) to guest memory, so the skip's safety condition ("no download pending") must be exact.

**(f) Counters.**
- Reference: log line "Fence release skip (EXP3=n): X drains skipped/s, Y taken/s: back behind, fence work pending, fence work added since, unchecked" every 5 s.
- Ours: `acquire_ready_after_fences`, `acquire_suspended`, and `acquire_fence_ticks` (`ScopedSharedTime`). Printed in the "ready after releasing fences N/s, suspended N/s; releasing fences N us/s" line (`back_thread_stats.cpp:642`). The D5 `FenceWaitStats::Classify` splits the waits by what they delivered.

### 4. 9b8b6fdd (EXP14): unchanged state register dropped early on the front

**(a) Mechanism (V).** In `Maxwell3D::FrontWrite`, right after the shadow-RAM step and before the profile, verify, instance-loop and range checks, return if `!execution_mask[method] && fs.regs[method] == value && shadow_kept && fs.skip_same && fs.same_experiment == 0`.

**(b) Tip.** EXP14=1 default. Only touched again by `c51c24f998` (EXP22, state blocks).

**(c) Gain.** "Castle Town, profiler toggle with Link standing: front macro 250 -> 236 ms/s, push 77 -> 70 ms/s; the back is the slower stage there, so the saving shows as front waiting, not fps yet."

**(d) Ours: have (V).** `maxwell_3d.cpp:846-851`:
```cpp
if (!execution_mask[method]) {
    if (fs.regs[method] == value && shadow_kept && !fs.instance_pending) { return; }
```
It sits right after the shadow-RAM step, with CQ5's class lookup before it. We have no profile, verify or range checks that would come after it. We also guard on `!fs.instance_pending`, a condition they lack. I did not find a counter for the number of dropped same-value writes in ours (NV).

**(e)** Nothing to port.

**(f)** The reference counts `SameValueWrites` in its profile. Ours: unknown (NV).

### 5. bc83af56: GetDeviceMemoryUsage reused for 50 ms; TickWork atomic

**(a) Mechanism (V).** EXP29 bits:
- Bit 1: `Device::GetDeviceMemoryUsage` reuses an answer younger than 50 ms.
- Bit 2: `GPU::TickWork` returns when `has_sync_requests` is false, before taking `sync_request_mutex`.
- Bit 4: `KeplerCompute` does not push `UploadInfo` in native mode.

```cpp
if ((Experiment(29) & 2) != 0 && !has_sync_requests.load(std::memory_order_acquire)) return;
```

`has_sync_requests` is set in `RequestSyncOperation` and cleared under the lock once the queue is empty.

**(b) Tip.** EXP29=6, so bits 2 and 4 are ON and bit 1 is OFF (it changes what the collector's GC sees). No fix or revert (V). Lichii's `TickWork` has no atomic check (`gpu.cpp:217`).

**(c) Gain.** None cited ("sized first with a 'memory query' profile zone").

**(d) Ours.**
- Bit 2: do not have (V). `gpu.cpp:298-311` always takes `sync_request_mutex`. `TickWork` is called per draw/clear/dispatch (`vk_rasterizer.cpp:541, 793`, `gpu_thread.cpp:82, 109`).
- Bit 1: do not have. `device.GetDeviceMemoryUsage()` (`vulkan_device.cpp:1671`) calls the driver every time, from `texture_cache.h:219` and `buffer_cache.h:132`, once per frame each. Cheap in ours.
- Bit 4: NV. Our `kepler_compute.cpp:226` runs `ProcessNativeMethod` first and `:236-240` pushes `uploads`. Whether `exec_upload` reaches `:240` in native mode is not verified (the native handler returns false for `exec_upload` in the default branch, `:72`).

**(e) Port.**
- Bit 2: `gpu.cpp` Impl, about 12 lines. Keep `composite_owner.RecordOwner()` (`:300`) before the early return, or the owner check stops seeing the calls.
- Per-draw path. Threads: the request queuers (any thread) and the back's `TickWork`.
- An exact interleaving the mutex already allowed, as the reference argues (M).

**(f)** The reference adds a "memory query" profile zone. Ours: none for either.

### 6. f93124a6 (default in 6129793a): EXP56 and EXP57

**(a) Mechanism (V).** Both in the texture cache.
- **EXP56:** in `JoinImages`'s `overwritten_by_clear` lambda, the colour-target size test is bypassed when the new image is the clear's own depth target (`depth_follows_full_clear = regs.zeta_enable && regs.zeta.Address() == gpu_addr`). That skips the guest upload of a 1920x1024 depth buffer under 1280x720 colour, 7.5 MiB per frame.
- **EXP57:** in `RunGarbageCollector`, at most one download with a full GPU wait per frame unless an allocation failed (`gc_waited_frame == frame_tick` leads to `++gc_downloads_deferred; return false`).

```cpp
const bool depth_follows_full_clear = Experiment(56) != 0 && regs.zeta_enable && regs.zeta.Address() == gpu_addr;
...  if (!depth_follows_full_clear && rt.Address() != 0 && ... (rt.width < width || rt.height < height)) return false;
```

**(b) Tip.** EXP56=1 ON. EXP57 is not in the defaults, so OFF. No later change (V).

**(c) Gain.** "Castle Town live toggle: 41.3 -> 43.8 fps, clear zone 54.7 -> 36.3 ms/s; screenshots off/on identical" (EXP56).

**(d) Ours: partly have.**
- EXP56 (V): our 7.10 clear cover (`texture_cache/clear_cover.h`, `texture_cache.h:3590-3622`) returns `ClearCover::Verdict::Area` when the depth target is larger than the area every bound target has. We only count it, in `render_targets_depth_larger_than_area`, with the comment "Statistics (7.10.19, step 3b)... nothing is deleted". Our own docs (`gpu-contract-inventory.md` 7.10.28 row 2b) record it as "não temos: passo 3b de 7.10.19. No log 180404, andando, 14/s caem no motivo 'área'".
- EXP57: do not have. `RunGarbageCollector` (`texture_cache.h:170-183`) calls `runtime.Finish()` per downloaded image. We have the statistics `collector_gpu_waits` and `collector_gpu_wait_ticks`, with a comment that they decide "whether one wait per frame is worth it".

**(e) Port.**
- EXP56: change `ClearCover::Evaluate` or its caller so the depth target is evaluated against its own area when `target->is_depth_stencil` (it already evaluates that case for the counter at `texture_cache.h:3617`). About 15 lines plus a test.
- EXP57: about 10 lines in `RunGarbageCollector`.
- Per new-image path and per collector pass. Threads: the back only. Contract: 7.10 clear cover (the design note says the clear covers all texels). Check that dropping a stale depth upload does not lose stencil or other contents.

**(f)**
- Reference: `gc_downloads_deferred` in the 600-frame "Texture cache last 600 frames: ... N downloads deferred" line; EXP7's new-image line says which clear test refused.
- Ours: `render_targets_depth_larger_than_area`, `collector_gpu_waits`, `collector_downloads` (`back_thread_stats.cpp:295, 336-337`).

### 7. 8921f9ba (default in f549632a), 39b54e91: EXP58

**(a) Mechanism (V).** In `SweepColdImages`, a GPU-written image whose shape is "guarded" (sampled or loaded) is normally kept for good. With EXP58 it dies, without a download, once untouched for 60 frames and `ColdSuperseded()` finds a registered overlapping image of another `RelocationShapeKey` with a newer LRU tick. `39b54e91` (EXP58=2) also covers images the CPU read once; it is not the default.

```cpp
ForEachImageInRegion(image.cpu_addr, image.guest_size_bytes, [&](ImageId other_id, Image& other){
  if (other_id == image_id || False(other.flags & Registered) || RelocationShapeKey(other.info) == shape
      || lru_cache.Tick(other.lru_index) <= touched) return false; superseded = true; return true; });
```

**(b) Tip.** EXP58=1 ON, EXP58=2 OFF. No reverts (V).

**(c) Gain.** "Castle Town 150 s A/B: device memory 7.8-10.5 -> 5.2-5.7 GB, collector evictions 83-1915 a window -> 0, worst frames 140-180 -> 30-48 ms, moving median 42.2 -> 46.9 fps." The skeleton fight went from 10.9 to 5.1-5.5 GB. The message also says "two owner playtests without visual faults". EXP58=2: "150-170k 'kept as read later' a window, ~6,000 images, 11.1 GB".

**(d) Ours: do not have (V).** Searched `SweepColdImages`, `RelocationShape`, `cold_watch`, `ColdSuperseded`, `relocation_guard`; no hits. Our nearest mechanism is `DiscardContainedImages` (policy `contained_images`), which covers the contained case only. Our docs call the not-contained case "o item 15".

**(e) Port.** Large. The sweep rests on infrastructure we lack:
- the cold-watch list (`TcColdFrames`, `cold_watch`);
- `RelocationShapeKey` and its guard bits (`GuardSampled/Loaded/CpuRead`);
- the render-frame clock (`ddc5e258`, `8ccfd055`, `watched_at`, `MaxWatchFrames`).

`8ccfd055` makes the cold sweep and the render clock default; it quotes "device memory 8.8 -> ~6.4 GB at 2 min". Porting EXP58 therefore means porting the sweep, 400+ lines (estimate). It is a per-600-frame and per-frame pass on the back, with no cross-thread contract. The risk is a wrongly deleted live target. It collides with our `contained_images` discard and the discard-watch alarm.

**(f)** Reference: the "Cold sweep ... deleted (N of them guarded but superseded, EXP58), kept as GPU-written and guarded, kept as read later" line. Ours: nothing equivalent. `render_targets_created_in_clear` and the "deleted by" breakdown (`back_thread_stats.cpp:282`) show collector deletions.

### 8. 9479d8fa, e3d8e9c6: the front stops draining at every command list entry

**(a) Mechanism (V).**
- `9479d8fa` (`dma_pusher.cpp`): the per-entry `GpuSplit::Drain()` on Switch 2 is now only under `EDEN_NX2_FETCH_DRAIN`. `FlushGpuWrittenCommands` drains once itself.
- `e3d8e9c6` (a 1,245-line patch): a "draw-written pages" scheme (`NoteSync`, `WaitForSync`) for command lists on GPU-written pages. It also moves fence releases, macro DMA flushes and maps to the back via `GpuSplit::Run`, and adds drain-site profile zones.

**(b) Tip.** `FETCH_DRAIN` is off by default. Lichii also has `FETCH_DRAIN` (`dma_pusher.cpp`, `gpu_split.h`).

**(c) Gain.** "Bananza made 114,000-139,000 such waits a second: the front spent 610-680 ms a second waiting and the back 230-285 ms, so the two halves ran in turns." No fps cited.

**(d) Ours: not applicable (V).**
- `dma_pusher.cpp` has no `g_nx2_ampere`, no `IsGpuWrittenCommands`, no `FlushGpuWrittenCommands`, no per-entry drain.
- The only drain in the command-list path is `DrainSignalSync` for entries with the sync bit (`dma_pusher.cpp:288`), before `SignalFence`.
- Searched `gpu_written`, `draw_written`, `WaitForSync`, `NoteSync`, `CMDPAGE`; no hits.
- `e3d8e9c6`'s command-page logic belongs to the GPU-produced command lists plan; I did not check how ours handles GPU-written lists (NV).

**(e)** Nothing to port for `9479d8fa`. `e3d8e9c6` is not portable without the draw-written-page scheme.

**(f)** Ours: the drain sites in `back_thread_stats.h:495-504` (DrainSignalSync and the others) show the volume.

### 9. 7d75f913 (EXP8)

**(a) Mechanism (V).**
- **Bit 1:** `StagingBufferPool::ReleaseLevel` keeps two idle upload buffers per level up to 32 MiB instead of freeing them every 64-frame sweep.
- **Bit 2:** no guest upload for a new single-level 2D image that a GPU copy overwrites whole (`overwritten_by_copies`).
- **Bit 4:** large 2D levels untiled on the transcode workers in bands (`unswizzle_worker`).
- **Bit 8:** no `HintCold` on the guest memory of uploaded textures.

```cpp
std::erase_if(entries, [this,&idle](const StagingBuffer& e){ return scheduler.IsFree(e.tick) && ++idle > KeepPerLevel; });
```

**(b) Tip.** EXP8=15 ON, all bits. The message says "Hyrule Field, fresh launches: 1% low 30.3 -> 35.1 fps, frames over 25 ms 68 -> 38 of ~1650", from the defaults-block comment. No reverts (V).

**(c) Gain.** "single uploads of new 2D images held a draw's setup for 2-68 ms" (Hyrule Field, Ocarina). In the message the walk-through gives no per-bit numbers.

**(d) Ours.**
- Bit 2: **have, our own mechanism** (V). `texture_cache.h:2128-2133`, `AliasCover::DecideUpload` and the policy `alias_copy_upload`, built on `alias_cover.h` (P-2a).
- Bit 1: **do not have** (V). `vk_staging_buffer_pool.cpp:333-356` is the stock sweep.
- Bit 4: NV (I did not read ours; the ledger notes unswizzle on the GPU in the step 1 path).
- Bit 8: **not applicable**. `HintCold` does not exist in our `src`. The reference added it in `e2c51291` and turned it off here.

**(e) Port (bit 1 only).** `ReleaseLevel` in `vk_staging_buffer_pool.cpp`, about 20 lines. Per sweep. Thread: the back. The memory cost is up to 128 MiB of idle staging. The reference's log line includes "staging buffer time".

**(f)** Reference: EXP7 logs staging time and page faults per slow upload. Ours: the 600-frame texture lines (uploads, `uploaded_bytes`, `largest_upload`). I saw no staging-time counter (NV).

### 10. e1c7514d, 28a71116: 40 MB/s file-read pacing off

**(a) Mechanism (V for e1c7514d).** `IStorage::Read` sleeps until `next_read_tick`, charged `min(length, MaxChargedReadSize) / ReadBytesPerSecond`. `EDEN_NX2_READ_THROTTLE=0` skips the sleep. `28a71116` ("built in") is in the commit list but its diff is not in the archive (patch range limit; "MISSING" in the split). The tree's `fs_i_storage.cpp` still reads the env var and defaults to throttling, so how "built in" works is NV (it probably changes a file outside the archived paths).

**(b) Tip.** NV: either the env default is set elsewhere or the message is wrong.

**(c) Gain.** "In OoT it slept 36-151 ms at boot and area loads, and 47 ms when a killed Peahat loaded its effects."

**(d) Ours: not applicable (V).** `fs_i_storage.cpp:26-38` is the unmodified upstream form: `backend->Read(...)` with no pacing. `grep sleep_for` in `core/hle/service/filesystem` has no hits. We never inherited the Eden #4525 pacing. Lichii does have it (`next_read_tick` in `fs_i_storage.{h,cpp}`).

**(e)** Nothing.

### 11. 5e8db75a: high-resolution timer on the timing thread

**(a) Mechanism (V).**
- `common/windows/timer_resolution.{h,cpp}`: `CreateHighResolutionTimer` (`CREATE_WAITABLE_TIMER_HIGH_RESOLUTION`), `CreateWakeEvent`, `SignalWakeEvent`, `WaitHighResolution` (timer plus wake event via `WaitForMultipleObjects`).
- `core_timing.cpp`: the timer thread waits with `WaitHighResolution` instead of `event.WaitFor`.
- A new `CoreTiming::Wake()` replaces `event.Set()` and also signals the wake handle (6 call sites).
- Falls back to the old wait on failure. `EDEN_HIRES_CLOCK=0` disables it.

**(b) Tip.** Default on, no revert (V, only one commit touches it).

**(c) Gain.** "On Windows 11 a player gained ~30% fps (30-40 -> 50) only by making timer resolution requests global." This is a player report and was not measured by the author.

**(d) Ours: do not have (V).**
- `core_timing.cpp` has `timer_resolution_ns` (`:332`) and the include of `timer_resolution.h` (`:15`), but no waitable timer. The timer thread uses `event.WaitFor`.
- `common/windows/timer_resolution.cpp` exists and has no high-resolution wait.
- Lichii has a `CREATE_WAITABLE_TIMER_HIGH_RESOLUTION` define in `common/thread.cpp:1028`. I did not read what it does (NV).

**(e) Port.** About 70 lines in `timer_resolution.{h,cpp}` and `core_timing.{h,cpp}`. Windows only, off the GPU path. Thread: the host timing thread; the `Wake()` call sites are on arbitrary threads. Verify the Windows 10 1803 fallback and that `Wake` is called everywhere `event.Set()` was.

**(f)** None.

### 12. f00e2692 (default in 5b970411): async read-back (shape only)

**(a) Mechanism (V from the message and diffstat).**
- A guest CPU read of GPU-written buffer memory (`GPU::OnCPURead`) used to make the GPU thread `Scheduler::Finish` while holding the buffer-cache lock, with the reader waiting for it.
- With EXP49 the GPU thread only records and submits the copies (`FlushRegionForRead`, `BufferCache::DownloadMemoryForRead`). The reading thread waits for the tick and writes the bytes (`FinishRead`, `FinishReadDownloads`).
- A new header `nx2_async_readback.h` (149 lines), and `RasterizerDownloadArea::in_flight`.
- Landing rules: downloads outdated by newer GPU writes; guest CPU writes keep their bytes; GPU-side writes land them first; oldest first.

**(b) Tip.** EXP49=1 ON (`5b970411`, owner's call). Its companion `e74510aa` (EXP47, read-back lock bits) was reverted at the tip (`4f5c5314`: 56.0 to 53.4 fps). Lichii has `nx2_async_readback.h` with more: "Pages the guest reads after each GPU write get their download right behind the write", a macro DMA read waiting only for its writers (`WaitForWrites`), and macros that read memory run on the back (`FrontRunOnBack`, `maxwell_3d.cpp:1888`).

**(c) Gain.** "Stalchild fight, flipped every 30 s while the owner fought: 51.9 -> 56.9 fps, the back's read flushes 35 -> 6 ms/s, guest lock waits halved."

**(d) Ours: do not have (V).**
- `gpu.cpp:380-395` `OnCPURead` posts a sync request that runs `FlushRegion` on the GPU thread and waits (`WaitForSyncOperation`).
- Searched `DownloadMemoryForRead`, `FlushRegionForRead`, `FinishRead`, `in_flight`; no hits.

**(e) Port.**
- Shape: 806 inserted lines across 16 files in the reference: `buffer_cache.h` (+332), `gpu.cpp` (+96), `buffer_cache_base.h`, `vk_buffer_cache.cpp`, `vk_query_cache.cpp`, `memory_manager.cpp`, `rasterizer_download_area.h`, `rasterizer_interface.h`, `vk_rasterizer.cpp`, the new header.
- Contract between: the guest reader threads, the back, and the fence thread (landing order, `OutdateReadDownloads`). It is a W1/P0-class change.
- Not ported by the reference from Lichii #1028: early downloads, `NoteReportPending`, `EDEN_NX2_READ_CHECK`, the macro DMA read changes, the tests.
- Depends on `ClearReplacedDownload` and the query cache hooks. I did not map those to our names.

**(f)** Reference: "Read-back (EXP49) per second" every 10 s: reads, GPU-thread time in read flushes, reader waits. Ours: `cpu_write` / `OnCPURead`-related lock timers exist (`back_thread_stats.cpp:618`); I did not find a read-flush time counter (NV).

### 13. e976a8b6 (EXP30), 1c8474ee (EXP53), 274ce2d1 (revert), plus the EXP10 follow-ups

**(a) Mechanism (V for e976a8b6, 1c8474ee; M for 274ce2d1).**
- **EXP30:** a macro DMA read of report memory used to wait for all fences behind it. Now it signals the fence carrying the reports and waits only for its own slots (`Tegra::Nx2WaitAsyncReportsSettled` on the issued/completed counters; `Nx2AsyncReport` settles a dropped report).
- **EXP53:** a dry run with 8 test vectors recognises NVN's conditional-render macro (writes 0x154/0x155, reads 6 words). The front skips the DMA read and feeds zeros, so the back evaluates the condition in order after flushing the 16 report bytes.
- **274ce2d1** ("Revert EXP10 (narrow macro DMA drains): no gain in OoT") is in the commit list but its diff is not in the archive, so how it reverts is not verified. It is **not** the final state, because EXP10 came back 32 minutes later and ships on:
  - `3e0b4b81`: copies and compute writes are noted on the front (ranges).
  - `80f9abe0`: inline-upload ranges, and native dispatches recorded on the back.
  - `6eab85e4`: EXP10 on by default. The message says "GPU front waits for the back 364/372 -> 326/349 ms/s, front idle 81/81 -> 106/104 ms/s; DMA_SNAPSHOT=10 verify: 0 differed".

**(b) Final state at the tip.**
- EXP10=1 **ON** (set in the defaults block).
- EXP30 **OFF**.
- EXP53 **OFF**.
- `DMA_SNAPSHOT` defaults to 9 (`526b9f24`: "Lake Hylia 46.5 -> 52.3 fps in 4 live A/B rounds").
- Lichii goes another way: macros that read memory run on the back (`FrontRunOnBack`), as noted in candidate 12. Per your rule that Lichii wins on conflict, that is the generalist's answer to the same problem.

**(c) Gain.**
- EXP30 (ledger): 8-15% of the back while walking, ~11 waits/s of ~3.7 ms. The message gives no fps.
- EXP53: "our largest front wait ('macro dma read', 116-246 ms/s in fights and Lake Hylia)"; "ganho não medido".
- The EXP10 numbers are above.

**(d) Ours: do not have (V).**
- `maxwell_3d.cpp:1047-1050`, the `memory_read` lambda in `FrontRunMacro`: every FIFO DMA read does `split.Drain(DrainMacroMemory)`, then `ReadMacroMemory`.
- Searched `FlushQueryResults`, `WaitAsyncReports`, `AsyncReport`, `FrontNoteWriter`, `WritersMayWriteSince`, `DMA_SNAPSHOT`; no hits.
- Our ledger measured `macro memory` at 9.2 ms/frame (900 drains of 10 us) and notes "custam pouco" (M.2.1: "Tirar todos os drenos renderia no máximo ~2,5 ms").

**(e) Port.**
- EXP53: a recogniser plus front/back split; about 150 lines. It is the smallest of the three. It touches `maxwell_3d.cpp` and the render-enable path. Contract: the back evaluates the condition, and host conditional rendering is affected.
- EXP10: `3e0b4b81` (633 patch lines) plus `80f9abe0` (887 patch lines), plus the DMA snapshot machinery (`8ac3666f`). It needs front copies of the registers and writer-range records. It is a contract between the front and back and mutates `gpu_split` / `kepler_compute` / `maxwell_dma`.
- EXP30 depends on the `Nx2AsyncReport` slot counters (SEM_FAST), which we lack.

**(f)** Reference: GPU-profile zone "query DMA wait", drain site "macro dma dispatch", and the EXP10 log splitting drains by reason. Ours: `DrainMacroMemory` in the per-site drain counts (`back_thread_stats.h:501`), shown as `macro memory` in the front-wait breakdown.

### 14. a34e72fe, e423d1bd, c737012e, e0c4c8e9: guest accesses without the cache mutexes

**(a) Mechanism (V).**
- **Reads:** `RasterizerVulkan::GetFlushArea` answers a guest read at once when `!texture_cache.page_filter.Any(addr,size) && !MayBeGpuModified(pages)`. It returns the same preemptive page-aligned area the locked path would, without taking either cache mutex.
- **Writes (EXP35):** `Core::Memory::HandleRasterizerWrite` skips `OnCPUWrite` and collects the write for the back's next `FlushCaching`.
  - `EXP35=1`: only for never-GPU-written pages (`!Nx2MayBeGpuWritten`).
  - `EXP35=2` (`c737012e`): every cached-memory write.
- **EXP60** (`e423d1bd`): a read whose mutexes stay taken after 256 try-lock spins is handed to the back as a flush request. It is off.
- Counters: `g_guest_access`, with its log line.

```cpp
const bool collect_unasked = address != 0 && size != 0 && Experiment(35) != 0 && g_nx2_ampere &&
    (collect_mode == 2 || !Tegra::Nx2MayBeGpuWritten(address, size));
```

**(b) Tip.**
- EXP35=2 ON.
- EXP60 OFF.
- EXP36 is a live switch to turn the lock-free read answer off.
- `e74510aa` (EXP47) was reverted.
- `Nx2MayBeGpuWritten` (`a1852595c5`, "for Lichii #463") is the page bitmap this depends on.
- Lichii has `Nx2MayBeGpuWritten` (used in `vk_rasterizer.cpp:2783, 2828, 3955`). I did not read its `memory.cpp` collection (NV).

**(c) Gain.** "Castle Town: guest-core lock spinning 11.6% -> 7.6% of busy (writes 6.1% -> 0.7%), standing 43.0 -> 45.3 fps, route 45.0 fps (1% low 28.9)", for EXP35=1. EXP35=2 and EXP60 have no number ("guest threads slept 5-6 ms on them in the frames of the close-camera dips").

**(d) Ours: do not have (V).**
- `RasterizerVulkan::GetFlushArea` (`vk_rasterizer.cpp:1253`) takes the locks.
- `OnCPUWrite` (`:1364`) takes `buffer_cache.mutex`, then `texture_cache.mutex`, with `LockTimer`s on `shared.cpu_write`.
- Searched `MayBeGpuWritten`, `MayBeGpuModified`, `gpu_written_pages`, `page_filter`: none in rasterizer or cache code. `page_filter` appears only as `common/page_filtered_range_set.h` (our CQ4), which is a different structure.
- Our base (stock Eden) already collects writes to GPU-modified pages in `HandleRasterizerWrite` via `OnCPUWrite` returning true.
- The ledger (E2) rates the ~44 ms/frame lock wait in the FE as our largest uncaught cost. In the Ocarina cabin standing, `Read32` slow path was 10.4% of `CPUCore_0`.

**(e) Port.**
- Needs, in order:
  1. a page bitmap marked by every GPU write path (`Nx2MayBeGpuWritten`, with a clear function), with the writes in `buffer_cache`, `texture_cache`, query-result writes, MemoryManager writes and DMA;
  2. `GetFlushArea` fast path, about 25 lines;
  3. the `HandleRasterizerWrite` collection and the back's apply at `FlushCaching`.
- About 250 lines. The reference's own message for the reverted EXP47 warns that bits set "on every GPU write even with the switch off" cost fps (56.0 to 53.4, M), so the bitmap's marking cost must be measured.
- Contract: guest threads, the back, and the dirty-memory manager (W1: one writer per manager; P0: one `Gather` at a time). This is the riskiest class here.

**(f)** Reference: "Guest access of cached memory (5 s): reads N lock-free, N locked (N must flush, N handed to the back); writes N locked, N collected". Ours: `OnCPUWrite` lock wait via `lock_text("OnCPUWrite", shared.cpu_write)` (`back_thread_stats.cpp:618`), and `cpu_write_unregistered` / `cpu_write_held` (`:729-730`). No lock-free-answer counter.

### 15. Collector ceilings; delete without walking every channel's tables; free a deleted image when the GPU passes it

**(a) Mechanism (V).**
- **`669751e2`:** in `ApplyThresholdOverrides`, cards with a 10 GiB or larger budget keep 2.5 GiB for everything else: `max_critical = max(max_critical, budget - 2560_MiB)`.
- **`78f38e07`:** `max_critical = max(MaxCriticalMemory, budget / 8 * 5)` (5/8 of the budget, at least 5 GiB).
- **`c43b2932`:** the critical threshold also limited by the host's commit headroom. It uses `host_memory_limit.h` and `memory_detect.{h,cpp}`: device usage plus the commit the system can still hand out, less a 2 GiB reserve, never below 3 GiB.
- **`5b970411`:** `EDEN_NX2_TC_CEILING_MIB` built in at 7680, expected 1.5 GiB under it. It only lowers thresholds.
- **`dbd9572a`:** the per-image stamp of `CORRUPT_ID` over every channel's `image_view_ids` is debug-only (`#ifndef NDEBUG`). `DescriptorTable::Invalidate()` just sets `invalidated = true` and clears the bitmap on the next `Read`.
- **`3871de9d`:** `image_view_descriptors`, a per-view list of (channel, descriptor) entries, replaces the scan in `RemoveImageViewReferences`:

```cpp
for (const auto& [channel, descriptor] : refs->second) {
    if (std::ranges::find(active_channel_ids, channel) == active_channel_ids.end()) continue;
    auto& image_views = channel_storage[channel].image_views;
    if (auto it = image_views.find(descriptor); it != image_views.end() && it->second == removed) image_views.erase(it);
}
```

- **`75385e99`:** `sentenced_image_bytes` per ring slot, left out of the reported usage.
- **`446c34aa`** (Eglantine `446c34a`): `gpu_sentenced_images` holds {tick, bytes, Image}, filled in `DeleteImage` when `runtime.CurrentTick()` exists. `TickFrame` pops them when `runtime.IsFree(tick)`. The Vulkan runtime gets `CurrentTick()` / `IsFree()` from the scheduler.

**(b) Tip and Lichii.**
- The delete-path commits are all in the archive (dbd9572a, 3871de9d, 75385e99, 446c34aa), not only as code.
- The ref tip has `image_view_descriptors` (`texture_cache.h:1847, 4998`), `gpu_sentenced_images` (`:594`, which also feeds an image pool, `ReleaseToPool`), and `ApplyThresholdOverrides` (`:430`).
- Lichii has `image_view_descriptors` (`:1221, 4183`), `gpu_sentenced_images` (`:481, 4150`), the lazy `DescriptorTable::invalidated` (`descriptor_table.h:37`), and CORRUPT_ID stamping under `#ifndef NDEBUG` (`:2745`).
- Lichii's ceilings: I found no `budget / 8 * 5` or `2560_MiB` there (NV).
- No reverts for any of these in the archive (V, grep).

**(c) Gain.**

| Commit | Message |
|---|---|
| `dbd9572a` | "362 us per deleted image ... ~10% of the time in its frames over 100 ms ... 3.7 us per deleted image" (Mario Kart World title screen, ~5,400 entries, 5 channels) |
| `3871de9d` | "~5,000 entries, 50-130 us per deleted image" |
| `75385e99` | "frames took over 100 ms for seconds at a time" |
| `446c34aa` | "Title screen, 10 minutes: VRAM in use 6.75 -> 6.34 GB on average, frames over 100 ms 22 -> 15" (Mario Kart World, 8 GB card) |
| `669751e2` | RX 6700 XT 12 GB, Kokiri: "41.98 fps, 1% low 21.83 ... after 42.28 fps, 1% low 30.75, 0.1% low 29.37, 0 stalls" |
| `78f38e07` | "RTX 5080 (16 GB, critical 9.3 GiB), 2 runs: 53.0 -> 58.7 fps, p90 26.7 -> 18.4 ms, p99 45 -> 30 ms" |
| `5b970411` | "VRAM 10 -> ~6 GB and 4-6 GB of RAM kept free over a 30 min session at 58.8 fps" |

**(d) Ours: do not have any of them (V).**
- `texture_cache.h:2983-2996` `RemoveImageViewReferences` scans every active channel's `image_views` with `std::ranges::find` per entry.
- `:2969-2976` and `:1685-1691` stamp `CORRUPT_ID` under `ENABLE_VALIDATION`, which is `true` in both `vk_texture_cache.h:659` and `gl_texture_cache.h:372`, so it runs in release.
- `descriptor_table.h:34-36`: `Invalidate()` is `std::ranges::fill(read_descriptors, 0)`.
- `:2960-2962` pushes into `sentenced_images` only (8 frames, `TICKS_TO_DESTROY`).
- Searched `image_view_descriptors`, `gpu_sentenced`, `sentenced_image_bytes`, `CurrentTick`, `IsFree` on the texture runtime, `ApplyThresholdOverrides`, `GetDeviceMemoryBudget`, `EDEN_NX2_TC_`: no hits in ours.
- Our thresholds are set once in the constructor (`:92-105`) from `device_local_memory`.
- Our deletion rate: `gpu-contract-inventory.md` 7.10.29 records ~97/s standing and ~230/s walking for Ocarina, so the per-delete cost multiplies. The channel count is small in Ocarina, so the gain there is probably below the Mario Kart World figure (hypothesis).

**(e) Port.**

| Piece | Where | Lines |
|---|---|---|
| `dbd9572a` | `descriptor_table.h` + 2 sites in `texture_cache.h` | ~25 |
| `3871de9d` | map member in `texture_cache_base.h`, fill at `texture_cache.h:~1221` equivalent (the `image_views` insert in `FillImageViews`), new `RemoveImageViewReferences` | ~50 |
| `75385e99` + `446c34aa` | `texture_cache.h` (`DeleteImage`, `TickFrame`, a deque struct) + `vk_texture_cache.{h,cpp}` (`CurrentTick`, `IsFree`, ~10 lines) | ~70 |
| Ceilings `669751e2` / `78f38e07` | need `GetDeviceMemoryBudget` on the runtime (Vulkan `Device::GetDeviceMemoryBudget` may not exist in ours: NV) + an override function | ~40-60 |
| `c43b2932` / `5b970411` | `host_memory_limit.h`, `memory_detect` | not sized, Windows-specific |

- All on the delete path or at construction. The back (cache mutex) only. No cross-thread contract.
- `446c34aa` changes when an image dies: images in `gpu_sentenced` must not be touched by the pool or by `RetainPendingImageDownloads` before the tick passes (the reference runs the same check). In ours, `DeleteImage(image_id, immediate_delete)` is also called with `scale_tick > frame_tick + 5`; keep that argument.
- The raise-the-ceiling and lower-the-ceiling commits push opposite ways. Which applies depends on the card (yours is 16 GB): `78f38e07` plus `5b970411` together give 7680 MiB on 16 GB.
- The `dbd9572a` / `3871de9d` order matters only through `descriptor_table.h`. The commits are independent.

**(f)** Reference: "Texture cache last 600 frames: created N images, deleted N (collector N, costly N, downloaded N)" and "Texture cache thresholds: expected/critical/minimum" at startup. Ours: `(7) deleted by:` breakdown (`back_thread_stats.cpp:282`), `image_memory_expected` / `image_memory_critical` (`texture_cache.h:224-225`). `delete_path_stats` exists. No per-delete time counter (NV).

### 16. Other measured, default-ON, not title-gated items found in the archive (best first)

Scan: `scan16.py` over all commit messages in the patch archive for fps/ms/% terms together with a "X -> Y" pair, excluding the candidates above. 75 messages matched; I read about 25 of them. **None of the diffs below were read except where marked; every gain is from the message (M).**

1. **Image pool EXP42 plus render-target relocation EXP43** (`4f68b8a0`, `07b38b3c`, `1735a6fd`, `3c09b127`, `1b65dfe8`; ledger 17). ON at tip. "Castle Town live toggles: EXP43 0/3 46.3 -> 49.3 fps, EXP42 0/1 on top 44.7 -> 47.9 (each won all 4 pairs); 21 loads, 0 washed out." Ours: do not have (`gpu-contract-inventory.md` 7.10.28 rows 4 and 5). Large.
2. **DMA snapshots on, `526b9f24` (`8ac3666f`):** "Lake Hylia 46.5 -> 52.3 fps in 4 live A/B rounds ... 0 differences in ~235,000 skipped reads". ON at tip. Ours: do not have (see 13).
3. **Thread pinning, `bcb57076`:** "the split's front and back each get a whole physical core ... Lake Hylia (7800X3D): 51.3 -> 55.6 fps median, worst window 28.8 -> 53.8". Windows, default on with 6+ physical cores (hybrid- and L3-aware refinement in `e9a04cc5`). Ours: partly. We only call `SetCurrentThreadToPerformanceCores` (`gpu_thread.cpp:39`, `vk_scheduler.cpp:318`); no physical-core exclusion. Your 5700X has 8 cores, so it would apply.
4. **EXP9=3 uniform bank pages compared only when they may have changed** (`9e8cb73e`, `4c494880`, `29c7b122`; ledger 10). ON at tip. "idle 54.5 -> 57.7 fps, walking 56.6 -> 58.9, walking 1%/0.1% lows 42.8/26.6 -> 45.7/40.2"; Castle Town "uniform buffers 135.6 -> 97.9 ms/s, 40.8 -> 42.3 fps". Ours: NV. I found no `UploadNativeBank` name; our storage-binding memos 7.9.37/CQ2 are a different design.
5. **GPU-sized dispatches, `3606d26f`:** "Lake Hylia: 49.0 -> 51.1 fps median, no flashes"; the front used to wait ~2.3 ms a frame for the GPU-written macro parameters. ON (`EDEN_NX2_INDIRECT_GRID=0` restores the wait). Ours: do not have (no `indirect_grid` / `IndirectGrid`). Generic for Switch 2 GPU-written macro parameters, not gated by title. It adds a file (`nx2_indirect_grid.h`) and changes front and back (the largest pieces, `kepler_compute.cpp`, `maxwell_3d.cpp`, `dma_pusher.cpp`, `buffer_cache.h`).
6. **Cold sweep default, `8ccfd055`:** "device memory 8.8 -> ~6.4 GB at 2 min; 11 loads, 0 washed out". See 7.
7. **No VkPipelineCache on NVIDIA/AMD drivers, `70b39fe1`:** "private memory -373 MiB, frames over 100 ms 30 -> 21, worst frame 141 -> 94 ms, pipelines built as fast". ON. Ours: do not have; `vk_pipeline_cache.cpp:1604-1610` creates a `VkPipelineCache`, so the change is small. The saved ~245 MB blob copy is also at stake. NV whether the benefit depends on the card.
8. **Async shader translation, `a5de5055`:** "GPU-thread pipeline time 7.5 -> 4.4 s, translation 4.8 -> 2.5 s, frames over 50 ms 77 -> 64, walk 34.0 -> 34.9 fps". ON. Large (ledger 19).
9. **RAM cuts, `b59b8a86`:** "working set 15.1 GB -> 12.8 GB, slow frames over 50 ms 64 -> 57". Memory, not fps.
10. **`5de94bdd`:** boot builds only the last two sessions' pipelines: "6.4 -> 5.6 GB at five minutes; frames over 100 ms 9 -> 10". The message itself is neutral on frames. Memory only.
11. **`7c0b5e79` MaxContinuousRange cache (17% of the GPU thread):** we already have it (`memory_manager.h:225`, `contiguous_runs`, `MemoryManager::MaxContinuousRange`).

Excluded after reading, and why:
- **Reverted:** CleanWords (`3eb2149f`, reverted by `c0da32dd`). EXP24, EXP26 and EXP28 (`a9cf0c39`, `fbd35901`, `6c8b4910`, reverted together by `239cadbd`, `7e8fd7cc`, `1ec01d89`).
- **OFF at the tip:** EXP48 hot pages (`d20c3270`), EXP63 per-thread page translation cache (`85a33019`), EXP62 upload batch (`25892ea1`), EXP57.
- **Title-conditional:** EXP24/EXP25/`61d87b6b` (Ocarina-specific by the ledger's warning; I did not re-read the code).
- **Not speed:** `e2c51291` (HintCold).

## 3. What I did not cover or did not verify

- I did not read the diffs for items in section 16 (messages only), nor `c43b2932`'s `host_memory_limit.h`. I did not read the full diffs of `e3d8e9c6` (1,245 lines), `80f9abe0`, `3e0b4b81` or `f00e2692` beyond the message, diffstat and key snippets.
- `274ce2d1` and `28a71116` diffs are not in the archive. `274ce2d1` is the revert of an EXP10 default; its exact content is NV (the final state is from the tree).
- Whether native-mode `exec_upload` reaches `kepler_compute.cpp:240` in ours (bit 4 of EXP29).
- Lichii's `memory.cpp` write collection and its ceiling code. I confirmed only that identifiers exist or are absent.
- Ours: Vulkan `Device::GetDeviceMemoryBudget` existence, bit 4 of EXP8 (untiling bands), and whether an uniform-bank compare exists in the buffer cache.
- No tests, builds or mutations were run (read-only). The previous scan's `scan.json` was not reused beyond the split.
- Gains are the authors' own and mostly from RTX 4080 / Ryzen 7800X3D / RX 6700 XT / RTX 5080 class machines, single sessions with 2-6 rounds. Your card is not in any cited number.

## 4. Commands and scripts used

All under `/tmp/claude-0/-home-user/0bdbe5e0-344c-54ad-8cfc-fd4e0fda732e/scratchpad/speedsurvey/`.
- `show.py` loads the previous split (`../refsearch/patches.txt`) and indexes it by `^commit <40 hex>$`. `python3 -I show.py {msg|full|save} <sha-prefix>...` prints or saves a commit.
- `grepc.py '<regex>'...` lists which commits add or remove lines matching a regex, with date and title. It was used to find later changes (reverts, defaults) per switch and identifier.
- `scan16.py` produced `scan16.txt` and `scan16b.txt` (the message scan for item 16).
- `tar -xJf docs/reference/fritchii-v5.8.4-4f5c531/tree.tar.xz` into `tree/`.
- `xzcat commits-since-2026-09-01.txt.xz | grep` for commit titles (reverts, EXP switches).
- `grep`/`sed` over ours (`/home/user/Vibeden-refactor/src`), `tree/`, and `/home/user/xlichx/src`.

Patch files saved (full patch per commit, same directory): `c338269b92 0d9dc6e362 3965ffbd0d 5944a098a8 ed74cb0081 0d8c744440 9b8b6fdd87 bc83af560e f93124a6b8 6129793a6b 8921f9ba7d f549632af9 39b54e91eb 9479d8fa61 e3d8e9c605 7d75f91339 e1c7514de7 5e8db75aa8 f00e2692f5 5b970411a0 e976a8b6c4 1c8474ee96 3e0b4b81bf 80f9abe039 6eab85e43f a34e72fec1 e423d1bd17 c737012e57 e0c4c8e9bb 669751e2a0 78f38e0774 c43b29327f dbd9572a5a 3871de9da9 75385e994d 446c34aa8b` (each with the `.patch` suffix; `446c34aa8b.patch` is 123 lines).
- Portable by my judgment: c338269b92, 3965ffbd0d, 5944a098a8, ed74cb0081, bc83af560e, f93124a6b8, 7d75f91339 (bit 1 only), 5e8db75aa8, dbd9572a5a, 3871de9da9, 75385e994d, 446c34aa8b, 669751e2a0, 78f38e0774, 0d8c744440 (as an adaptation).
- Saved for reading only: 9b8b6fdd87 (we have it), 9479d8fa61, e3d8e9c605, e1c7514de7 (not applicable), 6129793a6b, f549632af9, 0d9dc6e362 and 6eab85e43f (defaults commits), the large contract-class ones.