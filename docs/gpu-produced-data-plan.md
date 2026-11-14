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
| Consumidor de command lists GPU, seção 15 | `aprovado` (desenho da etapa 1, 15.16); implementação com o codador (15.17) | codador | 15.16, 15.17 |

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

### 13.12 Revisão do rascunho A3/A4 (revisor, 2026-11-08, árvore `f4672da`)

**Veredito: ajustar antes do fechamento; direção aceita para diagnóstico, sem liberar implementação pelo rascunho.**
Uma leitura histórica de buffers existentes, no dono e sem alimentar execução, é um primeiro consumidor útil de A3/A4.
Aceito explicitamente a captura síncrona e a restrição condicional do Composite nesse alcance, com as deixas abaixo.
Não é aceite da 4.2, da versão exata de comandos do guest, do terreno do Bananza ou de um executor geral.
Rodada única conforme AGENTS 2; somente leitura. A base recebida não muda os caminhos de fonte citados no rascunho.

#### Todos os bloqueantes

- **[B] B1 — split 2 tem consumidores de NI anteriores/alternativos à cópia para o ring.** A regra de 13.2/13.10
  “NI no split é observado no payload já copiado no ring” cobre o caminho `GpuSplit::MultiMethod`
  (`src/video_core/gpu_split.cpp:285-298`), mas não todos os caminhos que `DmaPusher::CallMultiMethod` escolhe.
  Em `dma_pusher.cpp:311-325`, FrontRunsMacros desvia para FrontCallMultiMethod antes de chegar ao MultiMethod
  normal de `:329`. Em Maxwell3D, parâmetros NI de macro são copiados para `fs.parameters` e podem executar a
  macro ali, retornando **sem** o payload original no ring (`engines/maxwell_3d.cpp:925-937`); o JIT/interpreter
  consome esse vetor em `:1048-1056`. Kepler também carrega os valores e os entrega às chamadas escalares da
  frente, que acumulam os parâmetros, em vez de enviar o NI original (`kepler_compute.cpp:454-465,472-480`).
  Mesmo no NI Maxwell que termina em `split.MultiMethod`, a frente pode ler o span em `:960-972` antes do memcpy
  posterior em `:1014`. Com C2/C3 mutável, os valores da primeira leitura não estão provados pelos da segunda.
  **Consequência:** só instrumentar o memcpy do ring pode omitir parâmetros consumidos ou atestar igualdade usando
  valores diferentes dos que alimentaram o estado/macro da frente. Isso viola a observação da carga efetiva exigida
  em 13.1/13.2; não é resolvido pelo limite de C5/C6 (que exclui releituras internas, não esses argumentos de entrada).
  **Para fechar:** definir a evidência para cada rota real em split 0/1/2: observar a cópia/carga efetivamente usada
  por aquele consumidor, ou marcar sua observação explicitamente indisponível, preservando a fonte de execução.
  Não criar outra releitura do guest como prova nem supor que as escritas emitidas pela macro são seu payload de
  entrada. O teste de NI precisa alcançar FrontRunsMacros/FrontCallMultiMethod reais, incluindo macro que termina
  no lote, parâmetros que atravessam entradas e span que muda entre leitura da frente e cópia do ring. Mutação que
  atribua ao primeiro consumidor os bytes da segunda leitura deve falhar. O fechamento decide quais rotas observar
  e quais limitar; não se escolhe aqui uma implementação de hook.

#### Respostas a 13.11 e deixas para o fechamento

1. **[D] Corte/prefixo: sim, para a garantia limitada proposta, condicionado a B1.**
   O marcador depois do bind/pré-prefixo e antes dos métodos está alinhado com `control/scheduler.cpp:19-48` e
   `dma_pusher.cpp:121-164`. Push solta `scheduling_guard` antes de DispatchCalls (`scheduler.cpp:35-48`);
   não há motivo para adquirir esse guard novo no callback de captura. Consulta posterior ao marcador evita o
   falso negativo da primeira escrita ainda na fila. Não achei outro produtor **de buffer gravado** que o texto
   declare incorretamente concluído: ele já exclui sinks, draws adiados, produtores fora da cobertura e dependências
   não identificadas. Manter essa separação: `EngineInterface::ConsumeSink` só materializa quando chamado
   (`engine_interface.h:41-45`) e DrawDeferred depende de outro método (`maxwell_3d.cpp:346-351`). Não consumi-los
   para obter uma referência aparentemente mais completa. Binding/MarkWrittenBuffer não vira prova de execução.

2. **[D] Captura síncrona: aceita como ensaio histórico opt-in, não como equivalência de execução.**
   `Scheduler::Flush` devolve o tick da submissão (`renderer_vulkan/vk_scheduler.cpp:61-65,387-394`); consumir o
   Call no ring não basta. Esperar esse tick, invalidar staging e copiar bytes próprios é uma sequência adequada.
   O submit extra efetivamente chama ResetCounter (`vk_scheduler.cpp:469-471`), cujo reset/abandono está em
   `vk_query_cache.cpp:198-211`; declarar essa perturbação é necessário e o rascunho o faz. Não bloqueio esta fatia
   à espera do conserto 7.5, mas comparações visuais/pacing não podem ser causalidade nem equivalência. A ordem
   de captura pré-SafeRead é útil porque o SafeRead pode baixar dados (`core/guest_memory.h:127-144`).

3. **[D] Mapa/lifetime: direção suficiente para fechar, com fronteiras operacionais a explicitar.**
   Map/MapSparse/Unmap são as entradas de mutação das tabelas lidas (`memory_manager.cpp:218-248`); ambas as
   tabelas/páginas grandes passam por elas. Views nativas compartilham o mesmo objeto gmmu
   (`nvhost_as_gpu.cpp:317-323`): a guarda deve pertencer ao **MemoryManager**, não ao fd/view. Não achei outro
   mutador público das tabelas que escape ao recorte. A geração no início da mutação não substitui a guarda.
   Preservar mapa → cache, try-lock de mapa e soltura antes do submit/poll; callbacks de Unmap passam por textura
   e buffer (`vk_rasterizer.cpp:1116-1134`). O baseline de submissão precisa da guarda na leitura dos bytes e da
   geração, com escopo curto em `nvhost_gpu.cpp:395-408`.
   **Janela após Ready:** em C2/C3, o span legado só é adquirido depois que a captura retorna
   (`dma_pusher.cpp:156-163`; `guest_memory.h:160-165`) e pode continuar apontando para guest mutável. Materializar
   a regra já declarada de invalidação por remap também entre o resultado e a observação/comparação do parser;
   remap nessa janela deve produzir identidade limitada/stale, não uma diferença conclusiva entre origens tratadas
   como iguais. Testar remap depois de Ready e durante ProcessCommands, além de depois do tick, sem introduzir
   proteção global das leituras legadas ou outra fonte de execução.
   A retenção por alocação, não por BufferId/slot, é necessária: JoinOverlap chama DeleteBuffer
   (`buffer_cache.h:1894-1914`) e o slot é apagado em `:2385-2387`. Deferred staging bloqueia seu reuso
   (`vk_staging_buffer_pool.cpp:243-258`); FreeDeferred o libera para coleta futura (`:112-121`). Quarentena deve
   continuar contando no teto de uma captura mesmo após terminal CPU, inclusive stop/restart do split. Não achei
   uma liberação adicional que exija outro mecanismo além da retenção prevista; conferir o diff de GC, join,
   destruição e falha de submit, não apenas o caminho feliz. Finish/WaitIdle no teardown não são waits canceláveis
   de 250 ms, como o texto já distingue; device lost não ganha recuperação fictícia.

4. **[D] Composite/A/M/G/dependência: restrições explícitas e aceitáveis nesse alcance condicional.**
   `gpu.cpp:415-436` ainda registra Composite em ações que podem executar sob guard de syncpoint
   (`host1x/syncpoint_manager.cpp:21-24,80-86`). O rascunho não acrescenta registro, enqueue nem espera ali;
   apenas flag/cancelamento de contexto não autoriza usar backend nessa thread. A ausência de warnings em 7.8
   não vira exclusão mútua. Aceito o mesmo limite de ownership já registrado, sem exigir conserto preventivo do
   Composite nesta fatia. O hook de contaminação deve invalidar o resumo daquela sessão, inclusive resultados
   Ready anteriores, sem depender de uma próxima amostra; logs já emitidos precisam de revogação identificável
   pela sessão. Não li evidência de acesso novo necessariamente fora do dono no mecanismo proposto.
   `AMG-not-proven`, cobertura desconhecida/overflow, pending-engine-work e limited-dependency impedem transformar
   igualdade em saúde/exatidão do guest; essas condições precisam constar também no resumo agregado, não só no
   detalhe opcional. A identificação de release deve distinguir origem conhecida de valor apenas observado.

5. **[D] Testes: alcançam os contratos certos, mas completar a rota de B1.**
   Receita usada pela produção + pusher/puller reais + transporte real são adequados; não aceitar só os 29 casos
   do modelo nem um parser duplicado. Para um NI só copiado no ring, observar antes de Commit evita reuso do
   espaço pelo consumidor (`gpu_split.cpp:296-298,430-437`); isso não estende a prova às rotas de B1.
   Acrescentar às falhas dirigidas: remap após Ready, cancelamento vencendo entre preenchimento dos bytes e
   publicação terminal, falha depois de gravar a cópia e antes de obter tick, e fonte removida por JoinOverlap/GC
   enquanto a cópia cancelada continua em voo. No teste de falta de timeline, `Refresh` é no-op, mas o WaitThread
   atualiza o tick (`vk_master_semaphore.cpp:62-65,330-350`); o fake não pode exigir Refresh como único produtor
   de conclusão. Nenhum código/teste executado nesta revisão.

