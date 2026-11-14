# Rodada de velocidade (branch `refactor-lowering`)

Doc do item desta linha: o que entra, na ordem, com o desenho, o relato e a medida de cada um. A ordem geral do
desempenho continua em `perf-ledger.md` (mapa M.2); aqui mora o que esta branch faz dela. Estado da linha:
`handoff-branch.md`.

| # | Item | Estado | Onde |
| --- | --- | --- | --- |
| V1 | **acquire nativo sem a espera forçada de fence** (política `native_acquire_fences=idle|force`) | `desenho fechado` (pré-revisão do planejador; sem revisão do papel revisor) | V1.1 a V1.3 |
| V2 | **caminho de apagar imagem e vida da imagem apagada** (portes de `dbd9572a`, `3871de9d`, `75385e99`, `446c34aa`) | `aberto`; desenho depois de ler os diffs | V2 |
| V3 | **pequenos e locais**: sem submit vazio (`c338269b`), `TickWork` com atômico (`bc83af56`), sem envio do alvo de profundidade limpo maior que a cor (`f93124a6`, EXP56), staging de upload mantido (`7d75f913`), sem `VkPipelineCache` próprio em NVIDIA e AMD (`70b39fe1`) | `aberto` | V2 |
| V4 | medida de carga e engasgo de shader (P7): o que os relatórios de 10 s de `TranslationReport` já dão e o que falta (compute, etapas, cache em disco) | `aberto` | V4 |
| V5 | fixar a frente e a trás cada uma num núcleo físico inteiro (`bcb57076`, `e9a04cc5`; só Windows) | `aberto`; ler o diff antes | V2 |
| V6 | acquire conferido sem dreno (`CheckWithoutDrain` da referência; C-3 do mapa) | `aberto`; depois de V1 medido | V1.2, último parágrafo |
| — | grandes, com ganho medido lá, para depois do primeiro pacote: leitura de DMA de macro sem dreno (`526b9f24`, 46,5 → 52,3 FPS), read-back assíncrono (`f00e2692`), dispatches dimensionados pela GPU (`3606d26f`), alvo substituído que morre cedo e pool de imagens (`8921f9ba`, `4f68b8a0`), leituras do jogo sem os mutexes dos caches (`a34e72fe`) | `aberto` | V2 |

## V1. Acquire nativo sem a espera forçada de fence

### V1.1 Problema (medido nas partidas guardadas e verificado no código, `6309ff50`)

`Puller::ProcessSemaphoreTriggerMethod` (`engines/puller.cpp`), num acquire de canal nativo que não está satisfeito depois
do `DrainBack`, chama `rasterizer->ReleaseFences(true)`: `FenceManager::WaitPendingFences(true)` cria um fence e **bloqueia
a frente até a GPU do host terminar tudo o que foi submetido**; só depois relê a palavra e, se continuar não satisfeita,
suspende o canal. Com a trás já drenada, as duas threads ficam paradas esperando a GPU.

**Medida (contadores `Native acquires` do relatório da thread de trás, todas as partidas de `docs/logs/` que os têm; soma das
taxas por relatório):**

| Jogo | Partidas | Relatórios | Satisfeitos pela espera | Suspensos mesmo assim | Tempo na espera, ms por segundo (mín. / mediana / máx.) |
| --- | --- | --- | --- | --- | --- |
| Ocarina | 28 | 768 | **7** | **126.449** | 38 / 107 / 292 |
| Bananza | 4 | 85 | 0 | 4.323 | 42 / 59 / 165 |
| Fire Emblem, Pokopia, Mario Tennis | 13 | — | — | 0 (não suspendem) | 0 |

Na partida mais recente do Ocarina no trecho jogado (`212152`, janela de 169 a 221 s): 171 suspensões por segundo,
`releasing fences 220409 us/s`, ou seja **7,8 ms dos 35,2 ms de cada quadro (22%)** com a frente bloqueada na GPU; o
contador irmão `Wait(tick) on other threads` dá 255 ms/s. Depois da suspensão o canal volta quase na hora (`sleeping on
suspended channels` 3,4 ms/s): quem satisfaz a palavra chega logo, e não é a GPU.

**Por que a espera não adianta (verificado no código, e é o que a referência diz).** O laço da frente
(`gpu_thread.cpp`) retoma o canal suspenso em `Scheduler::ResumePending`, depois de processar o próximo comando da fila do
jogo. As liberações que satisfazem esses acquires vêm de **listas de comando de outro canal, ainda não processadas**
(`Acquires the drain satisfied, by the last release there: compute QMD 373/s, compute QMD add 605/s`), ou da CPU do jogo.
Nenhuma espera pela GPU as adianta. O Lichii (`87d84d5`, `engines/puller.cpp`) descreve o mesmo padrão: "Switch 2 waits on
semaphores the CPU (or another channel) releases, e.g. once it has written the commands this channel runs next: suspend
the channel until the value is met".

