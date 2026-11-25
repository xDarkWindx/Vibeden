# Pedido em aberto ao codador

**Lado de buffers do draw** (`draw-path-plan.md` 32.205): (a) `PrepareGroupedStorage` só com binding não contíguo; (b) memo
de tradução por página e reaproveitamento do `BufferId` do slot no bind de uniforme; (c) controle `walk` contra `walk`
no `verify` de `draw_handoff`. Experimentos desligados, exatos, com `verify` onde o atalho pode mudar o resultado.
Antes de numerar um relato, traga o topo do `dev`.
Harnesses em paralelo: cada codador usa a sua pasta de saída (`FRAME_STATS_OUT`, `POLICY_OUT`, ...).
