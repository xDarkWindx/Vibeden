# Pedido em aberto ao revisor

Delta único sobre **`BC1-B3`** (`PD2-SYNC-DIRTY` e `PD2-CARRY`, bloqueante de `32.66`) em `docs/draw-path-plan.md` 32.67:
- Adotada a **opção (a) estrutural**: `SamplesStreamer` conta toda mutação do `ledger` com `RenderPages::playing_packet == 0` (`Begin` `:289`, `ResetOutcome::Zeroed` `:324`, `Reset` `:335`, `AddReport` `:367`, `Seal` em `CheckpointFor` `:492`) em `unbudgeted_ledger_mutations` (`std::atomic<u64>` relaxado); `SamplesPressure` leva o valor e `SamplesPostBudget::RefreshIfNeeded` reancora sempre que `unbudgeted_mutations != room.unbudgeted_mutations` (com `caught_up`; ou levanta `needs_refresh = true` se `!caught_up`), mais diferencial de 40 seeds com injeção de mutações estrangeiras e mutante removendo a checagem do contador.
- `BC1-D7` e `BC1-D8` aceitos e incorporados em `32.67`.
- Confirmar fechamento de `BC1-B3` para liberar os 4 commits juntos (`BC1-0`, `PD2-SYNC-DIRTY`, `PD2-RT-MEMO`, `PD2-CARRY`) ao codador.

