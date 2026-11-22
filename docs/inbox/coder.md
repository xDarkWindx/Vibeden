# Pedido em aberto ao codador

**XP-1 e XP-2 entregues (32.141); XP-3 C2-1 a C2-4 entregues (32.142); o C2-5 espera decisão (32.142).**

```text
Papel: codador. Traga o topo do `dev` (o commit deste pedido ou posterior). As regras mudaram em `5c61ed2f`: leia
`AGENTS.md` 4.1 e `docs/roles/coder.md` 1 antes de começar.
Item: lote XP, três experimentos de desempenho do Ocarina.
Classe: experimento (`AGENTS.md` 4.1), sem desenho fechado.
Especificação: `draw-path-plan.md` 32.140 (o quê, a referência e a política de cada um). O que já foi levantado do
nosso código está em 32.116 (1A e 1B) e 32.136 (C2-1 a C2-5). Ordem, cada experimento atrás da sua política:
  1. XP-1: `native_acquire_fences=posted`.
  2. XP-2: `acquire_answer=direct`.
  3. XP-3: C2-1 a C2-5, só com `render_thread=on`.
Em cada um: com a política no padrão, o caminho de hoje fica intacto; o modo aparece na linha `[Policy]`; um contador
de quando o modo age (esperas evitadas, suspensões sem dreno, retomadas pelo latch); a linha em
`docs/env-switches.md`; a seção 6 (`msvc-check` com 0 achados e os harnesses da área). Teste do mecanismo e mutação
ficam para a promoção. Lacuna de thread, dono ou lifetime não para: decida do jeito mais simples que funciona e
liste na entrega. Se XP-1 e XP-2 não se separarem sem custo, entregue juntos e diga por quê.
Não fazer: mudar padrão; `if` por jogo; copiar arquivo inteiro da referência (porta-se o mecanismo, não a árvore).
Pare: no fim de XP-2, com relato, para o usuário já medir; XP-3 vem em outra entrega. Antes disso, só se não der para
manter o caminho antigo intacto com a política desligada.
Resposta: modelo 4.2, mais a lista das lacunas decididas.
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
