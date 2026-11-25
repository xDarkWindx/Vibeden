# Pedido em aberto ao codador

**Defeitos de vida da sessão e retirada de `gsn` e `upm`** (`draw-path-plan.md` 32.212): (1) o crash ao parar a emulação
(escrita em `Scheduler::InvalidateState` a partir de `~RasterizerVulkan` → `WaitWorker`); (2) o travamento na abertura
(`CoreTiming::Reset` → `join` da `HostTiming`); (3) apagar `grouped_storage` e `uniform_page_memo`. Antes de numerar um
relato, traga o topo do `dev`.
Harnesses em paralelo: cada codador usa a sua pasta de saída (`FRAME_STATS_OUT`, `POLICY_OUT`, ...).
