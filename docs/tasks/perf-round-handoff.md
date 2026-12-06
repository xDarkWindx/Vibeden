# Handoff da Rodada de Otimização — Vibeden (Ocarina & Fire Emblem)

Arquivo de passagem entre sessões (`AGENTS.md` §10; apagar com `git rm` ao encerrar a rodada).
Atualizado: 2026-12-06 · Alvo: Windows MSVC x64, Ryzen 7 5700X (8C/16T Zen 3), RTX 5060 Ti 16 GB.
Metas: **FE ≥ 40 FPS** (atingida e consolidada: **`41,55 FPS`**, `1% low 33,8 FPS`, `0` quedas >40 ms), **Ocarina ≥ 50 FPS** (atual parado na sacada: **`39,0–40,5 FPS`**, `>40 ms 0/min`, `1% low 30,2–31,6 FPS`, `back busy/draw 8,94–9,14 µs`, VRAM estável em `5,0–5,3 GiB`), mantendo **100% de fidelidade visual** (`scene.png`, `scene_pan1.png`, `scene_pan2.png`) e **zero `if` por jogo** (`AGENTS.md` §4).

---

## 1. Estado Atual do Repositório, Deploy e Testes

- **Branch:** `dev` (sincronizada `--ff-only` com `perf_round_handoff_wave5a` em `1883812e`; implantada como `E:\EmuRoms\Emuladores\Vibeden\vibeden.exe`).
- **Verificação limpa no HEAD (`1883812e`):**
  - Catch2 Windows (`vibeden.ps1 tests`): **207/207 test cases, 7.647/7.647 assertions (100% verde)**.
  - `code_index.py --check`: **0 problemas** (`634` arquivos nossos, `684` caminhos).
  - `docs_check.py --commits d45aa989..HEAD`: **0 problemas** em todos os commits da Wave 5.
  - `src/video_core/texture_cache/texture_cache.h`: CRLF preservado (`5.140` CRLF, `0` LF-only).
