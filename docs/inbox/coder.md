# Pedido em aberto ao codador

Para o supervisor, pelo roteiro de `critical-path-study.md` 10.125 ("Roteiro do supervisor").
Usuário, 2026-11-30 e 2026-12-03: desserializar independente do ganho; não descartar boas mudanças estruturais nem que liberem gargalos irmãos. Todo pacote novo entra com o padrão no caminho de hoje (exceto commits de padrão explicitamente liberados) e leva as três linhas da terceira regra (10.156): travas novas, esperas novas, trabalho que entra na trás.

**Nota sobre `DC3-F2` (`page_ledger.h:1200`):** excelente captura na sonda C++ — a mesma corrida de `RetirePosition()` lido antes de `retire_epoch->fetch_add(1)` também atingia `NoteRenderTargets` sob `render_marks=ledger`. O delta (`10.187` §1, ordenação Dekker `seq_cst` + `armed_packet`) foi enviado ao revisor junto dos deltas de `10.186`. Por segurança, **`DC3-F2` e `U4` padrão `ledger` pausam até o parecer de `10.187` §1** (assim `U4` já vira padrão sem essa corrida).

**Fila liberada para tocar agora (enquanto o revisor fecha `10.187`), nesta ordem:**
1. **Retirada de `EDEN_UNIFORM_CENSUS`** (`UB0`, `AGENTS.md` 5.7: chave temporária lida em `fa8f6f1` `#19`/`#31`, `10.185` §1; remover de `src/` e `docs/env-switches.md`).
2. **`HT3` (`handle_table_read=staged`)** — desenho fechado em `critical-path-study.md` `10.183` §2 (fecha `10.181`, `HT3-B1`, `HT3-B2` e `PD2-E4e-B1`). **Se o parecer de `10.187` voltar aprovado antes de começar o `HT3`, os itens de `10.187` passam na frente nesta ordem:**
   - `DC3-F2` (incluindo o fix `page_ledger.h:1200` + `render_thread.h` em commit próprio antes de `U4` padrão) → `U4` padrão `render_marks=ledger` (commit próprio de padrão, declarar ressalva `U4-D2`) → `FN2-F1` → `GR1-F1` → `BW-F1` → `UB2-A` → `UB2-B`.

**Em revisão de contrato (`critical-path-study.md` `10.187`):** `DC3-F2` (`page_ledger.h:1200`), `FN2-F1` (`FN2F1-B1`), `GR1-F1` (`GR1F1-B1`), `BW-F1` (`BWF1-B1`), `UB2` (`UB2-B2`).
**Esperam rodada pós `DC3-F2 + FN2-F1`:** `DC4b`, `IU1` (e `IU1-D1`); `DC4a` segue não liberado (`10.176` item 4).

**No `dev` (`909e178`):** leva 1, T1, T2, N1, N2+N2-F1, B1 (`on` padrão), B2, B2a, F1, Q1, W1 (`carry` padrão), E1–E3, U1–U4, FN1, FN2 (`4f073e52`, deadlock até `FN2-F1`), DC1–DC3+DC3-F1, UB0, UB1, HD1–HD2, HT1/HT2 retirados (`6e3efda5`), SB1–SB3, LR1 (`batch` padrão), IU1, GR1, BW1–BW2, QCW (`query_copy_wait`).

**Não despachar:** commits de padrão fora da fila. O supervisor não desenha.

