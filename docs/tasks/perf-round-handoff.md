# Handoff da Rodada de Otimização — Vibeden (DK Bananza, Fire Emblem & Ocarina)

Arquivo de passagem entre sessões (`AGENTS.md` §10; apagar com `git rm` ao encerrar a rodada).
Atualizado: 2026-12-07 · Alvo: Windows MSVC x64, Ryzen 7 5700X (8C/16T Zen 3, 512 KiB L2/core), RTX 5060 Ti 16 GB.
Referências concorrentes (neste PC): **Fritchii v6.5 (Clang 22.1.8)** Ocarina **`53 FPS` (`19,2 ms`, low 47, VRAM 4,1 GB, Front/Back 17,0 ms, Game 12,5 ms)** · **FEFW v1.7.6.16** FE **`44 FPS` (`22,7 ms`)**.
Metas atuais: levar os **dois jogos mais lentos** (**DK Bananza** e **Fire Emblem**) rumo a **60 FPS (`~16,7 ms`)**, mantendo **100% fidelidade visual** (`scene`, `scene_pan1`, `scene_pan2`), **zero `if` por jogo** (`AGENTS.md` §4) e **zero regressão** no Ocarina.

---

## 1. Estado Atual Estável (Na `dev` e Implantado)

- **HEAD estável (Waves 1–7):** código do emulador em `b79ebac6` (`41a5b1ca..b79ebac6`, 7 waves) + atualização de testes Catch2 e este handoff.
- **Binários implantados:** `E:\EmuRoms\Emuladores\Vibeden\vibeden.exe` e `vibeden-cli.exe` (`b79ebac6b8`, 100% limpos).
- **Verificações verdes no HEAD:**
  - `vibeden.ps1 tests` (`[policy-pure]`) + `tools/policy-harness/scenarios.py` (L4): **213/213 test cases, 7.722/7.722 assertions PASS**, todos os cenários L4 PASS.
  - Suítes tocadas em `build-tests/bin/tests.exe` (`[render-view]`, `[render-thread]`, `[page-ledger]`, `[list-diag]`, `[gpu-written-pages]`, `[gpu-written-list]`, `[acquire-answer]`, `[buffer-commands]`, `[held-write-answer]`, `[ring-publish]`, `[ring-shortcuts]`, `[draw-shortcuts]`, `[front-qmd]`, `[query-segments]`, `[indirect_reset]`, `[session-lifecycle]`): **540+ test cases, 62M+ assertions PASS** (`0` falhas inesperadas; apenas os 3 `[!shouldfail]` intencionais de `list_diag.cpp`). *(Obs.: `[e2-samples-budget]` falha de forma pré-existente desde `d36def89` em `dev`, quando `Samples::MaxSlices` subiu `256 → 960`.)*
  - `code_index.py --check`: **0 problemas** (`637` arquivos, `687` caminhos).
  - `docs_check.py --commits origin/dev..HEAD`: **0 problemas** em todos os commits.
  - `texture_cache.h`: CRLF preservado (`5.150` CRLF, `0` LF-only).
  - Visual conferido (`scene.png`, `scene_pan1.png`, `scene_pan2.png`): **100% limpo nos 3 jogos** (DK Bananza, Fire Emblem e Ocarina), **`0`** violações de dono e de ciclo de sessão.
