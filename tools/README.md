# Tools

Tools for Eden and other subprojects. When adding new scripts please use `#!/bin/sh -e` or `#!/usr/bin/env <interpreter>` (for `.py`, `.rb`, or `.perl`). Keep scripts POSIX compliant (i.e not require hard `bash` to run, just plain old `sh`).

## Vibeden: cloud verification

The rules are in [AGENTS.md](../AGENTS.md), section 6; the commands and expected results are in the tables at the end of
this section (they lived in AGENTS.md 6 until 2026-11-14). Every harness builds the **real** production
headers or sources named in its `run.sh` header against small stand-ins, with Catch2; read the case count of each run.

- Recurring harnesses: `list-diag-harness`, `frame-stats-harness`, `gpu-contract-harness`, `policy-harness`,
  `native-shader-harness`, `native-hmma-harness`, `upload-reorder-harness`, `usage-tracker-bench` (microbenchmark).
  `frame-stats-harness` also has `setting.sh` and `setting-mutants.py`: the FrameStats window option from the real
  `common/settings.h` and `settings.cpp` to the session's window (fetches the fmt 10 headers once), and
  `compaction-mutants.sh`: the compaction plan of the disk pipeline cache file (`video_core/pipeline_cache_compaction.h`,
  `docs/speed-round.md` V7.2), and `geometry-binding-memo-mutants.py`: the geometry memos of BC-G1 (`video_core/buffer_cache/geometry_binding_memo.h`), and `qmd-read-mutants.py`: the reads and counters of the `qmd_read` experiment QR-1 (always `inline` since E1-B) (`video_core/qmd_read.h`), and `inline-upload-runs-mutants.py`: the two decisions, page test, counters and line of the `inline_upload_runs` experiment (`video_core/inline_upload_runs.h`, `docs/draw-path-plan.md` 32.199), and `e2-samples-budget-mutants.py`: the charge, R's bit and the recharge switch of the `e2_samples_budget` experiment (`video_core/e2_samples_budget.h`) and the E2-2b recharge, seal rule and seals line of the samples budget (`video_core/render_view.h`), against `src/tests/video_core/e2_samples_budget.cpp` (`docs/critical-path-study.md` 10.45), and `contiguous-run-mutants.sh`: the `DeviceContiguousSize` run memo
  (`video_core/contiguous_run_cache.h`, `docs/speed-round.md` V8.3), and `draw-path-mutants.sh`: the accumulators and lines
  of the draw path measure (`video_core/draw_path_stats.h`, `docs/speed-round.md` V10.3), and `draw-sides-mutants.sh`: the sides tracker of a draw and its line (`video_core/draw_sides.h`, `docs/draw-path-plan.md` 24), and `draw-split-mutants.sh`: the descriptor queue ranges and the dirty flag overlay of a split draw (`video_core/draw_split.h`, `docs/draw-path-plan.md` 24.3), and `macro-read-mutants.sh`: the simulation of the macro memory reads and its line
  (`video_core/macro_read_sim.h`, `docs/draw-path-plan.md` 14.1), and `macro-read-md-mutants.sh`: the MD mechanism and the Tracker
  (`video_core/macro_read_md.h`, `macro_read_sim.h`, `docs/draw-path-plan.md` 14.3), and `gpu-wait-mutants.sh`: the GPU wait counters and their line
  (`video_core/gpu_wait_origins.h`, `docs/draw-path-plan.md` 13). `unified-memory-mutants.sh`: the UM-1 eligibility decision, its page table and its line
  (`video_core/unified_memory_eligibility.h`, `docs/unified-memory-plan.md` 4.2). `native-shader-harness/ir_suite.sh` with `NATIVE_IR_VIDEO_ENV=1` also links
  `video_core/shader_environment.cpp`, for the cases that write and read that file (`[pipeline-cache-file]`).
