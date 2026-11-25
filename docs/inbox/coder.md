# Pedido em aberto ao codador

**Upload inline fora da trás** (`draw-path-plan.md` 32.196 e 32.198): `RasterizerVulkan::AccelerateInlineToMemory` é ~10%
da thread de trás na base nova (~3 ms por quadro), com alcance da render e disputa de trava; não existe na trás do
Fritchii. Experimento desligado, contador, modo no log (`AGENTS.md` 4.1). Antes de numerar um relato, traga o topo do `dev`.
Harnesses em paralelo: cada codador usa a sua pasta de saída (`FRAME_STATS_OUT`, `POLICY_OUT`, ...).
