# diagsession-json

Turns a Visual Studio `.diagsession` (Performance Profiler, **CPU Usage** tool) into a compact JSON that an agent can read
to find where the CPU time of the emulator goes. Pure Python 3, no dependencies. It is a diagnosis tool, not a harness: a
run of it does not count as validation of anything.

## Use

On the Windows machine, so that function names are resolved:

```
python tools\diagsession-json\diagsession_json.py Report.diagsession
```

It writes `Report.json` next to the input and prints one line with the process, the sample count and the state of the
symbols, followed by one `warning:` line for anything that makes the numbers less reliable (also in `meta.warnings`).
Send the JSON. The script is one file with no imports beyond the standard library, so a copy outside the tree works. The raw `.diagsession` also works in the cloud, but there every frame is `module+0xRVA`.

| Option | Effect |
| --- | --- |
| `-o FILE` | output path (`-` for stdout) |
| `--process NAME` | substring of the process name; default `vibeden`. With several matches, the one with most samples |
| `--from-s A --to-s B` | profile only the samples in `[A, B)` seconds of the capture, to keep one regime (see `load_over_time`) |
| `--no-thread-trees` | drop the per-thread call trees, the largest part of the file |
| `--min-pct P` | prune call tree nodes below `P`% (default 0.5) |
| `--top N` | length of the top lists (default 40) |
| `--deviation-pct P` | a second enters `load_over_time.deviations` when it is `P`% away from the median (default 15) |
| `--symbols` / `--no-symbols` | require dbghelp (fail without it) / never resolve names. Default: resolve when on Windows |
| `--symbol-path DIR` | extra folder with PDBs, repeatable |
| `--install-dir DIR` | emulator install folder, searched for PDBs together with its `symbols\<tree>` subfolders; default `E:\EmuRoms\Emuladores\Vibeden` |
| `--grain N` | round unresolved RVAs down to a power of two, to group addresses of one function by hand |

## What is in the JSON

- `meta`: process, duration, window, sampling interval, sample counts, state of the symbols, notes on how to read the
  numbers, `warnings` (corrupt buffers, events the recorder lost, a missing sampling interval, a clock other than the
  performance counter, samples without stack above 20%, an empty window) and `parse` (event counts, kernel event kinds
  that were skipped).
- `load_over_time`: the steady load in busy cores and **only** the stretches that deviate from it, each with the threads
  that explain the difference. The per-second series is not kept.
- `threads`: per thread, name, CPU time, share of the process, share of one core, top self frames and its call tree
  (threads with at least 1% of the samples).
- `modules`: self and inclusive share per module, and per module the path, the PDB the trace recorded and what happened
  when resolving it (`symbols`).
- `top_self`, `top_inclusive`, `hot_functions` (callers and callees of the top self frames), `call_tree`.
- `other_processes`: who else used CPU during the capture. A busy neighbour (Windows Update, the profiler itself) makes
  the capture a poor measurement.

One sample is `sample_interval_ms` of CPU. Percentages are shares of the samples of the process inside the window.

## What it does not show

- **Function names without the matching PDB.** Candidates are the path the executable recorded (the build folder), the
  `--symbol-path` folders, the install folder with `symbols\<tree>` and, last, the build outputs
  `E:\GitRepos\Vibeden\build\bin` and `E:\GitRepos\Vibeden-pai\build\bin`. Each is opened and used only when its GUID equals
  the one the trace recorded for the image, so a stale copy is skipped and the next one tried. When none matches (the
  tree was rebuilt and redeployed after the capture), the module stays `module+0xRVA` and `modules.info[].symbols` lists
  what was tried. System and driver modules have no local PDB and stay as RVAs unless `--symbol-path` points to one.
- **Callers above JIT code.** `[no-module]` is code outside every loaded image, which here is the JIT. The stack walk
  usually stops when it reaches such code, so those stacks are rooted at `[no-module]`. Self cost per frame is still right.
- **Waiting.** Only sampled CPU is read: time blocked, sleeping or waiting on a lock is not in this data.
- **Inlined functions**: charged to the function they were inlined into.
- **Lines and source files**: not resolved.
- **Code without a symbol of its own**: when the nearest symbol has a size and the address is past its end, the frame
  stays `module+0xRVA` instead of taking that symbol's name. A PDB with public symbols only has no sizes, so there the
  nearest symbol is used.
- **Modules unloaded and process ids reused during the capture**: the image table and the process names are the final
  state of the trace, not a timeline. Thread ids are followed in time (a tid is reused within seconds, also across
  processes), so `threads` can list one tid twice.
- Other tools of the profiler (memory, GPU, counters) and the `.counters` file: ignored.

## Checks

```
python3 tools/diagsession-json/test_diagsession_json.py
```

32 cases over a synthetic ETL built in the test (event headers, process, thread, image, debug record, samples, stacks).
The dbghelp calls themselves only run on Windows: the test covers the decision around them (PDB lookup, GUID match,
fallback) with a stand-in backend, not `SymLoadModuleExW`/`SymFromAddrW`. Their first real run is recorded in
`docs/history/validation-log.md` (2026-11-11).

## Format notes

The package is a zip; the `.etl` inside is a kernel trace in 64 KiB buffers. Events read: `PerfInfo/SampleProf` (hook
`0x0f2e`), `StackWalk` (`0x1820`, joined to the sample by timestamp and thread; the kernel half and the user half are separate
events in either order), `Image` (`0x14xx`),
`Process` (`0x03xx`), `Thread` (`0x05xx`, version with the thread name), `ImageID/DbgID_RSDS` (PDB GUID, age and path),
the trace header (CPU count, clock frequency) and the sampling interval (`0x0f49`). Everything else is skipped and counted
in `meta.parse`. Layouts were checked against a capture from Visual Studio 18.11 on Windows 11 26100; a capture whose
layout differs shows up as `bad_buffer` in `meta.parse` or as a process that is not found, not as a silent wrong number.
