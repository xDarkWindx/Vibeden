# Pedido em aberto ao revisor

Revisar o **desenho fechado `32.36` — Lote 3 (`BC-U1-R`, `PD2-E5-G1`, `PD2-E5-I2`, `PD2-E5-S2`)** (`docs/draw-path-plan.md` 32.36, classe contrato):

1. **`BC-U1-R`:** reverter padrão de `uniform_stream_reuse` para `off` no `dev` após regressão medida de `+1,90 ms/f` em `2736e86b` (`32.35`; manter `geometry_bind_memo=on`, que ganhou `-0,37 ms/f`).
2. **`PD2-E5-G1`:** fast-path de 1 página + `QuietPages::AllQuiet` (com `!HasPendingRemovals()`) em `GuardStreamWrite` (`vk_rasterizer.cpp:1456`), atacando `381.066/s` chamadas (`0/s` colisões).
3. **`PD2-E5-I2`:** tirar `CatchUpRender(MemoryInvalidate)` incondicional da entrada de `RasterizerVulkan::InvalidateGPUCache()` (`vk_rasterizer.cpp:3279`) e drenar `R` só em `OnCacheInvalidationBatch` quando `cached_writes` não está vazio (atacando `1.920/s` `memory invalidate`, 78% do `park sleep`).
4. **`PD2-E5-S2`:** `SamplesPostBudget` modelando selagem de `tail` em `R` (`Query` consome `reports`, `Step`/`Reset` consomem `slices`, e só gastam `packets` no rollover de `tail`), atacando `1.769/s` `run on E for samples room` (`samples drains in a posted packet == 0`).