- **Entregas das Waves 1–7 (`41a5b1ca..b79ebac6`):**
  - **Wave 1 (`41a5b1ca`):** loteamento de `SnapshotGpuWrittenLists`, `UniformBindGlobalMemo` 16 KiB, `BindHostVertexBuffers` O(1), resumo 2-níveis em `GpuWrittenPages::Mark`, `memcpy` em `BufferCommands`.
  - **Wave 2 (`3f762a1d`):** `ConfigureEHalf<Spec>`, `WrittenMarkMemo`, `PrepareGroupedStorage` 2..4 writable, loteamento `InlineMemoryBatch`, `Ring` com head/tail em cache + `TryPushRelease`, `SubmitGate` `alignas(64)`, `SpinRecursiveMutex` inline (sem hop de DLL), remoção de `SCOPE_EXIT` em `WalkBlock`.
  - **Wave 3 (`77c0ca44`):** correção de colisão 16× no hash de `UniformPoolState::SetIndex`, hints L1D por `(stage,index)`, `UniformBindGlobalMemo` 32 KiB 2-way, varredura bitmask 32-bit de VB sujos, `MarkedRangeCache` 2-way + `PoolSet::FastTouchPair`, `UsageTracker` 2-slot, remoção de `SCOPE_EXIT` em `TryPostDraw`/`BackLoopImpl`.
  - **Wave 4 (`55fcfdf7`):** compactação de `ViewUpdate`/`PostedSlot` (ring ~6,5 MiB → ~350 KiB), `CaptureHandles` rápido, `RecentAcceleratedBlitCache` (16 entradas), `FastSingleDeviceAddress` + `HandleRasterizerWriteFast` + `CoreStoreMemo` + `DirtySpinLock` 4 B, padrão `diag_ceiling=early-no-flush`.
  - **Wave 5 (`2524207d`):** dispensa de `DrainBack` em `EqualLatched` nativo enquanto `!split.BackIdle()` (`40/s → 0/s` no DK) + caminho rápido `PacketKind::BufferOp` em `OnCachedWrites` (`116/s → 0/s` catch-ups no FE).
  - **Wave 6 (`35465807`):** `CompactUniformPoolPagesBase<2048>` reduzido `2,35 MiB → ~184 KiB` com `live_pages` denso (`Add` `1,0% → 0,0%`), `UniformPageBindMemo` 4 KiB L1D (`58,5% → 90,2%` DK), `IndexRangeMemo` 1 KiB L1D (`54,8% → 81,7%` DK), `WrittenMarkMemo` destravado sob `trap-early` (`MarkWrittenBuffer` `6,9% → <0,5%`), loop branchless em `RenderView::Pack`, `gather_epoch` par/ímpar + `CoreStoreMemo` 32-grãos + `HeldPageMemo` (`Write<u32>` no FE `6,3% → 4,0%`).
  - **Wave 7 (`b79ebac6`):** flush intermediário não-bloqueante em `MaybeSubmitAfterPlay` (`EDEN_MID_FLUSH_DRAWS`, padrão `384`, `>= 128` fora de RP; DK `S 1.655 → 968 µs`, `44,21 → 47,43 FPS`), skip de `IsMemoryDirty` antes de `ProcessGpuWrittenEntry`, saída O(1) em `ServeListPagesFromCopies` (`CopyCount() == 0`), `PageRangeMemo<64>` 2 KiB L1D para VB, dispatch inline em `GpuSplit::BackLoopImpl<0>` (`6,5% → 3,6%` no FE), cache de `NativeQmdScheduler*` em `KeplerCompute` (`FrontQmdOf` `3,2% → 0%` no FE).

---

## 2. Evolução Medida (GPU ociosa, `medio`)

| Marco | DK Bananza (caverna) | DK `busy/draw` · `>40 ms` · `1% low` | FE (praça) | FE `busy/draw` · `>40 ms` · `1% low` | Ocarina (sacada) | OoT `busy/draw` |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Base rodada (`c202e801`) | `33,78 FPS` | `—` | `43,3 FPS` | `4,91 µs` · `0/min` | `40,9–51,4 FPS` | `7,34 µs` |
| Wave 1 (`41a5b1ca`) | `40,03 FPS` | `—` | `—` | `—` | `—` | `—` |
| Wave 2 (`3f762a1d`) | `44,98 FPS` | `—` | `—` | `—` | `—` | `—` |
| Wave 3 (`77c0ca44`) | `44,28–44,87 FPS` | `—` | `43,84 FPS` | `—` | `49,79 FPS` *(picos `52`)* | `—` |
| Wave 4 (`55fcfdf7`) | `44,93 FPS` | `2,31 µs` | `47,48 FPS` *(host frio)* | `—` | `—` | `—` |
| Wave 5 (`2524207d`) | `45,88 FPS` | `—` | `44,16 FPS` | `+5,5 FPS 1% low` | `—` | `—` |
| Wave 6 (`35465807`) | `44,21 FPS` | `2,30–2,33 µs` | **`45,68 FPS`** | **`4,54 µs`** · **`0/min`** · `34,9` | `—` | `—` |
| **Wave 7 (`b79ebac6`)** | **`47,43 FPS`** *(janelas `46–49`)* | **`2,23 µs`** · **`0/min`** · **`38,5`** | `43,29 FPS` *(host +5% lento; `MID_FLUSH=0`: `43,35`)* | `4,61 µs` · `2/min` · `30,6` | **`48,35 FPS`** *(estab. `50–51`)* | **`6,77–7,15 µs`** |

