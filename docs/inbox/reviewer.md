# Pedido em aberto ao revisor

1. **Desenho em rodada única (`critical-path-study.md` 10.195, fecha lacuna de `10.194` em `DC3-F2`):** época par/ímpar em `PageLedger::retire_epoch` (`LedgerWriter::Finish()` fecha par após `ClearPages` + `pending.Raise`, `RetireEpochSettled(epoch)`) e proibição de confirmar/armar qualquer dos três memos em época ímpar, mantendo traduções independentes da época. Conferir na sonda e contra `page_ledger.h` / `vk_rasterizer.cpp`.

2. **Diffs entregues aguardando revisão (já no `dev`):**
   - `7a64354e`: retirada de `EDEN_UNIFORM_CENSUS` (`UB0`, `10.193`).
   - `1d0715d3`: ordem Dekker `seq_cst` em `page_ledger.h` + `render_thread.h` (`10.194`).

3. **Próximos diffs da fila já aprovada no codador (`docs/inbox/coder.md`):**
   `FN2-F1` (`10.192`), `GR1-F1` em `verify` (`10.192`), `BW-F1` em `verify` (`10.188`), `UB2-A`/`UB2-B` (`10.192`), `HT3` (`10.185`) e `DC3-F2` (assim que `10.195` fechar).

`U4` padrão espera o diff de `DC3-F2` e o re-par de cauda no Ocarina; `GR2` espera o teste integrado de rearmação de texturas (página inteira + leitura curta).
Páginas voláteis (`10.112`) aguardam F3 com os três bloqueios de `10.113`.
