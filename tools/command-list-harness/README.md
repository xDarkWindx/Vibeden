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
