# Plano: dados que a GPU produz (Bananza) sem custo para o Fortune's Weave

**Estado (2026-11-14): a bissecção do High achou a parte que desenha o chão do Bananza (seção 14).** **Estado (2026-11-09).** Seções 0 a 8: o plano (primeiro diagnóstico, depois o consumidor de command lists), com três
revisões (9 a 11). O que já saiu dele: o harness de contratos no modelo (`tools/gpu-contract-harness`, seção 11), o diagnóstico
`EDEN_LIST_DIAG` (`list-diag-design.md`) e a fatia A3/A4 em diagnóstico (seção 13: `aprovado`; falta o Windows,
`handoff-planner.md` 3). A seção 12 são os requisitos que este plano passou ao T4 (`t4-coherence-fix-plan.md`;
`gpu-contract-inventory.md` 7.1). Não começaram: o harness com `DmaPusher` e puller reais, a espera real do acquire de
syncpoint, o consumidor da 4.2 e a decisão sobre o `6d3dd9a` (seção 5, passos 4 a 7). A releitura de macro continua opt-in
(`EDEN_NX2_MACRO_REFRESH`). **Leitura da seção 13:** o desenho fechado é 13.13, que manda ler 13.1 a 13.10 com as decisões
dele; 13.15 fecha a rota NI de 13.14; relatos em 13.16 e 13.19; pareceres em 13.18 e 13.20 (delta aprovado, sem [B]).

| Item atual | Estado | Quem age | Parecer |
| --- | --- | --- | --- |
| Consumidor de command lists GPU, seção 15 | `bloqueado`; CL-B5 (produto); diffs 48 e contadores aprovados, padrão `off`; recusas de shaders com S17-B1 | planejador; codador (S17); usuário (Windows) | 15.46, 15.55; `native-shader-gaps.md` S17.7 |

Escrito em 2026-11-05 sobre `6d3dd9a` (branch `claude/peaceful-sagan-f9xjx7`). Nenhum jogo foi rodado para
este plano: tudo vem da leitura do código deste fork, do Eglantine (`Djihads80/Eglantine`, `nx2` em `e736dfd`)
e do Lichii (`zortos293/Lichii`, `nx2` em `8813b44`).
Graus de certeza: **verificado** (lido no código), **medido** (número de um commit ou doc, não reproduzido
aqui) e **hipótese**.

**Revisão 1 (2026-11-05):** incorpora a revisão estática feita sobre `af61d42`. As afirmações dela foram
conferidas no código; o que mudou está na seção 9, e as seções 0, 2, 3.1, 4.1, 5 e 7 foram corrigidas no
lugar. A principal mudança: a opção "aprendida" para command lists saiu, e o teste virou diagnóstico.

**Revisão 2 (2026-11-05):** incorpora a segunda revisão, sobre `ba797e4`, conferida no código. O que mudou
está na seção 10; as seções 0, 4.1, 4.2, 5, 6 e 7 foram corrigidas no lugar. A principal mudança: as
dependências de host precisam ser satisfeitas, não só processadas, e o consumidor só vem depois de casos
dirigidos.

**Revisão 3 (2026-11-05):** incorpora o resultado do harness dos contratos (`tools/gpu-contract-harness/`,
tarefa T1) e a revisão dele. O que mudou está na seção 11; as seções 4.2, 5 e 7 foram corrigidas no lugar.
A principal mudança: `exact-drain` passa a ser a regra exata e o padrão do consumidor; a regra "depois de
dependência satisfeita" vira otimização condicionada, desligada por padrão.
Atualização (mesma data): o item 2 da 4.2 separa o valor do syncpoint, o processamento do produtor pela
trás e a conclusão na GPU, e corrige quando o host sobe (seção 11, linha 9).

Este plano é o primeiro caso concreto de `docs/architecture-plan.md`. O desenho daqui segue aquele.

## 0. Resumo

1. **Problema do Bananza:** o terreno destrutível some em Fast. Com a releitura dos parâmetros de macro
   (`EDEN_GPU_HIGH_PARTS=1`) ele aparece, mas **preto**. Em Accurate ele aparece certo.
2. **O 6d3dd9a liga a releitura em todo jogo de Switch 2** e, para isso, tira as macros da thread da frente
   (verificado: `gpu_split.cpp:102-103`; a variável vale para o processo todo). No FE a thread de trás é o
   gargalo. Esse custo **ainda não foi medido**.
3. **Hipótese:** parte das command lists que o Bananza executa é produzida pela GPU, e a versão que chega ao
   parser em Fast é anterior ao produtor. O código tem **três fontes** de palavras para uma entrada
   (verificado, `dma_pusher.cpp:141-163`):
   - **snapshot da submissão** (`submitted_words`), o caso comum;
   - **memória atual sem flush** (`UnsafeRead`), quando a entrada é retomada depois de um acquire
     (`command_resume_offset != 0`) ou não tem snapshot;
   - **memória atual com flush** (`SafeRead`), só com split desligado e DMA Safe (ou Accurate).
   Ler "ao vivo" não quer dizer coerente com a GPU: a segunda fonte pode ler bytes velhos (o host ainda não
   devolveu o que a GPU escreveu) ou novos demais (o jogo já reaproveitou a memória para o frame seguinte,
   que é o motivo do snapshot, `nvhost_gpu.cpp:392-397`).
   A hipótese **não está demonstrada**: falta saber quais palavras o Bananza produz, quem as escreve e que
   versão chega ao parser.
4. **Proposta:** primeiro um build de diagnóstico que compara, por entrada, as palavras usadas com a versão
   coerente e diz o que difere (seção 4.1), e casos dirigidos num harness (4.1.4). Só depois vem o consumidor
   (seção 4.2), sem execução especulativa de comandos; ele só pode ser chamado de exato quando os casos
   dirigidos passarem.

## 1. Restrições

- **Segurança antes de desempenho, com orçamento (diretriz do usuário, 2026-11-05).** Uma pequena regressão
  no FE é aceitável em troca de algo mais seguro e agnóstico, dentro do orçamento de
  `docs/architecture-plan.md`, seção 12.1 (proposta: até 5% de draws/s por item). A praça está em ~20 FPS
  porque a thread de trás trabalha ~43 ms por frame (`docs/back-thread-split-plan.md`, 3.14); o modo 2 do
  split existe para tirar as macros dela, e o custo de cada passo continua medido.
- **No FE, este fork é bem mais rápido que os forks de origem.** O usuário testou o Eglantine e o Lichii:
  no pior ponto da praça, ~14 FPS lá contra ~21 aqui (2026-11-05; versões e configurações não registradas).
  Os forks servem de referência do que o Bananza precisa, não de desenho. Nada deles entra no caminho do FE
  sem A/B aqui.
- Nada ligado por título. O FE é protegido por **classificação correta** (o caminho caro só roda onde a
  GPU produziu os dados), não por aceitar dados possivelmente velhos.
- Toda mudança traz contador no `EDEN_BACK_THREAD_STATS`, variável para desligar e medição de draws/s na
  praça e no palácio com as estatísticas desligadas.

## 2. O que este fork faz hoje (verificado)

| Ponto | Código | Comportamento |
| --- | --- | --- |
| Fonte das palavras de uma entrada | `dma_pusher.cpp:141-163` | Três fontes (seção 0, item 3). Existe ainda a lista de prefetch, executada da cópia própria (`:101-107`). |
| Snapshot | `nvhost_gpu.cpp:392-406` | Só em canais com ABI nativa. Feito porque o jogo reescreve memória de comandos já submetida quando roda à frente da GPU emulada. |
| Parâmetros de macro escritos pela GPU | `dma_pusher.cpp:121-138`, `maxwell_3d.cpp:266` | `IsMemoryDirty` quando os parâmetros começam numa entrada nova; `RefreshParametersImpl` relê com flush. Só na thread de trás. |
| 6d3dd9a | `accuracy_parts.h`, `gpu_split.cpp:102-103` | Releitura em todo título nativo; macros fora da frente. |
| `SafeRead` | `memory_manager.cpp:409-444` | `ReadBlockImpl` chama `FlushRegion`, que baixa **texturas e buffers** da região (`vk_rasterizer.cpp:841-856`). Ou seja, o modo Safe também muda leituras de textura e o tempo. |
| Ordem das esperas de host na frente | `puller.cpp` | Acquires de semáforo drenam (`:151`, `:186`, `:285`). Acquire de syncpoint (`:126-132`) e WFI (`:322-323`) vão para a thread de trás **sem** drenar. O bit de sync da entrada só drena com "Sync Memory Operations" ligado (`dma_pusher.cpp:173-183`). |
| Primeira leitura da CPU de buffer escrito pela GPU | `vk_rasterizer.cpp:883-908`, `gpu.cpp:257-272` | No Vulkan, só registra a leitura (`NoteCpuRead`) e retorna `preemtive = true` para buffers: essa primeira leitura não baixa nada, e as fences seguintes baixam a faixa. É o único "aprendido" que existe hoje, e é para dados lidos pela CPU, não para comandos. |

## 3. O que os forks têm e serve aqui

Os forks são ~14 FPS contra ~21 daqui na praça do FE. O que vem deles é tratado como pista do que precisa
ser verdade para o Bananza, e o desenho é refeito aqui com o custo medido no FE.

### 3.1 Command lists escritas pela GPU (Eglantine e Lichii)

