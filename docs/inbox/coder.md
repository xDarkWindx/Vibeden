# Pedido em aberto ao codador

Retirada do XP-1 e do XP-2 e XP-4 entregues (`draw-path-plan.md` 32.147).


**Tempo dos harnesses (usuário, 2026-11-22):** o `tools/frame-stats-harness/run.sh` já compila um objeto por arquivo,
em paralelo e só o que mudou (planejador; do zero 3 min 50 s com 4 núcleos, mudando um header 2 min 36 s, sem mudança
8 s no `o2`). Traga o topo do `dev`. Ao iterar: `FRAME_STATS_ONLY=o2` e `FRAME_STATS_FILTER='<caso>'`; os três builds
uma vez, antes da entrega; guarde a saída num arquivo e filtre o arquivo. Item à parte, classe localizada, quando
couber: o mesmo nos outros `run.sh` com vários arquivos (`policy-harness`, `clear-cover-harness`, `cq-harness`), e o
caso `RingPublish model` (`src/tests/video_core/ring_publish.cpp`, `idle_publishes > 0`), que falhou 2 vezes em 6 no
build ASan por depender do escalonamento.

Depois do lote XP: VM-1-D2 (`gpu-contract-inventory.md` 7.10.46), devido antes do `main`. O NAF-M-D1 (32.137) saiu da
fila (32.140). Antes de numerar um relato, traga o topo do `dev` e use o número seguinte ao último.
