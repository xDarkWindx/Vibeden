# Storage cache blockers 7.9-C1/C2

Run `sh tools/storage-cache-harness/run.sh` with Catch2 3, Boost and fmt 10 headers available.
`FMT_INCLUDE` selects the fmt include directory; `STORAGE_CACHE_OUT` selects the build directory.
Run `python3 tools/storage-cache-harness/mutants.py` for assertion-only mutations through the common executor.

`extract.py` reads the working tree afresh and compiles the actual `NativeStorageBinding`, `CreateBuffer`,
`ResolveOverlaps`, `JoinOverlap`, `QueueDownload`, `PopAsyncBuffers`, report block and rasterizer dispatch counters.
The page constants, `BufferBase::Offset`, usage tracker, range sets, size helpers and statistics fields are real.
The fake sinks allocate only metadata/usage tracking, record copies and guest bytes, and replace driver calls and
logging. There is no multi-GiB allocation, GPU execution, scheduler, real fence completion or guest CPU race here.
The dispatch fixtures compile the Vulkan outcome callback and the direct/indirect OpenGL recording fragments,
not the complete rasterizers. The report fixture compiles the actual format and exchange/reset arguments,
not the whole four-second reporting loop. The full BufferCache templates and renderers still need MSVC validation.

The harness runs optimized and ASan+UBSan builds, each with statistics off/on and random seeds 1, 11 and 12.
Mutants use fresh extracted recipes and header copies, never edit production, run each case separately and reject
crashes, exceptions, empty selections and build errors as evidence of a kill. Off-gate mutants run with statistics
unset; the other mutants run with statistics on. Every group calibrates the real Catch2 exit protocol.

The native descriptor limit reserves the worst cache-page prefix and suffix from UINT32_MAX. A mandatory overlap
union can still exceed u32; it is refused explicitly, leaves previous buffers reusable, and is never truncated.
Queue bytes count spans submitted after the CPU-read filter, before coalescing (repeated requests count again).
Copied bytes count actual live intersections written to guest memory by PopAsyncBuffers. These are all buffer
ranges, not exclusively native SSBOs; synchronous downloads are outside this async-copy counter. Native dispatches
count recorded native commands, including indirect commands, not attempts rejected before recording or GPU completion.

