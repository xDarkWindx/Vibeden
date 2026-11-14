# Tools

Tools for Eden and other subprojects. When adding new scripts please use `#!/bin/sh -e` or `#!/usr/bin/env <interpreter>` (for `.py`, `.rb`, or `.perl`). Keep scripts POSIX compliant (i.e not require hard `bash` to run, just plain old `sh`).

## Vibeden: cloud verification

Rules, commands and expected results are in [AGENTS.md](../AGENTS.md), section 6. Every harness builds the **real** production
headers or sources named in its `run.sh` header against small stand-ins, with Catch2; read the case count of each run.

- Recurring harnesses: `list-diag-harness`, `frame-stats-harness`, `gpu-contract-harness`, `policy-harness`,
  `native-shader-harness`, `native-hmma-harness`, `upload-reorder-harness`, `usage-tracker-bench` (microbenchmark).
  `frame-stats-harness` also has `setting.sh` and `setting-mutants.py`: the FrameStats window option from the real
  `common/settings.h` and `settings.cpp` to the session's window (fetches the fmt 10 headers once), and
  `compaction-mutants.sh`: the compaction plan of the disk pipeline cache file (`video_core/pipeline_cache_compaction.h`,
  `docs/speed-round.md` V7.2), and `contiguous-run-mutants.sh`: the `DeviceContiguousSize` run memo
  (`video_core/contiguous_run_cache.h`, `docs/speed-round.md` V8.3), and `draw-path-mutants.sh`: the accumulators and lines
  of the draw path measure (`video_core/draw_path_stats.h`, `docs/speed-round.md` V10.3). `native-shader-harness/ir_suite.sh` with `NATIVE_IR_VIDEO_ENV=1` also links
  `video_core/shader_environment.cpp`, for the cases that write and read that file (`[pipeline-cache-file]`).
