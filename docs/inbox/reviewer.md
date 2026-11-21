# Pedido em aberto ao revisor

Delta fechando **`BC2-B2`, `BC2-B3` e `BC2-B5`** de `PD2-WFI` em `docs/draw-path-plan.md` 32.76 (sobre `480c756`; `RT-M1` segue aprovado em `32.73`):
- `BC2-B2`: no `catch (...)` de `TryPostWaitForIdle()` (sob `buffer_cache.mutex`, antes de `DetachDrawCommands`), chama `buffer_cache.MarkRegionAsCpuModified(first, second - first)` para cada intervalo coalescido — restaurando a marca de CPU suja caso o staging falhe entre `SynchronizeBuffer` e `RecordCopy`, para o legado reenviar os bytes reais após `R` reproduzir o prefixo.
- `BC2-B3`: `WfiTargetRetention` protegido por `retention_mutex` próprio (`buffer_cache.mutex → retention_mutex` em `E`; só `retention_mutex` em `R`); `RetainCommandBuffer` retém `b` sempre que a entrada existir na tabela (`active_wfi_refs > 0 || !scheduler.IsFree(entry.max_gpu_tick)`), cobrindo `N` já gravado (`active_wfi_refs == 0`) com GPU atrasada e `N+1` apagando `B1`.
- `BC2-B5`: interrupção terminal explícita (`wfi_sync_miss_halt`) antes de qualquer consumidor — em `R`, `PlayPosted` retorna no topo sem gravar nada (nem `cont.commands` / cópia de junção); em `E`, a saída de `CatchUpRender` (cobrindo `DrawIndirect` via `LendDraw`) e o topo de `TryPost*` lançam `std::runtime_error` antes de qualquer consumidor executar, mantendo o snapshot pinado (`sync_missed_pin`).






