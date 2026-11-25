# Pedido em aberto ao codador

**`draw-path-plan.md` 32.192, primeiro experimento** (planejador, 2026-11-25): a entrega do draw à render numa passada
só (`GraphicsPipeline::CaptureHandles`, `RasterizerVulkan::RenderViewState::Fill`, `TryPostDraw`; perfil em 32.171 do
registro). Política desligada por padrão, contador, modo no log; o caminho antigo intacto desligado (`AGENTS.md` 4.1).
Antes de numerar um relato, traga o topo do `dev`.
Harnesses em paralelo: cada codador usa a sua pasta de saída (`FRAME_STATS_OUT`, `POLICY_OUT`, ...).
