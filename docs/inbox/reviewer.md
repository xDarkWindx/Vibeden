# Pedido em aberto ao revisor

Delta final fechando **`BC2-B2`, `BC2-B3` e `BC2-B5`** de `PD2-WFI` em `docs/draw-path-plan.md` 32.74 (sobre `416872f`; `RT-M1`, `BC2-B1`, `BC2-B4` e `BC2-D1` já fechados em `32.73`):
- `BC2-B2`: ponto sem retorno ao abrir `DrawCommandsScope`; `SCOPE_EXIT` dentro do escopo chama `DetachDrawCommands` (nunca `EndDrawCommands` em `E`); em exceção, `slot.wfi_prepared = false` ainda é postado para `R` repetir `slot.cont.commands` em ordem única sem esperar `R` sob a trava, seguido de `CatchUpRender` + legado em `E`.
- `BC2-B3`: `WfiTargetRetention` com `{ active_wfi_refs, pending_delete_packet, max_gpu_tick, deleted_buffer }` — atualiza `max_gpu_tick` após `SyncValues` de cada WFI **e** após `ReplayDetached` do pacote `M` (`N+1`) que apagou/juntou o buffer; só destrói quando `active_wfi_refs == 0 && pending_delete_packet == 0 && scheduler.IsFree(max_gpu_tick)`.
- `BC2-B5`: `wfi_sync_pages_uncertain` recusa antes de postar; em miss inesperado em `R`, não marca `IsHostSynced`, pinagem `sync_missed_pin` bloqueia `Ledger::Retire` de reciclar o snapshot, `wfi_sync_miss_halt` interrompe consumidores já enfileirados em `R` (só repete `cont.commands`) e força `E` a drenar e rodar `NotifyWFI` legado com o snapshot intacto.





