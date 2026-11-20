# Pedido em aberto ao codador

```text
De: planejador · Para: codador · Item: Conserto de `gpu-written-lists-harness/cache_hooks.cpp` + integração de `LW-2` passo (a) · Classe: contrato (desenho aprovado em `32.43`, núcleo entregue em `b53bc46`) · Base: `origin/dev` (`917b136`, commit deste pedido) · Doc: `docs/draw-path-plan.md` 32.40 parte 2, 32.42, 32.43 e 32.44
Leia:
- `docs/draw-path-plan.md` 32.40 parte 2, 32.42, 32.43 e 32.44.
- `tools/gpu-written-lists-harness/cache_hooks.cpp` e `tools/gpu-written-lists-harness/extract_hooks.py`.
- `src/video_core/buffer_cache/list_page_copies.h`, `src/video_core/buffer_cache/buffer_cache_base.h`, `src/video_core/buffer_cache/buffer_cache.h`.
- `src/video_core/renderer_vulkan/vk_rasterizer.cpp`, `src/video_core/renderer_vulkan/vk_buffer_cache.h`, `src/video_core/renderer_vulkan/vk_buffer_cache.cpp`, `src/video_core/dma_pusher.cpp`, `src/video_core/back_thread_stats.h`.
Nota sobre `8bc18b28` (`BC-U1-R`, assunto de 190 chars): não fazer force-push no `dev`; usar `917b136..HEAD` (ou `<base>..HEAD` dos novos commits) no `docs_check.py --commits`.
Faça (2 commits independentes, compiláveis, um efeito cada, nesta ordem):
1. Consertar `tools/gpu-written-lists-harness/cache_hooks.cpp` (quebrado desde `PD2-E4-B2`/`PD2-E5` porque `extract_hooks.py` extrai `CatchUpRender(VideoCommon::RenderView::CatchUpSite::MemoryFlush)` e `VideoCommon::RenderThread::CacheLockMark` de `vk_rasterizer.cpp:2791-2845`):
   - Fornecer `VideoCommon::RenderView::CatchUpSite`, `VideoCommon::RenderThread::CacheLockMark` (via includes puros ou stubs em `cache_hooks.cpp`) e `void CatchUpRender(VideoCommon::RenderView::CatchUpSite) {}` em `HookRasterizer`.
   - Verificar que `sh tools/gpu-written-lists-harness/run.sh` compila e passa **100%** (tanto os casos puros quanto `[gpu-written-hooks]`, em `-O2` e ASan+UBSan).
2. Integração de `LW-2` passo (a) (ligar `list_page_copies.h` já entregue em `b53bc46`):
   - Ponto único `NoteListPageBufferMutation` em `BufferCache<P>` (`if constexpr (USE_MEMORY_MAPS && !IS_OPENGL)`) cobrindo todos os escritores de `32.42` (`MarkWrittenBuffer`, `DMACopy` sobre todo o destino, `DMAClear`, `InlineMemoryImplementation`, `UploadMemory`, `DiscardWrite`, `WriteMemory`/`NoteCpuWriteApplied`, `DeleteBuffer`/`Clear`).
   - `RecordListedPageCopies()` em `RasterizerVulkan::DispatchCompute` e `AccelerateDMA::BufferCopy` retornando `bool needs_flush`, com `scheduler.Flush()` chamado **imediatamente após soltar `buffer_cache.mutex`** (fora de `CacheLockMark`, `PD2-E4-B2`).
   - Manter `split.Drain()` em `dma_pusher.cpp:510` (`LW2-B2` saída a); em `SnapshotGpuWrittenLists` / `ReadGpuWrittenList` trocar só `DownloadMemory` + `Finish()` por `list_page_copies` + `WaitSubmittedListCopyTick` (`MasterSemaphore::Wait` em `vk_buffer_cache.cpp`, guarda `tick < CurrentTick()`) + `InvalidateStaging`, lendo `staging.mapped_span` sem mexer em `gpu_modified_ranges`; `gpu_list_reads=verify` passando `allow_producer_copies = false` no ramo de referência (`LW2-D3`).
   - Contadores em `BackStats::shared.gpu_lists` (`LW2-D1`, `LW2-D4`, `LW2-D5`): `copy_flushes`, `copy_pages`, `copy_hits`, `copy_fallbacks_new`, `copy_fallbacks_incomplete`, `copy_fallbacks_stale` quebrado por `MutationKind`, e `copy_wait_ticks`.
   - Atualizar `tools/gpu-written-lists-harness/cache_hooks.cpp` se necessário para os novos hooks extraídos de `buffer_cache.h`/`vk_rasterizer.cpp`.
Verifique:
- `sh tools/gpu-written-lists-harness/run.sh` (-O2 e sanitizers, puros + `[gpu-written-hooks]`) e `tools/gpu-written-lists-harness/mutants.py`.
- `sh tools/msvc-check/run.sh 917b136` (incluindo passo de macros Qt `-Dslots= -Dsignals=public -Demit=`) com 0 findings.
- `python3 -I tools/docs-check/docs_check.py --check`, `--commits 917b136..HEAD` e `python3 -I tools/code-index/code_index.py --check` com 0 problems, mais linha em `docs/history/validation-log.md`.
Não toque: `src/yuzu/`, docs de UI, `texture_cache.h`.
Pare se: encontrar qualquer conflito de contrato com `PD2-E4-B2`, `CL-B4` ou instanciação OpenGL de `BufferCache<P>`.
```
