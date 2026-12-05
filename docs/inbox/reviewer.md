# Pedido em aberto ao revisor

1. **Re-revisão do delta curto de `BW3-B1` (`critical-path-study.md` 10.240, fechando `10.239`):** `FlushPendingBw3Fallbacks()` movido de `PrepareDraw` para as entradas públicas da GPUBack (`Draw` antes de `DrawCarried`/`TryPostDraw`/`LendDraw`/`DrawDirect`, `DrawIndirect` e `DrawTexture` antes de `LendDraw` guardados por `!OnRender()`, `DispatchCompute` antes de `TryPostDispatch`, `AccessAccelerateDMA` e `AccelerateInlineToMemory` fora das travas), proibindo execução em `PrepareDraw`/Thread R e cobrindo `DrawIndirect` entregue ao render no teste.
   - GR2 (`10.231`+`10.234`+`10.237`) aprovado em `10.239` e despachado ao codador; o diff entra nesta caixa assim que fechado.

Páginas voláteis (`10.112`) aguardam F3 com os três bloqueios de `10.113`.


