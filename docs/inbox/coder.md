# Pedido em aberto ao codador

Para o supervisor, pelo roteiro de `critical-path-study.md` 10.125 ("Roteiro do supervisor"), um pacote por codador.
Usuário, 2026-11-30: desserializar independente do ganho. Todo pacote entra com o padrão no caminho de hoje.

1. **T2** de `critical-path-study.md` 10.126 (aviso de texturas depois do store, padrão `locked`): **bloqueado** por T-B1 e T-B2 (10.130). T1 entrou em `39539ecd`.
2. N1 (`edc89889`, padrão `all`) e N2 (`71a0d1e7`, padrão `sync`) no `dev`; os commits de padrão esperam o `verify`.
3. **B2** de 10.129: **parado em lacuna de contrato** (10.131), volta ao planejador. B1 entrou em `86d0cc54` (padrão `off`).
4. W1 entrou em `b33b1ae1` (padrão `refuse`). **F1 e Q1 parados** em lacuna de contrato (10.132), com o planejador.

**Fila vazia para o codador** até o planejador fechar T2, B2, F1/Q1 e o delta do P1-B1.

**Não despachar:** os commits que viram padrão (T3, e os de N1, N2, B1, B2, F1, Q1 e W1). Esperam uma partida `verify` de cada jogo
com `disagree` em zero. O supervisor não desenha: a fila de desenhos de 10.129 é do planejador.
