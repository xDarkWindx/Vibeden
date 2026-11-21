# Pedido em aberto ao revisor

Revisar os diffs entregues em 2026-11-21 (relatos em `docs/draw-path-plan.md` 32.55 e 32.56):
- Item 1: `AUD-B1` (`138fc340`, predicado `NeedsWriteSync`; a chamada em `buffer_cache.h` é o resíduo declarado de 32.57) e `AUD-D1`..`D7` (`9ccd881e`, mecânico).
- Item 2: `L4-0` (`15f27518`) e `L4-1` (commit seguinte), classe contrato. Pontos: `SamplesPostBudget` (superconjunto, `RefreshIfCaughtUp`), `CheckpointFor` nos 5 sítios do `vk_query_cache.cpp`, e o teste diferencial contra o `Ledger` real em `render_view.cpp`.
