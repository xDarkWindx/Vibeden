# Pedido em aberto ao revisor

Revisão de desenho em rodada única do **Bloco Crítico 2** (`docs/draw-path-plan.md` 32.70, sobre `208caa3`):
- **Commit 1 — `RT-M1`** (localizada): postar `DrawMesh` em `TryPostDraw` (`vk_graphics_pipeline.cpp` já tem `is_mesh_pipeline` em `split_body`, `CaptureHandles` e `ConfigureSplitImpl`; `facts.index_conversion = false` para Mesh; `LaunchOf`/`CheckDraw` em `E`, `DrawMeshTasksEXT` em `R`).
- **Commit 2 — `PD2-WFI`** (contrato): postar `WaitForIdle` (`PacketKind::WaitForIdle`, sem `Fill`/`ApplyViewUpdate`), resolvendo em `E` os destinos de `SyncWrites` (`ObtainCPUBuffer` sob `buffer_cache.mutex` + `DrawCommandsScope` + `SubmitGate` + `SetDeferRetireWaits`) e rodando `AccumulateFlushes()` em `E`, para `R` repetir `slot.cont.commands`, rodar `NotifyWFI()` sem travar `buffer_cache.mutex` (`t_wfi_sync_targets`, `SealCause::Sync`) e gravar a barreira WFI.
- Pontos críticos a conferir: (1) vida útil dos `VkBuffer` pré-resolvidos em `E` até `R` rodar `SyncValues` sob `SubmitGate` + `RenderCap`; (2) `pending_sync_pages` cobrindo reports postados **e** legados de `ZPassPixelCount64` e `OtherStreamersHavePendingSync()` sem corrida; (3) `TryReserveWfi` com `SamplesPostBudget` e `SealCause::Sync`.



