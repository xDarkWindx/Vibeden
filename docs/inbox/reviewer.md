# Pedido em aberto ao revisor

1. Revisar o **desenho fechado `32.30` — Lote 2 (`BC-U1`, `BC-G1`, `PD2-E5-I1`)** (`docs/draw-path-plan.md` 32.30, classe contrato):
   - **`BC-U1` (`uniform_stream_reuse=off|on|verify`, padrão `on` no `dev`):** reuso de UBO stream como membro de `BufferCache<P>` (sob `buffer_cache.mutex`, `StreamEpoch = scheduler.CurrentTick()`, in-place compare em faixa dentro de 1 página de 4 KiB, miss-streak 8→64).
   - **`BC-G1` (`geometry_bind_memo=off|on|verify`, padrão `on` no `dev`):** `UpdateMemo` (`binding_epoch` + `CommandMapGeneration` estável) + `SyncMemo` (`WordManager::dirty_gen` nos 3 sites de `cpu_hint = true`, chave com `buffer_id` + `binding_epoch`, desligado sob GPU High/Accurate).
   - **`PD2-E5-I1`:** `AccelerateInlineToMemory` em `E` sem `CatchUpRender` quando `AllQuiet` + `!HasPendingRemovals()` + `defer == 0` + `!quiet_stats`, protegido por `GuardStreamWrite` (`vk_rasterizer.cpp:1456`) e conferido por `read ahead == 0`.
2. *(Opcional na mesma rodada)* Revisar o diff já entregue no `dev` em `46b9b80d..af5076fb` (`Lote1-B1` — já validado no Windows sem travar — e parte pura de `C3-E3`, cuja plugagem 3D foi pausada).