**Retirado (planejador, no mesmo dia, antes de qualquer código):** a primeira versão deste parágrafo dizia que a referência
não tem espera bloqueante pela GPU nesse caminho. **Está errado.** O `ReleaseFences(dma_pusher)` dela é
`GpuSplit::Run(…rasterizer->ReleaseFences()…, DrainSite::FenceRelease)`, e o padrão do parâmetro é `force = true` (lá e
aqui, `rasterizer_interface.h`): ela também força os fences, pela trás e com dreno, antes de suspender. O que ela tem a
mais fica antes: `CheckWithoutDrain` deixa passar sem dreno a maior parte dos acquires (V3), e o `0d8c7444` pula o dreno de
`FenceRelease` quando a trás não tinha nada a soltar. O motivo que o comentário dela dá para soltar fences na espera é o
caso de operações de fence atrasadas (modos exatos): "a release queued after the acquire released the fences waits in the
caches for the next fence. With every channel waiting none comes". Ou seja, a espera forçada serve para quando **nenhum
canal anda**; V1 a mantém exatamente nesse caso. **V1 passa a ser criação nossa, apoiada na nossa medida, não paridade
com a referência** (`AGENTS.md` 4: referência não é teto; aqui ela paga o mesmo custo).

**Grau:** as contagens são medidas (uma soma por partida, instrumento nosso, D5 de `ocarina-walk-design.md` 37); o motivo
é verificado no código das duas árvores; **o ganho no quadro é hipótese** (teto: os 7,8 ms; a GPU ainda tem de fazer o
trabalho, e parte da espera pode reaparecer no fim do quadro). `ocarina-walk-design.md` 37 tinha lido que só as esperas
"quietas" (28%) eram o caso seguro; a leitura de hoje é mais larga porque o que decide não é o que a espera entrega, é que
ela nunca satisfaz o acquire que a pediu, e o que ela entrega chega de qualquer modo pela ordem dos fences.

### V1.2 Desenho fechado (classe contrato: muda o momento em que a frente espera a GPU; criação nossa, com o padrão de liberação por outro canal confirmado no Lichii `87d84d5`)

Política L4 `native_acquire_fences=idle|force`, lida uma vez por sessão; padrão **`idle`** nesta branch.

- **No acquire não satisfeito (`ProcessSemaphoreTriggerMethod`), modo `idle`:** no lugar de `ReleaseFences(true)`, um
  **`ReleaseFences(false)`** (o argumento é obrigatório: o padrão do parâmetro é `true`; sem forçar ele só sinaliza o
  fence coalescido pela regra dele, e a thread de fences do Vulkan solta os que a GPU termina), relê
  a palavra uma vez como hoje e, se não satisfeita, suspende. A frente continua usando o rasterizador só depois do
  `DrainBack` completo, como hoje (`AGENTS.md` 4).
- **Enquanto o canal está suspenso:** `Scheduler::ResumePending` ganha a informação "a fila do jogo está vazia". O laço da
  frente (`gpu_thread.cpp`) continua chamando-o a cada volta como hoje; **só quando o `TryPop` falha** (não há outro
  comando do jogo para processar) ele o chama na forma ociosa, antes do `sleep` de 1 ms. Na forma ociosa,
  `Puller::CanResumeNativeAcquire`, depois do `DrainBack` e de a palavra continuar não satisfeita, faz **uma vez por
  suspensão** a espera forçada de hoje (`ReleaseFences(true)`) e relê a palavra; nas voltas ociosas seguintes da mesma
  suspensão, `ReleaseFences(false)`. Se o canal deixou de estar pendente, o laço não dorme.
- **O que isso garante:** todo estado alcançável antes continua alcançável. A espera forçada não some: muda de "a cada
  acquire não satisfeito" para "quando o canal está suspenso e a frente não tem mais nada do jogo para processar". No
  padrão medido (outro canal libera) a fila não está vazia e a espera não acontece; num jogo em que a liberação dependa
  da GPU terminar, a fila fica vazia e a espera acontece como hoje, na volta seguinte.
- **O que não muda:** a ordem da fila de fences e o que cada fence entrega (downloads, lotes de query, operações), só o
  momento; o acquire satisfeito de imediato; o caminho do Switch 1 (`acquire_source`); `force` reproduz o código de hoje
  nos dois sítios. Sem `getenv`. Vale também sem a divisão frente/trás (`DrainBack` é vazio lá).
- **Leitores do que a espera entregava:** leitura de memória por macro continua exata (dreno e `FlushRegion` próprios);
  leitura da CPU do jogo já é a concessão `learned` (não força nada); as queries têm o flush delas.