*Nota de ruído (`AGENTS.md` §5.5):* o Windows roda no plano `Equilibrado` com desktop interativo; oscilações térmicas/de carga de host movem os 5 threads proporcionalmente em `~5%` (como na medição da Wave 7 no FE, onde `game` foi `18,2 → 19,2 ms`, `worker` `11,1 → 11,8 ms`, mas `back` ficou praticamente estável `16,8 → 16,9 ms` pelo ganho real do `BackLoopImpl` inline + cache QMD + memo VB). Sempre validar deltas com `draws/fr`, `back busy/draw`, `S`, `back idle` e A/B lado a lado.

---

## 3. O Que Foi Tentado Sem Resultado ou Regrediu (NÃO Repetir)

| Tentativa | Efeito medido | Motivo / Lição |
| --- | --- | --- |
| **`VolatilePages` (modos 1, 2 e modo 3 auto-ajustável; revertido na Wave 6)** | FE A/B lado a lado: `45,58` vs `45,68 FPS`, `1% low 32,6` vs `34,9`, `>40 ms 2/min` vs `0/min`, `back 4,74` vs `4,54 µs/draw` | Cópias redundantes de `UploadMemory` em SSBOs de compute (`+0,7 ms/fr` no `GPUBack`) superam a redução de `VirtualProtect`; `game` permaneceu em `18,2 ms`. |
| `list_cut_render_wait=mark,list_cut_target=writer` no DK | DK caiu `45,88 → 43,54 FPS` | Pior sobreposição nas leituras de listas escritas pela GPU. |
| SL-5 `IndexedDrawCall` no DK | DK caiu `-2,59 FPS` | `+465` draws que antes eram descartados passaram a entrar no caminho indireto. |
| `EDEN_IDLE_SPIN_US > 0` padrão ou `m_is_waiting` `seq_cst` | Regressão/contenção em 8C/16T | Manter `0 µs` como padrão. |
| `RingCapacity > 64` no split / `macro_on_back=off` / `macro_query_reads=stale` | Regressões de latência ou acurácia | Manter configuração atual. |
| **Wave 21B (`1740a0da`, revertida):** `UpdateMemo<4096>` + `UniformPoolState<4096, 16 MiB>` + `FlushProcessWriteBuffers` em `LandingWriteGate` | FE `back 4,91 → 5,22 µs/draw`, `game 18,7 → 19,3 ms` | **Estouro do L2 de 512 KiB do Zen 3** + IPI global em `FlushProcessWriteBuffers`. |
| `posted_blit=proven`, `uniform_keep_index=page`, `held_write_answer=registered`, `download_lots=positional`, `render_marks=ledger` | Regressões de `1,4–15 FPS` no FE | Manter `posted_blit=on`, `uniform_keep_index=sweep`, `held_write_answer=mirror`, `download_lots=direct`, `render_marks=sticky`. |
| `EDEN_FLUSH_DRAWS=4096` / `EDEN_DISPATCH_BARRIER=off` / `EDEN_WFI_LAZY` / `posted_dispatch=on` | Queda no OoT / sem ganho no FE / trava no OoT | Manter `NATIVE_FLUSH_DRAWS=128`, `posted_dispatch=off`. |

---

## 4. Armadilhas Confirmadas (Ler Antes de Mexer)

1. **Bug Ninja PT-BR (CRÍTICO):** `build\CMakeFiles\rules.ninja` tem `msvc_deps_prefix` com mojibake (`Observação: incluindo arquivo:`), então o Ninja **nunca rastreia edições em `.h`/`.inc`**! Sempre apagar os `.obj` afetados transitivamente ao editar ou reverter qualquer header (usar o grafo reverso de `#include`).
2. **Orçamento de cache L2 do Zen 3 (512 KiB/core):** `GPUBack` degrada rápido com tabelas grandes. Manter novos memos em `≤ 4–32 KiB` (L1D/L2) e provar queda em `back busy/draw`.
3. **Zero syscalls com IPI global no caminho quente:** nunca colocar `FlushProcessWriteBuffers()` nem `VirtualProtect()` no caminho por escrita.
4. **Ambiente Windows / repo:**
   - **Nunca tocar `E:\GitRepos\Vibeden`** (contém edições locais pré-existentes); trabalhar sempre em worktree limpa.
   - PowerShell 5.1: sem `&&`/`||` (usar `;` e `$LASTEXITCODE`), `python` (não `python3`), `git grep`.
   - Passar `EDEN_*` / `EDEN_POLICY` dentro de `--profile "medio KEY=VAL"` (nunca via env externo).
   - Preservar CRLF em `texture_cache.h`; sem `slots`/`signals`/`emit` em headers alcançáveis de `src/yuzu`; sem `static constexpr` em structs locais (MSVC C2246); sem `#ifdef` dentro de args de `LOG_INFO`.
   - `docs_check.py --check` tem 2 avisos pré-existentes fora do escopo (`AGENTS.md` 13 KiB e `tools/logs-index/test_logs_index.py:3`); rodar sempre `code_index.py --check` e `docs_check.py --commits origin/dev..HEAD` (`0` problemas).

