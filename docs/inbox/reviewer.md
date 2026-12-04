# Pedido em aberto ao revisor

1. **Delta curto em rodada única (`critical-path-study.md` 10.212, fecha lacuna de `10.211` em `HT3`):** na trás (`TryPostDraw`), `E` só resolve os `VkBuffer` fonte sob `buffer_cache.mutex` (retendo via `RetainCommandBuffer`), aloca uma fatia `deferred=true` (`StagingBufferPool::Request`) com RAII `FreeDeferred` e anexa `slot.ht3_copies` (sem tocar `scheduler` nem esperar GPU); na render (`PlayDraw`, **antes de `texture_cache.mutex`**), `R` grava `RequestOutsideRenderPassOperationContext` + barreira pré-cópia + `vkCmdCopyBuffer` + barreira `TRANSFER_WRITE → HOST_READ`, chama `scheduler.WaitTick(scheduler.RecordingTick(), Reason::HandleTableRead)` e `InvalidateStaging(slice)`, lê em `prepare_buffer_table` e solta `FreeDeferred` no `SCOPE_EXIT`.
2. **Próximos diffs:** `UB2-A` e `UB2-B` (em implementação no codador, `10.210`), e depois `HT3` após `10.212`.

Os seis diffs entregues (`UB0`, Dekker, `GR1-F1`, `DC3-F2`, `FN2-F1`, `BW-F1`) já passaram em `10.196`/`10.197`/`10.206`. O re-par de cauda no Ocarina é o próximo portão de `U4` padrão; `GR2` ainda espera o teste integrado de rearmação de texturas.
Páginas voláteis (`10.112`) aguardam F3 com os três bloqueios de `10.113`.
