# Command list diagnostics: Linux integration boundary

`sh tools/command-list-harness/run.sh` runs O2, TSan and ASan+UBSan, each in declared order and seeds 11/12.
Set `ASAN_OPTIONS=detect_leaks=0` on the ptrace executor; leak checking is not validated.
`python3 -I tools/command-list-harness/mutants.py` uses the common Catch2 XML executor and reports only
normal CHECK/REQUIRE failures as kills. Sources are copied; every mutation gets its own extraction/build.

The harness compiles the real dma_pusher.cpp and gpu_split.cpp plus unchanged extracted Puller bodies.
The B1 expansion also extracts the complete Maxwell3D/KeplerCompute FrontCallMethod, FrontCallMultiMethod,
FrontRunMacro and FrontRunsMacros bodies. The native Turing interpreter is the production header.
Parameter accumulation, final-batch detection, cross-entry continuation, and macro execution are not faked.

Hardware collaborators remain fakes: front-state initialization, register layouts/storage, front write sinks,
macro storage/position accessors, DMA reads, uploads and deferred draw handling. Macro upload and FIFO DMA
branches fail loudly if accidentally exercised. The new tests emit only harmless register writes, through
fixture sinks; they do not validate real draws/uploads, native-context macro selection, the JIT branch,
Vulkan or complete engine translation units. The synthetic Regs layout is not claimed as hardware coverage.

The new Maxwell and Kepler cases start an NI macro with two parameters in one entry, then finish it in a
second entry without another header. Between diagnostic classification and the actual front consumer,
a fixture hook changes the live final parameter from 31 to 41. Both real macro paths emit 17,23,41 and
clear the FIFO; the diagnostic keeps only the header comparable and all three parameters unavailable.
This change happens during consumption, not after Parse returns. Early execution, lost continuation and
promotion to observed are separate source mutants.

The no-split publication case runs the production Capture recipe synchronously and lets its deadline
expire inside Read, before any Wait. It asserts Timeout/empty bytes, completion-based resource release,
and rejection of a later Ready retry. A terminal-transition mutant removes only the deadline guard.

The full engine/backend/MSVC build and game observations still belong to Windows. Since the required
macro bodies now fit this harness, no B1 case is deferred to tests.exe as a substitute for cloud coverage.

V1.2 of `docs/speed-round.md` (policy `native_acquire_fences`; the default was `quiet` from `docs/draw-path-plan.md` 30.7 and is `idle` since 32.215): the fake rasterizer has `ReleaseFences(bool)` and
`PendingFenceWork` (named `FenceWorkForStats` until V9.1), and two `[cmd-integration]` cases call the real `DmaPusher::CanResumeNativeAcquire(idle)` without
the split, with a backend that counts forced and plain releases: busy checks do nothing, the first idle check of a
suspension forces, later ones release, a new suspension forces again, and the word is read again after either. They
need `EDEN_POLICY=native_acquire_fences=idle` and a named `native_read_back` in their process (read once): they carry the hidden tags
`[.fences-idle]` and `[.fences-idle-fence]`, so the plain runs skip them, and `run.sh` and `mutants.py` run them alone with
`native_read_back=trap` and `=fence`. Five source mutants cover the wiring.
The acquire site (`ProcessSemaphoreTriggerMethod`) stays a throwing stub here; its decision is the pure
`AtAcquire` of `policy-harness`.
Known at 2026-11-14 (`16c577a3`): the integration binary does not build since C-2 (`84c9e69c`): the fake `Maxwell3D`
`FrontState` has no `loop` (`FrontInstanceLoop::Tracker`) that the extracted front bodies use. The V1.2 cases were run
from this file with the four front bodies replaced by throwing stubs (a scratch build, not part of the harness).

CLH-FIX (`docs/draw-path-plan.md` 33): the extraction takes the whole anonymous namespace of `puller.cpp` (it grew with
`acquire_answer`, the release notes and the fence modes, and a list of helpers went stale each time), and `Maxwell3D::Regs`
of the fixture engine is the real register file (the real `maxwell_3d.h` is read with its class renamed; `gpu_enums.h` copies
`RenderTargetFormat` and `DepthFormat` out of `gpu.h` for it). The fixture `FrontState` carries the real `Tracker`,
`MacroRuns` and `Ownership`; `macro_on_back` is off and its three entry points throw if reached. The fake rasterizer refuses
`QueryAtDevice` and the GPU-written list reads as the real base class does. The cloud image needs the fmt 10+ headers:
`CMD_DIAG_INCLUDES="-I $(sh tools/cq-harness/fmt.sh)"` for `run.sh` and `mutants.py`. Not covered: `acquire_answer=noted`
decisions (`acquire-answer` cases of `frame-stats-harness`), `front_publish` (`ring-publish` ones), the real `FrontWrite`.