---

## 5. Próximos Passos Priorizados — Wave 8+ (Rumo aos 60 FPS no DK e FE)

1. **DK Bananza (`47,43 → 55–60 FPS`, faltam `~4,3 ms/fr` = `back busy 17,1 ms` + `back idle 4,0 ms`):**
   - **Atacar `back idle 4,0 ms/fr` (meta `< 1,5 ms/fr`, potencial `+5–6 FPS`):**
     - A/B rápido de `EDEN_MID_FLUSH_DRAWS=128` e `64` (vs `384` e `0`) para ver se `S` cai de `968 µs` para `~350–450 µs`.
     - Disparar `scheduler.Flush()` imediato em `WaitForRenderAtDrain()` / `NoteListCut` antes de `InvalidateGPUCache` + `CollectReadCopies`, antecipando o envio da cauda de draws antes do `Finish()`.
     - Investigar por que `ProcessGpuWrittenEntry -> GpuSplit::Drain` ainda acha `GPUBack` com trabalho `78/95` vezes (`99 ms/s`) e por que `front slept 11,3x/drain` (`drain end to next publish 1346,5 µs`).
     - Atacar **`E waited for R: 47,1 ms/s` (`~1,0 ms/fr` direto no `GPUBack`)**: `run on E for samples room 225/s` (`lend draw 9,3 ms/s + parked 11,6 ms/s = 20,9 ms/s`) e `ring high-water 256/256` (`draw slot 12,3 ms/s`) + `dispatch compute 7,1 ms/s`. Avaliar capacidade de `SamplesPostBudget` e do ring de `RenderThread::Channel`.
   - **Atacar `GPUBack` ativo (`16,5 ms/fr`, `2,23 µs/draw`):**
     - Descobrir por que `UpdateVertexBufferFast` ainda tem **`155k/s` misses** no DK (`size >= 64_MiB` em limites VB Turing ou conflito em 64 slots diretos → 2-way 64-set = 4 KiB).
     - Enxugar `TryPostDraw` (`4,0%`) + `Channel::Push` (`1,3%`) + `RenderView::Pack` (`1,1%`) + `BindHostGraphicsUniformBuffers` (`2,8%` incl. `ReadBlockUnsafe`).
2. **Fire Emblem (`45,7 → 55–60 FPS`, gargalo #1 `CPUCore_0 18,2 ms/fr`):**
   - **Atacar `CPUCore_0` (`Write<u32>` `4,0%` inclusivo + `NtProtectVirtualMemory` `2,1%` + `Kernel::Svc` `25,5%`):**
     - Testar A/B de `EDEN_POLICY=held_write_grain=grain-64` (FE e DK, com conferência visual): amplia bloco do `CoreStoreMemo` de `128 B` para `2 KiB`, reduzindo drasticamente `CollectOne` e `LandingWriteGate`.
     - Otimizar `LandingWriteGate::BeginGuestWrite` (evitar `LOCK XCHG` quando não há landing ativo 99,995% do tempo) e `GPUDirtyMemoryManager::CollectOne` (`LOCK CMPXCHG` em slot de escritor único).
     - Reduzir chamadas a `NtProtectVirtualMemory` (`2,1%` `CPUCore_0` + `1,0%` `GPUBack`) sem inflar uploads de SSBO no `GPUBack`.
     - Perfilar overhead de `Kernel::Svc` (`WaitForAddress64`/`ArbitrateLock64`).
   - **Atenção ao passar de ~52 FPS no FE:** `GPURender` (`PushImageDescriptors` `9,4%`, `2,3 GiB/s` memcpy) e `VulkanWorker` (`ConfigureDraw` `30%`).
3. **Antes de promover ao `main`:** atualizar testes de `[e2-samples-budget]` (se promovido junto com `d36def89`), rodar A/B de `diag_ceiling` e `feedback_barrier` contra a âncora em todos os jogos de referência, validar modos `verify` (`EDEN_BACK_THREAD_STATS=...,verify`, `uniform_keep_reuse=pool-verify`) e medir `play` limpo nos 3 jogos.
