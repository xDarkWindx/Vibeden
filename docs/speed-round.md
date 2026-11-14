# Rodada de velocidade (branch `refactor-lowering`)

Doc do item desta linha: o que entra, na ordem, com o desenho, o relato e a medida de cada um. A ordem geral do
desempenho continua em `perf-ledger.md` (mapa M.2); aqui mora o que esta branch faz dela. Estado da linha:
`handoff-branch.md`.

| # | Item | Estado | Onde |
| --- | --- | --- | --- |
| V1 | **acquire nativo sem a espera forçada de fence** (política `native_acquire_fences=idle|force`) | `entregue` (`dd05584e..05b43bd8`; espera revisão do diff e o build do usuário) | V1.1 a V1.3 |
| V2 | **caminho de apagar imagem e vida da imagem apagada** (portes de `dbd9572a`, `3871de9d`; depois `75385e99`, `446c34aa`) | V2.1 `em implementação` (desenho curto do planejador); V2.2 `aberto` | V2.1 |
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

### V1.3 Relato: acquire nativo sem a espera forçada, política `native_acquire_fences` (codador, 2026-11-14; `16c577a3..05b43bd8`)

```text
Item: V1. Commits: `16c577a3..05b43bd8` (4 commits de código) e o commit deste relato, branch `speed`. Relato: `speed-round.md` V1.3.
Harnesses: policy-harness: 61 casos / 799 asserções, -O2 e ASan+UBSan, ordem declarada e sementes 11 e 12, scenarios.py verde; command-list-harness: não compila desde `84c9e69c` (preexistente, abaixo); os 2 casos novos rodaram num build de rascunho com os corpos da frente trocados por stubs: 2 casos / 24 asserções, ASan+UBSan, e o caso antigo do acquire (11 asserções) verde.
Mutações: policy-harness 13 de 13 derrubadas por asserção (8 no cabeçalho puro, 5 no registro), controle 0 de 62 e 0 de 63; wiring de `CanResumeNativeAcquire` 5 de 5 derrubadas no build de rascunho (as mesmas 5 entraram no `mutants.py` do command-list-harness).
msvc-check: msvc-check: 12 file(s): 12 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s) (base `16c577a3`).
Não compilou na nuvem: `gpu_thread.cpp`, `control/scheduler.cpp`, `back_thread_stats.cpp`, `puller.cpp` inteiro (só as funções extraídas).
Só o Windows confirma: build MSVC; Ocarina e Bananza sem travar (carga, troca de área, fechar pelo menu); `native_acquire_fences = idle` no `[Policy] effective`; `releasing fences` perto de zero; o contador novo; FPS e cauda contra o `dev` e contra `force`.
Custo esperado: caminho por acquire nativo e por volta ociosa da frente com canal suspenso; nenhum caminho por draw; medida no Ocarina e no Bananza (V1.2).
Lacunas locais decididas: abaixo.
Parei por: fim da entrega.
```

**O que mudou (verificado no diff):**

- `engines/native_acquire_fences.h` (novo, só `<cstdint>`): `Mode` (`Idle`, `Force`), `Action` (`None`, `Release`,
  `Force`), `AtAcquire(mode)` e `Suspension` (`Begin`, `OnCheck(mode, idle)`, `Forced`). `OnCheck`: `force` ou volta
  ocupada dá `None`; volta ociosa dá `Force` uma vez por suspensão e `Release` depois.
