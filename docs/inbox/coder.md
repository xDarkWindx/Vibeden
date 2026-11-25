# Pedido em aberto ao codador

**Regra do `idle` da promoção** (`draw-path-plan.md` 32.201): `native_acquire_fences=idle` só efetivo num canal em que
`native_read_back` arma (canal nativo); fora dele vale `quiet`, com o log e um contador dizendo qual valeu. Teste do
lado puro (`native_acquire_fences.h`), mutantes do tocado. Antes de numerar um relato, traga o topo do `dev`.
Harnesses em paralelo: cada codador usa a sua pasta de saída (`FRAME_STATS_OUT`, `POLICY_OUT`, ...).