- Per-item harnesses: `query-segments-harness`, `query-publication-harness`, `storage-cache-harness`,
  `command-list-harness`, `memory-tracker-harness`, `address-arbiter-harness`, `nx2-audio-harness`, `audio-sink-harness`, `hwacod-harness`, `sparse-vector-harness`,
  `native-av1-harness`, `native-video-name-harness`, `native-interpolation-harness`, `qmd-harness`,
  `clear-cover-harness`, `bc-encoder-harness` (`gpu.sh` and `mutants.py`; real ASTC/BC shaders on Vulkan),
  `upload-staging-harness` (`run.sh` and `mutants.py`; the upload staging guard against the real Vulkan pool reuse logic),
  `gpu-timestamp-harness` (`run.sh` and `mutants.py`; the native GPU report timestamp of P-1),
  `register-write-harness` (`run.sh` and `mutants.py`; the repeated register write table of D3),
  `gpu-written-lists-harness` (`run.sh`, `mutants.py` and `hooks_mutants.py`; the pure headers of the GPU-written command lists, stage 1, and the real CPU write hooks of `buffer_cache.h` extracted by `extract_hooks.py`, 15.36),
  `back-stats-harness` (`run.sh` and `mutants.py`; the real `back_thread_stats.cpp` `Report` and `BeginSession` with the log captured: two sessions, the drain of the first report of a session, Stats-B1; the levels of the report, `docs/back-thread-split-plan.md` 3.29: the real parser, the lines of each level, the eight alarms, the header and the announcement, and one basic report read by `tools/perf-report`; the cost of each level, `docs/back-thread-split-plan.md` 3.38: the gates of
  the header, the short form of an alarm below its level, the `Threads:` line, the policy lines; fetches the fmt 10 headers
  once),
  `cq-harness` (`run.sh` and `mutants.py`; the hot path items of `docs/perf-ledger.md` 9.2: CQ4's page map and CQ5's method class table; C-2's front instance loop tracker, `docs/ocarina-walk-design.md` 38; the deferred clear of the descriptor table and the reverse index of the image views, V2.1 of `docs/speed-round.md`; the TIC entry reading the texture cache and a posted dispatch share, DC3-F1 of `docs/critical-path-study.md` 10.171; `fmt.sh` fetches the fmt 12 headers once),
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
- `qt-check`: clang++ (or g++) `-fsyntax-only` of the Qt frontend (`src/yuzu`), which `msvc-check` skips; with clang++ it also fails on MSVC's shadowing and unused-lambda-capture errors (`qt-check/README.md`).
- Investigation tools, not harnesses: `native-lowering-diff`, `native-s7-probe`, `native-texture-handle-probe` (S13). `native-lowering-diff/proof.sh` (S16.7, S16-D1): a digest of the complete `LoweredProgram` of every native program of the dump in 12 modes, written to a file and compared with a baseline (the proof of a pure move in the lowering). `proof.sh` refuses (exit 2, no digest file written or replaced) a failing `hash`, an empty or partial output, a program without every mode of `hash --modes` exactly once, a bad baseline (S16.48, S16-B1), and a digest file that is the same file as the baseline by path, normalized path, symbolic link or hard link (S16.51, S16-B2; the new digests are also compared with the baseline before they are published); `native-lowering-diff/proof_tests.sh` drives the real `proof.sh` with a substitute `CXX` that installs a scripted `hash` (20 cases: the four same-file refusals, a separate-files case that checks the baseline stays untouched, success, failure after partial or complete output, empty output, missing, repeated and unknown modes, partial, empty, different and equal baselines; pass a mutated copy of `proof.sh` from the same folder as the argument to run a mutation). `native-lowering-diff/modes.sh` (S15.22): `hash.cpp -DLEGACY_WORDS` (lowered words of every program, this tree against another) and `cfg_cmp.cpp` (per-thread CFG and words, token mode against the forced no-op mode of the barriers; an observation of the corpus, not a proof). `native-lowering-diff/shadow_parity.sh` (S16.22): passada de paridade de sombra, onde o nosso lowering deixa um registrador nativo da própria reserva passar sem a cópia de sombra, observado no resultado real, contra a tabela de operandos da referência (`fritchii-v5.8.4`) com a nossa fronteira de reserva; `corpus.h` é o leitor dos programas que `drv.cpp`, `hash.cpp`, `scratch_check.cpp`, `probe_corpus.h` e ela compartilham. `native-lowering-diff/leak_check.sh <dir> [modes] [<tree>]` (S16.28, guard 2 of S16.20.2): the leak verifier, independent of the lowering's operand declaration and of the reference's table: each candidate 8-bit field (16 to 88) of every distinct accepted instruction replaced by two registers of the program's reserve, the program lowered again and the instruction's Maxwell words decoded with the collision checker's table; an operand that follows the substitution, neither shadowed nor refused, is a leak, reported by opcode; `leak_tests.sh` runs it over the programs a test file's cases lower (captured through `leak_capture.h`). `native-lowering-diff/scratch_check.cpp` (S16.2, S16-D2): the test-only scratch collision checker (`src/tests/video_core/native_lowering/scratch_collision.h`) over every native program of the dump, as the emulator lowers it (spills and geometry off and on); one line per collision and the totals. `native-lowering-diff/bitprobe.sh <dump> [samples per opcode, 30] [mode, s1g1b1]` (S16.9 M4 to M6, S16.12; run C's scratch probe): per opcode the lowering accepts, up to N distinct encodings; each bit 12..104 flipped alone and the program lowered again, classified ignored (complete `LoweredProgram` equal), refused or decoded; per opcode, the always and sometimes ignored bits, the ignored bits the ISA table names and the decoded bits it does not know (limits in the `.cpp` header: a sample, one bit at a time, the mode given, the register-pressure prescan reads register fields of every form). `native-lowering-diff/isa_bits.sh <dump> [modes, s1g1b1,s1g1bN]`: over every instruction of the dump (and only the lowered extent of the accepted programs), the opcodes without a row in `ampere_isa_table.h` and the instructions with a bit the row does not explain (`FirstUnknownBit`), with counts per title; and, exhaustive over the distinct encodings of the accepted programs, every SET bit 12..104 whose clearing leaves the result equal (the converse of the probe: which ignored bits the dump really uses). Both count distinct programs (`probe_corpus.h`: content and base address). Os dumps de entrada ficam como zip em `native-lowering-diff/corpus/` (descompacte fora do repositório antes de rodar).
- `native-ir-diff` (investigation tool, not a harness; S15.71 test 2): `run.sh <dump dir> <reference src>` translates the
  same dumped programs (`.ash` with `.env`) with our shader_recompiler and a reference fork's (Fritchii
  `fritchii-v5.8.4` API), normalizes the IR and groups where it differs, marking the known form-only differences;
  descriptors compared too. A difference it lists is read on both sides before it is called a value difference.
- `diagsession-json`: converts a Visual Studio CPU profile (`.diagsession`) into a compact JSON for diagnosis
  (`diagsession-json/README.md`); a diagnosis tool, not a harness.
- `etl-ledger/etl_ledger.py`: who waits for whom, from the context switches of a Windows kernel ETL capture: time on
  the CPU and waits by waker for the GPU threads, and what the front did while the back waited
  (`docs/critical-path-study.md` 8.1); a diagnosis tool, not a harness, with no test.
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
- `stats-sites`: the guard of `docs/back-thread-split-plan.md` 3.38: `enabled-sites.tsv` lists the statistics sites that
  still run at every level (`BackStats::Enabled()` and the one-argument timers), each with its reason;
  `python3 -I tools/stats-sites/stats_sites.py --check` fails on a site outside it (or a row whose site is gone), `--write`
  keeps the reasons and marks new rows `?`. Tests: `python3 -I tools/stats-sites/test_stats_sites.py`. Run it on every
  delivery that touches a statistics probe.
- `code-index`: checks that `docs/code-index.md` lists every file of ours (SPDX "Vibeden contributors") in `src/` and
  `tools/` and nothing that is gone (`--check`); `--skeleton` prints the missing rows.
- `theme-art/emuamp.py`: draws the PNGs of the EmuAmp theme package (`dist/themes/emuamp/art/`, 9-slice frames at 1x
  and @2x, glyphs, LEDs, `slices.json` with the cut margins; Pillow only, byte-identical on every run, `--preview FILE` for a
  1280x720 layout mock); fonts of the package: `dist/themes/emuamp/fonts/SOURCES.md`.
- `logs-index`: generates `docs/logs/INDEX.md` (one row per kept run) and checks the rules of `docs/logs/README.md`
  (`python3 -I tools/logs-index/logs_index.py --check`; the script's docstring says what fails and what only warns).
- `docs-check`: keeps the project docs small and findable (AGENTS.md 10): size and line budgets (`budgets.tsv`), every
  project doc listed in `docs/README.md`, every doc and section label cited by `src/` and `tools/` still found
  (`python3 -I tools/docs-check/docs_check.py --check`); `archive` moves sections to the doc's record, text unchanged;
  `--commits <base>..<head>` checks the commit message limits of AGENTS.md 3. Tests:
  `python3 -I tools/docs-check/test_docs_check.py`.
- `common`: shared pieces of the harnesses (the mutation executor). A test case that runs past `MUTANT_CASE_TIMEOUT_S` (default 120 s) is killed and reported as hung, an executor error: a mutation that turns a wait into an endless one no longer hangs the round.
- [Windows build, deploy and profiles](./windows/README.md) (`vibeden.ps1`).

### Cloud environment (from AGENTS.md 6)

- Rode os harnesses que cobrem o código tocado e leia a contagem de casos de cada execução, não só a linha final.
  Zero casos nunca conta como rodada; SIGSEGV num caso que alcança código não ligado nunca conta como verde.
- Toda entrega que toca `shader_recompiler/` roda `fingerprint.sh check`. Quem muda a saída da tradução sobe a
  revisão devida e regenera a impressão digital no mesmo commit (`fingerprint.sh write`; quem muda o zip de dumps
  também). **O cache de shaders em disco guarda o programa depois do lowering:** mudou o lowering ou o sentido do
  registro, `RECORD_REVISION` (apaga os caches); só a tradução a partir dele, `TRANSLATION_REVISION`
  (`shader_recompiler/translation_revision.h`; na dúvida, a primeira); só um backend, o `CACHE_VERSION_BASE` dele.
- `sh tools/msvc-check/run.sh <base>` sobre toda entrega de código: 0 achados.
- `sh tools/qt-check/run.sh <base>` sobre toda entrega que toca `src/yuzu/` (`<base>` é o commit de partida da entrega; `--all` quando muda um header comum): 0 `fail`.
  Precisa de `apt-get install -y qt6-base-dev qt6-base-dev-tools qt6-charts-dev libsimpleini-dev nlohmann-json3-dev libssl-dev libboost-dev`.
- **Mudança de padrão** (o modo padrão de uma política, ou o que um relatório imprime) roda o `back-stats-harness`, que afirma a tabela do relatório; mudança em header que a nuvem não compila (templates do `buffer_cache.h`, `vk_*`) pede o build do Windows antes do item seguinte (AUD-D6, `docs/draw-path-plan.md` 32.52).
- Os casos `[!shouldfail]` documentam defeitos conhecidos: não os apague.
- Harness novo entra na tabela de `tools/README.md` e em `docs/code-index.md` no commit que o cria.
- Dependências numa sessão nova: `apt-get install -y catch2 libboost-dev libfmt-dev` (mais `libvulkan-dev` para o
  `query-segments-harness`). Sistema só de leitura: monte numa pasta local (`docs/history/coder-lot3-validation.md`).
- Não compilam na nuvem (ffmpeg, Vulkan, MSVC): `core/memory.cpp`, `core/core.cpp`, `video_core/gpu.cpp`, `vk_*`,
  templates do `buffer_cache.h`, `back_thread_stats.cpp`, `list_diag.cpp`, `frame_stats_session.cpp`. Liste-os na
  entrega, com os que o `msvc-check` marcar `not checked`: o build do usuário é a primeira compilação deles.

### Harness tables: commands and expected results

| Ferramenta | Comando | Esperado |
| --- | --- | --- |
| Biblioteca Qt | `sh tools/qt-library-harness/run.sh` (Qt 6 Widgets, DBus e Test de desenvolvimento, C++23, Boost, fmt 10 ou mais e SimpleIni; `CXX` é um comando só, use um script para pôr `-I` do fmt) | Qt offscreen com varredura sintética; precisa também de `nlohmann/json` (`JSON_INCLUDE`). Exercita os hosts de tema (`theme.cpp`: registro de comandos, `BuildHost`, troca atômica, ícones, cores do Clássico, migração do `theme` antigo e o `AppearancePicker` de Configurar → UI) e o ID do item sob o menu nos dois modos de boot, a tela Adicionar pasta nas vistas planas e o diálogo de Propriedades sem loader ou ícone de controle, e `vibeden --validate-theme` (`validate_cli.cpp`: códigos de saída 0/1/2, formato da linha, ID embutido), e a camada de overlay (`overlay.cpp`: linhas e duas colunas, posição pela âncora, blocos ocultos e posições do jogador, `OverlayView` e o cache estático, os cinco embutidos e a linha do overlay no `AppearancePicker`). Prévia na nuvem (8.6, 8.14), desligada por padrão: com `THEME_PREVIEW_DIR=<pasta>` a rodada a 100% grava, de um pacote de `dist/themes/` (`THEME_PREVIEW_PACKAGE=<id>`, padrão `emuamp`), `<id>-idle-*.png` (foco num jogo com arte), `<id>-bare-*.png` (foco num jogo só com ícone), `<id>-<variante>-*.png` (cada variante da biblioteca) e, se a interface tem `gameSurface`, `<id>-running-*.png` (sem vaga de overlay, também `<id>-overlay.png`, o overlay flutuante sozinho) (1280×720 e 1920×1080, `QWidget::grab()` da composição, oito jogos com arte parcial; no `running`, um widget cinza no lugar do jogo e o status alimentado à mão). `THEME_PREVIEW_ICON_SIZE=<n>` põe o tamanho do ícone dos jogos (64 por padrão; os cartões do carrossel e da grade herdam dele); não é teste. |
| Manifestos de tema Qt | `sh tools/theme-manifest-harness/run.sh` (C++20 e nlohmann/json 3.11.3, header único) | Resolução de variantes, larguras, componentes e diagnósticos do formato; `schema_check` exige `description` e `examples` em todo campo do schema e que `dist/themes/THEMES.md` nomeie os valores do schema; os três blocos JSON do `THEMES.md` passam pelo leitor real; confere os conjuntos de ícones contra os `.qrc` de `dist/qt_themes` e que nenhuma folha antiga resta. Use `JSON_INCLUDE` para a raiz de headers. |
| Diagnóstico e gerenciador | `sh tools/list-diag-harness/run.sh` (precisa de `catch2`, `libboost-dev`, `libfmt-dev`) | `-O2`, TSan e ASan+UBSan, cada um sem a variável (grão padrão, 4 B) e com `EDEN_DIRTY_GRAIN=64`, mais o `-O2` em ordem aleatória; saída 0 |
| Mutantes do diagnóstico | `LIST_DIAG_FORCE_MUTANT=coverage` e `=open` no binário `-O2` (`$LIST_DIAG_OUT/ldh`) | os dois derrubam casos |
| FrameStats | `sh tools/frame-stats-harness/run.sh`; `sh tools/frame-stats-harness/work-mutants.sh` (D2 de `ocarina-walk-design.md` 12) | três builds passam; cada mutação de `work-mutants` derruba casos por asserção |
| Contratos | `sh tools/gpu-contract-harness/run.sh` | modelo; vários minutos |
| Rastreador de uso | `sh tools/usage-tracker-bench/run.sh` | microbenchmark |
| Políticas (L4) | `sh tools/policy-harness/run.sh`; `sh tools/policy-harness/mutants.sh` (precisa de `catch2`, Python 3) | `-O2` e ASan+UBSan, ordem declarada e sementes 11 e 12, mais os processos isolados de `scenarios.py`; mutações: cada uma derruba casos por **falha de asserção**, controle sem mutação 0; saída 0. Roda também os casos puros de `diag_skip.h` (o que cada modo de `diag_skip` remove; não cobre o rasterizador) e de `renderer_vulkan/compute_write_order.h` (`src/tests/video_core/compute_write_order.cpp`, S16.44; não cobre a gravação no rasterizador nem no scheduler) |
| Impressão digital da tradução | `NATIVE_MESH_SIRIT=<sirit v1.0.5> sh tools/native-shader-harness/fingerprint.sh check` (o que o `ir_suite.sh` e o `native-mesh-harness` pedem) | `OK` com o digest dos módulos e o do lowering; saída 1 lista os programas cuja saída mudou sem a revisão certa subir: lowering de um programa nativo do zip sem `RECORD_REVISION`, módulo ou linha do relatório sem `TRANSLATION_REVISION` (ou a base de um backend); `STALE` (2) pede `write` quando o zip ou os fatos mudaram; saída 3 é rodada inválida (sinal, totais, seleção vazia, rodada incompleta), nunca referência; ~1 min depois do primeiro build. **Toda entrega que toca `shader_recompiler/` roda o `check`** (`architecture-plan.md` 12.6.1 e 12.6.14, `speed-round.md` V7.2) |
| Tradutor nativo, lowering puro | `sh tools/native-shader-harness/run.sh`; `mutants.sh` (Catch2, Python 3) | casos `[red-type]` de `native_shader.cpp` contra o `lower_to_maxwell.h` real |
| Tradutor nativo, IR | `sh tools/native-shader-harness/ir_suite.sh '<filtro Catch2>'` | rode só os casos da área, caso a caso contra a base; o `log_stub.cpp` é um stub: o logger descarta e as estatísticas da thread de trás ficam desligadas; o `Settings` é o `common/settings.cpp` real (desde `ab07f18`); o backend SPIR-V entra só com `NATIVE_IR_BACKEND_OBJ` (os objetos do `native-mesh-harness`); caso que alcança outro código não ligado dá SIGSEGV e nunca conta como verde |
| HMMA compacto, backend SPIR-V | `tools/native-hmma-harness/README.md` (precisa do Sirit) | valor das instruções emitidas em 32 lanes e medida de tamanho |
| Build MSVC, aproximação | `sh tools/msvc-check/run.sh <base>` (clang, Python 3; `apt-get install -y libboost-dev catch2`; para os `vk_*`, também `libx11-dev libavcodec-dev libavutil-dev libswscale-dev libavfilter-dev`) | linha final com verificados, parciais, não verificados e achados; 0 achados. Pega a maioria dos erros que só o MSVC dava (`tools/msvc-check/README.md`: mapa, calibração, o que não vê) |
| Qt frontend, compilação | `sh tools/qt-check/run.sh [<base>] [--all] [-- arquivos]` (g++ 13, Qt 6 de desenvolvimento, curl, Python 3; pacotes em "Cloud environment") | uma linha `ok`/`fail` por arquivo e a linha final; saída 0 só com tudo `ok`; 2 se faltar pacote ou falhar o download. Compila `src/yuzu/main_window.cpp`, `theme/` e `game/` (`--all`: os 119 de `src/yuzu`) com Qt 6.4.2 e clang++ (ou g++), só sintaxe mais os erros C4456-C4459 e C5233 do MSVC com clang++: não vê `_WIN32`, nem os outros avisos do MSVC (`tools/qt-check/README.md`: o que não prova) |
| Reordenação de uploads (T4.2, T4.3) | `sh tools/upload-reorder-harness/run.sh` (precisa de `catch2`); `sh tools/upload-reorder-harness/mutants.sh` | `-O2` e ASan+UBSan, em ordem declarada e aleatória (sementes 11 e 12); nenhum caso tem `[!shouldfail]` desde o T4.3 (o `run.sh` diz "none"); `mutants.sh`: cada mutação derruba casos, o controle sem mutação não derruba nenhum; saída 0 |

Harnesses de um item só (rode quando a entrega tocar o código coberto; contagens no relato do item):

| Harness (`tools/...`) | Cobre | Item |
| --- | --- | --- |
| `query-segments-harness` (`run.sh`, `gpu.sh`, `mutants.py`), `query-publication-harness` (`run.sh`, `fence.sh`, `mutants.py`) | segmentos de oclusão, publicação de queries e o `fence_manager.h` real; os casos `[q1b1]` (Q1-B1) leem o texto de `query_cache.h` e `vk_rasterizer.cpp` (nenhum harness os compila), e `mutants.py` os aponta a cópias mutadas por `VIBEDEN_QUERY_CACHE_SOURCE` e `VIBEDEN_VK_RASTERIZER_SOURCE` | `gpu-contract-inventory.md` 7.5 |
| `storage-cache-harness` | binding de storage por ponteiro nativo e a máscara de 128 bits dos storage buffers de compute (`buffer_cache/compute_storage_mask.h`, 7.9.50); os sinais de saúde dos ramos de falha de storage (R5, `architecture-plan.md` 12.6.6). Os casos puros de `video_core/health.h` rodam por `NATIVE_IR_TEST=health.cpp sh tools/native-shader-harness/ir_suite.sh '[health]'` | 7.9 |
| `command-list-harness` | diagnóstico `EDEN_LIST_DIAG=cmd` (A3/A4) | `gpu-produced-data-plan.md` 13 |
| `memory-tracker-harness` | `memory_tracker_base.h` e `word_manager.h` reais | `test-suite-health.md` |
| `address-arbiter-harness` | K1: helpers e wrappers de SVC da arbitragem | `ocarina-plan.md` O1 |
| `nx2-audio-harness` (`run.sh`, `lifecycle.sh`) | áudio do Switch 2: anel do `audsmx:u` e ciclo de vida | `ocarina-plan.md` O1c |
| `audio-sink-harness` | `CircularBufferSinkInfo::CleanUp` | `game-notes.md` G1.1 |
| `sparse-vector-harness` (`run.sh`, `MUTANTS=1`) | regiões do tratador de falhas e `ZeroRegion` do `SparseLargeVector` | `game-notes.md` G1 |
| `hwacod-harness` (`run.sh`, `mutants.py`) | `hwopus` 100: verificação do pedido, estado do lote e decodificador Opus em lote (precisa de `libopus-dev` e do fmt do `ir_suite.sh`) | `game-notes.md` G4 |
| `native-av1-harness`, `native-video-name-harness` | adaptador AV1; nome do codec no `Configure` | `video-plan.md` O1g e V1 |
| `native-interpolation-harness` | emissão SPIR-V do `GetAttribute` (IPA) | `native-shader-gaps.md` S10 |
| `qmd-harness` (`run.sh`, `mutants.sh`) | casos do escalonador de QMD nativo (G3 do T1) | `test-suite-health.md` T1.5 |
| `clear-cover-harness` (`run.sh`, `mutants.sh`) | cabeçalhos puros de 7.10: `texture_cache/clear_cover.h` (o clear cobre a imagem; faixa contida) e `texture_cache/discarded_ranges.h` (conjunto de intervalos dos descartes, função de cobertura, consulta da cópia publicada); e `texture_cache/alias_cover.h` (D1: a cópia de alias que escreve a imagem inteira e os tamanhos recriados, só estatística); não cobre a fiação no cache, nos rasterizadores nem nos leitores | `gpu-contract-inventory.md` 7.10; `ocarina-walk-design.md` 9.2 |
| `bc-encoder-harness` (`gpu.sh`, `mutants.py`) | shaders reais ASTC→RGBA8→BC1/BC3 na GPU, oráculo BC e layout `bc_transcode.h`; não cobre reserva, pool, cópia para a imagem BC nem scheduler de produção | `gpu-contract-inventory.md` 7.11 |
| `gpu-timestamp-harness` (`run.sh`, `mutants.py`) | P-1: `video_core/gpu_timestamp.h` real (fórmula do timestamp de report e regra de sessão); não cobre a fiação no `GPU::Impl` nem a política (essa é do `policy-harness`) | `ocarina-walk-design.md` 9.1 |
| `overlay-figures-harness` (`run.sh`, `mutants.py`, `thread_mutants.py`) | Overlay-B1: `common/overlay_figures.h` real (`FrameSample`, `FrameCapture`: um quadro por amostra, limite, perdas); as linhas de thread: `common/thread_budget_view.h` e `common/thread_budget.{h,cpp}` reais (`-O2`, ASan+UBSan e TSan; no Linux, threads reais que queimam, dormem, giram entre as bordas e renascem; dois leitores com janelas próprias e a linha `Threads:` do relatório, `back-thread-split-plan.md` 3.38); não cobre o overlay, a janela principal nem as bordas de giro nos laços das threads da GPU | `performance-roadmap.md` 7.1 |
| `back-stats-harness` (`run.sh`, `mutants.py`) | Stats-B1: o `Report` e o `BeginSession` reais de `video_core/back_thread_stats.cpp` (o `.cpp` é incluído no teste, com o log capturado): duas partidas no mesmo processo, o esvaziamento do primeiro relatório de cada partida e a primeira janela da segunda; os níveis do relatório: o analisador real (`video_core/back_stats_selection.h`), as linhas de cada nível e grupo, os oito alarmes, o cabeçalho, o anúncio e a linha de erro, um relatório básico lido pelo `perf_report.py` (precisa de `python3`), e a linha `Guest callbacks by core` com as notas dos callbacks (19.1); o custo por nível (3.38): os portões do cabeçalho (`SpanProbes`, `LockProbes`, `GuestCallbackProbes`, `PrepareEndStamp`), a linha que não sai sem formatar nem tomar, a forma curta de um alarme abaixo do nível, a linha `Threads:` e o pedido das bordas de giro, o censo só com a linha, as linhas de política (num processo filho com `EDEN_POLICY`); não cobre os chamadores (o que cada sítio pergunta: `tools/stats-sites`), as outras threads que escrevem em `shared` nem a fiação da linha `[Mesh] ... program` em `vk_pipeline_cache.cpp` | `back-thread-split-plan.md` 3.25, 3.26, 3.29, 3.31 e 3.38 |
| `gpu-written-lists-harness` (`run.sh`, `mutants.py`, `hooks_mutants.py`) | etapa 1 das command lists escritas pela GPU: `video_core/gpu_written_pages.h` real (bits por página de 4 KiB, bordas de palavra, fim do espaço, `Clear`, memo de faixas) e `video_core/gpu_written_list.h` real (pedaços por página e composição contra um oráculo que guarda o valor da GPU por byte) e `video_core/buffer_cache/gpu_written_registry.h` real (bits e proveniência pela marca, páginas de lista, reuso da CPU; com o `Common::RangeSet` real; as sequências de 15.21, 15.24 e CL-D6 com o `PlanNativeStorageUse` real; a retirada pela escrita da CPU aplicada, 15.36) e `video_core/buffer_cache/list_page_copies.h` real (cópias de produtor das páginas de lista, LW-2 passo a, 32.42; mutantes `lpc-*`); `cache_hooks.cpp`: os corpos reais de `WriteMemory`, `CachedWriteMemory`, `OnCPUWrite`, `NoteCpuWriteApplied`, `RegisterGpuWrittenListPages`, `ReadGpuWrittenList`, `FindBuffer`, `SynchronizeBufferWrites` e `WriteSyncWaits` (B2-B2, `critical-path-study.md` 10.135) e `DMAClear`/`DMACopy` com as partes de dispositivo (B2a, 10.138) copiados de `buffer_cache.h`, e a ordem do `RasterizerVulkan::ReadGpuWrittenList` (15.44) e o lambda `run` do `AccelerateBufferOp` (B2a: remapeamento depois da última checagem; 4 mutantes `b2a-*`) copiados de `vk_rasterizer.cpp`, e os blocos do aviso de escrita do download de buffer de `texture_cache.h` e do `remap_const` de `maxwell_dma.cpp` (BC3-B7, 32.109), por `extract_hooks.py`, num cache substituto, com o `GPUDirtyMemoryManager` real (`Collect`, `Gather`) nos grãos 4 e 64, e o litmus de LW-B1 com duas threads (o `fetch_or` do recheck, `critical-path-study.md` 10.65.1 peça 2, 10.86); não cobre o resto da fiação no cache de buffers (`NoteGpuWrite`, `ReadGpuWrittenList`), os outros wrappers do rasterizador, o `InvalidateGPUCache` real (substituto: reúne e aplica como `OnCachedWrites`), a união por página do `gpu.cpp`, o split nem o `DmaPusher` | `gpu-produced-data-plan.md` 15.13, 15.15, 15.36 e 15.44 |
| `register-write-harness` (`run.sh`, `mutants.py`) | D3: `video_core/register_write_stats.h` real (tabela dos métodos que repetem o valor do registrador, só estatística); não cobre a contagem em `Maxwell3D::ProcessDirtyRegisters` nem a origem da escrita | `ocarina-walk-design.md` 9.3 |
| `pipeline-key-harness` (`run.sh`, `mutants.py`) | `renderer_vulkan/pipeline_key_registers.h` real contra o `Maxwell3D::Regs` real: cada método listado liga o flag, os que a chave não lê ficam fora (baixa o fmt 10 uma vez); não cobre `Fill` na `StateTracker` nem a comparação em `CurrentGraphicsPipeline` (o auto-teste em execução cobre) | `draw-path-plan.md` 18.2, 18.4 |
| `native-mesh-harness` (`run.sh`, `mutants.py`; precisa do Sirit v1.0.5) | B4 passo 5: emissão SPIR-V de task e mesh com o backend real (`native_mesh.cpp`): epílogos, terminador, poda P1, P2/P3, `PerPrimitiveEXT` do fragmento; `spirv-val --target-env vulkan1.3`; P6 (`p6_words.cpp`, com `NATIVE_MESH_BASE`): vértice, geometria e fragmento iguais palavra a palavra ao commit base. Programas montados no IR, não os do jogo | `native-shader-gaps.md` S15.44 e S15.48 |
| `mesh-state-harness` (`run.sh`, `mutants.py`) | B4 passos 6 a 8: `video_core/mesh_state.h` real (hash, cópia, decisão de releitura do cabeçalho), `video_core/mesh_draw.h` (recusas de pipeline e de draw de task/mesh contra os limites do dispositivo) e `video_core/mesh_stats.h` (a linha `[Mesh]`); não cobre a fiação no `ShaderCache`, no cache de pipelines nem no rasterizador | `native-shader-gaps.md` S15.44 |
| `cq-harness` (`run.sh`, `mutants.py`) | itens do caminho quente de `docs/perf-ledger.md` 9.2: CQ4, `common/page_filtered_range_set.h` real com o `range_sets.inc` real (oráculo diferencial contra o `RangeSet` puro, mapa exato por página, consultas à árvore num `Subtract` enorme e esparso); CQ5, `video_core/engines/front_method_class.h` real contra os `switch` congelados, para todo método abaixo de `NUM_REGS`; MD-0, `video_core/engines/front_sim_note.h` real: o que a frente anota de cada método 3D executável (precisa de `curl` para os cabeçalhos do fmt 12, ou da pasta do `msvc-check`); C-2, `video_core/engines/front_instance_loop.h` real contra uma réplica da trás (modos do gerenciador de draws, sink de métodos, sombra), em fluxos aleatórios com e sem as escritas que a frente pula; não cobre a fiação no cache de buffers (`IsRegionGpuModified` e os escritores de `gpu_modified_ranges`) nem no `FrontWrite` (o teste de C-2 replica as chamadas da frente ao rastreador); DC3-F1, `video_core/texture_cache/image_info.h` real: cabeçalho de vista e endereço da imagem de uma entrada TIC (não o `ImageInfo` nem o tamanho, que pedem `image_info.cpp` e `util.cpp`: caso de `image_overlap.cpp`, só no `tests.exe`) | `perf-ledger.md` 9.2; `ocarina-walk-design.md` 38; `critical-path-study.md` 10.171 |
| `wall-clock-harness` (`run.sh`, `mutants.sh`; precisa de `catch2`, x86-64) | 19.1: `common/cpu_features.cpp`, `common/x64/rdtsc.cpp` e `steady_clock.cpp` reais: `WallClock::GetGuestCNTPCT` (`rdtsc` sem `lfence`) fica entre duas leituras `GetCNTPCT` com cerca, na mesma escala e origem, e não anda para trás numa thread; `-O2` e ASan+UBSan; mutações: escala, fator, origem e `RDTSC()`; não cobre `CoreTiming::GetGuestClockTicks` (o caso de `core_timing.cpp` só roda no build integrado), a política (essa é do `policy-harness`) nem o JIT | `draw-path-plan.md` 19.1 |
| `metadata-scraper-harness` (`run.sh`, `mutants.py`; `catch2`, `nlohmann/json` em `JSON_INCLUDE`, headers do fmt) | 8.24: o núcleo real de `frontend_common/metadata_scraper/` (menos o transporte HTTPS) e o `common/stb.cpp` do build, sobre respostas gravadas em `fixtures/` (formato das documentações das APIs, não capturadas dos serviços) por um `Transport` e um `Clock` falsos: campos e arte dos dois serviços, nota, casamento, `--pick`, códigos de limite e cota, credencial ausente, nenhuma credencial na saída nem nos arquivos, corte da descrição a 16 KiB, gravação atômica, pausa de 1,2 s, imagem a 4096 px; `-O2` e ASan+UBSan, ordem aleatória. Precisa do fmt 10 do `theme-env.sh`: com o fmt 9 do sistema e o gcc 13.3, o `-Werror` cai num falso `array-bounds` dentro de `fmt/format.h`. `mutants.py [nome ...]`: cada mutação derruba casos, o controle nenhum. A leitura do `scraped/` pela cadeia 8.16 fica no `qt-library-harness`; não cobre o `https_transport.cpp` nem o `main.cpp` | `desenho-tecnico-ui-temas.md` 8.24 e 8.25 |
| `upload-staging-harness` (`run.sh`, `mutants.py`) | 7.11-B4: a guarda `texture_cache/upload_staging.h` com a lógica real de reuso do `StagingBufferPool` do Vulkan (`Request`, `FreeDeferred`, `GetStagingBuffer`, `TryGetReservedBuffer`, `GetCache`, extraídos sem alteração) e relógio de ticks substituto; não cobre o `RefreshContents` real nem a GPU | `gpu-contract-inventory.md` 7.11 |

- Ferramenta de análise de rodada, que não é harness: `tools/perf-report` (números de `docs/perf-ledger.md`; seção 7).
- Índice e verificador do código nosso, que não é harness: `tools/code-index` (confere `docs/code-index.md`; seção 2,
  "Índice do código sempre em dia").
- Índice e verificador dos logs guardados, que não é harness: `tools/logs-index` (gera `docs/logs/INDEX.md`; seção 2,
  "Histórico para voltar atrás").
- Ferramentas de investigação, que não são harness e não contam como rodada: `native-lowering-diff` (S8; `modes.sh` com `hash.cpp` e
  `cfg_cmp.cpp`, os dois modos de barreira do lowering, `docs/native-shader-gaps.md` S15.22; `shadow_parity.sh`, a
  proteção de registradores do lowering contra a tabela de operandos da referência, S16.22), `native-s7-probe`
  (S7; não vale como evidência sem reparo, `handoff-reviewer.md` 5), `native-texture-handle-probe` (S13 e S15.17: forma do
  handle de textura em buffer nos programas do zip).
- Harness novo entra numa das duas tabelas no commit que o cria, com uma linha em `tools/README.md`.
- Dependências dos harnesses numa sessão nova: `apt-get install -y catch2 libboost-dev libfmt-dev` (o Catch2 do apt
  serve; um harness que para em `catch2/catch_test_macros.hpp` só precisa disso). O `query-segments-harness` precisa também
  de `libvulkan-dev` (os cabeçalhos do Vulkan, desde 7.5.38). Instale antes de começar a entrega.
  Se o sistema for só de leitura, monte numa pasta local, como fez o lote 3 (`docs/history/coder-lot3-validation.md`:
  Catch2 amalgamado oficial e os `.deb` do Boost e do fmt extraídos); nunca conte zero casos como rodada.
- Leia a contagem de casos de cada execução, não só a linha final.
- Os casos `[!shouldfail]` documentam defeitos conhecidos (G a 64 B, residuais a 4 B). Não os apague. Cada um tem um caso
  irmão, sem a tag, que confere a montagem.
- Não compilam na nuvem (ffmpeg, Vulkan, MSVC): `core/memory.cpp`, `core/core.cpp`, `video_core/gpu.cpp`, `vk_*`,
  templates do `buffer_cache.h`, `back_thread_stats.cpp`, `list_diag.cpp`, `frame_stats_session.cpp`. Liste-os na entrega;
  o build do usuário é a primeira compilação deles. O `tools/msvc-check` analisa a sintaxe dos que conseguir (o
  `back_thread_stats.cpp` passa); os que ele marca `not checked` também vão na lista.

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
