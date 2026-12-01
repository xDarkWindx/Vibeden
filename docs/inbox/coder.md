# Pedido em aberto ao codador

Para o supervisor, pelo roteiro de `critical-path-study.md` 10.125 ("Roteiro do supervisor").
Usuário, 2026-11-30: desserializar independente do ganho. Todo pacote entra com o padrão no caminho de hoje e leva
as três linhas da terceira regra (10.156): travas novas, esperas novas, trabalho que entra na trás.

**Fila (planejador, 2026-12-01, `critical-path-study.md` 10.163), nesta ordem:**
1. TEST-B1 (10.159): o C4459 de `page_ledger.h` saiu (`d4bde560`); em `render_pages.h` a nuvem não acha sombra: falta o
   texto exato do aviso do testador. Rodar os casos do livro no `tests.exe`.
2. **DC3**, pelo texto de 10.153 com 10.163 item 4 e as decisões de 10.168 item 2 (as quatro lacunas de 10.167:
   sem `FlushWork` na trás na rota postada; opção A com alcance depois do post e contador; `native_failures`; storage
   escrito não sobe a posição).
3. SB2 (10.152 com a correção de 10.154 e SB2-B1 e SB2-B2 de 10.163); depois SB3.

**Esperam:** IU1 (depois do DC3); HT3, a fence
postada e o DC4 (depois do SB); UB2 (rodada do UB0); tudo de 10.143 (BW).

**No `dev`, padrão no caminho de hoje (registro em `history/validation-log.md`):** leva 1, T1, T2, N1, N2, B1, B2, B2a,
F1 (e o `Deferred` de 10.151), Q1, W1, E1 a E3, deltas de 10.135, U1 a U3, U4 (10.161; o resto em `6c31a7ce`..`9ac2ec5d`), FN1 encolhido com FN1-B4 (`595b7b19`), DC1,
DC2, UB0, UB1, HD1, HD2, HT1 (com o conserto de 10.156), HT2, SB1, `EDEN_LOCK_HOLD_CENSUS=2`. LR1 (`read_landing`, `644df004`). W1 `carry` e B1 `on` padrão (`45ed15dc`, `86201417`; A/B antes do `main`). `EDEN_SPECULATIVE_HANDLES` apagada (`98b75eb2`). U5 foi retirado (10.151).

**Não despachar:** commits de padrão fora da fila. O supervisor não desenha.