- **Evidência externa (medida por eles, não reproduzida):** e3d8e9c (Lichii #70) conta "about 9k lists a
  second" do Bananza em páginas **escritas por draws**. Isso não prova que as listas inteiras vêm de compute,
  nem qual parte delas difere.
- **O mecanismo deles:** bitmap de páginas que a GPU escreveu (marcado pelo buffer cache, nunca limpo),
  `WaitForWriters` em toda entrada fora do bitmap, e leitura da memória atual (ou de uma cópia feita depois
  do escritor) para entradas no bitmap (8f1435f, 9479d8f, e3d8e9c).
- **Problemas do mecanismo deles para este fork (revisão, conferidos):**
  1. Ler a memória atual para toda página marcada pode trazer palavras **novas demais** (o motivo do
     snapshot daqui). Um bit "a GPU já escreveu esta página" não distingue lista produzida agora pela GPU,
     lista da CPU numa página que a GPU usou antes, outros dados na mesma página ou memória reaproveitada.
  2. `WaitForWriters` em toda entrada multiplica as esperas na thread que limita o FE.
  3. Marcar páginas em cada escrita de storage ou render target acontece **no caminho de draws**.
- **A ideia que fica:** a versão certa de uma entrada é "o snapshot da submissão, com as faixas que
  produtores anteriores ao fetch escreveram". E3d8e9c dá a pista para a ordem: no hardware, o que um draw
  escreve só chega ao fetch de uma lista depois de uma espera de host (acquire de semáforo, acquire de
  syncpoint, WFI, bit de sync), porque o GPFIFO busca à frente. Isso vira o protocolo da seção 4.2
  (**hipótese**, a confirmar com o diagnóstico).

### 3.2 Downloads pendentes com faixas próprias (Lichii 15126fb)

`async_downloads` é um `OverlapRangeSet` compartilhado (verificado, `buffer_cache.h:682-723`), ao lado de
filas de cópias por download (`pending_downloads`). O problema que o Lichii corrigiu está em validar e
aposentar os downloads pelo conjunto compartilhado. Aqui só as faixas lidas pela CPU baixam, o que reduz a
exposição sem eliminá-la. É independente do Bananza: primeiro um teste que reproduza o caso (download mais
novo da mesma faixa antes do pop do antigo), depois o port.

### 3.3 Arrays em vez de mapas em `VisitImageView`/`GetSamplerId` (Eglantine #256)

Os mapas estão confirmados (`texture_cache.h:340-343`, `576-582`). O ganho no FE não segue disso: os bancos
reaproveitados (100adbf) já evitam muitas consultas, e os forks têm o #256 e são mais lentos no FE. Só com
`EDEN_TEXTURE_TABLE_STATS=1` mostrando consultas restantes.

### 3.4 Rede DLSS do FE

Este fork lowera HMMA (verificado: `frontend/ampere/visitor.cpp:484`); isso não prova que toda a rede do FE
roda só por esse caminho. Os forks trocam a avaliação do FE por upscale espacial, FSR 3.1 ou DLSS, por
contrato do FE. Primeiro medir quanto da GPU a rede ocupa (Nsight Graphics ou timestamps em volta dos
dispatches; o `EDEN_GPU_PROFILE` antigo saiu). Se entrar, é um plugin desligado por padrão.

### 3.5 Já cobertos ou fora de escopo

- Lichii #104: este fork já baixa só `cpu_read_ranges` (com escopo: downloads explícitos continuam).
- Lichii #103: o `WriteMemory` daqui não baixa.
- Lote de fences (660e5f0): este fork tem `SignalFenceCoalesced`.
- Tensor e atômicos de append do Bananza: conferir no log ("Global atomic add with no routable storage
  buffer", tela roxa). Os atômicos globais de 64 bits lançam exceção nos emissores citados
  (`emit_spirv_atomic.cpp:473-485`); não vale para todos os atômicos de storage de 64 bits.

### 3.6 Ferramentas

Contadores por caminho de leitura (`EDEN_NX2_CMDPAGE_DIAG` do Lichii) e servidor de depuração com MCP
(Lichii #111) como ideias para depois.

## 4. Plano

### 4.1 Diagnóstico de command lists (antes de mudar qualquer fonte)

**4.1.1 Matriz de testes (usuário, Bananza, sem código novo).** PowerShell novo para cada linha, GPU em
**Fast**, `EDEN_GPU_SPLIT=0` em todas, o resto constante, o mesmo lugar e a mesma câmera:

| | `EDEN_NX2_MACRO_REFRESH=0` | `EDEN_NX2_MACRO_REFRESH=1` |
| --- | --- | --- |
| DMA Accuracy = Default | referência (esperado: chão invisível) | só macros (esperado: chão preto) |
| DMA Accuracy = Safe | listas com flush, sem macro | as duas |

Isso diz se o modo Safe conserta a cor, mas **não confirma a causa**: o Safe passa por `FlushRegion`, que
baixa também texturas e muda o tempo (seção 2). Uma melhora pode vir disso.

**4.1.2 Build de diagnóstico (desligado por padrão, `EDEN_LIST_DIAG=1`).** Observa sem mudar o que é
executado. Para cada entrada em página com faixas modificadas pela GPU, executada pelo snapshot **ou** pela
memória atual (entradas retomadas, `UnsafeRead`):

1. **Versão coerente na posição da entrada:** a frente enfileira um pedido no ring junto com a entrada; a
   thread de trás o grava no fluxo do Vulkan como cópia GPU → buffer privado do diagnóstico, depois de todo
   o trabalho enviado antes da entrada e antes de qualquer coisa enviada depois. Não baixa para a memória do
   jogo nem muda `gpu_modified_ranges`. O resultado é lido de forma assíncrona, frames depois. Isso reduz a
   perturbação, mas não a zera: há barreiras e cópias a mais no fluxo, e o tempo muda.
2. **Comparação:** palavras usadas pelo parser contra a versão coerente. Para cada diferença: deslocamento;
   cabeçalho, dados de método ou parâmetros de macro; método e subcanal; tipo e posição do último produtor
   da faixa; última espera de host antes da entrada (tipo, condição e posição).
3. **Escrita perdida (ponto cego da primeira escrita):** na posição da entrada, a thread de trás confere se
   algum produtor executado **depois** de a frente ter lido a entrada (enviado antes dela, ainda na fila no
   momento da leitura) escreveu nas páginas da entrada. Conta esses casos mesmo quando a página não estava
   marcada na leitura (ideia do `CheckMissedWrite` do Lichii, e3d8e9c).
4. **Pontos cegos que continuam:** produtores fora do buffer cache (imagens, render targets, storage images
   com alias, queries, escritas de HLE). O diagnóstico lista os que conseguir identificar e diz o que não
   cobre.
5. Log limitado (primeiras N entradas, depois amostragem) e contadores por segundo.

No FE, o mesmo build mede: entradas candidatas, marcações por segundo no caminho de draws, consultas por
página e esperas de host que o protocolo da 4.2 acrescentaria. **~0 entradas candidatas elimina quase todo o
custo das transferências; o custo fixo (marcações e consultas) e o das esperas precisa ser medido.**

**4.1.3 O que o diagnóstico pode e não pode concluir.** Diferenças em cabeçalhos ou dados de método,
precedidas por uma espera de host, nas entradas dos draws do terreno, **sustentam** a hipótese nesses casos.
Não demonstram que toda produção relevante passa por uma espera, nem que essas diferenças causam o chão
preto. A causalidade só vem com o consumidor em modo experimental. Escritas perdidas (item 3) sem espera de
host antes derrubam a regra da 4.2, item 2. Sem diferenças fora de macros, a causa está em outro lugar
(bissecção de `EDEN_GPU_HIGH_PARTS` com 14, 2, 4 e 8).

**4.1.4 Casos dirigidos (antes do consumidor).** Um harness fora da árvore, como os do split (ring real,
`DmaPusher` e puller reais, buffer cache e GPU falsos com produtores roteirizados), com a versão esperada de
cada entrada em cada caso:

| Caso | Roteiro | O que precisa sair certo |
| --- | --- | --- |
| Primeira escrita | página nunca marcada; produtor na fila quando a frente lê a entrada consumidora | a entrada vê o produtor (ou o caso é detectado e contado) |
| Produtor de outro canal | produtor no canal A, consumidor no canal B depois de um acquire de syncpoint | a entrada só executa depois de a condição do acquire ser satisfeita |
| Retomada dentro da entrada | acquire no meio da entrada; produtor antes do release | as palavras depois do acquire são a versão coerente |
| Reuso pela CPU | o jogo observa a conclusão (sinalizada antes da hora) e reescreve a memória submetida | a entrada executa a versão da submissão mais o produtor, não a reescrita |
| Dois produtores na mesma faixa | P1 e P2 escrevem a mesma faixa antes do fetch; um deles depois da espera | a versão escolhida é a definida no item 3 da 4.2 |
| Argumentos pequenos em página nova (caso real: Hyrule Warriors, Lichii 9e33027) | compute escreve 4 palavras de argumentos em memória nunca escrita pela GPU; a entrada que as lê vem logo depois | a entrada vê os argumentos sem depender de um limiar de tamanho |
| Escrita parcial de página (caso real: Lichii b13c4c1, #103) | a CPU escreve uma estrutura pequena ao lado de bytes da GPU na mesma página | os bytes da GPU sobrevivem ao upload, sem download síncrono |

### 4.2 Consumidor de command lists (só depois do diagnóstico e dos casos dirigidos; opt-in)

Só pode ser chamado de exato depois dos casos da 4.1.4.

**Versão de uma entrada (definição):** o snapshot da submissão com as faixas escritas por todo produtor
enviado ao ring **antes** da entrada, e só por eles. Produtores enviados entre a espera de host e a entrada
entram (na ordem do fluxo eles vêm antes); no hardware a visibilidade deles sem espera é indefinida, e
esta é uma escolha, documentada. **Revisão 3:** com essa definição, a regra do item 2 abaixo não é exata
(contraexemplo `producer_after_wait_new_page` do harness, seção 11).

**Protocolo:**

1. **Filtro:** bitmap de 1 bit por 4 KiB (2 MiB), marcado pela thread de trás quando executa uma escrita da
   GPU. **Bit desligado não dispensa espera por si só:** só prova que nenhum produtor **já executado**
   escreveu ali.
2. **Dependências, não posições (revisão 2).** "A thread de trás processou o método de espera" não é "a
   dependência foi satisfeita":
   - Acquire de semáforo: já é satisfeito hoje (a frente drena e confere o valor).
   - Acquire de syncpoint: **não é implementado** (`WaitFence` comentado, `puller.cpp:126-132`; só agenda
     `ReleaseFences`). Para servir de dependência, precisa virar uma espera real pela condição
     (syncpoint ≥ valor). **Três coisas que não podem ser confundidas (revisão 3, item 9 da seção 11):**
     1. **O valor observado.** O guest sobe primeiro (`IncrementGuest`, `fence_manager.h:143`) e é o que o
        jogo, o decodificador e as ações do composite veem (`memory_manager.cpp:281-285`,
        `native_video_decoder.cpp:127,603`, `gpu.cpp:332-335`). O host (`IncrementHost`) é o que o evento
        de espera do nvhost usa (`nvhost_ctrl.cpp:152,202`).
     2. **O processamento do produtor pela thread de trás.** A instrução de incremento roda na trás, na
        ordem do fluxo (`puller.cpp:133-138`): quando o incremento é processado, tudo o que veio antes dele
        já foi gravado.
     3. **A conclusão real do trabalho na GPU.** Só aqui o trabalho terminou.
     **Quando o host sobe (verificado):** `IncrementHost` é o callback de `SignalFence`
     (`fence_manager.h:144-145`). Com o comportamento de fence `Default` e o nível Fast, o callback roda **na
     sinalização**, logo depois de `QueueFence` (`:128-130`): o host sobe antes da conclusão. Só com fences
     adiadas (nível High, ou `GPU Fence Behavior` `Balanced` ou `Accurate`, `:113`) o callback espera a
     fence completar (`:123-125`, `:216-239`) e o host sobe na conclusão. **Um acquire satisfeito pelo valor
     do host prova ordem (2), não conclusão (3).** Riscos: incrementos vindos de outros clientes do host1x,
     valores que nunca chegam e custo no FE. Ao estourar o limite de tempo, a dependência continua não
     satisfeita: o canal fica suspenso com diagnóstico (`docs/architecture-plan.md`, 12.2 c); seguir sem ela
     é opção explícita de compatibilidade.
   - WFI: grava um evento no fluxo do Vulkan (`vk_rasterizer.cpp:1125-1145`); serve de marco de ordem, não
     de conclusão.
   - Bit de sync da entrada: drena só com "Sync Memory Operations"; sem isso, é só marco de ordem.
   Com isso, a regra é: na primeira entrada depois de uma dependência nova, a frente espera **a dependência
   ser satisfeita** e a thread de trás passar dela, e só então consulta o bitmap.
3. **Cópia ordenada na posição da entrada:** o pedido de cópia é enviado ao ring junto com a entrada,
   então fica depois de todo produtor enviado antes e antes de qualquer outro. A thread de trás grava a
   cópia (GPU → buffer da entrada, com barreira) nessa posição; a frente lê depois da fence da cópia. Custo:
   uma ida e volta (thread de trás + GPU) por entrada **candidata**. Cópias preservadas na hora do produtor
   (como o 8f1435f do Lichii) são uma otimização posterior, com o mesmo critério de versão.
   **Regra (revisão 3): a transferência tem conclusão própria.** A conclusão é a fence da cópia ordenada
   depois do produtor, e a garantia de que os bytes estão prontos **não pode depender da política de
   callbacks antecipados** (nem do valor do syncpoint, nem do modo de fence). O syncpoint dá a ordem (o
   produtor está antes da cópia no fluxo); a fence da cópia dá a conclusão. Para um **produtor de outro
   canal**, o protocolo precisa **identificar qual trabalho satisfaz a dependência** (a instrução de
   incremento ou o release daquele canal) e garantir que esse trabalho está **antes da cópia no fluxo**;
   esperar a fence da cópia **não resolve uma dependência ausente**, porque a cópia fica na posição da
   entrada, e um produtor depois dessa posição não está nela (`other_channel_missing_dependency`).
   **Política de fence:** mudar as fences globalmente para `Accurate` **não é a solução**: não cria a
   dependência que falta, e muda o custo de todos os jogos. Qualquer mudança de política de fence é
   **medida à parte no FE** (orçamento da seção 12.1 do plano de arquitetura), não decidida aqui.
4. **Publicação:** buffer próprio da entrada, release/acquire. A frente sobrepõe as faixas ao snapshot.
5. **Entradas retomadas** seguem a mesma regra, em vez da memória atual sem flush. Muda um caminho
   existente: atrás da chave, com contador.
6. **Reuso pela CPU (revisão 2: não é necessariamente corrida do jogo).** Em Fast, o emulador sinaliza
   conclusões antes da GPU emulada chegar nelas: `SignalFenceCoalesced` roda o callback na hora
   (`fence_manager.h:80-96`) e o syncpoint que o jogo vê sobe no `IncrementGuest`. O jogo pode então
   reutilizar, legalmente do ponto de vista dele, a memória de uma lista que o emulador ainda vai executar.
   Para faixas candidatas, uma escrita da CPU nessa situação não pode chegar ao buffer do host antes de a
   entrada consumidora ser executada. Duas saídas, a decidir com o caso dirigido "reuso pela CPU": segurar
   essas escritas (o mecanismo de escritas seguradas já existe) até a entrada passar, ou preservar a saída
   do produtor no momento em que ele escreve.

**Regra de visibilidade (revisão 3).** O item 2 decide **quando** a frente pode confiar no filtro. Há duas
implementações, trocáveis num ponto só (`VisibilityRule` em `tools/gpu-contract-harness/contracts.h`):

- **`exact-drain` (regra exata, padrão):** enquanto houver produtor na fila (enviado e ainda não gravado
  pela thread de trás), a entrada espera a thread de trás chegar até ela; só então consulta o filtro. No
  harness passa em todos os casos e escalonamentos (**medido no modelo**, seção 11). É cara no FE só quando há
  produtor na fila no momento do fetch; esse custo ainda **não foi medido** no jogo e entra no orçamento de
  `docs/architecture-plan.md` 12.1.
- **`after-satisfied-dependency` (otimização, desligada por padrão):** espera a dependência nova ser
  satisfeita e a thread de trás passar dela, e depois confia no filtro. Só é exata com uma **garantia
  adicional sobre os produtores**: todo produtor que uma entrada consome passou por uma dependência
  satisfeita **e** não há produtor numa página ainda não marcada entre essa dependência e o fetch. O harness
  tem dois contraexemplos (seção 11): `no_dependency` (nada entre produtor e fetch) e
  `producer_after_wait_new_page` (produtor depois da espera, em página nova, que a definição de versão
  inclui). Só pode ser ligada por escolha explícita, se o diagnóstico (4.1.2, escritas perdidas) e mais
  jogos mostrarem que a garantia vale, e mesmo assim com o verificador por amostragem.

**Riscos:** produtores fora do buffer cache não marcam o bitmap (inventário da seção 7, item 3). Bits nunca
limpos geram falsos positivos; medir contra entradas com bytes realmente diferentes. A espera real do
acquire de syncpoint muda o comportamento de todos os jogos que usam syncpoint, e por isso entra atrás de
chave própria, com A/B no FE.

**Chave e padrão:** `EDEN_GPU_LISTS=0/1`, padrão 0 até passar nos casos dirigidos e no Bananza. Depois
disso, `exact-drain` é a referência correta e o candidato a padrão (`docs/architecture-plan.md` 12.3), mesmo
com um custo pequeno no FE dentro do orçamento (12.1). Acima do orçamento, a pendência é registrada e as
opções de compatibilidade ficam explícitas e opt-in; `submitted` não volta como padrão.
`after-satisfied-dependency` não é candidata a padrão enquanto a garantia acima não estiver demonstrada.

### 4.3 Releitura de macro

Fica como está (`EDEN_NX2_MACRO_REFRESH=0` restaura as macros na frente) até o consumidor da 4.2 provar
que cobre os parâmetros de macro, incluindo parâmetros que atravessam entradas e retomadas depois de
acquire. Depois disso, o 6d3dd9a sai e a releitura volta ao Accurate e ao bit 1. O override de diagnóstico
continua.

### 4.4 Correções pequenas

15126fb (seção 3.2) com teste próprio. #256 (seção 3.3) só com ganho medido.

### 4.5 Medir a rede DLSS do FE

Seção 3.4.

## 5. Ordem e aceite

1. Matriz 4.1.1 (usuário) e, no mesmo build, FE na praça com `EDEN_NX2_MACRO_REFRESH=0` e `=1`.
2. Build de diagnóstico 4.1.2 (código), no Bananza e no FE.
3. Teste e port do 15126fb (independente).
4. Harness com os casos dirigidos da 4.1.4. **Feito no modelo** (`tools/gpu-contract-harness/`, seção 11);
   ainda falta o harness com `DmaPusher` e puller reais.
5. Espera real do acquire de syncpoint, atrás de chave, com A/B no FE.
6. Consumidor 4.2, opt-in. Aceite: casos dirigidos passando; chão certo no Bananza em Fast; no FE, draws/s
   da praça e do palácio ≥ os de antes do 6d3dd9a, e o custo fixo medido (marcações, consultas, esperas).
7. Só então: reverter o 6d3dd9a e decidir o padrão do consumidor.

## 6. O que não fazer

- Ligar correções por título.
- Executar comandos possivelmente velhos como política padrão.
- Ler a memória atual de uma lista sem saber qual versão ela representa.
- Dispensar uma espera porque um bit está desligado, sem antes satisfazer as dependências.
- Tratar "a thread de trás processou o método" como "a dependência foi satisfeita".
- Consultar ou fazer flush dos caches na frente depois de uma espera parcial.
- Portar em bloco dos forks.

## 7. Perguntas abertas (revisão 2)

1. A regra "produtor só é visível ao fetch depois de uma dependência satisfeita" vale para o NVN? O e3d8e9c
   é pista, não garantia do hardware. O diagnóstico (escritas perdidas) e os casos dirigidos respondem
   parte; o resto depende de mais jogos.
2. Para o reuso pela CPU (4.2, item 6): segurar as escritas da CPU ou preservar a saída do produtor? A
   primeira reaproveita um mecanismo existente; a segunda custa uma cópia por produtor em página candidata.
   **Revisão 3:** no modelo, segurar o upload das escritas sobre entradas submetidas e não buscadas basta
   (`cpu_reuse`), e sem isso o caso falha (`cpu_reuse_no_hold`). Falta conferir o mecanismo real de escritas
   seguradas (junção por página, limites) contra isso.
3. Inventário de produtores: storage buffers de draws e compute, imagens, storage images e render targets
   com alias, queries, escritas de CPU e HLE, cópias, mudanças de mapeamento. Quais podem produzir comandos?
4. O caminho de entradas retomadas (`UnsafeRead`) já causa problemas hoje? O diagnóstico conta.
5. A espera real do acquire de syncpoint é viável sem travar jogos que esperam incrementos de outros
   clientes do host1x (decodificador de vídeo, VIC)?
6. Os forks desenham o chão do Bananza em Fast? Ajuda, mas não confirma.

## 8. Referências

| Origem | Commit / doc | Assunto |
| --- | --- | --- |
| Lichii | 8f1435f | Listas escritas pela GPU lidas de cópias |
| Lichii | e3d8e9c (#70) | Páginas escritas por draws; esperas de host antes do fetch |
| Lichii | 9479d8f (#54) | Sem `Drain` por entrada; `WaitForWriters` |
| Lichii | 9960298 (#59) | Flush da frente executado na de trás |
| Lichii | 15126fb | Faixas por download pendente |
| Lichii | 0bf0f83 (#104), 3165a2b (#103) | Já cobertos |
| Eglantine | #256 (merge 47882d1) | `bound_ids` em vez de mapas |
| Lichii | `docs/native-dlss-replacement.md`, `docs/FE_UPSCALE_STANDIN.md` | Rede DLSS do FE |
| Lichii | `docs/bananza-*.md` | Diagnósticos do Bananza (ID `040074A01BF12000`) |
| Este fork | 6d3dd9a, c2a5438 | Releitura de macro e `EDEN_GPU_HIGH_PARTS` |

## 9. Revisão 1: o que mudou e por quê

| # | Ponto da revisão | Conferido | Mudança |
| --- | --- | --- | --- |
| 1 | Fast também lê ao vivo (retomada, sem snapshot) | Sim, `dma_pusher.cpp:141-163` | Três fontes na seção 0 e na 2; a hipótese foi reescrita e rebaixada |
| 2 | "Aprendido" não erra só um frame: o parser guarda estado entre entradas | Sim, `dma_pusher.cpp:121-138` e `ProcessCommands` | Opção B removida; protocolo exato na 4.2 |
| 3 | Memória atual pode ser nova demais | Sim, `nvhost_gpu.cpp:392-397` | Versão certa = snapshot + faixas da GPU |
| 4 | Teste não isola a causa; Safe também faz flush de texturas | Sim, `memory_manager.cpp:409-444`, `vk_rasterizer.cpp:841-856` | Matriz 2x2 e build de diagnóstico |
| 5 | Versões e átomos relaxados não formam protocolo | Sim | Bitmap é só filtro; autoridade nos caches; publicação e conclusão explícitas |
| 6 | Espera parcial não autoriza a frente a usar caches | Sim, `memory_manager.cpp:518`, `vk_rasterizer.cpp:862-878` | Toda consulta e flush pela thread de trás, com resultado publicado |
| — | "Primeira leitura velha da CPU" não demonstrado | **Discordo em parte:** no Vulkan, `GetFlushArea` retorna `preemtive = true` para buffers (`vk_rasterizer.cpp:883-908`) e `OnCPURead` não baixa nada nesse caso (`gpu.cpp:257-272`). O `BufferCache::GetFlushArea` citado na revisão é usado pelo OpenGL (`gl_rasterizer.cpp:523`). | Mantido, com escopo: vale para dados lidos pela CPU no Vulkan e **não** justifica nada para comandos |
| — | Texturas: o bit 2 limita a detecção automática, não o download explícito | Sim, `vk_rasterizer.cpp:845-850` | Seção 2 corrigida |
| — | Memória global escolhe a base mais próxima abaixo do endereço | Sim, `spirv_emit_context.cpp:976` | Levado ao plano de arquitetura |

## 10. Revisão 2: o que mudou e por quê

| # | Ponto da revisão | Conferido | Mudança |
| --- | --- | --- | --- |
| — | Primeira leitura da CPU no Vulkan | A revisão aceitou a contestação | Sem mudança |
| 1 | Passar pelo acquire de syncpoint não satisfaz o acquire; WFI só grava um evento | Sim, `puller.cpp:126-132` (`WaitFence` comentado), `vk_rasterizer.cpp:1125-1145`. Além disso, o syncpoint que o jogo vê sobe antes da GPU (`fence_manager.h:142-146`) | 4.2, item 2: dependências satisfeitas; espera real do acquire de syncpoint como passo próprio (5.5) |
| 2 | O fallback "esperar em toda entrada que cai no bitmap" perde a primeira escrita | Sim (contraexemplo correto) | Fallback reescrito: a única opção exata sem a regra é esperar em toda entrada com produtor na fila; só opt-in |
| 3 | `gpu_modified_ranges` não guarda versões; a cópia pode pegar uma versão posterior; reuso pela CPU não é necessariamente corrida do jogo | Sim; o reuso legal vem das conclusões sinalizadas antes da hora (`fence_manager.h:80-96`) | Versão definida pela posição da entrada no ring, com a cópia ordenada ali (item 3); reuso pela CPU como item 6, com duas saídas a decidir |
| 4 | O diagnóstico tem pontos cegos e não pode confirmar o que a 4.1.3 prometia | Sim | Diagnóstico cobre entradas retomadas, conta escritas perdidas e declara o que não cobre; 4.1.3 rebaixada; casos dirigidos (4.1.4) |
| 5 | "~0 entradas filtradas ⇒ grátis no FE" | Sim | Frase trocada pela da revisão |

## 11. Revisão 3: harness dos contratos (T1) e revisão dele

Fonte: `tools/gpu-contract-harness/` (modelo com frente, trás e GPU falsos; `run.sh` com `-O2`, TSan e
ASan+UBSan). Tudo aqui é **medido no modelo**, não no emulador; o que o modelo não cobre está no `README.md`
dele.

| # | Ponto | Conferido | Mudança |
| --- | --- | --- | --- |
| 1 | A regra "produtor visível só depois de dependência satisfeita" é exata? | Não. `no_dependency` e `producer_after_wait_new_page` falham com ela (`WordMismatch`, no aleatório e em todos os forçados menos o `eager`, onde não há janela). O segundo mostra que a regra contradiz a própria definição de versão: um produtor entre a espera e o fetch, em página nova, entra na definição e fica fora do filtro | 4.2: `exact-drain` é a regra exata e o padrão; `after-satisfied-dependency` vira otimização condicionada a uma garantia adicional sobre os produtores, desligada por padrão |
| 2 | Segurar escritas da CPU sobre entradas submetidas e não buscadas | Necessário: `cpu_reuse_no_hold` falha (`WordMismatch`) no aleatório, `gpu-lags` e `eager`, e **passa** em `back-lags` (o upload vem antes do produtor, que escreve por cima). Um escalonamento só não basta para pegar | Pergunta 7.2 respondida no modelo; o mecanismo real precisa ser conferido |
| 3 | Upload das escritas da CPU por palavra (faixas exatas), não por página | Necessário: `partial_page_write_page_upload` falha sempre (`WordMismatch`); o upload da página inteira apaga as palavras da GPU (o caso do Lichii b13c4c1) | Requisito do consumidor e do mecanismo de upload |
| 4 | `valid_until` conferido antes de reaproveitar uma transferência (inclui época do mapeamento) | Necessário: `remap_ignore_valid_until` falha sempre (`WordMismatch`) | Requisito do consumidor |
| 5 | Acquire de syncpoint satisfeito pelo valor do host (`IncrementHost`), não pelo do guest | Necessário: `other_channel_guest_value` falha (`DependencyViolated`) em todos os escalonamentos menos `eager`: a entrada começa antes de a GPU concluir. As palavras ainda saem certas, porque a cópia é ordenada; o que se viola é a dependência | Reforça 4.2, item 2, e o passo 5.5 |
| 6 | Bug do cache (revisão do T1): a validade cobria só as faixas copiadas | Sim. Uma transferência vazia (o filtro não achou nada) ficava válida para sempre, e uma entrada em duas páginas não perdia a validade quando um produtor escrevia na página que o filtro tinha descartado. Com `exact-drain`, `stale_empty_transfer` e `stale_two_pages` falhavam (20/20 no `eager`, 28–37% no aleatório) | `Transfer` separa `requested` (o que foi copiado) de `covered` (a região inteira da entrada no fetch); `valid_until` cobre `covered`, e o contrato lê a validade antes do filtro. Os dois casos passam em todos os escalonamentos |
| 7 | Negativos só diziam "falhou", sem dizer por quê | Sim | Negativos tipados: cada um declara o tipo de falha (`WordMismatch`, `DependencyViolated`...), e qualquer outro tipo reprova o teste |
| 8 | (revisão do T1) Regra por dependências retirada da preferência de padrões; exact-drain como referência; custo não torna exato um caminho potencialmente incorreto | Decisão do usuário e do revisor, sobre o resultado do T1 (`no_dependency`, `producer_after_wait_new_page`) | 4.2 (chave e padrão) e `docs/architecture-plan.md` 12.3 e 13.2 alinhados |
| 9 | (revisão do T1) O valor host do syncpoint não sobe na conclusão da GPU em Fast com fences `Default`: o item 2 da 4.2 dizia que sobe na conclusão (`fence_manager.h:142-146`) e confundia valor observado, processamento pela trás e conclusão | Sim, `fence_manager.h:123-130` (callback na sinalização) e `:113` (adiado só em High, `Balanced` ou `Accurate`). Nos modos adiados o callback espera a fence (`:123-125`) | 4.2, itens 2 e 3: as três coisas separadas; um acquire pelo host prova ordem, não conclusão; a transferência tem conclusão própria (a fence da cópia); produtor de outro canal exige dependência identificada; política de fence medida à parte. Harness: dois modos de incremento do host (`host-early`, `host-deferred`), todos os casos nos dois |
| 10 | O harness não tinha o produtor de outro canal sem dependência nem o syncpoint que chega antes da GPU | Sim. `syncpoint_before_gpu` (passa nos dois modos: a entrada espera a fence da própria cópia), `syncpoint_trusted_as_ready` (negativo: falha com `WordMismatch` em `host-early`, passa em `host-deferred`) e `other_channel_missing_dependency` (falha com `WordMismatch` com as duas regras: esperar a cópia não substitui a dependência) | Requisito do consumidor: não ler bytes por causa de um syncpoint; conclusão pela fence da cópia |
| 11 | O harness não tinha downloads da GPU para a memória do jogo (Lichii 3165a2b e 15126fb) | Sim. `pending_download_vs_cpu_write` passa (escrita nova sobrevive; o upload seguinte leva os bytes novos) em ordens em que o download conclui antes e depois da escrita. Negativos: sem cancelar os pendentes antes da escrita da CPU (`pending_download_no_cancel`, `WordMismatch`); com um conjunto único de faixas pendentes (`pending_download_single_set`, `WordMismatch`) | Requisitos do mecanismo de downloads: cancelar o pendente na escrita da CPU (`ClearDownload`, `buffer_cache.h:209-216`) e um conjunto por download. Fora do modelo: a janela da escrita **segurada** (README do harness) |
| 12 | Janela das escritas seguradas: a CPU escreve numa página com dados da GPU, o aviso fica segurado e o pop assíncrono de um download pendente cai por cima dos bytes novos antes da aplicação | A ausência de proteção é verificada no código (`docs/gpu-contract-inventory.md`, 7.1, itens a a e); a probabilidade não foi medida. O harness reproduz a sequência: `held_write_vs_pending_download` falha com `WordMismatch` em `gpu-lags` e `both-lag` (todas as rodadas), e o positivo `held_write_vs_pending_download_protected` (o pop pula os bytes cobertos por avisos segurados) passa em todos os escalonamentos e nos dois modos de host | Nenhuma mudança de código. Pendência do T4 (seção 12 abaixo) |
| 13 | (revisão do T1) Precisão: em `host-deferred` o consumidor que confia no syncpoint passa porque a política dá uma garantia mais forte; o erro é depender dela sem declará-la | Sim. `syncpoint_trusted_as_ready` passa em `host-deferred` e falha com `WordMismatch` em `host-early` (aleatório, `gpu-lags` e `both-lag`); o texto do README foi corrigido | A regra da 4.2, item 3, fica como está: a conclusão vem da fence da própria cópia, nunca da política de callbacks |

| 14 | Hipótese 7.2 (avisos segurados em blocos de 64 bytes): a aplicação do aviso cobre bytes vizinhos só da GPU? | No modelo, sim: `held_write_block_clobbers_gpu_bytes` (aviso em bloco de 64 bytes; a GPU escreveu o bloco, a CPU escreve uma palavra) falha com `WordMismatch` em todas as rodadas e escalonamentos; o positivo `held_write_block_exact_notices` (avisos exatos) passa. **Problema separado da janela do pop** (linha 12): sem download no roteiro, e corrigir um não resolve o outro | Nenhuma mudança de código. Pendência do T4 (seção 12). No emulador é caminho plausível por leitura (`core/gpu_dirty_memory_manager.h:66-79,94-96,113-121`, `buffer_cache.h:141-157,2105-2128`), **sem ocorrência nem frequência medidas**; o positivo do modelo não decide o mecanismo |

Resultado do último `run.sh` (três builds), na data deste commit: ver `tools/gpu-contract-harness/README.md`,
"Resultado do último `run.sh`": `-O2` com 2000 rodadas aleatórias e 200 forçadas por escalonamento (por caso,
regra e modo de host), TSan e ASan/UBSan com 200 e 20; o LeakSanitizer rodou (confirmado num programa que
vaza de propósito, com as mesmas opções).

## 12. Pendência do T4: escritas seguradas contra downloads pendentes

Só descrição; **nenhuma correção foi proposta no emulador nem será feita antes do T4**. O problema e o grau de
certeza estão em `docs/gpu-contract-inventory.md`, 7.1. Duas direções, cada uma com a declaração da seção 2.2
do plano de arquitetura:

| Declaração | (1) o pop respeita os avisos segurados | (2) as escritas seguradas são aplicadas antes do pop |
| --- | --- | --- |
| Condição nova | O pop (`PopAsyncBuffers`, `buffer_cache.h:703-730`) não grava na memória do jogo os bytes cobertos por um aviso segurado ainda não aplicado | A thread de fences aplica os avisos segurados (o equivalente de `InvalidateGPUCache`) antes de cada pop |
| Esperas novas | Nenhuma esperando outra thread; o pop consulta os avisos (hoje em `GPUDirtyMemoryManager`, atômicos e um `guard`, `core/gpu_dirty_memory_manager.h:26-48`) sem consumi-los, o que o `Gather` atual não permite (ele troca os buffers, `:56-65`) | O pop passa a esperar a aplicação, que toma `buffer_cache.mutex` e consome os avisos de todos os núcleos; a thread de fences ganha uma chamada de `GatherGPUDirtyMemory` (o `static thread_local` de `gpu.cpp:129` já a suporta por thread) |
| Recursos retidos | A faixa fica em `async_downloads` e `gpu_modified_ranges` até o aviso ser aplicado (hoje o pop a tira, `:723-725`): um conjunto de faixas "órfãs" por aviso pendente | Nenhum novo; os avisos já existem |
| Custo sem uso | Uma consulta por faixa de download, sem avisos pendentes; hipótese: desprezível, **a medir** no FE (orçamento da seção 12.1 do plano de arquitetura) | Um `Gather` por fence na thread de fences, mesmo sem escrita segurada: hipótese de custo pequeno, mas toca todos os núcleos; **a medir** |
| Caminhos afetados | `PopAsyncBuffers`; leitura dos avisos pelo dirty manager; o texture cache e as queries também têm pop, e não foram analisados | A thread de fences (`ReleaseThreadFunc`) e a ordem entre `InvalidateGPUCache` e `PopAsyncFlushes`; o `OnCPURead` já faz isso no caminho síncrono (`gpu.cpp:263-268`) |
| Teste | `held_write_vs_pending_download_protected` (já existe) | Roteiro com `ApplyHeld` **antes** de `WaitDownloads` no harness (a acrescentar) |

### 12.1 Dois problemas, separados

| | Janela do pop | Blocos de 64 bytes |
| --- | --- | --- |
| O que é | um download antigo é publicado (pop) sobre bytes que têm um aviso de escrita segurado ainda não aplicado; a aplicação então sobe os bytes velhos | a aplicação de um aviso segurado cobre um bloco de 64 bytes que inclui bytes ainda em `gpu_modified_ranges`; o upload do bloco sobrescreve no host dados vizinhos só da GPU |
| Natureza | **ordem** entre o pop e a aplicação | **granularidade** do aviso (e da subtração em `gpu_modified_ranges`) |
| Harness | `held_write_vs_pending_download` (negativo) e `..._protected` (positivo) | `held_write_block_clobbers_gpu_bytes` (negativo) e `held_write_block_exact_notices` (positivo) |
| Contadores e logs no T3 | próprios (`docs/list-diag-design.md`, 4) | próprios (idem, 5) |

Há uma **terceira intercalação**, lida e não medida pelo diagnóstico: a aplicação do aviso antes do `memcpy` da escrita
(`core/memory.cpp:587-590`, `:649-653`); no modelo, `held_write_apply_before_memcpy` (negativo, sem proteção
modelada). O diagnóstico do T3 vê **avisos registrados**, não escritas concluídas (`docs/list-diag-design.md`, 3.5).

Corrigir um não resolve o outro: a direção (2) (aplicar os avisos antes do pop) não muda o tamanho do bloco que a
aplicação sobe, e avisos exatos não mudam a ordem entre pop e aplicação.

### 12.2 Requisitos registrados para o T4 (revisão do T3)

Nenhuma delas é correção proposta nem decidida; são condições que qualquer das direções da tabela acima precisa
cumprir, para que a escolha não reintroduza uma janela.

1. **"Aplicar os avisos antes do pop" não pode significar rodar uploads e operações do scheduler na thread de
   fences.** A aplicação (`OnCachedWrites`, `vk_rasterizer.cpp:958-992`) toma o `texture_cache.mutex` e o
   `buffer_cache.mutex` **um de cada vez**, em blocos separados (**verificado**), e `CachedWriteMemory` termina em
   `InlineMemoryImplementation`, que sincroniza o buffer e grava no scheduler
   (`SynchronizeBuffer`, `runtime.CopyBuffer`/`ImmediateUpload`, `buffer_cache.h:2110-2127`); a thread de fences
   toma os dois mutexes **juntos** no pop, num `scoped_lock` (`fence_manager.h:286-293`). Esses uploads e
   operações têm **donos** (a thread de trás com o split, a thread da GPU sem ele:
   `docs/gpu-contract-inventory.md`, 1) e uma **ordem de travas** que o T4 precisa levantar por leitura antes de
   propor a direção (2): não a afirmo aqui (**hipótese**: o scheduler como folha). A direção (2) tem de preservar
   os donos e a ordem; por exemplo, a thread de fences só **entrega**
   a tarefa de aplicação ao dono (e o pop espera essa conclusão, ou o pop é adiado), em vez de executá-la. Isso
   precisa de teste de ordem de travas (TSan) no harness, com a espera nova declarada pela seção 2.2.
2. **"O pop respeita avisos pendentes" exige que a proteção esteja publicada antes de os bytes ficarem
   vulneráveis, e que retirá-la não abra outra janela.** Hoje o aviso segurado só é registrado no `Collect`
   (`core/memory.cpp:765`) **antes** de o `memcpy` no guest (`:587-590`, `:649-653`); a direção (1) precisa que
   o registro que o pop consulta esteja visível ao pop pelo menos desde o instante em que o `memcpy` pode
   ocorrer, e que a retirada da proteção (na aplicação) só aconteça depois de o upload ter lido os bytes
   novos. Retirar a proteção cedo reabre a janela (o pop cai entre a retirada e o upload); retirá-la tarde
   mantém a faixa em `async_downloads`/`gpu_modified_ranges` (recurso retido, linha "Recursos retidos" da
   tabela da seção 12). O teste do harness tem de forçar o pop **entre a retirada e o upload**.
3. **Princípio (decisão do usuário): uma intercalação encontrada e reproduzida justifica a correção.** A medição no
   jogo (o build de diagnóstico do T3) serve para **dimensionar** a exposição e o custo, e uma execução sem
   ocorrências **não invalida** a correção: a janela é uma propriedade da ordem permitida pelas travas, não de
   um jogo ou de uma sessão. O que a medição pode mudar é a **escolha entre as direções** e o orçamento de custo
   (seção 12.1 do plano de arquitetura), não a existência do problema. O alcance continua sendo: no harness, as
   duas perdas de dados foram reproduzidas e as proteções modeladas passaram; no emulador, há caminhos
   plausíveis identificados por leitura, sem ocorrência nem frequência medidas; a correção de produção está em
   aberto e o positivo do harness não decide qual mecanismo integrar.

Mudanças de política de fence continuam sendo medidas à parte no FE.


## 13. Rascunho A3 + A4: command list em diagnóstico no dono atual

**2026-11-08, base `38bc4f2`; classe contrato, passo 1 de AGENTS.md 2. Não é desenho fechado nem
permissão para implementar.** Referências de fonte abaixo relativas a `src/`, conferidas nessa base.
Fatos do código são **verificados por leitura**; estruturas, limites e integração abaixo são **propostas**.
Não executei harness, mutação, compilação MSVC ou jogo nesta entrega documental.
Durante a redação o dev avançou por fast-forward até `cf79fcb`; foram preservados os commits recebidos.
As referências numéricas continuam fixadas em `38bc4f2` (o delta de fonte recebido é limite de taxa
de logs do puller, não mudança do acquire); 7.5.1 recebido continua rascunho, não correção existente.

### 13.1 Recorte e garantia pretendida

A3 e A4 nascem no leitor **que já existe**, não num executor novo: observar o fetch de uma entrada de
GPFIFO, copiar privadamente o estado de buffers na sua posição e comparar com palavras efetivamente
consumidas pelo parser. O backend desta fatia é Vulkan, em canais de ABI nativa, com split 0/1/2. Outros backends/ABIs
registram `unsupported-backend/abi` quando a opção for pedida, sem adaptação fictícia de tick/invalidação.
A execução continua usando a fonte legada; o readback nunca alimenta métodos,
macros nem memória guest. Não se implementa ainda o consumidor corretivo da 4.2, espera de syncpoint,
suspensão persistente de canal, pacote de draw ou transporte para outras threads clientes.

**Opt-in proposto:** token explícito `cmd` em `EDEN_LIST_DIAG=cmd` (combinável com os tokens existentes),
resolvido uma vez por partida. Sem variável nova ou escolha por jogo. Não ativar por `=1` nem pelo antigo
`list`: `list_diag/config.h:21-25,134-152` já reserva `PartList` e inclui esse bit em `=1`, mas o consumidor
não existe. Um bit próprio de diagnóstico evita dar readbacks implicitamente a quem usava esse alias.
O commit de implementação terá de atualizar `env-switches.md` e o anúncio efetivo após o logger existir.
Destino do token: permanecer ferramenta de comparação enquanto a 4.2 estiver aberta; qualquer uso
corretivo será outra política/desenho, com aceite próprio. Nenhum padrão muda neste rascunho.

**Escolha concreta para esta primeira fatia:** uma captura síncrona e limitada por amostra, no dono,
com conclusão própria. Isto **difere** da captura assíncrona frames depois descrita em 4.1.2: propõe
menos estados/lifetime para a primeira ligação real, ao custo de uma espera e um submit por amostra.
A revisão deve aceitar ou contestar explicitamente essa interferência (13.11); a 4.1.2 não é declarada
implementada. Não usar esse ensaio para afirmar equivalência de pacing/oclusão ou correção do terreno.

O que será possível afirmar: "estas palavras usadas pelo parser diferem/igualam estes bytes de um
buffer do host, copiados no corte K, concluídos e invalidados". Só se afirma isso nas faixas com
observação e origem identificadas. **Não** se afirma, com A/M/G e dependências incompletas, que esse
estado é a versão correta de todos os comandos do guest. Igualdade não absolve o legado.

### 13.2 Consumidor real, fontes e ponto de inserção

| Etapa verificada | Fonte / leitura | Consequência para a integração proposta |
| --- | --- | --- |
| Submissão nativa | `nvhost_gpu.cpp:392-408` lê cada entrada com `ReadBlockUnsafe` e preenche `submitted_words`/`submitted_offsets`; `:420-449` intercala listas HLE de espera/incremento | Identificar submissão e entrada; snapshot é baseline privado, não inclui automaticamente escritas posteriores da GPU |
| Ordem de canal | `control/scheduler.cpp:33-53` obtém `shared_ptr<ChannelState>`, agenda BindChannel e chama `Push`/`DispatchCalls`; bind com split é deferido em `:19-30` | O marcador da captura vai depois desse bind e dos métodos anteriores, na mesma sequência SPSC |
| Seleção e retomada | `dma_pusher.cpp:82-110,140-164`: `ResumeNativeAcquire` antes de ler; `submitted` só com offset zero e sem dirtiness que exija SafeRead | Cada retomada é outro corte; não reaproveitar readback anterior ao acquire |
| C1 | `dma_pusher.cpp:146-155`: span de `submitted_words` | Capturar/comparar sem alterar esse vetor nem a condição `submitted` |
| C2 / C3 | `dma_pusher.cpp:156-163`: `GpuGuestMemory` UnsafeRead/SafeRead; `core/guest_memory.h:118-147,160-165` pode devolver span direto ou cópia; SafeRead chama flush | Capturar **antes de construir** o SafeRead, para não confundir seu download/limpeza de tracking com ausência de produtor |
| Parser efetivo | `dma_pusher.cpp:188-243`: cabeçalho em `:210-212`, argumento em `:200-204`, NI em lote em `:191-196`; `dma_word_offset` guarda a posição real | Observar o valor carregado, não uma segunda leitura da memória depois da execução |
| Encaminhamento NI | `dma_pusher.cpp:304-335`; com split, `gpu_split.cpp:285-298` faz a cópia do payload no ring | Para NI no split, a observação usa os bytes da cópia **já feita no ring**, antes de Commit; não relê `base_start` para fabricar evidência |
| Prefetch HLE | `dma_pusher.cpp:101-107`; criação em `nvhost_gpu.cpp:322-357` | Não é comando produzido pela GPU: contar `host-prefetch`, sem captura nem comparação GPU |

Ponto exato proposto: em `Step`, dentro de `header.size > 0`, após calcular o ramo `submitted` e antes
de entrar em qualquer dos três ramos de leitura (`dma_pusher.cpp:146-150`). Manter a emissão anterior
que atualiza `current_dirty` (`:121-138`). A captura cobre a entrada a partir de `command_resume_offset`,
com offset original em palavras; `ProcessCommands` informa quantas palavras realmente consumiu antes
de parar (`:241`). Cabeçalhos/métodos/parâmetros de macro recebem classificação e offset, não só CRC.
Não comparar o sufixo ainda não executado como se tivesse sido consumido. Parâmetro que atravessa
entradas preserva a identidade de cada segmento (`dma_state`, `dma_pusher.h:168-175`). C5/C6 (releitura
interna da macro/FIFO) continuam leitores separados e fora da garantia deste primeiro consumidor.

**Limite importante de C2/C3:** o span pode apontar para guest mutável. Valores escalares são observados
a partir do local já carregado pelo parser; payload NI no split, a partir do payload copiado para o
ring. Sem split, um NI passado por ponteiro a um engine não fornece por si prova de cada valor que
esse engine leu. Quando a fonte não é privada/cópia estável, registrar `observed-value-unavailable`
para esse lote, sem comparação conclusiva. Não introduzir um snapshot extra como fonte de execução,
nem afirmar que um memcpy paralelo do diagnóstico viu os mesmos valores. Esse limite deve aparecer
no resumo do Bananza e nos testes de retomada; a 4.2 não está liberada enquanto persistir.

### 13.3 A4 mínimo, privado deste consumidor

Não criar registro global de recursos, grafo de dependências ou API de tarefas de uso geral. Nomes
abaixo são conceituais; só esses dados precisam existir na primeira implementação.

| Dado mínimo | Campos usados aqui / dono | Para que serve |
| --- | --- | --- |
| Identidade da leitura | sessão, identidade estável do ChannelState, `MemoryManager::GetID()`, ordinal local de submissão, índice da entrada, offset de retomada, número da tentativa | `bind_id` sozinho pode ser reutilizado; GPUVAddr sozinho não identifica memória. `GetID` já existe em `memory_manager.h:54-55`; ChannelState guarda `memory_manager_owner` em `control/channel_state.h:59-67` |
| Corte / versão observada | época do dono (muda no stop/restart do split), posição de transporte local, geração do mapeamento, GPUVAddr/tamanho e segmentos DAddr, baseline de submissão quando houver | Compara posições só dentro da mesma época. O corte é antes dos métodos desta leitura e depois do prefixo anterior, não o número do quadro ou `draw_serial` |
| Evidência de produtor | por faixa observada: posição/canal, tipo de escrita de buffer, footprint conservador, `declarado` ou `gravado`; ausência explícita / overflow de evidência | Identifica quais produtores **gravados** entram antes da cópia. Binding gravável não é prova de shader executado nem de cada byte escrito |
| Evidência de dependência | tipo (nenhuma, semáforo nativo, syncpoint, externa/desconhecida), condição/valor observado, posição da observação e posição do release/produtor **se identificada** | Não substituir por um bool "esperou". Sem origem identificada, a causalidade entre canais é limitada |
| Conclusão da transferência | tick Vulkan da cópia, estado CPU terminal e motivo; tick só acessível ao adaptador do dono | Distingue ring consumido, submit no worker e cópia realmente concluída |
| Validade e resultado | geração/corte de origem, intervalos comparáveis, motivos de cobertura limitada, bytes **próprios**, sucesso/falha/cancelamento | Um resultado é histórico nesse corte; não autoriza voltar a ler o guest ou usar o mesmo handle após remap |

A retenção de canal, memória, fonte e staging é detalhe privado do adaptador, não mais uma abstração
A4 pública. Nenhum tipo futuro de C0/bindless, recurso de draw ou compilador entra aqui.

### 13.4 A3: pedido, dono, ordem e publicação

**Quem pede:** apenas a thread GPU que já executa `DmaPusher::Step` (frente com split; única sem ele).
Serviço de nvdrv só entrega snapshot/metadados da submissão pela fila existente; não consulta cache,
não usa scheduler nem publica diretamente no ring. O ring é SPSC (`gpu_split.h:27-32,93-104`).
Não usar `GPU::RequestSyncOperation` para localizar o corte: ele põe funções numa fila de TickWork
(`gpu.cpp:252-257,277-288`), não na posição do fetch entre os métodos.

Sequência proposta de uma amostra:

1. A frente testa a chave, limite e orçamento, cria o pedido com referências de lifetime e publica
   seus campos imutáveis no transporte existente. Com split, um adaptador **específico de captura de
   command list** insere um `Kind::Call` via a receita de Defer, depois do BindChannel/pré-prefixo e
   antes de emitir métodos da entrada. Publica **imediatamente**, mesmo abaixo de PublishEvery.
   Sem split, chama a mesma receita no dono GPU em linha, sem ring e sem esperar por si própria.
2. O dono verifica sessão/época/canal e executa a consulta do cache. Não há consulta na frente nem
   chamada de rasterizador da frente baseada numa espera parcial. Consultar depois do marcador
   resolve a primeira escrita: um filtro negativo observado antes de consumir o prefixo não pode
   dispensar essa etapa. Não se acrescenta bitmap de páginas nesta fatia.
3. Sob as travas curtas da 13.6, traduz e seleciona os buffers/faixas existentes, fixa a evidência
   do prefixo e retém as fontes. A cópia usa staging privado e o fluxo em ordem (`CopyBuffer` com
   barreira, **sem upload reordenado**). Nenhum FindBuffer que crie/sincronize, nenhum upload do guest.
4. Solta travas de mapeamento/cache; força o submit da cópia, obtém seu tick e espera **só esse tick**,
   com polling finito de `MasterSemaphore::Refresh`/`IsFree` (`vk_master_semaphore.cpp:62-77`,
   `vk_scheduler.h:133-139`). Não usa o `Wait` sem limite de `vk_master_semaphore.cpp:80-109`, nem
   `Finish` como uma operação cancelável que ele não é. Poll no máximo a cada 1 ms, orçamento total
   de 250 ms desde o pedido; stop/cancel observado a cada iteração. O orçamento é de diagnóstico,
   não uma forma de satisfazer acquire. Não esperar trabalho ainda não enviado por outro canal.
5. Só após conclusão: `BufferCacheRuntime::InvalidateStaging` (`vk_buffer_cache.cpp:404-405`) sobre
   o descritor imutável de 7.7 (`vk_staging_buffer_pool.h:25-35,49-58`), copia o mapeamento para um
   vetor CPU próprio, valida a geração novamente e publica o resultado terminal **release**. A
   frente acorda e faz **acquire** antes de ler campos/bytes, depois retoma a fonte legada. No modo
   único, usa a mesma máquina de estados sem espera entre threads. Staging nunca escapa ao parser.
6. O parser registra/compara somente palavras realmente lidas/emitidas (13.2); fecha o relato de
   cada tentativa, com origem, cobertura e interferência. A referência não é sobreposta ao snapshot
   executado. O prefixo anterior a um acquire não é comparado de novo na retomada.

O transporte de Defer já usa publicação e consumo atômicos (`gpu_split.cpp:222-256,374-437`), mas isso
não é publicação dos bytes produzidos pela GPU. O pedido terá slot de resultado próprio, mutex/CV
com predicado terminal + stop, sem sinalização perdida; campos só são lidos após acquire. Só o dono
publica Ready; cancelamento disputa um único estado terminal, impedindo Ready tardio de substituí-lo.

**Progresso sem guest novo:** o pedido bem admitido chama Publish antes de a frente esperar. O dono
não espera outro comando para submeter sua cópia nem um próximo TickWork para publicar resultado.
O worker/Vulkan podem concluí-la com a frente parada. Não registrar ação de syncpoint para acordar
ou executar a captura. O tempo finito termina a amostra com erro, nunca com bytes tratados como prontos.

### 13.5 Capacidade, falha, cancelamento e mudança de dono

Limites propostos, anunciados no startup: uma captura em voo por GPU, entrada de até **64 KiB**,
no máximo uma amostra/s e burst inicial de duas; ledger de evidência até 1024 intervalos por sessão.
Entradas maiores não são truncadas silenciosamente: `skipped-size`. Cabeçalho tem tamanho em palavras
(`dma_pusher.h:77-84`); verificar multiplicação, endereço final e limites antes de alocar. Guardar no
máximo a entrada admitida; logar as primeiras 16 divergências e depois apenas contadores/amostragem.

| Situação | Comportamento proposto, sem alterar o canal guest |
| --- | --- |
| Orçamento esgotado, slot ocupado ou ring cheio | `skipped-budget/busy/queue-full`; continua leitura legada. O adaptador específico só admite Call se couber inclusive Wrap, sem entrar no WaitForSpace do pedido diagnóstico (`gpu_split.cpp:154-174`). Não drenar para conseguir lugar nem executar o pedido na thread errada |
| Canal/AS expirou, sem buffer íntegro, mapa em mudança, remap, fonte não coberta | Resultado explícito `unavailable/stale/limited`, com motivo; não inventa zeros nem considera iguais faixas ausentes |
| Alocação/submit/leitura falhou | `failed`, código/fase e log limitado; desabilita novas capturas na sessão se não puder assegurar recuperação. Erro Vulkan fatal/device lost segue o tratamento existente; o desenho não promete recuperar o dispositivo |
| 250 ms sem conclusão, ou atraso do dono antes de iniciar | `timeout`, desliga as capturas da sessão; não invalida/lê staging pendente. O dono pode concluir descarte depois, sem publicar Ready |
| Cancelado antes de executar Call | terminal `cancelled`; o callback checa antes de usar canal/cache. O registro da sessão mantém o pedido vivo até consumir ou descartar o Call |
| Cancelado durante cópia | acorda a frente com `cancelled`; mantém fontes/staging retidos até o tick ou teardown seguro. Não reutilizar buffer porque o resultado CPU foi cancelado |
| Split para por mudança de configuração | fechar admissões antes de `Drain`/`Stop(false)` (`gpu_split.cpp:83-86,114-151`), cancelar resultado pendente e retirar referências do ring antes de destruí-lo. Incrementar época; próxima leitura usa receita em linha no dono único |
| Split reinicia | época nova, posições/engine do ring zerados por Stop; nenhuma referência/resultado antigo pode satisfazer a tentativa nova, mesmo bind_id/endereço iguais |
| Partida acaba | fechar admissões e cancelar/acordar leitores **antes** do join da GPU (`gpu_thread.cpp:185-189`); preservar contexto até a GPU sair e `split.Stop` unir a trás (`:119`, `gpu_split.cpp:122-151`). Depois limpar Calls descartados. Só então liberar referências CPU de sessão/canal |

O owner loop atual chama Execute sem capturar uma exceção do callback (`gpu_split.cpp:355-358,423`).
A nova receita tem saída terminal em todos os ramos recuperáveis e não deixa exceção de diagnóstico
escapar pelo Call; não altera o tratamento dos métodos do guest. `HasFailedNativeWork` e limpeza de
flags continuam intactos. Também não cria um segundo produtor do ring no shutdown/cancelamento:
essas threads apenas fecham a sessão e sinalizam o slot; o callback/dono faz o acesso ao backend.

Retenção cancelada/timeout não é liberação imediata: o staging é pedido como deferred
(`vk_buffer_cache.cpp:392-393`, `vk_staging_buffer_pool.cpp:112-121`). A fonte recebe uma retenção
privada por identidade da alocação; o DeleteBuffer tem de estacionar uma fonte retida em vez de
liberá-la pelo número de quadros. Hoje só a move para delayed_destruction_ring
(`buffer_cache.h:2380-2387`), insuficiente como prova de tick. Sem ponteiros para slots/vetores.
O dono recolhe retenções quando o tick termina; sem tráfego, podem ficar limitadas a uma amostra
até o teardown, sem prender o leitor. Em encerramento, conservar as alocações até depois de
WaitWorker/Finish no destrutor do rasterizador (`vk_rasterizer.cpp:249-252`) e WaitIdle do renderer
(`renderer_vulkan.cpp:202-205`); não destruí-las antes dessas barreiras. Device lost usa o teardown
fatal existente. O contexto CPU de pedidos pertence à sessão e sobrevive aos joins; a quarentena
Vulkan pertence ao rasterizador e é liberada explicitamente após Finish no corpo de seu destrutor,
com pool/device ainda vivos, não no destrutor tardio de um pedido CPU. Join da thread CPU sozinho
não prova que a GPU largou um recurso. A ordem normal de core fecha serviços/núcleos antes de
`gpu_core.reset` e só depois destrói Host1x (`core/core.cpp:447-463`); não se deduz daí cancelamento
das ações antigas de Composite que capturam Impl. Esta fatia não registra ações novas nem transfere
seu lifetime para tais callbacks; essa restrição de 7.8 permanece na 13.8.

### 13.6 Identidade de memória, remap e travas

`MemoryManager::GetID` identifica o AS, não uma versão do mapeamento. A geração atômica existente
(`memory_manager.h:215`) é incrementada no **início** de Map/MapSparse/Unmap
(`memory_manager.cpp:218-248`); PageTableOp altera estruturas não atômicas (`:133-149`). Ler geração
antes/depois, sem exclusão, não torna seguro um novo walk concorrente nem detecta operação ainda
incompleta. Map de Mapped para Mapped pode trocar DAddr sem notificar a mudança de EntryType
(`:135-149`): não basear identidade só no aviso ao rasterizador.

Proposta restrita ao diagnóstico: uma guarda de leitura/mutação por MemoryManager, instalada desde
a criação desse AS quando a opção estiver ligada. Map/MapSparse/Unmap tomam exclusividade durante
a mutação inteira; a **nova** resolução da captura usa try-lock compartilhado. AS preexistente sem
essa guarda é `unsupported-map-lifetime`, não recebe ativação em tempo de jogo. Não usar o mutex
`contiguous_mutex` como se ele já protegesse as tabelas; não há essa garantia no código.

Ordem obrigatória no adaptador: guarda de mapa → buffer_cache.mutex. Mutadores já chamam invalidação
no rasterizador (`memory_manager.cpp:243-248`; `vk_rasterizer.cpp:1116-1134`); preservar a ordem
existente de textura e buffer, sem segurar o buffer enquanto se pede a guarda de mapa/textura.
Não adquirir scheduling_guard, syncpoint guard, sync_request_mutex ou request_swap_mutex nesse
caminho. Try-lock que não consegue a guarda retorna `map-busy`, sem esperar sob mutex de cache.

A guarda cobre tradução GPUVAddr→segmentos DAddr e gravação/retensão das cópias; soltar antes de
Flush/poll/publicação. Em nova leitura curta da geração, após conclusão, mudança implica `stale-map`:
sem overlay/comparação conclusiva. Remap depois do resultado não muda seus bytes históricos, mas
invalida reutilização; uma retomada resolve de novo. Para C1, guardar também a geração da submissão
sob a mesma guarda ao obter o snapshot; geração diferente no fetch não permite comparar identidades.
Não reter span para a memória guest. A proteção não corrige a semântica geral do remap nem as leituras
legadas: só evita acrescentar um walk inseguro e recusa a prova quando a identidade mudou.

### 13.7 Produtores, versão, conclusão e limites da prova

| Obrigação | Como a fatia a demonstra / onde a evidência termina |
| --- | --- |
| Prefixo correto | Call no mesmo ring depois de BindChannel/métodos anteriores e antes dos métodos desta tentativa; corte/época persistem no pedido. A frente não envia métodos posteriores enquanto espera seu resultado. Sem split vale a mesma ordem de chamada |
| Primeira escrita / página nova | Consulta/evidência feita pelo dono depois de consumir prefixo; nunca decisão negativa de cache na frente. Produtor entre dependência e fetch entra nesse corte, inclusive 4 palavras; nada de limiar ou after-satisfied-dependency |
| Faixa / produtor real | Observação habilitada nos produtores de buffer já existentes: `MarkWrittenBuffer` (`buffer_cache.h:1743-1752`) e cópia/clear (`:269-310`). Registrar canal/posição/tipo; cópia espelha faixas, então só MarkWrittenBuffer não basta. `gpu_modified_ranges` (`:761-775`) é cobertura atual, não histórico de produtores |
| Declarado vs gravado | Storage binding pode ser marcado antes do Configure/retorno do draw: `buffer_cache.h:1243-1244`, `vk_rasterizer.cpp:385-431,783-842`. Observar os mesmos desfechos reais de A2.1, por hook guardado pelo bit `cmd` (independente de BackStats estar ligado), para qualificar evidência; não tratar pipeline rejeitado como produtor executado. Mesmo recorded significa comandos CPU gravados, não sucesso de shader/driver |
| Cópia sem adulterar fonte | Receita como `BlkcmpEnv::FindSingleBuffer`/`CopyParts` (`buffer_cache.h:2201-2229`): consulta pura a buffers existentes sob mutex. Começar só com range contido num buffer registrado; demais casos `unsupported-buffer-layout`. Copiar interseções identificadas, mantendo offsets exatos; nunca FindBuffer/ObtainBuffer/DownloadMemory que criem uploads, escrevam guest ou aposentem tracking |
| Barreira e tick próprio | `vk_buffer_cache.cpp:459-475,562-587`: CopyBuffer em ordem e barreiras; capturar tick retornado por `Scheduler::Flush` (`vk_scheduler.cpp:61-65,387-394`). Acrescentar barreira transfer-write → host-read ao fim da cópia antes desse submit. Tick de consumidor não é callback de SignalFence nem valor guest/host de syncpoint |
| CPU pode ler | Tick concluído, depois invalidação pelo descritor 7.7, depois cópia privada e release/acquire do resultado (13.4). Staging vivo até acabar a leitura; sem coerência assumida da RTX |
| Versão | Para C1: snapshot da submissão **mais a vista dos intervalos de buffers efetivamente capturados no corte**. Só essa vista é comparável; não chamá-la implementação exata de "todos os produtores" da 4.2. C2/C3 usam valores efetivamente observados, com os limites NI da 13.2. Produtor depois do corte não entra, nem se terminar antes de a frente ler o resultado |

Há ainda trabalho anterior retido **na CPU**: `EngineInterface::ConsumeSink` (`engines/engine_interface.h:41-45`)
e draws instanciados adiados (`maxwell_3d.cpp:346-351`, `draw_manager.cpp:96-101`). Consumir o ring não os
materializa por definição. A fatia não chama ConsumeSink/DrawDeferred fora dos pontos existentes para
"melhorar" a referência. Dono detecta sink/draw pendente nos canais do prefixo (identidades limitadas
aos canais vistos na sessão); marca `pending-engine-work`. Isso limita a versão; sem essa evidência
não se pode promover o resultado a exato só porque o tick terminou.

**Dependências entre canais:** acquire nativo só libera a retomada após Matches no valor observado
(`puller.cpp:158-169`), e scheduler mantém/retoma canais pendentes (`control/scheduler.cpp:49-65`,
`gpu_thread.cpp:47-54`). Registrar essa observação e relacionar um release identificado ao prefixo
quando disponível. Syncpoint acquire continua sem espera (`puller.cpp:133-143`); WFI, bit sync ou
valor guest/host antecipado não substituem prova de produtor. Se o produtor/dependência não é
identificável antes do corte, `limited-dependency`; não esperar P futuro que exigiria a frente rodar,
não suspender o canal nem executar comandos futuros para completar uma referência anterior.
O caso de outro canal sem dependência continua negativo mesmo com a cópia concluída.

**A/M/G limitam os dados antes da cópia.** A (pop antigo sobre escrita nova) continua possível em
`buffer_cache.h:714-740`; M registra o aviso antes do memcpy (`core/memory.cpp:650-653,783-784`);
G de 4 B ainda cobre vizinhos em u8/u16/desalinhado (T4, resumo; `core/gpu_dirty_memory_manager.h`,
CollectT). Nem mutex do buffer nem o tick comprovam que o escritor CPU já terminou. Não acrescentar
Gather na frente/fences nem aplicar avisos extras. Se for usado o diagnóstico de avisos existente,
seu silêncio não certifica ausência de M. **Toda referência de buffer nesta fatia leva a ressalva
`AMG-not-proven`**, até haver prova própria do caminho; hazards conhecidos acrescentam os motivos
específicos. Uma igualdade com essa ressalva é observação, não aceite da 4.2.

Também fora da cobertura positiva: imagens/storage images e aliases, queries/semaphores no guest,
DMA lento/inline/reset em CPU, HLE/vídeo/VIC e escrita global não roteável (inventário 3.1). Ledger
cheio, produtor desconhecido e alias não identificado são cobertura desconhecida, nunca "nenhum
produtor". O ledger de intervalos é apenas evidência limitada de escritas de **buffer** observadas,
não oráculo de toda memória. Não marcar por quadro/bitmap para fingir resolver esses pontos cegos.

### 13.8 Restrição do Composite (inventário 7.8)

O adaptador conserva o dono atual: GPUBack com split; GPU sem split; não usa a exceção de handoff
após Drain para criar outro dono. **Citar e preservar 7.8.3–7.8.4:** no Windows, `738c32d`, Bananza
com vídeo e FE tiveram zero off-owner; isso é evidência negativa nessas cenas, não exclusão mútua
nem prova de segurança de toda chamada do renderer. `Tracker` significa última thread em TickWork,
pode mudar em handoff; não é lock nem autorização de acesso.

`RequestComposite` registra ações (`gpu.cpp:415-439`); a ação pode rodar no registrador ou incrementador,
inclusive sob `SyncpointManager::guard` (`host1x/syncpoint_manager.cpp:13-33,76-89`). Composite usa
scheduler/present (`renderer_vulkan.cpp:242-265`). **Nunca** enviar ao ring ou esperar o dono de dentro
desse guard para a captura. Não acrescentar chamadas ao pool/VMA/scheduler em callback, frente,
thread de fences, serviço ou cancelador. Exclusão de allocator/bloco de memória não se obtém só
com um wrapper de encaminhamento nem com buffer_cache.mutex.

Se o aviso de 7.8 aparecer, ou houver evidência de acesso concorrente, desabilitar novas capturas,
qualificar a sessão como `owner-unproven` e retirar conclusões anteriores dessa sessão; manter logs
para investigar contexto/tokens/fences. O conserto do Composite vira desenho próprio antes de
prosseguir com aquela garantia. Esse mecanismo é **detecção**, não prevenção de uma corrida já
ocorrida. A restrição existente não é resolvida por este A3 e não se transforma em executor genérico;
por 7.8.3 não é exigido conserto preventivo de dono sem ocorrência. A revisão deve julgar esse
alcance condicional explicitamente.

### 13.9 Interferência, custo e observabilidade

Com **tudo desligado**, custo proposto novo: uma leitura/teste do bit diagnóstico por fetch/tentativa;
leitura/teste nos pontos de observação de produtor de buffer, nos desfechos de draw/dispatch e nas
mutações de mapeamento. A seleção do loop com posição instrumentada ocorre uma vez ao iniciar o dono,
sem contador/serial nem teste adicional por entrada do ring no loop desligado. Sem ledger,
serial extra por método, cópia, alocação, lock de mapa, tick, wake, submit, readback ou log. O parser
instrumentado só é selecionado depois desse teste (especialização comum da receita, sem teste novo
por palavra no caminho desligado). Verificar código gerado/contadores e medir isso na implementação:
**não** declarar custo zero. O custo sempre ligado de Composite já existe, inclusive RecordOwner
por draw (7.8.4 D3), e não deve ser atribuído de novo a esta fatia.

Ligado: o loop instrumentado anota a posição de cada entrada do ring antes de Execute; no modo único,
a receita instrumentada do pusher anota a posição antes de chamar métodos. Não usar draw_serial para
ordenar DMA/puller/binds. Evidência de produtor e posição só atrás da chave; consulta no dono por amostra admitida;
bytes retidos limitados por 64 KiB + snapshot/relato + fontes retidas, com uma amostra/quarentena.
O ledger para de aceitar evidência ao atingir o teto, sem crescimento sem limite. Medir montagem,
bytes, waits CPU/GPU, latência, amostras elegíveis/admitidas/omitidas, faixas comparáveis e desconhecidas,
diferenças por classe de palavra e fonte; log por sessão mostra opção, limites e commit.

**Interferência explícita:** um submit por captura, barreiras/copias e espera do tick alteram timing e
submissões. `Scheduler::SubmitExecution` chama `EndPendingOperations`, que zera ZPassPixelCount64
(`vk_scheduler.cpp:387-389,469-471`): 7.5 continua aberto. Registrar a contagem de submits extras e
`occlusion-queries-perturbed` em toda sessão deste ensaio. Um resultado visual diferente com `cmd`
não demonstra causa nem autoriza patch de query/precisão. Não mudar globalmente a política de fence,
Safe DMA, releitura de macro ou sincronização de host para fazer o diagnóstico parecer funcionar.

### 13.10 Verificação proposta e portões para implementar

Não acrescentar apenas um modelo de fila que imita a implementação. Estender o harness de contratos
com a receita extraída **usada no caminho de produção** e o adaptador do ring real; integrar
`DmaPusher`/puller reais com backend/memória falsos conforme 4.1.4. Testar parser e interrupção/reentrada,
não só o classificador puro. Resolver dependências de build sem substituir o consumidor por outro
parser falso. A revisão do desenho precede qualquer extração/código.

| Caso dirigido proposto | Resultado exigido / mutação que deve derrubá-lo |
| --- | --- |
| Snapshot A, produtor P1 ainda na fila em página nunca marcada, fetch E; incluir 4 palavras e cruzar 4 KiB | owner vê P1 antes de decidir cobertura; tirar o marcador/deferir depois de E ou filtrar negativo na frente falha |
| P1 → dependência → P2 em página nova → E → P3 na mesma faixa | captura inclui P1/P2 gravados e exclui P3; mover CopyParts para depois do resultado ou usar regra só pós-dependência falha |
| Offset zero e retomada após acquire, método/NI/macro atravessando entradas | novo corte no sufixo, sem recontar prefixo e sem usar bytes antigos; reaproveitar resultado da primeira tentativa ou zerar offset falha |
| C1, SafeRead, UnsafeRead; prefetch HLE e entrada vazia | fonte legada intacta, HLE/vazia não capturam; trocar fonte pela referência, capturar depois do SafeRead ou tratar prefetch como memória GPU falha |
| NI com span guest mutável, com e sem split | evidência usa payload efetivamente copiado no ring; sem observação real marca indisponível; segunda leitura usada como prova ou "igual" para NI não observado falha |
| Outro canal: release identificado antes de E; acquire não satisfeito e produtor independente capaz de avançar; syncpoint só com callback antecipado | não forja dependência, preserva scheduler nativo; tratar host/guest value ou Drain como cópia pronta falha; remover limitação de dependência deve falhar o negativo |
| Worker consumiu Call mas tick ainda não concluiu; memória não coerente com cache CPU velho | sem Ready/leitura antes do tick e da invalidação; remover wait, trocar tick ou retirar invalidate derruba asserção de sequência/bytes |
| Publicação/resultado sob threads reais | nenhum campo parcial, notificação perdida ou terminal duplo; publicar Ready antes de bytes, retirar predicado/ordem release-acquire ou permitir Ready após Cancelled falha. Não depender só de TSan detectar weak memory |
| Fila cheia incluindo Wrap; pedido pequeno abaixo de PublishEvery; zero guest novo depois | queue-full contado sem acesso na frente; pedido admitido sempre acorda o dono e termina; retirar Publish, chamar Reserve bloqueante ou fazer fallback no front falha |
| Produtor declarado com pipeline rejeitado; sink/draw CPU ainda pendente | não recebe status de produtor executado/versão exata; promover binding a execução ou omitir pending-engine-work falha |
| A, M (pausa entre aviso e memcpy), G u8/u16/desalinhado, aliases e produtor não coberto | ressalvas/intervalos desconhecidos preservados, nunca "exato" por igualdade; remover AMG-not-proven ou converter ausência/overflow de ledger em nenhum produtor falha |
| Remap/unmap antes de executar, durante gravação e após tick; ABA do mesmo endereço; AS diferente com mesmo bind_id | walk protegido, geração/identidade diferentes recusadas; usar só GPUVAddr, tirar guarda/checagem de geração ou validar só EntryType falha |
| Cancelar antes do Call e depois de gravar, timeout com GPU parada | leitor termina sem bytes, tick ainda retém fonte/staging; liberar retenção na chegada de Cancelled/timeout ou ler staging para fabricar erro falha |
| Stop(false), restart e fim de partida, com Call nunca executado e com cópia em voo | uma conclusão terminal, nenhum UAF/reuso de época, teardown sem depender de guest; remover cancel/wake, reciclar fonte antes do tick ou aceitar resposta da sessão anterior falha |
| Composite fora do dono ou sem dono; captura pedida a partir de callback de syncpoint | captura recusada/contexto contaminado, sem enqueue/espera sob guard; ignorar contaminação ou permitir segundo produtor do ring falha |
| Tudo desligado e limites excedidos | mesma saída/ordem legada, zero ações diagnósticas, omitidos explícitos; habilitar capture no alias =1 ou ignorar teto/tamanho/overflow falha |

Executar O2, TSan (trabalho entre threads), ASan+UBSan e ordens aleatórias relevantes na implementação;
relatar **casos de cada execução**. Cada teste novo deve cair com sua mutação compilada e restaurada;
executor comum recusa sinal, exceção, seleção vazia e falha de build como prova. Os 29 casos do modelo
existente são regressão útil, não liberação por si da ligação real. Harnesses adicionais conforme os
arquivos compartilhados efetivamente alterados (FrameStats/staging, diagnóstico, executor comum).

**Windows após desenho fechado/implementação:** MSVC dos arquivos reais (pusher, gpu_thread/split,
MemoryManager, buffer_cache templates e vk_*); testes dirigidos no alvo real; Bananza em uma cena
**que tenha leituras de command list comprovadas pelos contadores**, incluindo retomada se ocorrer.
Rodadas desligado/ligado com mesmo save/câmera/configuração, logs `-Pack` com commit/.info e contadores
de cobertura, dependência, first-write, espera, remap, queries perturbadas e Composite. Cena sem
amostra comparável é **cobertura ausente**, não sucesso; vídeo apenas não substitui command list.
Chão/cor podem orientar investigação, mas este ensaio não declara causalidade nem corrige a imagem.
Não exigir os três jogos por hábito: FE serve para triagem de custo **desligado** no caminho quente,
na próxima rodada conjunta apropriada; Bananza mede interferência/cobertura opt-in. A/B com método e
ruído de AGENTS 7 se o custo decidir aceite. Ramo não coerente exige teste sintético/placa apropriada,
não se considera exercitado só porque a RTX informa memória coerente. Parada/carregar outra partida
e alternância split 0/1/2 precisam de validação de lifecycle com o mesmo build.

### 13.11 Perguntas ao revisor (uma rodada, [B] e [D])

1. O corte antes da aquisição SafeRead e antes dos métodos da tentativa, com evidência limitada a
   buffers já gravados, é suficiente como primeira ligação A3/A4? Há algum produtor do prefixo,
   sink/draw adiado ou mudança de canal que o desenho ainda trate indevidamente como concluído?
2. Aceita a captura síncrona limitada, diferente de 4.1.2, com submit/oclusão declaradamente
   perturbados? Se isso impede o objetivo diagnóstico, identificar o requisito violado, para o
   fechamento decidir o delta; não liberar substituição por execução da referência.
3. A identidade/guarda restrita de mapeamento e retenção de fonte/staging cobrem remap ABA,
   fila descartada e cancelamento até o teardown, sem inversão de trava? Há mutador ou liberação
   real que escape às entradas citadas e exija ampliar o recorte antes de implementar?
4. A restrição condicional de 7.8 e a ausência de prova de A/M/G/dependência estão suficientemente
   explícitas para que nenhum relatório seja apresentado como versão exata/saúde do guest? Há
   acesso novo que ainda possa ocorrer sob guard de syncpoint ou fora do dono?
5. Os testes propostos alcançam o leitor/payload real (inclusive a indisponibilidade NI sem split),
   conclusão GPU distinta de consumo CPU, progresso sem guest e terminal único, ou sobra um caminho
   em que o harness só confirmaria seu próprio modelo?
6. O orçamento desligado e os tetos ligados são verificáveis sem instrumentação nova por palavra
   ou crescimento ilimitado? Quais dos riscos acima são [B] verificáveis e quais são [D] a conferir
   no fechamento do planejador, conforme AGENTS 2?

**Onde parar:** este rascunho, registro de leitura em `history/validation-log.md` e handoff do codador.
Próxima ação é revisão independente e fechamento pelo planejador; não há código autorizado por esta seção.

### 13.13 Desenho fechado A3/A4 (planejador, 2026-11-08, árvore `b744534`)

O desenho a implementar é **13.1–13.10 com as decisões abaixo**, que prevalecem sobre o texto do rascunho onde
divergirem. Rodada única concluída (13.12); B1 incorporado escolhendo uma das saídas que o próprio revisor ofereceu
(marcar a rota como indisponível), sem hook novo, então não há delta a revisar antes de codar. Classe contrato.

**B1, rotas de NI (conferido por leitura, `dma_pusher.cpp:305-332`, `maxwell_3d.cpp:925-937,955-972,1014`,
`kepler_compute.cpp:454-480`):** a observação de carga efetiva só é afirmada onde há **um único consumidor** dos bytes
de NI e ele é a cópia para o ring:
- **Observada:** split ativo, entrada que `DmaPusher` manda direto a `split.MultiMethod` (sem `FrontMacros`, ou motor
  sem `FrontRunsMacros`); a observação é a cópia já feita no ring, antes do `Commit` (13.12, resposta 5).
- **Indisponível, com motivo próprio (`front-consumed`):** qualquer entrada que passe por `FrontCallMultiMethod` de
  Maxwell3D ou KeplerCompute, inclusive o caminho não-macro do Maxwell (a frente lê o span para estado/shadow antes da
  cópia do ring; com C2/C3 mutável as duas leituras não são provadas iguais). Parâmetros de macro acumulados em
  `fs.parameters` e consumidos pela frente entram aqui. Nenhuma releitura do guest como prova; nenhuma inferência a
  partir das escritas emitidas pela macro.
- **Sem split:** como no rascunho (indisponível para NI).
- O resumo agregado conta as entradas por motivo; uma captura com qualquer `front-consumed` nunca é relatada como
  igualdade completa.
- Testes: a rota real `FrontRunsMacros`/`FrontCallMultiMethod` (Maxwell e Kepler, macro que termina no lote e
  parâmetros que atravessam entradas) produz `front-consumed`; o caminho direto produz observação; mutação que marque
  a rota da frente como observada, ou que atribua ao consumidor os bytes da segunda leitura, derruba por asserção.
  Rotas futuras (observar na leitura da frente) ficam fora desta fatia.

**[D] incorporados como requisitos (13.12):**
1. Corte e prefixo como no rascunho; não adquirir `scheduling_guard` no callback; não consumir `ConsumeSink` nem
   `DrawDeferred` para completar a referência; binding/`MarkWrittenBuffer` não é prova de execução.
2. Captura síncrona aceita como ensaio histórico opt-in: esperar o tick devolvido por `Flush`, invalidar e copiar; a
   perturbação do submit extra (inclui o `ResetCounter` de 7.5) é declarada no relatório; nada de causalidade visual.
3. Guarda de mapeamento no `MemoryManager` (não no fd/view); ordem mapa → cache, try-lock e soltura antes de
   submit/poll; invalidação por remap também entre `Ready` e a comparação do parser (resultado limitado/stale, não
   diferença conclusiva); retenção por alocação, não por `BufferId`; quarentena conta no teto até depois do terminal
   CPU, inclusive em stop/restart do split; conferir GC, join, destruição e falha de submit.
4. Restrição do `Composite` (7.8) como está, sem registro, enqueue nem espera sob o guard de syncpoint; a contaminação
   invalida o resumo da sessão inteira, inclusive `Ready` anteriores, com revogação identificável nos logs; as
   condições limitantes (`AMG-not-proven`, cobertura, `pending-engine-work`, `limited-dependency`) vão também no
   resumo agregado; release com origem conhecida separado de valor só observado.
5. Testes acrescentados: remap depois de `Ready` e durante `ProcessCommands`; cancelamento entre preencher os bytes e
   publicar o terminal; falha depois de gravar a cópia e antes do tick; fonte removida por JoinOverlap/GC com a cópia
   cancelada em voo; o fake de conclusão sem timeline não depende só de `Refresh` (o WaitThread também atualiza).
6. Custo e tetos: auditar o custo desligado do pin/retirada em `DeleteBuffer` e da coleta de quarentena (nada de
   lookup/refcount/alocação sempre ligados); declarar à parte bytes pinados (64 KiB limita a cópia, não a fonte) e
   metadados por canal com teto/overflow explícitos (canais não são removidos, `gpu.cpp:118-150`); os 250 ms limitam
   espera e publicação do pedido inteiro, de forma cooperativa e declarada (sem prometer preempção de mutex ou
   chamada Vulkan); teste separa timeout CPU de término/liberação GPU.

**Validação:** como 13.10 (harness com receita, pusher/puller e transporte reais; Windows com Bananza numa cena com
command list, custo desligado e interferência opt-in separados), mais os casos de B1 acima.

**O que derrubaria:** uma rota de NI que escape às três categorias acima; um mutador de tabela fora de
Map/MapSparse/Unmap; uma liberação de fonte que a retenção por alocação não cubra.

### 13.14 Execução interrompida: rota NI do puller fora das três categorias (2026-11-08)

**Base trazida: `7f0ea51`. Estado: parado antes de alterar produção/testes**, pelo gatilho explícito do pedido e de
13.13 (“uma rota de NI que escape às três categorias”). Não é entrega do consumidor nem revisão nova do desenho.
A classificação dessa rota e sua observação/indisponibilidade precisam voltar ao fechamento; não escolhi uma
quarta categoria nem ampliei `front-consumed` por conta própria.

**Evidência verificada por leitura, caminhos relativos a `src/`:**

1. `dma_pusher.cpp:191-196`: com `dma_state.non_incrementing`, ProcessCommands chama CallMultiMethod. Em ABI nativa
   e método do puller, `:195` força `max_write = 1`, mas **não** desvia para o ramo escalar de `:200-204`.
2. `dma_pusher.h:149`: o limiar é `non_puller_methods = 0x40`. `dma_pusher.cpp:304-306` encaminha esses métodos
   diretamente a `puller.CallMultiMethod`, antes de consultar se o split está ativo. Portanto a rota existe com
   split 1 e 2, independentemente de FrontMacros/FrontRunsMacros.
3. `engines/puller.cpp:486-488`: ExecuteMethodOnEngine é falso para método abaixo do limiar. O caminho de
   `:474-480` carrega **`base_start[i]`** e chama CallPullerMethod na frente. Este consome o argumento em
   `:318-332`; por exemplo `SemaphoreSequencePayload` (0x6, `dma_pusher.h:58`) atualiza o registrador do puller.
   Não há cópia do payload original por `GpuSplit::MultiMethod` nem passagem por FrontCallMultiMethod de
   Maxwell3D/KeplerCompute. Alguns outros métodos emitem ações via OnBack, mas essas ações não são a observação
   dos bytes NI originais (`puller.cpp:54-62,334-344`).

**Exemplo de fluxo permitido pelo parser, não executado:** em uma entrada GPFIFO nativa normal, um cabeçalho
NonIncreasing para SemaphoreSequencePayload com dois argumentos é percorrido como dois lotes NI de tamanho 1;
ambos são lidos pelo puller na frente mesmo com split ativo. Não é necessário usar prefetch HLE para chegar a esse
caminho, portanto a exclusão `host-prefetch` de 13.2 não o remove.

**Por que o fechamento não o classifica:** a rota observada de 13.13 exige envio direto a `split.MultiMethod`; a
rota `front-consumed` é definida pelas chamadas FrontCallMultiMethod de Maxwell3D/KeplerCompute; a terceira exige
split desligado. Nenhuma descreve este caso. O limite de uma palavra também não autoriza usar outra leitura do
span como evidência: a carga efetiva está em `Puller::CallMultiMethod`, não no local escalar do parser. Cabe ao
planejador definir a regra aplicável e seus testes/mutações, preservando o caminho de execução existente.

**O que rodou na nuvem:** somente leitura do fechamento, AGENTS/handoff e da cadeia de despacho acima;
`git diff --check`. Nenhum fonte, teste ou ferramenta foi alterado. Não rodei build, harness, mutação, sanitizer,
MSVC, jogo ou A/B: o gatilho mandou parar antes da implementação; não há código novo para validar.

**Windows:** não há build novo de produção para pedir nesta interrupção. Após resolver o delta de contrato e
implementar a entrega, permanecem os gates de 13.10/13.13, incluindo Bananza numa cena com leituras de command list
comprovadas, cobertura/limitações por rota, ramo não coerente, lifecycle e custo desligado separado da interferência.
Os requisitos 1–6, o consumidor e os testes/mutações continuam **não implementados** nesta entrega interrompida.

### 13.15 Fechamento do delta de 13.14 (planejador, 2026-11-08, árvore `af037de`)

**Conferido:** a rota existe como descrita (`dma_pusher.cpp:191-196,304-306`; `puller.cpp:470-488`): métodos abaixo de
`non_puller_methods` (0x40) em NI são consumidos palavra a palavra por `CallPullerMethod` na frente, com split ativo ou
não, sem cópia do payload para o ring.

**Decisão (substitui a lista de categorias de 13.13 por uma regra de lista positiva):**
- **Observada** continua sendo só a rota provada de 13.13: entrada NI enviada por `DmaPusher` direto a
  `split.MultiMethod`, com um único consumidor, observada na cópia do ring antes do `Commit`.
- **Toda outra rota é indisponível**, com motivo: `front-consumed` (renomeado para cobrir qualquer consumo na frente:
  `FrontCallMultiMethod` de Maxwell3D/KeplerCompute **e** os métodos do puller abaixo de 0x40 via
  `Puller::CallMultiMethod`/`CallPullerMethod`), `no-split` (split desligado) e `unclassified` (qualquer rota que o
  código venha a ter e que não seja a observada). Indisponível nunca vira igualdade completa no resumo.
- Com isso, achar outra rota fora da observada **não é mais gatilho de parada**: ela cai em `unclassified` (ou no motivo
  existente que a descreve), é contada e o codador a registra na entrega. Continua gatilho só uma rota que pareça
  **observada** sem estar provada (por exemplo, um segundo consumidor dos bytes do ring).
- Testes acrescentados: NI do puller (por exemplo `SemaphoreSequencePayload` com dois argumentos em ABI nativa, split
  ativo) produz `front-consumed`; mutação que trate método < 0x40 como observado derruba por asserção.

É a mesma saída que o revisor aceitou em 13.12 (marcar indisponível), aplicada como regra geral; não há mecanismo,
dono ou thread novo, então não volta ao revisor antes de codar. O resto de 13.13 vale como está.

### 13.19 Entrega do delta B1/B2 de 13.18 (codador, 2026-11-08)

Base do delta `6c0af7f` (K1 já entregue separadamente); produção B2 `b1b304d`, testes/harness B1+B2
`83b4aad`. Só o delta da revisão 13.18: nenhum mecanismo novo de captura, fonte C1/C2/C3 ou propriedade
de coerência geral foi introduzido. A revisão independente do delta e os gates Windows continuam pendentes.

**B1, verificado por execução.** O harness agora extrai **inteiros e sem reescrever** os corpos de
`FrontCallMethod`, `FrontCallMultiMethod`, `FrontRunMacro` e `FrontRunsMacros` de Maxwell3D e KeplerCompute.
O interpretador Turing é o cabeçalho de produção. Os casos novos usam uma macro que emite os três parâmetros:
dois chegam na primeira entrada; a segunda, sem outro header, termina o lote. Antes do consumidor real da
frente, depois da classificação diagnóstica, um hook muda o span vivo de 31 para 41. Ambos os runners reais
emitem **17,23,41**, limpam o FIFO e só executam após o último parâmetro. O diagnóstico conserva 1 header
comparável, 3 parâmetros indisponíveis, 0 diferenças e 3 unknown, sem promover leitura histórica a execução.

Colaboradores simulados, explicitamente fora da prova: inicialização/armazenamento do FrontState, layout de
registradores, posições/armazenamento das macros, sink das escritas de hardware, uploads, DMA e draw deferido.
O layout Regs sintético só permite compilar os ramos completos; não se afirma validação desses ramos de hardware.
Upload/FIFO DMA inesperado falha explicitamente. O caminho JIT e a seleção do macro engine por native_context
não foram exercitados. Os corpos que acumulam/consomem parâmetros **não** foram substituídos por fake.
Assim os casos exigidos couberam no Linux; não se adiou B1 para um jogo nem para um teste Windows não executado.
Detalhe do limite em `tools/command-list-harness/README.md`.

**B2, verificado por execução.** `Request::Terminal` verifica o prazo sob o mesmo mutex que protege a disputa
Pending→terminal. Ready vencido vira Timeout, com motivo e sem bytes. Cancelamento/timeout que já venceu mantém
a precedência. O caso novo chama Capture **em linha**, expira dentro de Read e só chama Wait depois de Capture
retornar: não há waiter que possa corrigir a publicação pelo proprietário. Confere estado, bytes vazios, motivo,
recusa da nova tentativa e liberação pelo caminho GPU concluído, sem quarentena indevida. O prazo continua
cooperativo; não preempta mutex nem API Vulkan. Não se alterou o tratamento de trabalho GPU incompleto.

**Harness executado, saída 0:** `sh tools/command-list-harness/run.sh`, O2, TSan e ASan+UBSan,
ordem lexicográfica e sementes 11/12 em cada build. **Cada uma das nove rodadas pareadas**:
- receita: **19 casos / 237 asserções**;
- integração (DmaPusher/ring/Puller e os corpos de macro reais): **12 casos / 98 asserções**.
Nenhum relatório de sanitizer. ASan com `ASAN_OPTIONS=detect_leaks=0`: **vazamento não validado**.
Python invocado com `python3 -I`, inclusive pelo run.sh e pelas extrações por mutante.
Catch2 oficial 3.7.1 / Boost 1.83 / fmt 10.1.1 extraídos em /tmp, como em O1.3; biblioteca Catch2 O2 sem sanitizer.
A primeira compilação da expansão recusou um alias ausente de DrawManager no fake (0 casos daquela tentativa);
corrigido o colaborador e rodada inteira repetida. O aviso de dram não usado é do ramo interpretador extraído,
pois ARCHITECTURE_x86_64/JIT não está habilitado neste harness; não foi ocultado nem contado como falha de teste.

**Limite de compilação.** Linux compilou os TUs reais `dma_pusher.cpp`/`gpu_split.cpp` e os extratos completos
citados, além da receita. Não compilou os TUs inteiros de Maxwell/Kepler/Puller, o adaptador
`renderer_vulkan/vk_rasterizer.cpp`, `video_core/gpu.cpp`, `vk_*`, os templates de buffer_cache ou o emulador MSVC
(AGENTS 6). Compilação Windows e `tests.exe "[cmd-diag]"` continuam necessários; o jogo/log de A3/A4 continua
como gate anterior, sem alegar uma medição nova ou validação Vulkan aqui. Produção de macros não foi alterada.

**Mutantes, rodada completa com saída 0:** `python3 -I tools/command-list-harness/mutants.py`;
10/10 controles do executor comum; baseline **0/31**; **35/35** aplicados, compilados e derrubados,
com **31 casos isolados por mutante** (1085 execuções), **52 combinações** de falha normal
de CHECK/REQUIRE. Crash, exceção, falha de ferramenta e seleção vazia não contam. Mutações em cópias;
fontes e binários de controle não reaproveitam uma compilação falha.

| Mutação | Casos que derrubaram (cada caso isolado) |
| --- | --- |
| `maxwell-early-run` | 1: cmd real Maxwell front macro ends in a batch across entries with a changing span |
| `kepler-early-run` | 1: cmd real Kepler front macro ends in a batch across entries with a changing span |
| `maxwell-drop-continuation` | 1: cmd real Maxwell front macro ends in a batch across entries with a changing span |
| `kepler-drop-continuation` | 1: cmd real Kepler front macro ends in a batch across entries with a changing span |
| `compute-front-as-observed` | 2: cmd real parser excludes front macro dispatch and no split; cmd real Kepler front macro ends in a batch across entries with a changing span |
| `ready-after-deadline` | 1: cmd inline capture rejects Ready expiring during final byte preparation |
| `no-copy` | 1: cmd real recipe waits invalidates and owns bytes |
| `wrong-tick` | 4: cmd real Step preserves C1 and both guest sources across a page; cmd real acquire resumes with new cut only on suffix; cmd real owner loop sees first queued writer before fetch and excludes future writer; cmd real recipe waits invalidates and owns bytes |
| `no-completion` | 3: cmd real recipe waits invalidates and owns bytes; cmd timeout terminal does not release incomplete GPU resources; cmd deadline releases reader while GPU stays pinned |
| `no-invalidate` | 1: cmd real recipe waits invalidates and owns bytes |
| `no-map-validation` | 2: cmd real recipe waits invalidates and owns bytes; cmd remap rejects reference after tick |
| `ready-after-cancel` | 4: cmd timeout terminal does not release incomplete GPU resources; cmd cancellation between bytes and publication wins; cmd cancellation before call avoids backend; cmd inline capture rejects Ready expiring during final byte preparation |
| `free-incomplete` | 2: cmd timeout terminal does not release incomplete GPU resources; cmd deadline releases reader while GPU stays pinned |
| `stale-unprepared-final` | 2: cmd callback allocation failure is terminal and preserves legacy execution; cmd NI missing evidence is never equality |
| `stale-unprepared-word` | 1: cmd callback allocation failure is terminal and preserves legacy execution |
| `capture-disabled` | 1: cmd disabled real Step performs no capture actions |
| `no-word-generation` | 1: cmd resume compares only consumed suffix and validates map per word |
| `no-slot-limit` | 2: cmd timeout terminal does not release incomplete GPU resources; cmd bounded budgets and ledger include pending quarantine |
| `no-size-limit` | 1: cmd bounded budgets and ledger include pending quarantine |
| `no-ledger-limit` | 1: cmd bounded budgets and ledger include pending quarantine |
| `no-contamination` | 1: cmd session revokes historical observations |
| `cross-owner-origin` | 1: cmd release origin is scoped to address space and owner epoch |
| `no-normal-retirement` | 1: cmd pinned allocation survives cache deletion and slot reuse until GPU release |
| `no-allocation-pin` | 1: cmd pinned allocation survives cache deletion and slot reuse until GPU release |
| `no-AMG-qualification` | 1: cmd report qualifies reference and aggregates classes and sources |
| `promote-rejected-prefix` | 1: cmd declared buffers from rejected work never inherit a later recorded outcome |
| `reset-detail-budget` | 1: cmd report qualifies reference and aggregates classes and sources |
| `no-unknown-count` | 3: cmd real Maxwell front macro ends in a batch across entries with a changing span; cmd real Kepler front macro ends in a batch across entries with a changing span; cmd NI missing evidence is never equality |
| `no-class-count` | 1: cmd report qualifies reference and aggregates classes and sources |
| `implicit-alias-cmd` | 1: cmd explicit token is independent of aliases |
| `puller-as-observed` | 1: cmd real puller NI is front consumed even with active split |
| `front-as-observed` | 2: cmd real parser excludes front macro dispatch and no split; cmd real Maxwell front macro ends in a batch across entries with a changing span |
| `no-ring-observation` | 1: cmd real direct NI observes only the existing ring copy |
| `no-immediate-publish` | 2: cmd real ring publishes tiny Call immediately and checks wrap capacity; cmd real owner loop sees first queued writer before fetch and excludes future writer |
| `no-suffix-resume` | 1: cmd real acquire resumes with new cut only on suffix |

### 13.20 Revisão do delta B1/B2 de 13.18 (revisor, 2026-11-08, árvore `cd25fdd`)

**Veredito: delta aprovado por leitura; B1 e B2 de 13.18 encerrados, sem [B] novo.** Recorte:
`b1b304d`/`83b4aad` e relato 13.19. Não reabre o restante de A3/A4 nem libera o conserto geral da 4.2.
**Todos os bloqueantes desta parte: nenhum remanescente no delta.** Referências relativas à raiz.

- **[D] B1 atendido no recorte exigido.** `extract.py:37-57` passa a extrair os corpos completos de
  FrontCallMethod/FrontCallMultiMethod/FrontRunMacro e a seleção FrontRunsMacros dos dois engines, sem trocar a
  acumulação ou o runner por stubs. A macro usa o interpretador Turing de produção. Os dois casos integrados
  começam com 17/23 em uma entrada, terminam sem novo header em outra, mudam 31 para 41 no Front chamado pelo
  consumidor real depois da classificação e exigem emissão 17/23/41, FIFO vazio, nenhum disparo prematuro,
  um header comparável e três parâmetros indisponíveis/unknown
  (`tools/command-list-harness/integration.cpp:249-290`; `fakes/video_core/engines/maxwell_3d.h:35-46`;
  `kepler_compute.h:21-26`). Conferidos contra DmaPusher e os corpos Maxwell/Kepler reais. Isso cobre o que
  faltava em 13.18; armazenamento, layout sintético, sinks, DMA/uploads, seleção native_context e JIT continuam
  limites explícitos, não prova do hardware ou das engines inteiras. As mutações de execução precoce,
  continuação perdida e promoção a observado atingem os corpos/classificação corretos; a extração por mutante
  lê o overlay antes da fonte original e o build usa esse extrato (`mutants.py:18-25,60-77`).
- **[D] B2 atendido sem mudar a aposentadoria GPU.** `Request::Terminal` confere Pending e o prazo sob o mesmo
  mutex; Ready vencido torna-se Timeout com bytes vazios e motivo, e um terminal anterior conserva precedência
  (`src/video_core/list_diag/cmd.h:85-99`). O caso da receita Capture expira dentro de Read e só chama Wait
  depois do retorno, cobrindo a execução em linha sem depender de outro waiter; confere liberação concluída,
  ausência de pin/quarentena e recusa de Ready posterior (`src/tests/video_core/command_list_diag.cpp:200-218`).
  O guard tem mutação própria. Complete/poll, cancelamento e recursos incompletos não foram alterados. O prazo
  continua cooperativo; a checagem não preempta Vulkan, cópia ou mutex. O chamador ainda desabilita a sessão
  vencida depois do callback/Wait (`src/video_core/dma_pusher.cpp:205-210`).
- **[D] Evidência e gates preservados.** Relato coerente por leitura: 19 + 12 = 31 casos, seis entradas novas
  somadas às 29 anteriores = 35 mutantes; 35 × 31 = 1085 execuções isoladas relatadas. Não reproduzi os
  19/237, 12/98, controles 10/10 ou 52 combinações de kills. LSan desligado não valida vazamentos. Mantidas
  as deixas de 13.18 sobre época do ledger, alcance de cpu-wait-us e custo desligado: build MSVC/Vulkan e
  tests.exe, A/B FE com cmd desligado contra `489357f` e Bananza opt-in para cobertura/interferência são gates
  distintos. Não inferir custo zero nem execução Vulkan dos fakes.

**Verificação:** só leitura do delta/relato, receita e consumidores/parser/executor adjacentes. As suspeitas
originais de B1/B2 foram conferidas nos caminhos corrigidos, sem surgir razão para sondagem profunda.
Nenhum build, harness, sonda, mutante, sanitizer, MSVC, Vulkan, jogo, A/B ou consulta externa executado.
Diff check documental limpo. Retorno só por delta novo ou evidência dos gates, conforme AGENTS 2.

## 14. Bissecção do High no Bananza (usuário e planejador, 2026-11-14)

**Resultado do usuário (2026-11-14, build da ponta do `dev` do dia, sem log anexado; relato verbal, uma partida por
configuração, GPU em Fast salvo dito):**

| Configuração | Chão |
| --- | --- |
| `EDEN_GPU_SPLIT=0` | não |
| `EDEN_GPU_SPLIT=0` e GPU em Accurate | sim |
| GPU em Accurate | sim |
| `EDEN_GPU_HIGH_PARTS=1` | sim |
| `EDEN_GPU_HIGH_PARTS=15` | sim |
| `EDEN_GPU_SPLIT=0` + `EDEN_GPU_HIGH_PARTS=1` | sim |
| `EDEN_GPU_SPLIT=1` + `EDEN_GPU_HIGH_PARTS=1` | sim |

**Leitura (medido pelo usuário; mecanismo verificado no código):** a parte do High que faz o chão aparecer é **só a
releitura dos parâmetros de macro** (bit 1, `HighAccuracyPart::MacroParameters`). O split não causa nem conserta (sem
chão com `SPLIT=0` sozinho; com chão em qualquer modo de split com o bit 1). Isso confirma a frase de `accuracy_parts.h`
(os draws do terreno tomam contagens escritas por programas de compute) e põe de lado, para o chão, os bits 2, 4 e 8,
o DMA Safe e as fences. O mecanismo já relê só o que a GPU sujou: `DmaPusher` marca `current_dirty` por
`IsMemoryDirty` nos payloads de macro, e `Maxwell3D::RefreshParameters` só relê com `current_macro_dirty`
(`maxwell_3d.h`, `maxwell_3d.cpp` `RefreshParametersImpl`, por `ReadBlock`, que faz flush). O custo vem de outro
lugar: com o bit 1 (ou `EDEN_NX2_MACRO_REFRESH=1`) as macros saem da thread da frente em **todo** jogo
(`gpu_split.cpp`, `front_macros`), e o FE tem a trás como limite.

**Abertos:** (a) a cor do chão desenhado (em 2026-11-05 o bit 1 dava chão **preto**; o relato de hoje diz só "com
chão"); (b) as paredes pretas, que podem ser outro defeito; (c) o custo do bit 1 no FE e no Ocarina, nunca medido.
**Próximo passo:** a medida de custo e um contador de "macro com parâmetros sujos" por jogo, que decidem entre ligar a
releitura sempre (se o custo couber no orçamento) e uma escolha automática por comportamento observado (4.1 de
`AGENTS.md`: só tirar as macros da frente quando a trás vir parâmetros sujos), sem nada por título.

**Acréscimo (usuário, 2026-11-14):** com o bit 1, **triângulos pretos aleatórios** aparecem quando a câmera se mexe. Já
havia sido notado no High (`history/planner-2026-11.md`, "triângulos pretos", sem investigação). **Hipótese principal
(não demonstrada):** `RefreshParametersImpl` relê **todos** os segmentos da macro da memória atual quando **qualquer**
um está sujo (`current_macro_dirty` é por macro, não por segmento). Um segmento que a CPU do jogo já reaproveitou para o
quadro seguinte volta "novo demais" (o risco da seção 0, item 3), e a macro desenha com contagem ou base erradas.
**Referência:** o Lichii (`xLichx` `nx2` `87d84d5`) tem a mesma releitura, só com a GPU em High (`maxwell_3d.cpp`
`RefreshParametersImpl`), e nenhuma releitura em Fast; ele traz traços de draw indireto com o rótulo do jogo (`DKB
indirect`, `vk_rasterizer.cpp` `CollectIndirectTrace`), só diagnóstico. O reset de registros indiretos dele
(`TryNx2IndirectReset`) já existe aqui (`indirect_reset.h`). **Perguntas que separam:** os triângulos aparecem também
em Accurate? E com `EDEN_GPU_SPLIT=0` + bit 1? O Lichii em Fast desenha o chão?
**Captura (usuário, 2026-11-14, `547225b`, Fast; `docs/logs/2026-11-14-bananza-macro-547225b/anexo-bananza-bit1-triangulos.jpg`,
com o bit 1, confirmado por uma segunda captura com `EDEN_GPU_HIGH_PARTS=1` e `EDEN_GPU_SPLIT=1` na tela do script):** o chão sai com a **cor certa** (não preto, ao contrário de 2026-11-05), e os polígonos pretos
são lascas grandes e serrilhadas no alto à direita e na borda direita, não triângulos pequenos: forma de vértices com
posição errada (contagem ou base de um draw), coerente com a hipótese acima, sem prová-la.
**Direção (usuário, 2026-11-14):** andando para a esquerda as lascas aparecem mais à direita, e vice-versa: do lado de
onde a cena **sai**. Leitura (hipótese): é a assinatura de dados de **quadros diferentes** usados juntos num draw
gerado pela GPU, por exemplo a lista de pedaços visíveis (o recorte pela câmera feito no compute) de um quadro com a
contagem ou a base de outro. Na borda que sai da tela, o que um quadro ainda inclui o outro já descartou. Reforça a
hipótese da releitura que mistura pedaços relidos (novos) com pedaços da submissão (velhos), sem prová-la: o mesmo
sintoma sairia de uma releitura feita antes de o compute do quadro terminar.

### 14.1 A referência resolve em Fast (planejador, 2026-11-14)

**Captura do usuário (2026-11-14):** o **Fritchii v5.8.4 em Fast** desenha o chão do Bananza certo e sem lascas, no
mesmo túnel (29 FPS na captura; não guardada). Pelo `AGENTS.md` 8 passo 0, o defeito está na diferença contra ele.

**O que a referência faz (verificado na leitura; Lichii `xLichx` `nx2` `87d84d5`, Fritchii `4f5c531` em
`docs/reference/`):** a releitura de macro deles é igual à nossa e só liga em High (`Maxwell3D::RefreshParametersImpl`),
então **não é ela** que desenha o chão em Fast. O que existe lá e não existe aqui é o consumidor de command lists
escritas pela GPU, o que a seção 4.2 deste plano previa e nunca começou:
- `buffer_cache.h` marca as páginas que trabalho da GPU escreveu (`Tegra::Nx2MarkGpuWritten`, conjunto de páginas em
  `nx2.h`);
- `DmaPusher::Step`, na frente, pergunta por entrada se ela está numa página escrita pela GPU
  (`IsGpuWrittenCommands`), espera os escritores já sincronizados (`GpuSplit::WaitForSyncedWriters`) e, nesse caso, não
  usa a cópia da submissão nem a memória atual: lê as palavras de volta da GPU do host
  (`ReadGpuWrittenCommands` → `RasterizerVulkan::ReadGpuWrittenCommandList`), uma ida e volta por entrada;
- otimizações por cima, que não fazem parte da correção: o Lichii toma as chamadas de macro de compute sem ler as
  palavras (`nx2_list_grid.h`, `TakeListGrid`); o Fritchii também faz isso para a contagem de draw de macro 3D, com
  marcadores resolvidos na GPU (`nx2_indirect_grid.h`, `DrawPlaceholder`), que é exatamente a forma do terreno.

**Consequência:** a correção do chão não é consertar a releitura de macro (as lascas da seção 14 vêm de reler tarde ou
misturado, e a referência nem usa esse caminho em Fast). É portar o consumidor exato, como a 4.2 previa, com a
referência como desenho: classe **contrato** (frente e trás do split, espera entre threads, leitura de volta da GPU).
**Próximo passo:** desenho curto aqui, com o mapa completo do mecanismo do Lichii (onde marca, quando limpa, o que a
frente espera e o que a trás copia), o custo no FE (as entradas em páginas escritas pela GPU por segundo, que se espera
perto de zero, e a checagem por entrada) e o critério de aceite: o chão certo e sem lascas em Fast no Bananza. As
otimizações (`TakeListGrid`, `DrawPlaceholder`) ficam para depois da medida.

## 15. Desenho: command lists escritas pela GPU, exatas e rápidas (planejador, 2026-11-14; rascunho para o revisor)

Rascunho, pareceres e a divergência que este fechamento substituiu (15.2 a 15.4, 15.6, 15.7, 15.10, 15.11, 15.14; a leitura 15.19, o relato 15.20, o rascunho 15.23, o relato 15.18 e o relato 15.28 com a leitura 15.29 e o relato 15.39 com a leitura 15.40, substituídos por 15.45) estão em
`history/gpu-produced-data-plan-record.md`. O que vale: 15.1, 15.5, 15.8 com 15.9, 15.12, 15.13, 15.15, 15.16 e 15.17.

**Classe:** contrato (frente e trás do split, estrutura lida pela frente e escrita pela trás, espera entre threads,
cópia na GPU com lifetime de staging). **Origem:** porte próprio do Lichii (`xDarkWindx/xLichx` `nx2`
`87d84d513c67275ad0d6ae50ba51cce76e7e3ded`; no histórico dele: zortos #752 `3099486`, `266cb620`, `6baafdd7`, e
`9479d8fa`, `e3d8e9c6`; itens 16 e "listas de comando" de `perf-ledger.md` 6), com a ideia do Fritchii (`4f5c531`,
`nx2_indirect_grid.h`) guardada para a etapa C. **Pedido do usuário (2026-11-14): "o nosso tem que ser rápido e
correto".** Por isso a meta é o caminho por cópia (exato e sem dreno), não o dreno por entrada; o dreno fica como
reserva exata, selecionável.

### 15.1 Problema (verificado)

Uma entrada de command list numa página que trabalho da GPU escreveu (o Bananza: contagens de draw de terreno que o
compute de recorte preenche a cada quadro) é lida hoje pela frente da **cópia da submissão** (`DmaPusher::Step`,
`submitted`) ou da memória atual sem flush (`UnsafeRead`): as duas são anteriores ao compute. Resultado medido pelo
usuário (seção 14): sem chão em Fast. Ligar a releitura de parâmetros de macro desenha o chão, mas lê tarde e misturado
e põe lascas pretas (seção 14), e tira as macros da frente em todo jogo. A referência (Fritchii em Fast, seção 14.1)
desenha certo.

### 15.5 Aproveitar a obra (`AGENTS.md` 4)

- `perf-ledger.md` 6, item 16 (a frente deixa de drenar por entrada de command list): é o próprio passo 5; entra junto.
- Item 8 (leituras e escritas do jogo sem as travas dos caches em página nunca escrita pela GPU): usa o mesmo conjunto
  de bits do passo 1. **Fica para depois**, em item próprio, porque o Fritchii reverteu uma forma disso que custou
  (`e74510aa`, revertido em `4f5c5314`, −4,6% de FPS) e o desenho pede medida; o conjunto do passo 1 nasce pronto para
  ele.
- "Listas de comando" (zortos #752): é o passo 5 (canal pendente); entra junto.

### 15.9 Colaterais conferidos nos logs e perfis guardados (planejador, 2026-11-14; faz parte do fechamento 15.8)

Pedido do usuário: ver nos logs e perfis se o caminho de 15.8 traz efeito colateral. Medido (uma partida por jogo,
`base` ou `full`, builds de 2026-11-12 a 2026-11-14; números das linhas do relatório de estatísticas):

| Jogo (partida) | Bindings de storage gravados | Volume gravado (faixa inteira) | Janela marcada | Drenos que já existem |
| --- | --- | --- | --- | --- |
| Bananza (`131909`, `547225b`) | 39.665/s | **8.379.507 MiB/s** (~100 MiB por binding) | 158.746 MiB/s | semáforo 484/s com **470 ms/s** de espera da frente; nativo 413/s; macro 663/s |
| FE (`224210`, `fc713ed`) | 4.406/s | 137.691 MiB/s | 2.145 MiB/s | semáforo 776/s, 667 ms/s |
| Ocarina (`101549`, `d1930fc`) | 2.980/s | 114.652 MiB/s | 1.857 MiB/s | semáforo 2.187/s; macro 17.655/s; nativo 715/s |
| Pokopia (`172427`, `23e3908`) | 299/s | 50.195 MiB/s | (não lido) | semáforo 2.064/s |

1. **[colateral real] Marcar a faixa inteira do binding (passo 1) no Bananza:** 8,4 TB/s de faixa gravada são ~2,1 mil
   milhões de páginas/s, ~33 milhões de palavras de 64 bits por segundo a ler na trás, que é o limite dele (86% ocupada).
   Mesmo com o `load` antes do `fetch_or` (o que o Lichii faz), é custo por binding no caminho quente. O passo 5 (procurar
   páginas de lista na faixa) tem o mesmo volume. Nos outros jogos é 50 a 300 vezes menor. **Correção do desenho:** os
   bits são pegajosos, então uma faixa já marcada nunca precisa de nova marcação: o passo 1 guarda as faixas
   `(endereço, tamanho)` já marcadas (conjunto pequeno na trás, zerado com os bits na sessão) e só marca a faixa nova; o
   passo 5 só olha a faixa quando o conjunto de páginas de lista mudou desde a última vez que aquela faixa foi vista
   (um número de geração do conjunto). Custo esperado: proporcional às faixas distintas, não aos bindings. Contador:
   faixas marcadas de novo por segundo e palavras lidas por segundo (nível `full`).
2. **[risco a medir] Dreno por entrada positiva (passo 4):** no Bananza cada dreno de semáforo já custa ~1 ms de espera
   da frente (470 ms/s em 484/s). Se as entradas positivas forem centenas por segundo, a etapa 1 pode custar centenas
   de ms/s: é o caso em que a etapa 2 (cópia) entra. Atenuante da própria forma: um segundo dreno sem trabalho novo
   desde o anterior volta na hora (`Drain` compara `consumed` com `write_position`), e sem faixa nova da GPU o flush não
   baixa nada. O número de entradas positivas por segundo não existe em nenhum log guardado; é o primeiro número da
   rodada de aceite. Referência: o Lichii cita ~400 idas e voltas por segundo numa corrida de Mario Kart World pelo
   mesmo caminho lento, e foi por isso que fez a cópia.
3. **[risco a medir] Espera do corte (passo 2):** a frequência dos acquires de `FenceAction` e das entradas com bit
   `sync` não está em nenhum log (não há contador). Nos jogos nativos os pontos de espera vistos são acquires de semáforo
   e nativos, que já drenam; se `FenceAction` e `sync` forem raros, a espera do corte custa perto de zero. Se forem
   frequentes no FE, cada uma serializa a frente com a trás, que é o limite dele. **Correção do desenho:** o passo 8
   conta os dois pontos por segundo e o tempo da espera (sítio `DrainListCut`) desde o primeiro build, e a partida do
   FE na rodada de aceite decide; se passar do orçamento, a espera vira preguiçosa como no Lichii (só quando algum
   escritor de compute ou cópia foi mandado depois do último ponto satisfeito), em delta próprio.
4. **[pequeno] Consulta dos bits por entrada (passo 3):** no perfil de CPU do Ocarina (`171936`, `23e3908`)
   `DmaPusher::Step` tem 3,98% inclusivo e 3,77% em `ProcessCommandsImpl`: a escolha da fonte das palavras hoje é
   ~0,2%. Uma tradução de página e uma leitura atômica por página da entrada cabem nisso.
5. **[pequeno, só onde há lista] Faixas a mais em `gpu_modified_ranges` (passo 5):** só em páginas de lista (zero no FE
   se ele não tiver entrada positiva); geram downloads dessas páginas nos pontos de flush, que é o que o passo 4 precisa.

**Para o aceite (acrescenta a 15.8):** a partida do Bananza com `exact` e `off` traz entradas positivas por segundo,
drenos de lista e esperas de corte com tempo, faixas marcadas por segundo; a do FE traz os mesmos contadores (esperados
perto de zero) e o saldo contra a âncora. Se o item 2 passar do orçamento no Bananza, a etapa 2 vai a desenho com esse
número.

### 15.12 Terceira opinião e decisão do usuário (2026-11-14; registrada pelo planejador)

O usuário pediu uma terceira opinião sobre a divergência de 15.11 e passou ao planejador a decisão dela. Resumo fiel:

- **Quais escritas da GPU contam: o corte no último ponto de espera do host.** É o contrato do hardware, não um
  relaxamento. Pelo manual do PBDMA da geração Volta (gv100, lido pela terceira opinião, não conferido pelo
  planejador), o Host pode buscar um segmento de pushbuffer muito antes de processar o anterior. Mesmo o bit `sync` da
  entrada não espera os engines: para isso o software precisa de um WFI ou de um acquire de semáforo liberado pelo
  engine, mais o `sync` na entrada seguinte. A própria 4.2 já dizia que a visibilidade sem espera é indefinida e que
  incluir esses produtores "é uma escolha". A versão estrita obrigaria a frente a drenar a cada entrada, o que anula o
  split. **Grau:** documentado numa geração vizinha, não verificado no chip do Switch 2.
- **Qual é a base das palavras: a cópia da submissão, não a memória na hora da leitura.** Em Fast o emulador sinaliza a
  conclusão antes de executar, e o jogo reaproveita a memória de forma legítima (`nvhost_gpu.cpp`, o comentário da
  cópia; item 6 da 4.2). A própria referência registra o perigo (o `DmaPusher::Step` do Fritchii documenta a leitura
  tardia que pegou os comandos do quadro seguinte em Hyrule Warriors). A marca é larga de propósito (pegajosa, por
  página, com a faixa inteira do binding): falso positivo é esperado, e com a cópia como base ele é inofensivo.
- **A proveniência não precisa ser o desenho grande:** basta, só para páginas de lista, um conjunto pegajoso das
  palavras que a GPU escreveu, mantido pela trás e que o flush não apaga. Resolve o contraexemplo de CL-B2.
- **Limites declarados, com contador, sem bloquear a etapa 1** (preexistentes, só deduzidos, e hoje essas entradas
  saem sempre erradas; regra "crítico continua crítico" de `AGENTS.md` 2): a CPU reescrever uma palavra da GPU antes do
  consumo, o remapeamento e a retomada. O conserto do primeiro é a cópia na hora do produtor (etapa 2).
- **Risco a olhar primeiro:** com a marca larga, quase toda entrada do Bananza pode sair positiva, e cada uma custa um
  dreno. Se confirmar, o Fritchii tem um filtro geral: só trata como escrita pela GPU a entrada que começa dentro dos
  dados de um método (verificado pelo planejador: `EDEN_NX2_LIST_WAIT_SKIP` em `DmaPusher::Step`, `4f5c531`, com a
  conferência na trás das entradas que pularam a espera).
- **Decisão:** a versão de uma entrada em página escrita pela GPU é **a cópia da submissão, com as palavras que a GPU
  escreveu por trabalho anterior ao último ponto de espera do host** (acquire de semáforo, acquire nativo, entrada
  `sync`). Trabalho posterior ao corte pode ou não aparecer. A proveniência é um registro pegajoso por página de lista
  que o flush não apaga. Reuso da CPU sobre palavra da GPU, remapeamento e retomada ficam como limites declarados, com
  contador. **O valor da política não se chama `exact`** enquanto esses limites existirem.
- **O que derrubaria:** `EDEN_LIST_DIAG=cmd` mostrar um jogo de referência dependendo de produtor posterior ao corte, ou
  o contador de reuso disparar em jogo (aí a etapa 2 sobe na fila).

### 15.13 Desenho fechado, etapa 1, revisto (planejador, 2026-11-14; sobre `3e9ed7f`)

Substitui 15.8 para o codador. 15.9 continua valendo nos números e riscos, com as correções abaixo. Responde ao que
ficou aberto de CL-B1 e CL-B2 em 15.10, dentro da decisão de 15.12.

1. **Corte.** Pontos de espera do host: acquire de semáforo e acquire nativo (já drenam: `ProcessSemaphoreAcquire`,
   `CanResumeNativeAcquire`) e a entrada com o bit `sync`. **O acquire de `FenceAction` não é corte** (não espera aqui:
   `ProcessFenceActionMethod`, `WaitFence` comentado; CL-B1(b)). Na entrada `sync` a frente guarda
   `cut_target = write_position`; antes de decidir a próxima entrada, se `cut_target > consumed_cache`, espera
   `consumed >= cut_target` (laço de `Drain`, sítio `DrainListCut`), com reset em `Start` e `Stop` do split (como 15.8
   passo 2). Outro canal: o produtor de outro canal só entra na versão se houver acquire liberado por ele antes da
   entrada, que já drena; sem isso ele é trabalho sem ordem garantida, o caso "pode ou não aparecer" da decisão.
2. **Bits para a frente** (filtro): como 15.8 passo 1, com a faixa inteira do binding. A memoização de 15.9 vale **só
   para os bits**, que são idempotentes: uma faixa `(endereço, tamanho)` já marcada não é relida. Ela nunca pula os
   efeitos dos passos 3 e 4.
3. **Páginas de lista** (conjunto pequeno e ordenado na trás, não um bitmap varrido): a frente pede, num `Defer`, que a
   página de uma entrada positiva entre no conjunto. A partir daí, **toda** escrita da GPU registrada pelo cache de
   buffers que cruza uma página de lista (os dois `gpu_modified_ranges.Add` e o storage gravável, este com a faixa
   inteira do binding, não a janela) aplica, sempre, os três efeitos na interseção com a página: `gpu_modified_ranges`,
   `memory_tracker.MarkRegionAsGpuModified` (os dois que habilitam o download, CL-B1 de 15.10) e o registro de
   proveniência do passo 4. A consulta "cruza página de lista" é uma busca no conjunto ordenado (poucas páginas), não a
   varredura de 15.9.
4. **Proveniência** (CL-B2): um conjunto de intervalos na trás, pegajoso na sessão, só dentro de páginas de lista, com
   as faixas que a GPU escreveu (passo 3). O flush não o apaga; a escrita da CPU também não (ela é contada, passo 7).
   Na primeira leitura positiva de uma página que ainda não é de lista, as faixas de `gpu_modified_ranges` que cortam a
   entrada entram na proveniência antes do flush.
5. **Entrada positiva** (algum bit da entrada ligado): `DrainBack` (sítio `DrainGpuWrittenList`); com a trás parada, a
   frente usa o rasterizador (exceção de `AGENTS.md` 4): (a) pega a proveniência e as faixas de `gpu_modified_ranges`
   da entrada, sob a trava do cache de buffers; (b) `FlushRegion` da entrada, só no cache de buffers (download existente,
   `ReadDownload` com espera e invalidação); (c) **compõe:** base = cópia da submissão; os bytes dentro da proveniência
   vêm da memória baixada. O contraexemplo de 15.10 (dois positivos separados por flush) consome A1 nos dois.
6. **Entradas sem versão garantida** (CL-B1(c) e os limites da decisão): a frente não as executa como se fossem certas
   sem dizer. (i) **primeira leitura de uma página com bytes dentro de um binding gravado e fora da janela** (o cache não
   os conhece): contador e linha de log por página; a entrada segue com a composição (melhor que hoje, que usa só a
   cópia), e a página passa a ser de lista, o que tira a janela dela dali em diante (passo 3). Com a janela no modo exato
   de 7.9.22 o caso não existe; (ii) **retomada** (sem cópia da submissão): memória depois do flush, contador;
   (iii) **remapeamento** entre a submissão e a execução: tradução atual, contador quando o diagnóstico de geração do
   mapa (`CommandMapGeneration`) está ligado; (iv) **reuso da CPU sobre palavra da GPU:** contador de escritas da CPU
   (avisos de `OnCPUWrite`, aplicados ou segurados) sobre faixas da proveniência.
7. **Política L4** `gpu_written_lists = cut | off`, padrão `cut` (o nome não diz `exact`, 15.12); `off` é o
   comportamento de hoje. Contadores do passo 8 de 15.8, mais os de 6(i) a 6(iv), entradas positivas por segundo e
   páginas de lista conhecidas. Linha `[Policy] effective`.
8. **Produtores fora do cache de buffers** (engines escrevendo na memória, imagens): como 15.8 passo 6, não cobertos;
   entram no "pode ou não aparecer" só quando posteriores ao corte. Os anteriores ao corte e não cobertos são o risco
   preexistente que `EDEN_LIST_DIAG=cmd` detecta.
9. **Filtro do Fritchii** (só a entrada que começa dentro dos dados de um método é candidata): **não entra agora**.
   Entra em delta próprio se a rodada mostrar drenos de lista acima do orçamento no Bananza, com a conferência na trás
   das entradas que pularam, como lá.

**Testes** (amplia 15.8): os casos de 15.10 com oráculo que guarda A1 sem derivar do conjunto de sujeira: dois fetches
submetidos antes de P separados por flush; leitura da CPU que limpa a faixa; reuso com aviso segurado ainda não
aplicado (contador dispara, a composição segue a proveniência); retomada; remapeamento (contador); primeira leitura fora
da janela (contador); escrita nova depois de flush na mesma página de lista (chega a `gpu_modified_ranges`, ao tracker e à
proveniência); produtor posterior ao corte e produtor de outro canal sem acquire (resultado relatado, não exigido).
Mutações que tirem a proveniência, os efeitos do passo 3 e a espera do corte. O `gpu-contract-harness` recebe a regra
`cut` e o relato diz o resultado de cada caso antigo contra `exact-drain`.

**Windows (aceite):** o de 15.8 e 15.9, com `cut` no lugar de `exact` e os contadores novos; o primeiro número é o de
entradas positivas por segundo no Bananza.

**Pare se:** como 15.8, mais: a proveniência precisar de algo além do cache de buffers; ou a página de uma entrada
positiva não puder entrar no conjunto pela trás antes da composição.

### 15.15 Fechamento dos restos de 15.14 (planejador, 2026-11-14; sobre o parecer 15.14)

**CL-B1, quarto limite: decisão do usuário (2026-11-14).** Pergunta feita ao usuário com o caso exato (a primeira leitura
de uma página de lista não conhece os bytes que um shader escreveu fora da janela de storage de 7.9.22; essa primeira
entrada sai com as palavras da submissão nesses bytes; daí em diante a página é de lista e a janela não a esconde mais;
com a janela no modo exato o caso não existe). **Resposta: aceito como quarto limite declarado**, ao lado de reuso da
CPU, remapeamento e retomada, com contador e uma linha de log por página. 15.13 passo 6(i) fica como está, agora coberto
pela decisão. O que o retoma: o modo exato da janela; o que derrubaria: o contador de 6(i) disparar no Bananza junto
com imagem errada na primeira vez que a cena aparece.

**CL-B2, a proveniência anterior à inscrição da página (aceito, sem contestação).** O contraexemplo de 15.14 é real: o
download de uma leitura da CPU apaga a faixa de `gpu_modified_ranges` antes de a página ser de lista, e a primeira
composição sai A0. Correção, que substitui 15.13 passos 3 e 4 só na parte da proveniência:

1. **A proveniência passa a ser registrada em toda escrita da GPU, desde o começo da sessão, não só em página de
   lista.** Nos mesmos pontos em que o cache de buffers registra escrita da GPU (os dois `gpu_modified_ranges.Add`), a
   trás acrescenta a mesma faixa a um conjunto de intervalos próprio (`gpu_written_words`), que **nenhum download e
   nenhuma escrita da CPU apagam**; só o começo da sessão o zera (com os bits). Com isso a ordem "P escreve A1, a CPU lê e
   o download limpa a sujeira, depois a lista é lida" consome A1, e uma escrita anterior em outra região da mesma
   página também está no conjunto quando outra entrada a ler.
2. **Custo:** é um `Add` num conjunto de intervalos por escrita registrada (no Bananza, ~40 mil bindings gravados por
   segundo). A memoização dos bits (15.13 passo 2) vale aqui do mesmo jeito, por ser idempotente: uma faixa
   `(endereço, tamanho)` idêntica a uma já acrescentada não é acrescentada de novo. A faixa é a que o cache conhece (a
   janela, para storage), mais a interseção da faixa inteira do binding com páginas de lista (15.13 passo 3). O conjunto
   cresce até cobrir a memória que a GPU escreveu na sessão e junta faixas vizinhas; contadores: acréscimos por segundo,
   acréscimos poupados pela memoização e tamanho do conjunto (intervalos), no nível `full`.
3. **Composição** (15.13 passo 5(c)): base = cópia da submissão; os bytes dentro de `gpu_written_words` vêm da memória
   baixada. O flush de 5(b) só baixa o que ainda está sujo; o que já foi baixado antes (pela leitura da CPU) já está na
   memória, que é de onde a composição lê.
4. **O que fica igual:** o conjunto de páginas de lista continua existindo para o passo 3 de 15.13 (tirar a janela das
   páginas de lista e aplicar os efeitos de download) e para o contador de reuso (6(iv)), que só conta sobre páginas de
   lista. A falsa proveniência (a GPU escreveu ali há muito tempo e depois a CPU reescreveu antes da submissão) leva a
   composição a ler a memória, que tem a mesma palavra que a cópia nesse caso; só diverge com reuso da CPU depois da
   submissão, que é o limite já declarado.

**Testes acrescentados** (oráculo que guarda A1 sem derivar de `gpu_modified_ranges` nem de `gpu_written_words`): A0
submetido, P escreve A1, leitura da CPU faz o download, corte, leitura da lista: consome A1; duas regiões da mesma página
escritas antes da inscrição, consumidas por entradas diferentes: cada uma com a sua palavra da GPU; o caso já resolvido
(página conhecida antes do flush) como controle; mutação que faz o download apagar `gpu_written_words` e mutação que
registra só em página de lista, as duas derrubando casos. Primeira leitura fora da janela: confere o comportamento
decidido (palavras da submissão nesses bytes, contador e linha de log uma vez por página), não só o contador.

### 15.17 Decisão sobre CL-D4 e o que o codador lê (planejador, 2026-11-14; sobre `257789e`)

**CL-D4, incorporada na forma mais barata:** o contador de reuso continua só sobre páginas de lista (15.13 passo 6(iv)),
e o texto dele no relatório e a linha de log dizem esse alcance ("CPU writes over GPU words on known list pages; writes
before a page became a list page are not counted"). Zero nele não prova ausência de reuso na primeira composição. Não se
guarda evidência a mais agora: só se a rodada mostrar imagem errada com o contador em zero.

**Desenho fechado da etapa 1, para o codador, nesta ordem:** 15.12 (a decisão: versão, corte, base, limites, nome da
política); 15.13 (o mecanismo), com 15.15 substituindo a parte da proveniência (passos 3 e 4 de 15.13) e esta seção para
o contador de reuso; 15.9 (os números e o que medir). 15.1 a 15.8 e 15.10 a 15.16 são contexto e pareceres; não se
implementa 15.2 a 15.4 nem 15.8. Estruturas a reaproveitar (15.16): `Common::RangeSet` para `gpu_written_words` e para o
conjunto de páginas de lista; o laço de `GpuSplit::Drain` para a espera do corte; `DrainBack` e o download existente.

### 15.25 Desenho fechado do delta da etapa 1 (planejador, 2026-11-14; sobre `138749f`)

Substitui o rascunho 15.23 (no registro). Responde 15.24 e traz a decisão do usuário sobre CL-B8. **Classe:** contrato.
Como traz mecanismo que o revisor não viu (itens 2 e 4), volta a ele como delta antes do codador (`AGENTS.md` 2).

**Causa (grau corrigido por CL-D8):** no FE quase todas as ~1.000 páginas de lista ganharam o bit só pelo alcance inteiro
de bindings de storage escritos, e a CPU escreve nelas (medido no log `194539`); que a GPU **nunca** escreva ali é
hipótese forte, não verificada.

**Decisão do usuário sobre CL-B8 (2026-11-14):** aceito o limite "escrita da GPU além da marca do binding nunca chega à
command list", em toda leitura, com três condições, que são os itens 3, 4 e 5 abaixo. Também pediu a medida de CL-D7 no
FE; ela deixa de existir com o item 6.

1. **Bits e proveniência = o que o cache registra como escrito pela GPU** (os dois `gpu_modified_ranges.Add`: a marca do
   binding, que é o alcance provado ou a janela de 7.9.22, e a `DMACopy`), como na referência (Fritchii `4f5c531`,
   `MarkWrittenBuffer` → `Nx2MarkGpuWritten(device_addr, mark)`). Saem o alcance inteiro em `MarkWrittenBuffer`, a
   aplicação "sempre, a faixa inteira" nas páginas de lista e o conjunto `past_window`.
2. **CL-B6: todo byte marcado é sincronizado antes, no mesmo uso.** Num binding escrito, a sincronização por uso cobre
   pelo menos a marca: `PlanNativeStorageUse` passa a saber se o binding é escrito e faz `sync_now = max(sync_now, mark)`
   nesse caso. `SynchronizeBuffer` só sobe as páginas que a CPU sujou, então o custo a mais é a varredura do tracker na
   parte da marca além da janela de sincronização (hoje: alcance provado maior que 8 MiB, como o `bd700` do Ocarina, de
   15,8 MiB). Vale com qualquer valor da política, por ser regra do cache: sem ela, o download de uma marca maior que o
   que foi sincronizado leva bytes velhos do host para a memória do jogo também com `off` (preexistente, deduzido; a
   sondagem de 15.24 é a sequência). Contador novo na linha `Native storage windows`: bytes sincronizados por esta regra.
3. **Condição 1 do usuário, nada em silêncio:** um segundo conjunto de bits por página (`GpuWrittenPages` de novo, com
   memoização), marcado pelo **alcance inteiro** dos bindings escritos, só para observar. A frente, com `cut`, ao achar
   uma entrada sem bit de escrita mas com bit de alcance: contador "entries a written binding reaches past its mark (not
   consumed)" na linha básica do item e uma linha de log por página com `Common::LogBudget` por sessão. No FE ele deve
   ser alto (o ring está no alcance): é o limite visível, não erro.
4. **Condição 2, o exato existe de verdade:** com o item 2, `EDEN_NATIVE_SSBO_MARK_WINDOW_MIB=0` leva a sincronização
   junto (marca inteira ⇒ sincronização inteira); com alcance provado, a marca é a prova. O exato é essa chave em `0`,
   e o texto da política, `env-switches.md` e a linha `[NativeStorage] windows` dizem isso. Teste: com a chave em `0`,
   `sync_now` cobre o binding inteiro.
5. **Condição 3, retirada:** se o contador do item 3 aparecer junto com imagem errada em **qualquer** jogo, a saída é o
   alcance provado cobrir aquele produtor (7.9.26), nunca voltar ao alcance inteiro. Escrito também na subseção do limite
   em `plan.md` 4 (obrigação de 4.1).
6. **Sem `Subtract` da proveniência pela escrita da CPU (15.23 passo 2 retirado).** Com o item 2, o host tem os bytes
   atuais da CPU antes de cada marca, e o download nunca põe na memória algo mais velho que ela; a composição lê a memória,
   então proveniência falsa lê o byte da CPU (15.15 ponto 4 volta a valer). É o que a referência faz
   (`Nx2NoteListHostWrite` não apaga no `OnCPUWrite` segurado). Com isso CL-D6 vira só teste (abaixo) e CL-D7 some.
7. **CL-B7 e CL-D5:** como 15.23 itens 4 e 5 (no registro): `SupportsGpuWrittenLists`, `cut` sem consumidor vira `off`
   efetivo com linha de aviso; `nullopt` com suporte é erro contado e logado; indicadores e `LogBudget` por sessão.

**O que não muda:** o corte, o dreno da entrada positiva e a composição (15.13 passos 1 e 5), a política, o filtro do
Fritchii fora (15.13 passo 9), a releitura de macro, o padrão `off` até o aceite.

**Testes** (ampliar `gpu-written-lists-harness` e `storage-cache-harness`): (a) alcance maior que a marca: bits e
proveniência só na marca; entrada só no alcance não é positiva e conta no item 3 (mutações: marcar o alcance; não
contar); (b) a sequência de 15.24 (marca 16 MiB, sincronização 8 MiB, região baixada antes, escrita da CPU não segurada
antes da submissão): consome A1, com os dois controles do parecer (mutação: sem o `max` derruba); (c) a de 15.21:
consome A1; (d) CL-D6: duas palavras da mesma página, aviso segurado pendente, aplicação antes da leitura positiva e
produtor da GPU depois sobre a mesma faixa, conferindo vizinhos; reuso segurado conta no contador de reuso; (e) CL-B2
mantido; (f) chave de marca em `0`: sincronização inteira; (g) backend sem consumidor e `nullopt` com suporte; (h) duas
sessões (`back-stats-harness`).

**Aceite (Windows; CL-D8):** cada jogo com `cut` e `off` no mesmo build e na mesma cena, `base`, comparando o CSV:
FE na praça (positivas perto de zero, o contador do item 3, FPS e cauda dentro do orçamento); Ocarina parado na sacada
(sem as pedras; positivas e tempo da frente; o contador do item 2); Bananza no túnel em Fast (chão certo e sem lascas,
cauda, e a conferência C4 com `EDEN_LIST_DIAG=cmd`, 15.13 e 15.9). Mais uma partida do Ocarina contra a ponta anterior
para o item 2, que age nos dois braços. Só com tudo isso o padrão volta a `cut`.

**Pare se:** como 15.23 (no registro), mais: `PlanNativeStorageUse` não tiver como saber se o binding é escrito sem
mudar quem o chama além dos dois `BindHost*StorageBuffers`; o `BindMultiRangeStorage` marcar sem sincronizar a mesma
faixa.

### 15.27 Decisões sobre CL-D9 e CL-D10 e o que o codador lê (planejador, 2026-11-14; sobre `3213981`)

- **CL-D9, incorporada na forma mais barata:** o contador do item 3 de 15.25 continua por entrada (nenhuma página com
  bit de escrita e alguma com bit de alcance). O texto da linha do relatório e da linha de log diz o alcance: "entries
  with no GPU-written page and a page a written binding reaches past its mark; entries with a GPU-written page are not
  counted". O teste (a) ganha o caso misto (primeira página com bit de escrita, segunda só de alcance): não conta, e o
  teste o diz. Ampliar a detecção por página fica para se a rodada mostrar imagem errada com o contador em zero.
- **CL-D10, incorporada:** a linha completa do registro ganha, para o conjunto de alcance, marcas feitas, marcas
  poupadas pela memoização e palavras lidas (como as do conjunto de escrita). No aceite, o contador do item 2 de 15.25
  é conferido também no FE e no Bananza; se agir em algum, esse jogo entra na comparação contra a ponta anterior, como
  o Ocarina.

**Desenho fechado do delta, para o codador, nesta ordem:** 15.25 (o mecanismo), com esta seção para o texto do
contador e os contadores de custo; 15.13 com 15.15 e 15.17 continuam valendo no que 15.25 não muda (corte, dreno,
composição, política, contador de reuso); 15.21 e 15.24 são os pareceres, com as sequências que os testes (b) e (c)
reproduzem.

### 15.31 Decisões sobre CL-D11 a CL-D13 (planejador, 2026-11-15; sobre `e1b61be`)

- **CL-D11, aceita como está, declarada:** as linhas de log amostram ocorrências (`Common::LogBudget`: as 16 primeiras
  do observador e as 4 primeiras do erro de `nullopt`, depois potências de dois, por sessão), não páginas. A medida é o
  contador; a linha só prova que o caso existe e dá um endereço. Muda para uma linha por página só se a rodada precisar
  saber quais páginas (por exemplo, contador com imagem errada).
- **CL-D12, para depois:** conservar no `gpu-written-lists-harness` a extração do bloco `if (!read)` com os três
  controles do parecer entra em `backlog.md` (mecânica, codador); não segura o aceite, porque a sondagem de 15.30 o
  verificou sobre o código entregue.
- **CL-D13, aceita:** roteiro em `base full` (o revisor já o corrigiu em `windows-pending.md`) e o aceite pelo teto de
  3% por item e 10% de saldo; a regra de sincronização se mede contra a âncora, como 15.27 pede.

### 15.32 Bananza: a etapa 1 original desenha o chão (planejador, 2026-11-15; partidas `221109` e `221854`)

**Build:** `ef6f5b90` com mudanças locais, compilado às 19:53 de 2026-11-14: é a etapa 1 **antes** do delta (bits pelo
alcance inteiro). Não mede o delta. **Medido, uma partida por braço, Bananza no túnel, `base`:** com `cut` o chão de
terra aparece e **sem** os polígonos pretos da releitura de macro (relato do usuário); com `off`, sem chão, como sempre.
`cut`: 20,6 FPS (1% low 3,3), ~10.900 entradas positivas/s depois de entrar no túnel, 99 páginas de lista, escritas da
CPU sobre "palavras da GPU" na hora em que as páginas viram de lista; `off`: 27,4 FPS (1% low 14,3). **Leitura:** o
consumidor resolve o chão (o mecanismo está certo); o custo dessa forma é ~25% no Bananza, além do FE a 7 FPS.
**O que falta saber, com o build do delta (`d8f515e` ou depois):** se o chão continua com os bits só pela marca (se
sumir e o contador de entradas só no alcance subir no túnel, é o limite de CL-B8 agindo: o alcance provado tem de cobrir
o produtor) e quanto das ~10.900 positivas/s sobra; se o custo passar de 3%, o filtro do Fritchii (15.13 passo 9) entra.

### 15.36 Fechamento do ajuste: só escrita da CPU apaga, pela faixa que o cache aplica (planejador, 2026-11-15; sobre `d4f7ff24`)

Substitui o rascunho 15.34 nos itens 1 e 2 (a rodada e a leitura de 15.34 continuam valendo). Volta ao revisor como
delta (a origem das escritas é mecanismo que ele não viu).

**CL-B9, aceito: `WriteMemory` não é a origem.** Os avisos de escrita da CPU chegam ao cache de buffers por dois
caminhos só deles (verificado em `buffer_cache.h`, `vk_rasterizer.cpp` e `gpu.cpp`): (a) `BufferCache::OnCPUWrite`, ramo
não segurado (região não modificada pela GPU), com a faixa **exata** da escrita, antes do seu `WriteMemory`; (b) as
escritas seguradas aplicadas, que saem do coletor em `GPU::Impl::InvalidateGPUCache` e entram por
`RasterizerVulkan::OnCachedWrites` → `BufferCache::CachedWriteMemory`, único chamador. `OnCacheInvalidation`,
`TryCacheInvalidation` e `InvalidateRegion` (invalidação, preservação) chamam `WriteMemory` e **não** apagam. A retirada
fica nesses dois pontos, não em `WriteMemory`. O contraexemplo de 15.35 (flush, preservação, sem escrita da CPU) entra
nos testes e consome A1.

**CL-B10, aceito: a garantia é sobre a faixa que o cache aplica.**
- (a) não segurada: palavras de 4 bytes **inteiras** dentro da faixa exata (como a referência, `ceil(begin/4)` até
  `floor(end/4)`); a palavra parcial fica, porque a memória do jogo já tem os bytes da GPU e os da CPU juntos.
- (b) segurada: a faixa que `CachedWriteMemory` recebe, arredondada ao grão (4 B no padrão, 64 B com `legacy-64`) e
  unida por página pelo `held_write_merge`. Uma escrita original parcial apaga a palavra inteira (ou o grão). É coerente
  com o que a aplicação já faz no host: ela sobe o grão inteiro da memória do jogo, a mitigação declarada do grão
  (`t4-coherence-fix-plan.md`; "G abaixo de 4 B ou desalinhado continua"). Esses bytes passam a vir da cópia, o mesmo
  dado que a aplicação deixou no host; a imprecisão é a do grão, não uma nova.

**CL-D14, incorporada:** conjunto de páginas de lista vazio sai antes de qualquer busca (o FE não tem páginas); a
memoização só é esvaziada quando algum byte saiu da proveniência; contador e tempo das retiradas na linha completa do
registro, medidos no aceite.

**Testes:** os de 15.34, mais: o contraexemplo de 15.35 (sem escrita da CPU, preservação: consome A1); escrita não
segurada parcial e inteira (palavra parcial fica); escrita segurada parcial e inteira atravessando o
`GPUDirtyMemoryManager` real (`Collect`, `Gather`) com grão 4 e 64 (a palavra ou o grão saem); os de 15.21, 15.24 e os
controles de CL-B2. Mutações: apagar em `WriteMemory` derruba o caso de preservação; não apagar derruba o da rodada.

### 15.38 Decisões sobre CL-D15 e CL-D16 e o que o codador lê (planejador, 2026-11-15; sobre `61cb0887`)

- **CL-D15, incorporada:** em 15.36, CL-B10(b), vale o texto do revisor: o arredondamento da retirada é o mesmo da
  aplicação, mas a origem dos comandos nesses bytes passa a ser a **cópia submetida**, que pode diferir do host (é o
  efeito buscado no reuso do Ocarina). Não muda o mecanismo.
- **CL-D16, incorporada:** "único chamador" vira "a família de aplicação de avisos da CPU, em lote
  (`OnCachedWrites`) ou singular (`OnCachedWrite`)"; a retirada fica dentro de `BufferCache::CachedWriteMemory`, sob a
  trava do cache, e não é duplicada se ele delegar ao `WriteMemory` comum (que continua sem retirar).

**Desenho fechado do ajuste, para o codador:** 15.36 com esta seção; a rodada, a leitura e os testes de base estão em
15.34 (no registro, `history/gpu-produced-data-plan-record.md`); 15.35 e 15.37 são os pareceres, com as sequências que
os testes reproduzem. O resto do consumidor fica como 15.25 e 15.27.

### 15.42 Ocarina ainda erra com a retirada: o download do consumidor passa por cima das escritas seguradas (planejador, 2026-11-15; rascunho para o revisor; sobre `e5a353d8`)

**O defeito é um só desde 15.20 (usuário, 2026-11-15):** o que se chamou de "pedras brilhantes" (15.20 a 15.34) são estas **manchas brancas** pela cena, as mesmas em todas as versões do consumidor com `cut`; nenhum ajuste anterior as mudou, o que casa com a causa abaixo, presente desde a etapa 1. **Rodada (medido, uma partida por braço, `ec3c7e3`, `full`):** Ocarina na sacada, `off` com imagem certa (relato do
usuário); `cut` com manchas brancas pela cena. A retirada age (~188/s, ~0,25 ms/s), ~510 positivas/s, 21 páginas de
lista. O jogo faz ~9.200 escritas seguradas por segundo (`Guest CPU writes`: `held`). O build traz também as formas de
textura do Kirby (S17); como o `off` do mesmo build está certo, elas não explicam a diferença.

**Causa (verificado no código; o efeito em jogo é hipótese forte):** uma escrita da CPU sobre página modificada pela GPU
vai à memória do jogo na hora (`core/memory.cpp`, `Write` faz o `memcpy` depois de `HandleRasterizerWrite`) e o aviso
fica segurado até alguém aplicar (`InvalidateGPUCache`, que o split adia para a trás no começo de cada lista submetida,
`gpu_thread.cpp`). A leitura da CPU aplica os avisos **antes** do flush (`GPU::Impl::OnCPURead`: `InvalidateGPUCache` e
depois `FlushRegion`), e a referência faz o mesmo (Fritchii `4f5c531`, `RasterizerVulkan::FlushRegion` e
`FlushGpuWrittenCommandListPages`, com o comentário "Apply them first, or the download writes the stale GPU copy over
them"). O consumidor não: `RasterizerVulkan::ReadGpuWrittenList` chama `BufferCache::DownloadMemory` sem aplicar antes.
Uma escrita da CPU feita depois da submissão da lista corrente e ainda segurada é **sobrescrita na memória do jogo** pelos
bytes velhos do host: o jogo perde o dado que acabou de escrever (o próximo quadro desenha com ele), e a palavra não é
retirada a tempo. A retirada de 15.36 não alcança esse caso porque a aplicação vem depois.

**Ajuste:** no caminho positivo, depois do `DrainBack` e antes do download e da composição, aplicar os avisos segurados,
como `OnCPURead` faz (`GPU::InvalidateGPUCache`, que pela exceção de `AGENTS.md` 4 a frente pode chamar com a trás
drenada; P0 preservado: a trás está parada e não reúne). Com isso o host recebe os bytes da CPU antes do download (nada é
sobrescrito), e a aplicação passa por `CachedWriteMemory`, que retira as palavras (a entrada lê a cópia nelas, o certo
para uma escrita posterior à submissão). Nada mais muda.

**Testes:** no modelo do cache do `gpu-written-lists-harness` (`cache_hooks.cpp`): página de lista modificada pela GPU,
entrada submetida, a CPU escreve A1 depois (segurada, memória já com A1), leitura positiva: a memória do jogo termina com
A1 e a entrada consome a cópia nessa palavra; mutação sem a aplicação: A1 some da memória (derruba). Os casos anteriores
continuam verdes.

**Custo:** uma reunião dos avisos por entrada positiva (no Ocarina ~510/s; no Bananza ~10.500/s, onde já está o dreno);
contado no tempo da frente nelas. **Pare se:** a aplicação na frente pedir trava ou dono além dos de `OnCPURead`.

### 15.44 Decisões sobre CL-D18 a CL-D20 e o que o codador lê (planejador, 2026-11-15; sobre `7676a3d`)

- **CL-D18, incorporada:** a ordem passa a ser **inscrever as páginas da entrada, aplicar os avisos segurados, baixar e
  compor**. A inscrição (sob a trava do cache) vem antes da aplicação, que roda fora dela (`InvalidateGPUCache` toma a
  trava em `OnCachedWrites`), e o download e a composição voltam a tomá-la. Assim a primeira leitura positiva já retira
  como a de uma página conhecida. Muda só a ordem dentro do caminho positivo, depois do `DrainBack`; o revisor confere no
  diff. Teste separado: página conhecida e primeira inscrição.
- **CL-D19, incorporada:** a extração do `gpu-written-lists-harness` passa a cobrir a orquestração real
  (`RasterizerVulkan::ReadGpuWrittenList` ou onde a ordem acima morar), com mutações que tiram ou invertem a aplicação e
  derrubam casos; os controles de CL-B9 e dos grãos de CL-B10 continuam.
- **CL-D20, aceita como limite preexistente, declarada:** a garantia vale para as escritas da CPU cujo aviso e cópia já
  terminaram quando a aplicação roda; uma escrita em curso ou posterior durante o download segue o limite de
  `gpu-contract-inventory.md` 7.1. A causa das manchas continua hipótese forte até a partida do Ocarina com o ajuste.

**Desenho fechado, para o codador:** 15.42 com esta seção; 15.36 a 15.40 continuam como estão.

### 15.45 Relato: a leitura positiva aplica as escritas seguradas antes do download (codador, 2026-11-15; `5f90a66..cdb59d9`)

```text
Item: consumidor de command lists GPU, ajuste 15.42 com 15.44. Commits: `5f90a66..cdb59d9` (2 commits, branch `coder-cl-held-apply`). Relato: `gpu-produced-data-plan.md` 15.45.
Harnesses: gpu-written-lists-harness: puros 40 casos / 13.004.027 asserções; ganchos 10 / 351.477 (3 novos: página conhecida nos grãos 4 e 64, primeira inscrição, nada segurado); -O2 e ASan+UBSan, ordem declarada e sementes 11 e 12. back-stats-harness 14 de 15 (o caso "figures" falha igual na base, como em 15.39).
Mutações: hooks_mutants.py 16 de 16 derrubadas por asserção, controle 0; 5 novas no `vk_rasterizer.cpp` real (sem a aplicação, aplicação antes da inscrição, aplicação sob a trava, tempo, páginas novas).
msvc-check: 5 file(s): 5 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s). Com -Dslots= -Dsignals=public -Demit=: `back_thread_stats.h` limpo; `buffer_cache.h` e `buffer_cache_base.h` só com os erros da base (15.39).
Não compilou na nuvem: `vk_rasterizer.cpp` (só a sintaxe pelo msvc-check e a função extraída); o resto do template de `buffer_cache.h`; o `InvalidateGPUCache` real (`gpu.cpp`).
Só o Windows confirma: build MSVC; Ocarina na sacada com `cut` sem as manchas brancas (hipótese forte, CL-D20); o custo no Bananza (CL-D17).
Custo esperado: uma reunião dos gerenciadores e a aplicação do lote por entrada positiva (Ocarina ~510/s, Bananza ~10.500/s), na frente; medido na linha básica do item ("applying held CPU writes first").
Lacunas locais decididas: a ordem mora em `RasterizerVulkan::ReadGpuWrittenList`; o cache ganha `RegisterGpuWrittenListPages`, e `ReadGpuWrittenList` do cache só baixa e compõe; no harness, o `InvalidateGPUCache` é um substituto que reúne o gerenciador real e aplica como `OnCachedWrites`, e falha uma verificação se chamado com a trava do cache.
Parei por: fim da entrega.
```

- **Sem trava nem dono novos:** a frente chama `GPU::InvalidateGPUCache` fora da trava do cache, depois do dreno, como
  15.43 verificou; as travas tomadas são as de `OnCachedWrites` (texturas e buffers), as mesmas de `OnCPURead`.
- **Contagem:** uma aplicação por entrada positiva, então a contagem é a das positivas; a linha básica ganha só o tempo.
  O mesmo tempo continua somado em `list_start`, que o `InvalidateGPUCache` mede sozinho.
- **Grão 64:** no caso da página conhecida a escrita de 4 bytes vira 64; o caso confere a palavra e o vizinho da GPU a
  0x40, fora do grão.

### 15.47 As manchas do Ocarina são folhagem que o `off` não desenha (planejador, 2026-11-15; relato do usuário)

**Relato do usuário (2026-11-15):** as manchas brancas da sacada são plantas distantes que somem ao chegar perto, e com
`off` elas **nem aparecem**. Logo o `cut` não estraga a imagem do Ocarina: ele faz aparecer draws que dependem de dados
escritos pela GPU (como o chão do Bananza, 15.32), e esses draws saem brancos. **Retirada:** a leitura de 15.20 a 15.42
("o `cut` corrompe comandos no Ocarina"). Os ajustes daquela linha continuam valendo por si (cada um fecha um defeito
verificado no código e aprovado pelo revisor), mas nenhum deles era a causa das manchas.

**O que fica aberto:**
- **Folhagem branca:** defeito de desenho desses draws (shader, textura ou dado que eles leem), a investigar pelo
  roteiro de `docs/measurement.md` 4, começando pela referência (o Fritchii é a de imagem do Ocarina: desenha essa
  folhagem com cor?). Vai para `native-shader-gaps.md` quando houver a primeira divergência.
- **Custo no Bananza** (~28%, 15.33): o filtro do Fritchii (15.13 passo 9), desenho curto.
- **Padrão:** continua `off` até o custo caber; com o custo resolvido, a folhagem branca decide se o `cut` vira padrão
  (folhagem branca contra folhagem ausente é escolha de imagem: pergunta ao usuário, `docs/roles/planner.md` 5).

### 15.48 Decisão do usuário e o caminho do custo (planejador, 2026-11-15)

**Decisão do usuário (2026-11-15):** "não existe escolha. a folha tem que ser desenhada certo e sem custo". O `cut` só
vira padrão com a folhagem do Ocarina certa **e** o custo dentro do orçamento (3% por item) nos quatro jogos; não há
pergunta de gosto entre folhagem branca e ausente (substitui o último item de 15.47).

**Custo (Bananza, ~10.500 entradas positivas/s, ~28%):** dois caminhos, nesta ordem.
1. **Medida antes do desenho (classe localizada, só estatística):** quantas entradas positivas começam dentro dos dados
   de um método em curso (`dma_state.method_count` diferente de zero no início da entrada) e, delas, quantas são carga de
   macro do 3D ou inline do compute. É o que decide o filtro do Fritchii (15.13 passo 9: só essas são candidatas, e a
   trás confere as outras depois). Se o filtro tirar a maior parte, ele entra; se não, vai direto ao item 2.
2. **Etapa 2, a cópia na hora do produtor** (15.8: o caminho normal da referência, `Nx2ReadListCopy` no Fritchii
   `4f5c531`): a trás copia as páginas de lista logo depois do trabalho que as escreve, e a frente lê a cópia sem
   drenar. Pede os protocolos de CL-B3 e CL-B4 (posição do escritor, canal pendente, staging não coerente); desenho
   próprio, com a referência como base.

**Folhagem branca (Ocarina):** pela regra de defeito visual, primeiro a referência: o Fritchii desenha essa folhagem com
cor? Depois, a primeira divergência num desses draws (captura do Nsight com `cut` na sacada).

### 15.50 Segunda leitura: o que falta na folhagem do Ocarina e por que o `cut` custa (sessão de apoio do usuário, 2026-11-15; sobre `3b1c0c6`; só leitura de logs e de código)

(15.49 fica reservado ao relato da medida pedida em `inbox/coder.md`.)

**A. Folhagem do Ocarina: com `cut` o tradutor recusa quatro programas gráficos que o `off` nunca vê.**
**Medido** (logs guardados; três partidas `cut`: `232957`, `065936`, `074537`; duas `off`: `232830`, `065820`): com
`off`, zero linhas `Native graphics shader rejected` e zero `Native graphics draw failed`; com `cut`, as mesmas quatro
recusas nas três partidas e de 1.024 a mais de 4.096 draws falhados por partida.

| Programa (endereço em `074537`) | Instrução | Motivo | Palavras |
| --- | --- | --- | --- |
| `0x115d7fac00`, chave `6bf44a32799776dc`, **estágio 7 (`Task`)** | `0x410` | `native uniform predicate-to-register mode` (16 a 17 por partida) | `3f057883 00000040 08000000 000fc400` |
| `0x115d70f100` | `0x7110` | `native return linkage mode` | `02007950 ffff8ee0 03c3ffff 000fea00` |
| `0x115d7ffc00` | `0x1bb0` | `native return linkage mode` | `00007950 ffffe440 03c3ffff 000fea00` |
| `0x115d732600` | `0x21d0` (`0x370` em `ec3c7e3`) | `native register shadowing mode` | `00e97a02 01008900 00000f00 000fc400` |

**Leitura:** a folhagem é desenhada por pipelines de task e mesh cujas contagens a GPU escreve (por isso só existe com
`cut`), e parte desses pipelines falha na tradução. As capturas do usuário (2026-11-15: Vibeden `cut`, Fritchii v5.8.4,
Vibeden `off`) mostram dois defeitos, não um: (1) a folhagem de perto **não aparece nem com `cut`** (a árvore continua
seca, o arbusto não existe), o que casa com draws falhados (hipótese forte); (2) as plantas distantes aparecem brancas e
brilhantes (causa aberta: pode ser um passe que falta por recusa, ou textura errada num programa aceito). A referência
desenha as duas certas, então a pergunta de 15.48 ("o Fritchii desenha com cor?") está respondida: sim.
**Nenhum dos quatro programas está em `shaders.zip`** (conferido no manifesto): eles só são traduzidos numa partida com
`cut`, e nenhum dump veio de uma.

**O que fazer, em ordem:**
1. **`UP2UR` com máscara geral (caminho curto, porte; `AGENTS.md` 2).** `LowerUniformPredicateToRegister`
   (`lowering/predicate.h`) só aceita a máscara `1`; o programa de task usa `0x40`. O Fritchii (`nx2` `f66ea63`,
   `lower_to_maxwell.h`, `case 0x883`) aceita qualquer máscara até `0x7f`: zera o destino e, para cada bit `k` da
   máscara, põe `UPk` (bit `6-k` do registrador de predicados uniformes) no bit `k`. A forma de hoje é o caso `k = 0`.
   Teste: as palavras acima e a máscara `1` com o mesmo resultado de hoje; mutação no deslocamento.
2. **Dump numa partida `cut`** (usuário): Ocarina na sacada, `EDEN_POLICY=gpu_written_lists=cut`, `dump_guest_shaders`
   ligado, cache de shaders do jogo fora do lugar. Traz os quatro recusados e os programas dos draws que aparecem brancos.
   Com ele: as duas recusas de `return linkage` e a de `register shadowing` viram itens de `native-shader-gaps.md`, e
   `fingerprint.sh check` com a regra D1 de S18 diz se o índice dinâmico sem base (G1) atinge os programas da folhagem.
3. **Só depois, se as plantas distantes continuarem brancas com zero recusa:** captura do Nsight de um desses draws
   (`docs/measurement.md` 4).

**B. Custo no Bananza: o que custa é o dreno completo por entrada, não a leitura.**
**Medido** (`232700`, Bananza no túnel, `cut`): 13.669 positivas/s, 520 ms/s da frente nelas (38 µs por entrada), 442 kB/s
compostos, ou seja **~32 bytes (8 palavras) por entrada**, em 99 páginas: ~490 entradas por quadro, cada uma os
argumentos de um draw. **Verificado no código:** cada entrada positiva faz `split.Drain` completo, `InvalidateGPUCache` e
a leitura do cache (`DmaPusher::ProcessGpuWrittenEntry`, `RasterizerVulkan::ReadGpuWrittenList`). Como entre duas
entradas a frente manda os draws da anterior, o dreno seguinte espera esses draws: frente e trás andam em série ~490
vezes por quadro. A referência não drena (`Frizti/Fritchii` `nx2` `f66ea63`):
- `GpuSplit::WaitForWriters` espera só até `last_writer_position`, a posição do último trabalho **que escreve** (dispatch
  de compute, cópia de DMA) que a frente mandou; depois da primeira entrada do lote, as outras não esperam nada;
- `BufferCache::Nx2ReadListCopy` devolve `Synced` quando nenhuma escrita da GPU chegou à página desde a última
  sincronização (`synced_writes == writes`): a entrada lê a memória do jogo, sem tocar o cache;
- só a página reescrita usa a cópia feita pela trás logo depois do produtor (`Copied`), e a página escrita por draw
  espera o último ponto de sincronização (`WaitForSync`), não a fila inteira.

**Proposta de ordem para o custo (substitui a ordem de 15.48; o planejador do item decide):** a etapa 2 de 15.48 tem
duas metades de custo muito diferente, e a primeira não pede os protocolos de CL-B3 e CL-B4.
1. **Metade barata, "página sem escrita nova não drena":** a trás conta as escritas da GPU por página de lista (o passo 3
   de 15.13 já passa por lá) num contador que a frente lê; a frente guarda, por página, o valor da última leitura com
   dreno e o conjunto de proveniência daquele momento; a frente guarda também a posição do último trabalho que pode
   escrever pelo cache de buffers. Entrada positiva: espera a trás passar dessa posição (espera dirigida, como o corte de
   15.13 passo 1); se o contador das páginas não mudou, compõe da memória com a proveniência guardada, sem dreno, sem
   `InvalidateGPUCache` e sem download (não há download, então nada sobrescreve escrita segurada: 15.42 não se aplica);
   se mudou, o caminho de hoje. A retirada de 15.36 tem de mexer no mesmo contador. **Hipótese a medir antes:** quase
   todas as ~490 entradas por quadro caem no caso sem escrita nova (a GPU escreve as páginas uma vez por quadro).
2. **Metade cara, a cópia na hora do produtor:** só se o que sobrar do item 1 ainda passar de 3%.
3. **O filtro de `method_count`** (pedido em curso) continua útil como número, mas não ataca o dreno das entradas que
   são de fato da GPU; não deve decidir sozinho.

**Medida que decide o item 1 (acrescentar ao pedido em curso, mesma classe, só estatística):** por entrada positiva,
(a) o download achou faixa modificada pela GPU na entrada ou não; (b) o `Drain` encontrou a trás com trabalho pendente
ou não, e o tempo dele separado do tempo da leitura; (c) quantas escritas da GPU por segundo cruzam páginas de lista.
Se (a) for "não" na grande maioria, o item 1 resolve.

**C. Ligação com S18 (`native-shader-gaps.md`).** Conferido em `TryGetConstBuffer` e `Track` (`texture_pass.cpp`): com
`GetCbufU32(b, idx << s)` a função devolve `nullopt` e a busca em largura **desce pelo operando de offset** da leitura;
se o índice vem de storage, lança; se vem de outra leitura de cbuf, devolve essa leitura como se fosse o handle. O caso
do FE é isso (verificado pela leitura; o efeito na imagem é hipótese). É defeito da classe "funciona por acaso"
(`AGENTS.md` 5.2) no caminho comum, não só lacuna do Kirby: D1 merece passar à frente na fila do revisor, e D2/D3 (Kirby,
que não é jogo de referência e não chega ao jogo) ficam atrás do Ocarina e do Bananza pela ordem da seção 1. A contagem
do array dinâmico limitada pelo cbuf deveria ser o desenho, não o plano B: ler handle além do cbuf ligado não tem
sentido, e é o que segura o custo no FE.

### 15.51 Dump da partida `cut` e pedidos propostos (sessão de apoio do usuário, 2026-11-15; sobre `725df8de`)

**Chegada `2026-11-15-ocarina-cut-430c392`** (partida `081947`, Ocarina, `cut`, cache de shaders frio, `dump_guest_shaders`):
no zip entraram só os 15 nativos recusados e os programas de task e mesh (44 arquivos; o resto da pasta estourava o teto
de 50 MiB e uma parte dos `.env` tem nome igual e conteúdo diferente do guardado, o que recusa a chegada inteira). O
usuário tem o zip completo (`dump_zelda.zip`, 3.005 arquivos). O log da partida não foi guardado em `docs/logs` (falta
de tempo da sessão; o usuário o tem).

**Medido nessa partida (cache frio, uma partida):** as mesmas quatro recusas gráficas de 15.50 (19, 7, 6 e 5 linhas) e 37
linhas de draw falhado; **nenhuma** recusa de handle de textura nem de expressão de tabela em buffer. Logo, com cache
frio, o que o tradutor recusa da folhagem são só os quatro programas; a hipótese de G1 (S18) nas plantas brancas não
tem evidência no log e só a comparação de IR dos programas aceitos a testaria.

**Pedidos propostos, na ordem (o planejador do item põe na caixa; um por vez):**

```text
Papel: codador. Item: folhagem do Ocarina com `cut`, recusas do tradutor nativo (15.50 A).
Classe: caminho curto de porte (AGENTS 4, forks primeiro); revisão do diff.
1. UP2UR (0x883) com máscara geral: `LowerUniformPredicateToRegister` (`lowering/predicate.h`) aceita máscara até 0x7f,
   destino zerado e, por bit k da máscara, UPk (bit 6-k de UniformPredicates) no bit k. Origem: Fritchii `nx2` f66ea63,
   `lower_to_maxwell.h`, case 0x883 (conferir na cópia `xDarkWindx/xFritchx` e no Lichii, que vence em conflito).
   Programa: `0400486024dec000_native_115d3fac00_rejected_at_410.bin` (task), palavras 3f057883 00000040 08000000 000fc400.
   Teste: essas palavras; máscara 1 igual a hoje; mutação no deslocamento. RECORD_REVISION e `fingerprint.sh write`.
2. `native return linkage mode` em `..._115d30f100_rejected_at_7110.bin` e `..._115d3ffc00_rejected_at_1bb0.bin`, e
   `native register shadowing mode` em `..._115d332600_rejected_at_21d0.bin` (MOV de cbuf 0xa02): dizer qual condição
   de `control_scope.h` / `operands.h` cada um quebra e o que a referência faz; porte se couber, senão parar e relatar.
Windows: Ocarina na sacada com `cut`, cache de shaders fora do lugar: zero `Native graphics shader rejected`; a árvore e
o arbusto das capturas de 2026-11-15 aparecem; dizer se as plantas distantes continuam brancas.
```

```text
Papel: codador. Item: custo do consumidor no Bananza (15.50 B). Classe: localizada (só estatística).
Acrescentar ao pedido de 15.48 item 1, na mesma linha básica: por entrada positiva, (a) o download achou faixa
modificada pela GPU na entrada (sim/não); (b) o `Drain` encontrou a trás com trabalho pendente (sim/não) e o tempo do
dreno separado do da leitura; (c) escritas da GPU por segundo que cruzam páginas de lista. Decide a metade barata de
15.50 B (página sem escrita nova não drena); se (a) for "não" na maioria, o desenho dela entra antes da cópia.
```

**Para o planejador de S18:** D1 à frente na fila do revisor; D2 e D3 atrás do Ocarina e do Bananza (15.50 C).

### 15.52 O que o planejador do item aproveita de 15.50 e 15.51 (planejador, 2026-11-15; sobre `0bf7363c`)

**Conferido nos logs guardados (`ec3c7e3`, `e2787ab`):** com `off`, zero recusa nativa; com `cut`, além das quatro
recusas gráficas de 15.50 (UP2UR máscara 0x40; `return linkage` em dois programas; `register shadowing`), aparecem
**recusas de compute** que 15.50 não lista: `byte permutation`, `high effective address`, `indexed constant load` e
`return linkage` (33 linhas na partida `065936`). Como o `cut` faz rodar trabalho que antes não rodava, esses computes
podem ser os que geram os dados da folhagem; entram na mesma análise.

**Decisões:**
- **Folhagem: primeiro as recusas, antes de qualquer captura** (15.50 A). Vai ao codador como porte (caminho curto), o
  `UP2UR` geral do Fritchii e a análise das demais recusas, gráficas e de compute, contra a referência.
- **Custo: aceita a divisão de 15.50 B.** A "etapa 2" de 15.48 vira duas: (B1) página sem escrita nova da GPU desde a
  última sincronização não drena (lê a memória), como a referência; (B2) a cópia na hora do produtor, só se o que
  sobrar passar de 3%. Antes do desenho de B1, os contadores (a), (b) e (c) de 15.51 se juntam à medida de 15.48 item 1.
- **Os dois vão num lote** (`docs/inbox/coder.md`): commits independentes, um build; o porte pede revisão do diff, a
  medida é só estatística.
- **S18 D1 à frente na fila do revisor**, logo depois do pedido 48 (risco de imagem errada no FE, defeito no caminho
  comum); D2 e D3 atrás do Ocarina e do Bananza. O dono de S18 é o planejador de shaders; aqui só a fila.

### 15.53 Relato: contadores do caminho do custo no Bananza, parte (B) do lote (codador, 2026-11-15; `c8119ab..f66ede3`)

A parte (A) do lote (recusas do tradutor no Ocarina) **não foi feita nesta sessão**, por pedido do usuário ("somente os
contadores do Bananza"); continua em aberto na caixa.

```text
Item: consumidor de command lists GPU, 15.48 item 1 e 15.51 (a) a (c). Commits: `c8119ab..f66ede3` (1 commit de código) e o deste relato. Relato: `gpu-produced-data-plan.md` 15.53.
Harnesses: back-stats-harness: 16 casos (1 novo), -O2 e ASan+UBSan, ordem declarada e sementes 11 e 12: 15 passam nas 6 execuções; a falha é o caso E2E do perf-report ("PrepareCounter ... outside the level (basic)"), que falha igual na base `c8119ab` (15 casos, 1 falha; já registrada no validation-log em 2026-11-14, DP0).
Mutações: 3 de 3 novas derrubadas por asserção (cost-macro-inline-swapped, cost-drain-as-count, cost-not-taken), 16 de 16 no total; controle 0 de 15 (rodado com o caso E2E fora, numa cópia local do mutants.py: o mutants.py do repositório para no controle por causa da falha preexistente).
msvc-check: 9 file(s): 9 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: `dma_pusher.cpp`, `gpu_split.cpp`, `buffer_cache.h` (templates), `back_thread_stats.cpp` fora do harness; o harness compila o `back_thread_stats.cpp` real (linha do relatório).
Só o Windows confirma: os números no Bananza no túnel com `EDEN_POLICY=gpu_written_lists=cut` e `EDEN_BACK_THREAD_STATS=1` (linha básica "GPU-written command lists (15.13)", trecho "cost path (15.48, 15.51)").
Custo esperado: nenhum com as estatísticas desligadas (cada contagem e o carimbo novo estão sob BackStats::Enabled(); com elas ligadas, um carimbo a mais por entrada positiva e um MeetsListPages por escrita da GPU no cache de buffers). Caminho comum tocado sem mudar comportamento: o retorno de GpuSplit::Drain e de DownloadMemory/DownloadBufferMemory (valor novo, ignorado pelos outros chamadores) e a checagem de sujeira do payload de macro/inline, que passou a usar o helper.
Lacunas locais decididas: helper `DmaPusher::ClassifyEntryStart` (enum `EntryStart`) usado também pela checagem de sujeira, para o contador e a checagem não divergirem; entrada retomada não é classificada; (c) conta escritas, não bytes.
Parei por: fim da entrega (parte B).
```

- **Como ler a linha no Windows.** "starting inside a method's data N/s (3D macro M/s, compute inline K/s)": M + K é o
  que o filtro do Fritchii deixaria como candidato; N − M − K são entradas que começam em dados de outro método; o resto
  das positivas (menos as retomadas) começa num cabeçalho de comando. "download found GPU-modified bytes": se for pequeno
  perto das positivas, a metade barata de 15.50 B (página sem escrita nova não drena) pega a maior parte. "drain found
  the back with work" e "drain time": o tempo da frente sem o dreno e sem a aplicação das seguradas é o da leitura.
  "GPU writes over known list pages": produtores do cache de buffers apenas (`MarkWrittenBuffer` e o espelho de cópia
  DMA), os de fora não aparecem (15.13 passo 8).
- **Limite de (b):** "com trabalho" é `consumed` diferente da posição de escrita no início do dreno; como a trás publica
  `consumed` em degraus (a cada 4.096 palavras e quando esvazia), uma trás que já executou tudo mas não publicou conta
  como "com trabalho" (o dreno então é curto). O tempo do dreno separa os dois casos.
- **Limite de (a):** conta só o que o download do cache de buffers copiou (faixa marcada no rastreador e em
  `gpu_modified_ranges`); escrita da GPU por imagem ou engine fora do cache não aparece.
### 15.54 O item (A) do lote foi feito pelo planejador de shaders (2026-11-15; `2de63a61`)

As recusas do Ocarina com `cut` (UP2UR e as demais, gráficas e de compute) estão resolvidas no lowering:
`native-shader-gaps.md` S17.5. A caixa do codador ficou só com o item (B), a medida do custo no Bananza.

### 15.55 Parecer do diff dos contadores de custo sobre `f66ede3` (revisor, 2026-11-15)

**Veredito:** aprovado. [B] abertos: nenhum. Relato 15.53; não aprova o filtro nem a ausência de dreno.

- **[D] CL-D22:** download zero não prova ausência de produtor pendente na trás ou fora do cache de buffers
  (verificado: a consulta acontece depois do dreno e só conta suas cópias). Alternativa: usar a linha para escolher a
  investigação; qualquer regra de pular dreno precisa provar ordenação/publicação e ter desenho próprio.
- **Fora do diff:** nenhum defeito crítico novo. O retorno novo de `DownloadMemory` e a soma de bytes continuam
  sendo calculados sem estatísticas; seu custo não é zero por definição, e a linha do dreno inclui a publicação de
  `consumed`, como o relato declara (verificado nos corpos reais).

**Rodou:** só leitura da classificação compartilhada, do dreno, das cópias e da linha. Conferido no relato: 16 casos,
15 verdes, falha E2E preexistente; dois builds, três ordens; 3 novas mutações, 16 totais, controle sem E2E verde;
MSVC-check 0. **Não rodou:** testes repetidos, MSVC/jogo/A-B; falta a medida do Bananza. Próximos ids: CL-B11/D23.

### 15.56 FE com `cut`: imagem certa (planejador de desempenho, 2026-11-16)

Usuário, sobre a rodada de `12bc77a3` (`draw-path-plan.md` 25 e 25.1): FE com `cut`, imagem certa e 28 FPS na
captura. Para 15.48 ainda faltam a folhagem do Ocarina e o custo nos quatro jogos. Os `Unmapped Device ReadBlock`
de `172739` não são do `cut`: 3,2 por segundo com `cut` e em `211542` sem (mesmos tamanhos e primeiro endereço).

### 15.57 Custo do `cut` no Bananza: trabalho a mais contra mecanismo (planejador, 2026-11-16; `logs/2026-11-16-paralelo-f49ab9a/`, `195421` com `cut`, `195639` sem; nível 1; uma partida de cada)

**Pergunta do usuário:** sem `cut` o Bananza não desenha metade das coisas; comparar o quadro com e sem é justo?
**Não é.** O quadro com `cut` mistura dois custos, e só um deles é do mecanismo:
- **Trabalho de desenhar o que faltava:** draws por quadro 7.937 contra 7.529 (+5,4%); trás ocupada 30,2 contra
  28,8 ms por quadro (+1,4 ms, o mesmo que 408 draws × 3,8 µs). Não é custo do `cut`: é a imagem certa.
- **Mecanismo:** quadro 45,1 contra 33,1 ms (+12 ms); a trás fica ociosa 14,9 contra 4,3 ms por quadro. Na linha de
  15.53 (primeira vez no Windows): 14.966 entradas positivas/s; a frente gasta nelas 526 ms/s (~24 ms por quadro),
  dos quais 322 ms/s drenando a trás (todas as drenagens acharam a trás com trabalho).
- **Métrica justa (proposta, a confirmar pelo usuário):** o critério de 15.48 ("dentro de 3%") vale para o **mecanismo**:
  o tempo da frente nas listas e a trás ociosa a mais, por quadro. O trabalho a mais (trás ocupada, draws por quadro) é
  a imagem certa e não conta. Hoje o mecanismo custa ~12 ms por quadro no Bananza: o `cut` continua fora do padrão.
- **O que a linha diz do caminho (15.52):** 94% das entradas positivas começam dentro dos dados de uma macro do 3D, então
  o filtro do Fritchii não tira a maior parte. Só 7% dos downloads acharam bytes escritos pela GPU (1.042/s), o que
  aponta para B1 (página sem escrita nova não drena); mas os produtores do cache de buffers escrevem sobre páginas de
  lista 14.507 vezes/s, quase uma por entrada: uma regra de B1 apoiada nessas marcas pularia pouco. B1 pede desenho
  que diga com qual marca prova "nada novo" (CL-D22) antes de prometer ganho. Confundidor: a partida com `cut` usou
  `draw_sides=parallel` (efeito de ~1 ms, `draw-path-plan.md` 26.2).

### 15.58 Decisão do usuário: o `cut` é o padrão, e o mecanismo se otimiza (2026-11-16)

"Não tem como jogar Bananza nem Ocarina sem; o mecanismo vai ter que ter; o que tem que fazer é otimizar até o talo"
(capturas do usuário: sem `cut` o Bananza perde as paredes da caverna). Substitui o critério de padrão de 15.48: o
`cut` vira padrão já (`off` continua selecionável), e o custo do mecanismo (15.57) passa a ser o item de desempenho
mais alto do roteiro (`performance-roadmap.md` 5, passo 4). Derrubaria: imagem errada com `cut` num jogo que com `off`
estava certo.

### 15.59 LW-1: uma leitura por corte (planejador, 2026-11-16; desenho fechado; classe contrato; revisão em lote)

**Problema (medido, 15.57; Ocarina na mesma rodada):** cada entrada positiva faz `Drain` completo e lê pelo cache de
buffers (`DmaPusher::ProcessGpuWrittenEntry`, `BufferCache::ReadGpuWrittenList`). Bananza: 14.966 entradas/s, 136 cortes/s,
322 ms/s de dreno; só 7% das leituras baixam bytes novos. Ocarina: 1.192 entradas/s, 608 cortes/s, 96 ms/s na frente
(22 de dreno, o resto é a espera da GPU no download, que é LW-2).

**Por que pode (verificado no código e na semântica de 15.13 passo 1):** uma entrada com o bit de sync é a espera de
nível de host e marca o corte (`NoteListCut`); uma entrada sem ele não espera nada no hardware e só pode contar com o
que a GPU escreveu antes do último corte. O dreno por entrada dá mais do que isso (vê produtores depois do corte).

**Mecanismo:**
1. **Foto da frente** (`ListSnapshot`, cabeçalho puro em `gpu_written_list.h`): a época do corte em que foi tirada, as
   páginas de lista que cobre e, para elas, as faixas que o registro diz escritas pela GPU, com os bytes copiados.
2. **Entrada positiva com cópia da submissão** (as retomadas seguem como hoje): se a foto é da época atual, cobre todas
   as páginas da entrada e nenhuma escrita da CPU sobre palavra da GPU mudou o registro desde ela (geração atômica,
   aumentada onde hoje se conta `CPU writes over GPU words on known list pages`), a entrada é composta da foto pelo
   mesmo `Compose`, **sem dreno e sem cache**. Senão: dreno como hoje, o cache de buffers registra as páginas da
   entrada, baixa o que está sujo em **todas** as páginas de lista conhecidas, tira a foto nova e a entrada é composta
   dela.
3. **Política `gpu_list_reads = entry | cut | verify`**, padrão `cut` (decisão vigente de `plan.md` 4: conferência com
   zero diferença liga no `dev`). `entry` é o de hoje. `verify` decide como `cut`, compõe da foto, depois drena e lê
   como `entry`, usa o resultado de `entry` e conta as entradas com bytes diferentes (linha de erro limitada
   `[GpuListReads] verify difference`).
4. **Contadores** na linha de 15.13: entradas compostas da foto, fotos tiradas e por motivo (época nova, página fora,
   geração da CPU, sem cópia), bytes copiados para a foto.

**O que não muda:** a classificação por bits de página, a espera do corte (`WaitListCut`), o caminho das retomadas, o
caminho `off`. A frente continua sem consultar cache fora do dreno (`AGENTS.md` 4).

**Testes:** casos puros da foto (cobertura, composição igual à de `Compose` com o registro, página fora, época velha,
geração) com mutações; política no `policy-harness`; `msvc-check`.

**Esperado (hipótese):** Bananza, drenos de ~15 mil/s para ≤ ~150/s e a frente nas listas de ~24 para ~2 ms por quadro;
Ocarina, ~1 ms por quadro. **Portão:** `verify` com 0 diferenças nos três jogos que usam listas; ganho no Bananza
abaixo de 5 ms por quadro faz rever a hipótese antes de LW-2. **Derrubaria:** diferença no `verify` (um jogo que
depende de escrita da GPU sem sync); a foto custando mais que o dreno (páginas de lista demais).

**Depois (LW-2):** a espera da GPU no download (o resto do Ocarina): a cópia feita logo depois do produtor, como o
Fritchii (15.48 item 2), para a frente esperar só o tick dela.

### 15.60 LW-1 entregue (planejador, 2026-11-16; `3fa8b8f4..ffda7e61`; implementação por subagente, conferida por mim)

**Conferido no diff:** o caminho da foto em `DmaPusher::ProcessGpuWrittenEntry` não drena nem chama rasterizador ou
cache (só a tradução de página que a classificação já fazia); a foto é tirada depois do dreno, pela mesma regra de
`ReadGpuWrittenList`. **Decisões do implementador aceitas:** a geração sobe também em `WriteMemory` e na retirada de
`NoteCpuWriteApplied` (mais retomadas, nunca menos); a época mora na frente do split e anda em `Start` e `Stop`; com
`held_write_answer=lock` (não é o padrão) a escrita da CPU pode não mover a geração a tempo, então a leitura vira
`entry`, com aviso `[GpuListReads]`; `verify` compara também a entrada que acabou de tirar a foto. Hipótese aberta:
uma escrita da CPU que lê o bit do espelho logo antes do registro da página ser limpo (o `verify` mostraria).
**Rodou (relato):** gpu-written-lists 48 casos puros e 14 de ganchos, O2 e ASan, três ordens; mutações 10 da foto e
27 de ganchos derrubadas, controle 0; policy 87 casos e 8 mutações; back-stats 26 de 27 (falha de base); msvc-check 16
arquivos, 0 achados. **Não rodou:** compilação real de `vk_rasterizer`, `buffer_cache.h`, `back_thread_stats.cpp`; jogo.
**O Windows tem de mostrar:** na linha de 15.13, entradas compostas da foto perto das positivas, fotos perto dos cortes
(Bananza ≤ ~150/s), leituras fora da foto 0; `verify` com 0 diferenças no Bananza, no Ocarina e no FE; a frente nas
listas e o quadro contra `195421` e `194041`. **Risco:** o FE tem ~1.000 páginas de lista; se a foto custar mais que o
dreno, é o "derrubaria" de 15.59.

### 15.61 Rodada de `95b4c41`: LW-1 ganha no DK e perde no Zelda; a escolha passa a ser automática (planejador, 2026-11-17; `logs/2026-11-16-lw1-95b4c41/`; uma partida de cada, nível 1)

- **Conferência (`verify`):** 0 entradas com bytes diferentes no DK (16.650 comparadas/s), no Zelda (1.044/s) e no FE.
  O FE não tem entrada positiva nessa cena (0/s): o LW-1 não muda nada nele.
- **Velocidade, padrão (`211903`, `211559`) contra `195421`/`200944` e `194041` do mesmo dia:** DK 47,5 → 39,5 ms (21,1 →
  25,3 FPS); 16.949 de 17.000 entradas/s compostas da foto, 50 fotos/s, frente nas listas ~474 → 206 ms/s. **Zelda 45,6 →
  55,7 ms (21,9 → 18,0 FPS)**: só ~3,5 entradas por foto, 259 fotos/s de ~163 KB, frente nas listas 140 ms/s (era 96),
  ~0,5 ms por foto. **Hipótese:** a foto baixa as 41 páginas de lista e espera a GPU terminar o que escreve em página que
  a entrada não pede.
- **LW-1b, desenho curto (classe contrato, dentro de 15.59):** modo `auto`, o novo padrão de `gpu_list_reads`: por corte,
  a frente usa a foto ou a leitura por entrada conforme o **custo medido por entrada** em cada uma (média móvel do
  tempo da frente nas listas dividido pelas entradas, por modo); fica no mais barato e, a cada 64 cortes, prova o outro
  modo num corte para atualizar a média. Critério escrito e contado (`AGENTS.md` 4, sugestão por comportamento
  observado, sem jogo citado): linha com cortes em cada modo, trocas e o custo médio de cada um. `cut` continua forçando
  a foto e `entry` a leitura por entrada. **Feito no `dev` (LW-1b):** `ReadModeChooser` (puro, ticks injetados, média 1/8, intervalo de prova 64 x razão entre as médias, limitada a 1..16,
  prova a cada 64 épocas com entrada na razão 1), relógio `BackStats::Stamp` (rdtsc, funciona sem estatísticas); o custo da época
  inclui a foto retomada e não inclui os comandos; o modo é decidido na primeira entrada positiva da época e vale nela. **Esperado:** Zelda de volta a ~45 ms, DK mantendo ~39,5. **Derrubaria:** a
  troca oscilando a cada prova (custos próximos), ou o Zelda não voltar.
