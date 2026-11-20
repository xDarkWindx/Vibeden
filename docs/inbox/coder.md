# Pedido em aberto ao codador

Implementar e verificar o **Lote 1 completo** (classe: contrato; desenho aprovado em `docs/draw-path-plan.md` **32.20** + fechamento de deltas **32.22** + parecer **32.23**, 0 `[B]`), em **5 commits compiláveis independentes** (um por item, nesta ordem):

1. **`C3-E1`** — Estender `acquire_answer=noted` para `AcquireEqual` + válvula de 1 ms em `OnPoll` (`src/video_core/engines/acquire_answer.h`, `src/video_core/engines/puller.cpp`, `src/core/policy_registry.h`, `docs/env-switches.md`):
   - **Atenção a `C3-E1-B1` (32.22):** em `AcquireEqual`, `in.published.found` **nunca** responde `MetByPublished` — retorna sempre `Answer::NotMet` (fresh drena e lê a memória; poll cai na válvula de 1 ms de `OnPoll`). Só `QueuedKind::Known` responde `MetByQueued`.
   - `C3-E1-D1`: separar `poll_waits`/`poll_valve`/`poll_idle` para `equal` vs `gequal` (ou deixar os contadores por op na linha `Acquire answer`, só com `BackStats::Enabled()`).
   - Testes em `src/tests/video_core/acquire_answer.cpp` (incluindo caso explícito `AcquireEqual` com `published.found && published.value == in.value` → `NotMet` + poll pela válvula) e mutante que derruba qualquer `MetByPublished` em `AcquireEqual`.

2. **`C3-E2`** — Anotar releases de inline QMD (`method == 0x107`) no Front (`src/video_core/native_qmd.h`, `src/video_core/engines/acquire_answer.h`, `src/video_core/memory_manager.{h,cpp}`, `src/video_core/gpu_split.h`, `src/video_core/engines/kepler_compute.{h,cpp}`, `src/core/policy_registry.h`, `docs/env-switches.md`):
   - `ExtractInlineQmdReleases` (puro em `native_qmd.h`), `QueuedKind::KnownAdd` + `ReleaseNotes::NoteAdd` (só `AcquireGequal`; drena com `QueuedUnknown` em `AcquireEqual`, sem base ou em overflow de `u32`), `MemoryManager::AddU32AtDevice`, `FrontSendInlineQmd` + `deferred_dep_addresses` + `bound_targets` via `split.Defer` antes de `0x107` (fechando `C3-B1` e `C3-B2`).
   - `C3-E2-D2`: declarar a suposição monotônica de `KnownAdd` em `policy_registry.h` e `docs/env-switches.md`.
   - Testes puros + mutantes em `src/tests/video_core/acquire_answer.cpp` (e `native_qmd`).

3. **`PD2-E5-M1`** — Política `macro_query_reads=exact|stale` (padrão `exact`) + `MacroQueryReadScope` + `MarkRenderTarget` em `FlushRegion` (`src/core/policy_registry.h`, `docs/env-switches.md`, `src/video_core/render_pages.h`, `src/video_core/render_view.h`, `src/video_core/engines/maxwell_3d.cpp`, `src/video_core/renderer_vulkan/vk_rasterizer.cpp`):
   - **Atenção a `PD2-E5-M1-B1` (32.22):** `NoteRenderTargets` **só** roda quando `macro_query_reads_stale` está ativo (custo zero no padrão `exact`), traduz por faixa contígua via `memory.GetSubmappedRange(gpu_addr, guest_size)` (`big_page_table_dev`, 1 `GpuToCpuAddress` por segmento), e conta `rt_mark_calls`/`rt_mark_segments` sob `BackStats::Enabled()`.
   - Testes em `src/tests/video_core/render_view.cpp`, `policy-harness` e mutantes em `render-view-mutants.py`.

4. **`PD2-E5-B5`** — `FragmentBarrier` postado como `PacketKind` + `TiledCacheBarrier` no-op sem `CatchUpRender` (`src/video_core/render_view.h`, `src/video_core/renderer_vulkan/vk_rasterizer.cpp`):
   - Testes e mutante em `src/tests/video_core/render_view.cpp` / `render-view-mutants.py`.

5. **`PD2-E5-D1`** — Diagnóstico barato sob `BackStats::Enabled()` (`src/video_core/render_thread.h`, `src/video_core/render_view.h`, `src/video_core/gpu_split.cpp`, `src/video_core/back_thread_stats.{h,cpp}`, `src/video_core/renderer_vulkan/vk_graphics_pipeline.{h,cpp}`, `src/video_core/renderer_vulkan/vk_rasterizer.cpp`):
   - Tempo dormido em `Park` (por site e `slot_wait`) e em `BackLoopImpl` (`back_sleep_ticks`).
   - Contador `IsOcclLeanDraw` (`fragment_occl_lean_eligible` pré-calculado no construtor do `GraphicsPipeline`).
   - Incluir `[D]` de `32.23`: por acquire drenado em `AcquireAnswer` (só sob `BackStats::Enabled()`), contar o último `producer` conhecido na palavra (`puller`, `QMD`, `QMD add`, `3D report`, `DMA`, `other`, `none`).
   - Testes puros + mutantes em `render_view.cpp` e `render_thread.cpp`.

Fechar com: `frame-stats-harness` (O2, ASan+UBSan, TSan), `policy-harness`, mutantes dos trechos novos, `sh tools/msvc-check/run.sh <base>` (0 achados), `docs_check.py --check`, `code_index.py --check`, `docs_check.py --commits`, relato `32.24` em `docs/draw-path-plan.md` (arquivar seções fechadas se passar de 64 KiB), linha em `docs/history/validation-log.md`, pedido de revisão do diff em `docs/inbox/reviewer.md`, e esvaziar `docs/inbox/coder.md`.
