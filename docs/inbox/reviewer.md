# Pedido em aberto ao revisor

Delta único: `PD2-E5-B3` + `PD2-E5-B4'` (`df3e993..eec58a2`, relato `draw-path-plan.md` 32.8; fecho em 32.7). Revisar o diff de
`render_view.h` (`SamplesPostBudget`, `TryReserveStep`), `vk_rasterizer.cpp` (`TryPostDraw`, reserva antes de escrever no slot)
e do teste e mutantes de `render_view`. Só [B] volta, como delta.
