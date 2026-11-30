# Pedido em aberto ao codador

Para o supervisor, pelo roteiro de `critical-path-study.md` 10.125 ("Roteiro do supervisor"), um pacote por codador.
Usuário, 2026-11-30: desserializar independente do ganho. Todo pacote entra com o padrão no caminho de hoje.

As decisões de `critical-path-study.md` 10.133 fecham as lacunas de 10.131 e 10.132 e os [B] de 10.130. Em ordem:

1. Delta de P1-B1 entrou em `da0381dd`.
2. F1 entrou em `dd7bce5d`; Q1 em `73473151`.
3. B2 entrou em `de6a804a` (padrão `off`).
4. T2 entrou em `7a68be61` (padrão `locked`).

**Fila vazia para o codador:** tudo de 10.133 está no `dev`; os commits de padrão esperam o `verify` no Windows.

Já no `dev`: T1 `39539ecd`, N1 `edc89889`, N2 `71a0d1e7`, B1 `86d0cc54`, W1 `b33b1ae1`, E1 a E3.

**Não despachar:** os commits que viram padrão (T3, e os de N1, N2, B1, B2, F1, Q1 e W1). Esperam uma partida
`verify` de cada jogo com `disagree` em zero. O supervisor não desenha: a fila de 10.129 é do planejador.