- Per-item harnesses: `query-segments-harness`, `query-publication-harness`, `storage-cache-harness`,
  `command-list-harness`, `memory-tracker-harness`, `address-arbiter-harness`, `nx2-audio-harness`, `audio-sink-harness`,
  `native-av1-harness`, `native-video-name-harness`, `native-interpolation-harness`, `qmd-harness`,
  `clear-cover-harness`, `bc-encoder-harness` (`gpu.sh` and `mutants.py`; real ASTC/BC shaders on Vulkan),
  `upload-staging-harness` (`run.sh` and `mutants.py`; the upload staging guard against the real Vulkan pool reuse logic),
  `gpu-timestamp-harness` (`run.sh` and `mutants.py`; the native GPU report timestamp of P-1),
  `register-write-harness` (`run.sh` and `mutants.py`; the repeated register write table of D3),
  `back-stats-harness` (`run.sh` and `mutants.py`; the real `back_thread_stats.cpp` `Report` and `BeginSession` with the log captured: two sessions, the drain of the first report of a session, Stats-B1; the levels of the report, `docs/back-thread-split-plan.md` 3.29: the real parser, the lines of each level, the eight alarms, the header and the announcement, and one basic report read by `tools/perf-report`; fetches the fmt 10 headers once),
  `cq-harness` (`run.sh` and `mutants.py`; the hot path items of `docs/perf-ledger.md` 9.2: CQ4's page map and CQ5's method class table; C-2's front instance loop tracker, `docs/ocarina-walk-design.md` 38; the deferred clear of the descriptor table and the reverse index of the image views, V2.1 of `docs/speed-round.md`; `fmt.sh` fetches the fmt 12 headers once),
  `native-mesh-harness` (`run.sh` and `mutants.py`; task and mesh SPIR-V emission with the real backend and Sirit, B4
  step 5), `mesh-state-harness` (`run.sh` and `mutants.py`; `video_core/mesh_state.h`, `mesh_draw.h` and `mesh_stats.h`, B4 steps 6 to 8).
- `native-shader-harness/fingerprint.sh check|check-modules|write` (R1 of `docs/architecture-plan.md` 12.6): the hidden case
  `[.native-shader-captured]` over the whole dump archive with the RTX facts and the real SPIR-V backend (needs
  `NATIVE_MESH_SIRIT`), a digest per program of the module and of the info report line, and a digest per native
  program of the archive (`*_native_*.bin`) of what this tree's lowering makes of it (`EDEN_NATIVE_LOWERED_REPORT`,
  `docs/speed-round.md` V7.2), kept in `docs/dumps/translation.fingerprint` (format 2) with `RECORD_REVISION`,
  `TRANSLATION_REVISION` and the Vulkan cache version; `check` fails naming the programs when a lowering changed
  without a `RECORD_REVISION` bump or a module or report line changed without a `TRANSLATION_REVISION` (or Vulkan base)
  bump, and says STALE when the archive or the facts changed; `check-modules` compares the modules and the lowering
  only, for a change that adds info report fields (R4); every mode first refuses (exit 3,
  INVALID) a run that is not valid: a signal or timeout status, a status the Catch2 totals do not explain, totals
  missing or malformed, a fatal error in the log, an empty selection, a dump loop without its closing line in the
  report (R1-B1, 12.6.13); `test_fingerprint.py` checks the comparisons and the refusals. About a minute after the first build. `native-mesh-harness/run.sh` takes `NATIVE_MESH_BUILD_ONLY=1` for its backend objects. Both builders keep a build identity (resolved tree root, compiler version line, the whole compile command, source list; the Sirit folder is in the backend's command) in `build-identity.txt` of their object directory, through the one function in `build_identity.sh` (R1-B2, `docs/architecture-plan.md` 12.8): a directory that has objects and a different or missing identity has its objects and `.d` files deleted before `make`, with a line saying why. `build_identity_tests.sh` drives the real `ir_suite.sh` and `run.sh` (both with their BUILD_ONLY switch) over minimal fixture trees A and B (13 cases: A then B, A/B/A, same tree twice, symbolic-link path, other flags, other compiler version, no stored identity, the backend with a fixture Sirit; a folder with mutated copies of `ir_suite.sh` and `build_identity.sh` as argument runs a mutation).
  report (R1-B1, 12.6.13), or a lowering report that does not cover the archive's native programs; `test_fingerprint.py` checks the comparisons and the refusals. About a minute after the first build. `native-mesh-harness/run.sh` takes `NATIVE_MESH_BUILD_ONLY=1` for its backend objects.
- `msvc-check`: approximation of the MSVC build with clang (`msvc-check/README.md`).
- Investigation tools, not harnesses: `native-lowering-diff`, `native-s7-probe`, `native-texture-handle-probe` (S13). `native-lowering-diff/proof.sh` (S16.7, S16-D1): a digest of the complete `LoweredProgram` of every native program of the dump in 12 modes, written to a file and compared with a baseline (the proof of a pure move in the lowering). `proof.sh` refuses (exit 2, no digest file written or replaced) a failing `hash`, an empty or partial output, a program without every mode of `hash --modes` exactly once, a bad baseline (S16.48, S16-B1), and a digest file that is the same file as the baseline by path, normalized path, symbolic link or hard link (S16.51, S16-B2; the new digests are also compared with the baseline before they are published); `native-lowering-diff/proof_tests.sh` drives the real `proof.sh` with a substitute `CXX` that installs a scripted `hash` (20 cases: the four same-file refusals, a separate-files case that checks the baseline stays untouched, success, failure after partial or complete output, empty output, missing, repeated and unknown modes, partial, empty, different and equal baselines; pass a mutated copy of `proof.sh` from the same folder as the argument to run a mutation). `native-lowering-diff/modes.sh` (S15.22): `hash.cpp -DLEGACY_WORDS` (lowered words of every program, this tree against another) and `cfg_cmp.cpp` (per-thread CFG and words, token mode against the forced no-op mode of the barriers; an observation of the corpus, not a proof). `native-lowering-diff/shadow_parity.sh` (S16.22): passada de paridade de sombra, onde o nosso lowering deixa um registrador nativo da própria reserva passar sem a cópia de sombra, observado no resultado real, contra a tabela de operandos da referência (`fritchii-v5.8.4`) com a nossa fronteira de reserva; `corpus.h` é o leitor dos programas que `drv.cpp`, `hash.cpp`, `scratch_check.cpp`, `probe_corpus.h` e ela compartilham. `native-lowering-diff/leak_check.sh <dir> [modes] [<tree>]` (S16.28, guard 2 of S16.20.2): the leak verifier, independent of the lowering's operand declaration and of the reference's table: each candidate 8-bit field (16 to 88) of every distinct accepted instruction replaced by two registers of the program's reserve, the program lowered again and the instruction's Maxwell words decoded with the collision checker's table; an operand that follows the substitution, neither shadowed nor refused, is a leak, reported by opcode; `leak_tests.sh` runs it over the programs a test file's cases lower (captured through `leak_capture.h`). `native-lowering-diff/scratch_check.cpp` (S16.2, S16-D2): the test-only scratch collision checker (`src/tests/video_core/native_lowering/scratch_collision.h`) over every native program of the dump, as the emulator lowers it (spills and geometry off and on); one line per collision and the totals. `native-lowering-diff/bitprobe.sh <dump> [samples per opcode, 30] [mode, s1g1b1]` (S16.9 M4 to M6, S16.12; run C's scratch probe): per opcode the lowering accepts, up to N distinct encodings; each bit 12..104 flipped alone and the program lowered again, classified ignored (complete `LoweredProgram` equal), refused or decoded; per opcode, the always and sometimes ignored bits, the ignored bits the ISA table names and the decoded bits it does not know (limits in the `.cpp` header: a sample, one bit at a time, the mode given, the register-pressure prescan reads register fields of every form). `native-lowering-diff/isa_bits.sh <dump> [modes, s1g1b1,s1g1bN]`: over every instruction of the dump (and only the lowered extent of the accepted programs), the opcodes without a row in `ampere_isa_table.h` and the instructions with a bit the row does not explain (`FirstUnknownBit`), with counts per title; and, exhaustive over the distinct encodings of the accepted programs, every SET bit 12..104 whose clearing leaves the result equal (the converse of the probe: which ignored bits the dump really uses). Both count distinct programs (`probe_corpus.h`: content and base address). Os dumps de entrada ficam como zip em `native-lowering-diff/corpus/` (descompacte fora do repositório antes de rodar).
- `native-ir-diff` (investigation tool, not a harness; S15.71 test 2): `run.sh <dump dir> <reference src>` translates the
  same dumped programs (`.ash` with `.env`) with our shader_recompiler and a reference fork's (Fritchii
  `fritchii-v5.8.4` API), normalizes the IR and groups where it differs, marking the known form-only differences;
  descriptors compared too. A difference it lists is read on both sides before it is called a value difference.
- `diagsession-json`: converts a Visual Studio CPU profile (`.diagsession`) into a compact JSON for diagnosis
  (`diagsession-json/README.md`); a diagnosis tool, not a harness.
- `perf-report`: the figures of a Windows round from its log and frame CSV (`perf-report/README.md`).
- `dumps/shader_zip.py`: the single archive of dumped guest shaders, `docs/dumps/shaders.zip` (add an arrival, drop
  programs that are done with, extract all or one arrival, check against the manifest); its tests are
  `python3 -I tools/dumps/test_shader_zip.py`.
- `dumps/pipeline_cache.py`: reader of the emulator's pipeline cache (`vulkan.bin`, versions 39 to 43): `list` the
  programs of every pipeline with their environment and key, `summary` (totals, programs not in the zip, problems),
  `extract` the programs as `.ash`/`.env` in the dump format, named `<title>-cachev<version>_...` (the code is the program
  lowered by the build that wrote the cache); tests: `python3 -I tools/dumps/test_pipeline_cache.py`.
- `host-profile/host_profile.py`: the raw device facts of a vulkaninfo profile as a flat `key value` file (`facts`), for the
  hidden case of the dumps (`EDEN_NATIVE_HOST_FACTS`, docs/native-shader-gaps.md S16.33); `update` and `check` keep
  `docs/reference/host-*/host-facts.txt` in step with their profiles; tests: `python3 -I tools/host-profile/test_host_profile.py`.
- `code-index`: checks that `docs/code-index.md` lists every file of ours (SPDX "Vibeden contributors") in `src/` and
  `tools/` and nothing that is gone (`--check`); `--skeleton` prints the missing rows.
- `logs-index`: generates `docs/logs/INDEX.md` (one row per kept run) and checks the rules of `docs/logs/README.md`
  (`python3 -I tools/logs-index/logs_index.py --check`; the script's docstring says what fails and what only warns).
- `common`: shared pieces of the harnesses (the mutation executor).
- [Windows build, deploy and profiles](./windows/README.md) (`vibeden.ps1`).

The sections below are inherited from Eden and not maintained here.

## Third-Party

- [CPMUtil Scripts](./cpm)

## Binaries

- `maxwell-spirv`: Converts Maxwell shaders (dumped from `.ash` files) into SPIR-V code (emitted into STDOUT).
- `maxwell-disas`: Dumb raw Maxwell disassembler.
- `maxwell-ir`: Dump generated IR of Maxwell shaders.

## Scripts

- `generate_converters.py`: Generates converters for given formats of textures (C++ helper).
- `svc_generator.py`: Generates the files `src/core/hle/kernel/svc.cpp` and `src/core/hle/kernel/svc.h` based off prototypes.
- `shellcheck.sh`: Ensure POSIX compliance (and syntax sanity) for all tools in this directory and subdirectories.
- `llvmpipe-run.sh`: Sets environment variables needed to run any command (or Eden) with llvmpipe.
- `optimize-assets.sh`: Optimizes PNG assets with OptiPng.
- `update-cpm.sh`: Updates CPM.cmake to the latest version.
- `update-icons.sh`: Rebuild all icons (macOS, Windows, bitmaps) based on the master SVG file (`dist/dev.eden_emu.eden.svg`)
    * Also optimizes the master SVG
    * Requires: `png2icns` (libicns), ImageMagick, [`svgo`](https://github.com/svg/svgo)
- `dtrace-tool.sh`
- `lanczos-gen.pl`: Generates constants for the Lanczos filter.
- `clang-format.sh`: Runs `clang-format` on the entire codebase.
    * Requires: clang
- `find-unused-strings.sh`: Find any unused strings in the Android app (XML -> Kotlin).
- `cpp-lint.sh`: Homemade dumb C++ linter.
- `fuzzsettings.cpp`: Fuzz settings files.

## Android

It's recommended to run these scripts after almost any Android change, as they are relatively fast and important both for APK bloat and CI.

- `unused-strings.sh`: Finds unused strings in `strings.xml` files.
- `stale-translations.sh`: Finds translated strings that aren't present in the source `strings.xml` file.

## Translations

- [Translation Scripts](./translations)
