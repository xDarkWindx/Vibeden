# Pedido em aberto ao revisor

**Fechamento final dos dois `[B]` de `10.236`:**
1. **`GR2-B3` (`critical-path-study.md` `10.237`):** `DownloadMemory(..., from_cpu_read=false)` isola `forced_flushed` do flush genérico e deixa `Blanket` 100% intocado; `ReadFlushStatus::textures_checked` garante que `OnCPURead` nunca descarte `raster_area` válida em `Blanket`.
2. **`BW3-B1` (`critical-path-study.md` `10.238`):** época `bw3_fallback_published` incrementada apenas no fallback real (Fase `2A`) e checada por `FlushPendingBw3Fallbacks()` (1 comparação em `E`, 0 `Gather` no caso comum) antes de `TryPostDraw`, `Draw`, `TryPostDispatch`, `DispatchCompute` e `BufferCopy` na mesma lista.

Páginas voláteis (`10.112`) aguardam F3 com os três bloqueios de `10.113`.

