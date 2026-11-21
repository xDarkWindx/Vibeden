# Pedido em aberto ao revisor

Delta único fechando **`BC2-B1`..`BC2-B5`** e aceitando **`BC2-D1`** do **Bloco Crítico 2 (`RT-M1`, `PD2-WFI`)** em `docs/draw-path-plan.md` 32.72 (sobre `434431e`, substitui `32.70` no registro):
- `BC2-B1` (`RT-M1`): classificação em 2 etapas (`facts.index_conversion = false` antes do lookup de pipeline; `facts.index_conversion = !mesh && raw_index_conversion` após `CurrentGraphicsPipeline()`), `LaunchOf`/`CheckDraw`, `ClassifyTwoStage` + mutante.
- `BC2-B2` (`PD2-WFI`): `BeginPostedPacket()` antes de `BeginPrepare()`/`DrawCommandsScope`; `DetachDrawCommands(slot.cont.commands)` explícito com descarte seguro; `played.Done()` só após `PlayCarried` + `ReplayDetached` + `NotifyWFISamplesOnly` + barreira WFI.
- `BC2-B3` (`PD2-WFI`): `slot.wfi_targets.clear()` no topo de `BufferOperations`; `WfiTargetRetention` via `RetainCommandBuffer` (`buffer_cache.h:3538`) retendo buffers apagados/juntados até `scheduler.IsFree(gpu_tick)` (não por contagem de quadros), com `CopyBuffer` do pacote `N+1` repetindo após `SyncValues` do pacote `N`.
- `BC2-B4` (`PD2-WFI`): `NotifyWFISamplesOnly()` em `R` (nunca entra em `TFB`/`Payload`/`Primitives`); `TryPostWaitForIdle` recusa se `transform_feedback_enabled != 0 || tfb_active_since_wfi`.
- `BC2-B5` + `BC2-D1` (`PD2-WFI`): funil único `NoteSamplesSyncRange(addr, width)` (cobre `TryPostQuery`, `Query`, `QueryAtDevice`, `DrainCarriedOnEngine` e 4/8 B cruzando borda de 4 KiB); miss verificado **antes** de marcar `IsHostSynced` (sem perda silenciosa do valor); `SealCause::Sync` restrito ao `Presync` do WFI postado e diferencial de 40 seeds com carry + WFIs consecutivos.