- **Decisão pura, com teste:** `engines/native_acquire_fences.h` (sem dependências): o modo, a ação no acquire (forçar ou
  soltar sem forçar) e a ação na volta ociosa em função de "já forçou nesta suspensão". Casos que caem sem o código
  (mutação dita), num harness existente; a política no `policy-harness` como as outras.
- **Estatística (só com as estatísticas ligadas), acrescentada à linha `Split drains by caller`, sem mudar o texto que
  existe:** esperas forçadas na volta ociosa por segundo e o tempo delas; os contadores de hoje (`ready after releasing
  fences`, `releasing fences`) continuam e passam a medir só o que sobrou.
- **Não compila na nuvem:** `gpu_thread.cpp` e o que o `msvc-check` disser; `puller.cpp` e `control/scheduler.cpp`
  conforme o harness que existir. `msvc-check` sobre a entrega, 0 achados.
- **Windows, o que a rodada mostra:** `native_acquire_fences = idle` na linha `[Policy] effective`; no Ocarina e no
  Bananza, `releasing fences` perto de zero, o contador novo, FPS e cauda contra o `dev` no mesmo dia e contra
  `EDEN_POLICY=native_acquire_fences=force`; nenhum travamento na carga, na troca de área nem no fechar pelo menu.
- **Modo de fence com operações atrasadas (GPU `High`):** uma liberação que espera o próximo fence pode demorar até a
  regra do fence coalescido (4 ms ou 256 sinais) quando a fila do jogo nunca esvazia; com a fila vazia, a espera forçada
  da volta ociosa a solta como hoje. O usuário roda em `Low`, em que a operação roda ao ser gravada.
- **O que derrubaria:** canal que fica suspenso por tempo visível (travada, tela parada) com `idle` e não com `force`;
  o contador da volta ociosa alto num jogo (aí a liberação depende da GPU e o ganho ali é zero, sem perda); nenhuma
  mudança no tempo de quadro (aí a espera só mudou de lugar e o limite é a GPU).

**V3, depois de V1 medido:** a referência ainda evita o próprio dreno quando a palavra não pode ter sido escrita pela GPU
e não há escrita de semáforo na fila da trás para ela (`CheckWithoutDrain`). São os nossos 2.668 drenos por segundo de
`semaphore acquire` (299 ms/s de frente esperando, que em boa parte é tempo de trabalho da trás). Pede saber o que está
na fila (contrato maior); fica para depois da medida de V1.

## V2. O levantamento dos portes (subagente de leitura, 2026-11-14; relato inteiro em `history/speed-survey-2026-11-14.md`)

Dezesseis candidatos de `perf-ledger.md` 6 e 6.1 lidos no diff da referência (Fritchii `v5.8.4`, com o estado no Lichii
`87d84d5`) e conferidos contra esta árvore por `grep` e leitura. **Grau: relato; o planejador conferiu só o que está dito
abaixo como conferido.** Resumo do que muda a fila:

- **Não temos, pequenos e locais** (viram V2 e V3): os da tabela do topo. O de maior efeito provável na cauda é o
  caminho de apagar imagem: aqui o carimbo `CORRUPT_ID` sobre as tabelas de todos os canais roda em release
  (`ENABLE_VALIDATION` é `true` nos dois backends) e `RemoveImageViewReferences` varre as tabelas; a referência mediu
  362 µs → 3,7 µs por imagem apagada, e o nosso coletor apaga 89 imagens por segundo no trecho jogado do Ocarina, com a
  memória de textura acima do "esperado" o tempo todo (12.342 MiB usados, 11.800 esperados, 13.438 críticos; partida
  `212152`, relatório lido pelo planejador).
- **Já temos, por mecanismo nosso:** a escrita de registrador repetida descartada na frente (`9b8b6fdd`; o relato diz
  "igual", não conferido pelo planejador), a cópia de alias que cobre o envio (P-2a), o cache de faixa contígua.
- **Não se aplicam:** dreno por entrada de command list (nunca tivemos), ritmo de leitura de arquivo (não existe aqui).
- **Conferido pelo planejador:** o parâmetro de `ReleaseFences` tem padrão `true` nas duas árvores (V1.1); os números
  da partida `212152`; `Vulkan worker: 601 submits/s` hoje (os 4.840 de `perf-ledger.md` 6 são de antes dos fences
  coalescidos), logo o ganho do submit vazio aqui é menor que o citado lá.
- **Os de teto do coletor** (`669751e2`, `78f38e07` sobem; `c43b2932`, `5b970411` baixam) empurram em sentidos opostos e
  dependem de quanto a memória cai com o resto: ficam para depois da medida de V2.

