# Pedido em aberto ao codador

```text
Papel: codador. Traga o topo do `dev` (o commit deste pedido ou posterior). A retirada do XP-1 e do XP-2 e o XP-4 estão
entregues (`draw-path-plan.md` 32.147).
Item: SL-1 e SL-2 do estudo (`critical-path-study.md` 8.4 a 8.6): a Frente acordada por evento e a liberação atrás do
fence, sem espera forçada.
Classe: experimento (`AGENTS.md` 4.1). É porte do mecanismo do `xLichx` `1d471c6`; arquivos e linhas em 8.4. As duas
peças só valem juntas (8.5 diz por que as tentativas de uma peça só falharam).
Especificação, um commit ou mais por passo:
  0. Retirar os contadores do XP-4 (`Repeat ceiling`, `repeat_ceiling.h`, o teste e os mutantes `rc-*`): já
     responderam (`draw-path-plan.md` 32.148) e custam ~12 ms por quadro em toda partida com stats `medium`.
  1. SL-1, política `front_wake=event` (padrão `sleep`). No laço da Frente, com canal suspenso e fila vazia, esperar um
     evento em vez de `sleep_for(1 ms)`. Acordam a Frente: comando novo do jogo e o latch de um canal suspenso (a
     escrita que pousa na palavra esperada, na trás ou na thread de fences). A escrita da CPU do jogo não avisa: para
     ela, a sondagem curta da referência (20 us durante 500 us, depois sono de 500 us).
  2. SL-2, política `release_landing=fenced` (padrão `at-once`):
     a. report ou liberação marcada como fence (`IsAFence`) vai sempre atrás de um fence próprio, em fila, e pousa na
        thread de fences depois do `PopAsyncFlushes` dele, haja ou não download pendente;
     b. o acquire não atendido não espera a GPU (o que `ReleaseFences(false)` faz) e o canal suspende;
     c. o pouso publica a palavra para o `acquire_answer`, acende o latch e acorda a Frente;
     d. para essas palavras o `acquire_answer` deixa de supor "o E rodou, então pousou": nota conhecida na fila
        responde (o `MetByQueued` da referência), e o publicado só vale depois do pouso.
  3. Nada em silêncio: report adiado descartado em `QueryPublication::FinishReport` (`Invalidated`, `Suppressed`) passa
     a contar, e a logar quando há canal esperando a palavra.
Em cada passo: padrão intacto; modo na linha `[Policy]`; contadores (acordadas por origem; liberações atrás de fence e
latência do pouso; esperas forçadas, que são 0 no modo novo); `docs/env-switches.md`; a seção 6.
Não fazer: mudar padrão; `if` por jogo; os passos SL-3 em diante.
Pare: no fim de SL-2, com relato.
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
