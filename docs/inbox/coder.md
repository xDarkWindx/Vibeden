# Pedido em aberto ao codador

Para o supervisor, pelo roteiro de `critical-path-study.md` 10.125 ("Roteiro do supervisor").
Usuário, 2026-11-30 e 2026-12-03: desserializar independente do ganho; não descartar boas mudanças estruturais nem que liberem gargalos irmãos. Todo pacote novo entra com o padrão no caminho de hoje (exceto commits de padrão explicitamente liberados) e leva as três linhas da terceira regra (10.156): travas novas, esperas novas, trabalho que entra na trás.

**Fila aprovada e pronta (planejador, 2026-12-03, `critical-path-study.md` 10.185 §2), nesta ordem:**
1. **`DC3-F2`** (memo de imagens escritas no `posted_dispatch`, `critical-path-study.md` 10.172 item 2, aprovado em `10.177` com `DC3F2-D1` adotado em `10.178`: chave usa `RetireEpoch()`, não `LiveImagePages::Any`). Gatilho disparado em `fa8f6f1` (`marking=8,35 ms/s`, 800k páginas/s).
2. **`U4` padrão `render_marks=ledger`** (commit próprio de padrão; `10.173` `verify=0`, `10.177` aprovado no diff, `10.175` + `fa8f6f1` + `10.184` A/B medido; declarar ressalva `U4-D2` no commit/doc).
3. **Retirada de `EDEN_UNIFORM_CENSUS`** (`UB0`, `AGENTS.md` 5.7: chave temporária lida em `fa8f6f1` `#19`/`#31`, `10.185` §1; remover de `src/` e `docs/env-switches.md`).
4. **`HT3` (`handle_table_read=staged`)** — desenho fechado pelo planejador sobre a proposta do revisor em `critical-path-study.md` `10.183` §2 (fecha `10.181`, `HT3-B1`, `HT3-B2` e `PD2-E4e-B1`). **Fica por último:** se `FN2-F1`, `GR1-F1`, `BW-F1` ou `UB2` voltarem aprovados do revisor antes de começar o `HT3`, eles passam à frente.

**Aguardam deltas do planejador (parecer em `critical-path-study.md` 10.186):** `FN2-F1` (deadlock `posted_fence=post`), `GR1-F1` (`verify disagree` de `guest_read_protection` → destrava `GR2`), `BW-F1` (revogação de `Clean` em `ForEachModifiedRange` → destrava `BW3`), `UB2` (pool de fatias de UBO + retirada de `NoteExternalQuietUniformWrite`).
**Esperam rodada pós `DC3-F2 + FN2-F1`:** `DC4b`, `IU1` (e `IU1-D1`); `DC4a` segue não liberado (`10.176` item 4).

**No `dev` (`3a62ddaa`):** leva 1, T1, T2, N1, N2+N2-F1, B1 (`on` padrão), B2, B2a, F1, Q1, W1 (`carry` padrão), E1–E3, U1–U4, FN1, FN2 (`4f073e52`, deadlock até `FN2-F1`), DC1–DC3+DC3-F1, UB0, UB1, HD1–HD2, HT1/HT2 retirados (`6e3efda5`), SB1–SB3, LR1 (`batch` padrão), IU1, GR1, BW1–BW2, QCW (`query_copy_wait`).

**Não despachar:** commits de padrão fora da fila. O supervisor não desenha.

