# Pedido em aberto ao codador

Implementar e verificar o **desenho fechado `32.28`** (`docs/draw-path-plan.md` 32.28, aprovado sem `[B]` em `32.29`), em **2 commits independentes** nesta ordem:

1. **`Lote1-B1` (`acquire_answer.h`, `puller.cpp`):**
   - `AcquireAnswer::OnPoll(std::uint32_t op, const Decision& decision, bool idle, bool valve_open)`: `MetByQueued`/`MetByPublished` → `Resume`; para `op == OpAcquireEqual`, qualquer outra resposta (`NotMet` ou `Drain`) devolve `{PollStep::Drain, DrainCause::Reason}` (nunca `PollStep::Wait`, mesmo com `!idle && !valve_open`). `OpAcquireGequal` não muda.
   - Passar `native_acquire->operation` em `puller.cpp`.
   - Teste "contador passa do alvo durante a espera" (`AcquireEqual` em `NotMet` de `Known` curto, `NotMet` de `published`, e `Drain(NoQueuedRelease)` com `idle=false, valve_open=false` → `PollStep::Drain`) + mutante que reintroduz `Wait` em `AcquireEqual`.

2. **`C3-E3` (`maxwell_3d.h`, `maxwell_3d.cpp`, `acquire_answer.h`, `gpu_split.h`, `back_thread_stats.cpp`):**
   - Anotar `Maxwell3D` `report_semaphore.query` em `ReleaseNotes` no front (`FrontWrite` e `FrontCallMultiMethod` despachando `report_semaphore.query` palavra por palavra via `FrontWrite` quando `split.ReleaseNotes() != nullptr`):
     - `static_assert(!MacroBackWritable::Of(..., false))` para `report_semaphore.payload` e `report_semaphore.query`.
     - Helper puro de decodificação de `report_semaphore.query`: `KnownRelease(4|16)` (`Operation::Release` && `Report::Payload`), `UnknownWrite(4|16)` (`Operation::Release` com `report != Payload`, ou `Operation::ReportOnly`), `None` (`Acquire`/`Trap`).
     - `KnownRelease`: lê `translation` antes de traduzir `address` (`C3-B2`), enfileira `split.Defer([this, target] { pending_query_target = target; })` antes do `split.Method`/`split.MacroWrite`, e chama `split.NoteRelease(device, payload, bytes, translation)` depois do envio. No back (`ProcessQueryGet`), consome `std::exchange(pending_query_target, {})` (também zerado em `LeaveFront`) e publica via `AA::Publish(target, QueryAtDevice, Query)` com `LogBudget` em falha.
     - `UnknownWrite`: após o envio, anota `Unknown` nas `bytes/4` palavras (`NoteUnknown` / `Note(..., false)`), sem `Defer`.
   - Incluir os dois contadores baratos de `32.29` atrás de `BackStats::Enabled()` (zero custo com stats desligados):
     - **`C3-E3-D1`:** em `Acquire answer`, quebrar `NotMet` (fresco e poll) por `Producer` (quem escreveu a nota/publicação).
     - **`C3-E3-D2`:** para `NotMet` de `AcquireEqual`, contar quantos tinham `in.published.found && in.published.value == in.value` (nota já consumida com o valor pedido já publicado — decide na hora se o próximo passo precisa invalidar `PublishedWords` por escrita da CPU).
   - Testes + mutantes (`frame-stats-harness`): decodificação dos 4 casos de `ReportSemaphore::query`, `NoteUnknown` (4 B e 16 B) invalidando nota `Known`, `AcquireEqual` acertando `MetByQueued` após `NoteRelease` (4 B e 16 B), e contadores novos.

**Verificação obrigatória:** `frame-stats-harness` (O2 + ASan/UBSan + TSan), mutantes que cobrem o código tocado (100% mortos), `sh tools/msvc-check/run.sh f32368c2`, `docs_check --check`, `docs_check --commits f32368c2..HEAD`, `code_index --check`, relato em `draw-path-plan.md` 32.30 e linha em `validation-log.md`. Nota: `draw-path-plan.md` está em 65.370 B (perto do teto de 64 KiB) — arquivar `32.24` ou `32.20` com `docs_check.py archive` antes de acrescentar `32.30`.

