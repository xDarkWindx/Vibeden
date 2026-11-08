# Lot 3 validation — 2026-11-07

Base: `8d951bd`. Delivery 7.7: `a625ee8`. Delivery A2.1: `6394ceb`.
Reapplied with explicit user authorization onto `f5af291` (three concurrent documentation commits).
The code/test trees are identical to the originally validated `71dfe70` / `a597fef`; only ancestry
and the final handoff changed. The earlier remote handoff of unfinished lot 3 is superseded here.
Implementation notes and Windows gates: `gpu-contract-inventory.md` 7.7.2 and
`implementation-plan-audit.md` A2.2. These are localized changes, still awaiting independent review
and the user's build. No game ran in the cloud.

## Environment and commands

GCC 14.2.0; official Catch2 3.7.1 amalgamated source/header from
`https://raw.githubusercontent.com/catchorg/Catch2/v3.7.1/extras/`.
The first FrameStats build failed for missing Catch2: **0 cases executed**.
Global `apt-get update/install` was unavailable (read-only filesystem / permission denied,
including the escalated retry). No automatic approval review rejection was reported.
Dependencies were built/extracted under `work/deps`, without changing the system:
Catch2 (`g++ -std=c++20 -O2 -pthread`, archive linked by the scripts), official Debian
`libboost1.83-dev_1.83.0-4.2_amd64.deb` and `libfmt-dev_10.1.1+ds1-4_amd64.deb`.
`CPLUS_INCLUDE_PATH` and `LIBRARY_PATH` selected these local dependencies.
The Catch2 include wrapper includes its unmodified official amalgamated header; there are no fake
assertions or replacement production implementations. As with a packaged Catch2 library, its
library object is not sanitizer-instrumented; the test/production headers are.

Commands, all through `sh`, with their default counts:

- `tools/frame-stats-harness/run.sh`, once after 7.7 and once after A2.1.
- `tools/gpu-contract-harness/run.sh` (2000/200, sanitizer builds 200/20).
- `tools/list-diag-harness/run.sh` (3000 notices, sanitizers 600).
- `tools/upload-reorder-harness/run.sh` (300 iterations).
- `LIST_DIAG_FORCE_MUTANT=coverage` and `=open` on the resulting `ldh`, default grain,
  with no policy/merge override.

## Counts read from each execution

All completed harness scripts exited 0; no sanitizer reports. The three known `[!shouldfail]`
diagnostic cases remain intact. Their expected assertion failures are not regressions.

| Harness / delivery | Build / order / grain | Cases | Assertions or model runs |
| --- | --- | ---: | ---: |
| FrameStats after 7.7 | O2 | 31 | 301 |
| FrameStats after 7.7 | TSan | 31 | 301 |
| FrameStats after 7.7 | ASan+UBSan | 31 | 301 |
| FrameStats after A2.1 | O2 | 33 | 327 |
| FrameStats after A2.1 | TSan | 33 | 327 |
| FrameStats after A2.1 | ASan+UBSan | 33 | 327 |
| Contracts | O2, 2000 random + 4 × 200 forced | 29 | 487200 runs |
| Contracts | TSan, 200 random + 4 × 20 forced | 29 | 48720 runs |
| Contracts | ASan+UBSan, 200 random + 4 × 20 forced | 29 | 48720 runs |
| Diagnostic | O2, declared, 4 B | 135 | 816390 |
| Diagnostic | O2, declared, 64 B | 135 | 816390 |
| Diagnostic | TSan, declared, 4 B | 135 | 816390 |
| Diagnostic | TSan, declared, 64 B | 135 | 816390 |
| Diagnostic | ASan+UBSan, declared, 4 B | 135 | 817107 |
| Diagnostic | ASan+UBSan, declared, 64 B | 135 | 817107 |
| Diagnostic | O2, random seed 11, 4 B | 135 | 816390 |
| Diagnostic | O2, random seed 11, 64 B | 135 | 816390 |
| Diagnostic | O2, random seed 12, 4 B | 135 | 816390 |
| Diagnostic | O2, random seed 12, 64 B | 135 | 816390 |
| Uploads | O2, declared seed 1 | 87 | 6131 |
| Uploads | O2, random seed 11 | 87 | 6231 |
| Uploads | O2, random seed 12 | 87 | 6188 |
| Uploads | ASan+UBSan, declared seed 1 | 87 | 6131 |
| Uploads | ASan+UBSan, random seed 11 | 87 | 6231 |
| Uploads | ASan+UBSan, random seed 12 | 87 | 6188 |

Every diagnostic run: **132 passed, 3 failed as expected**, exit 0. ASan diagnostic assertion
counts differ because the concurrency test observes more intervals; the case count is unchanged.
Every contract build: **174 rows** = 29 cases × 3 rules × 2 host modes; each row runs 5 schedules.
Known negative/control cases met their declared expectations, not an assertion that those modeled
contracts are fixed by this lot. Uploads: no `[!shouldfail]` case.

The new FrameStats-included tests directly cover the real download recipe and outcomes classifier/
formatter. The old contract model, diagnostic and upload suites are regression checks; none compiles
or simulates all Vulkan cache call sites. Policy/usage benchmark and upload mutant script were not
rerun: this lot does not change policy resolution, usage tracking or upload reordering.

## Temporary mutations, compiled and undone