- **Commits desta sessão na `dev` (`d45aa989..1883812e`, todos compilados/validados visualmente):**
  - `8611571f` — **Wave 5A:** timer Windows `CREATE_WAITABLE_TIMER_HIGH_RESOLUTION` + spin `EXP75` (`core_timing.{h,cpp}`, `k_hardware_timer.cpp`, `windows/timer_resolution.{h,cpp}`), `DeferFragmentBarrier` (`vk_scheduler.{h,cpp}`, `vk_rasterizer.cpp`, `vk_graphics_pipeline.{h,cpp}`), `EXP112` read-run 256 KiB (`buffer_cache.h`), skip em `Puller::Acquire` quando syncpoint pronto (`puller.cpp`).
  - `5e422092` — Handoff inicial da rodada.
  - `1627fb65` — **Wave 5B:** espera direcionada de fence por `commit_seq` (`WaitForFenceSeq`, `EDEN_QUERY_TARGETED_WAIT=1`, `query_cache.h`, `fence_manager.h`, `vk_rasterizer.cpp`). Zerou `Forced fence wait tail` (`40/s → 0/s`) e cortou espera de query em `-1,46 ms/fr`.
  - `90891fe1` — **Wave 5C:** `WaitForCommittedSeqOnly` sem park (`parked_r=0`, `E waited for R (memory flush)` `-88%`), `EDEN_QUERY_ONLY_FLUSH=1`, `MustFlushRegion` rápido, `EXP121` GC assíncrono de `TextureCache` (`EDEN_TC_ASYNC_GC=1`), `AsyncImageFreeQueue` (`EDEN_ASYNC_IMAGE_FREE=1`, `vk_texture_cache.{h,cpp}`). Subiu FE `1% low` de `21,8 → 33,9 FPS`.
  - `f2bb9f06` — **Wave 5D:** mitigação geral de churn de render targets (`EXP43`/`EXP56`/`EXP64`/`EXP68`, `EDEN_TC_RT_CHURN=1`, `texture_cache{,_base}.h`): cortou VRAM `bad-overlap` do Ocarina pela metade, envios de imagem `-70%`, criação/deleção `-45%/-58%`, `[ImagePool]` hit rate `33,6% → 44,6%`.
  - `75b476fc` — **Wave 5E:** reverteu `RingCapacity` `1024 → 256`, adicionou `EXP52`/`EXP54` (skip de pipeline key + colapso de topologia EDS1+2) e `EXP85` filtro sticky GPU-written em `BufferCache::WriteMemory` + `InlineSkip` inicial.
  - `14257668` — **Wave 5F (guiada por WPR `wave5e-oot-wpr.etl`):**
    - `core_timing.cpp`: cache único de `std::getenv("EDEN_HOST_TIMING_CPU")` fora do loop de `HostTiming` (eliminou `17,81%` / `1.303` amostras WPR em `ucrtbase!common_getenv_nolock` + trava global UCRT).
    - `vk_rasterizer.cpp`: `InlineSkip` lock-free usando `session_page_ledger.LiveImages()` + `Pending()` (`LedgerImage`) em `TryQuietInlineWrite` (`EDEN_INLINE_SKIP_CACHES=1`).
    - `buffer_cache/{binding_memo.h,buffer_cache_base.h,buffer_cache.h}`: `SingleSegMemoEntry` com `binding_epoch` + `BufferId`; `DisableGraphicsUniformBuffer` preserva `uniform_bind_memo`.
    - `render_view.h` + `vk_graphics_pipeline.cpp`: `HandleCapture::FlushStreamHits` em lote `thread_local` (1024 hits + destrutor); removidos `HandleSnapEpoch` redundante e promote-toward-front em `handle_snap_cache`.
    - `texture_cache/{image_base.h,texture_cache.h}`: `ImageBase::collect_cooldown_frame` (120 quadros) — derrubou `async_gc dropped` no FE de `3.438 → 44` (`-98,7%`).
  - `8d9afb25` — **Wave 5G:** eliminou ~`1,4M/s` `LOCK XADD` e *false sharing* E↔R (`alignas(64)` separando `posted`/`flushes_held` + `AddSingleWriter` com delta `Take()`) em `CheckCounters` (`render_view.h`), `GeometryBindingMemo::Counters` (`geometry_binding_memo.h`), `uniform_memo_hits/misses` (`back_thread_stats.{h,cpp}`), guardas `BackStats::Enabled()` e `posted_queries.HasPending` exato no `InlineSkip`.
  - `90b61737` — **Wave 5H:** elevou `pending_quiet_uniform_writes` `64 → 256` (`buffer_cache_base.h`) e converteu 8 contadores quentes de `NativeStorageBindingAt` (~`1,16M/s` `LOCK XADD`) para `AddSingleWriter`.
  - `175fbb38` — **Limpeza:** removeu logs diagnósticos temporários (`[ForcedWaitCaller]`, `[QuerySyncDiag]` + `steady_clock::now()`, `[MemFlushCatchUp]`, `[QuerySyncSeq]`, `[WfiDiag]`, `[InlineSkip] hits`) e sonda morta `EDEN_WFI_ELIDE_REDUNDANT`; moveu resumo `[TextureChurn]` para `~TextureCache()`; restaurou `uniform_bind_memo` 1-way.
  - `d5bb4af9` — Indexou `spin_recursive_mutex.h` e `vk_side_queue.{h,cpp}` em `docs/code-index.md`.
  - `014db4de` + `f4f5f7b9` — Atualizou expectativas Catch2 (`policy.cpp`, `download_lots.cpp`, `read_trap_pages.cpp` + normalização CRLF no leitor de contratos) → **207/207 verde**.
  - `1883812e` — Removeu o ramo `locked-clean` do `InlineSkip` (verificado em A/B: pulava `BufferCache::InlineMemory` / `vkCmdUpdateBuffer` em páginas `SessionGpuWrittenPages`, forçando reinvalidação diferida de buffers e custando `-1,32 FPS` / `+2,0 ms GPUBack` no Ocarina), mantendo o ramo *lock-free* que entrega `+1,42 FPS` no FE.
- **Arquivos pré-existentes no working tree de `E:\GitRepos\Vibeden` (NÃO reverter nem commitar sem pedido):**
  - Modificados: `src/video_core/fence_manager.h`, `src/video_core/renderer_vulkan/vk_present_manager.cpp` (`#include "video_core/gpu_thread_placement.h"`).
  - Untracked: `build-step.sh`, `tools/windows/README vibeden.md`, `tools/windows/clang-build.txt`, `tools/windows/vibeden.recent.txt`.

---

## 2. Evolução de Desempenho Medida (GPU ociosa, `medio`)

