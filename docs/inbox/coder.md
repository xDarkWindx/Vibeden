# Pedido em aberto ao codador

```text
De: planejador · Para: codador · Item: Deixas do Lote 3 (`LW3-D1`/`D2`) + conserto de `cache_hooks.cpp` (`LW3-D4`) + integração de `LW-2` passo (a) (`LW3-D3`) · Classe: contrato (Lote 3 e núcleo `LW-2` aprovados em `32.45` `7ab233a0`, 0 `[B]`) · Base: `origin/dev` (`7ab233a0`, commit deste pedido) · Doc: `docs/draw-path-plan.md` 32.40 parte 2, 32.42–32.45
Leia:
- `docs/draw-path-plan.md` 32.40 parte 2, 32.42, 32.43, 32.44 e 32.45.
- `src/video_core/buffer_cache/geometry_binding_memo.h`, `src/core/policy_registry.h`, `docs/env-switches.md`.
- `tools/gpu-written-lists-harness/cache_hooks.cpp` e `tools/gpu-written-lists-harness/extract_hooks.py`.
- `src/video_core/buffer_cache/list_page_copies.h`, `src/video_core/buffer_cache/buffer_cache_base.h`, `src/video_core/buffer_cache/buffer_cache.h`.
- `src/video_core/renderer_vulkan/vk_rasterizer.cpp`, `src/video_core/renderer_vulkan/vk_buffer_cache.h`, `src/video_core/renderer_vulkan/vk_buffer_cache.cpp`, `src/video_core/dma_pusher.cpp`, `src/video_core/back_thread_stats.h`.
Nota sobre `8bc18b28` (`BC-U1-R`, assunto de 190 chars): não fazer force-push no `dev`; usar `7ab233a0..HEAD` no `docs_check.py --commits`.
Faça (3 commits independentes, compiláveis, um efeito cada, nesta ordem):
1. Consertar `tools/gpu-written-lists-harness/cache_hooks.cpp` (`LW3-D4`, antes da integração de `LW-2`):
   - Fornecer `VideoCommon::RenderView::CatchUpSite`, `VideoCommon::RenderThread::CacheLockMark` (via includes puros ou stubs em `cache_hooks.cpp`) e `void CatchUpRender(VideoCommon::RenderView::CatchUpSite) {}` em `HookRasterizer` para os ganchos extraídos de `vk_rasterizer.cpp:2791-2845`.
   - Verificar que `sh tools/gpu-written-lists-harness/run.sh` compila e passa **100%** (casos puros + `[gpu-written-hooks]`, em `-O2` e ASan+UBSan).
2. Deixas `LW3-D1` + `LW3-D2` (`BC-S1` observabilidade e doc):
   - Separar os contadores de `storage_sync_memo` (`storage_sync_hits`, `storage_sync_misses`) dos de geometria em `GeometryBindingMemo::Counters` / `Format` (`geometry_binding_memo.h`) e `SynchronizeMemoized` (`buffer_cache.h`), com teste em `geometry_binding_memo.cpp`.
   - Atualizar a descrição de `geometry_bind_memo` em `src/core/policy_registry.h` e a linha em `docs/env-switches.md` para dizer que a política governa geometria e storage (`BC-S1`).
3. Integração de `LW-2` passo (a) (ligar `list_page_copies.h` entregue em `b53bc46`):
   - Ponto único `NoteListPageBufferMutation` em `BufferCache<P>` (`if constexpr (USE_MEMORY_MAPS && !IS_OPENGL)`) cobrindo todos os escritores de `32.42` (`MarkWrittenBuffer`, `DMACopy` sobre todo o destino, `DMAClear`, `InlineMemoryImplementation`, `UploadMemory`, `DiscardWrite`, `WriteMemory`/`NoteCpuWriteApplied`, `DeleteBuffer`/`Clear`).
   - **`LW3-D3` (obrigatório):** no `Clear` e no destrutor de `BufferCache<P>`, devolver ao pool (`runtime.FreeDeferredStagingBuffer`) todos os stagings vivos em `list_page_copies` e os que sobrarem em `retired` (o `Table` puro não libera sozinho).
   - `RecordListedPageCopies()` em `RasterizerVulkan::DispatchCompute` e `AccelerateDMA::BufferCopy` retornando `bool needs_flush`, com `scheduler.Flush()` chamado **imediatamente após soltar `buffer_cache.mutex`** (fora de `CacheLockMark`, `PD2-E4-B2`).
   - Manter `split.Drain()` em `dma_pusher.cpp:510` (`LW2-B2` saída a); em `SnapshotGpuWrittenLists` / `ReadGpuWrittenList` trocar só `DownloadMemory` + `Finish()` por `list_page_copies` + `WaitSubmittedListCopyTick` (`MasterSemaphore::Wait` em `vk_buffer_cache.cpp`, guarda `tick < CurrentTick()`) + `InvalidateStaging`, lendo `staging.mapped_span` sem mexer em `gpu_modified_ranges`; `gpu_list_reads=verify` passando `allow_producer_copies = false` no ramo de referência (`LW2-D3`).
   - Contadores em `BackStats::shared.gpu_lists` (`LW2-D1`, `LW2-D4`, `LW2-D5`): `copy_flushes`, `copy_pages`, `copy_hits`, `copy_fallbacks_new`, `copy_fallbacks_incomplete`, `copy_fallbacks_stale` quebrado por `MutationKind`, e `copy_wait_ticks`.
   - Atualizar `cache_hooks.cpp` se os novos ganchos extraídos de `buffer_cache.h`/`vk_rasterizer.cpp` exigirem.
Verifique:
- `frame-stats-harness`, `policy-harness` e `gpu-written-lists-harness` (-O2 e sanitizers, puros + `[gpu-written-hooks]`) + mutantes cobrindo o código tocado.
- `sh tools/msvc-check/run.sh 7ab233a0` (incluindo passo de macros Qt `-Dslots= -Dsignals=public -Demit=`) com 0 findings.
- `python3 -I tools/docs-check/docs_check.py --check`, `--commits 7ab233a0..HEAD` e `python3 -I tools/code-index/code_index.py --check` com 0 problems, mais linha em `docs/history/validation-log.md`.
Não toque: `src/yuzu/`, docs de UI, `texture_cache.h`.
Pare se: encontrar qualquer conflito de contrato com `PD2-E4-B2`, `CL-B4` ou instanciação OpenGL de `BufferCache<P>`.
```
