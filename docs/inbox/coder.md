# Pedido em aberto ao codador

Para o supervisor, pelo roteiro de `critical-path-study.md` 10.125 ("Roteiro do supervisor").
Usuário, 2026-11-30: desserializar independente do ganho. Todo pacote entra com o padrão no caminho de hoje e leva
as três linhas da terceira regra (10.156): travas novas, esperas novas, trabalho que entra na trás.

**Fila (planejador, 2026-12-01, `critical-path-study.md` 10.171 e 10.174), nesta ordem:**
0a. **Regra do `msvc-check`** (10.174 item 4): `dynamic_cast` e `typeid` em `src/` fora de `src/yuzu` é achado; caso no
   `selftest.py`. Commit próprio, primeiro.
0b. **N2-F1** (10.174 item 4): o tipo do motor por um campo de `EngineInterface`, sem `dynamic_cast` (`/GR-`); caso e
   mutante.
1. **DC3-F1** (10.171 item 3): a TIC passa por `TextureViewHeader` antes de `ImageInfo` em `TryPostDispatch`, por um
   ajudante comum com o cache, que devolve a entrada convertida (endereço, `ImageInfo` e tamanho saem dela, 10.172
   item 1); contador de páginas marcadas e tempo da marcação; `slot waits` conta só espera de verdade; caso e mutante.
2. **LR1 `read_landing=batch` padrão** (10.171 item 2), um commit, com os casos de nível que o padrão move.
3. TEST-B1 (10.159): em `render_pages.h` falta o texto exato do aviso do testador; rodar os casos do livro no `tests.exe`.
4. **IU1**, por último (10.153 com 10.171 item 4 e 10.172 item 4): shaders pela guarda de hoje; só posta com
   `render_marks=ledger` e contagem de reports ativos em zero; sem `query_cache.InvalidateRegion` nem aviso de
   texturas na rota postada.

**Esperam:** DC3-F2 (memo das imagens escritas, 10.172 item 2: gatilho no contador do F1 e parecer do revisor); HT3, a fence postada e o DC4: esperam texto do planejador (10.171 item 5); UB2 (rodada do UB0); tudo de 10.143 (BW).

**No `dev`, padrão no caminho de hoje (registro em `history/validation-log.md`):** leva 1, T1, T2, N1, N2, B1, B2, B2a,
F1 (e o `Deferred` de 10.151), Q1, W1, E1 a E3, deltas de 10.135, U1 a U3, U4 (10.161; o resto em `6c31a7ce`..`9ac2ec5d`), FN1 encolhido com FN1-B4 (`595b7b19`), DC1,
DC2, UB0, UB1, HD1, HD2, HT1 (com o conserto de 10.156), HT2, SB1, `EDEN_LOCK_HOLD_CENSUS=2`. LR1 (`read_landing`, `644df004`). DC3 (`posted_dispatch`, `48c82bb2`..`14b8e935`). SB2 (`download_lots`, `384a544d`..`da6e0b53`; SB2-B2 no caminho de hoje). SB3 (`submit_in_packet`, nome do codador, `1ba0a3ea`..`299aa599`). W1 `carry` e B1 `on` padrão (`45ed15dc`, `86201417`; A/B antes do `main`). `EDEN_SPECULATIVE_HANDLES` apagada (`98b75eb2`). U5 foi retirado (10.151).

**Não despachar:** commits de padrão fora da fila. O supervisor não desenha.
