# Pedido em aberto ao revisor

Revisão de desenho em rodada única do **Bloco Crítico 1** (`docs/draw-path-plan.md` 32.60, sobre `95a660b`):
- `BC1-0` (mecânica: `L4-D18`, `L4-D19`, `AUD-D8`), `PD2-SYNC-DIRTY` (contrato: `ShouldSyncView` + `Pack` vazio + `SamplesPostBudget::MarkCaughtUp` + `L4-D14`/`L4-D15`/`L4-D17`), `PD2-RT-MEMO` (localizada: `MarkedRangeCache` por geração + `RenderTargetKey` ativo) e `PD2-CARRY` (contrato: `CarriedQueue<8>`, `HasUnplayedWork`, `DrainCarriedOnEngine`, `flush_carried_hook` antes de `GpuSplit::StoreConsumed`).
- Pontos críticos de contrato a conferir: (1) se há alguma mutação de `Maxwell3D` fora de `view_epoch` lida por `RenderViewState::Fill`; (2) `HasUnplayedWork()` em `SamplesPostBudget::TryReserve*` e `GuardStreamWrite` (`PD2-E5-B1`); (3) ordenação de `FlushCarriedBeforeConsumed` com `StoreConsumed`/`WaitForRenderAtDrain` e `DrainCarriedOnEngine` em `CatchUpRender`/`GateOnEngine`.

