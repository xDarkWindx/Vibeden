# Pedido em aberto ao codador

Para o supervisor, pelo roteiro de `critical-path-study.md` 10.125 ("Roteiro do supervisor").
Usuário, 2026-11-30: desserializar independente do ganho. Todo pacote entra com o padrão no caminho de hoje e leva
as três linhas da terceira regra (10.156): travas novas, esperas novas, trabalho que entra na trás.

**Fila (planejador, 2026-12-01, `critical-path-study.md` 10.163), nesta ordem:**
1. TEST-B1 (10.159): o C4459 de `page_ledger.h` saiu (`d4bde560`); em `render_pages.h` a nuvem não acha sombra: falta o
   texto exato do aviso do testador. Rodar os casos do livro no `tests.exe`.
2. **LR1**, o pouso das leituras armadas em lote (10.163 item 2), política `read_landing=entry|batch`, padrão `entry`.
3. FN1-B4 (10.163 item 3): ler a marca de sinal pendente depois de ver a render em dia.
4. W1 `carry` e B1 `on` como padrão, um commit cada (10.163 item 5).
5. U4 com o tipo grudento por página e a contagem de reports ativos (10.163 itens 3 e 4, U4-B3); o [D] do U3 na imagem
   esparsa de `JoinImages` antes de ligar o consumidor.
6. DC3, pelo texto de 10.153 com 10.163 item 4.

**Esperam:** SB2 (com SB2-B1 e SB2-B2 de 10.163) e SB3, depois do item 6; IU1 (depois do U4-B3 e do DC3); HT3, a fence
postada e o DC4 (depois do SB); UB2 (rodada do UB0); tudo de 10.143 (BW).

**No `dev`, padrão no caminho de hoje (registro em `history/validation-log.md`):** leva 1, T1, T2, N1, N2, B1, B2, B2a,
F1 (e o `Deferred` de 10.151), Q1, W1, E1 a E3, deltas de 10.135, U1 a U3, U4 em parte (10.161), FN1 encolhido, DC1,
DC2, UB0, UB1, HD1, HD2, HT1 (com o conserto de 10.156), HT2, SB1, `EDEN_LOCK_HOLD_CENSUS=2`. `EDEN_SPECULATIVE_HANDLES` apagada (`98b75eb2`). U5 foi retirado (10.151).

**Não despachar:** os commits de padrão fora do item 4. O supervisor não desenha.
