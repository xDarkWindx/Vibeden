# Pedido em aberto ao codador

Para o supervisor, pelo roteiro de `critical-path-study.md` 10.125 ("Roteiro do supervisor").
Usuário, 2026-11-30: desserializar independente do ganho. Todo pacote entra com o padrão no caminho de hoje e leva
as três linhas da terceira regra (10.156): travas novas, esperas novas, trabalho que entra na trás.

**Fila (planejador, 2026-12-01, `critical-path-study.md` 10.178), nesta ordem:**
1. TEST-B1 (10.159): em `render_pages.h` falta o texto exato do aviso do testador; rodar os casos do livro no `tests.exe`.
2. BW1 e depois BW2 (10.143, com BW-B1 de 10.147, 10.151 e 10.176 item 5: `quiet` só com `uniform_keep_index=page` ou
   sem keep; o tipo de storage no livro fica fora).
3. FN2 (10.176 item 2 com FN2-B1, FN2-D1 de 10.178; o primeiro commit é a tabela de dono por streamer).
4. HT3 (10.176 item 3 com HT3-B1, HT3-B2 e HT3-D1 de 10.178).

**Esperam:** DC3-F2 (memo das imagens escritas, 10.172 item 2: gatilho no contador do F1 e parecer do revisor); DC4b
(o par do DC3 depois do F1); DC4a não liberado (10.176 item 4); UB2 (censo do UB0); BW3 (o teto do BW2).

**No `dev`, padrão no caminho de hoje (registro em `history/validation-log.md`):** leva 1, T1, T2, N1, N2, B1, B2, B2a,
F1 (e o `Deferred` de 10.151), Q1, W1, E1 a E3, deltas de 10.135, U1 a U3, U4 (10.161; o resto em `6c31a7ce`..`9ac2ec5d`), FN1 encolhido com FN1-B4 (`595b7b19`), DC1,
DC2, UB0, UB1, HD1, HD2, HT1 (com o conserto de 10.156), HT2, SB1, `EDEN_LOCK_HOLD_CENSUS=2`. LR1 (`read_landing`, `644df004`; `batch` padrão em `6c86fe84`). DC3 (`posted_dispatch`, `48c82bb2`..`14b8e935`; DC3-F1 em `c8953647`..`1f69d20d`). IU1 (`dcfb0754`, `1e6352aa`; terceira operação de `posted_buffer_ops`, só com `render_marks=ledger`). SB2 (`download_lots`, `384a544d`..`da6e0b53`; SB2-B2 no caminho de hoje). SB3 (`submit_in_packet`, nome do codador, `1ba0a3ea`..`299aa599`). GR1 (`guest_read_protection`, `bf535d45`..`f873a5e1`; `owner` roda `blanket` até o GR2). N2-F1 e a regra de RTTI do `msvc-check` (`245ebc41`, `e1424e56`). W1 `carry` e B1 `on` padrão (`45ed15dc`, `86201417`; A/B antes do `main`). `EDEN_SPECULATIVE_HANDLES` apagada (`98b75eb2`). U5 foi retirado (10.151).

**Não despachar:** commits de padrão fora da fila. O supervisor não desenha.
