# Pedido em aberto ao codador

**Alcances da render pela trás em query e flush de memória** (`draw-path-plan.md` 32.201): com `base-nova`, a trás alcança
a render 1.535/s em query (9,7 ms/s parada) e 607/s em flush de memória (4,1 ms/s), cada um com o `SyncViewEngine`.
Experimento desligado, contador por motivo, modo no log (`AGENTS.md` 4.1). Antes de numerar um relato, traga o topo do `dev`.
Harnesses em paralelo: cada codador usa a sua pasta de saída (`FRAME_STATS_OUT`, `POLICY_OUT`, ...).
