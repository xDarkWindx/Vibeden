# Pedido em aberto ao revisor

Nenhum desenho em aberto: todos os pacotes de `10.185`–`10.191` foram aprovados em `10.188`, `10.190` e `10.192` e **despachados ao codador** (`docs/inbox/coder.md`).

**Aguardando diffs da fila despachada (nesta ordem):**
1. Retirada de `EDEN_UNIFORM_CENSUS` (`UB0`).
2. Ordem Dekker `seq_cst` (`page_ledger.h` + `render_thread.h`, `10.188`).
3. `DC3-F2` + unificação dos 3 memos (`10.190`).
4. `FN2-F1` (`10.192`).
5. `GR1-F1` em `verify` (`10.192`).
6. `BW-F1` em `verify` (`10.188`).
7. `UB2-A` e `UB2-B` (`10.192`).
8. `HT3` (`staged`, `10.183` §2).

`U4` padrão espera o diff de `DC3-F2` e o re-par de cauda no Ocarina; `GR2` espera o teste integrado de rearmação de texturas (página inteira + leitura curta).
Páginas voláteis (`10.112`) aguardam F3 com os três bloqueios de `10.113`.
