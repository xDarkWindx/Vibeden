# Pedido em aberto ao codador

Para o supervisor, pelo roteiro de `critical-path-study.md` 10.125 ("Roteiro do supervisor"), um pacote por codador:

1. **T1** de `critical-path-study.md` 10.126 (o índice de donos de página e quem arma; comportamento igual). **Não
   despachar T2 nem T3:** T2 espera o parecer do revisor ou uma partida `verify` sem divergência.
2. **E1, E2 e E3** de `critical-path-study.md` 10.128 (um experimento e dois contadores de `AGENTS.md` 4.1: `getenv`,
   desligados, uma linha de log, sem política nem teste). E1 toca `buffer_cache.h` e `buffer_cache_base.h`; E2,
   `vk_rasterizer.cpp` e `back_thread_stats`; E3, a thread `HostTiming` em `core_timing.cpp`. T1 e E1 podem correr
   juntos; E2 depois de T1 (mesmo arquivo).

O supervisor não desenha: os consumidores 4 a 9 têm disposição em 10.128 e os desenhos que faltam são do planejador.
Dúvida que o texto não responde volta ao planejador.
