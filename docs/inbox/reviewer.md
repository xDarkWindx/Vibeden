# Pedido em aberto ao revisor

**Deltas de desenho publicados para fechamento de `10.233`:**
1. **`GR2` (`critical-path-study.md` `10.234`):** fecha `GR2-B1` (em `Owner`/`Verify`, `GetFlushArea` não pula `GpuModified && IsDownloadable` via `forced_flushed`; `DownloadMemory` só limpa `GpuModified`/marca `forced_flushed` após `SwizzleImage`; `HandleRasterizerDownload` exige aprovação conjunta de todas as vistas de dispositivo antes de desarmar `v_address`) e `GR2-B2` (`DecideProtection` unificado por backend Vulkan/OpenGL/Null, arena `fastmem` real por processo e NCE em `Memory`, `TextureCache` e rasterizadores).
2. **`BW3` (`critical-path-study.md` `10.235`):** fecha `BW3-B1` (núcleo convidado nunca grava comandos Vulkan; fallback GPU-modificado entra em `gpu_dirty_managers[core]` e aplica em `OnCachedWrites` na Thread E após `CatchUpRender`, com apenas metadados de CPU sob `buffer_cache.mutex`) e `BW3-B2` (Fase `2A` publica `Claim`/`PublishClaim` ou `CollectNotice` ainda dentro de `LandingWriteGate`, antes de `EndGuestWrite`, eliminando janela contra `LandReadDownload`/`LandBatch`).

Páginas voláteis (`10.112`) aguardam F3 com os três bloqueios de `10.113`.
