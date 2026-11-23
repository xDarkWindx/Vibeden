# Pedido em aberto ao codador

```text
Papel: codador. Traga o topo do `dev` (o commit deste pedido ou posterior).
Item: retirada do XP-1 e do XP-2, e XP-4, dois contadores de teto (`draw-path-plan.md` 32.145).
Classe: experimento e diagnóstico (`AGENTS.md` 4.1); nenhum muda comportamento.
Especificação, um commit cada:
  1. Retirar os dois experimentos que caíram (32.145, 32.146): `acquire_answer=direct` (XP-2) e
     `native_acquire_fences=posted` (XP-1, inclusive a correção de `57854473`): código, política, linhas de stats,
     `env-switches.md`. Fica o alarme de 2 s (`[AcquireAlarm]`), sem os campos que só existiam para os dois modos.
  2. Contador A, draws repetidos. Só com as estatísticas ligadas (grupo novo ou `work`, nível `medium`): por draw, uma
     assinatura do que a trás resolve (chave do pipeline; handles de textura e sampler capturados; ligações de cbuf e
     de storage, endereço e tamanho; vértices e índices, endereço, tamanho e formato). Linha por janela: draws por
     quadro e a fração cuja assinatura estava no conjunto do quadro anterior, no total e por parte (só pipeline, só
     texturas, só buffers), para se saber qual parte quebra a repetição.
  3. Contador B, command lists repetidas. Idem na Frente: por lista submetida, hash do conteúdo; linha por janela com
     palavras por quadro e a fração em listas cujo hash estava no conjunto do quadro anterior, mais a fração das
     palavras que são chamadas de macro.
  Os dois: custo zero com as estatísticas desligadas além do teste de "ligado"; a linha declara a própria
  interferência (`AGENTS.md` 5.9).
Não fazer: nenhum cache nem atalho ainda; o mecanismo só abre se o teto justificar (70% ou mais).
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
