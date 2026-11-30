# Pedido em aberto ao codador

Para o supervisor, pelo roteiro de `critical-path-study.md` 10.125 ("Roteiro do supervisor"), um pacote por codador.
Usuário, 2026-11-30: desserializar independente do ganho. Todo pacote entra com o padrão no caminho de hoje.

As decisões de `critical-path-study.md` 10.133 fecham as lacunas de 10.131 e 10.132 e os [B] de 10.130. Em ordem:

1. **Delta de P1-B1** (10.133): o `on` só pula até 64 bytes; `verify` próprio do `payload_query_on_engine`.
2. **F1**, depois **Q1** (10.129, com 10.133): `FencesDelayed()` lida uma vez e passada ao `FenceManager`.
   `fence_manager.h` entra na lista de arquivos.
3. **B2** (10.129, com 10.133): posta só sem página de lista, sem alcance pedido pela guarda e sem fence atrasado.
4. **T2** (10.126, com 10.133): só o dono de texturas; dono ativo avisa antes do store, como hoje.

Já no `dev`: T1 `39539ecd`, N1 `edc89889`, N2 `71a0d1e7`, B1 `86d0cc54`, W1 `b33b1ae1`, E1 a E3.

**Não despachar:** os commits que viram padrão (T3, e os de N1, N2, B1, B2, F1, Q1 e W1). Esperam uma partida
`verify` de cada jogo com `disagree` em zero. O supervisor não desenha: a fila de 10.129 é do planejador.