| Marco | Ocarina (sacada parado, pré-pan) | Ocarina `busy/draw` | Ocarina `>40 ms` / `1% low` | FE (praça parado) | FE `busy/draw` | FE `>40 ms` / `1% low` |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Âncora `docs/status.md` (05/12) | `35,2 FPS` (`28,4 ms`) | `9,90 µs` | `0/min` / `27,0 FPS` | `32,2 FPS` (`31,0 ms`) | `6,50 µs` | `0/min` / `23,3 FPS` |
| Baseline sessão `619ab398` | `35,90 FPS` (`27,8 ms`) | — | — | `33,38 FPS` (`29,9 ms`) | — | — |
| Wave 4F-v2 `d45aa989` | `38,5–40,3 FPS` (`24,8–26,0 ms`) | `9,73 µs` | `42/min` / `14,4–33,2 FPS` | `41,3–41,6 FPS` (`24,0 ms`) | — | `1 pico >100 ms` / `24,0–33,1 FPS` |
| Wave 5C `90891fe1` | `39,56 FPS` (`25,3 ms`, med `25,0`) | `9,10 µs` | `0/min` / `31,6 FPS` | `40,60 FPS` (`24,6 ms`) | `6,02 µs` | `0/min` / `33,9 FPS` |
| **Wave 5H final `1883812e` (`medio`)** | **`39,0–39,9 FPS`** (med `24,8–25,4 ms`) | **`8,94–9,14 µs`** | **`0/min` / `30,2–31,6 FPS`** | **`41,55 FPS`** (med **`23,7 ms`**, p95 `26,9 ms`) | **`5,67 µs`** | **`0/min` / `33,8 FPS`** |

Notas de medida (`AGENTS.md` §5.5):
- **FE (`193243_Main_medio_d5bb4af.txt`, idêntico a `1883812e` no caminho lock-free):** `41,55 FPS`, `back busy/draw` caiu `6,02 → 5,67 µs` (`-5,8%`), `lock wait span on R` caiu `16,2% → 10,9%` (`-33%`), `async_gc dropped` caiu `3.438 → 44` (`-98,7%`), `0/min >40 ms`, `1% low 33,8 FPS`.
- **Ocarina (variação entre execuções ~0,9 FPS com GPU ociosa):** `wave5final-oot-noinline` (`193619`) marcou **`39,90 FPS`, `8,94 µs/draw`, `1% low 31,6 FPS`, VRAM `5.058 MiB`** (`early copies 91,6 MiB/s`, `guest reads that flushed 60/s`); `wave5final2-oot` (`194336`, `1883812e`) marcou **`38,99 FPS`, `9,14 µs/draw`, `1% low 30,2 FPS`, `>40 ms 0/min`, VRAM `5.280 MiB`** (`early copies 194,0 MiB/s`, `guest reads that flushed 119/s`).
- **Atenção à carga de fundo da GPU no host:** sempre conferir `nvidia-smi --query-gpu=utilization.gpu,clocks.gr,power.draw,pstate --format=csv` antes de medir (com ~30% de carga desktop/browser em `P0`, Ocarina cai para ~25–26 FPS e FE para ~33 FPS).

---

## 3. Novos Becos sem Saída da Wave 5 (NÃO Repetir)

| Experimento | Resultado medido | Motivo / Destino |
| --- | --- | --- |
| `RingCapacity = 1024` (Wave 5D) | Piorou Ocarina (`GPUBack +1,7 ms/fr`) e FE (`40,6 → 39,0 FPS`) | Pressão de cache L3 no Zen 3; revertido para `256` em `75b476fc`. |
| `uniform_bind_memo` 4-way (Wave 5F) | ~80% de misses em UBOs alocados em ring buffer no Ocarina | Revertido para 1-way em `175fbb38` (mantendo preservação em `DisableGraphicsUniformBuffer`). |
| `InlineSkip` ramo `locked-clean` em páginas `SessionGpuWrittenPages` (Wave 5H) | Regrediu Ocarina **`-1,32 FPS`**, `GPUBack +2,0 ms/fr`, `front +1,6 ms`, `render +1,3 ms`, `worker +1,3 ms` | Bypassava `BufferCache::InlineMemory` (`vkCmdUpdateBuffer` in-place) e forçava `AccumulateInvalidation` diferida. Removido em `1883812e`; mantido apenas o caminho *lock-free* (ganho de `+1,42 FPS` no FE). |
| `EDEN_POLICY=query_copy_wait=last` no Ocarina | `39,95` vs `39,6 FPS` (ruído) | Mantido `query_copy_wait=auto`. |
| `EDEN_WFI_ELIDE_REDUNDANT` | Sonda removida sem ganho | Removido em `175fbb38`. |
| `EDEN_GPU_PIN_MODE=1` | Regrediu `-2,05 FPS` no Ocarina | Mantido `gpu_thread_placement=pin` original. |

*(Consultar também `docs/status.md` §4 e a lista da Wave 1b–4F: `EDEN_FLUSH_DRAWS=4096`, `posted_fence=post + download_lots=positional`, `render_marks=ledger + posted_dispatch=on`, `posted_blit=proven`, `macro_query_reads=stale`, `gpu_thread_placement=off`.)*

---

## 4. Próximos Candidatos Priorizados (Rumo a ≥ 50 FPS no Ocarina)

