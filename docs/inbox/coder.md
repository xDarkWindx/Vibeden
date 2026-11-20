# Pedido em aberto ao codador

```text
De: planejador · Para: codador · Item: Fechamento do Lote 3 (`BC-S1`, corrigido em `32.44`) + `LW-2` passo (a) (aprovado em `32.43`, deixas decididas em `32.44`) · Classe: contrato · Base: `origin/dev` (`2791d66`, commit deste pedido) · Doc: `docs/draw-path-plan.md` 32.40, 32.42, 32.43 e 32.44
Leia:
- `docs/draw-path-plan.md` 32.40 parte 1 item 4, 32.42, 32.43 e 32.44 (`BC-U1-R`, `PD2-E5-G1`, `PD2-E5-I2` e `BC-S1` já entregues em `8bc18b2`, `e066978`, `2791d66`, `c67ef78`).
- `src/video_core/buffer_cache/geometry_binding_memo.h`, `src/video_core/buffer_cache/buffer_cache_base.h`, `src/video_core/buffer_cache/buffer_cache.h`, `src/tests/video_core/geometry_binding_memo.cpp`, `tools/frame-stats-harness/geometry-binding-memo-mutants.py`.
- Para `LW-2`: `src/video_core/renderer_vulkan/vk_rasterizer.cpp`, `src/video_core/renderer_vulkan/vk_buffer_cache.h`, `src/video_core/renderer_vulkan/vk_buffer_cache.cpp`, `src/video_core/dma_pusher.cpp`, `src/video_core/back_thread_stats.h`, `src/tests/video_core/gpu_written_list.cpp`, `tools/gpu-written-lists-harness/`.
Faça (commits independentes, compiláveis, um efeito cada, nesta ordem):
1. `LW-2` passo (a) **[núcleo puro `list_page_copies.h` + testes + mutantes entregues em `b53bc46`; falta a integração em `BufferCache`/Vulkan/`DmaPusher`/`BackStats`]** (aprovado em `32.43`, especificações em `32.40` parte 2 + delta `32.42` + deixas `32.44` — pode dividir em 2 commits: núcleo puro + harness/mutantes, depois integração em `BufferCache`/Vulkan/`DmaPusher`/`BackStats`):
   - Núcleo puro sem Vulkan `src/video_core/buffer_cache/list_page_copies.h` (tabela `page_addr → Entry`, `pending_pages`, `retired`, `NoteMutation`, `RecordCopy`, `CanUseCopy`, `CollectRetireable`) + testes no `gpu-written-lists-harness` com **1 teste por caminho de mutação (`LW2-B1`)**, cobertura parcial/2 buffers, `InvalidateStaging` não-coerente, guarda `tick >= CurrentTick()` e aposentadoria só quando `IsFree(old_tick)`, mais mutantes com 0 sobreviventes.
   - Ponto único `NoteListPageBufferMutation` em `BufferCache<P>` (`if constexpr (USE_MEMORY_MAPS && !IS_OPENGL)`) cobrindo todos os escritores de `32.42` (`MarkWrittenBuffer`, `DMACopy` sobre todo o destino, `DMAClear`, `InlineMemoryImplementation`, `UploadMemory`, `DiscardWrite`, `WriteMemory`/`NoteCpuWriteApplied`, `DeleteBuffer`/`Clear`); `RecordListedPageCopies()` em `DispatchCompute` e `AccelerateDMA::BufferCopy` com `scheduler.Flush()` **fora** de `buffer_cache.mutex` (`PD2-E4-B2`).
   - Manter `split.Drain()` em `dma_pusher.cpp:510` (`LW2-B2` saída a); em `SnapshotGpuWrittenLists` / `ReadGpuWrittenList` trocar só `DownloadMemory` + `Finish()` por `list_page_copies` + `WaitSubmittedListCopyTick` (`MasterSemaphore::Wait`, guarda `tick < CurrentTick()`) + `InvalidateStaging`, lendo `staging.mapped_span` sem mexer em `gpu_modified_ranges`; `gpu_list_reads=verify` passando `allow_producer_copies = false` no ramo de referência (`LW2-D3`).
   - Contadores em `BackStats::shared.gpu_lists` (`LW2-D1`, `LW2-D4`, `LW2-D5`): `copy_flushes`, `copy_pages`, `copy_hits`, `copy_fallbacks_new`, `copy_fallbacks_incomplete`, `copy_fallbacks_stale` quebrado por `MutationKind`, e `copy_wait_ticks`.
Verifique:
- `frame-stats-harness` e `gpu-written-lists-harness` (-O2 e sanitizers), com testes novos que falham sem a correção (mutação temporária desfeita e relatada).
- Mutantes cobrindo o código tocado (`geometry-binding-memo-mutants.py` e mutantes de `gpu-written-lists-harness`).
- `sh tools/msvc-check/run.sh 2791d66` (incluindo passo de macros Qt `-Dslots= -Dsignals=public -Demit=`) com 0 findings.
- `python3 -I tools/docs-check/docs_check.py --check`, `--commits` e `python3 -I tools/code-index/code_index.py --check` com 0 problems, mais linha em `docs/history/validation-log.md`.
Não toque: `src/yuzu/`, docs de UI, `texture_cache.h`.
Pare se: encontrar qualquer lacuna de contrato ou conflito com `PD2-E4-B2`/`CL-B4`.
```