6. **[D] Custo/tetos: verificáveis no diff e na implementação, com duas qualificações.**
   Além dos pontos listados em 13.9, auditar o custo desligado do pin/retirada em DeleteBuffer e da coleta de
   quarentena/lifecycle; não introduzir lookup/refcount/alocação sempre ligados para sustentar capturas desligadas.
   Não há razão para instrumentação nova por palavra no parser normal; a especialização selecionada uma vez
   deve preservar a receita comum. Os limites de entrada, taxa, ledger e amostras são verificáveis, mas **64 KiB
   limita a cópia, não o tamanho da alocação-fonte retida**. Medir/limitar ou declarar separadamente bytes pinados
   e metadados por canal/pedido/relato; “canais vistos na sessão” não é teto numérico
   (`gpu.cpp:118-136` aloca IDs crescentes, ReleaseChannel em `:149-150` não remove canais). Se usar registros já
   existentes, não chamar seu crescimento preexistente de custo limitado novo do diagnóstico; se criar novos,
   fechar teto/overflow explícitos, sem converter canal desconhecido em ausência de trabalho.
   Os **250 ms** precisam limitar a espera/publicação do pedido, não só o loop depois do submit: incluir atraso
   na fila, contenção antes do poll e rota em linha. Em particular, não prometer preempção de um mutex bloqueante
   ou de chamada Vulkan; explicitar aquisição/admissão e o alcance cooperativo do orçamento. Sem split, o leitor
   é o próprio dono, e uma CV externa não o retira de uma chamada bloqueante. O teste deve diferenciar timeout
   CPU de término/liberação GPU. Não constatei uma inversão de trava nova além desses cuidados a conferir.

**Encaminhamento:** o planejador confere B1 e cada [D], incorpora ou descarta com evidência e fecha o desenho.
Retorno antes de codar só nos gatilhos de AGENTS 2 (contestação de [B] ou mecanismo/dono/thread/contrato/escopo novo),
sem segunda rodada geral do mesmo rascunho. Nenhuma implementação autorizada por este parecer.

**Verificação/limites:** somente leitura de AGENTS, handoff, 13.1–13.11 e arquitetura 2.2; fontes de submissão/pusher,
rotas NI/front macros, ring, scheduler de canais/Vulkan, tabelas de memória/views, buffer lookup/copy/join/delete,
staging/invalidação, master semaphore, GPU thread/stop, renderer/rasterizer e callbacks de Composite/syncpoint.
A suspeita concreta que motivou leitura adicional foi o desvio FrontRunsMacros antes do memcpy NI; a rota encontrada
fundamenta B1, sem sonda executável. Sem harnesses, mutantes, compilação, MSVC, jogo, A/B ou nova consulta externa.
Só documentação alterada; `git diff --check` limpo. Windows, após fechamento/implementação, mantém os gates de 13.10
(com cobertura efetiva, ramo não coerente e lifecycle), incluindo o custo desligado e a interferência opt-in separados.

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

### 13.16 Entrega A3/A4 (codador, 2026-11-08; base `489357f`)

**Implementado pelo fechamento 13.13/13.15; não libera a correção da 4.2.** O token explícito
`EDEN_LIST_DIAG=cmd` ativa uma referência histórica privada de command list Vulkan/nativa; `=1` e `list`
continuam sem ativá-la. A fonte executada permanece C1/SafeRead/UnsafeRead. Nenhuma troca do reset de 7.5,
política de precisão/fence ou código do K1 foi implementada nesta entrega.

**Ligação verificada por leitura e pelos testes descritos abaixo** (caminhos relativos a `src/video_core/`):

- `list_diag/cmd.h`: identidade de sessão/época/canal/AS/submissão/entrada/retomada, admissão limitada,
  terminal único sob mutex/CV, receita `Capture` compartilhada com a produção e observação por palavra.
  Limites: 64 KiB, uma captura incluindo quarentena, 1/s com burst 2, 250 ms cooperativos,
  1024 evidências/dependências combinadas e 128 canais. Evidências são reservadas na inicialização;
  detalhes de diferenças usam array fixo, com teto de 16 por sessão. Erro de inicialização é anunciado.
- `dma_pusher.cpp`: captura antes de construir SafeRead, comparação dos valores escalares já carregados,
  fechamento somente do prefixo consumido e nova tentativa no sufixo após acquire. Cabeçalho, argumento,
  parâmetro de macro e NI têm classes distintas. Prefetch HLE e entradas vazias não capturam.
  Falha recuperável do diagnóstico termina/desabilita a captura e conserva a execução legada.
- `gpu_split.cpp:284`: NI direto observa a cópia existente do ring antes de Commit. Maxwell/Kepler via
  FrontCallMultiMethod e NI do puller são `front-consumed`; NI sem split é `no-split`.
  **Nenhuma rota adicional fora dessas foi encontrada nesta execução.** `unclassified` existe como motivo
  indisponível e tem caso negativo; não houve rota promovida a observada sem prova.
- `gpu_split.cpp`: `TryCommandCapture` verifica capacidade incluindo Wrap sem espera por espaço e publica
  imediatamente o Call. O loop instrumentado registra posição antes de Execute; o loop desligado é outra
  especialização. Stop fecha/cancela pedidos antes do drain/join; Calls descartados perdem suas referências
  depois do join. `gpu_thread.cpp:186` cancela antes de unir a GPU e solta referências CPU depois.
- `memory_manager.cpp:43,223,232,244` e `memory_manager.h:184`: guarda instalada somente na criação do AS
  com cmd ligado; Map/MapSparse/Unmap têm exclusividade integral. A captura tenta guarda compartilhada,
  depois cache, e solta ambas antes de submit/poll. Geração é conferida após tick e durante/finalizando
  o parser. `nvhost_gpu.cpp` registra geração da submissão sob a mesma guarda; AS sem guarda é indisponível.
- `renderer_vulkan/vk_rasterizer.cpp:256,266`: consulta somente buffer registrado contendo a faixa
  traduzida contígua, staging deferred privado, CopyBuffer em ordem, barreira transfer-write → host-read,
  tick devolvido por Flush, polling de IsFree/Refresh, invalidação e vetor CPU próprio antes de Ready.
  O WaitThread existente também pode atualizar IsFree; Refresh não é tratado como conclusão por si.
- `buffer_cache/buffer_cache_base.h:237,246`, `buffer_cache.h:2384` e `vk_buffer_cache.h`:
  retenção pela identidade VkBuffer da alocação, sem ponteiro a slot. DeleteBuffer move uma fonte pinada
  para a retenção privada. Após a cópia, uma fonte removida volta ao **anel normal de aposentadoria**,
  preservando consumidores posteriores; não é destruída só porque o tick da captura terminou.
  Cancelamento/timeout não libera staging/fonte em voo. Coleta no dono em idle/fim de lote; tick desconhecido
  fica até Finish no destrutor, com cache/pool/device vivos. Bytes pinados são medidos separadamente de 64 KiB.
- Produtores: cópia/clear e MarkWrittenBuffer (`buffer_cache.h:280,314,1752`), com qualificação nos
  desfechos reais de draw/dispatch, independente de BackStats. A primeira qualificação é imutável:
  tentativa rejeitada, inclusive trabalho aninhado, não herda um sucesso posterior. Sinks/draws adiados
  dos canais conhecidos limitam a referência, sem ConsumeSink/DrawDeferred adicional.
- `engines/puller.cpp` registra o valor usado no predicado nativo e releases agendados no prefixo.
  Origem coincidente é identificada por AS/época/endereço/valor/posição; isso identifica um release
  **agendado**, sem provar causalidade ou conclusão GPU. `limited-dependency` permanece.
- `gpu.cpp:450`: divergência do Composite contamina a sessão, cancela capturas e emite revogação de todas
  as comparações anteriores. Mantém a restrição condicional de 7.8; não corrige nem previne aquela corrida.

**Relato e limites:** startup com commit, configuração e tetos; resumo com admissões/omissões, motivos NI,
classes/fontes, palavras indisponíveis admitidas, diferenças, bytes copiados/pinados, espera CPU e submits
extras. Resultados carregam `AMG-not-proven`, `limited-dependency`, cobertura de produtores limitada e
`occlusion-queries-perturbed`. Ausência de evidência não significa nenhum produtor. Igualdade completa
não é afirmada; referências nunca alimentam o parser. O timeout é cooperativo: não preempta mutex/API Vulkan.
Device lost conserva ReportLoss e tratamento fatal; não se promete recuperar o dispositivo.

**Verificado na nuvem, versão final:**

| Execução | Resultado |
| --- | --- |
| `tools/command-list-harness/run.sh` | **18 casos / 228 asserções** da receita e **10 / 74** da integração, em cada O2, TSan e ASan+UBSan, ordem fixa e sementes 11/12 |
| Integração | DmaPusher e GpuSplit reais; funções completas do puller extraídas sem alterar corpos. Memória, settings, engines e backend são colaboradores falsos. Step C1/C2/C3 cruza 4 KiB; acquire pausa/retoma sufixo; loop real inclui P1 antes do fetch e exclui P3; NI do puller/front/no-split; capacidade/Wrap/publicação; desligado sem captura; falha do callback preserva legado |
| Modelo anterior, entrada `gpu-contract-harness/run.sh 20 2` | **29 cenários**, três builds atendem às expectativas; sanitizers usam 2 aleatórios/1 forçado. Entrada agora chama também o novo harness (O2 nessa conferência da ligação) |
| `list-diag-harness/run.sh` | **135 casos**, 132 passam e 3 falham como esperado, nos três builds e dois grãos; O2 também sementes 11/12. Contagem usual 816390 asserções; ASan variou com instrumentação dos testes concorrentes |
| Mutações, executor comum | **29 mutantes distintos derrubados por asserção**; controles do executor **10/10**, controles sem mutação **0/27** nas primeiras rodadas e **0/28** após o caso desligado. Nenhum crash/exceção/build quebrado contado como kill |
| Compilação | GCC 14, Catch2 3.7.1; sintaxe das unidades reais listadas abaixo conferida com headers oficiais extraídos em /tmp; nenhum erro. Warning preexistente de nodiscard em método void de macro.h |

Mutações (número de casos que derrubaram): no-copy 1; wrong-tick 4; no-completion 3; no-invalidate 1;
no-map-validation 2; ready-after-cancel 3; free-incomplete 2; no-word-generation 1; no-slot-limit 2;
no-size-limit 1; no-ledger-limit 1; no-contamination 1; cross-owner-origin 1; no-allocation-pin 1;
no-normal-retirement 1; no-AMG-qualification 1; promote-rejected-prefix 1; no-class-count 1;
implicit-alias-cmd 1; puller-as-observed 1; front-as-observed 1; no-ring-observation 1;
no-immediate-publish 2; no-suffix-resume 1; reset-detail-budget 1; no-unknown-count 1;
stale-unprepared-final 2; stale-unprepared-word 1; capture-disabled 1. As deltas de aposentadoria,
qualificação aninhada, orçamento de detalhes e indisponibilidade foram repetidas após seus ajustes.

