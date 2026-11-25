# Pedido em aberto ao codador

**Travamento ao fechar com armadilhas de leitura e retirada de `render_catch_ups`** (`draw-path-plan.md` 32.208). (1) Achar
quem espera no desligamento com `native_read_back=trap-async|trap-early` (hipótese: thread do jogo presa no tick de uma
leitura de volta que não é mais submetida) e corrigir sem falha silenciosa; (2) apagar `render_catch_ups` (empate).
Antes de numerar um relato, traga o topo do `dev`.
Harnesses em paralelo: cada codador usa a sua pasta de saída (`FRAME_STATS_OUT`, `POLICY_OUT`, ...).
