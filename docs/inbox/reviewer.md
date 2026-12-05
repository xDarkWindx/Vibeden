# Pedido em aberto ao revisor

1. **Revisão do diff de `GR2` (`guest_read_protection=owner`, commits `eb13ab2` e `c418544`, relato `critical-path-study.md` 10.241; desenhos `10.231`+`10.234`+`10.237`, aprovado em `10.239`):** ativação opt-in (`blanket` segue padrão), `DecideProtection` unificado (Vulkan/OpenGL/Null, arena `fastmem` por processo, NCE), proteção seletiva por página com recache só em corridas desarmadas (`ProtectCachedRegionWithTraps`/`ForEachUnarmedRun`), ordem estrita de descache (`PageType -> ClearReadTrapPages -> Protect(Read|Write)`), desarme pós-flush conjunto de todas as vistas de dispositivo, conclusão de leitura de imagem após `SwizzleImage` com `Blanket` preservado (`from_cpu_read`, `textures_checked`) e linha `Guest read protection (owner)`. Verificação dirigida: `32/32` mutantes mortos, `msvc-check` 15/15 com 0 achados, `stats-sites` 0 problemas.
2. **Re-revisão do delta curto de `BW3-B1` (`critical-path-study.md` 10.240, fechando `10.239`):** `FlushPendingBw3Fallbacks()` movido de `PrepareDraw` para as entradas públicas da GPUBack (`Draw` antes de `DrawCarried`/`TryPostDraw`/`LendDraw`/`DrawDirect`, `DrawIndirect` e `DrawTexture` antes de `LendDraw` guardados por `!OnRender()`, `DispatchCompute` antes de `TryPostDispatch`, `AccessAccelerateDMA` e `AccelerateInlineToMemory` fora das travas), proibindo execução em `PrepareDraw`/Thread R e cobrindo `DrawIndirect` entregue ao render no teste.

Páginas voláteis (`10.112`) aguardam F3 com os três bloqueios de `10.113`.