**Tentativas anteriores, não confundidas com o resultado final:** faltavam dependências e sudo; foram usados
Catch2/Boost/fmt e headers Vulkan/VMA/FFmpeg/X11 oficiais em /tmp, sem incorporá-los ao repositório.
A primeira conferência encontrou tipo errado do mutex do cache (recursive_mutex), corrigido antes do aceite.
Uma rodada de mutações misturou cópia anterior do header com teste posterior e foi recusada por build/exceção;
a rodada estável substituiu-a. LSan falha sob ptrace neste executor: ASan+UBSan finais usam
`detect_leaks=0`; **detecção de leaks não foi validada**. Nenhuma outra modalidade sanitizer foi desligada.

**Custo desligado (verificado por código/objeto; não medido em jogo):** há testes do bit por fetch/receita,
produtor, início/desfecho de trabalho e bind; ponteiro da guarda nos mutadores; teste do pin em DeleteBuffer
e do contexto de coleta por lote/idle. Há campos novos em canal/submissão/runtime e parâmetros extras no NI.
Não há lookup/refcount de pin, lock de mapa, staging ou readback com cmd desligado. Objeto O2 real:
`ProcessCommandsImpl<false>` e `BackLoopImpl<false>` sem referências a CmdDiag; não há serial diagnóstico
por palavra/entrada nesses loops. Isso não mede o custo dos demais hooks, layout ou branches. Ligado,
instrumenta o parser e produtores mesmo quando o orçamento omite a captura; cada captura acrescenta
submit/barreiras/cópia/espera, e pode acrescentar retenção de uma alocação inteira, maior que a cópia.

**Não executado / gates de Windows:** sem build completo/ligação do emulador, MSVC, Vulkan real, jogo ou A/B.
A conferência `-fsyntax-only` abrangeu `dma_pusher.cpp`, `engines/puller.cpp`, `gpu_split.cpp`,
`gpu_thread.cpp`, `gpu.cpp`, `memory_manager.cpp`, `list_diag.cpp`, `nvhost_gpu.cpp` e
`vk_rasterizer.cpp` (incluindo os templates de buffer cache). Isso não substitui o build do usuário.
`tests.exe "[cmd-diag]"` deve exercitar os 18 casos puros; a integração com colaboradores falsos é do
runner Linux, não um teste Vulkan do alvo Windows. Permanecem sem execução real: remap/GC/JoinOverlap
com cópia pendente, falhas parciais de gravação/submit, caminho sem timeline, memória não coerente,
front macros Maxwell/Kepler reais e a interferência das queries. Não atribuir essa cobertura aos fakes.

Próximo passo: revisão do diff pelo fechamento; build MSVC; Bananza com command list comprovada nos
contadores, desligado/ligado no mesmo save/câmera, logs -Pack/.info, retomada se ocorrer, parar/carregar
outra partida e split 0/1/2. Cena sem referência comparável é cobertura ausente. FE mede custo desligado
na próxima rodada conjunta; Bananza mede cobertura/interferência opt-in separadamente, método/ruído de
AGENTS 7. Não exigir os três jogos por hábito. 7.5 e a liberação da 4.2 continuam pendentes.

### 13.17 Conferência do planejador (2026-11-08, árvore `06e53db`, só leitura)

Fiel a 13.13/13.15 pelo relato e pelo diff: lista positiva de rotas (só a cópia do ring observada; puller, frente e
sem split indisponíveis; `unclassified` existe com caso negativo), guarda no `MemoryManager` só com `cmd` ligado,
retenção por alocação, cancelamento antes do join, contaminação pelo `Composite`. Contagens coerentes (18/228 e 10/74
por build; 29 mutantes, controle 0/28). Não repeti harness.

**Ponto para a validação (não bloqueia o diff):** o relato declara que, com `cmd` desligado, ficam testes de bit por
fetch/receita, produtor, início/desfecho de trabalho, bind, o ponteiro da guarda nos mutadores do mapa e o pin em
`DeleteBuffer`, além de campos novos e parâmetros extras no NI. Vários estão no caminho quente (receita por palavra,
desfecho por draw). Pelo AGENTS 5.10, isso pede **A/B com `cmd` desligado** contra o pai (`489357f`), FE no ponto de
medida, além da rodada funcional com `EDEN_LIST_DIAG=cmd` no Bananza. O LSan não validado fica registrado como limite.


### 13.18 Revisão do diff A3/A4 `0bd820e` (revisor, 2026-11-08, árvore `eb36db3`)

**Veredito: ajustar; dois [B], juntos abaixo.** Comparação com o fechamento 13.13/13.15, incluindo requisitos
herdados de 13.1–13.10, relato 13.16 e conferência 13.17. Não reabro a escolha de captura síncrona histórica,
a lista positiva de NI nem o ownership condicional de Composite. Referências de código relativas à raiz.
Todos os contraexemplos desta revisão são deduções por leitura, não falhas reproduzidas em Vulkan/jogo.

**Todos os bloqueantes desta parte:**

- **[B] B1 — faltam os testes exigidos das rotas reais de macros da frente.** 13.13 exige Maxwell/Kepler reais,
  macro que termina no lote e parâmetros atravessando entradas; 13.12 também exige a mudança do span entre os
  consumidores. `tools/command-list-harness/integration.cpp:112-119` passa NI de método **0x80** em um único span
  para engines falsas. Seus `FrontRunsMacros` só devolvem um bool, e `FrontCallMultiMethod` tem corpo vazio
  (`tools/command-list-harness/fakes/video_core/engines/maxwell_3d.h:9-13` e `kepler_compute.h:9-13`). Isso verifica
  a classificação no despacho real de DmaPusher, mas não alcança acumulação/execução de macro nem dois consumidores
  reais dos parâmetros (`src/video_core/engines/maxwell_3d.cpp:925-937,955-972`;
  `src/video_core/engines/kepler_compute.cpp:469-480`). O teste direto de NI ainda muda o span só **depois** do parse
  (`integration.cpp:103-110`), não entre consumidores. O limite está honestamente declarado em 13.16, mas é
  cobertura exigida pelo fechamento, não substituível por agendar um jogo no Windows.
  **Para encerrar:** acrescentar os casos integrados exigidos no alvo em que as rotas reais possam rodar; se não
  couberem no harness Linux, declarar e executar o teste no alvo adequado. Manter fake para hardware quando preciso,
  sem substituir os corpos cujo consumo se quer conferir. Verificar por asserção a indisponibilidade e a execução
  preservada nos casos de macro/continuação; a promoção indevida a observado deve derrubá-los. Não basta renomear
  o caso existente ou contar o mutante de despacho como cobertura desses corpos.

- **[B] B2 — Ready ainda pode ser publicado após os 250 ms.** O prazo do pedido inteiro/publicação é requisito
  de 13.13 item 6, inclusive sem split. A última conferência de prazo em `src/video_core/list_diag/cmd.h:284`
  ocorre **antes** de `Invalidate` e `Read`; depois há publicação Ready incondicional em `:290-294`.
  `Request::Terminal` só testa Pending (`:85-92`), não o prazo. Contraexemplo: tick termina antes do limite;
  invalidação/alocação/cópia CPU cruza o limite; ao retornar, o pedido ainda Pending vira Ready atrasado.
  Sem split, `src/video_core/dma_pusher.cpp:205-206` executa o callback em linha antes de Wait: não existe outro
  waiter que publique Timeout durante Read. Com split, depender de a frente ser escalonada para vencer essa
  disputa também não é garantia. O teste posterior de Expired desabilita novas admissões, mas não retira Ready
  desta observação (`dma_pusher.cpp:207-210`; `cmd.h:338-345`). O adaptador invalida e constrói um vetor nesse intervalo
  (`src/video_core/renderer_vulkan/vk_rasterizer.cpp:340-343`).
  **Para encerrar:** ao voltar dessas operações, recusar Ready vencido na transição terminal, inclusive na corrida
  com cancelamento/timeout, conservando o tratamento de recursos conforme conclusão GPU. Acrescentar caso da receita
  usada pela produção em que o prazo vence durante a preparação final dos bytes, incluindo chamada em linha, e
  mutação que retire essa proteção. Não se exige preempção de mutex/API Vulkan: a chamada pode demorar; o erro é
  anunciar sucesso vencido depois que ela retorna, em vez de aplicar o limite cooperativo de publicação.

**Conferido no restante do recorte, sem outro [B] encontrado:** lista positiva em DmaPusher e observação da cópia
já existente antes de Commit; fonte executada C1/C2/C3 preservada, sufixo com nova tentativa depois de acquire;
TryCommandCapture inclui Wrap e publica imediatamente; captura não consulta cache na frente nem usa ConsumeSink
para materializar a referência. Guarda por MemoryManager, ordem mapa → cache e soltura antes de submit/poll;
identidade na submissão e invalidação também durante/finalizando a comparação. Staging deferred, pin por VkBuffer,
fonte removida retorna à aposentadoria normal, quarentena conta no slot e tick desconhecido fica até teardown.
Cancelamento antes do join, Calls não iniciados limpos depois dele; GPUThread une o split antes de AfterJoin.
Não constatei UAF no caminho investigado de timeout; isso não é prova de execução Vulkan/lifetime global.

**[D] que permanecem para a entrega/validação:**

- **Custo desligado:** concordo com 13.17. Há hooks e campos novos no caminho comum; a especialização dos dois loops
  não mede o resto. A/B FE com cmd desligado contra `489357f`, método/ruído de AGENTS 7, além de Bananza opt-in para
  cobertura/interferência. Não declarar custo zero nem usar o custo do opt-in como medida do desligado.
- **Relato e cobertura:** contagens coerentes por leitura: 18 casos puros + 10 integração = 28; 29 entradas de
  mutação distintas. 0/27 é o controle anterior ao caso desligado, 0/28 o final. Os fakes verificam a receita,
  transporte/parser e contratos dos colaboradores, não gravação/barreiras Vulkan, fonte removida por GC real,
  memória não coerente, driver sem timeline nem macros reais (B1). LSan desligado segue limite explícito.
- **Prazo e métricas:** `wait_us` mede o trecho submit/poll do dono, não o tempo total bloqueado da frente nem toda
  a preparação do pedido (`cmd.h:270,282`; `vk_rasterizer.cpp:335-338`). O rótulo `cpu-wait-us` não deve ser usado
  sozinho para comprovar os 250 ms. Conservar a distinção entre terminal CPU e liberação GPU depois de B2.
- **Época e evidência:** o ledger de produtores conserva épocas antigas até o teto; o log individual mostra a época,
  mas a seleção por interseção não a filtra (`vk_rasterizer.cpp:310-318`). Tratar o histórico antigo como histórico,
  não como produtor provado do prefixo da época nova após stop/restart. Overflow limita a evidência da sessão;
  não prova ausência de produtores. Mantidas as qualificações AMG/dependência/queries e revogação por Composite.