| Mutation | Cases run | Normal assertion failures | Controls |
| --- | ---: | --- | --- |
| Remove `InvalidateStaging` from `ReadDownload` | 2 | Both download cases fail REQUIRE: stale byte 0 instead of 42; async invalidation flag false. 2 assertions, exit 42 | Before/after: 2 cases, 6 assertions, exit 0 |
| Swap `DrawTranslating` and `DrawNoPipeline` buckets | 2 | Classifier case fails 2 CHECKs; report case passes. Exit 42 | Before/after: 2 cases, 26 assertions, exit 0 |
| Swap no-pipeline/configure rates in the actual formatter | 2 | Report case fails 1 CHECK; classifier case passes. Exit 42 | Before/after: same 2 cases / 26 assertions |
| Diagnostic built-in `coverage` | 135 | 6 cases, 29 assertions fail normally; 3 expected-failure cases also remain. Exit 42 | Full unmutated harness above |
| Diagnostic built-in `open` | 135 | 4 cases, 11 assertions fail normally; 3 expected-failure cases also remain. Exit 42 | Full unmutated harness above |

The diagnostic built-ins are environment-controlled, not source mutations. The new source mutations
were restored with `finally`; the control binaries were rebuilt, not reused after a failed compile.
Neither an exception, a crash nor a compile failure was counted as a killed mutant.

## Compile and measurement limits

The cloud did **not compile the emulator translation units** named in AGENTS.md 6:
`src/core/memory.cpp`, `src/core/core.cpp`, `src/video_core/gpu.cpp`, `vk_*`,
templates in `src/video_core/buffer_cache/buffer_cache.h`, `src/video_core/back_thread_stats.cpp`,
`src/video_core/list_diag.cpp`, `src/video_core/frame_stats_session.cpp`.
Additionally, this lot's `texture_cache.h` templates and the OpenGL `gl_texture_cache.h` integration
were not compiled. The touched Vulkan units are `vk_staging_buffer_pool.cpp`, `vk_texture_cache.cpp`,
`vk_query_cache.cpp`, `vk_pipeline_cache.cpp`, `vk_rasterizer.cpp` and their headers.
This means **unbuilt here**, not a claim of a compiler error in those files. The Windows/MSVC build
is their first compilation for this lot; the cloud only compiles the shared pure helpers in tests.

Pending on Windows: FE/Pokopia real logs with `download staging: host-coherent=...` and `Work outcomes`,
whole-counter bucket sum versus attempts, the pool search measurements including deferred downloads,
and FE A/B triage for cost. The synthetic lookup measurement and its noise/rate projection are in
7.7.2; they are explicitly not an FE measurement. No performance conclusion was drawn from the model.

Checked by exact text comparison: the legacy `Back thread:` LOG_INFO statement is identical to
`8d951bd`. The failure/flag files `dma_pusher.cpp`, `gpu_split.cpp` and allocation preferences in
`vulkan_memory_allocator.cpp` have no diff. CRLF is preserved in `texture_cache.h`.

## Nota posterior (2026-11-08)

A busca no vetor do pool, os contadores `download_search_*` e o `throw` de `NotFound` descritos aqui foram
substituídos pelo descritor imutável de `gpu-contract-inventory.md` 7.7.6. Contagens e mutações desse retorno estão
lá; as deste arquivo continuam como registro do estado de `a625ee8`.

## B2 do 7.7.7: executor dos mutantes do descritor (2026-11-08, base `7f0b023`)

`staging-invalidate-mutants.sh` aceitava qualquer retorno não zero < 128 com resumo de casos falhos, então um caso
que só lançava exceção contava como derrubada. Agora o runner (`staging-invalidate-mutants.py`) usa o classificador
XML da L4, **extraído** para `tools/common/catch2_executor.py` (+ `catch2_executor_controls.cpp`, movido de
`tools/policy-harness/`); `mutants.py` da L4 o importa e não tem mais cópia. Cada caso `[invalidate]` roda sozinho;
só falha normal de `CHECK`/`REQUIRE` derruba. Sinal, exceção, `FAIL`, seleção vazia, relatório ilegível, listagem vazia
e falha de ferramenta saem com código 2, sem linha de conclusão. O script `.py` de mutação foi absorvido pelo runner.

Catch2 3.4.0, GCC 14.2.0 (protocolo de saída `count`, calibrado por 1 e 2 asserções falsas; os protocolos `fixed42` e
status fatal do Windows são exercitados sinteticamente).
- **Controles do executor:** 10/10 classificados como esperado (passa; `CHECK`, `REQUIRE` e dois `CHECK` falsos = derrubada;
  sinal sem asserção, `CHECK` falso seguido de sinal, exceção, sem asserção, seleção vazia e binário ausente = erro).
- **Controle sem mutação:** 0/12 casos falham.
- **Sete mutações** (cada caso sozinho, 12 por mutação): search-pool **1**, ignore-absolute-offset **5**,
  no-clamp-to-object **2**, no-atom-rounding **3**, whole-block-size **5**, absent-as-coherent **2**, ignore-vkresult **2**,
  todas por asserção; mesmas contagens da rodada anterior. Saída 0, "7 applied, compiled and killed".
- **Controle negativo do runner:** o mesmo runner apontado (em cópia fora da árvore) para um TU com um caso que passa e
  um que só lança `runtime_error`: "EXECUTOR ERROR: ... Exception ... not an assertion failure", saída **2** (o script
  antigo dava 0 e sete "killed").
- **Harness da L4 depois da extração:** `sh tools/policy-harness/mutants.sh`: 10 controles, baseline 0/40, **35/35 mutações**
  derrubadas, **182** combinações, listas idênticas a `history/coder-l4-mutants.md`, saída 0.
- `sh tools/frame-stats-harness/run.sh` inalterado: 45 casos / 4390 asserções por build.

Produção e casos de teste não mudaram. B1 não foi tocado.
