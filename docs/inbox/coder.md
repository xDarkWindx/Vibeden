# Pedido em aberto ao codador

**Delta do lote XP entregue (`draw-path-plan.md` 32.144): alarme e correção do travamento.**

```text
Papel: codador. Traga o topo do `dev` (o commit deste pedido ou posterior).
Item: delta do lote XP: o travamento de XP-1 com XP-2 (`draw-path-plan.md` 32.143).
Classe: experimento (`AGENTS.md` 4.1).
Especificação:
  1. Alarme (vale para os dois modos e para o padrão): canal suspenso num acquire nativo por mais de 2 s escreve um
     erro no log, uma vez por suspensão, com canal, palavra, valor lido e esperado, modo das duas políticas, se há
     release adiado pendente, o estado do gerente de fences e se o latch existe. Sem depender das estatísticas.
  2. Ache o travamento. Hipótese de 32.143, a conferir: release adiado à espera de um fence que ninguém pede de novo.
     Se for isso: enquanto houver canal suspenso e release adiado pendente, a Frente pede o fence a cada turno
     ocioso e a cada abertura da válvula de 1 ms, não uma vez por suspensão.
  3. Se não der para provar a causa pelo código, entregue só o alarme: a partida seguinte diz.
Não fazer: mudar padrão; mexer no C2-5 (`parado`, 32.143).
Pare: no fim da entrega.
Resposta: modelo 4.2.
```

**Tempo dos harnesses (usuário, 2026-11-22):** o `tools/frame-stats-harness/run.sh` já compila um objeto por arquivo,
em paralelo e só o que mudou (planejador; do zero 3 min 50 s com 4 núcleos, mudando um header 2 min 36 s, sem mudança
8 s no `o2`). Traga o topo do `dev`. Ao iterar: `FRAME_STATS_ONLY=o2` e `FRAME_STATS_FILTER='<caso>'`; os três builds
uma vez, antes da entrega; guarde a saída num arquivo e filtre o arquivo. Item à parte, classe localizada, quando
couber: o mesmo nos outros `run.sh` com vários arquivos (`policy-harness`, `clear-cover-harness`, `cq-harness`), e o
caso `RingPublish model` (`src/tests/video_core/ring_publish.cpp`, `idle_publishes > 0`), que falhou 2 vezes em 6 no
build ASan por depender do escalonamento.

Depois do lote XP: VM-1-D2 (`gpu-contract-inventory.md` 7.10.46), devido antes do `main`. O NAF-M-D1 (32.137) saiu da
fila (32.140). Antes de numerar um relato, traga o topo do `dev` e use o número seguinte ao último.