**Verificação e motivo do aprofundamento:** exclusivamente leitura. A suspeita dos stubs vazios e de parâmetros
não exercitados motivou seguir os consumidores reais (B1); a frente poder sair por timeout enquanto o callback
continua motivou seguir terminal, retenção/join e o final da receita (B2). Não executei harness, compilação,
sonda, mutações, sanitizers, MSVC, Vulkan, jogo ou A/B, nem reconsultei fork externo. Resultados de 13.16 são do
codador, não reproduções desta revisão. `git diff --check` é só conferência documental. Retorno: delta de B1/B2
e do que sua correção tocar; os gates Windows/hardware continuam separados do aceite estático do diff.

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

### 15.2 Mecanismo

**Etapa A, base (comum às duas formas):**
1. **Páginas escritas pela GPU** (`video_core/gpu_written_pages.h`, novo, puro): bits por página de 4 KiB do espaço de
   dispositivo (34 bits, `gpu_device_memory_manager.h`: 2^22 bits, 512 KiB), atômicos, **pegajosos na partida**
   (zerados no começo de cada sessão de emulação, nunca durante: a escrita que regrava uma página pode estar ainda na fila
   da trás quando a frente lê a lista). Escritor único: a trás, nos dois pontos onde o cache de buffers registra escrita
   da GPU (`BufferCache::MarkWrittenBuffer` e o espelho da cópia, os dois `gpu_modified_ranges.Add`). Leitor: a frente,
   sem trava (`relaxed`; a ordem vem da espera do passo 3). Segundo conjunto, também pegajoso: **páginas de command
   list** (a frente marca a página quando lê dela uma lista que caiu no passo 2).
2. **Frente, por entrada** (`DmaPusher::Step`, antes de escolher a fonte das palavras): a entrada toca página escrita
   pela GPU? Não: tudo como hoje (cópia da submissão ou leitura atual). Sim: nem a cópia da submissão nem a memória
   atual servem; vai para a etapa B (padrão) ou para o dreno.
3. **Reserva exata, o dreno** (o caminho lento do Lichii, `FlushGpuWrittenCommands`): `DrainBack` (sítio novo
   `DrainGpuWrittenList`), depois, com a trás parada, a frente usa o rasterizador (a exceção de `AGENTS.md` 4 depois de
   `DrainBack` completo): `FlushRegion` das páginas da entrada só no cache de buffers, e leitura `UnsafeRead`. Exato pela
   ordem: tudo o que foi mandado antes da entrada rodou e voltou.

**Etapa B, a forma rápida (padrão):**
4. **Cópia logo depois de quem escreve:** quando a trás marca escrita da GPU numa página de command list, ela registra
   um pedido de cópia daquela página para um staging de download, gravado logo depois do trabalho que escreve e submetido
   na hora (o `Nx2NoteListWrite`, `Nx2CopyListPages` e `SubmitNx2ListCopies` do Lichii). Por página: contador de
   escritas, a cópia viva com o tick e o contador da hora em que foi feita, e a cópia antiga só volta ao pool depois do
   tick dela (`IsFree`).
5. **Frente lê a cópia:** espera a trás chegar ao último escritor mandado (`WaitForWriters` do Lichii: espera de posição
   no ring, não dreno) e pergunta ao cache pela cópia da página, sob uma trava **só das cópias** (não a do cache): cópia
   do mesmo contador de escritas e com o tick livre → copia as palavras e segue; tick ainda na GPU → **o canal fica
   pendente** e a frente volta a ele quando o tick passa, sem prender os outros canais (`Pending` e `IsGpuTickDone` do
   Lichii); sem cópia válida (primeira vez da página, página também escrita por draws, contador diferente) → dreno
   (passo 3). Página escrita por draws pede a espera do último sync do host antes da leitura, como no Lichii
   (`NeedsSync`, `WaitForSync`).
6. Nada disso mexe na releitura de parâmetros de macro (continua opt-in, `EDEN_GPU_HIGH_PARTS=1` e
   `EDEN_NX2_MACRO_REFRESH`): com as palavras certas na entrada, as macros recebem os parâmetros certos de primeira e
   continuam na frente.

**Etapa C, depois da medida (fora deste desenho):** o que o Fritchii faz para a contagem de draw de macro 3D (marcadores
resolvidos na GPU, sem esperar a cópia) e o que o Lichii faz para o grid de compute (`TakeListGrid`). Entram só se a
medida da etapa B mostrar espera da frente acima da meta no Bananza.

### 15.3 Política, sinais e o que não muda

- **Política L4 nova** `gpu_written_lists = copy | drain | off` (`core/policy_registry.h`, `docs/env-switches.md`),
  padrão `copy`: `drain` é a reserva exata (passo 3 para toda entrada), `off` é o comportamento de hoje (para A/B e
  bissecção). Linha `[Policy] effective` como as outras.
- **Contadores** (nível básico do relatório, grupo novo `lists` se o básico não couber; `BackStats::Enabled()`):
  entradas em página escrita pela GPU por segundo, por caminho (cópia na hora, cópia pendente, dreno, sync), tempo de
  espera da frente por caminho, páginas de command list conhecidas, cópias por segundo e bytes. Uma linha de log por
  página de command list nova (limitada), e uma quando uma página passa a ser também escrita por draws.
- **Não muda:** a cópia da submissão para entradas fora de páginas escritas pela GPU (o caso do FE, esperado); a
  releitura de macro; o dono do cache de buffers (só a trás escreve nele; a frente só lê as cópias, sob a trava delas);
  o conjunto exato `gpu_modified_ranges` (os bits são um conjunto a mais, pegajoso, e não o substituem).
- **Limite declarado (Lichii também tem):** a primeira escrita da GPU numa página ainda na fila da trás quando a frente
  lê a lista não está marcada; essa leitura sai como hoje (velha), uma vez por página na partida. O Lichii cobre parte
  disso com `WaitForSyncedWriters` (espera até o último sync antes de decidir); entra aqui se o contador de "página
  marcada depois de lida" (diagnóstico, desligado por padrão) mostrar ocorrência.

### 15.4 Testes e medidas

- **Puro:** `gpu_written_pages.h` (marcar exatamente as páginas que a faixa toca, bordas de palavra de 64 bits, limite
  do espaço, zerar na sessão), ampliando o padrão do teste do Lichii (`src/tests/video_core/gpu_written_pages.cpp`).
  Regra de decisão da frente (fonte das palavras por estado da página: fora, cópia válida, pendente, sem cópia, escrita
  por draws) num cabeçalho puro com teste, como `front_method_class.h`. Mutações que derrubam cada ramo.
- **Harness:** o `cq-harness` ou um novo pequeno para a regra de decisão; o ciclo de vida das cópias (pedido, cópia,
  aposentadoria por tick) com relógio de ticks substituto, aproveitando a forma do `upload-staging-harness`.
- **Não compila na nuvem:** `dma_pusher.cpp`, `buffer_cache.h` (templates), `vk_rasterizer.cpp`, `gpu_split.cpp`:
  `msvc-check` e o build do usuário.
- **Windows (aceite):** Bananza no túnel, Fast, andando para os dois lados: chão certo e **sem lascas** com `copy` e com
  `drain`; sem chão com `off`. FPS de `copy` contra `drain` e contra a partida `131909`. FE na praça, `base`, com a
  âncora no mesmo dia: contador de entradas em página escrita pela GPU (esperado zero ou quase) e saldo. Ocarina andando:
  o contador (pode não ser zero: o Lichii cita Mario Kart e o Ocarina para `TakeListGrid`) e FPS.

### 15.5 Aproveitar a obra (`AGENTS.md` 4)

- `perf-ledger.md` 6, item 16 (a frente deixa de drenar por entrada de command list): é o próprio passo 5; entra junto.
- Item 8 (leituras e escritas do jogo sem as travas dos caches em página nunca escrita pela GPU): usa o mesmo conjunto
  de bits do passo 1. **Fica para depois**, em item próprio, porque o Fritchii reverteu uma forma disso que custou
  (`e74510aa`, revertido em `4f5c5314`, −4,6% de FPS) e o desenho pede medida; o conjunto do passo 1 nasce pronto para
  ele.
