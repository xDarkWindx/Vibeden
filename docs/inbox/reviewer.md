# Pedido em aberto ao revisor

**Desenhos abertos para parecer em rodada única (base `dev`, pós-`9f3f80ea`):**
1. **`GR2` (`guest_read_protection=owner`, `critical-path-study.md` `10.231`):** portão `verify` passou com `0` divergências em Ocarina (~87k pág. imagem) e FE (~10,7k pág. imagem). Revisar contrato de `DecideProtection`, `RasterizerMarkRegionCached` (ordem descache → clear → protect), `ArmImageReadTraps`, desarme pós-flush por geração em `Owner` e `track_guest_read_protection`.
2. **`BW3` (`cpu_write_buffer_notice=self`, `critical-path-study.md` `10.232`):** portão `verify` passou no FE (`75,3%` sem trava, `0` divergências, `release time ~0,9%`). Revisar contrato de `Claim` pós-store em `CompleteCPUWrite` (fechando o intervalo de `10.227` por construção), fallback `ApplyDeferredCpuWrite` (incl. página de lista e `FoldClaimsInRange`), e conservação de contagem `cached_pages`.
3. **Diffs curtos pós-`a9fad6b`:** `8917577` (remoção `EDEN_UNIFORM_POOL_HASH`), `493421c` (contador de recusa por motivo em `handle_table_read=staged`, `10.226`) e `c1e75af` (experimento desligado `EDEN_EXACT_FLUSH_256=1`, `10.226`).

Páginas voláteis (`10.112`) aguardam F3 com os três bloqueios de `10.113`.