Inventory 7.9.37 (CQ2). P1: `video_core/map_generation.h` is compiled as is, and the real bodies of
`MemoryManager::Map`, `MapSparse` and `Unmap` are extracted over `FakeMemoryManager` (fakes.h), whose table operations
record the generation they see and whether the command map mutex is held. Not covered: that the exit bump happens
before the mutex is released (the fake cannot observe the order of the two destructors), and the real page table.
P2: the real `NativeStorageBindingAt` (the memo), `ComputeNativeStorageBinding` and `ApplyNativeStorageEffects`, reached
through the real `StorageBufferBinding`; `FakeGpu` carries an address space id, a `MapGeneration`, a mapping the cases
change with or without the generation (the latter stands for a writer outside the protocol) and a hook inside
`DeviceContiguousSize`. The same sequence runs with the memo on and off (`binding_memos_enabled`, a test-only member)
and must give equal bindings and equal counters. A third mode, `EDEN_BACK_THREAD_STATS=1,verify`, runs every case with the
verification of the memo hits (7.9-D24); `mutants.py` runs the verification mutants in that mode. `cases.cpp` reads the
variable with the real parser (`video_core/back_stats_selection.h`); since `docs/back-thread-split-plan.md` 3.29 the value
`2` is the medium level of the report and no longer turns the verification on. Not covered: the
walk counter inside `MemoryManager::DeviceContiguousSize` (memory_manager.cpp does not build here) and the callers'
positions (`BindGraphicsStorageBuffer`, `BindComputeStorageBuffer`). The mutant that drops the off switch from the lookup
is equivalent (the store is also skipped when off) and is not in the list.
P3: the real `UpdateStorageBuffers`, `UpdateComputeStorageBuffers`, `ResolveStorageBinding`, `FindBuffer`, `Register`,
`Unregister` and `ChangeRegister` (the epoch). `ResolveMultiRangeStorage` is a fake (the real one needs the multi-range
runtime and the virtual range cache): it leaves what the real one leaves on a single range, or forced segments. A miss
is made visible with a decoy buffer written into the page table without the epoch: only a resolution that runs
`FindBuffer` finds it. `Settings::IsGPUFenceBehaviorAccurate` and `UseGroupedStorage` are fake switches. Not covered:
the channel field of the key (the fake channel only owns its bindings), and the real multi-range resolution.
P4: the real `BindGraphicsUniformBuffer`, `DisableGraphicsUniformBuffer` and `UpdateUniformBuffers` over the real
`FindBuffer`, with persistent uniform bindings (OpenGL-like) so the dirty marks are visible; the decoy shows hit and
miss. Equivalent mutants left out: clearing the memo in `DisableGraphicsUniformBuffer` and on an unmapped address (the
check that the binding is still the one the memo left, and the generation, already miss there), and reading the
generation after the translation (the fake translation has no hook; the P2 case covers the protocol).
Inventory 7.9.42 (M17 phase 1): `video_core/buffer_cache/table_entry.h` is compiled as is (`ResolveTableEntry`: null
holder, entry past the end of the address space or not mapped, null entry, each with its reason, and the entry read only
when mapped), and the table path of the real `StorageBufferBinding` and `ComputeStorageBufferBinding` is reached with
an indirect offset: the entry binds as the same pointer read straight from a constant buffer by a native program, through
the memo and with the write reach, and every null is counted by its reason; `FakeGpu::unmapped_at` leaves single
addresses unmapped. The report case reads the new reasons and the table counters in the real line. Not covered: the
callers' positions (`BindGraphicsStorageBuffer`, `BindComputeStorageBuffer`) and the pipelines that pass the offset.
Inventory 7.9.50 (M17 phase 2, stage B): `video_core/buffer_cache/compute_storage_mask.h` is compiled as is (the 128-bit
compute masks and the note of a dispatch with more than 32 storage buffers), and the real `UnbindComputeStorageBuffers`,
`BindComputeStorageBuffer` and `NoteWideComputeStorageStats` are extracted: 106 positions through the real binding, two of
them null, a position past the array refused, the driver limit of dynamic storage buffers (a fake runtime switch), the
compute row of the resolution memo past 32, and the report line. The fake channel and memos follow the real sizes. Not
covered: `BindHostComputeStorageBuffers` (it calls the multi-range runtime) and the pipelines that call the binding.
Inventory 7.9.59: `ResolveSlotWord` (`table_entry.h`) is compiled as is, and the real `StorageBufferBinding` reads the slot
word through `FakeGpu::TryRead`, which is empty only for the addresses in `unmapped_at` (the switch `unmapped` stands for
the buffer pointers' mapping, so the cases of the pointer's own reasons keep reading their slot) and counts the reads. An
unmapped slot binds null as `slot unmapped` on the table, native, NVN and compute paths and is not counted as `table
holder null`; a mapped zero holder still is; a mapped slot binds as before, with one read per word; an unmapped NVN size
word reads as zero (the same binding as a zero size word) and counts under the same reason; the `[Health]` block and the
report line carry it. Not covered: `MemoryManager::TryRead` itself (memory_manager.cpp does not build here).

`docs/speed-round.md` V8.3 (the `DeviceContiguousSize` memo, `video_core/contiguous_run_cache.h`): the real
`MemoryManager::ContiguousChange` and `DeviceContiguousSize` are extracted too, with the real memo in the fake memory
manager and a programmable walk: each table operation of `Map`, `MapSparse` and `Unmap` sees the change in progress and
the touching run dropped, a far run survives, a walk across a change is not kept, a full table counts its evictions, and
the report line carries the four new counters. Not covered: `WalkContiguousRun` over the real page table (the pure
header's own cases, in `frame-stats-harness`, walk a table of their own) and the native storage binding calling it.
