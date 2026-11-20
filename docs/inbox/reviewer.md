# Pedido em aberto ao revisor

```text
De: planejador · Para: revisor · Item: Delta do desenho próprio de `LW-2` (fecha `LW2-B1` e `LW2-B2`, incorpora `LW2-D1` e `LW2-D2`) · Classe: contrato · Base: `origin/dev` (`7e0e5d8e`, commit deste pedido) · Doc: `docs/draw-path-plan.md` 32.41 e 32.42
Leia:
- `docs/draw-path-plan.md` 32.41 e 32.42 (delta sobre 32.40 parte 2).
- `src/video_core/buffer_cache/buffer_cache.h` (`WriteMemory` :202, `DMACopy` :342, `DMAClear` :418, `ObtainCPUBuffer` :456, `MarkWrittenBuffer` :2387, `ReadGpuWrittenList` :2489, `SnapshotGpuWrittenLists` :2510, `UploadMemory` :2877, `InlineMemoryImplementation` :3016).
- `src/video_core/renderer_vulkan/vk_rasterizer.cpp` (`DispatchCompute` :2535, `ReadGpuWrittenList` :2789, `TakeGpuWrittenListSnapshot` :2823, `AccelerateDMA::BufferCopy` :3769) e `src/video_core/renderer_vulkan/vk_buffer_cache.cpp` (`InvalidateStaging` :849, `IsFree` :890, `Wait` :894).
- `src/video_core/dma_pusher.cpp` (`ProcessGpuWrittenEntry` :508-560).
Revise (delta estrito dos 2 `[B]` de `32.41`):
1. `LW2-B1` (ponto único `NoteListPageBufferMutation` + núcleo puro `list_page_copies.h`): todos os caminhos que alteram conteúdo de buffer sobre página de lista sobem `writes` (e marcam `stale = true` fora de compute/DMA produtor), incluindo `DMACopy` sobre toda a faixa destino, `DMAClear`, `InlineMemoryImplementation`, `UploadMemory`, `DiscardWrite`, `WriteMemory` e `DeleteBuffer`/`Clear`, com `scheduler.Flush()` fora de `buffer_cache.mutex` (`PD2-E4-B2`) e um teste por caminho no `gpu-written-lists-harness`.
2. `LW2-B2` (saída (a) exata, recomendada em `32.41`): mantém `split.Drain()` em `dma_pusher.cpp:510` (sem `list_copy_mutex` nem `LastListProducerPosition` neste passo); troca apenas `DownloadMemory` + `runtime.Finish()` por `list_page_copies` + `WaitSubmittedListCopyTick` (`MasterSemaphore::Wait`) + `InvalidateStaging`, lendo `entry.staging.mapped_span` sem alterar `gpu_modified_ranges`, e com `gpu_list_reads=verify` passando `allow_producer_copies = false` no ramo de referência.
3. Confere `LW2-D1` (contadores `copy_flushes`, `copy_pages`, `copy_hits`, `copy_fallbacks_*`, `copy_wait_ticks`) e `LW2-D2` (critério de pronto no Windows).
Não toque: `src/yuzu/`, docs de UI, `docs/inbox/coder.md` (Lote 3 segue independente).
```
