# Pedido em aberto ao codador

Para o supervisor, pelo roteiro de `critical-path-study.md` 10.125 ("Roteiro do supervisor"), um pacote por codador.
Usuário, 2026-11-30: desserializar independente do ganho. Todo pacote entra com o padrão no caminho de hoje.

Deltas de `critical-path-study.md` 10.135, que aceita os seis [B] do parecer 10.134. Em ordem, um por vez:

1. Delta do F1 entrou no `dev` (cherry-pick de `7da06a7e`, `909e789e`).
2. Delta do Q1 entrou em `f4a28852`.
3. Delta do B2 entrou em `0727a45c`.
4. Delta do T2 entrou em `b0a76816`.

**Os quatro deltas de 10.135 estão no `dev`; fila vazia para o codador.** É o delta único de cada pacote. Um [B] novo no mesmo pacote volta ao planejador; não se abre terceiro giro.

Já no `dev`, padrão no caminho de hoje: leva 1, T1, T2, N1, N2, B1, B2, F1, Q1, W1, E1 a E3, delta de P1-B1.

**Não despachar:** os commits que viram padrão. Esperam os deltas acima, o parecer deles e uma partida `verify` de
cada jogo com `disagree` em zero. O supervisor não desenha: a fila de 10.129 é do planejador.
