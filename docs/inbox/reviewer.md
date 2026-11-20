# Pedido em aberto ao revisor

Revisar o **desenho fechado `32.28`** (`docs/draw-path-plan.md` 32.28), classe contrato, com dois deltas independentes:

1. **`Lote1-B1`:** `AcquireAnswer::OnPoll` recebe `op` e nunca devolve `PollStep::Wait` para `AcquireEqual` (drena e lê na hora), fechando o travamento medido em `32.26`–`32.27`.
2. **`C3-E3`:** anotar `Maxwell3D` `ReportSemaphore` (`report_semaphore.query`) em `ReleaseNotes` no front (`Operation::Release` + `Report::Payload` de 4 B e 16 B com `ReleaseTarget` ligado via `split.Defer`/`QueryAtDevice` para `C3-B2`; `Unknown` para `report != Payload` e `ReportOnly`; `FrontCallMultiMethod` despachando por `FrontWrite`).