- `core/policy_registry.h`: 14ª entrada, `native_acquire_fences`, `idle` (padrão, `experimental`, "new default; A/B
  against force owed before main") e `force` (`compat`); `Snapshot::native_acquire_fences_idle`; sem apelido, sem
  `getenv`. Linha efetiva termina em `, native_acquire_fences=idle (origin: default; experimental: new default; A/B
  against force owed before main; boundary: process)`. `env-switches.md` atualizado.
- `puller.cpp`: `AcquireFencesMode()` lê a política uma vez (estático local); `ForceFencesForAcquire` é a espera forçada
  de antes, com a classificação D5 (`FenceWorkForStats`, `NoteAcquireFenceWait`) e o tempo num contador dado.
  `ProcessSemaphoreTriggerMethod`: com `force`, chama o helper com `acquire_fence_ticks` (o mesmo código de antes, na
  mesma ordem); com `idle`, `ReleaseFences(false)` e a releitura sob `acquire_fence_ticks`; ao suspender,
  `acquire_fences.Begin()`. `CanResumeNativeAcquire(dma_pusher, idle)` deixa de ser `const`: depois do `DrainBack` e
  com a palavra não satisfeita, faz o que `OnCheck` diz (`Release`: `ReleaseFences(false)` e releitura; `Force`: conta
  `acquire_idle_forced` e chama o helper com `acquire_idle_force_ticks`, e relê). `ResumeNativeAcquire` (de `Step`)
  passa `false`.
- `dma_pusher.h`: `CanResumeNativeAcquire(bool idle)`. `control/scheduler.*`: `ResumePending(gpu, idle)`; `Push` passa
  `false`. `gpu_thread.cpp`: a volta chama `ResumePending(gpu, false)` como antes; se o `TryPop` falha e ainda há canal
  pendente, chama `ResumePending(gpu, true)`; publica; se nenhum canal ficou pendente, não dorme.
- `back_thread_stats.h/.cpp`: contadores `acquire_idle_forced` e `acquire_idle_force_ticks`; a linha
  `Split drains by caller` mantém o texto e ganha no fim, exatamente:
  `. Suspended native acquires on an idle turn (V1.2): forced fence waits {:.0f}/s, {:.0f} us/s`.

**Contadores de antes (o que cada um mede agora):** `ready`, `ready after releasing fences` e `suspended` continuam
contados no acquire; com `idle`, "after releasing fences" é a palavra satisfeita depois do `ReleaseFences(false)`.
`releasing fences` (`acquire_fence_ticks`) mede só o que ainda roda no acquire: a espera forçada com `force`, a
liberação sem forçar e a releitura com `idle`. A classificação D5 (linha de `FenceWaitStats`) acompanha a espera
forçada: no acquire com `force`, na volta ociosa com `idle`; os bytes, lotes e o motivo têm o mesmo sentido.

**Threads e locks (verificado no código, `16c577a3`):** `Scheduler::Push`, `ResumePending`, `DmaPusher::DispatchCalls`
e `Step` e todo o `Puller` rodam só na thread da GPU, no laço da frente (`gpu_thread.cpp`); os envios do jogo chegam pela
fila (`gpu.cpp`, `PushGPUEntries` → `SubmitList`). O estado "já forçou" mora no `Puller` ao lado de `native_acquire` e é
dessa thread. `ResumePending` não segura lock: `scheduling_guard` só é tomado em `BindChannel` (adiado para a trás com o
split) e em `Push`/`DeclareChannel`, por instantes; a espera forçada bloqueia só a frente, como a do acquire bloqueava.
O rasterizador é usado ali só depois do `DrainBack` completo de `CanResumeNativeAcquire`: `ResumeReadyNativeChannels`
confere cada canal (dreno primeiro) antes de despachá-lo, e o despacho de um canal vem antes do dreno da conferência do
seguinte. Sem o split, `DrainBack` é vazio e o mesmo código roda.

**Lacunas locais decididas:** (1) `CanResumeNativeAcquire` deixou de ser `const` (o estado da suspensão muda na
conferência; os dois chamadores já eram não `const`); (2) o modo é lido por um estático local de `puller.cpp`, como a
política tem fronteira de processo; (3) a releitura da palavra também depois do `Release` da volta ociosa (o desenho diz
"`ReleaseFences(false)`"; reler é o que permite retomar o canal na mesma volta); (4) a espera forçada virou um helper
comum aos dois sítios, para a D5 não ter duas cópias; (5) a primeira chamada de `ResumePending` pode ter retomado
todos os canais: aí o laço também não chama a forma ociosa nem dorme.

**O que continua rodando com as estatísticas desligadas (custo, AGENTS 5.10):** por acquire nativo não satisfeito, um
`ReleaseFences(false)` (sinaliza o fence coalescido pela regra dele; no Vulkan não espera) e uma releitura da palavra, no
lugar da espera forçada; por volta ociosa da frente com canal suspenso, mais uma chamada de `ResumePending` (um
`DrainBack` com a trás já parada, uma leitura da palavra e o `OnCheck`) antes do sono de 1 ms, nos dois modos (com
`force` sem fence); a primeira volta ociosa de cada suspensão faz a espera forçada que antes o acquire fazia. Cada
consulta da política é um estático já inicializado.

**Não rodou e por quê:** `command-list-harness` (`run.sh` e `mutants.py`) como está: o binário de integração não compila
desde C-2 (`84c9e69c`), porque o `FrontState` falso do `Maxwell3D` não tem o `loop` que os corpos extraídos da frente
usam (preexistente, independente desta entrega; os erros de compilação são só esses). Os casos novos e as 5 mutações
rodaram num build de rascunho com o `integration.cpp` real e os quatro corpos da frente trocados por stubs que lançam
(os 3 casos da frente falham ali, como esperado). O sítio do acquire (`ProcessSemaphoreTriggerMethod`) não é coberto por
nenhum harness (é stub no command-list-harness); a decisão dele é o `AtAcquire` puro, e `Begin()` ao suspender também
só tem o build do Windows. `mutants.py` completo do policy-harness: só as 13 mutações novas e o controle rodaram (as
outras não tocam código mudado). Split ativo no harness: os casos rodam sem o split (`DrainBack` vazio). OpenGL: sem
mudança de comportamento (o `ReleaseFences(false)` dele ainda espera, `FenceManager::WaitPendingFences` com
`can_async_check` falso). Windows, jogo, A/B.

**Achado lateral:** o command-list-harness está quebrado desde `84c9e69c` (acima); a correção é dar ao `FrontState`
falso um `FrontInstanceLoop::Tracker` (`front_instance_loop.h` inclui o `maxwell_3d.h`, que no harness é o falso), fora
do escopo desta entrega. Anotado no `README.md` do harness.

### V1.4 Leitura do planejador sobre a entrega de V1 (2026-11-14; `dd05584e..0a0019a8`)

- **Conferido (verificado, lido no diff de `b1f364ea`):** em `force` o acquire usa o mesmo código de antes, agora no helper
  `ForceFencesForAcquire`; em `idle` o acquire chama `ReleaseFences(false)` com o argumento explícito; a suspensão começa
  (`acquire_fences.Begin()`) onde `native_acquire` é posto; a forma ociosa só é chamada pelo laço da frente quando o
  `TryPop` falha, e o laço não dorme se nenhum canal ficou pendente; `Scheduler::Push` e `Puller` passam a forma não
  ociosa. Rodado pelo planejador: `msvc-check` sobre `16c577a3` (12 de 12 conferidos, 0 achados), `policy-harness/run.sh`
  verde, `code_index --check` 0 problemas, `test_perf_report.py` OK. Casos e mutações: do relato V1.3.
- **Aceito:** a releitura da palavra também depois do `ReleaseFences(false)` da volta ociosa; o dreno e a leitura a mais
  por volta ociosa também em `force` (o estado ocioso com canal suspenso soma ~3 ms por segundo nas partidas guardadas);
  o OpenGL sem mudança (lá o `ReleaseFences(false)` ainda espera).
- **Achado do relato, fora desta entrega e que vale para o `dev`:** o `command-list-harness` não compila desde `84c9e69c`
  (C-2): o `FrontState` falso do `Maxwell3D` não tem o `loop`. Os casos novos da fiação rodaram num build de rascunho. Um
  harness que não compila não protege nada: consertá-lo é item próprio (avisar quem cuida do `dev`).
- **Sem revisão do papel revisor.** **A/B devido:** Ocarina e Bananza, esta branch contra o `dev` no mesmo dia e contra
  `EDEN_POLICY=native_acquire_fences=force`.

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

### V2.1 Desenho curto: o caminho de apagar imagem (portes próprios de `dbd9572a` e `3871de9d`, Eglantine pelo Fritchii; classe localizada)

**Problema (verificado pelo levantamento no código, `history/speed-survey-2026-11-14.md` 15; medido no log `212152`):** cada
imagem apagada (a) carimba `CORRUPT_ID` nas tabelas `image_view_ids` de todos os canais, porque `ENABLE_VALIDATION` é
`true` em release nos dois backends; (b) faz `DescriptorTable::Invalidate` zerar o bitmap inteiro na hora; (c) em
`RemoveImageViewReferences` varre as `image_views` de cada canal ativo procurando a view. O coletor apaga 89 imagens por
segundo no trecho jogado do Ocarina (até ~230 andando, `gpu-contract-inventory.md` 7.10.29). A referência mediu 362 µs e
50 a 130 µs por imagem nesses dois pontos, noutro jogo; **o nosso custo por imagem não foi medido** e é a primeira coisa
que a entrega mede.

**Mecanismo.**
1. **Medida primeiro, em commit próprio:** tempo e contagem do caminho de apagar na linha de estatísticas da resolução de
   views (só com as estatísticas ligadas), para o antes e o depois saírem do mesmo instrumento.
2. **Carimbo só em build de depuração** e **`Invalidate` preguiçoso** (marca a tabela e zera o bitmap no próximo `Read`),
   como `dbd9572a`. O que protege o uso de id velho continua sendo a invalidação da tabela, que não muda de efeito.
3. **Índice reverso** view → (canal, descritor), preenchido onde a view entra em `image_views`, usado por
   `RemoveImageViewReferences` no lugar da varredura, como `3871de9d`; canal inativo é pulado como hoje.
4. Sem política: não é escolha de comportamento (o resultado de cada `Read` e de cada remoção é o mesmo). Se o codador
   achar um caso em que o resultado observável muda, para e reporta.

**Prova.** `DescriptorTable` é cabeçalho de molde: diferencial da forma preguiçosa contra a de hoje, em sequências
aleatórias de `Read`, escrita de memória e `Invalidate` (mesmo par `(descritor, is_new)` em todo `Read`). O índice
reverso como estrutura pura, contra a varredura de hoje como oráculo, em sequências aleatórias de inserir, remover e
trocar de canal. Mutações ditas. `texture_cache.h` não compila na nuvem: `msvc-check`, CRLF preservado.

**O que não muda:** quando a imagem morre (isso é V2.2, `446c34aa`, com desenho próprio porque muda a vida da imagem), os
limiares do coletor, o que é apagado. **Windows:** a linha nova de custo por imagem apagada antes e depois, no Ocarina
andando; quedas por minuto contra o `dev`. **O que derrubaria:** o custo medido por imagem já ser pequeno aqui (aí o
ganho é nenhum e o item fecha só com a medida).