1. **Investigar o swing de `102 MiB/s` de `early copies` e `+331 ms/s` de `guest reads that flushed` no Ocarina (descoberta nova da Wave 5H):**
   - Entre duas execuções limpas (`193619` vs `194336`), `early copies` saltou de `91,6 → 194,0 MiB/s`, `guest reads that flushed` dobrou (`60/s → 119/s`, `281 → 612 ms/s`), e `Read landing` subiu `12,2 → 19,1 ms/s`, explicando quase 1 FPS inteiro de variação!
   - **A/B imediato (sem recompilar):** testar `EDEN_READ_RUN_KB=64` e `EDEN_READ_RUN_KB=0` (comparar com `256` da Wave 5A) para checar se `EXP112` está copiando runs adjacentes grandes demais no `trap-early`, e perfilar quem gera os `194 MiB/s` de `early copies`.
2. **Novo perfil WPR limpo no `1883812e` (com GPU ociosa e sem os `17,8%` de `ucrtbase!getenv` nem os `2,5M/s` de `LOCK XADD`):**
   - Agora que o `HostTiming` e os contadores atômicos saíram do topo, um novo WPR (`bench_run.py oot wave6-wpr --wpr ...`) vai mostrar os verdadeiros gargalos restantes de `GPUBack` (`18,7–19,7 ms/fr`) e `CPUCore_0` (`game = 91–94%`, `23,3–23,6 ms/fr`).
3. **`CPUCore_0` (`game = 23,3–23,6 ms/fr`, ~91–94% do quadro) + latência de devolução de present:**
   - Investigar `graphics_supervisor.cpp:988` (`m_release_poll` em loop fixo de `1 ms` em vez de sinalizar na conclusão do syncpoint/compositor) e conferir se `CPUCore_0` está em busy-wait esperando buffer de present ou readbacks (`guest reads that flushed 281–612 ms/s`!).
   - Comparar `fritchii-v65` `src/dynarmic/backend/x64/emit_x64_vector.cpp` e `load_store_atomic.cpp` para ganhos reais no JIT A64→x64.
4. **`GPUBack` (`18,7 ms/fr` → meta `< 14 ms/fr`) e `Split front` (`7,0–7,4 ms/fr` em drenos):**
   - `stage buffers` (`9,8–10,0%`) + `buffers` (`7,6%`) + `capture handles` (`3,9–4,2%`) + `post entry` (`3,9–4,0%`) somam ~26% do tempo de parede de E.
   - `Split drains`: `semaphore acquire` (`222–231 ms/s`) + `list cut` (`204–212 ms/s`) + `native acquire` (`55–68 ms/s`) ainda seguram `GPU Front` (`27–29%`).
   - Avaliar `EXP118` (delta draw path), `EXP119` (report runs para `~92k/s` occlusion reports), `EXP124` (compute macro inline upload batching) e `EXP39` (batch publish no `BackLoopImpl` para reduzir `50k/s` `back idle`).
5. **FE (`41,55 FPS`, `lock wait span on R = 10,9%`):**
   - O FE já superou a meta com folga (`41,55 FPS`, `1% low 33,8 FPS`, `0` quedas >40 ms), mas ainda tem `10,9%` de `lock wait span on R` — vale um WPR rápido do FE se formos buscar 45+ FPS nele também.

---

## 5. Referências e Armadilhas Rápidas

- **Build + deploy:** `& "E:\GitRepos\Vibeden\tools\windows\vibeden.ps1" build; if ($LASTEXITCODE -eq 0) { & "E:\GitRepos\Vibeden\tools\windows\vibeden.ps1" deploy }` (com `BypassSandbox: true`).
- **Testes Catch2:** `& "E:\GitRepos\Vibeden\tools\windows\vibeden.ps1" tests` (`BypassSandbox: true`).
- **Benchmark + pan + WPR:** `python "C:\Users\leand\.gemini\antigravity\brain\6c7756fd-2888-448c-b804-c3926cbd2f22\scratch\bench_run.py" {oot,fe} <tag> [--window 32] [--wpr <out.etl>] [--no-pan] [--profile "medio KEY=VAL ..."]` (`BypassSandbox: true`; passar `EDEN_*` sempre dentro de `--profile`, nunca via `--env`, porque `vibeden.ps1 run` limpa o ambiente).
- **Refs em scratch:** `fritchii-v65` (`61fa4fdda8`) e `fefw-17616` (`de6c900998`) em `C:\Users\leand\.gemini\antigravity\brain\6c7756fd-2888-448c-b804-c3926cbd2f22\scratch\refs\`.
- **Regras invariantes:** zero `if` por jogo (`AGENTS.md` §4); preservar CRLF (`texture_cache.h`); sem `slots`/`signals`/`emit` em headers alcançáveis de `src/yuzu`; conferir `nvidia-smi` antes de medir; verificar `scene.png`, `scene_pan1.png`, `scene_pan2.png` ao fim de cada lote; apagar este arquivo com `git rm` ao encerrar a rodada.
