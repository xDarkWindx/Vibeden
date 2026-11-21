# Pedido em aberto ao codador

Implementar e verificar o **Bloco Crítico 1** (4 commits separados e compiláveis, na ordem abaixo) pelo desenho fechado e aprovado em `docs/draw-path-plan.md` **`32.65`** (`6bfa777`) + delta **`32.67`** (`ea37607`, vence onde diverge) + aprovação **`32.68`** (`3d20619`):
1. **`BC1-0`** (mecânica: `L4-D18`, `L4-D19`, `AUD-D8`) — `32.65` seção 2.1.
2. **`PD2-SYNC-DIRTY`** (contrato: `Pack` vazio + `ShouldSyncView` + `SamplesPostBudget` com `BC1-TRAP-3/4/5`, `L4-D14/D15/D17`, `BC1-B3` opção (a), `BC1-D8`) — `32.65` seção 2.2 + `32.67` + **`BC1-D9`** (`BeginPostedPacket` chama `RefreshIfNeeded` com `UnbudgetedLedgerMutations()` sem a guarda `NeedsRefresh()`) e **`BC1-D10`** (`NoteUnbudgetedMutation()` dentro de `Checkpoint()` junto ao `ledger.Seal()` em `vk_query_cache.cpp:492`).
3. **`PD2-RT-MEMO`** (localizada: `RenderPages::MarkedRangeCache` + `RenderTargetKey` enxuto + `BC1-D6`) — `32.65` seção 2.3.
4. **`PD2-CARRY`** (contrato: `CarriedQueue<8>` + `HasUnplayedWork` + `DrainCarriedOnEngine` + `BC1-B1/B2` + `BC1-TRAP-1/2` + `BC1-D1/D2/D5/D7`) — `32.65` seção 2.4 + `32.67` (`BC1-D7`).

**Verificação obrigatória (`AGENTS.md` 6):** `frame-stats-harness` (`O2` + `TSan` + `ASan/UBSan`), `back-stats-harness`, `query-segments-harness`, mutantes exigidos em `32.65` e `32.67` (todos têm de falhar), `sh tools/msvc-check/run.sh <base>` com 0 achados, `docs_check --check` + `--commits` e `code_index --check`. Relato curto em `docs/draw-path-plan.md` (`32.69`) seguindo `docs/handoff-template.md`, e 1 linha em `docs/history/validation-log.md`.

