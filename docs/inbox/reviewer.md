# Pedido em aberto ao revisor

Revisar o **diff do Lote 1** (`367c74af..954f3059`, 5 commits independentes: `C3-E1`, `C3-E2`, `PD2-E5-M1`, `PD2-E5-B5`, `PD2-E5-D1`), classe contrato. Relato e desvios: `docs/draw-path-plan.md` 32.24. Pontos a olhar com `arquivo:linha`:

- `kepler_compute.cpp` `FrontPrepareInlineQmd`/`FrontCommitInlineQmd` e o consumo em `ProcessNativeMethod` (0x107): elegibilidade, `deferred_dep_addresses` (ações 7 e 12, apagada ao carregar), `bound_targets`, `AddU32AtDevice` sem o guarda E4d.
- `vk_rasterizer.cpp` `NoteRenderTargets` (registradores, não dirty flag) e `FlushRegion`/`MacroQueryReadIsStale`.
- Decisões locais do D1 (`IsOcclLeanDraw` sem regra no desenho).
- Circuit breaker de 32.23: a decisão de medir só C3-E1/E2/D1 antes de M1/B5 é do usuário; os 5 commits são independentes.