- "Listas de comando" (zortos #752): é o passo 5 (canal pendente); entra junto.

### 15.6 Pontos para o revisor

- A leitura da frente sobre um conjunto que a trás escreve sem trava (bits `relaxed`): a ordem que importa vem da espera
  de posição do passo 5 ou do dreno; conferir que não há leitura da frente que dependa do bit sem uma das duas.
- A trava só das cópias tomada pela frente: dono e ordem contra a trava do cache (a trás grava a cópia com a do cache e
  depois toma a das cópias; a frente nunca toma a do cache).
- Lifetime do staging: cópia aposentada só depois do tick; o que acontece no fim da sessão e na troca de modo do split.
- Se `WaitForWriters` (posição do último escritor) cabe no nosso `GpuSplit` como espera de posição, sem virar dreno.

### 15.7 Parecer do desenho sobre `85b12b8` (revisor, 2026-11-14; caixa 34)

**Veredito:** bloqueado. [B] abertos: CL-B1, CL-B2, CL-B3, CL-B4. Todos os bloqueantes desta rodada estão abaixo.
Revisão do rascunho 15, com contexto 14/14.1 e requisitos ainda vigentes de 4.2/11; não é revisão de implementação.

**Direção aceita:** corrigir o consumidor no fetch atende à prioridade de compatibilidade do Bananza; manter as macros
na frente e preservar a saída do produtor são direções adequadas. Bits atômicos conservadores, ledger de cópias separado
e fallback no dono do cache cabem nos contratos de memória e sincronização de `architecture-plan.md` 2.2. O tamanho de
512 KiB por bitmap confere com os 34 bits de `MaxwellDeviceTraits`. A etapa C pode ficar fora. A etapa B pode ser padrão
se cumprir os contratos abaixo; trocar o nome do caminho para “exato” não é suficiente para cumprir esses contratos.

- **[B] CL-B1 — o filtro negativo ainda permite executar comando antigo.** (Verificado no desenho: 15.2 passos 1/2 e
  limite de 15.3.) A espera só acontece depois de achar o bit ligado. Intercalação permitida: frente envia P para uma
  página nunca escrita, trás ainda não executa P, frente lê bit 0 e consome o snapshot. A espera do passo 5 nunca é
  alcançada. `relaxed` não é por si o erro: uma espera/publicação anterior à decisão negativa precisa estabelecer a
  ordem; usar acquire no bit não faz um produtor ainda não executado aparecer. O modelo existente já tem
  `no_dependency` e `producer_after_wait_new_page` (`gpu-contract-harness/cases.cpp`); não foram rodados de novo.
  `WaitForSyncedWriters` sozinho não prova a versão de 4.2 para produtor enviado depois do último sync. Referência
  Fritchii: `DmaPusher::Step` espera/reconsulta também no caminho inicialmente não marcado, com limites experimentais
  declarados; não sustenta dispensar essa ordem por diagnóstico desligado.
  **Fecha quando:** fechar uma regra que cubra, antes de confiar no negativo, todo produtor anterior ao corte escolhido
  da entrada, desde a primeira página, em `copy` e em `drain`; definir publicação e observação do alvo. Não se pode
  admitir “uma leitura velha por página” nem condicionar o conserto à observação de um contador: `AGENTS.md` 4/4.1 não
  permite relaxar comandos. Delimitar também os produtores cobertos pelo filtro: os dois `gpu_modified_ranges.Add`
  não provam cobertura de toda escrita possível. Em particular, `SynchronizeAndMarkStorageBinding` passa `use.mark`
  (janela/alcance), não necessariamente todo `binding.size`; uma marca conservadora para comandos não pode herdar uma
  falsa ausência de escrita fora da janela. Decidir suporte/fallback para produtores fora do buffer cache, como 4.2
  já exigia. Casos dirigidos devem cobrir primeira escrita, produtor posterior ao sync e faixa fora da marca parcial.

- **[B] CL-B2 — uma cópia por página e contador só de GPU não definem a versão das palavras.** (Verificado em 15.2
  passos 3–5.) Exemplo: snapshot contém cabeçalho H0 e argumento A0; compute escreve apenas A1; CPU reutiliza o cabeçalho
  com H1 depois de uma conclusão antecipada. Copiar a página inteira pode fornecer cabeçalho antigo não sincronizado
  ou H1; drenar, descarregar A1 e fazer `UnsafeRead` fornece H1+A1. Nenhum é necessariamente H0+A1, a versão de 4.2.
  Drenar a trás resolve ordem, não reuso da CPU. O próprio modelo tem `cpu_reuse_no_hold`, negativo inclusive para
  `exact-drain`. Contador só das escritas GPU também não invalida cópia quando a CPU reescreve os bytes; em retomada
  ou após remapeamento, a identidade física da página não substitui a identidade da entrada.
  A referência preservada tem `copy_begin/end`, `synced_writes`, acompanhamento de host writes e `gpu_words`
  (`Nx2ReadListCopy`, `Nx2ReadListWords`, `Nx2NoteListHostWrite`); parte está condicionada a EXP40 e não constitui
  garantia universal. O rascunho não pode reduzir isso à igualdade de contador sem definir outra prova suficiente.
  **Fecha quando:** fechar a versão consumida (ou substituir explicitamente 4.2 com prova equivalente), a composição
  de faixas GPU com as demais palavras preservadas, a validade perante escrita CPU/remapeamento e o corte comum para
  entradas de várias páginas/retomadas. Definir quando a cópia e o fallback são admissíveis; nenhum byte fora da faixa
  válida do staging pode ser interpretado como comando. Reaproveitar os casos de escrita parcial, reuso CPU, dois
  produtores, remapeamento e retomada, com oráculo independente e mutações; só testar a tabela de decisão não basta.

- **[B] CL-B3 — posição, Pending e destruição ainda são lacunas de contrato.** (Verificado por leitura do código e
  15.2/15.6.) O `GpuSplit` local só fornece `Publish`, `Drain` e espera de espaço; não rastreia último escritor/sync.
  Seu `consumed` é publicado em blocos e `Stop` zera as posições inclusive na troca de precisão. O scheduler local
  (`control/scheduler.cpp`, `Push`/`ResumePending`) mantém e retoma apenas `HasPendingNativeAcquire`; retornar de
  `DmaPusher::Step` sem integrar outro motivo pendente não garante nova tentativa e pode deixar o canal esquecido.
  15.6 pergunta pelo fim da sessão/troca de split, mas o rascunho não decide quem conserva canal, entrada, posição e
  cópia enquanto se espera, nem o que acontece se a sessão termina. Essas escolhas não são lacunas locais do codador.
  **Fecha quando:** fechar os eventos que avançam o alvo (incluindo produtores por macro/draw/DMA e o corte de canal),
  publicação/acquire e progresso da espera de posição; definir estado pendente, dono e identidade de canal/entrada,
  gatilho de retomada, revisão de validade e erro/cancelamento. Espera não pode segurar mutex necessário ao produtor.
  Definir reset/época de posições e descarte de pedidos no stop/restart, mudança de split e fim da sessão, sem leitura
  de staging liberado. Casos dirigidos: alvo entre publicações de `consumed`, outro canal progride enquanto um espera,
  retomada sem submissão nova, troca de split e duas sessões no mesmo processo. Não exige escolher uma implementação
  particular de fila, mas exige o protocolo antes de codar.

- **[B] CL-B4 — tick concluído não basta para ler staging não coerente.** (Verificado no passo 5: tick livre → copia
  palavras, sem etapa de visibilidade CPU.) O contrato local de download exige barreira de transferência para leitura
  host, conclusão real e `InvalidateStaging` antes de acessar bytes não coerentes. `vk_rasterizer.cpp`, o `Env::Copy`
  de `CaptureCommandList`, já grava TRANSFER_WRITE→HOST_READ e seu `Env::Invalidate` usa o descritor imutável do ref;
  `vk_staging_buffer_pool.h`/`staging_invalidate.h` distinguem memória coerente, não coerente e descritor ausente.
  Um tick concluído não invalida o cache da CPU. Copiar esse trecho da referência sem o contrato local regrediria 7.7.
  **Fecha quando:** declarar o protocolo completo GPU-write→copy→host-read, submissão efetiva e conclusão da cópia,
  invalidação conforme o descritor e tratamento de falha antes de publicar bytes. Reaproveitar a receita existente;
  a frente não pode consultar/mutar pool ou scheduler não autorizado sob a promessa de “só a trava das cópias”.
  Lifetime exige GPU concluída e exclusão de leitor CPU antes de devolver o ref ao pool; isso vale para aposentadoria
  normal e shutdown. Ampliar os casos existentes de staging/invalidação e lifetime, com ramo não coerente e mutação
  que retire a invalidação, além do relógio de ticks substituto.

- **[D] CL-D1 — custo do negativo e das cópias precisa de medida própria.** O contador de entradas marcadas perto de
  zero no FE não mede espera por produtor antes da decisão negativa (CL-B1). Espera de posição pode custar tanto quanto
  um dreno quando o último escritor está no fim do ring; submissão por escrita e bits pegajosos podem amplificar cópias
  por falso positivo. Alternativa: medir alvos/posições esperados, bytes efetivamente copiados, submits e esperas também
  nas entradas não marcadas, com stats desligadas no caminho comum preservado. A/B `copy`/`drain`/`off` e saldo por jogo
  continuam devidos antes do `main`, incluindo o Bananza que motivou o item; uma captura a 29 FPS não é esse A/B.
- **[D] CL-D2 — atribuição das lascas ainda é hipótese.** A imagem e a bissecção de 14 sustentam a investigação, mas
  não demonstram que `RefreshParametersImpl` misturou quadros. Em 15.1/14.1 há frases que apresentam essa causa como
  estabelecida. Alternativa: manter o grau de hipótese e validar a primeira divergência; mesmo chão sem lascas em uma
  cena não prova exatidão universal do consumidor.
- **Fora do diff:** nenhum bloqueante independente novo de produto. CL-B1 a B4 são requisitos do desenho proposto,
  conferidos também contra contratos e consumidores existentes, não autorização para ampliar o escopo por conta própria.

**Procurado/reaproveitável (verificado):** `code-index.md` aponta para `GpuSplit`, `command-list-harness`, o modelo de
contratos e staging; 4.2/11 e `gpu-contract-harness` já têm os oráculos de versões/esperas, `CaptureCommandList` a
receita de cópia/visibilidade e o descritor de staging já é seguro para leitura sem acessar o pool. Os bits atômicos
novos têm motivo (publicação concorrente/pegajosa); `PageFilteredRangeSet` não é substituto concorrente pronto.
Os testes devem ampliar esses mecanismos; um harness novo só da decisão pura não verifica a integração do contrato.

**Referência e limite:** leitura da árvore Fritchii `4f5c531` guardada em `docs/reference/`, extraída só em scratch,
nos símbolos citados e em `WaitForWriters`/`WaitForSyncedWriters`/`WaitForSync`. A tentativa de ler `xDarkWindx/xLichx`
`87d84d5` via conector retornou 404; não havia ferramenta `add_repo` disponível. Não foi possível conferir essa ponta
do Lichii nesta sessão; isso limita a atribuição ao fork, não os contraexemplos locais nem é bloqueante por si só.

**Rodou:** só leitura de desenho, código local, referência preservada, testes/modelo e registros; `git diff --check`.
**Não rodou:** nenhum teste de implementação nova (é só desenho); modelo/harnesses antigos, mutações, MSVC, Vulkan,
GPU, jogos ou A/B não repetidos. Os contraexemplos acima são intercalações do protocolo e casos históricos do modelo,
não novas medições. Próximos ids: CL-B5/D3. Volta somente o delta dos bloqueantes e o que o fechamento novo tocar.

### 15.8 Desenho fechado, etapa 1 (planejador, 2026-11-14; sobre `508f4a4`)

Substitui 15.2 a 15.4 para o codador. 15.1, 15.5 e 15.7 continuam valendo como contexto. **Decisão de forma:** o
parecer mostrou que a cópia (etapa B de 15.2) precisa de três protocolos que não existem aqui (posição do escritor,
canal pendente, staging não coerente: CL-B3 e CL-B4). Para chegar a "rápido e correto" sem codar contrato aberto, o
item vai em duas etapas: **etapa 1, este fechamento**, exata, síncrona e sem staging, usando só contratos que já
existem (`DrainBack` e o download de `FlushRegion`); **etapa 2**, a cópia, com desenho próprio que fecha CL-B3 e CL-B4
para ela, e **só se** a medida da etapa 1 no Bananza ficar abaixo da meta (`AGENTS.md` 1). O custo da etapa 1 é medido
antes (CL-D1). O que a referência faz e por que não foi seguido de uma vez: ela tem a cópia como caminho normal; aqui
ela espera a medida porque a forma síncrona pode já bastar e custa três contratos a menos.

**O corte (resposta a CL-B1).** A versão que uma entrada consome é a do corte: o último **ponto de espera do host**
antes dela no mesmo canal. Pontos de espera: acquire de semáforo e acquire nativo (o puller já faz `DrainBack` neles:
`ProcessSemaphoreAcquire`, `CanResumeNativeAcquire`), o acquire de `FenceAction` (`ProcessFenceActionMethod`, hoje sem
espera) e a entrada com o bit `sync` (`DmaPusher::Step`, hoje só com `sync_memory_operations`). Grau: **hipótese da
referência**, não demonstrada aqui: o Lichii decide pelo mesmo corte ("the GPU fetches the list after that work only
past a host-level wait (NoteSync)", `dma_pusher.cpp` em `87d84d5`; os pontos são os mesmos quatro, `NoteSync` em
`puller.cpp` e `dma_pusher.cpp`). Trabalho mandado depois do corte e antes da entrada não tem ordem garantida contra a
leitura da lista no console; o resultado dele é indefinido lá, e aqui ele pode ou não entrar (ver "positivo"). **O que
derrubaria:** a ferramenta de 13 (`EDEN_LIST_DIAG=cmd`) mostrar diferença entre as palavras executadas e a referência
coerente numa entrada do Bananza tratada por este caminho.

1. **Bits** (`video_core/gpu_written_pages.h`, puro, novo; ampliar o teste do Lichii): um bit por página de 4 KiB do
   espaço de dispositivo (34 bits, 512 KiB), atômico, pegajoso na sessão. Escritor: a trás. **Marca conservadora:**
   no `MarkWrittenBuffer` e no espelho da cópia (os dois `gpu_modified_ranges.Add`) e, para o storage gravável, com a
   faixa **inteira** do binding, não `use.mark` (a chamada de `SynchronizeAndMarkStorageBinding` passa as duas faixas;
   só os bits usam a inteira). Zerados no começo de cada sessão de emulação, no mesmo ponto em que a sessão de saúde
   começa (R5, `core`), com a trás parada. Segundo conjunto, igual: **páginas de lista**, que a frente marca quando lê
   uma entrada positiva.
2. **Espera do corte** (`GpuSplit`, novo, pequeno): no ponto de espera que hoje não drena (acquire de `FenceAction`,
   entrada `sync`), a frente guarda `cut_target = write_position` (membro do split, só da frente). Antes de decidir uma
   entrada, se `cut_target > consumed_cache`, a frente espera `consumed >= cut_target` com o mesmo laço de `Drain`
   (`WaitForBack`, `Publish` antes), sítio de dreno novo `DrainListCut`. Correto mesmo com `consumed` publicado em
   blocos: a trás publica tudo quando esvazia, e esperar além do alvo só custa tempo. Uma espera por corte no máximo
   (depois dela `consumed_cache >= cut_target`). `cut_target` volta a 0 em `Start` e em `Stop` do split (as posições
   zeram lá). Sem split, nada a esperar. A frente não segura trava de cache nesse ponto.
3. **Negativo** (nenhuma página da entrada tem bit): depois do passo 2, todo produtor anterior ao corte já foi
   processado pela trás e marcou os bits; a entrada segue como hoje (cópia da submissão ou leitura atual).
4. **Positivo** (alguma página tem bit), com a política em `exact`: `DrainBack` (sítio novo `DrainGpuWrittenList`). Com
   a trás parada, a frente usa o rasterizador (exceção de `AGENTS.md` 4) e:
   a. pega, sob a trava do cache de buffers, as faixas de `gpu_modified_ranges` que cortam a entrada (antes do flush,
      que as apaga);
   b. `FlushRegion` da entrada, só no cache de buffers (o download existente, com a barreira e a invalidação do
      contrato 7.7: CL-B4 não se aplica a esta etapa);
   c. **compõe as palavras (resposta a CL-B2):** base = cópia da submissão da entrada; os bytes dentro das faixas de
      (a) vêm da memória já baixada. Entrada sem cópia da submissão (retomada, adiada): a memória inteira depois do
      flush, como o caminho de hoje para essas entradas, agora com flush. Uma escrita da CPU depois da escrita da GPU
      já tira a faixa de `gpu_modified_ranges` (invalidação do cache de buffers), então a composição pega a palavra da
      submissão: é H0 + A1 do exemplo de CL-B2. Várias páginas e retomada: a composição é por byte, sem corte por
      página; o endereço é traduzido na hora da decisão (remapeamento entre a submissão e a execução fica como hoje,
      declarado).
   d. marca as páginas como páginas de lista e processa as palavras compostas.
5. **Janela de storage e lista** (o resto de CL-B1): quando a trás marca um binding gravável que cruza uma página de
   lista, ela acrescenta a `gpu_modified_ranges` a interseção da faixa inteira do binding com essas páginas, para que a
   janela de 7.9.22 não esconda bytes de lista do download. A primeira leitura de uma página antes de ela ser página de
   lista ainda pode ter bytes escritos fora da janela que o cache não conhece: **contador e linha de log por página**
   ("list page read before it was known: bytes outside the known writes possible"). Com a janela no modo exato de
   7.9.22 isso não acontece. É consequência declarada da mitigação de 7.9.22, não relaxamento novo de comando.
6. **Produtores fora do cache de buffers** (escritas dos engines na memória, como inline-to-memory e semáforos, e
   imagens): **não cobertos nesta etapa**, como hoje (não é regressão). A conferência de aceite com
   `EDEN_LIST_DIAG=cmd` no Bananza é o que detecta se algum deles alimenta uma lista; se aparecer, vira item.
7. **Política L4** `gpu_written_lists = exact | off`, padrão `exact`; `off` é o comportamento de hoje. `copy` entra com
   a etapa 2. Linha `[Policy] effective`.
8. **Contadores** (`BackStats::Enabled()`, nível básico): entradas positivas por segundo; esperas de corte e drenos de
   lista, com tempo (pelos sítios novos de dreno); bytes compostos da GPU; páginas de lista conhecidas; o contador do
   passo 5. Com as estatísticas desligadas, o caminho comum ganha só a consulta dos bits por página da entrada e a
   comparação `cut_target > consumed_cache` (CL-D1: o custo do negativo vai na partida do FE).

**Testes (amplia o que existe, como o parecer pediu):** (i) `gpu_written_pages.h` com os casos do teste do Lichii mais
borda de palavra, fim do espaço e zerar; (ii) a composição do passo 4c num cabeçalho puro, com oráculo independente nos
casos do modelo: escrita parcial, reuso da CPU (H0/H1), dois produtores, várias páginas, retomada sem cópia, escrita da
CPU depois da GPU; mutações que tiram a base da submissão, a faixa da GPU e a regra de retomada; (iii) a regra nova
(espera do corte, dreno no positivo, composição) entra como regra do `gpu-contract-harness` e roda os casos dele, entre
eles `no_dependency`, `producer_after_wait_new_page`, `cpu_reuse_no_hold` e escrita parcial: o relato diz o resultado
de cada um contra `exact-drain`; (iv) o `split` com `cut_target` e `Start`/`Stop` no harness de diagnóstico, se couber;
(v) `msvc-check` sobre `dma_pusher.cpp`, `puller.cpp`, `gpu_split.cpp` e `buffer_cache.h`.

**Windows (aceite):** Bananza no túnel, Fast, andando para os dois lados, `EDEN_BACK_THREAD_STATS=1`: (1) `exact`: chão
certo e sem lascas; (2) o mesmo com `EDEN_LIST_DIAG=cmd`: zero diferença nas entradas positivas; (3) `off`: sem chão
(controle). FPS e cauda de (1) contra (3). FE na praça contra a âncora no mesmo dia: entradas positivas (esperado zero),
esperas de corte por segundo e o saldo. Ocarina andando: os mesmos contadores e FPS. **Etapa 2** só se (1) ficar abaixo
da meta de `AGENTS.md` 1 com a espera da frente como causa.

**Pare se:** a cópia da submissão não existir para entradas que não sejam retomadas ou adiadas; o ponto de começo de
sessão não puder zerar os bits com a trás parada; ou a composição precisar de algo além do cache de buffers.

**Decisões sobre as deixas:** CL-D1 incorporada (contadores do passo 8 e a partida do FE). CL-D2 incorporada: em 14 e
15.1 a causa das lascas é **hipótese**; o aceite é a imagem mais a conferência com `EDEN_LIST_DIAG=cmd`, e uma cena
certa não prova o consumidor em geral.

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

### 15.10 Parecer do delta de CL-B1 a CL-B4 sobre `e8db0b1` (revisor, 2026-11-14; caixa 35)

**Veredito:** bloqueado. [B] abertos nesta etapa: CL-B1 e CL-B2, correções incompletas. Nenhum [B] novo independente.
15.8 e seu complemento 15.9 foram lidos como um fechamento; não se reabre a etapa B do rascunho original.

**Recorte aceito:** implementar primeiro o consumidor síncrono é decisão de escopo válida. Sem canal pendente novo,
sem staging privado novo e usando o download existente, **CL-B3 e CL-B4 não se aplicam à etapa 1**. Isso não aprova os
protocolos retirados para a etapa 2. `DrainBack` completo permite o uso do rasterizador pela frente; o download real
usa `ReadDownload` (espera + invalidação). `Publish` seguido do laço de `WaitForBack`, com `consumed` adquirido,
serve para esperar um alvo processado; publicação em blocos só amplia a espera. Reset junto das posições em stop/start
é consistente com o recorte síncrono, sem pedido sobrevivendo à troca. Não exige importar a fila pendente da referência.

- **[B] CL-B1, incompleto — o corte não prova dependência satisfeita nem cobre a primeira lista fora da janela.**
  **Parte que melhora (verificado):** o passo 2 coloca uma espera antes do teste negativo; o bitmap inteiro do binding
  impede a falsa ausência que vinha de usar só `use.mark`. A existência de corte de host é uma hipótese de referência
  explicitamente declarada, o que melhora o grau da afirmação, mas não demonstra a exatidão da nova versão.
  **O que falta:** (a) 15.8 substitui a versão de 4.2 por “antes do último ponto de espera”, permitindo ignorar produtor
  enviado depois dele. Os casos históricos `no_dependency`/`producer_after_wait_new_page` deixam de ser requisitos
  satisfeitos e passam a ser resultados a relatar. É mudança de contrato, não conserto daqueles casos. Aceitar esse
  corte exige sustentar a premissa de visibilidade do hardware e definir a versão escolhida; zero diferenças num jogo
  não demonstra essa premissa. (b) O acquire de `FenceAction` local não espera a condição: `puller.cpp`,
  `ProcessFenceActionMethod`, tem `WaitFence` comentado e só manda `ReleaseFences` para a trás. Esperar o alvo desse
  callback não garante que o produtor de outro canal já foi enviado/satisfez o syncpoint. A etapa 1 precisa definir
  o comportamento desse acquire ou não usá-lo como prova de dependência satisfeita. (c) O próprio passo 5 ainda admite
  bytes de comando produzidos fora da janela na primeira lista; o aviso não recupera os bytes. A mitigação de dados
  de 7.9.22 não pode ser estendida a comandos sob o nome `exact` (`AGENTS.md` 4/4.1).
  **Outro efeito do complemento 15.9 (verificado):** memorizar a consulta das páginas por geração pode poupar a busca,
  mas não pode pular a marca de nova escrita em `gpu_modified_ranges`: um flush apaga a sujeira, sem mudar a geração
  das páginas de lista. Além disso, `DownloadBufferMemory` começa em `memory_tracker.ForEachDownloadRangeAndClear`;
  adicionar só uma interseção ao conjunto de intervalos não basta se o tracker não a considera suja para download.
  **Fecha quando:** fechar e justificar o corte/condição que autoriza o negativo, incluindo outro canal e o acquire
  de syncpoint; preservar comportamento definido nos casos sem dependência conforme o contrato escolhido, sem chamar
  hipótese de prova. Recuperar bytes fora da janela desde a primeira lista ou recusar/suspender explicitamente a
  execução cuja versão não se pode garantir, sem executar comando conhecido como incompleto. Garantir que cada nova
  escrita nas páginas candidatas chega aos dois mecanismos que habilitam o download; memoização pode eliminar busca,
  não esses efeitos. Casos dirigidos: primeira leitura fora da janela, nova escrita após flush com a mesma geração,
  produtor posterior ao corte, acquire ainda não satisfeito e produtor de outro canal.

- **[B] CL-B2, incompleto — sujeira atual não é proveniência das palavras da entrada.** (Verificado no passo 4a–c
  e em `BufferCache::DownloadBufferMemory`/`WriteMemory`/`OnCPUWrite`.) A composição resolve H0+A1 apenas enquanto A1
  continua nas faixas sujas e disponível no host. **Contraexemplo que a regra do desenho permite:** duas entradas já
  submetidas têm A0 na cópia, P escreve A1 antes do corte de ambas, sem reescrita intermediária. O primeiro positivo
  guarda a faixa, faz flush e compõe A1. O flush subtrai a faixa. O segundo continua positivo pelo bitmap pegajoso,
  mas 4a encontra conjunto vazio e 4c escolhe A0 do snapshot. Ambos deveriam consumir A1, inclusive pela nova versão
  de 15.8. Uma leitura anterior da CPU que descarregue a faixa produz a mesma perda de proveniência.
  **Reuso CPU ainda não resolvido:** quando `WriteMemory` retira uma faixa depois de reuso, escolher A0 da submissão
  não recupera A1 do produtor anterior ao corte. E a afirmação “uma escrita CPU já tira a faixa” não vale em geral:
  `OnCPUWrite` retorna `true` para escrita segurada sem chamar `WriteMemory`; `CachedWriteMemory` aplica esse aviso
  depois. Confundir notificação, gravação guest e upload omite a janela que o modelo existente já separa.
  **Retomada/remapeamento:** usar toda a memória atual sem snapshot e traduzir pelo mapeamento atual “como hoje”
  mantém os riscos anteriores; não os transforma em contrato exato. Não há identidade que ligue as palavras originais,
  o produtor e o mapeamento no novo passo 4.
  **Fecha quando:** fechar uma proveniência/validade que sobreviva a downloads e reuso e permita compor a versão
  definida para cada entrada, inclusive depois de flush anterior, retomada e mudança de mapeamento. O conjunto de
  sujeira pode continuar decidindo downloads, mas não pode ser o único registro de quais palavras substituem o snapshot.
  Se uma versão não estiver disponível, declarar um terminal seguro, sem executar palavras de época indefinida.
  Ampliar os testes existentes com dois fetches submetidos antes de P separados por flush, CPU-read que limpa a faixa,
  reuso com aviso segurado ainda não aplicado, remapeamento e retomada. O oráculo precisa preservar A1, sem ser uma
  réplica que derive o esperado do mesmo conjunto de sujeira.

**Sobre CL-D1/D2 e 15.9:** deixas incorporadas por decisão do planejador; não pedem rodada própria. A preocupação
com o custo do bitmap inteiro é pertinente: os contadores de `ApplyNativeStorageEffects` somam `binding_size`,
não bytes comprovadamente gravados pelo shader. Converter o volume em páginas/64 é uma estimativa da varredura ingênua,
não medição de custo da implementação ainda inexistente. O conjunto de faixas memorizadas e sua geração podem reduzir
esse custo; precisam conservar os efeitos de CL-B1 e declarar crescimento/limpeza. A atribuição das lascas continua
hipótese, como o fechamento corrigiu.

- **[D] CL-D3 — rastreabilidade e grau das medidas de 15.9.** A partida Bananza `131909`/`547225b` citada na tabela
  não está entre os logs/índice guardados nesta ponta; a pasta de Bananza nova contém a captura. Portanto os números
  dela foram lidos como relato do planejador, não medida reproduzida pelo revisor. Guardar a fonte usada na análise
  conforme `AGENTS.md` 2 ou apontar precisamente o artefato. Os 0,2% da diferença inclusiva/exclusiva de `Step` também
  não demonstram que uma tradução e uma leitura atômica nova “cabem nisso”; tratar essa frase como estimativa até A/B.
- **Limite do aceite diagnóstico:** `EDEN_LIST_DIAG=cmd` publica `AMG-not-proven`, `limited-dependency` e cobertura
  limitada de produtores (`dma_pusher.cpp`, `cmd.h`). Zero diferenças só é útil com entradas efetivamente comparáveis,
  sem indisponibilidade/timeout/época inválida e com o mesmo corte. Não prova cobertura dos negativos nem de produtores
  excluídos pelo passo 6; não fecha CL-B1/B2. Produtor realmente independente e fora da entrega pode continuar como
  risco preexistente, mas não pode ser usado para justificar ler dado velho num caminho vendido como exato.
- **Fora do delta:** nenhum novo bloqueante de produto. Os pontos acima são os requisitos de CL-B1/B2 e consequências
  dos novos mecanismos de corte/composição/memoização, não pedido de implementar a etapa 2 agora.

**Rodou:** só leitura de 15.8/15.9, dos símbolos locais citados, dos contratos/modelos existentes e dos índices de logs;
`git diff --check` limpo. **Não rodou:** testes/modelo antigos, mutações, MSVC, GPU, jogo ou A/B: não há implementação
nova a testar; os contraexemplos são intercalações deduzidas do protocolo. O acesso ao xLichx mantém o limite de 15.7
(404 anterior; `add_repo` não disponível nesta sessão); não foi repetida a tentativa nem atribuída confirmação nova
à ponta da referência. Próximos ids permanecem CL-B5/D4. Volta só o delta de CL-B1/B2 e o que ele tocar.

### 15.11 Divergência levada ao usuário (planejador, 2026-11-14; sobre `49e0cd1`)

CL-B1 e CL-B2 seguem abertos depois do delta (15.10). Pela regra de `AGENTS.md` 2 ("Limite, para divergência"), não há
terceira rodada entre os papéis: o usuário decide. **O usuário pediu uma terceira opinião antes de decidir.**

**Aceito pelo planejador, sem divergência (vai no próximo fechamento, seja qual for a decisão):** CL-B1(b), o acquire de
`FenceAction` não espera aqui (`puller.cpp`, `ProcessFenceActionMethod`, `WaitFence` comentado) e não serve de corte;
CL-B1(c), a janela de 7.9.22 não pode valer para comandos na primeira leitura; a memoização de 15.9 não pode pular a
marca de escrita nova depois de um flush; o contraexemplo de CL-B2 (dois positivos sobre a mesma faixa separados por um
flush: o segundo compõe A0) é defeito real da composição de 15.8 passo 4c.

**A divergência: qual é a versão "exata" das palavras de uma entrada em página escrita pela GPU.**
- **Revisor (versão de 4.2):** as palavras da submissão, com as faixas que todo produtor anterior à entrada escreveu.
  Pede um registro de proveniência que sobreviva a downloads, reuso pela CPU, remapeamento e retomada (não existe; desenho
  grande), e não aceita o corte no último ponto de espera do host sem prova da premissa de hardware.
- **Planejador (versão da referência, Lichii e Fritchii):** as palavras da memória no momento da leitura, depois de a GPU
  terminar o trabalho anterior ao último ponto de espera do host (acquire de semáforo e nativo, entrada `sync`;
  `FenceAction` só se passar a esperar). É o que a GPU do console busca. Sem composição com a submissão, o contraexemplo
  de CL-B2 deixa de existir (a segunda entrada lê a memória, que tem A1). Risco que sobra: a CPU do jogo reescrever a
  lista depois do produtor e antes da leitura, que também é corrida no console. Grau: hipótese da referência para a
  premissa de hardware; a referência desenha o chão certo em Fast (14.1).
- **Restrição das regras:** `AGENTS.md` 4.1 não deixa mitigação relaxar comandos. A versão da referência só pode entrar
  se o usuário a definir como a versão exata deste caso; o planejador não pode declará-la como mitigação.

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

### 15.14 Parecer do delta de CL-B1/B2 dentro da decisão do usuário (revisor, 2026-11-14; sobre `1c5147f`)

**Veredito:** bloqueado. [B] abertos nesta peça: CL-B1 (somente o limite adicional do passo 6(i)) e CL-B2
(inicialização incompleta da proveniência). Nenhum [B] novo independente. Caixa 36; fechamento 15.13, decisão 15.12.

**Decisão respeitada, sem reabrir a divergência:** o corte é o último ponto de espera do host definido em 15.12; a base
é a cópia da submissão, sobreposta pela proveniência GPU. Produtor posterior ao corte pode ou não entrar. Não exijo a
versão antiga de 4.2 nem que `no_dependency`/`producer_after_wait_new_page` tenham o resultado antigo. Reuso CPU sobre
palavra GPU, remapeamento e retomada são limites aceitos pelo usuário, com contador; não bloqueiam por si a etapa 1.
O grau da fonte sobre o hardware continua o registrado na decisão, sem pretensão de verificação nova do manual.

**Partes atendidas (verificado por leitura):**
- **CL-B1, corte:** `FenceAction::Acquire` foi removido, coerente com `ProcessFenceActionMethod` local, que só agenda
  `ReleaseFences` e não satisfaz a condição. O alvo da entrada `sync`, `Publish`/espera antes do negativo e reset junto
  das posições atendem ao recorte decidido. Acquires já satisfeitos usam o dreno existente; não se exige protocolo
  novo de canal pendente nesta etapa. A fronteira de produtores de outro canal fica como 15.12 decidiu.
- **CL-B1, efeitos por escrita:** a memoização ficou restrita aos bits pegajosos; os passos 3/4 executam novamente os
  efeitos de nova escrita, incluindo intervalo sujo e `memory_tracker.MarkRegionAsGpuModified`. Isso atende ao
  requisito que `DownloadBufferMemory` efetivamente usa (`ForEachDownloadRangeAndClear` + interseções sujas), e ao
  caso de escrita nova após flush sem mudança da geração de páginas de lista. O conjunto ordenado reduz a varredura.
- **CL-B2, depois de conhecida a página:** o registro separado sobrevive ao flush e deixa os dois positivos A1/A1
  corretos quando a faixa foi incorporada antes do primeiro download. O nome `cut`, sem `exact`, e os contadores de
  reuso aplicado/segurado seguem a decisão. A trava do cache é necessária também ao consultar proveniência nos avisos
  de CPU: o `OnCPUWrite` existente pode retornar antes de aplicar o aviso, e o desenho agora o inclui explicitamente.
- **CL-B3/B4:** continuam fora da etapa 1 síncrona; o download existente usa `ReadDownload`, sem staging privado novo.

**O que ainda falta dentro do contrato decidido:**

- **[B] CL-B2 — proveniência perdida antes de a página virar lista.** O passo 4 só começa a registrar uma página
  quando ela já é conhecida como lista; na primeira leitura positiva recupera apenas o que ainda estiver em
  `gpu_modified_ranges` e intersectar aquela entrada. **Contraexemplo permitido por 15.13:** uma entrada já submetida
  guarda A0; P escreve A1, antes do corte aceito; uma leitura da CPU faz download de A1 antes do primeiro fetch da lista;
  `DownloadBufferMemory` remove a faixa suja. O bitmap continua positivo, mas a página ainda não tinha proveniência:
  na primeira composição o conjunto recuperado é vazio, portanto sai A0. Não houve reescrita CPU, remapeamento ou
  retomada: nenhum dos três limites de 15.12 cobre esse caso. A memória já tem A1, mas o consumidor não sabe quais
  palavras devem substituir o snapshot. O teste de “leitura da CPU que limpa a faixa” exigido pelo próprio fechamento
  precisa começar **antes** da inscrição da página, não só depois dela.
  Há uma lacuna relacionada: o primeiro fetch incorpora apenas faixas que cortam a entrada; uma escrita anterior em
  outra região da mesma página não entra automaticamente na proveniência só porque a página passou a ser conhecida.
  O passo 5(a) lê sujeira, mas 5(c) sobrepõe somente a proveniência; é preciso fechar como essa faixa é incorporada.
  **Evidência (verificado):** `BufferCache::DownloadBufferMemory`, `gpu_modified_ranges.Subtract` após selecionar as
  cópias; 15.13 passos 3, 4 e 5(a–c). É o mesmo requisito de proveniência persistente de CL-B2, não retorno à versão de 4.2.
  **Fecha quando:** garantir que a proveniência necessária a uma entrada não é perdida por download anterior à sua
  primeira classificação, e definir a incorporação de todas as faixas relevantes anteriores à inscrição da página.
  A solução pode antecipar o registro ou preservar informação suficiente por outra forma; não imponho um ledger
  global. Casos dirigidos: A0 submetido/P→A1/CPU-read→download/corte/fetch deve consumir A1; e duas regiões da mesma
  página escritas antes da inscrição, consumidas por entradas diferentes. Oráculo independente e mutação que perca
  esse histórico. O caso já resolvido (página conhecida antes do flush) permanece como controle.

- **[B] CL-B1 — 6(i) acrescenta um limite não enumerado em 15.12.** O passo admite que a primeira lista use snapshot
  sem bytes GPU fora da janela de storage, prosseguindo com aviso. A decisão 15.12 autoriza reuso CPU sobre palavra
  GPU, remapeamento e retomada; não enumera primeira leitura fora da janela. Esse ponto já estava aceito sem
  divergência como reparo necessário em 15.11, e continua independente da escolha do corte/base. Os bits largos do
  passo 2 fazem a entrada ser positiva, mas não recuperam dados nunca marcados para download. Registrar a página
  depois não corrige a primeira execução. Renomear a política também não amplia a decisão do usuário.
  **Fecha quando:** cobrir essa primeira leitura dentro do contrato escolhido, sem executar palavras incompletas;
  ou registrar uma decisão explícita do usuário que inclua esse **quarto limite**, com o contador, o alcance e o que
  o retoma. Isso não pede nova discussão sobre o corte ou a base. O teste de primeira leitura fora da janela deve
  conferir o comportamento escolhido, além de observar um contador. A referência a produtores externos ao cache
  continua como risco preexistente declarado; não foi usada aqui como bloqueante novo nem como razão para reabrir 15.12.

**Limites do parecer:** não transformo os contadores aceitos pelo usuário em exigência de preservar versões nos três
casos dispensados; o futuro diff apenas terá de demonstrar que esses contadores existem e não afirmam garantia que
não foi implementada. As medidas/estimativas e a pendência de fonte de CL-D3 continuam como em 15.10; nenhum achado
novo de desempenho foi criado. Os testes listados são critérios para a execução futura, não resultados medidos.

**Rodou:** só leitura de 15.11–15.13, da decisão, de `OnCPUWrite`, `DownloadBufferMemory`, efeitos de storage e pontos
locais de espera/publicação; `git diff --check` limpo. **Não rodou:** modelos/harnesses antigos, mutações, MSVC, GPU,
jogo ou A/B: não há código novo e a decisão de versão não foi sondada de novo. Os contraexemplos são deduções do
protocolo, não medições de jogo. Próximos ids continuam CL-B5/D4. Volta só o delta desses requisitos restantes.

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

### 15.16 Parecer do delta final de CL-B1/B2 sobre `c70f8c2` (revisor, 2026-11-14; caixa 37)

**Veredito:** aprovado, **desenho da etapa 1**. [B] abertos nesta peça: nenhum. CL-B1 e CL-B2 fechados no recorte
15.13 + 15.15. Não é aprovação de código nem da etapa 2; implementação e validação continuam devidas.

- **CL-B1 (decisão do usuário):** 15.15 registra explicitamente a aceitação do quarto limite, com o caso, o efeito
  na primeira entrada, contador/log por página, modo exato da janela como contorno e condição que o retoma. A
  divergência de escopo apontada em 15.14 está resolvida. Não reabro o corte/base de 15.12 nem exijo suspender essa
  primeira entrada contra a decisão. A política continua `cut`, sem afirmar exatidão nos quatro limites declarados.
- **CL-B2 (verificado no desenho):** o registro `gpu_written_words` começa em toda escrita registrada pelo cache,
  antes de qualquer inscrição como página de lista. Download e escrita CPU não o apagam; reset é por sessão.
  Portanto, no caso A0 submetido/P→A1/CPU-read→download/corte/fetch, o flush anterior pode limpar sujeira, mas não
  retira a faixa usada na composição: os bytes já baixados A1 substituem A0. A outra região escrita antes de a página
  ser reconhecida também permanece representada. Isso resolve os dois contraexemplos de inicialização de 15.14.
- **Separação de efeitos (verificado):** a memoização nova só poupa o `Add` idempotente da proveniência/bits. Não
  altera a obrigação de cada nova escrita em página de lista alimentar novamente o conjunto de sujeira e o tracker
  para download, já aceita em 15.13. Não confundir “faixa já conhecida como escrita” com “conteúdo atual já baixado”.
  O caminho de download local (`DownloadBufferMemory`/`ReadDownload`) continua responsável pela conclusão e visibilidade
  CPU; não se introduz staging privado nem canal pendente nesta etapa.
- **Testes futuros:** os dois casos de bootstrap, o controle com página conhecida antes do flush e as duas mutações
  propostas distinguem proveniência persistente de sujeira. O oráculo deve conservar A1 independentemente de ambos
  os conjuntos. O teste do quarto limite confere palavras, contador e log, como a decisão pede. Esses testes ainda
  não rodaram, pois não há implementação neste delta; serão conferidos na revisão do diff.
- **[D] CL-D4 — alcance do contador de reuso.** 15.15 mantém a contagem apenas em páginas já conhecidas como listas,
  enquanto a proveniência passa a existir globalmente. Uma CPU write anterior à primeira inscrição pode não ser
  contada; zero nesse contador não prova ausência de reuso na primeira composição. É limite da detecção, não nova
  oposição ao reuso aceito pelo usuário. Alternativa: explicitar esse alcance no contador/log e, se necessário à
  investigação, guardar evidência suficiente para a primeira classificação. Não ampliar o aceite a “nenhum reuso”.
- **Custo e arquitetura:** o novo conjunto usa a estrutura de intervalos já disponível (`Common::RangeSet` fornece
  Add/Clear/Intersects/ForEachInRange); não precisa de implementação paralela de intervalos. Crescimento até as faixas
  tocadas na sessão e memoização estão declarados, com contadores. São custos por escrita e por interseção, ainda sem
  medida; as rodadas de 15.9/15.13 continuam devidas, inclusive no Bananza. CL-D3 mantém seu encaminhamento anterior.
- **Fora do delta:** nenhum achado crítico novo. Escritas CPU posteriores à submissão sobre região de proveniência,
  remapeamento e retomada permanecem os limites aceitos, sem serem promovidos a garantias pelo registro pegajoso.

**Rodou:** só leitura do delta 15.15 contra 15.12–15.14 e dos contratos locais de intervalo/download; `git diff --check`
limpo. **Não rodou:** modelo/harnesses, mutações, MSVC, GPU, jogo ou A/B: só desenho mudou e não há suspeita de execução
anterior a repetir. Nenhum código ou dado real alterado pelo revisor. Próximos ids: CL-B5/D5. Só [B] de delta ou novo
mecanismo/contrato volta antes de codar; deixas são decididas pelo planejador e conferidas no diff.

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
