# Inventário dos contratos: consumidores, produtores, mecanismos, efeitos do High e apresentação

Escrito em 2026-11-05 sobre `61d936e` (branch `claude/elegant-wozniak-c2taum`). É o T2 de
`docs/history/coder-t1-t3.md`: só documentação, nenhuma mudança de código. Nada foi rodado; tudo vem da
leitura do código deste fork.

Graus de certeza, como nos outros planos: **verificado** (aberto e lido nesta sessão, com `arquivo:linha`),
**medido** (número de um doc ou commit, dizendo de quem) e **hipótese**. Onde uma linha cita código que não
abri, ela diz isso. Todos os caminhos são relativos a `src/`, salvo indicação.

Threads, nesta ordem de uso:

- **Frente:** a thread da GPU (`gpu_thread.cpp`), que com o split ativo só interpreta as listas de comandos
  (`gpu_thread.cpp:73-98`). **Trás:** a thread do split (`gpu_split.cpp:93`), dona dos caches e do rasterizador.
  Sem o split (`EDEN_GPU_SPLIT=0`, ou nível/DMA que o proíbem, `gpu_split.cpp:77-90`), uma thread só faz as duas
  coisas (`gpu_thread.cpp:100-107`).
- **CPU do jogo:** as threads de CPU emulada, que chamam `OnCPURead` e `OnCPUWrite`.
- **HLE:** threads de serviço (decodificador, vi, nvdrv).

Contratos (`docs/architecture-plan.md`, 2.2): **Memória** (que versão dos bytes, até quando vale),
**Sincronização** (condição, quem satisfaz, limite) e **Apresentação** (pronto, exibível, liberado).
Princípio 6 do mesmo plano: **comando** é o que muda estado que persiste (listas, parâmetros de macro,
argumentos indiretos); só comando exige modo exato. **Dado** pode aceitar uma concessão declarada.

## 1. Resumo

1. **Nenhum consumidor de comandos lê bytes que a GPU produziu com versão definida hoje.** A lista de
   comandos vem do snapshot da submissão (`nvhost_gpu.cpp:392-406`), da memória atual sem flush
   (`dma_pusher.cpp:160-164`) ou da memória atual com flush, só com uma thread (`:156-159`). Só a terceira
   baixa dados da GPU, e só os que os caches de buffers e de texturas conhecem (verificado).
2. **O filtro de páginas do plano (bitmap marcado em `MarkWrittenBuffer`) veria os storage buffers de draws e
   compute, a cópia DMA buffer-para-buffer (quando a origem foi escrita pela GPU) e a cópia imagem-para-buffer.**
   Não veria imagens e render targets, queries e semáforos, a cópia DMA que cai no caminho lento, os uploads
   inline, as escritas de HLE (decodificador, VIC, vi) e o reset indireto feito na CPU. Esses são os pontos
   cegos (seção 3.1).
3. **Dos quatro mecanismos provados pelo T1, dois existem em forma parecida e dois não existem** (seção 4):
   segurar escritas da CPU existe, mas sobre páginas modificadas pela GPU, não sobre entradas submetidas e não
   buscadas; o upload por palavra existe no caminho de segurar e, de outra forma, no de upload (subtração das
   faixas exatas da GPU). A espera real do acquire de syncpoint não existe, e a validade de transferências no
   remapeamento não existe porque não há transferências.
4. **Resposta à pendência da seção 11 do plano de arquitetura:** o upload de uma página marcada pela CPU **não**
   sobrescreve os bytes da GPU no mesmo buffer, no caminho que roda fora do Android: o upload subtrai de cada
   faixa as faixas exatas escritas pela GPU (`buffer_cache.h:1993-2000`). Ressalvas na seção 4.3.
5. **O valor "host" do syncpoint não sobe na conclusão da GPU em Fast.** Com o comportamento de fence padrão e
   o nível Fast, `IncrementHost` roda no momento em que a fence é sinalizada (`fence_manager.h:123-130`).
   Só nos modos de fence adiados (nível High, `Balanced` ou `Accurate`) ele espera a fence completar. Isso
   corrige uma frase do plano de listas e muda o que o harness do T1 modela como "valor do host"
   (seção 7, achado F1).
6. **Apresentação:** o fork protege só as palavras das listas contra o "frame à frente" (snapshot), limita a um
   composite em voo e libera quadros do decodificador pelo valor **guest** do syncpoint, com espera de 100 ms
   e escrita mesmo assim (seção 6). Dados que não são comandos não têm proteção equivalente (hipótese).

7. **Possível bug latente (seção 7.1):** uma escrita da CPU **segurada** pode ser desfeita pelo pop assíncrono
   de um download pendente antes de o aviso ser aplicado, e o upload então lê os bytes velhos. A sequência é
   possível pelo código lido (nenhuma trava a impede); nunca foi observada nem reproduzida. Grau: **possível
   bug latente, lido e não executado**. Uma segunda hipótese, de granularidade de 64 bytes, está na 7.2.

## 2. Consumidores de dados que a GPU produz

"Contrato" é o que deveria atender o consumidor segundo a seção 2.2 do plano de arquitetura. "Tipo" segue o
princípio 6.

| # | Consumidor | Caminho hoje (verificado) | Thread | Tipo | Contrato |
| --- | --- | --- | --- | --- | --- |
| C1 | Busca de lista: snapshot da submissão | `dma_pusher.cpp:146-155` usa `submitted_words`; o snapshot é lido com `ReadBlockUnsafe` na submissão (`nvhost_gpu.cpp:395-407`), só em canais de ABI nativa (`:395`). Só vale se `command_resume_offset == 0` (`:146`) e se, com leitura segura, a memória não está suja (`:148-149`) | Frente (split) ou única | Comando | Memória (hoje: nenhum; é a versão "da submissão", sem produtores) |
| C2 | Busca de lista: memória atual sem flush | `dma_pusher.cpp:160-164`, `GpuGuestMemory<..., UnsafeRead>`. Entra para entrada retomada depois de acquire (`command_resume_offset != 0`), para canal sem snapshot e quando o split impede a leitura segura (`:142`) | Frente (split) ou única | Comando | Memória |
| C3 | Busca de lista: memória atual com flush | `dma_pusher.cpp:156-159`, `SafeRead`; condição em `:142-143`: split inativo e (DMA Default com GPU High, ou DMA Safe). Com `SafeRead`, `core/guest_memory.h:128-129,141-142` chama `FlushRegion`/`ReadBlock`, que baixam texturas e buffers (`memory_manager.cpp:409-441`, `vk_rasterizer.cpp:841-860`) | Única | Comando | Memória |
| C4 | Busca de lista: lista de prefetch | `dma_pusher.cpp:101-108`. A lista é montada pelo HLE (`nvhost_gpu.cpp:322-357`, empurrada em `:421-449`): acquire, incremento e WFI do host, não palavras produzidas pela GPU | Frente ou única | Comando (feito pelo host) | Sincronização (conteúdo); Memória não se aplica |
| C5 | Parâmetros de macro (Maxwell3D) | `maxwell_3d.cpp:236-256` guarda as palavras e o endereço de cada segmento; `dma_pusher.cpp:121-138` marca `current_dirty` com `IsMemoryDirty` (no split, adiado para a trás, `:129-134`); `RefreshParametersImpl` relê com `ReadBlock` seguro (`maxwell_3d.cpp:266-281`), só com a parte `MacroParameters` ou, em Switch 2, com `NativeMacroRefresh` (`accuracy_parts.h:36-45`). Chamado antes de cada macro (`macro.cpp:106-380,1346,1388`) | Trás, ou frente com "macros na frente" (`gpu_split.cpp:102-103`: só sem `NativeMacroRefresh` e sem a parte) | Comando | Memória |
| C6 | Leitura FIFO de macro (args que a macro busca na memória) | `maxwell_3d.cpp:258-264` (`ReadBlock` seguro). Nativa na trás: `macro.cpp:1357-1359`. Macros na frente: `split.Drain` e depois a leitura (`maxwell_3d.cpp:1037-1040`) | Trás, ou frente depois de esvaziar a trás | Comando (decide draws) | Memória |
| C7 | Argumentos de draw indireto e contagem | Endereços resolvidos em `buffer_cache.h:1596-1615`; `BindHostDrawIndirectBuffers` chama `SynchronizeBuffer` (`:946-956`) e o draw consome o buffer do host na GPU (`vk_rasterizer.cpp:444-499`). A CPU não lê esses bytes | Trás | Comando (consumido na GPU) | Memória (uploads) e ordem do fluxo (barreiras: hipótese, não aberto) |
| C8 | Dispatch indireto | `vk_rasterizer.cpp:760-778`; `ObtainBuffer(..., FullSynchronize, DiscardWrite)` (`buffer_cache.h:336-340`) esquece o download desses bytes | Trás | Comando (consumido na GPU) | Memória |
| C9 | Reset indireto do Bananza feito na CPU | `vk_rasterizer.cpp:260-332`: `ReadBlock` seguro do descritor (`:287`), `FlushRegion` se o buffer está sujo (`:298-300`), `ReadBlockUnsafe` da lista de ponteiros (`:302`) | Trás | Dado que decide um substituto da GPU | Memória |
| C10 | Acquire de semáforo, canal nativo | `puller.cpp:184-243`. `DrainBack` antes da leitura (`:186`); `ReadNativeSemaphoreWord` baixa o buffer se `MustFlushRegion` (`:34-49`); se não satisfaz, `ReleaseFences(true)` e nova leitura (`:222-227`); persistindo, o canal é suspenso (`:234-243`), retomado em `CanResumeNativeAcquire` com novo `DrainBack` (`:145-154`). Sem limite de tempo | Frente (com a trás esvaziada) | Condição de sincronização | Sincronização, com Memória para o valor |
| C11 | Acquire de semáforo, canal legado | `puller.cpp:187-270`: dentro de `do { ... } while (false)`, cada `continue` (`:253,260,265`) salta para a condição `false` e **sai sem esperar** (leitura do código, não executado). `ProcessSemaphoreAcquire` (`:284-297`) espera sem limite (`acquire_timeout` é TODO, `:293`). **Decisão registrada (usuário):** é um padrão herdado do Eden/yuzu (o arquivo mantém o cabeçalho yuzu 2022, `puller.cpp:4-5`; a história git daqui não permite confirmar a origem do laço), **fora do escopo** porque mudá-lo afeta os jogos de Switch 1. Candidato a **contador no relatório de saúde** (`docs/architecture-plan.md`, 12.2 e), sem mudar o comportamento | Frente | Condição de sincronização | Sincronização |
| C12 | Acquire de syncpoint | `puller.cpp:126-132`: só agenda `ReleaseFences`; a espera está comentada. Não satisfaz nada | Trás (`OnBack`) | Condição de sincronização | Sincronização |
| C13 | Descritor de QMD nativo | `kepler_compute.cpp:153-181`: `ReadBlock` seguro "por causa de patches da GPU" (`:162-164`) | Trás | Comando | Memória |
| C14 | Condição de renderização condicional | `maxwell_3d.cpp:626-645`, `ReadBlock` seguro; no host, `vk_query_cache.cpp:1407-1448` compara no buffer | Trás | Dado que decide draws | Memória |
| C15 | Leitura da CPU do jogo | `core/memory.cpp:685-701` → `gpu.cpp:257-272` → `GetFlushArea` (`vk_rasterizer.cpp:883-908`): registra a leitura (`NoteCpuRead`, `buffer_cache.h:733-743`) e, para buffers, devolve `preemtive = true` sem baixar. Para texturas modificadas pela GPU, a primeira leitura não é preemptiva (`texture_cache.h:662-685`) e baixa pelo `RequestSyncOperation` (`gpu.cpp:263-270`). Em canais de Switch 2 só se copia de volta o que a CPU leu (`buffer_cache_base.h:541-562`) | Thread da CPU do jogo, esperando a GPU para texturas | Dado (concessão `learned`, seção 12.3 do plano) | Memória |
| C16 | Upload de buffer | `buffer_cache.h:1969-2028` (`SynchronizeBuffer`): copia do guest as páginas marcadas pela CPU, menos as faixas da GPU | Trás | Dado | Memória |
| C17 | Upload de textura | `texture_cache.h:1181-1200`: `UnsafeRead` do guest (sem flush); no caminho acelerado, `ReadBlock` com `NoTextureCache` (`:1185-1187`); a fila assíncrona usa `ReadBlock` (`:1497`) | Trás | Dado | Memória |
| C18 | Leituras do motor DMA | `maxwell_dma.cpp:216,280,334` (`SafeRead`); `engine_upload.cpp:101-108` | Trás | Dado | Memória |
| C19 | Apresentação de buffer nativo | `vk_rasterizer.cpp:1271-1288`: sem imagem para o quadro, baixa as escritas da GPU antes do desswizzle da CPU | Trás | Dado | Apresentação |
| C20 | Descritores, constantes e ambiente de shader | TIC/TSC: `maxwell_3d.cpp:737,745`, `kepler_compute.cpp:338,346` (`UnsafeRead`), `shader_environment.cpp:378` (`ReadBlock`); constantes: `:817`, cópia `:874` (`UnsafeRead`) | Trás | Dado (hipótese: pode ser produzido pela GPU; não abri o uso) | Memória |
| C21 | Bit de sync da entrada | `dma_pusher.cpp:114-119,173-183`: com "Sync Memory Operations", `Drain` e `SignalFence` e a frente espera | Frente | Condição de sincronização | Sincronização |

Observações:

- **Já baixam o que a GPU escreveu antes de ler:** C3, C5 (quando a releitura está ligada), C6, C9, C10, C13,
  C14, C15 e C18. **Leem sem flush:** C2, C17 e C20 (`UnsafeRead`), e C1 por construção (o snapshot é de antes
  do produtor). A decisão "sujo ou não" usa `IsMemoryDirty`, que só vê buffers sem a parte `TextureFlush`
  (seção 5, E2).
- **O que não existe para nenhum comando** é a versão definida na posição da entrada (a cópia ordenada do
  protocolo): C5, C6 e C13 releem a memória **no momento da execução**, não na posição da entrada no fluxo.
- **C7 e C8 não leem na CPU:** o risco deles é ordem na GPU e upload de bytes escritos pela CPU, não versão de
  bytes da GPU.

## 3. Produtores que escrevem memória do jogo ou buffers do host

"Marca" diz se o produtor passa por `MarkWrittenBuffer` (`buffer_cache.h:1728-1738`: marca os bits de GPU do
rastreio, soma a faixa a `gpu_modified_ranges` e enfileira o download) ou por equivalente. O filtro de páginas
do plano seria marcado nesse mesmo ponto (`docs/architecture-plan.md`, 3.2).

| # | Produtor | Caminho (verificado) | Marca? | O filtro o veria? |
| --- | --- | --- | --- | --- |
| P1 | Storage buffers de draws gráficos | `buffer_cache.h:1261` (`BindHostGraphicsStorageBuffers`), multi-range `:1229`, texture buffers `:1283`, transform feedback `:1321`. A faixa marcada é a do binding inteiro, não só os bytes escritos (`:1259-1261`) | Sim | Sim (com falsos positivos) |
| P2 | Storage buffers e texture buffers de compute | `buffer_cache.h:1401` (com `needs_sync`), `:1424` | Sim | Sim |
| P3 | Compute com ponteiros globais (memória global) | O recompilador escolhe, entre os buffers de storage ligados, o de base mais próxima abaixo do endereço (`shader_recompiler/backend/spirv/spirv_emit_context.cpp:974-980`); a escrita cai em um buffer ligado como escrito, então passa por P1/P2. Ponteiro sem buffer correspondente não escreve | Sim, só se o buffer certo estiver ligado como escrito | Sim, só nesse caso |
| P4 | DMA buffer-para-buffer acelerado | `buffer_cache.h:222-281` (`DMACopy`): espelha as faixas GPU da origem no destino (`:258-264`) e marca os bits (`:270`) | Sim, **só se a origem tinha dados da GPU** | Parcial |
| P5 | DMA imagem-para-buffer | `vk_rasterizer.cpp:1393-1396` com `MarkAsWritten` (`buffer_cache.h:332-335`) | Sim | Sim |
| P6 | Imagens e render targets | `texture_cache.h:2521-2524`, `PrepareImage(..., is_modification)` (`:2593-2595`), render targets em `:488-509`, storage images em `renderer_vulkan/pipeline_helper.h:557`; aliases copiados em `SynchronizeAliases` (`texture_cache.h:2527-2577`). A marca é o flag `GpuModified` da imagem, não os buffers | Equivalente de imagem | **Não** (ponto cego) |
| P7 | Queries e semáforos de `Query` | `query_cache/query_cache.h:285-310`: `memcpy` direto na memória do jogo, na fence (`SignalFenceCoalesced`) ou na hora; o resultado das queries é copiado para buffers por `ObtainCPUBuffer(..., DoNothing)` (`vk_query_cache.cpp:1645-1648`) | Não | **Não** |
| P8 | Release de QMD (`add`) | `kepler_compute.cpp:169-174`: `Read` e `Write<u32>` diretos na memória do jogo, dentro de `SignalFenceCoalesced`; `MemoryManager::Write` é um `memcpy` sem aviso aos caches (`memory_manager.cpp:301-310`) | Não | **Não** |
| P9 | Cópia DMA que cai no caminho lento | `maxwell_dma.cpp:143-149,216-218,280-282,334-336`: lê com `SafeRead`, escreve na memória do jogo e acumula a invalidação (`memory_manager.cpp:492-495`), aplicada em `FlushCaching` (`:824-832`), que marca as páginas como modificadas pela CPU | Não | **Não** |
| P10 | `BufferClear` do DMA | `buffer_cache.h:283-304`: limpa no host, esquece o download; o motor também escreve a memória do jogo (`maxwell_dma.cpp:102-106`) | Não (subtrai de `gpu_modified_ranges`) | **Não** |
| P11 | Upload inline (Kepler memory, `AccelerateInlineToMemory`) | `vk_rasterizer.cpp:1220-1269`; `InlineMemory` só copia para o host se a região tem dados da GPU (`buffer_cache.h:2086-2128`) | Não (subtrai) | **Não** |
| P12 | Reset indireto feito na CPU | `vk_rasterizer.cpp:321-326`: escreve 20 bytes por registro por P11 | Não | **Não** |
| P13 | Decodificador de vídeo nativo | `native_video_decoder.cpp:487-488,568-569`: `InvalidateRegion` e `WriteBlock` no guest | Não (marca como modificado pela CPU) | **Não** |
| P14 | VIC (host1x) | `video_core/host1x/vic.cpp:918-919`: `gmmu_manager.WriteBlock`, que invalida (`core/device_memory_manager.inc:467-482`) | Não | **Não** |
| P15 | vi (buffers compartilhados) | `core/hle/service/vi/shared_buffer_manager.cpp:243-249`: escreve e chama `InvalidateRegion` | Não | **Não** |
| P16 | Escritas da CPU do jogo | `core/memory.cpp:703-767` → `OnCPUWrite` (`vk_rasterizer.cpp:994-1012`, `buffer_cache.h:160-180`): página com dados da GPU é **segurada**; senão `WriteMemory` marca a página (`:132-138`) | Não é produtor da GPU; invalida | Não se aplica, mas é o evento que torna a transferência inválida |

### 3.1 Pontos cegos do protocolo (produtores fora de `MarkWrittenBuffer`)

Lista separada, como pedido. Um filtro marcado só em `MarkWrittenBuffer` não vê:

1. **P6, imagens e render targets, e seus aliases.** Uma lista ou um argumento escrito por um shader numa
   imagem (ou numa imagem com alias de um buffer) não marca bit nenhum. Hipótese: raro para comandos; o único
   produtor de argumentos que o código descreve é o reset indireto do Bananza, que escreve registros por uma
   lista de ponteiros (`vk_rasterizer.cpp:255-258`), isto é, em buffers.
2. **P7 e P8, queries e semáforos.** O valor sai direto na memória do jogo. Em Fast, a fence roda o callback
   na hora (`fence_manager.h:81-96`), antes de a GPU emulada chegar ali; a escrita pode então aparecer
   **antes** do produtor que ela deveria ordenar. Isso é produtor de dado (valores de acquire), não de lista.
3. **P9 a P11, DMA lento, `BufferClear` e uploads inline.** Escrevem o guest e invalidam; um consumidor que
   lê o guest com `UnsafeRead` na hora os vê, mas fora do rastreio de produtor.
4. **P12, o reset indireto na CPU.** Substitui um produtor da GPU por uma escrita da CPU: o protocolo vê uma
   escrita de CPU onde o jogo esperava um dispatch.
5. **P13 a P15, HLE.** Escrevem com `InvalidateRegion`; o consumidor vê "modificado pela CPU", correto, mas sem
   ordem em relação ao fluxo da GPU (`gpu_thread.cpp:148-150` chama o rasterizador na thread de quem chama).
6. **P4 quando a origem não tinha dados da GPU** e **P1 além dos bytes realmente escritos:** o primeiro não marca
   o destino (a cópia no host e a atualização do guest em `buffer_cache.h:277-279` concordam, então não há
   versão errada, só ausência de marca); o segundo gera falsos positivos, não buracos.
7. **Memória global sem buffer correspondente** (P3): o recompilador não escreve nada, então não há produtor
   nem marca. Falha fechada pelo princípio 4, não ponto cego de ordem.

## 4. Os quatro mecanismos que os negativos do T1 provaram necessários

### 4.1 Acquire de syncpoint satisfeito pelo valor do host

**Hoje não existe espera.** `puller.cpp:128-132` só agenda `ReleaseFences`, e o comentário com `WaitFence` continua
desligado. O que existe são os dois contadores:

- `IncrementGuest` e `IncrementHost` em `host1x/syncpoint_manager.cpp:60-66`; `SignalSyncPoint` sobe o guest
  antes e o host depois, dentro da fence (`fence_manager.h:142-146`).
- A instrução de incremento do puller roda na trás (`puller.cpp:133-138`, `OnBack`), na ordem do fluxo.
- **Quando o host sobe (verificado, achado F1):** `SignalFence` põe o `func` (aqui `IncrementHost`) em
  `uncommitted_operations` e só o chama depois da fence **se** `delay_fence`; senão chama `func()` logo depois
  de `QueueFence` (`fence_manager.h:113,123-130`). `delay_fence` vale
  `IsGPULevelHigh()` com a opção de fence em Default, ou `Balanced`/`Accurate` (`:113`). Em Fast com Default,
  portanto, o host sobe no momento da sinalização, não da conclusão da GPU.
- Quem lê cada valor: o evento de espera do nvhost usa o **host** (`nvhost_ctrl.cpp:152,202`); o guest vê o
  valor **guest** pela memória (`memory_manager.cpp:281-285`), o decodificador (`native_video_decoder.cpp:127,603`)
  e as ações do composite (`gpu.cpp:332-335`).

Consequência (verificado, F1): "host ≥ v" garante, em Fast, que a trás **já gravou** tudo que veio antes do
incremento (a ordem é a do fluxo), e só nos modos adiados que a GPU **concluiu**. O protocolo que o plano propõe
precisa da primeira propriedade para o filtro e da segunda só para ler bytes: a cópia com fence própria cobre a
segunda. O harness do T1 modela o modo adiado (host na conclusão); ver F1 na seção 7.

### 4.2 Segurar escritas da CPU sobre entradas submetidas e não buscadas

**Não existe como tal.** O que existe, verificado:

- A CPU do jogo escreve em `HandleRasterizerWrite` (`core/memory.cpp:703-767`), que pergunta ao rasterizador
  (`OnCPUWrite`, `vk_rasterizer.cpp:994-1012`). `BufferCache::OnCPUWrite` devolve `true` (segurar) se o rastreio
  diz que a região tem dados da GPU (`buffer_cache.h:169-174`); senão grava `WriteMemory` (`:178`).
- Escrita segurada: `gpu_dirty_managers[core].Collect(address, size)` (`core/memory.cpp:765`), aplicada em
  `InvalidateGPUCache` (`gpu.cpp:123-163`): no início de cada lista (`gpu_thread.cpp:79,106`) e em cada fence
  (`fence_manager.h:139`). A aplicação junta faixas dentro de uma página (`gpu.cpp:138-161`,
  `EDEN_HELD_WRITE_MERGE`) e chama `OnCachedWrites` (`vk_rasterizer.cpp:958-992`), que usa `CachedWriteMemory`
  (`buffer_cache.h:141-157`).
- As entradas submetidas são protegidas **por outro meio**: o snapshot (`nvhost_gpu.cpp:392-406`). A segunda
  proteção, "não deixar a escrita da CPU chegar ao host antes de a entrada passar", só existe se o dado da
  entrada vem da GPU, e o consumidor que o leria não existe.

Diferença para o harness: no harness a escrita é segurada **enquanto houver entrada submetida e não buscada**
sobre aquelas faixas; aqui é segurada **enquanto a página tiver dados da GPU**, e liberada no início da próxima
lista ou na próxima fence, sem olhar para entradas. Uma escrita sobre memória de lista que o consumidor novo
ainda não buscou **seria aplicada** na próxima lista (hipótese, a validar com o caso `cpu_reuse` num consumidor
real).

### 4.3 Upload por palavra ao lado de dados da GPU (e a pendência da seção 11)

**Pergunta (plano de arquitetura, seção 11):** o upload de uma página marcada pela CPU sobrescreve bytes da GPU no
mesmo buffer? **Resposta: não, nos caminhos abaixo (verificado), com as ressalvas listadas.**

1. **Granularidade do rastreio.** O rastreio da CPU é por página de 4 KiB (`core/device_memory_manager.h:25-26`;
   `word_manager.h:24-26`): `ChangeRegionState` liga bits por página (`word_manager.h:118-144`) e
   `ForEachModifiedRange(Type::CPU, ...)` devolve faixas alinhadas à página (`:154-203`). Marcar uma escrita
   pequena marca a página inteira.
2. **O upload subtrai as faixas exatas da GPU.** `SynchronizeBuffer` pede as faixas de upload ao rastreio
   (`ForEachUploadRange`, `memory_tracker_base.h:140-145`) e, para cada uma, **pula** os intervalos de
   `gpu_modified_ranges` (`buffer_cache.h:1993-2000`), um `RangeSet` de intervalos exatos
   (`buffer_cache_base.h:539`) preenchido em `MarkWrittenBuffer` (`buffer_cache.h:1735-1736`). Os bytes da GPU
   ainda não baixados não são cobertos pela cópia da página.
3. **`WriteMemory` não baixa a página** e subtrai só a faixa escrita: `buffer_cache.h:132-138` faz
   `ClearDownload` e `gpu_modified_ranges.Subtract(device_addr, size)` apenas do intervalo escrito e depois
   marca a página como modificada pela CPU. O resto da página continua em `gpu_modified_ranges` e fica fora do
   upload pelo item 2.
4. **Escrita da CPU numa página com dados da GPU não passa por `WriteMemory`:** é segurada (seção 4.2) e
   aplicada por `CachedWriteMemory`, que, quando a região tem dados da GPU, grava **só os bytes escritos**
   (`InlineMemoryImplementation`, `buffer_cache.h:2105-2128`) depois de subtrair exatamente esse intervalo
   (`:2107-2108`). O comentário em `vk_rasterizer.cpp:1045-1047` descreve o motivo: marcar a página como
   modificada pela CPU "re-subiria inteira do guest, por cima do que a GPU escreveu e nunca foi copiado de
   volta".
5. **Os bytes da GPU só saem de `gpu_modified_ranges` depois de baixados** (`DownloadBufferMemory`,
   `buffer_cache.h:2136-2161`, que escreve no guest, `:2182,2189`) ou quando o jogo os sobrescreve
   (`WriteMemory`, `InlineMemoryImplementation`, `DMAClear`, `DiscardWrite`). O coletor de lixo baixa antes de
   apagar o buffer (`:76-77`); a junção de buffers copia no host (`:1886-1899`).

Ressalvas (hipóteses marcadas):

- **Android:** o ramo sem `use_optimized_vertex_buffers` (`buffer_cache.h:2008-2028`) **não** subtrai as faixas da
  GPU: lá o upload da página inteira sobrescreve (verificado no código; só roda com a opção desligada em
  Android, `:1971-1975`).
- **A proteção depende de `gpu_modified_ranges`.** Bytes escritos por produtores fora de `MarkWrittenBuffer`
  (seção 3.1) não estão lá. Para eles o upload da página é o que vale, e está certo quando o guest tem a versão
  boa (P9 a P11 e o DMA acelerado de origem sem dados da GPU escrevem o guest, `buffer_cache.h:277-279`), mas
  erraria para um produtor que escrevesse só no host e não marcasse. Não achei um produtor assim nos caminhos
  lidos; as imagens (P6) não escrevem em buffers sem passar por P1/P2/P5 (hipótese).
- **Máscara de "untracked":** `IsRegionModified(Type::GPU)` e `ForEachModifiedRange(Type::GPU)` ignoram páginas
  com o bit "untracked" ligado (`word_manager.h:170,216,231`), isto é, páginas já marcadas como modificadas pela
  CPU. Para essas páginas o rastreio da página responde "sem dados da GPU", e a proteção dos bytes passa só
  por `gpu_modified_ranges`. Não vi um caminho que perca bytes por isso, mas o par (bit de página, faixa exata)
  é uma duplicação a observar (hipótese).

Caso do Lichii (b13c4c1, #103): no fork de origem o `WriteMemory` baixava a página; aqui não baixa e não
precisa, pelos itens 2 e 3.

### 4.4 Validade das transferências no remapeamento

**Não existem transferências**, então nada tem validade. O que existe, verificado:

- O remapeamento do espaço da GPU chega a `ModifyGPUMemory` (`memory_manager.cpp:123-129,160-165`), que o
  rasterizador repassa ao texture cache (`vk_rasterizer.cpp:1085-1091`: imagens ganham `CpuModified` e
  `Remapped`, `texture_cache.h:702-720`) e ao buffer cache, onde só limpa `virtual_ranges`, e só se o runtime
  tem multi-range (`buffer_cache.h:124-129`).
- O estado do buffer cache é por endereço de dispositivo (`DAddr`): `gpu_modified_ranges`, o rastreio e os
  downloads não mudam com o remapeamento (verificado por ausência: `UnmapGPUMemory` não os toca).
- Desmapear memória de dispositivo (`UnmapMemory`, `vk_rasterizer.cpp:1073-1083`) chama `WriteMemory` no buffer
  cache e apaga as imagens.
- A tradução GPU→dispositivo é refeita em cada consulta (`GpuToCpuAddress` em `buffer_cache.h:220-221,285,310`); só
  consumidores que guardem endereços da GPU entre consultas (o `virtual_ranges`, o cache de transferências do
  protocolo novo) precisam da validade. O harness cobre isso (`remap`, `remap_ignore_valid_until`).

## 5. Efeitos do nível High (Accurate)

`Settings::UpdateGPUAccuracy` copia o nível para `current_gpu_accuracy` no **fim de cada lista**
(`common/settings.cpp:153-159`, chamado em `gpu.cpp:166-169`); `IsGPULevelHigh()` lê esse valor. Mapa completo
dos leitores de `IsGPULevelHigh` e `IsHighAccuracyPart` em `src/` (grep, fora da interface Qt/Android):

| # | Ponto | Código | O que muda em High (ou com a parte ligada) |
| --- | --- | --- | --- |
| E1 | Parte `MacroParameters` | `engines/maxwell_3d.cpp:267-268` | Relê parâmetros de macro (`ReadBlock` seguro). Em Switch 2, `NativeMacroRefresh` faz o mesmo em qualquer nível (`accuracy_parts.h:36-45`) |
| E2 | Parte `TextureFlush` | `renderer_vulkan/vk_rasterizer.cpp:871-880` | `MustFlushRegion` passa a incluir texturas. Afeta `IsMemoryDirty` (`memory_manager.cpp:518-540`) e, por ele, o `current_dirty` das macros, a escolha da busca de lista (`dma_pusher.cpp:148-149`), o acquire nativo (só buffers, `puller.cpp:36`) e o reset indireto (só buffers, `vk_rasterizer.cpp:298`). A CPU que lê uma textura modificada baixa em qualquer nível (`texture_cache.h:662-685`) |
| E3 | Parte `FlushOnInvalidate` | `gpu_thread.cpp:153-162`, `vk_rasterizer.cpp:1117-1123` | Baixa a região antes de invalidá-la numa escrita do guest que usa `FlushAndInvalidateRegion` |
| E4 | Parte `QueryOrdering` | `query_cache/query_cache.h:298-311` | Payload de semáforo/query vai pela `SyncOperation` na ordem da GPU; sem a parte, escreve na hora (`:300-309`) |
| E5 | Split desligado | `gpu_split.cpp:77-90` | Com High o split não pode rodar e uma thread só faz tudo; mudar de nível no meio do jogo para o split (`:82-86`) |
| E6 | DMA Safe por padrão | `dma_pusher.cpp:142-143`, `gpu_split.cpp:77-78` | Com `dma_accuracy = Default`, o modo seguro de leitura segue o nível High |
| E7 | Fences adiadas | `fence_manager.h:82,113` | Com a opção de fence em `Default`, High adia o callback da fence (host do syncpoint, valores de query) até a conclusão; senão roda na hora. Ver 4.1 |
| E8 | Query síncrona | `query_cache/query_cache.h:264` | `is_synced` só vale em Fast (com fence `Default`): em Fast a query de fence libera o slot logo depois de agendar (`:313-316`); em High fica registrada em `cached_queries` até a fence (`:317-330`) |
| E9 | Amostras precisas | `renderer_vulkan/vk_query_cache.cpp:177` | `VK_QUERY_CONTROL_PRECISE_BIT` na contagem de amostras |
| E10 | Renderização condicional | `renderer_vulkan/vk_query_cache.cpp:1520-1542` | Em High, compara no buffer (`HostConditionalRenderingCompareBCImpl`, `:1544-1548`); fora dele, o Intel proprietário do Windows (e Qualcomm, ARM e Turnip em qualquer nível, `:1522`) e o caso geral encerram a renderização condicional do host (`:1523,1540`); o efeito prático, desenhar sempre, é leitura minha do nome da função |
| E11 | Latência do nível | `gpu.cpp:166-169` | O nível só muda no fim da lista; uma lista em curso usa o valor antigo |
| E12 | OpenGL | `renderer_opengl/gl_rasterizer.cpp:503,632,685` | Mesmos efeitos de E2, E3 e E10 no backend OpenGL (fora de escopo; não abri os detalhes) |

Fora do nível, mas acoplados: a opção `gpu_fence_behavior` (`Balanced`/`Accurate`) liga E7 e E8 sem o nível e
controla `runtime.Finish()` no DMA (`buffer_cache.h:271-274`) e a sincronização em `FindBuffer`
(`buffer_cache.h:1750-1752`). `EDEN_GPU_HIGH_PARTS` liga E1 a E4 isoladamente (`accuracy_parts.h:13-34`) e
`EDEN_NX2_MACRO_REFRESH` liga E1 só para Switch 2 (`:36-45`).

**O que a lista da seção 3.5 do plano de arquitetura não tinha:** E8 (`query_cache.h:264`), E11 (latência do
nível) e os pontos OpenGL (E12). **O que ela tinha e continua igual:** as quatro partes, queries precisas,
renderização condicional, split, fences e DMA Safe.

## 6. Apresentação: o "frame à frente"

**O fenômeno (citado, não verificado aqui).** O plano (`docs/architecture-plan.md`, 2.2) cita o Eglantine
6a22450: o Bananza roda um frame à frente da thread da GPU e reescreve memória que ela ainda não leu. Não li
esse commit; o comentário do código daqui atribui a ideia do snapshot à PR #28 do mesmo fork
(`nvhost_gpu.cpp:392-394`). O que segue é o que **este fork** faz, verificado.

1. **Snapshot das palavras das listas.** `SubmitGPFIFOImpl` copia as palavras de cada entrada na submissão
   (`nvhost_gpu.cpp:392-407`) e o `DmaPusher` as usa (`dma_pusher.cpp:146-155`). Só em canais de ABI nativa
   (`:395`); só as palavras das listas.
2. **Conclusões sinalizadas antes da hora (Fast).** Com o comportamento padrão, o callback de fence roda na
   hora (`fence_manager.h:81-96,123-130`) e `IncrementGuest` roda antes do host (`:142-146`). O jogo vê o syncpoint
   subir e pode reaproveitar a memória enquanto a GPU emulada ainda não a leu. Com o nível High
   (ou `Balanced`/`Accurate`), o callback espera a fence e a janela fecha para os dados que dependem dele.
3. **Um composite em voo.** `HardwareComposer` espera o composite anterior antes de adquirir buffers
   (`nvnflinger/hardware_composer.cpp:78-79`; `gpu.cpp:340-350`). Os fences de aquisição do composite são
   registrados como ações **guest** (`gpu.cpp:332-335`), isto é, disparam no valor que sobe cedo.
4. **Escritas da CPU seguradas** sobre páginas com dados da GPU (seção 4.2): cobre a classe "o jogo reescreve
   dados que a GPU produziu e ainda não baixamos".
5. **Decodificador de vídeo.** O quadro é liberado quando o syncpoint **guest** chega ao valor da liberação do
   cliente: `WaitForReleaseFence` consulta `IsReadyGuest` (`native_video_decoder.cpp:650-668`) e, passados 100 ms,
   **escreve a imagem mesmo assim** (`:656-664`). O decodificador sobe guest e host do próprio syncpoint juntos
   (`:129-130,604-605`), porque nenhuma GPU participa dele. As correções anteriores desse caminho são
   1207e2b e d03d95d (`git log` do arquivo). A escrita do quadro usa `InvalidateRegion` seguido de `WriteBlock`
   (`:487-488,568-569`).
6. **Display de buffer nativo.** Sem imagem para o quadro, baixa antes do desswizzle da CPU
   (`vk_rasterizer.cpp:1280-1288`).

**O que este fork não faz (hipótese; não verificado em execução):**

- Não espera cada frame de um título (a solução por título do Eglantine, que a regra geral do plano rejeita).
- Não protege dados que não sejam palavras de lista: os uploads de buffer e de textura leem o guest **no
  momento do bind**, na trás (`buffer_cache.h:1969-2028`, `texture_cache.h:1181-1200`), e portanto podem ler
  bytes de um frame depois do que a GPU deveria ver, se o jogo já os reescreveu. Não existe contrapartida do
  snapshot para esses dados.
- A liberação para o jogo é pelo valor guest do syncpoint, que sobe antes da GPU emulada consumir os recursos
  (E7). Nenhum mecanismo faz o jogo esperar a conclusão real, exceto com fences adiadas.

Por isso a Apresentação é contrato próprio no plano: o snapshot é uma aplicação parcial da regra "nada que o
jogo vê como liberado pode ser reaproveitado antes de o emulador ler".

## 7. Achados que mudam os planos e perguntas abertas

Registrados aqui; os planos não foram alterados nesta tarefa, exceto a tabela da seção 3.5 do plano de
arquitetura (item 6 do pedido).

| # | Achado | Onde afeta |
| --- | --- | --- |
| F1 | O valor host do syncpoint, em Fast com fence `Default`, sobe na sinalização, não na conclusão da GPU (`fence_manager.h:123-130`); a frase "o valor que sobe na conclusão na GPU (`IncrementHost` na fence)" do plano de listas (4.2, item 2) só vale para fences adiadas. **Corrigido** em `docs/gpu-produced-data-plan.md` 4.2 (itens 2 e 3) e na linha 9 da seção 11 dele; o harness do T1 passou a ter os dois modos (`host-early`, `host-deferred`) e os casos `syncpoint_before_gpu`, `syncpoint_trusted_as_ready` e `other_channel_missing_dependency` | Feito; a espera real do acquire (T4) precisa dizer que garantia dá em cada modo: ordem do fluxo em Fast, conclusão no adiado |
| F2 | O acquire de semáforo legado nunca espera (`continue` dentro de `do/while(false)`, `puller.cpp:187-270`); o nativo suspende sem limite (`:234-243`); o `acquire_timeout` é TODO (`:293`). **Decisão (usuário):** padrão herdado do Eden/yuzu; **fora do escopo** (mudar afeta os jogos de Switch 1); candidato a contador no relatório de saúde, sem mudar o comportamento | Seção 12.2 c do plano de arquitetura: o ponto de partida da espera com limite é mais fraco do que o texto sugere; a espera com limite vale para o caminho nativo e para o syncpoint, não para o legado |
| F3 | Segurar escritas da CPU existe, mas condicionado a páginas com dados da GPU e liberado por lista/fence, não por entrada | 4.2; caso `cpu_reuse` do harness |
| F4 | O upload por palavra já está no caminho principal, com ressalva Android | 4.3; pendência da seção 11 respondida |
| F5 | Há dois rastreios que precisam concordar: bit de página (com máscara "untracked") e faixas exatas | 4.3 |
| F6 | Produtores de queries/semáforos escrevem o guest direto e, em Fast, cedo | 3.1, item 2 |

Perguntas abertas:

1. O consumidor novo precisa ler P7/P8 (valores de acquire escritos por queries) como dado produzido pela GPU?
   Se sim, `Query` precisa marcar o filtro e escrever na ordem do fluxo.
2. Imagens com alias de buffer (P6) produzem comandos em algum jogo? O Bananza usa buffers (hipótese).
3. A espera real do acquire de syncpoint (T4) deve usar o valor host ou o guest em Fast? (F1)

### 7.0 Estado dos achados 7.1 a 7.9

Estados: `handoff-template.md` 2. O que falta rodar no Windows: `handoff-planner.md` 3. Em 7.5, 7.7, 7.8 e 7.9 ficaram aqui o
problema, o desenho fechado, o último relato e o último parecer; os rascunhos, as investigações e as revisões que eles
substituíram estão, com os mesmos números, em `history/gpu-contract-inventory-record.md`. Os títulos ("possível bug") são os da
abertura de cada achado.

| # | Achado | Estado | Onde |
| --- | --- | --- | --- |
| 7.1 | escrita segurada contra download assíncrono pendente (problema A) | `aberto`; contrato; reproduzido no harness, sem ocorrência medida em jogo | 7.1; `t4-coherence-fix-plan.md` 2; `list-diag-design.md` 4 |
| 7.2 | avisos segurados em blocos de 64 B (problema B) | `encerrado` como mitigação: grão de 4 B é o padrão; resíduo abaixo de 4 B ou desalinhado declarado | 7.2; `t4-coherence-fix-plan.md`, resumo do topo |
| 7.3 | um `Gather` por vez por gerenciador | `encerrado`; virou a regra **P0** (`AGENTS.md` 4) | 7.3 |
| 7.4 | `Collect` que cruza 2 KiB perdia bytes (D1) | `encerrado`; corrigido em `dee6963`, A/B feito, chave removida | 7.4, 7.4.1 |
| 7.5 | contador de oclusão zerado a cada submissão | `aprovado` no diff do passo 3 (parecer 7.5.50, sem [B]; falta Windows e medida de custo/ganho); os dois passos anteriores de 7.5-D2 mantêm o parecer `aprovado` (anel de 64 pacotes, 7.5.36; muitos reports por pacote com as correções B7 a B10, 7.5.43); deixas fechadas em 7.5.44; **falta o Windows** (três braços no Ocarina, FE contra a âncora); 7.5-B11 é item aberto à parte | 7.5, 7.5.15, 7.5.17, 7.5.18, 7.5.19, 7.5.20, 7.5.22, 7.5.23, 7.5.24, 7.5.25, 7.5.26, 7.5.27 (rascunho), 7.5.28 (parecer: [B] 7.5-B4 a B6 no passo 2), 7.5.29 (**passo 1, `desenho fechado`**: anel de 64 pacotes), 7.5.30 e 7.5.31 (delta e parecer, sem [B]), 7.5.32 (**passo 2, `desenho fechado`**: muitos reports por pacote; entra depois do passo 1), 7.5.33 (**relato do passo 1**, `7a2499b..f976522`: `aprovado` em 7.5.36, falta Windows), 7.5.34 (**relato do passo 2**, `2261a3f..3af9926`: `bloqueado` em 7.5.36, B7/B8); 7.5.35 (conferência do planejador e pontos para a revisão do diff dos dois passos); 7.5.36 (parecer: **passo 1 `aprovado`**, passo 2 `bloqueado` por 7.5-B7 e 7.5-B8); 7.5.37 (delta pedido ao codador); 7.5.39 (exame de rotina: [B] 7.5-B9, B10 e B11); 7.5.40 e 7.5.41 (delta B8/B9/B10 `aprovado` no desenho; implementação pendente; B11 independente); 7.5.41 (delta aprovado, sem [B]); 7.5.42 (**fechamento das correções do passo 2**: B7 a B10), 7.5.38 (**relato das correções**, `85b827e..d789fb1`: `entregue`, volta ao revisor como delta de B7 a B10); 7.5.38 (relato das correções B7 a B10: `entregue`, vai ao revisor como delta); 7.5.43 (parecer do delta: passo 2 `aprovado`, sem [B]; deixas 7.5-D14 a D17); 7.5.45 (**medida no Ocarina com o S13c**: o jogo zera o contador a cada report e cada `Reset` sela um pacote, 12 a 27 mil por segundo; rascunho do passo 3), 7.5.46 (parecer do desenho: B12; D18 a D21; volta só o delta de B12), 7.5.47 (**passo 3, `desenho fechado`**: a zeragem ocupa uma posição do pacote; D18 a D21 incorporadas; aprovado no delta), 7.5.48 (delta aprovado; B12 fechado no desenho), 7.5.49 (**relato do passo 3**: a zeragem ocupa uma posição do pacote), 7.5.50 (parecer do diff do passo 3: aprovado; D22/D23), 7.5.51 (fechamento das deixas e rodada pedida), 7.5.52 (**rodada do Windows do passo 3**: ~300 pacotes/s no lugar de 12 a 27 mil; o limite passa ao span `resolve`; A/B do FE devido antes do `main`) |
| 7.6 | um escritor por gerenciador | `encerrado`; virou a regra **W1** (`AGENTS.md` 4) | 7.6 |
| 7.7 | downloads lidos sem invalidar memória não coerente | `encerrado`; validado no Windows; o ramo não coerente nunca rodou em jogo | 7.7, 7.7.4, 7.7.11 |
| 7.8 | dono do `Composite` | `aberto`; o diagnóstico do passo 1 está no código e deu zero no FE e no Bananza; mudar o dono não tem desenho | 7.8, 7.8.3 |
| 7.9 | binding de storage nativo, janelas, alcance, CQ2 e M17 | CQ2 e M17 fases 1/2 `aprovado`; 7.9-B9 fechado na árvore integrada (7.9.57), falta Windows/custo; janelas de 8 MiB mantêm a mitigação; 7.9-B6 continua crítico separado; **fase 2 de M17 no Windows: a primeira carga com o cache do driver frio para ~27 s por compute (7.9.57); com o cache quente o Ocarina carrega e chega à cena (7.9.58); a correção das leituras de slot não mapeado está `aprovado` (7.9.62; build MSVC feito, conferência no Ocarina dispensada pelo usuário neste marco); imagem certa pelo relato do usuário, fora a sombra que pisca (`native-shader-gaps.md` S16.56)** | 7.9.22, 7.9.33–7.9.34, 7.9.53–7.9.57 |
| 7.9-B6 | escrita global em descritor classificado só lido | `bloqueado`; crítico preexistente independente do alcance escrito aprovado; com planejador para encaminhamento prioritário | 7.9.33 |
| 7.10 | imagem recriada a cada mudança de tamanho, com upload da memória do jogo | **passos 1 e 2 `aprovado`** (7.10.14; 7.10.21 com 7.10-B7 fechado em 7.10.27); mitigação `contained_images=discard` no código, sem alarme no Ocarina e no FE. Medido: descarta 45 a 93 imagens/s e tira o envio dos alvos novos, mas a pressão de memória no teto de 7 GiB continua (7.10.22). Falta: par do FE com a âncora antes do `main`; passo 3c (deleção barata). O que trava o Ocarina passou a 7.11. Requisito: servir a placa de 8 GB (7.10.4). **Próximo:** envio pulado quando a cópia de um alias cobre a imagem nova (forks, 7.10.28), sem desenho ainda; o pingue-pongue do descarte existe e não custa (7.10.30); o custo andando é criar e enviar a sombra de resolução dinâmica, e o relógio de GPU dos títulos nativos comanda essa criação (7.10.31; medido em 7.10.32: `Normal` dá +24% andando); a memória cresce até o teto ao andar (7.10.32); a rodada dos diagnósticos decide P-2 (cópia que cobre), P-3 (S13d) e P-4 (7.10.33); ordem em `perf-ledger.md`, "Plano do quadro andando". **CQ1** (alarme de faixa descartada sem trava e sem conferir duas vezes): desenho `aprovado` no delta 7.10.36; 7.10-B8/B9 fechados; implementação depois do mapa do CQ4 | 7.10.1 a 7.10.36 |
| 7.11 | ASTC: textura pequena e envio rápido | passo 1 `aprovado`; B4 fechado em 7.11.17, B1/B2/B3 fechados. Build e Ocarina com a correção rodaram em `e96dfaa` (7.10.30); custo do staging adiado, FE `Bc3`, imagem e `Bc1` continuam pendentes. D6 preservada; D7 adiada em 7.11.15 | 7.11.12 a 7.11.17; 7.10.30 |

### 7.1 Possível bug latente: escrita segurada contra download assíncrono pendente

**Sequência em questão:** a CPU escreve → o aviso aos caches fica segurado → o pop do download antigo grava a
memória do jogo por cima → o aviso é aplicado → o upload lê os bytes antigos.

**O que abri (cada item com `arquivo:linha`):**

| | Afirmação | Onde está |
| --- | --- | --- |
| a | A escrita da CPU vai para a memória do jogo **na hora** e o aviso aos caches fica **segurado**. `GetPointerImpl` chama `HandleRasterizerWrite` e só então devolve o ponteiro (`core/memory.cpp:587-590`), e o `memcpy` vem depois (`:649-653`). `HandleRasterizerWrite` pergunta ao rasterizador (`:751-755`) e, se ele segura (`true`), só registra o aviso em `gpu_dirty_managers[core].Collect` (`:765`, `core/gpu_dirty_memory_manager.h:26-48`). `OnCPUWrite` devolve `true` para página com dados da GPU **sem chamar `WriteMemory`** (`buffer_cache.h:169-174`). O aviso só chega aos caches em `InvalidateGPUCache` (`gpu.cpp:123-163`, `Gather` em `core/gpu_dirty_memory_manager.h:56-82`, aplicação em `vk_rasterizer.cpp:958-992`), chamado no início de cada lista (`gpu_thread.cpp:100-106`; no split, adiado para a trás, `:79`), no fim de cada `SignalFence` (`fence_manager.h:139`) e no `OnCPURead` (`gpu.cpp:266`). O próprio comentário diz "by default at the next fence" (`gpu_thread.cpp:101-102`) | verificado |
| b | No Vulkan a thread de fences publica downloads **de forma assíncrona**: `HAS_ASYNC_CHECK = true` (`vk_fence_manager.h:49`) cria `fence_thread` (`fence_manager.h:184-187`), que espera a fence do host e chama `PopAsyncFlushes` (`:241-263`), sob `buffer_cache.mutex` (`:286-293`). Sem a thread assíncrona o pop viria de `TryReleasePendingFences`, que só roda `if constexpr (!can_async_check)` (`:115-117,157-158`). O pop (`buffer_cache.h:703-730`) grava na memória do jogo, com `WriteBlockUnsafe`, **as partes da cópia que ainda estão em `async_downloads`** (`:719-722`) e depois as subtrai dali e de `gpu_modified_ranges` (`:723-725`). As faixas entram em `async_downloads` no commit da fence (`:682`, de `CommitAsyncFlushes`, `fence_manager.h:118`) | verificado |
| c | **Nada retira a faixa de `async_downloads` antes de a escrita segurada ser aplicada.** O único código que remove faixas é `ClearDownload` (`buffer_cache.h:210-216`), chamado em `WriteMemory` (`:134`), `DMACopy` (`:231`), `DMAClear` (`:295`), `ObtainCPUBuffer(DiscardWrite)` (`:337`), `InlineMemoryImplementation` (`:2107`) e `DownloadBufferMemory` (`:2159`); `async_downloads` só é tocado em `:211,682,719,723`. O ramo "segurar" de `OnCPUWrite` (`:169-174`) não chama nenhum deles | verificado |
| d | Quando o aviso é aplicado, `CachedWriteMemory` **lê a memória do jogo e sobe para o host**: com dados da GPU na região, `ReadBlockUnsafe` do guest (`buffer_cache.h:153-154`) e `InlineMemoryImplementation` (`:156`, `:2105-2128`: `ClearDownload`, subtração, upload dos bytes); sem dados da GPU (o pop já subtraiu a faixa, `:723-725`), `WriteMemory` (`:149`), que marca a página como modificada pela CPU, e o upload seguinte (`SynchronizeBuffer`, `:1993-2000`) copia o guest. Nos dois caminhos os bytes vêm do guest **depois do pop** | verificado |
| e | O que já protege algo parecido: `OnCPURead` aplica as escritas seguradas **antes** de baixar (`gpu.cpp:263-268`, comentário "from PokeDinner"). Isso cobre o download **síncrono** pedido pela leitura da CPU (`FlushRegion`, `vk_rasterizer.cpp:841-860`) e não o pop assíncrono da thread de fences. Os outros chamadores de `FlushRegion` (por exemplo `SafeRead`, `memory_manager.cpp:417,426`, e `ReadNativeSemaphoreWord`, `puller.cpp:39`) não aplicam as escritas seguradas antes: hipótese, não abri todos | verificado para o `OnCPURead`; hipótese para os outros |

**Conclusão: a sequência é possível neste fork**, por três seções críticas separadas, nenhuma cobrindo as
outras: a decisão de segurar (`buffer_cache.mutex`, `vk_rasterizer.cpp:997-1003`), o `memcpy` no guest (sem
trava) e o pop (`buffer_cache.mutex` na thread de fences) contra a aplicação (`buffer_cache.mutex` na
thread da GPU ou da trás, `vk_rasterizer.cpp:972-981`). **Condições para ela acontecer:**

1. A escrita cai numa página que o rastreio diz ter dados da GPU (`buffer_cache.h:169-174`), para ser segurada.
2. **Os mesmos bytes** estão num download pendente: a GPU os escreveu por `MarkWrittenBuffer`, que enfileirou
   o download (`:1735-1737`), e uma fence os commitou (`:682`) sem que o pop tenha rodado. Em canais de
   **Switch 2** (`UsesNativeTiling`) só entra no download o que está em `cpu_read_ranges`, isto é, o que a CPU
   já leu antes (`buffer_cache_base.h:546-562`, `NoteCpuRead`, `buffer_cache.h:733-743`); nos outros canais,
   toda faixa escrita pela GPU entra (`buffer_cache_base.h:554-558`), então a exposição é maior fora do Switch 2.
3. **Ordem:** o `memcpy` no guest vem **antes** do pop, e o pop vem **antes** da próxima `InvalidateGPUCache`.
   Se o pop vier antes do `memcpy`, nada se perde; se a aplicação vier antes do pop, o
   `ClearDownload` de `InlineMemoryImplementation` (`:2107`) tira a faixa de `async_downloads` e o pop a pula.
4. A interseção (escrita ∩ faixa do download) decide quais bytes se perdem: só ela.

**Efeito:** os bytes novos da CPU somem da memória do jogo e do buffer do host; o jogo lê o valor antigo.

**Grau de certeza:** a ausência de proteção é **verificada no código** (a, b, c, d); a **probabilidade** de a
janela abrir depende de tempo (latência da fence do host contra o intervalo até a próxima lista ou fence) e
**não foi medida nem reproduzida**; o modelo do harness reproduz a sequência quando o roteiro a força
(`held_write_vs_pending_download`). Registro como **possível bug latente**; nenhuma mudança de código foi feita.

**Direção, como pendência do T4 (sem correção agora):** (1) o pop respeita os avisos segurados ainda não
aplicados (o caso `held_write_vs_pending_download_protected` do harness); ou (2) as escritas seguradas são
aplicadas antes do pop. A declaração da seção 2.2 de cada uma está em `docs/gpu-produced-data-plan.md`, seção 12.

### 7.2 Segunda hipótese: avisos segurados em granularidade de 64 bytes

O `Gather` entrega as faixas em blocos de 64 bytes alinhados (`core/gpu_dirty_memory_manager.h:66-79`,
`align_bits = 6`, `:94-96`; `BuildTransform` arredonda para fora, `:113-121`), e a aplicação copia o trecho
arredondado do guest (`buffer_cache.h:153-156`, `InlineMemoryImplementation`, que também subtrai o trecho
inteiro de `gpu_modified_ranges`, `:2107-2108`). **Hipótese (lida, não executada):** bytes vizinhos da GPU,
dentro do mesmo bloco de 64 bytes que a escrita da CPU e ainda não baixados, seriam cobertos pelos bytes
antigos do guest. **Modelada no harness (T3, item 4):** `held_write_block_clobbers_gpu_bytes` reproduz a perda
com avisos em blocos de 64 bytes (falha com `WordMismatch` em todas as rodadas) e `held_write_block_exact_notices`
(avisos exatos) passa; **problema separado da janela do pop** (7.1), sem download no roteiro. No emulador
continua sendo caminho plausível por leitura, sem ocorrência nem frequência medidas; o build de diagnóstico
(`docs/list-diag-design.md`, 5) conta os bytes da GPU cobertos por bloco aplicado. Em Switch 2 só se baixa o que a
CPU leu (`buffer_cache_base.h:541-562`), então os vizinhos que a CPU nunca leu **só existem no host**: o upload do
bloco os troca pelos bytes antigos do guest e a subtração em `gpu_modified_ranges` impede que alguma coisa os
devolva.

### 7.3 Chamadores de `InvalidateGPUCache` e `Gather`: exclusão entre `Gather` do mesmo gerenciador

Pedido pela revisão do desenho do T3 (`docs/list-diag-design.md`, 3.3). **Fato do código (verificado):** o `guard`
do `GPUDirtyMemoryManager::Gather` protege só a troca dos buffers (`core/gpu_dirty_memory_manager.h:59-64`); a
iteração e o `clear()` do `front_buffer` ficam **fora** dele (`:66-81`). Dois `Gather` concorrentes no mesmo
gerenciador seriam uma corrida sobre o `front_buffer`, **preexistente** e independente do livro-razão do T3. O
único chamador de `System::GatherGPUDirtyMemory` é `gpu.cpp:134`, dentro de `InvalidateGPUCache`
(`grep` em `src/`); o único chamador de `OnCachedWrites` é `gpu.cpp:162`.

| # | Chamador | Thread com split | Thread sem split | Como confirmei |
| --- | --- | --- | --- | --- |
| 1 | `gpu_thread.cpp:79`, `Defer(InvalidateGPUCache)` no `SubmitList` | trás | (item 2) | lido |
| 2 | `gpu_thread.cpp:106` | n/a | thread única | lido |
| 3 | `gpu_thread.cpp:82`, `Defer(TickWork)` (a leitura do planejador dizia `:81`), que roda os pedidos síncronos (`gpu.cpp:197-208`), entre eles o do `OnCPURead` (`gpu.cpp:264-266`: `InvalidateGPUCache` e `FlushRegion`) | trás | `gpu_thread.cpp:109`, thread única | lido |
| 4 | `TickWork` no fim de `PrepareDraw` (`vk_rasterizer.cpp:348`) e de `DrawTexture` (`:505`) | thread que prepara os draws (trás) | única | lido o trecho; que a frente não chama o rasterizador sem `Drain` é do plano (`docs/architecture-plan.md`, 3.3), não reaberto |
| 5 | `fence_manager.h:139`, fim de `SignalFence`: roda na thread de **quem chama** `SignalFence`. Chamadores: `SignalSyncPoint` por `puller.cpp:133-138` (`OnBack`) e `maxwell_3d.cpp:682`; `SignalReference` por `puller.cpp:317` (`OnBack`); `WaitPendingFences` e `FlushCoalesced` por `ReleaseFences` via `OnBack` (`puller.cpp:131`), `OnCommandListEnd` (`dma_pusher.cpp:45-52`, `Defer`) e `OnGpuThreadIdle` (`gpu_thread.cpp:58`, `Defer`); `SignalFenceCoalesced` adiado (`kepler_compute.cpp:171`, `query_cache.h:296`) só com fences adiadas | trás | única | lido. `query_cache.h:586` (`RequestGuestHostSync` chama `ReleaseFences`): thread de quem chama o query cache; **não abri o chamador** |
| 6a | **Frente, depois de `Drain`:** `dma_pusher.cpp:176-183`, `Drain` e `rasterizer->SignalFence` (só com "Sync Memory Operations") | **frente** | n/a | lido (a leitura do planejador já a tinha) |
| 6b | **Frente, depois de `DrainBack`:** `puller.cpp:225` (`ReleaseFences(true)`), `:252`, `:259`, `:264` (`ReleaseFences()`, cujo padrão é `force = true`, `rasterizer_interface.h:104`), depois do `DrainBack` de `:186`; e `:291`, depois do de `:285`. `ReleaseFences` chama `WaitPendingFences(force)` (`vk_rasterizer.cpp:1113-1114`), que com `force` faz `SignalFence` (`fence_manager.h:148-172`) e portanto `InvalidateGPUCache` **na frente** | **frente** | n/a | lido. **Estes cinco não estavam na leitura do planejador** |
| 7 | `puller.cpp:339` (`MemOpB`, `OnBack`) e `maxwell_3d.cpp:435` (`invalidate_texture_data_cache`, método do engine) | trás | única | lido o ponto de chamada; que o método do engine roda na trás (inclusive com as macros na frente, que mandam as escritas por `MacroWrite`, `gpu_split.h`) é **hipótese** |
| 8 | **Thread de fences (`ReleaseThreadFunc`, `fence_manager.h:241-272`)** | **não chama** | n/a | lido: espera a fence, `PopAsyncFlushes` e executa as operações guardadas; nenhum chamador de `SignalFence` acima passa `InvalidateGPUCache` como operação (as que vi: `IncrementHost`, `[]{}`, a do bit de sync, a de espera de `WaitPendingFences`, escritas de query e de release de QMD) |
| 9 | Threads da CPU do jogo e de HLE | não chamam | n/a | lido: `OnCPURead` só enfileira (`RequestSyncOperation`, `TickGPU`, `WaitForSyncOperation`, `gpu.cpp:261-270`) |

**Por que a exclusão vale nos caminhos lidos, e por que só por convenção:**

- **Com split**, a trás só executa o ring, e as chamadas diretas da frente (6a, 6b) vêm depois de um `Drain`. O
  `Drain` volta quando `consumed == write_position` (`gpu_split.cpp:243-268`), e a trás grava `consumed` com
  `seq_cst` **depois** de executar as entradas (`StoreConsumed`, `:211-218`, chamado de `:430` e `:434`); a frente
  não envia nada entre o `Drain` e a chamada. O comentário de `puller.cpp:178-181` diz isso: "From here on the
  back is idle, and the front may use the rasterizer until it sends more". Logo, o `InvalidateGPUCache` da frente
  e o da trás **não se sobrepõem**. **Sem split**, é uma thread só.
- **Nada impõe isso por trava.** É uma convenção do `Drain`; o `Gather` não a verifica. O `static thread_local`
  de `gpu.cpp:129` e o comentário "Per thread: fences can also apply them" mostram que **mais de uma thread**
  chama, não que sejam concorrentes.
- **Não abri:** `GpuSplit::MaybeStart` e `Stop` (a transição do split no meio da sessão), o chamador de
  `query_cache.h:586`, quem chama `PrepareDraw` e `DrawTexture`, e o dispatch de `maxwell_3d.cpp:435`. Se algum
  deles violasse a exclusão, seria uma **possível falha preexistente** (corrida sobre o `front_buffer`), registrada
  aqui e separada do livro-razão.
- **Conclusão (leitura, não execução):** nenhuma violação encontrada nos caminhos lidos. Vira **precondição P0**
  do protocolo do T3 (`docs/list-diag-design.md`, 3.3: um `Gather` por vez por gerenciador, aplicações na ordem
  das retiradas). O diagnóstico **não** a corrige nem a esconde: conta `gather_overlapped` (`gather_active` não
  nulo na entrada) e `apply_out_of_order`, e trata como ambíguos os lotes até ali.

### 7.4 Bug preexistente: um `Collect` que cruza o limite de 2 KiB perde bytes (verificado em GCC)

Achado do desenho do T3a.1 (`docs/list-diag-design.md` 3.7.1) e confirmado pelo planejador com um programa pequeno
contra o `gpu_dirty_memory_manager.h` real (stub de página do harness, `g++ -std=c++20`).

- **Código (verificado).** A transformação cobre 2 KiB, com uma máscara `u32` de blocos de 64 B (`page_bits =
  DEVICE_PAGEBITS - 1`, `align_bits = 6`, `gpu_dirty_memory_manager.h:181-186`). `BuildTransform` calcula
  `top_bit = (minor + size + 63) >> 6` (`:204-212`), sem cortar no fim da transformação. Se a escrita passa de 2 KiB,
  `top_bit > 32` e `CreateMask` desloca por `32 - top_bit`, que dá a volta em `size_t` (`:195-202`): comportamento
  indefinido.
- **Medido (planejador, GCC 13, x86-64, `-O2`):**

  | `Collect` | O `Gather` devolve |
  | --- | --- |
  | `[0x10000,+4096)` | `[0x10000,+2048)`: **a segunda metade some** |
  | `[0x10400,+2048)` | **nada** |
  | `[0x107c0,+128)` | **nada** |
  | `[0x10000,+3000)` | `[0x10000,+960)` |
  | `[0x10000,+2048)` e `[0x10040,+64)` | certos |

  Com `-fsanitize=undefined`: `gpu_dirty_memory_manager.h:197: shift exponent 18446744073709551584 is too large for
  32-bit type 'unsigned int'`.
- **Quem chega lá (verificado).** `HandleRasterizerWrite` (`core/memory.cpp:704`) recebe pedaços de `WalkBlock`, de
  até uma página de 4 KiB: `WriteBlock` (`:322`, `:337`, escritas de HLE e kernel), `ZeroBlock` e
  `StoreDataCache`/`FlushDataCache` (`:384`, `:393`, a limpeza de cache que o jogo faz antes de entregar memória
  à GPU). Uma escrita `Write<T>` desalinhada que cruze `0x800` também chega (até 16 B, rara).
- **Efeito (hipótese).** A escrita segurada nunca chega ao `Gather`. A GPU continua com os bytes velhos daquela
  parte da página até outro aviso cobri-la: incoerência silenciosa, em qualquer jogo. **No MSVC** o resultado é
  outro comportamento indefinido; o deslocamento de hardware em x86 usa os 5 bits baixos e daria o mesmo padrão,
  mas isso não foi conferido no binário. Não se sabe com que frequência acontece no FE ou no Bananza.
- **Origem:** o gerenciador veio do yuzu; não foi introduzido por este fork (**hipótese**, histórico não aberto).
- **Interação com o diagnóstico:** o aviso é registrado com o tamanho inteiro, mas a aplicação só cobre parte. O
  registro fica pendente e expira, ou aparece como `apply_partial`. Parte de `notice_expired` pode vir daqui
  (**hipótese**).
- **O que é garantido:** o comportamento indefinido, não o resultado. A tabela acima é o que o GCC produziu e não
  vale como previsão para o MSVC (revisão).
- **Plano:** item D1 (`docs/history/planner-2026-11.md`, Anexo A, 7.1): contar as ocorrências no `BackStats`; recortar dentro do
  `CollectT`, nas duas variantes, com a correção ligada por padrão; uma chave temporária só para o A/B.

### 7.4.1 D1: desenho da correção e da contagem (sem código)

**Estado: implementado em `dee6963`; A/B feito (resultado abaixo); chave removida em `7addd24`** (o revisor vê o diff antes de o usuário compilar). O texto
abaixo é o desenho; os três ajustes do revisor (marcados **AJUSTE**) já estão incorporados. Números de linha: os de `72e41f1`.

**Recorte, dentro de `CollectT` (`core/gpu_dirty_memory_manager.h:60-85`), nas duas variantes.** O corpo atual
(`:65-84`: `BuildTransform` e o laço de CAS) vira `CollectOne<Diag, Hooks>(address, size)`, sem mudança alguma (mesmas
ordens). `CollectT` passa a ser:

```
size == 0:  retorna SEMPRE, antes de tudo (sem ler a chave, sem máscara)                  // AJUSTE 1
size <= page_size - (address & page_mask):  CollectOne(address, size)   // o caminho de hoje, sem laço e sem ler a chave // AJUSTE 2
senão, chave desligada:  CollectOne(address, size)   // o código de hoje, com comportamento indefinido: só referência experimental
senão:  repete  n = min(size, page_size - (address & page_mask));  CollectOne(address, n);  address += n;  size -= n;
        entre dois pedaços: Hooks::At("c.between_pieces")
```

- 2048 é `page_size` (`:182`, `1 << page_bits`); a conta usa a constante, não o literal. Cada pedaço cabe numa
  transformação (`top_bit <= 32`), então `CreateMask` (`:195-202`) nunca recebe deslocamento negativo.
- A chave é lida **só** quando a faixa cruza 2 KiB: o caso comum (cabe) não paga nem uma carga. Com a chave em 0 o
  tamanho zero também segue o código de hoje (a saída idêntica do teste).
- As ordens de memória de cada pedaço são as da variante (`CollectOne` as calcula como hoje). Nenhuma trava nova: o
  laço chama `CollectOne` em sequência, cada chamada com o seu `guard`/CAS próprio.
- O hook de teste `Hooks::At` ganha um ponto `c.between_pieces` entre dois pedaços (vazio em produção), para o teste
  determinístico.

**A chave, lida uma vez, num header de `core/`.** Em `gpu_dirty_memory_manager.h`, antes da classe, no estilo de
`g_parts` (`video_core/list_diag.h`):

```
inline std::atomic<u8> g_dirty_split_2k{ParseSplitKey(std::getenv("EDEN_DIRTY_SPLIT_2K"))};  // 0 só se o texto for "0"
inline bool DirtySplit2K() { return g_dirty_split_2k.load(std::memory_order_relaxed) != 0; }
```

`ParseSplitKey` é `constexpr`-amigável: ausente ou qualquer valor diferente de `"0"` → 1. É inicializada na carga do
programa (uma vez), e a leitura é uma carga relaxada, só no caminho que cruza. **O teste a liga e desliga** com
`g_dirty_split_2k.store(1/0)` com o sistema parado (como os testes fazem com `g_parts`); o harness não precisa
de variável de ambiente. **Comentário no código e neste doc: a chave é TEMPORÁRIA, existe só para o A/B do usuário
e será apagada depois dele (o comportamento correto fica fixo); não é uma opção permanente.**

**Com `EDEN_LIST_DIAG` ligado.** `CollectObserved` (`protocol.h:99-`) chama `CollectT<true>` entre as leituras `s`
e `s2`; o laço fica **dentro** dessa chamada, então todos os pedaços ficam entre `s` e `s2`, com as mesmas ordens
`seq_cst`. A suficiência de `s == d && s2 == s` vale para **cada** pedaço pelo argumento da 3.7.3 (caminho efetivo
`A_p` de cada pedaço, antes de `s2` na ordem do programa): sem incremento de `lot_started` entre `s` e `s2`, nenhuma
retirada começou entre os dois, e todos os pedaços são do lote `d + 1`. Um `Gather` que comece **entre** os pedaços
incrementa `lot_started` antes de retirar e, como o incremento precede a retirada e ela precede o segundo pedaço
ou o segue, `s2 != s`: o aviso sai **ambíguo**, com `hi = s2 + 1` (3.7.3, passo 3). **Um aviso dividido entre
lotes nunca recebe um lote só**: só o caso inequívoco atribui `d + 1`. O registro é um só (o aviso inteiro, com o
tamanho original); o que a aplicação cobre de cada lote é decidido pelo `exact`/`Suspect` como hoje.

**Contagem (só com `EDEN_BACK_THREAD_STATS=1`).** Sem as estatísticas **nenhum contador é atualizado**. O que o fonte não
elimina: a checagem de `BackStats::Enabled()` (uma carga e um desvio) e a passagem de `Src` a `HandleRasterizerWrite`; o custo
disso depende do código gerado e **não foi medido nem conferido no binário**.

1. *Pedaços que cruzam 2 KiB.* Em `core/memory.cpp`, no lambda de `HandleRasterizerWrite`, **imediatamente antes** da
   chamada `CollectNotice` (`:768`), dentro de `if (BackStats::Enabled())`:
   `if (GPUDirtyMemoryManager::CrossesTransform(address, size)) {   // size > page_size - (address & page_mask), a mesma função de CollectT Add(shared.dirty_cross_calls, 1); Add(shared.dirty_cross_bytes, size);
   Add(shared.dirty_cross_by_source[src], 1); }`. Só passam por ali os pedaços **segurados** (o lambda retorna antes
   se `OnCPUWrite` não segura, `:752-755`); é o conjunto que o `Collect` vê. Também `dirty_held_calls` (o denominador).
   **Fonte:** `HandleRasterizerWrite(v_address, size, src = Src::Other)` ganha um parâmetro `enum class Src : u8`,
   constante em cada chamador (`WriteBlockImpl` `:322` = `WriteBlock`; `ZeroBlock` `:337`; `StoreDataCache` `:384` e
   `FlushDataCache` `:393` = `CacheOp`; `Write<T>` `:652`; `WriteExclusive*` `:665`, `:679` = `Exclusive`). O parâmetro
   só é lido dentro do `if (Enabled())`: o compilador o dobra, sem custo fora das estatísticas (a conferir no binário).
2. *`InvalidateGPUCache`.* Em `video_core/gpu.cpp`, no `Impl::InvalidateGPUCache`: `invalidate_total` na entrada
   (`:124`, ao lado do `ScopedSharedTime`), `invalidate_empty` no `cached_writes.empty()` (`:147`), e `invalidate_data`
   logo depois da junção, antes de `OnCachedWrites` (o contador `held_writes.batches` já existe, `vk_rasterizer.cpp:959`,
   e deve bater com `invalidate_data`: serve de conferência). Todos atrás de `BackStats::Enabled()`.
3. *Estrutura.* `struct Shared` (`back_thread_stats.h:168-240`) ganha: `dirty_held_calls`, `dirty_cross_calls`,
   `dirty_cross_bytes`, `dirty_cross_by_source[6]`, `invalidate_total`, `invalidate_empty`, `invalidate_data`, todos
   `std::atomic<u64>` com `Add` relaxado como os vizinhos. (Linha compartilhada entre os seis núcleos: aceitável porque
   só existe com as estatísticas ligadas, que já pagam isso nos `cpu_write_*`.)

**Linha do Report** (`back_thread_stats.cpp`, depois de "Guest CPU writes to cached pages", `:335`):

```
Dirty 2 KiB crossings (EDEN_DIRTY_SPLIT_2K={on|off}): held pieces {held:.0f}/s, crossing 2 KiB {n:.1f}/s ({b:.0f} B/s,
{pct:.2f}% of held); by source: Write<T> {a:.1f}/s, WriteBlock {b:.1f}/s, ZeroBlock {c:.1f}/s, cache op {d:.1f}/s,
exclusive {e:.1f}/s; InvalidateGPUCache {t:.0f}/s: empty {z:.0f}/s, with data {w:.0f}/s
```

`on|off` vem de `DirtySplit2K()`. O texto "temporary switch, removed after the A/B" entra no `LOG_INFO` quando a chave está
em `off`, para um log antigo não ser lido como configuração permanente.

**Testes** (`tools/list-diag-harness/`, header real, variantes `<false>` e `<true>`, builds `-O2`, TSan e
ASan+UBSan **com zero erro de UBSan**: o `shift exponent` do 7.4 não pode aparecer com a chave ligada):

| # | Teste | Confere |
| --- | --- | --- |
| 1 | Faixa exata de 2 KiB (`[0x10000,+2048)`, `[0x10800,+2048)`) | um pedaço; devolve a faixa inteira |
| 2 | Página inteira de 4 KiB (`[0x10000,+4096)`) | dois pedaços; `Gather` devolve `[0x10000,+4096)` (pode vir em duas faixas contíguas) |
| 3 | Início desalinhado (`[0x10033,+3000)`, `[0x107ff,+2)`) | cobre todo byte, arredondado a 64 B |
| 4 | Cruzamento curto `[0x107c0,+128)` | duas faixas de 64 B: `[0x107c0,+64)` e `[0x10800,+64)` |
| 5 | Tamanho zero não muda nada | **AJUSTE 3:** com a chave ligada e desligada, nas duas variantes, `Gather` vazio e sem UB |
| 6 | Os casos da tabela do 7.4 | `[0x10000,+4096)`, `[0x10400,+2048)`, `[0x107c0,+128)`, `[0x10000,+3000)`, `[0x10000,+2048)`+`[0x10040,+64)`: faixas inteiras, arredondadas a 64 B |
| 7 | Equivalência aleatória | para `(endereço, tamanho)` dentro de uma página de 4 KiB, a união do `Gather` cobre **todo byte escrito** e não passa do arredondamento de 64 B; nas duas variantes |
| 8 | Equivalência com o legado | **AJUSTE 3:** com a chave em 0, saída idêntica à do legado (`list_diag_legacy_manager.h`) **só** em entradas válidas, que não cruzam 2 KiB. A tabela do 7.4 com a chave em 0 **não é teste** (comportamento indefinido, sem saída garantida); a correção é validada contra a união esperada, arredondada a 64 B, com UBSan limpo |
| 9 | Determinístico: `Gather` entre os dois pedaços de um aviso, diagnóstico ligado | parada em `c.between_pieces`; o `Gather` retira; o aviso sai **ambíguo**, nenhum dos dois lotes o afirma (`blk_affirmed = 0`), os dois pedaços aparecem em lotes diferentes na saída do `Gather` |
| 10 | Pedaços sem `Gather` no meio | aviso inequívoco, os dois pedaços no lote `d + 1` |
| 11 | Chave lida uma vez | `DirtySplit2K()` só muda com `store` explícito do teste |

**Resultado dos harnesses (`dee6963`).** `tools/list-diag-harness/run.sh`, 32 casos de teste (8 novos, `[d1]`; os testes 5/8 já com o
AJUSTE 3): `-O2`, TSan e ASan+UBSan, cada um **All tests passed (77312 assertions in 32 test cases)**; o UBSan
(`-fno-sanitize-recover`) não acusa nada com a chave ligada. Sensibilidade: com o recorte forçado a desligado, 5 dos 8 casos
`[d1]` falham (7029 asserções). O harness dos contratos (`tools/gpu-contract-harness`) não inclui o gerenciador real e não foi
rodado de novo. **Não compilado aqui:** `core/memory.cpp` e `video_core/gpu.cpp` (faltam os cabeçalhos do ffmpeg); a
`back_thread_stats.cpp` só dá os erros de versão do `fmt` que o arquivo sem a mudança já dá.

**Conferência do planejador (`de5bc3d`).** Os três builds do harness foram reproduzidos na nuvem (GCC 13): os mesmos
77 312 asserções em 32 casos, sem falha nem erro de UBSan. A sensibilidade também: forçando o recorte a desligado
(edição temporária, revertida), 5 de 8 casos `[d1]` e 7 029 asserções falham. O diff foi lido.
`memory.cpp` e `gpu.cpp` continuam sem compilação na nuvem; o build do usuário no MSVC é o primeiro.

**Medição do A/B (decisão do planejador).** O custo é medido em **draws/s das estatísticas, ligadas nos dois braços**
(`EDEN_BACK_THREAD_STATS=1`), e não pelo FPS da barra do Eden. Motivos:
- É a única métrica que já foi validada: ruído de ~1% entre as rodadas iguais a e c (`docs/list-diag-design.md` 8.4).
- O FPS anda em degraus (30/24/22/20) e não resolve diferenças de 5%, que é o orçamento.
- O código das estatísticas, inclusive a contagem nova do D1, é o mesmo nos dois braços, e a mesma rodada dá a
  contagem dos cruzamentos. **Interpretação (correção do revisor):** o A/B mede o efeito de habilitar o D1 **nesta
  configuração instrumentada**, incluindo o trabalho de invalidação recuperado e as interações com a instrumentação. A
  frequência, a contenção e a divisão entre chamadas vazias e com dados podem mudar entre os braços, então o custo da
  instrumentação não se cancela necessariamente.

O que isso não mede: o custo absoluto e o efeito relativo sem as estatísticas. Isso fica declarado como limitação; não é preciso para
decidir o D1. Se a diferença ficar acima do ruído, o `other busy` e a linha `Invalidation batches` dizem se o custo
novo é aplicação de escritas que antes se perdiam.

Protocolo: FE no mesmo lugar das rodadas a–d (25 s depois de carregar o save, parado), quatro rodadas alternadas,
com `EDEN_DIRTY_SPLIT_2K=0` e sem ele, sem `EDEN_LIST_DIAG`. Bananza: duas rodadas, uma de cada, no mesmo ponto
depois de carregar o save.

**Resultado do A/B (medido pelo usuário, 2026-11-06; logs `2a` a `2d` do FE e `banana2a`/`banana2b`).** Build com o
D1, conferido pela linha `Dirty 2 KiB crossings` em todos os logs. A string de versão continua velha, como antes. A
chave em cada log foi lida da própria linha (`on` em 2a, 2c e banana2a; `off` em 2b, 2d e banana2b). Lugar e
configuração do protocolo acima: o FE parado no ponto de sempre, só `EDEN_BACK_THREAD_STATS=1`, sem diagnóstico.

| Rodada FE | Chave | draws/s (média, amostras com a trás ≥ 85%) | `other busy` |
| --- | --- | --- | --- |
| 2a | on | 78 996 (5, 40-56 s) | 15,2% |
| 2b | off | 79 412 (5, 41-57 s) | 15,2% |
| 2c | on | 78 981 (5, 42-58 s) | 15,1% |
| 2d | off | 78 612 (4, 43-55 s) | 15,2% |

- **Custo:** ligada 78 989, desligada 79 012: **−0,03%**. Nas repetições novas o ruído entre rodadas iguais foi de 0,02%
  (2a/2c) e de 1,0% (2b/2d), o que confirma a referência de ~1%. Não há custo mensurável nesta configuração.
- **Leitura dos contadores:** `dirty_cross_bytes` soma o tamanho **inteiro** dos avisos que cruzam, não só os bytes além
  da fronteira nem os que se perdiam. Os contadores do `InvalidateGPUCache` são lidos um por um no relatório, então
  `total = vazias + com dados` pode diferir um pouco numa janela, por chamadas que atravessam o instante da leitura; isso
  não é perda de chamadas.
- **Cruzamentos de 2 KiB segurados: zero** em todas as amostras dos seis logs, nos dois jogos, com ~1 milhão de
  pedaços segurados por segundo no FE e até ~2 milhões no Bananza. Nessas cenas, o bug não acontece. As escritas
  grandes (`WriteBlock`) em páginas da GPU devem ser escritas na hora pelo cache (`written`), e não seguradas
  (**hipótese**; o contador só vê as seguradas). O contador é confiável: o `with data` do `InvalidateGPUCache` é igual,
  amostra por amostra, aos lotes de `held_writes` que já existiam (`vk_rasterizer.cpp:959`), e `CrossesTransform` é a
  mesma função que o harness testa.
- **Bananza:** as duas rodadas não chegam a um trecho estável (o log acaba em ~52 s, ainda subindo), então não há
  custo comparável.
- **Taxa de `InvalidateGPUCache` sem diagnóstico (nova):** no FE estável, ~1 800 chamadas/s, ~77% vazias, ~400/s com
  dados. Com o diagnóstico (8.4 do `list-diag-design.md`), os totais da sessão davam ~1 240/s e 48% vazias, com os lotes
  de escritas em ~1 040/s. Os números não são do mesmo trecho, então só sugerem que o diagnóstico faz **menos**
  chamadas e **mais** chamadas com dados, a hipótese 2 da 3.7.8 (**hipótese**). A rodada do T3a.1 mede as duas coisas
  no mesmo log.

**Decisão:** a correção fica, ligada sempre: ela remove um comportamento indefinido, sem custo medido. A chave
`EDEN_DIRTY_SPLIT_2K` sai, como prometido. A contagem continua só nas estatísticas, para que outros jogos e cenas
possam mostrar cruzamentos. O D1 não explica nada medido até agora no FE ou no Bananza.

**Interação com o T3a.1 e o resto.** O D1 vem antes do T3a.1 (o bug contamina o que ele mede). A aplicação de um
aviso recortado cobre as duas metades, e o `apply_partial` que o bug produzia deve cair (hipótese). Uma queda de
desempenho no A/B seria custo de invalidações antes perdidas: investigar, não restaurar a perda.

### 7.5 Possível bug preexistente: o contador de oclusão é zerado a cada submissão

**Estado consolidado (2026-11-09): `aprovado`.** O que está no código é o de 7.5.17: a submissão só **pausa** a contagem
(`Scheduler::EndPendingOperations`), e o `SamplesStreamer` usa um ledger de segmentos por época (`query_cache/sample_segments.h`),
somado na GPU por `queries_segment_sum.comp` ou na CPU nos drivers sem redução. Parecer sem [B] em 7.5.18, com três desvios do
desenho aprovados um a um. O desenho fechado (7.5.15) compõe 7.5.7, 7.5.9, 7.5.11 e 7.5.13, que estão no registro junto com as
investigações e as revisões. Falta: triagem de valores e A/B (roteiro no fim de 7.5.17). Os bullets abaixo são a abertura do
achado e descrevem o código de antes do conserto.

- **Código (verificado).** `Scheduler::SubmitExecution` chama `EndPendingOperations` (`vk_scheduler.cpp:383-384`), que
  faz `query_cache->CounterReset(QueryType::ZPassPixelCount64)` (`:447-449`). Então qualquer submissão (`Flush`,
  `Finish`, as esperas que os downloads fazem) zera o contador de amostras que passaram no teste de profundidade, no
  meio de uma query que o jogo abriu.
- **Referência externa (relatada, não lida no código):** o Lichii do Frizti (release `frizti-v1`, zortos293#121 de
  Kajcsi, commits `e44ee5c` e `87203d5`) troca o zeramento por uma **pausa** e diz que isso acabou com flashes brancos de um
  frame no Ocarina of Time.
- **Efeito aqui (hipótese):** o resultado de uma query de oclusão depende de quantas submissões caíram dentro dela. Isso
  pode mudar a imagem ou a lógica do jogo de forma intermitente. Não foi medido no FE nem no Bananza.
- **Contrato:** é um contrato de query (`architecture-plan.md` 2.2): o valor que a GPU reportaria não pode depender
  de quando o emulador decide submeter. Candidato a item próprio, lido no código do Lichii e portado com A/B.
- **Para o diagnóstico:** o `blkcmp` faz um `Finish` por comparação, então numa rodada com ele há zeramentos a mais
  (`docs/list-diag-design.md` 3.8).
- **Precisão (revisão 7, verificado):** `ResetCounter` (`vk_query_cache.cpp:195-209`) pausa a query, abandona a atual e
  agenda o zeramento dos acumuladores. Toda submissão passa pelo reset; uma janela de contagem que atravesse a
  submissão pode perder acumulação. Isso não quer dizer que toda submissão interrompa uma query relevante.
- **O PR #121 do Lichii, pela leitura do revisor (a conferir pelo planejador quando o item começar):** são duas mudanças.
  (1) `CounterReset` vira `CounterClose` na submissão, preservando a contagem. (2) Um limite em `CloseCounter`: acima de
  `SamplesQueryBank::BANK_SIZE` slots, ele chama `ResetCounter` de novo. A (2) volta a descartar contagem por limite de
  recurso e não satisfaz o contrato numa query legítima longa. **Não portar o PR inteiro:** separar a preservação da
  contagem do controle de memória.
- **Testes do item:** reset → draws → submissão no meio → mais draws → report; o mesmo trabalho dividido em
  submissões diferentes dá o mesmo valor; query longa atravessando vários bancos; reset explícito do guest e retomada
  depois de uma pausa. O A/B visual e de desempenho complementa esses testes e não substitui a conferência do valor
  reportado.
- **Ordem:** item próprio, depois do resultado do T3a.2.

#### 7.5.15 Desenho fechado do 7.5, composição final (planejador, 2026-11-09)

O codador lê, nesta ordem e só isto: **7.5.7** (desenho fechado: 7.5.3 itens 1–6 com as escolhas de 7.5.5 e os requisitos de
7.5.6), **7.5.9** (amostras com `IsAFence` pelo caminho normal; Payload e reports finais na criação continuam cedo), **7.5.11 B2**
(variante adiada da coalescida: `uncommitted_operations` + `coalesced_pending`), **7.5.13** inteiro (seção de publicação sob
`cache_mutex`, `flags` atômicas, entrada apagada na publicação cedo; substitui o B1 de 7.5.11). 7.5.8 é o contraexemplo que os
testes cobrem. Pareceres: 7.5.6, 7.5.10, 7.5.12, 7.5.14 (aprovado). Deixas em aberto: as de 7.5.10 viraram requisitos em 7.5.7
item 2 e 7.5.13; a de 7.5.12 (acumulação) está em 7.5.13 item 1. Nenhuma outra.

**Classe:** contrato. **Validação:** a de 7.5.7 item 5 mais os testes de 7.5.9, 7.5.11 e 7.5.13; A/B FE e Bananza contra o pai.
**Ordem:** depois dos deltas S12.3 e MSVC-B1 (o `msvc-check` corrigido entra na verificação desta entrega).


#### 7.5.17 Segmentos integrados e verificação Vulkan na nuvem (codador, 2026-11-09)

**Estado:** implementação do mecanismo restante de 7.5.15 entregue para revisão; Windows/jogo/A-B pendentes.
Sincronização inicial em `e4195b1`; rebase sobre `a99d42c` (só documentos desde a sincronização). Não é a etapa de
contabilidade sem consumidor discutida em 7.5.16: o `SamplesStreamer` usa o ledger, spans, cursor, épocas,
slots de snapshot e protocolo de pressão testados. Classe contrato, pelo fechamento 7.5.15.

| Commit | Efeito |
| --- | --- |
| `8728875` | Corrige perda de notificação ao encerrar o fencing; helper `fence_shutdown.h` e regressão determinística. Achado ao executar o novo harness, explicado abaixo. |
| `03e78fa` | Publicação não reescreve `query.value` quando amend é zero: snapshots de amostras já são absolutos ao liberar o flag final. Evita inclusive a escrita `+= 0` concorrente com `SemiFlush`. Acumulação e decisão/escrita sob `cache_mutex` continuam como 7.5.13. |
| `f4f46c9` | Ledger de segmentos integrado, redução serial, orçamento e aposentadoria, caminho CPU especial, pausa na submissão, testes/harness e diagnóstico de valores. |
| `3599d2e` | A operação que conclui `WaitPendingFences(true)` é sempre adiada, mesmo com fence relaxada. Necessário para o consumidor CPU não voltar antes do Pop. |

**Mecanismo e caminhos afetados (verificado no código).** `query_cache/sample_segments.h` produz spans em ordem
lógica `(banco, geração, início, quantidade, offset)`, checkpoints com cursor e snapshot de época. Report fecha o
segmento antes da cauda posterior; WFI sela também trabalho sem report. Report vazio ocupa um pacote e conserva o
absoluto; reset abandona só a cauda sem consumidor e muda de época. Submissão em `Scheduler::EndPendingOperations`
apenas pausa. O `SamplesStreamer` não usa mais a corrente por `next_bank`, `ApplyBanksWideOp`, endpoint físico,
`amend_value` mutável ou os dois prefix scans. Os scans continuam no repositório, fora desse caminho.

O shader `queries_segment_sum.comp` soma serialmente pares de palavras de 32 bits, incluindo carry entre palavras,
com resultado u64 modular, sem exigir shaderInt64/subgrupos. Cada pacote tem buffer cru e snapshot próprio; carry é
reutilizado em ordem de gravação e resetado pela mudança de época. Dependências de leitura **e** escrita cercam
query-copy → redução → consumidor e o reuso. CPU lê exatamente os mesmos spans depois da conclusão, encadeia totais
por época, escreve o absoluto e só então libera `IsFinalValueSynced`. Snapshots antigos não recebem a cauda seguinte.

A produtora possui ledger/recursos; fencing possui a conclusão normal. No caminho CPU especial, a produtora pode
concluir a soma após `Finish`, serializada com Pop por `completion_mutex`; a confirmação GPU do pacote fica para
Pop, após também concluir o upload ao consumidor. Bancos têm endereços estáveis, geração conferida e referências
cuja última retirada usa release; o acquire de zero na reciclagem observa as leituras CPU terminadas. Query IDs
ficam no protocolo existente de registro/publicação/`UnregisterPending`; depois da publicação não retêm slots.
Nenhum dono/thread novo, nenhuma consulta na frente do split, nenhuma mudança no buffer cache ou tradutor nativo.

**Limites e esperas.** Mantidos **256 fatias por segmento / 8 pacotes em voo**, incluindo épocas anteriores,
reports vazios e espera de publicação CPU. Há **10 pools fixos de 256 queries** (capacidade física 2560), evitando
crescimento inclusive por resets que descartam caudas. Buffers privados GPU: oito pares de 2048 B crus + 8 B de
snapshot e um carry de 8 B: **16456 B úteis**, antes de alinhamento/alocação VMA. Metadados em voo limitados aos
pacotes e à cauda limitada; nenhuma tabela de épocas cresce com os resets. Falha de alocação/limite/geração vira
erro explícito; pressão nunca é reset lógico.

`PrepareCounter` roda em `PrepareDraw`, `DrawTexture` e `Clear` **antes** dos locks de caches. A pressão pausa/sela,
cria fence regular, cujo Commit enfileira Pop e uma operação de aposentadoria **depois** das publicações e do
`UnregisterPending`, submete, e espera essa operação já enfileirada. A versão conservadora espera o último pacote
do lote comprometido, liberando também os anteriores. Não espera callback futuro nem chama Flush de dentro de
SubmitExecution. Esgotar pools com slots descartados pode acrescentar `Finish` antes da próxima reserva. Mesmo
sem oclusão usada há preparação por draw elegível e a alocação fixa inicial; com reports há dispatch por checkpoint,
inclusive vazio, e pressão pode acrescentar submit/espera. Custo real ainda não medido.

**Qualcomm proprietário / ARM proprietário / Turnip.** Sem CopyQueryPoolResults/redução GPU: WFI submete/espera,
obtém o absoluto CPU e o sobe pelo `SyncValues` existente. O consumidor condicional sela o checkpoint antes da
consulta; nos três drivers, ambas as entradas do condicional recusam aceleração e seguem a leitura CPU sincronizada.
O execute-on desses drivers foi retirado; a concessão independente da Intel não mudou. Reports de amostras,
inclusive vazios, não são finais na criação e permanecem no fencing normal/adiado; Payload cedo permanece como
7.5.13. Precisão individual continua a da flag High vigente. **Não validado nesses três hardwares.**

**Diagnóstico de valores:** `EDEN_QUERY_SEGMENT_VALUES=0|1`, desligado por padrão e registrado em
`env-switches.md`; destino: retirar após o A/B do item. Com ele, cada checkpoint GPU copia seu snapshot para download
adiado, invalida a memória antes da leitura, loga época/posição/fatias/CPU/GPU/precisão e recusa divergência explícita.
Retém até oito refs de download; o pool de staging mantém seu próprio cache de alocações. Nos drivers especiais
loga somente CPU (`backend=cpu-only`), sem inventar medida GPU. Não acrescenta espera de GPU própria ao caminho
normal, mas acrescenta cópia, invalidação e logs: desligar na medição de custo. **As linhas do emulador ainda não
foram observadas num jogo**; o teste Vulkan abaixo executa o shader com entradas sintéticas.

**Compilação que desbloqueou 7.5.16.** Ferramentas/dependências reais extraídas localmente: README de
`tools/query-segments-harness`. O glslang e o spirv-val já existiam nas ferramentas locais; os headers Wayland/Xlib
faltantes são do mesmo tag Vulkan-Headers usado pelo projeto. Clang também foi disponibilizado localmente. Não se
substituíram APIs Vulkan/FFmpeg por stubs para compilar os arquivos de produção.
`cloud_compile.sh` gerou os headers de shaders reais e produziu objetos GCC de **`vk_query_cache.cpp`,
`vk_compute_pass.cpp`, `vk_scheduler.cpp`, `vk_rasterizer.cpp`**, incluindo a instanciação do query cache com traits
Vulkan no rasterizador. Só apareceu o aviso preexistente de `nodiscard` numa função void em `macro.h:177`.
Não configurei/linkei o executável completo nem compilei `tests.exe`/MSVC; os ramos Windows não foram compilados.
Nenhum dos arquivos C++ alterados ficou sem checagem de sintaxe nesta entrega. O harness de fencing usa stand-ins
explicitamente e é compilado com seu contexto próprio, não equivale a executar o adaptador Vulkan.

**Execuções finais (nuvem; detalhe reproduzível nos scripts versionados).**

| Execução | Resultado |
| --- | --- |
| `tools/query-segments-harness/run.sh`, O2, ASan+UBSan e TSan, ordem declarada e sementes 11/12 | Ledger/valores: **11 casos / 18796 asserções** por rodada. Progresso com `fence_manager.h` real e stand-ins: **3 casos / 19 asserções** por rodada. Sem aviso dos sanitizers. |
| `tools/query-segments-harness/gpu.sh`; glslang + spirv-val, Vulkan 1.1 | **2 casos / 21203 asserções**; dispositivo efetivo `llvmpipe (LLVM 19.1.7, 256 bits)`, Mesa lavapipe. Shader de produção executado; não são draws reais de oclusão nem o adaptador completo. |
| `tools/query-publication-harness/run.sh`, mesmas builds/ordens | Publicação: **11 casos**, **846–891 asserções** por rodada (laços concorrentes). Sem aviso TSan. O helper foi alterado, por isso os testes da publicação foram refeitos. |
| `tools/query-publication-harness/fence.sh`, builds/ordens acima, após os consertos finais de fencing | **6 casos / 21 asserções** por rodada; inclui a regressão determinística de encerramento. |
| Sondagem da espera intermitente | `strace` capturou principal no futex de join e fencing na condição; após o conserto, **300 execuções** dos casos de pressão então existentes passaram. A regressão determinística também verifica o protocolo sem depender da frequência desse entrelaçamento. |
| MSVC aproximado, `sh tools/msvc-check/run.sh e4195b1` | `msvc-check: 15 file(s): 15 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s); 3 non-C++ file(s) out of scope; 0 informational C4244 line(s)` |

Os casos cobrem ordem reciclada `1:255→0:0`, bancos parciais, geração inválida recusada, fronteiras 256/257 e
2048/2049 com partições distintas, R1/cauda/WFI, carry de fatia única, reports vazios/repetidos, overflow, reset/zero,
conclusão atrasada, retenção independente CPU/GPU/publicação e pressão sem report/com várias épocas. A soma de
referência é alimentada por eventos/valores, sem usar o redutor ou Totals para calcular o esperado. Reescrita,
invalidação e publicação continuam cobertas pelo harness do helper real. Dois testes puros novos também entram
em `tests.exe`: `query_segments.cpp` e `fence_shutdown.cpp`; os testes com stand-ins ficam nos harnesses.

**Mutações:** todas compiladas e derrubadas por asserção normal, pelo executor comum; sinais, exceções inesperadas,
falha de compilação/validação e seleção vazia nunca contam. Controles sem mutação: 0/11 no ledger, 0/3 no progresso,
0/11 na publicação e 0/1 no encerramento. Controles de protocolo do executor classificados corretamente.

- `query-segments-harness/mutants.py`: **19**. Ordem física, endpoint antigo e cursor não avançado caem no caso de
  spans reciclados; cauda perdida/dupla e raw CPU sem carry no caso R1/cauda; reset na época antiga no caso de
  conclusão atrasada; free sem CPU/GPU/publicação no caso das três fases; geração reciclada aceita no caso de
  recusa; cap zerando no caso sem reports/várias épocas; omitir Commit, esperar antes dele e não drenar o orçamento
  no caso da próxima reserva. `forced-release-runs-early` cai no consumidor com Pop atrasado. Na GLSL, raw sem carry,
  perda do overflow baixo e reset ignorado caem no caso de snapshots/cauda/reset executado em Vulkan.
- `query-publication-harness/mutants.py`: **11** da publicação (as dez anteriores mais
  `absolute-final-written-again`); a nova cai em `Final absolute sample is not written again by publication`.
  As anteriores continuam derrubadas pelos casos de entrelaçamento, mapa, invalidação e acumulação.
- `shutdown-stop-outside-guard`: **1**, cai em `Fence shutdown cannot notify between a false predicate and wait`.
  O caso resgata a thread da versão quebrada e falha por CHECK, sem contar travamento/timeout como mutante morto.

**Achados fora do mecanismo de segmentos, corrigidos em commits separados.** O destrutor de `FenceManager`
notificava sem serializar o predicado de parada com a transição para wait: podia perder a notificação e nunca
terminar o join. Agora request_stop acontece sob o guard existente; nenhuma espera GPU é acrescentada ali. Ao
seguir `RequestGuestHostSync` até o consumidor CPU, verificou-se que `WaitPendingFences(true)` passava sua operação
para `SignalFence` no modo relaxado, que a executava cedo: a espera podia voltar antes do Pop. O parâmetro interno
`force_delay` mantém essa operação após Commit/conclusão/Pop, preservando a concessão normal de semáforos relaxados.
São correções de implementação dos contratos já declarados de encerramento/espera, sem dono/thread novo; entram
expressamente no diff para revisão, não como trabalho silencioso de outra área.

**Próximo passo / Windows.** Revisar o lote completo contra 7.5.15 e os dois consertos de fencing acima; build
Release/MSVC e `tests.exe` (`[query-segments]`, `[fence-shutdown]` e suíte usual). Triagem FE e Bananza com
`EDEN_QUERY_SEGMENT_VALUES=1`: conferir absolutos CPU/GPU e ausência de `Query report value not synchronized`,
sem tratar precisão Low como contagem exata de pixels. Em seguida desligar esse diagnóstico e medir A/B contra
`a99d42c` (pai deste lote, mesmo código C++ de `e4195b1`), com BackStats nos dois braços e cenas/janelas de AGENTS 7;
incluir custo de novos checkpoints/submits/esperas e dos reports vazios, imagem e fechamento da sessão. Ocarina
quando bootar, procurando os flashes brancos citados em 7.5.5. NVIDIA/Windows não valida os três drivers especiais.
Não há resultado de jogo nem A/B medido nesta entrega.


#### 7.5.18 Parecer do diff 7.5 (revisor, 2026-11-09)

**Implementação aprovada por leitura, sem [B].** Base `602d86f`, commits da peça
`ed46406`, `bb62907`, `d925258`, `60768c5`, `8728875`, `03e78fa`, `f4f46c9`, `3599d2e`,
relato até `da633c8`, encaminhamento `f554e9c`. Árvore desta revisão: `b4bdb68`, que contém o
encaminhamento; nenhum código da peça mudou depois do relato. Aceite do diff contra 7.5.15 e
vereditos individuais dos desvios abaixo; **Windows, hardware e A/B ainda pendentes**, sem marco vencido.
Não reabri os mecanismos fechados nem revisei por associação as peças V1/C1 posteriores.
Referências abaixo relativas a `src/video_core/`.

**Fidelidade e contratos, verificado por leitura:**
- `query_cache/sample_segments.h` é a contabilidade usada por `SamplesStreamer`, não modelo paralelo:
  Begin/Pause/Seal/Reset, spans na ordem lógica com geração/offset, cursor e total por época.
  Report sela antes da cauda; vazio ocupa pacote e conserva carry; reset descarta só a cauda, sem
  alterar snapshots selados. `vk_scheduler.cpp:469-471` pausa em vez de resetar na submissão.
- `renderer_vulkan/vk_query_cache.cpp:200-323,345-431`: Prepare trata pressão antes dos locks;
  WriteCounter drena antes de criar outro report; WFI sela a cauda. Drain cria fence regular antes
  de esperar published. Commit faz NotifyWFI, enfileira UnregisterPending e só depois a operação de
  aposentadoria do lote (`query_cache.h:490-520`). FenceManager faz conclusão → Pop → operações
  (`fence_manager.h:277-283`), logo published não antecipa a publicação nem o unregister. A espera
  não depende de comando futuro do guest e não segura cache_mutex, completion_mutex ou guard.
- Caps de 256 fatias e oito pacotes incluem reports vazios e épocas antigas. Dez bancos fixos;
  geração e tick conferidos antes da reciclagem, refs dos spans transferidas ao pacote. Complete
  termina leituras CPU antes do release da última ref; a observação de zero na reciclagem é acquire.
  cpu_done/gpu_done/published limitam o reuso do slot; a confirmação de publicação fica por último.
  O caso de pools consumidos por caudas abandonadas pode acrescentar Finish, conforme relato.
- `queries_segment_sum.comp` soma u64 modular por duas palavras com carry baixo, inclusive segmento
  de uma fatia e segmento vazio. O novo pass (`vk_compute_pass.cpp:436-480`) delimita descritores,
  inclui dependências de leitura/escrita antes e depois da redução; a cópia dos spans tem barreira
  para reuso do buffer cru (`vk_query_cache.cpp:350-365`). Snapshot é privado por pacote; carry é
  serial na gravação e resetado por época. Os dois prefix scans saem deste streamer.
- Nos três drivers especiais não se grava cópia/redução de queries: Finish precede GetQueryResults,
  Complete(false) é serializado com Pop por completion_mutex, e SyncValues sobe o absoluto CPU.
  As duas entradas de condicional recusam aceleração nesses drivers e o caminho comum chama WFI
  antes do consumo (`query_cache.h:453-459`, `vk_query_cache.cpp:1320-1346`). Precisão High vigente
  preservada. Isso confere o mecanismo; não é validação nesses hardwares.
- As amostras IsAFence permanecem registradas até o fencing; a variante coalescida adiada enfileira
  e marca o progresso, sem executar cedo. Payload final na criação conserva a concessão existente.
  Publicação cedo marca/apaga a entrada sob cache_mutex; adiada decide e escreve sob o mesmo lock;
  flags usam acquire/RMW acq_rel e unregister compara identidade. O caminho suprimido ainda avança
  acumulação. Atende 7.5.9/7.5.11 B2/7.5.13, incluindo SemiFlush e o mapa após publicação cedo.

**Vereditos próprios das decisões fora do desenho:**

1. **`3599d2e`, WaitPendingFences(true): aprovado.** `force_delay` só é passado pela conclusão da
   espera forçada (`fence_manager.h:167-193`), deixando a operação no lote após Commit/Pop. Antes,
   no relaxado, a própria notificação podia executar na produtora, sem esperar a query; isso não
   satisfazia RequestGuestHostSync. Os caminhos de ReleaseFences no puller também recebem a espera
   real: o alcance é global, inclusive sem oclusão, e não deve ser descrito como só de amostras.
   Conferidos o FlushRegion sem locks de caches retidos, o RequestGuestHostSync depois de IterateCache,
   os acquires após DrainBack e a liberação do guard antes da espera local. Não identifiquei ciclo novo.
   Fence sem trabalho de cache pode continuar stub; não se promete esperar todo trabalho GPU arbitrário.
   SignalFence/SignalFenceCoalesced normais conservam a concessão relaxada. Regressão dirigida e
   mutação forced-release-runs-early estão relatadas em 7.5.17; custo global entra no A/B abaixo.
2. **`8728875`, encerramento: aprovado.** `fence_shutdown.h` pede stop sob o mesmo guard usado pelo
   predicado de cv.wait (`fence_manager.h:267-270`), depois notifica e faz join fora do lock. Fecha
   a janela de notificação perdida sem impedir o worker de sair do wait; não acrescenta espera GPU
   nesse lock. Preserva dono, thread e ordem de destruição existente. Teste com resgate da variante
   quebrada e mutação por CHECK conferidos por leitura; não tratei timeout como prova de kill.
3. **`03e78fa`, absoluto final: aprovado.** Precisão ao texto de 7.5.13 item 1: o acumulador avança,
   mas a publicação não precisa escrever de novo o armazenamento do report de amostras. Complete
   grava o absoluto antes do RMW que anuncia IsFinalValueSynced (`vk_query_cache.cpp:420-426`).
   O amend de SamplesStreamer permanece zero; FinishReport evita até +=0 nesse caso. Assim SemiFlush,
   que lê o valor após acquire do flag, não disputa uma nova escrita do mesmo valor. Amend não zero
   dos outros streamers mantém o cálculo anterior; decisão/escrita guest continuam sob cache_mutex.
   A testemunha Value::operator+= e a mutação absolute-final-written-again conferem esse requisito.

**Custo e gate de A/B ([D], sem medida nesta revisão).** PrepareCounter roda também quando o jogo
não habilita oclusão: chamada ao streamer, Retire/checagens do ledger e teste do banco, antes dos
locks, em PrepareDraw elegível, DrawTexture e Clear. Com ledger vazio/banco inexistente não sela,
não despacha nem espera; ainda há trabalho CPU por draw e a alocação fixa inicial dos pools/buffers.
O A/B deve cobrir FE e Bananza contra `a99d42c` (mesmo C++ de `e4195b1`, antes do lote), BackStats
ligado nos dois e diagnóstico de valores desligado, cenas/janelas/alternância de AGENTS 7. Medir
busy/draw, draws/s, FPS/p99/1% low; incluir cena com pouca/nenhuma oclusão para revelar o custo fixo
por draw. Separar a observação de submits/esperas/checkpoints/reports vazios e de acquire_fence_ticks:
a espera forçada pode custar em qualquer jogo mesmo sem amostras. Não atribuir todo delta de busy/draw
a PrepareCounter: o A/B do lote mede o conjunto. Triagem de valores com diagnóstico ligado vem antes
e não mede custo normal. Observar imagem e encerramento; repetir alternando se o resultado decidir
aceite ou orçamento (até 5% por item/10% total). NVIDIA não valida Qualcomm/ARM/Turnip.

**Verificação desta rodada:** leitura independente do fechamento composto, diff/consumidores/locks,
relatos 7.5.16/7.5.17, casos, receitas e linhas do validation-log; `git diff --check` limpo. Conferi
os oráculos por eventos, as fronteiras/épocas/cauda/reuso, as fases de retenção e as mutações de
ordem/cursor/carry/reset/pressão/publicação. Shader real em lavapipe, objetos GCC dos quatro vk_*,
msvc-check e contagens são execuções do codador registradas em 7.5.17, não reexecuções do revisor.
O harness de progresso usa FenceManager real com caches stand-in; o de GPU usa valores sintéticos,
sem CopyQueryPoolResults de draws reais nem adaptador completo. Esses limites estão declarados e
não foram convertidos em prova integrada. Sem suspeita que exigisse nova execução, não rodei harness,
mutantes/sanitizers, shader/Vulkan, build/MSVC, jogo ou A/B. Nenhuma sonda nem código de investigação.
A solução permanece no contrato de queries/fencing e no dono de gravação, sem regra por jogo ou
consulta na frente concorrente do split, coerente com architecture-plan.md 0/2.2.

#### 7.5.19 Parecer do delta tardio sobre `c41d8ef`: espera forçada contra fence stub (revisor, 2026-11-10)

**Veredito:** bloqueado. [B] abertos: 7.5-B2 (tardio).

Achado na auditoria de `history/audit-2026-11-10.md`, fora de um diff em revisão. **Retira** de 7.5.18 a frase "Drain cria fence
regular antes de esperar published" e o "Não identifiquei ciclo novo" do veredito 1: os dois valem só quando o pacote já está em
`pending_flush` **antes** do `SignalFence`.

- **[B] 7.5-B2 (tardio): uma espera pela thread de fencing pode nunca voltar (deadlock).** Requisito violado: `Complete` só lê
  resultado de query depois de o trabalho da GPU ter sido submetido (comentário de `SamplesStreamer::Complete`: "Called after
  fence completion"), e 7.5.18 item 1 (a espera forçada não cria ciclo). Evidência, verificada por leitura sobre `c41d8ef`:
  1. `FenceManager::SignalFence` calcula `should_flush = ShouldFlush()` **antes** de `CommitAsyncFlushes()`. Para as amostras,
     `ShouldFlush` só vê `pending_flush` (`SamplesStreamer::HasUnsyncedQueries`).
  2. `QueryCacheBase::CommitAsyncFlushes` começa por `NotifyWFI`; com fatias abertas (`ledger.Slices() != 0`, isto é, qualquer draw
     com o contador de oclusão ligado desde o último checkpoint) `PresyncWrites` grava o `EndQuery` e faz `Checkpoint()`: o pacote
     da cauda entra em `pending_flush` **dentro** do commit e é levado por este mesmo fence (`PushUnsyncedQueries`).
  3. Se nenhum cache tinha flush pendente no passo 1, o fence nasce stub (`CreateFence(!should_flush)`): `InnerFence::Queue` não
     faz `Flush` e o `if (should_flush) rasterizer.FlushCommands()` não roda. Nada no caminho do commit submete (os dois
     `scheduler.Finish()` de `vk_query_cache.cpp` são do banco abandonado e dos drivers só-CPU).
  4. A thread de fencing não espera o fence stub e vai direto a `PopAsyncFlushes` → `PopUnsyncedQueries` → `Complete` →
     `SamplesQueryBank::Sync`: `GetQueryResults` com `VK_QUERY_RESULT_WAIT_BIT` sobre queries cujo `EndQuery` ainda está no
     command buffer **não submetido**. Ela fica parada ali até alguém submeter.
  5. Quem espera por ela sem submeter fica parado para sempre: `WaitPendingFences(true)` (o `wait_cv` de `3599d2e`; chamado pelo
     `ReleaseFences(true)` do acquire nativo que não está pronto, `puller.cpp`, e pelos `ReleaseFences()` dos outros acquires, do
     `FenceOperation::Acquire` e do `RequestGuestHostSync`) e o `Drain` quando o último pacote já foi levado por um fence stub
     anterior (`published.wait`). A frente não volta, então não há `OnGpuThreadIdle` nem fim de lista que submeta.
  - **Sonda (rodou, 2026-11-10; não commitada):** `progress.cpp` com o `FenceManager` real e o substituto de query na ordem da
    produção (cauda selada dentro de `CommitAsyncFlushes`; `PopAsyncFlushes` só volta depois de um flush): com uma fatia aberta e
    nenhum report, `WaitPendingFences(true)` cria fence **stub**, o `Pop` bloqueia e a espera não volta em 300 ms (1 caso, as 2
    asserções falham como previsto). O harness atual não pega porque o substituto sela **antes** do `SignalFence`
    (`Query::Seal` → `pending`), ordem que a produção só tem nos reports.
  - **Alcance:** todo jogo com oclusão ligada; fora do modo High a espera só passou a existir com `3599d2e`, em High o ciclo existe
    desde o 7.5. Sem a espera forçada o efeito é atraso: as operações do fence stub (inclusive o `IncrementHost` de um
    `SignalSyncPoint`) ficam atrás do `GetQueryResults` até o próximo flush por lote ou por ociosidade (hipótese de custo, não medido).
  - **Ocarina (hipótese):** o travamento total de `ocarina-plan.md` O0.18.3 tem esta forma: trabalho nativo recusado deixa um
    acquire sem ficar pronto, que cai no `ReleaseFences(true)`. O dump do processo confirma ou derruba: thread de fencing dentro
    de `vkGetQueryPoolResults`, thread da GPU no `condition_variable::wait` de `WaitPendingFences`.
  - **Fecha quando:** (a) nenhum fence que leve pacote de amostras selado no próprio commit pode nascer stub (ou `Complete` deixa
    de depender de submissão que ninguém fez); (b) o harness de progresso reproduz a ordem da produção (selar dentro do commit) e
    tem um caso de `WaitPendingFences(true)` e um de `Drain` com cauda aberta e sem report, que falham sem a correção, com mutação;
    (c) o custo entra no A/B do 7.5 se a correção criar fences reais onde havia stubs.
  - **Diff sugerido (uma das formas que cumprem; a escolha é do planejador):** `SamplesStreamer::HasUnsyncedQueries` devolver
    `!pending_flush.empty() || ledger.Slices() != 0`. Verificado por leitura: depois do `NotifyWFI` as fatias são zero, então a
    máscara do commit não muda; `ShouldFlush` passa a ver a cauda. Custo: cada fence com cauda aberta vira um `vkQueueSubmit`
    (o motivo de existir o fence coalescido); precisa de medida.
- **[D] 7.5-D1:** `Ledger::Seal` lança `std::logic_error` se um `SignalFence` chegar com oito pacotes em voo e fatias abertas
  (`PresyncWrites` → `Checkpoint` sem `Drain` antes). Não achei sequência que chegue lá (todo `StartCounter` passa por
  `PrepareCounter`), mas a garantia é só essa ordem de chamadas. Alternativa: `PresyncWrites` drenar como `WriteCounter` faz, ou um
  caso do harness que fixe a ordem.

**Rodou:** a sonda acima (`-O1 -g`, 1 caso / 2 asserções, falha prevista). **Não rodou:** os harnesses do 7.5 (relatados em 7.5.17,
sem mudança de código desde então); Vulkan real, jogo e dump (dependem do Windows).

#### 7.5.20 Leitura do revisor: custo dos segmentos por draw (2026-11-10; zip `vibeden-logs-20261109-224124`)

Nota para o planejador, que faz a análise e a linha do registro. Uma partida do FE na praça, perfil `base`, stats ligado, árvore
Pai em `03e78fa` (pai direto de `f4f46c9`, o commit que trouxe `PrepareCounter`, os segmentos e o `Drain`). O `a99d42c` que 7.5.18
chama de "antes do lote" já contém `ed46406`, `bb62907` e `d925258` (verificado no git); `03e78fa` isola só os segmentos.
`03e78fa` já tem o 7.9 sem a E1: o FPS cai de 13 para 8 com os stats (F8) e **não** é o sinal aqui. Comparado com as partidas
de 7.9.14 a 7.9.16. **Medido, uma partida por braço; os braços não diferem só pelo 7.5** (ver abaixo).

| | `c95aa82` (sem 7.9, sem 7.5) | `03e78fa` (7.9, sem segmentos) | `c41d8ef` base (7.9, segmentos, E1) | `c41d8ef` com os dois tetos |
| --- | --- | --- | --- | --- |
| `lock wait` da trás (% do tempo) | 3,4% | 0,6% | 11,1% | 16,9% |
| `clear` (% do tempo) | 0,3% | 0,1–0,2% | 6,0% | 3,5% |
| fences por quadro | 15,4 | 15–15,6 | 23,4 | 22,5 |
| submits por quadro | 42 | 39–44 | 57 | 56 |

- **O salto está entre `03e78fa` e `c41d8ef` (medido):** os dois braços sem os segmentos têm ~15 fences e ~42 submits por quadro,
  `clear` em 0,1–0,3% e `lock wait` até 3,4%; os dois com os segmentos têm ~23 fences, ~57 submits, `clear` em 3,5–6% e `lock
  wait` em 11–17%. Não depende do 7.9 (o salto aparece com e sem os tetos).
- **Atribuição (hipótese forte, não A/B limpo):** entre `03e78fa` e `c41d8ef` o código que toca draw, clear e fences é `f4f46c9`
  e `3599d2e`; os outros (V1, C1, E1) não tocam esse caminho (verificado na lista de commits). `3599d2e` só age na espera forçada,
  que no FE não roda (`releasing fences 0 us/s`). Sobra `f4f46c9`: o tempo de `PrepareCounter` cai no span "lock wait"
  (7.9.16) e o `Clear` ganhou a mesma chamada.
- **Tamanho:** no braço com os dois tetos, em que a trás é o limite (92% ocupada), `lock wait` mais `clear` somam ~10 ms de um
  quadro de ~52 ms, e a trás por draw fica 18% acima do pai (13,1 contra 11,1 µs). Em FPS a diferença medida é ~5% (uma partida).
- **[D] 7.5-D2:** pela primeira métrica de `AGENTS.md` 7 (tempo de trás por draw) o custo passa do orçamento de 5% por item.
  Vira [B] se o A/B limpo repetir: `03e78fa` contra `f4f46c9` na mesma árvore, mesmo perfil, olhando `lock wait`, `clear`, fences
  e submits por quadro (o FPS desses dois fica enterrado na regressão do 7.9). Alternativa: o span próprio do `PrepareCounter` e o
  contador de `Drain` pedidos em 7.9.16 dizem onde o tempo vai sem braço novo.
- **Para o delta de 7.5-B2:** a correção sugerida em 7.5.19 (fence real quando há cauda) aumentaria o número de fences; o custo
  acima já vem de fences e submits a mais. As duas coisas pedem o mesmo desenho: quando o streamer precisa de um fence de verdade.

#### 7.5.21 Rascunho do delta de 7.5-B2: o commit do fence não sela a cauda sem report (planejador, 2026-11-10; sobre `97d644a`; delta ao revisor antes de codar)

Responde a 7.5.19 e a 7.5.20. Muda uma frase do desenho fechado (7.5.3 item 1, "No WFI, consumir também a cauda sem report"),
por isso volta ao revisor antes do codador (`AGENTS.md` 2, "Delta antes de codar"). Classe: contrato.

- **7.5-B2 conferido (verificado por leitura sobre `97d644a`):** a cadeia de 7.5.19 fecha. `FenceManager::SignalFence` calcula
  `should_flush` antes de `CommitAsyncFlushes`; `QueryCacheBase::CommitAsyncFlushes` começa por `NotifyWFI`;
  `SamplesStreamer::HasPendingSync` é verdadeiro com `ledger.Slices() != 0`, e `PresyncWrites` então faz `Checkpoint()`; o
  pacote entra em `pending_flush` dentro do commit e sai no `PushUnsyncedQueries` do mesmo commit. O fence já foi decidido stub.
- **O que o parecer não tinha ligado (verificado por leitura; o tamanho do efeito no FE é hipótese):** isso acontece em **todo**
  fence com o contador de oclusão aberto, com ou sem report, e é a origem provável do custo de 7.5.20:
  1. cada commit com cauda aberta custa um `Checkpoint` (`RequestOutsideRenderPassOperationContext`, uma
     `CopyQueryPoolResults` por span, o dispatch do redutor);
  2. o pacote criado conta para os 8 em voo e só se aposenta depois de `Complete`, que num fence stub fica atrás de um
     `GetQueryResults` com espera até alguém submeter;
  3. com 8 em voo, o `Prepare` de cada draw (`PrepareCounter`, em `PrepareDraw`, `DrawTexture` e `Clear`) drena: um
     `SignalFence` e uma espera bloqueante por `published` na thread de trás, dentro do trecho que o relatório conta como
     "lock wait" (7.9.16).
  A assinatura medida em 7.5.20 é essa: fences por quadro de ~15 para ~23, submits de ~42 para ~57, `lock wait` de 3,4% para
  11–17%, `Wait(tick) on other threads` de 130 para 230 ms/s.
- **Ninguém consome esse pacote (verificado por leitura):** uma cauda sem report não tem endereço do jogo. Quem precisa do
  valor sela por conta própria: o report em `SamplesStreamer::WriteCounter` (`Checkpoint(index)`); o condicional em
  `QueryCacheBase::AccelerateHostConditionalRendering` e a espera do jogo em `RasterizerVulkan::WaitForIdle`, pelos seus
  `NotifyWFI`. O limite de 256 fatias e a reciclagem dos bancos são do `Prepare`, não do commit.

**Mecanismo.**
1. A sincronização feita **pelo commit de um fence** deixa de selar a cauda sem report. Ela continua fazendo o que o
   `NotifyWFI` do commit existe para fazer: subir ao host os valores dos reports pendentes (`pending_sync`).
2. A regra "que motivo de sincronização sela a cauda aberta" vira uma função pura de produção em
   `query_cache/sample_segments.h`, usada pelo `SamplesStreamer` e pelo substituto do harness de progresso: espera do jogo
   (WFI, consumidor condicional) sela, como hoje; commit de fence não sela. `QueryCacheBase::CommitAsyncFlushes` sincroniza
   com o motivo "commit de fence"; `NotifyWFI()` continua sendo o motivo "espera do jogo" para os dois chamadores que já tem.
   No motivo "commit de fence", `SamplesStreamer::HasPendingSync` responde só por `pending_sync`. Nome e forma do parâmetro
   são lacuna local do codador.
3. Consequência que fecha o [B]: nenhum pacote nasce dentro de um commit. Todo pacote entra em `pending_flush` antes do
   `SignalFence` que o leva, `ShouldFlush()` o vê, e o fence que leva pacote de amostras nunca é stub. O
   `HasUnsyncedQueries` de hoje (`!pending_flush.empty()`) volta a ser exato; não se cria fence real por causa de cauda.
4. **Medida (commit próprio, sob `BackStats::Enabled()`):** contador de checkpoints de amostras por motivo (report,
   pressão, espera do jogo) e de drenagens por pressão, na linha de queries do relatório; e um trecho próprio para o
   `PrepareCounter` em `PrepareDraw` e em `Clear`, para o tempo dele sair de "lock wait" (pedido de 7.9.16).

- **Dono, thread e lifetime:** não muda. Ledger, bancos e `pending_*` continuam da thread produtora; `Complete` continua da
  thread de fencing (ou da produtora depois de `Finish` nos três drivers só-CPU).
- **Não muda:** `fence_manager.h`; o valor de qualquer report (a cadeia de totais por época soma os mesmos slots, em
  segmentos mais longos); `WriteCounter`, o condicional e o `WaitForIdle`; os limites 256 e 8; o ramo dos drivers só-CPU de
  `PresyncWrites`; o cache de queries antigo do OpenGL (`video_core/query_cache.h`).
- **Fecha 7.5-B2:** (a) pelo item 3; (b) o harness de progresso passa a reproduzir a ordem da produção: o substituto decide
  selar **dentro** do `CommitAsyncFlushes` pela mesma função pura, e o `Pop` de um pacote só volta depois de pedida a
  submissão que contém o fim da query dele (num fence stub ela não é pedida). Casos novos: `WaitPendingFences(true)` com
  uma fatia aberta e nenhum report volta; `DrainPackets` com cauda aberta e nenhum report faz progresso; um fence sem nada
  pendente continua stub. O caso que não volta é resgatado e falha por `CHECK`, nunca por tempo contado como derrubada;
  (c) o custo entra no A/B do 7.5, com a expectativa abaixo.
- **Testes e mutações:** (m1) a função pura sela no commit de fence, o comportamento de hoje: derruba os dois primeiros
  casos novos; (m2) a função nunca sela, nem na espera do jogo: derruba um caso de valores em que o WFI sela a cauda
  (existente ou ampliado em `query-segments-harness`); controle sem mutação 0. O caso de 7.5-D1 abaixo tem a mutação dele.
- **Deixas:** **7.5-D1: descartada como mudança de mecanismo, incorporada como teste.** Verificado em `sample_segments.h`:
  `Ledger::Begin` recusa com `MaxPackets` em voo e `Ledger::Seal` zera `slices`; logo `Slices() != 0` implica menos de
  `MaxPackets` em voo e o selo de uma espera do jogo sempre cabe. Um caso puro fixa a invariante (sequências de `Begin`,
  `Pause`, `Seal`, `Reset` e aposentadoria: com fatia aberta o selo nunca lança); mutação: `Begin` sem conferir os pacotes.
  **7.5-D2: fica aberta**; este delta é a primeira causa candidata e a rodada abaixo diz se sobra custo.
- **Medidas e validação:** `query-segments-harness` (`run.sh`, `mutants.py`), `query-publication-harness` (`run.sh`,
  `fence.sh`), `cloud_compile.sh` para `vk_query_cache.cpp` e `vk_rasterizer.cpp`, `msvc-check`. Windows: FE, perfil `base`,
  contra os números de 7.5.20: fences e submits por quadro, `lock wait`, `clear` e os contadores novos; **expectativa
  (hipótese):** voltam para perto de ~15 e ~42, com checkpoints só por report e por pressão. Triagem de valores com
  `EDEN_QUERY_SEGMENT_VALUES=1` (FE e Bananza), que já estava pendente. Ocarina depois do save (O0.18.3): se ainda travar,
  o dump do processo.
- **O que derrubaria:** um consumidor de valor de amostras que dependa do selo no commit (leitura sem report, sem
  condicional e sem WFI); fences e submits por quadro iguais aos de hoje depois do delta (o custo não seria a pressão).
- **Pare se:** o conserto pedir mudança em `fence_manager.h`, ou aparecer consumidor do pacote selado no commit.

#### 7.5.22 Parecer do delta de 7.5-B2 sobre `1025807` (revisor, 2026-11-10)

**Veredito:** bloqueado. [B] abertos: 7.5-B2 (tardio), 7.5-B3.

O mecanismo de 7.5.21 está aceito e é melhor que o diff que sugeri em 7.5.19, que fica **retirado**: aquele pagava um
`Checkpoint` e um fence real (um ou dois `vkQueueSubmit`) em cada fence com cauda aberta, até ~15 por quadro no FE; este tira
o trabalho. O que bloqueia é o plano de testes. Leitura sobre `1025807`; caminhos relativos a `src/video_core/`.

**Conferido sem achado (verificado por leitura; as sondas estão em "Rodou"):**

- **Ninguém consome o pacote selado no commit.** Um pacote de cauda tem `report` vazio: `SamplesStreamer::SyncWrites` o pula e
  `Complete` só soma em `totals` e solta as referências. Quem lê valor lê um report, selado em `WriteCounter`:
  `SemiFlushQueryDirty`, `IsQueryDirty` e `RequestGuestHostSync` (`query_cache/query_cache.h`) agem sobre queries registradas, e
  os reports com `IsAFence` de 7.5.9 também; o condicional de um e de dois valores (`renderer_vulkan/vk_query_cache.cpp`) lê o
  endereço do report no cache de buffers e, nos três drivers só-CPU, cai na leitura de CPU; o puller não lê valor de amostra,
  só chega ao cache por `Query`, `WaitForIdle`, fences e `ReleaseFences`. A cadeia de totais não muda: as fatias que o commit
  selava entram no pacote seguinte (mesma soma na CPU e no carry da GPU), e um reset as descarta, como já descartava a cauda.
- **O item 3 vale.** `Checkpoint` só é chamado por `PrepareCounter`, `WriteCounter` e `PresyncWrites`, e os dois primeiros não
  são alcançáveis entre o `ShouldFlush` e o `PushUnsyncedQueries` de `FenceManager::SignalFence` (os commits dos outros caches,
  o `Flush` de `InnerFence::Queue` e o `func` no máximo pausam). Sem selo no `PresyncWrites` do commit, todo pacote está em
  `pending_flush` antes do fence que o leva; um `Drain` com os oito já levados espera fences reais, cujo `Queue` já submeteu.
- **Liveness.** `Slices() != 0` implica `InFlight() < MaxPackets` (`Ledger::Begin` recusa com oito, só `Seal` acrescenta pacote
  e ele zera as fatias): o selo da espera do jogo sempre cabe, e o descarte de 7.5-D1 confere. Os limites continuam no
  `Prepare` (256 fatias, oito pacotes) e no bloco dos bancos de `PrepareCounter`, que sela, drena e faz `Finish` antes da
  reserva; a cauda segura no máximo dois bancos, e cada `StartCounter` vem depois de um `PrepareCounter`. Não achei caminho novo
  para `logic_error` nem para "sample query bank budget exhausted before reservation".
- **Só-CPU.** O ramo `cpu_only` de `PresyncWrites` deixa de fazer um `Finish` por fence com cauda aberta (hoje a cauda selada
  entra em `pending_sync`). Muda a frequência, não a lógica.
- **Arquitetura (`architecture-plan.md` 0 e 2.2).** A mudança fica no contrato de query, sem regra por jogo, estrutura paralela
  nem consulta na frente do split, e tira uma espera em vez de acrescentar. Não contorna o contrato do fence, mas o deixa com
  uma precondição que ninguém escreveu: o trabalho que o `Pop` vai esperar tem de aparecer em `HasUncommittedFlushes` antes do
  commit (os caches de buffers e de texturas a cumprem; as amostras eram a exceção). É o 7.5-D4.

**Achados:**

- **[B] 7.5-B2 (tardio):** segue aberto até o diff. Evidência: 7.5.19. Fecha quando: o diff implementa o item 3 de 7.5.21 com
  o selo fora também do `PresyncWrites` do commit (evidência 2 abaixo) e 7.5-B3 está fechado. O (c) de 7.5.19 perde o objeto:
  este delta não cria fence real.
- **[B] 7.5-B3: os casos e as mutações de 7.5.21 passam com partes do conserto ausentes** (`AGENTS.md` 5.3; o (b) de 7.5.19
  pedia a ordem da produção). Evidência:
  1. O conserto mora em três lugares: a regra pura; o motivo que `QueryCacheBase::CommitAsyncFlushes` passa; o uso do motivo
     em `SamplesStreamer::HasPendingSync` **e** em `PresyncWrites`. `tools/query-segments-harness/progress.cpp` inclui só
     `fence_manager.h` e `sample_segments.h`; `query_cache.h` e `vk_query_cache.cpp` não entram em harness nenhum (verificado).
     Pelo (b) de 7.5.21 o substituto volta a redeclarar o commit e escreve ele mesmo o motivo. Um `CommitAsyncFlushes` que
     continue chamando `NotifyWFI()`, a linha de hoje, passa em todos os casos novos; m1 só muda a regra.
  2. Com o motivo honrado só em `HasPendingSync`, o único método que o item 2 nomeia, o defeito continua. `NotifyWFI` chama o
     `PresyncWrites` de **todos** os streamers quando qualquer um tem sync pendente, e `GuestStreamer::WriteCounter` deixa
     `pending_sync` não vazio a cada report de Payload (liberação de semáforo, `Puller::ProcessSemaphoreRelease`). As amostras
     selam então dentro do commit de um fence stub. Sonda (rodou): nessa variante, com outro streamer pendente,
     `WaitPendingFences(true)` não volta; sem outro streamer pendente a mesma variante passa. Os casos listados em 7.5.21 são
     desse segundo tipo.
  3. "`DrainPackets` com cauda aberta e nenhum report" passa com m1 quando há um pacote de pressão pendente: o fence nasce
     real e leva junto a cauda selada no commit (sonda). A produção nunca drena com cauda aberta (invariante acima). A
     sequência que m1 derruba é fatia aberta → `SignalFence` → `DrainPackets` (sonda: não volta com m1, volta com o delta).
  4. m2 não cai por valor: o total de um report é o mesmo com e sem o selo da espera do jogo (em
     `reset → A → R1 → B → WFI → C → R2`, R2 dá `A+B+C` nos dois). Só uma asserção de estrutura (fatias zeradas, um pacote a
     mais) a derruba.
  - **Fecha quando:** (a) cada um dos três lugares tem uma mutação **do código de produção**, não do substituto, que derruba
    um caso novo por asserção: o harness executa a sequência de sync e de commit da produção em vez de copiá-la; (b) os casos
    incluem a espera forçada com cauda aberta e sem report nas duas situações (nada mais pendente; outro streamer com sync
    pendente) e fatia aberta → fence → `DrainPackets`; (c) o fechamento diz que asserção derruba m2, ou adota 7.5-D3 e m2 sai.
  - **Uma forma que cumpre (a escolha é do planejador):** a sequência de `NotifyWFI` e de `CommitAsyncFlushes` num header
    puro, gabarito sobre o tipo do streamer, como `query_publication.h` em 7.5.13, e o presync das amostras num helper de
    `sample_segments.h`, como `Prepare` e `DrainPackets`. `query_stream.h` não serve direto ao harness: `common/assert.h` não
    compila com o fmt do apt (verificado, `-fsyntax-only`). Se o fechamento seguir esta forma sem mudar ordem, dono nem
    thread, ou adotar 7.5-D3, não precisa voltar antes de codar: confiro no diff.
- **[D] 7.5-D3: o selo da espera do jogo também não tem consumidor.** `WaitForIdle` e o condicional precisam do `SyncWrites`
  dos reports pendentes, não da cauda (mesma leitura do primeiro bullet; a evidência 4 acima é o sintoma). O motivo original
  do selo no WFI (7.5.3 item 1) era retenção, que hoje é do `Prepare`. Alternativa: nenhuma sincronização sela a cauda; só
  report e pressão selam. Sai o parâmetro de motivo (`query_stream.h`, `query_cache.h` e os outros streamers ficam como estão),
  a mudança cabe em `HasPendingSync` e `PresyncWrites` das amostras, 7.5-D1 perde o objeto e o (a) de 7.5-B3 vira um helper e
  uma mutação. Custo: a cauda vive até o próximo report, reset ou 256 fatias, o mesmo limite de hoje; o comportamento muda em
  mais dois chamadores, que a triagem de valores cobre. A frase de 7.5.3 sai inteira, não pela metade.
- **[D] 7.5-D4: "nenhum pacote nasce num commit" fica garantido só pela ordem das chamadas.** Se voltar, o sintoma é uma thread
  parada, sem log (`AGENTS.md` 5.1); sem `hostQueryReset` pode ser um valor velho em vez de uma espera (hipótese, pela regra do
  Vulkan para `WAIT` antes de o reset gravado executar; `SamplesQueryBank::Reset` tem os dois ramos). Alternativas:
  (i) `QueryCacheBase::CommitAsyncFlushes` compara, por streamer, `HasUnsyncedQueries` antes e depois da sincronização e trata
  trabalho novo como erro explícito (um laço a mais por fence); (ii) `SignalFence` decide o stub depois do commit: com o delta
  não custa submissão, troca um deadlock futuro por custo e é testável no `fence_manager.h` real, mas mexe em caminho comum e
  no "Pare se" de 7.5.21. Nos contadores do item 4, uma linha "commit" que tem de ler zero no log do Windows.
- **[D] 7.5-D5: a hipótese de custo fecha só em parte com os números.** Itens 1 e 2: verificados por leitura. Item 3: uma
  drenagem esvazia os oito (`InFlight() == 0` depois dela); é uma por oito pacotes, não por draw. Conta sobre a tabela de 7.5.20
  (medido, uma partida por braço): +7 a +8 fences e +14 a +15 submits por quadro, dois submits por fence a mais. Um fence real
  são dois submits quando `draw_counter` não é zero, um stub nenhum ("Fora do diff"). A leitura que fecha a conta (hipótese):
  os fences a mais são reais, e um `Drain` só cria fence real com pacote em `pending_flush` (ou flush pendente nos outros
  caches), onde um pacote selado no commit nunca está. Se são drenagens pelo limite de oito, pedem ≥ 56 pacotes por quadro; o
  commit sela no máximo um por fence do jogo (~15). Pelo menos ~40 por quadro viriam de reports ou de pressão (reports de
  oclusão em rajada, por exemplo) e continuam depois do delta. O delta tira até ~15 pacotes por quadro e a parada da thread de
  fencing atrás de query não submetida; a expectativa de ~15 e ~42 pode não se cumprir. O "que derrubaria" precisa separar:
  fences iguais depois do delta derrubam "o selo do commit é a causa", não "o custo é a pressão". Alternativa: contadores do
  item 4 por origem do pacote (report, pressão, espera do jogo, commit) e por lugar da drenagem (`Prepare` por oito, `Prepare`
  por 256, `WriteCounter`, bloco dos bancos), com fence stub ou real; o trecho próprio também em `DrawTexture`.
- **[D] 7.5-D6: `PauseCounter` no `PresyncWrites` do commit pode ficar, e o fechamento deve dizer isso.** É redundante:
  `Barriers(true)` encerra o render pass e `Scheduler::EndRenderPass` pausa; no ramo só-CPU o `Finish` pausa. Sem ele nada lê
  query ativa, porque o commit deixa de copiar resultado. Efeito de manter: cada commit com sync pendente fecha uma fatia.
- **Fora do diff:** [D], achado ao conferir os submits de 7.5-D5: todo fence real com draws pendentes faz dois `vkQueueSubmit`,
  o segundo quase sempre com command buffer vazio. `InnerFence::Queue` faz `scheduler.Flush()` sem zerar `draw_counter`, e
  `SignalFence` chama `RasterizerVulkan::FlushCommands` em seguida (verificado; vem do import do Eden, `1098cea`). Não é
  crítico; pesa mais agora que o `Drain` cria fences reais. Fica como pedido ao planejador.

**Rodou:** sonda nova, não commitada; suspeita: o substituto de (b) redeclara o commit, e os casos poderiam passar sem o
conserto. `FenceManager` e `sample_segments.h` reais, substituto na ordem da produção (motivo de sincronização, outro streamer
pendente, `Pop` que só volta depois de pedida a submissão), `-O1 -g` e TSan: 10 casos / 26 asserções; 3 casos falham como
previsto (m1 na espera forçada; motivo só em `HasPendingSync` com outro streamer pendente; m1 em fatia → fence → `Drain`) e
7 passam, entre eles o `Drain` literal com m1 e o `Drain` com oito reports já levados por fences reais. Sonda da invariante do
ledger, ASan+UBSan: 8 milhões de eventos na ordem do streamer, nenhuma exceção, nenhum estado com fatia aberta e oito pacotes.
`-fsyntax-only` de `query_stream.h`. **Não rodou:** os harnesses e mutações do 7.5 (relatados em 7.5.17, código sem mudança)
e a sonda de 7.5.19 (relatada); o delta aplicado em `vk_query_cache.cpp` (é desenho; `cloud_compile.sh` pede Vulkan e FFmpeg);
Vulkan real, jogo, dump e A/B (Windows).

#### 7.5.23 Desenho fechado do delta de 7.5-B2 (planejador, 2026-11-10; sobre `b8d896f`)

Substitui o rascunho 7.5.21 e responde ao parecer 7.5.22. **O codador lê só esta seção.** Adota 7.5-D3, e por isso segue ao
codador sem nova rodada (7.5.22, "Uma forma que cumpre"). Classe: contrato.

- **Problema (verificado em 7.5.19, 7.5.21 e 7.5.22):** `QueryCacheBase::CommitAsyncFlushes` começa por `NotifyWFI`, e o
  `PresyncWrites` das amostras sela a cauda aberta (`Checkpoint`) dentro do commit, depois de `FenceManager::SignalFence` já
  ter decidido que o fence é stub. A thread de fencing fica num `GetQueryResults` com espera sobre trabalho não submetido, e
  quem espera por ela sem submeter (`WaitPendingFences(true)`, `Drain`) não volta. Ninguém consome o pacote de uma cauda sem
  report, em nenhuma sincronização (7.5.22, primeiro item e 7.5-D3).
- **Mecanismo:**
  1. **Nenhuma sincronização sela a cauda.** Só o report (`SamplesStreamer::WriteCounter`) e a pressão (`Prepare`, e o bloco
     dos bancos de `PrepareCounter`) chamam `Checkpoint`. Vale para o commit do fence, para `RasterizerVulkan::WaitForIdle` e
     para o condicional: os três precisam do `SyncWrites` dos reports pendentes, não da cauda. A frase de 7.5.3 item 1, "No
     WFI, consumir também a cauda sem report", **sai inteira**.
  2. A regra vira dois helpers de produção em `query_cache/sample_segments.h`, ao lado de `Prepare` e `DrainPackets`, usados
     pelo `SamplesStreamer` e pelo substituto do harness de progresso: "há sincronização pendente" (só reports pendentes; a
     cauda aberta não conta) e o presync das amostras (pausa; não sela). `SamplesStreamer::HasPendingSync` e
     `PresyncWrites` passam a ser essas chamadas mais o ramo dos drivers só-CPU, que fica. Nomes são lacuna local.
  3. `PauseCounter` continua no presync (7.5-D6): é redundante com `Barriers(true)` e com o `Finish` do ramo só-CPU; o efeito
     de manter é fechar uma fatia a cada sincronização com report pendente.
  4. **Guarda explícita (7.5-D4, forma i):** `QueryCacheBase::CommitAsyncFlushes` compara, por streamer,
     `HasUnsyncedQueries` antes e depois da sincronização; trabalho que apareça dentro do commit é erro: `LOG_ERROR` com o id
     do streamer, limitado aos 32 primeiros e depois um a cada 1024 (o limitador de `NoteRejectionEvent`, `shader_cache.cpp`),
     e um contador. Não muda o que o commit faz.
  5. **Medida (commit próprio, sob `BackStats::Enabled()`):** pacotes de amostras por origem (report, pressão por 256
     fatias, bloco dos bancos); drenagens por lugar (`Prepare` com 8 em voo, `Prepare` depois do selo por 256,
     `WriteCounter`, bloco dos bancos); o contador da guarda do item 4, que tem de ler zero; e um trecho próprio para
     `PrepareCounter` em `PrepareDraw`, `Clear` e `DrawTexture`, para o tempo dele sair de "lock wait".
- **Consequência que fecha o [B]:** `Checkpoint` deixa de ser alcançável entre o `ShouldFlush` e o `PushUnsyncedQueries` de
  `SignalFence`. Todo pacote está em `pending_flush` antes do fence que o leva; esse fence é real e o seu `Queue` submete.
- **Dono, thread e lifetime:** não muda.
- **Não muda:** `fence_manager.h`; `query_stream.h` e os outros streamers; o valor de qualquer report (as fatias que a
  sincronização selava entram no pacote seguinte: mesma soma na CPU e no carry da GPU); os limites 256 e 8; o ramo só-CPU,
  que só perde o `Finish` por fence com cauda aberta; o cache de queries antigo do OpenGL.
- **Testes (`tools/query-segments-harness/progress.cpp` e o harness de valores):**
  - o substituto passa a seguir a ordem da produção: o commit faz a sincronização primeiro (com qualquer streamer pendente
    todos fazem presync, como `QueryCacheBase::NotifyWFI`), pelos dois helpers reais, e só então empurra o lote; o `Pop` de
    um pacote só volta depois de pedida a submissão que contém o fim da query dele, o que um fence stub não pede;
  - casos novos: (1) `WaitPendingFences(true)` com fatia aberta, sem report e nada mais pendente: volta, nenhum pacote
    nasce, e o commit não roda a sincronização; (2) o mesmo com outro streamer com sync pendente: volta, nenhum pacote
    nasce; (3) fatia aberta, `SignalFence`, `DrainPackets`: volta; (4) fence sem nada pendente continua stub;
  - o caso que não volta é resgatado e falha por `CHECK`; tempo esgotado nunca conta como derrubada;
  - casos existentes que afirmam "o WFI sela a cauda" são reescritos para a regra nova, com o mesmo valor esperado nos
    reports (`reset → A → R1 → B → WFI → C → R2` dá `A+B+C` em R2);
  - **mutações do código de produção, controle 0:** o presync sela com fatia aberta (o de hoje): derruba (2) e (3); a
    cauda aberta conta como sincronização pendente: derruba (1). As mutações já existentes do harness continuam valendo.
- **Medidas e validação:** `query-segments-harness` (`run.sh`, `mutants.py`), `query-publication-harness` (`run.sh`,
  `fence.sh`), `cloud_compile.sh` para `vk_query_cache.cpp` e `vk_rasterizer.cpp`, `msvc-check`. Windows: FE, perfil
  `base`: fences e submits por quadro, `lock wait`, `clear` e os contadores novos, contra os números de 7.5.20; triagem
  de valores com `EDEN_QUERY_SEGMENT_VALUES=1` (FE e Bananza), que já estava pendente e agora cobre também WFI e
  condicional; Ocarina depois do save (O0.18.3): se ainda travar, o dump do processo.
- **Expectativa de custo, corrigida por 7.5-D5 (hipótese):** o delta tira até ~15 pacotes por quadro e a parada da thread
  de fencing atrás de query não submetida. Uma drenagem esvazia os 8, então os ~8 fences a mais por quadro de 7.5.20 pedem
  dezenas de pacotes por quadro, que podem vir de reports ou de pressão e continuar. Os contadores do item 5 dizem a
  origem. **Fences iguais depois do delta derrubam "o selo é a causa do custo", não "o custo é a pressão";** nesse caso
  7.5-D2 segue aberta com os números novos.
- **Deixas do revisor:** 7.5-D1 perde o objeto (nenhuma sincronização sela). **7.5-D3 incorporada** (item 1; verificado
  por leitura por mim e pelo revisor). **7.5-D4 incorporada na forma (i)**; a forma (ii), decidir o stub depois do commit,
  descartada: mexe em caminho comum do fence, que este delta não precisa tocar. **7.5-D5 incorporada** (expectativa e
  contadores); a parte "fence stub ou real por drenagem" descartada: pediria mudar a interface do fence só para contar, e
  os totais de fences e de submits já estão no relatório. **7.5-D6 incorporada** (item 3). **7.5-D2 segue aberta.** Fora
  do diff: os dois `vkQueueSubmit` por fence real viram item aberto em `handoff-planner.md` 6.
- **Pare se:** o conserto pedir mudança em `fence_manager.h` ou em `query_stream.h`; ou aparecer consumidor de pacote sem
  report.

#### 7.5.24 Relato: nenhuma sincronização sela a cauda (planejador no papel de codador, 2026-11-10; `70fb303..12089f7`)

Implementado pelo planejador por autorização do usuário (2026-11-10, sessão noturna: o codador em segundo plano foi derrubado
pelo limite de uso da conta e o trabalho dele se perdeu). **A revisão do diff continua devida** antes do `main`.

| Commit | Efeito |
| --- | --- |
| `740fa48` | o conserto: `Samples::SyncPending` e `Samples::Presync` em `sample_segments.h`, usados por `SamplesStreamer::HasPendingSync` e `PresyncWrites`; `progress.cpp` na ordem da produção, com os casos novos; duas mutações no `mutants.py` |
| `27b5f85` | a guarda de 7.5.23 item 4 em `QueryCacheBase::CommitAsyncFlushes` (`LOG_ERROR` limitado a 32 e depois um a cada 1024) |
| `a0e7d2d` | a medida, sob `BackStats::Enabled()`: pacotes por origem, drenagens por lugar, tempo em `PrepareCounter` nos três chamadores e o trecho `query prepare` em `PrepareDraw`; linha `Sample segments (7.5.23)` no relatório |
| `12089f7` | `msvc-check` passa a buscar `vulkan_wayland.h` e `vulkan_xlib.h`; com eles e os cabeçalhos de X11 e FFmpeg do sistema, `vk_query_cache.cpp` e `vk_rasterizer.cpp` deixam de sair como `not checked` |

- **Rodou (nuvem, GCC):** `query-segments-harness/run.sh`, O2, ASan+UBSan e TSan, ordem declarada e sementes 11 e 12: ledger
  11 casos / 18.796 asserções e progresso 7 casos / 40 asserções por rodada, sem aviso dos sanitizers. `mutants.py` do
  harness: as 15 do ledger e `forced-release-runs-early` continuam derrubadas; as duas novas caem por asserção
  (`sync-seals-open-tail` derruba 2 de 7 casos, `open-tail-counts-as-pending-sync` 1 de 7); controles 0 de 11 e 0 de 7;
  controles do executor 10 de 10. `msvc-check 70fb303`: `6 file(s): 6 checked, 0 partial, 0 not checked, 0 failed; 0
  finding(s)`.
- **Não rodou:** as três mutações do shader de redução e o `gpu.sh` (pedem lavapipe e glslang, que este ambiente não tem;
  o shader não mudou, e o `mutants.py` termina com o erro "run gpu.sh before mutants.py" depois das partes acima);
  `cloud_compile.sh` (mesmas dependências); `query-publication-harness` (`query_publication.h` e `fence_manager.h` sem
  mudança); `tests.exe`, jogo e A/B (Windows).
- **Não compilou na nuvem:** `vk_query_cache.cpp`, `vk_rasterizer.cpp`, `query_cache.h` e `back_thread_stats.cpp` só passaram
  pela análise do `msvc-check` (clang, sem gerar objeto); o primeiro build de verdade é o do usuário.
- **Só o Windows confirma:** o build; o FE com os números de 7.5.20 e a linha nova; a triagem de valores com
  `EDEN_QUERY_SEGMENT_VALUES=1`; o Ocarina depois do save; zero linhas `Query work born inside a fence commit` no log.
- **Lacunas locais decididas:** nomes `SyncPending` e `Presync`; `Presync` recebe o selo como argumento e não o chama,
  para a regra ser executada e mutada pelo harness pela mesma chamada do streamer.
- **Desvios do fechamento 7.5.23, para o revisor:** (1) a mutação do presync derruba os casos (2) e (3), e o caso (3) tem
  outro streamer pendente antes do fence: sem isso a sincronização não roda e a mutação sozinha não o alcança; a outra
  mutação derruba o caso (1), como previsto. (2) A guarda não tem contador no relatório: a linha de erro, que não depende
  de `EDEN_BACK_THREAD_STATS`, é a evidência (zero linhas no log); o contador pediria ligar `query_cache.h` às
  estatísticas só para repetir a linha. (3) Nenhum caso de valores precisou ser reescrito: nenhum afirmava o selo no WFI.

#### 7.5.25 Parecer do diff sobre `12089f7`

Revisor, 2026-11-10. Faixa `70fb303..12089f7`; delta de 7.5-B2 e 7.5-B3, classe contrato, contra o fechamento 7.5.23.
Leitura trazida pelo `dev`, que contém `c2dde0a`; conclusões de código abaixo sobre `12089f7` (verificadas por leitura).

**Veredito:** aprovado. [B] abertos: nenhum. **7.5-B2 (tardio) e 7.5-B3 fechados.** O delta adota 7.5-D3: não existe mais
motivo de sincronização a propagar nem selo de WFI a testar. Não reabre o restante da entrega; 7.5-D2 e a validação do Windows
continuam pendentes nos lugares já indicados.

1. **Quem chama `Checkpoint` (verificado):** em `src/video_core/renderer_vulkan/vk_query_cache.cpp`,
   `SamplesStreamer::PrepareCounter` fornece o callback de selo a `Samples::Prepare` (pressão por 256 fatias) e chama
   diretamente no bloco dos bancos; `SamplesStreamer::WriteCounter` chama com o índice do report. Há ainda uma referência
   sintática em `SamplesStreamer::PresyncWrites`, no callback passado a `Samples::Presync`, mas esse helper
   (`src/video_core/query_cache/sample_segments.h`, `Presync`) só executa `pause()` e nunca invoca o callback de selo.
   **Nenhum chamador que executa `Checkpoint` é alcançável dentro de `QueryCacheBase::CommitAsyncFlushes`**
   (`src/video_core/query_cache/query_cache.h`): `NotifyWFI` alcança o presync, as barreiras e os `SyncWrites`; os demais
   passos publicam/empurram o lote existente. Pausar/encerrar o render pass e o `Finish` do ramo só-CPU não preparam draw
   nem escrevem report. Portanto o pacote já está em `pending_flush` quando `FenceManager::SignalFence`
   (`src/video_core/fence_manager.h`) decide se vai submeter, fechando o ciclo de 7.5.19.
2. **Mesmas duas funções (verificado): sim.** `SamplesStreamer::HasPendingSync` chama `Samples::SyncPending`, e
   `SamplesStreamer::PresyncWrites` chama `Samples::Presync` (`vk_query_cache.cpp`); o segundo preserva depois o ramo
   só-CPU. Em `tools/query-segments-harness/progress.cpp`, `Query::Sync` chama os mesmos `SyncPending` e `Presync`
   reais de `sample_segments.h`. `Query::CommitAsyncFlushes` chama `Sync` antes de mover o lote, e outro streamer
   pendente faz o presync rodar mesmo sem sync pendente nas amostras, como `QueryCacheBase::NotifyWFI`.
   `Query::PopAsyncFlushes` espera a posição submetida por `Query::Flush`, que `Manager::QueueFence` só chama para fence
   real. O substituto ainda modela caches e GPU; já não redefine as duas regras que o delta corrige.
3. **As duas mutações são de produção (verificado): sim, cada uma.** Em
   `tools/query-segments-harness/mutants.py`, `SYNC_MUTATIONS['sync-seals-open-tail']` altera `Samples::Presync` para
   executar `seal()` quando há fatias; `SYNC_MUTATIONS['open-tail-counts-as-pending-sync']` altera `Samples::SyncPending`
   para contar a cauda. `HEADER` aponta a `src/video_core/query_cache/sample_segments.h`, passado a
   `tools/common/header_mutants.py`, `main`/`build`: uma cópia mutada desse cabeçalho precede `src` no include path.
   `progress.cpp` é a unidade compilada contra ela, não o alvo da substituição. O executor exige casamento único e
   falha normal de asserção. As contagens de 7.5.24 batem com a linha de 2026-11-10 do `validation-log.md`:
   duas novas mutações derrubadas, respectivamente 2 de 7 e 1 de 7 casos, controle 0 de 7. Isso fecha 7.5-B3.
4. **Três desvios de 7.5.24:**
   - **(1) Sim.** `progress.cpp`, caso `A fence over an open tail leaves nothing for a later drain to wait on`, põe
     `Query::other_streamer_pending` antes do fence. É a precondição que faz `Query::Sync` executar o presync; sem ela,
     a mutação isolada do selo fica inalcançável. O fence continua stub (outro streamer tem sync, não pacote de amostra
     para flush), e a sequência fatia → fence → `Rig::Drain` continua reproduzindo o ciclo. O caso de espera forçada
     sem outro pendente permanece separado e derruba a mutação de `SyncPending`.
   - **(2) Sim.** `query_cache.h`, `QueryCacheBase::CommitAsyncFlushes`, mantém `total` atômico e emite `LOG_ERROR`
     nos primeiros 32 eventos e depois a cada 1024, com máscara e total acumulado, independentemente de BackStats.
     Falta o contador no relatório de `back_thread_stats.cpp`, `Report`, mas o critério de ausência de eventos continua
     verificável por zero linhas de erro num log completo. Não mascara violação nem muda o fence. Não é prova já medida:
     a conferência do log real continua devida no Windows.
   - **(3) Sim.** `src/tests/video_core/query_segments.cpp`, casos `Sample reports freeze before tail and one slice adds carry`
     e `Sample old epochs complete after reset without changing snapshots`, exercitam `Ledger::Seal` e `Totals::Complete`
     diretamente; não afirmam que WFI sela. Logo não havia asserção antiga a reescrever. Os casos novos de `progress.cpp`
     protegem a regra de sync; a triagem CPU/GPU de reports em WFI/condicional continua no Windows, conforme 7.5.23.
5. **Falso alarme nos outros streamers (verificado): não nos caminhos atuais.** A guarda de `query_cache.h`,
   `QueryCacheBase::CommitAsyncFlushes`, testa `mask & ~before`, ambos obtidos por `HasUnsyncedQueries`; não testa
   `HasPendingSync` nem escrita de comandos em geral.
   - Em `vk_query_cache.cpp`, `TFBCounterStreamer::SyncWrites` fecha o contador, copia os valores dos reports e limpa
     `pending_sync`; `CloseCounter`/`FlushEndTFB` não acrescentam `pending_flush_queries`. Quem acrescenta é
     `TFBCounterStreamer::WriteCounter`, antes do commit. A fila que `HasUnsyncedQueries` consulta já era visível.
   - Em `vk_query_cache.cpp`, `PrimitivesSucceededStreamer` herda o `SyncWrites` vazio de
     `src/video_core/query_cache/query_stream.h`, `StreamerInterface::SyncWrites`. Sua fila de flush é preenchida por
     `PrimitivesSucceededStreamer::WriteCounter`, inclusive a eventual dependência de TFB, antes do commit.
   - Em `query_cache.h`, `GuestStreamer::SyncWrites` envia os valores e esvazia `pending_sync`; herda
     `StreamerInterface::HasUnsyncedQueries`, que retorna falso. Payload pendente pode disparar `NotifyWFI`, mas não
     acende um bit novo de flush. `vk_query_cache.cpp`, `QueryCacheRuntime::SyncValues`/`Barriers`, grava cópias e
     barreiras sem criar reports nos streamers.

**Fidelidade restante (verificado):** `vk_query_cache.cpp`, `SamplesStreamer::Count`, guarda as contagens por
`BackStats::Enabled`; `vk_rasterizer.cpp`, `PrepareDraw`, `Clear` e `DrawTexture`, usam `ScopedSharedTime` para o preparo,
e `PrepareDraw` separa o trecho `QueryPrepare` do `LockWait`. `back_thread_stats.cpp`, `Report`, apresenta origens e
drenagens. Com estatísticas desligadas permanecem as verificações de habilitação e a guarda de máscara por fence;
o A/B segue devido, sem inferir custo zero. `tools/msvc-check/run.sh`, laço dos cabeçalhos Vulkan, só amplia os includes
fixados à mesma versão. Nenhuma mudança em dono, thread, lifetime, limites, `fence_manager.h` ou `query_stream.h`.

- **[D] novos:** nenhum; próximos ids preservados: 7.5-B4 e 7.5-D7.
- **Fora do diff:** nada novo. Os dois submits por fence real de 7.5.22 continuam com o planejador.

**Rodou:** só leitura do diff, fechamento, relato, registro, chamadores e caminhos vizinhos; `git diff --check` dos documentos.
**Não rodou:** harnesses, mutações, sanitizers e `msvc-check` já relatados em 7.5.24 e no registro (contagens coerentes,
sem suspeita que justifique repetição); `gpu.sh`, mutações do shader, `cloud_compile.sh` e `query-publication-harness`
pelos motivos já declarados em 7.5.24; build MSVC, jogo, triagem de valores e A/B dependem do Windows
(`handoff-planner.md` 3). Esta aprovação não declara cumprida essa validação.

#### 7.5.26 Ocarina: um pacote de segmentos por draw satura a thread de trás (planejador, 2026-11-10; build `8dc7044`; partida `20261110-092024`; zip `vibeden-logs-20261110-092030`)

Relato do usuário: os ~30 FPS do Ocarina parado na cena 3D caem para ~7 ao andar. **Medido, uma partida** (os números da
partida de 7.9.30, `20261110-084219`, são do mesmo tamanho no trecho parado: 29,5% em `query prepare`, 8.321 pacotes/s).

| Momento | FPS | draws/s | `busy` da trás | `query prepare` | pacotes de reports | `PrepareCounter` | fences/s | submits/s | drenos de `macro memory` |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 60 s, parado | ~21 | 15.534 | 83% | 26,6% | 8.426/s | 266 ms/s | 2.542 | 2.469 | 4.589/s |
| 100 s | ~20 | 19.361 | 87% | 33,8% | 11.273/s | 338 ms/s | 2.953 | 3.126 | 6.024/s |
| 124 s, andando | ~10 | 19.239 | 94% | 39,8% | 16.563/s | 397 ms/s | 2.641 | 4.258 | 7.926/s |
| 148 s, andando | 6,8 | 19.411 | 96% | 44,4% | 19.149/s | 444 ms/s | 2.814 | 4.840 | 9.288/s |

- **O que acontece (medido):** a thread de trás satura em ~19 mil draws/s. Ao andar, os draws por quadro sobem de ~650
  para ~2.800 e o FPS cai na mesma proporção. O maior consumidor é o span `query prepare`: até 44% do tempo de parede,
  ~23 µs por pacote, com **um pacote de segmentos por report e praticamente um report por draw** (19.149 pacotes/s para
  14.153 draws gravados/s). No FE o mesmo contador dá 77 a 85 pacotes/s e ~1,5 ms/s (7.9.30).
- **Em volta disso, na mesma partida:** ~2.800 fences/s e até 4.840 submits/s; `Drain` com 8 pacotes em voo 1.250/s e antes
  de um report 1.128/s; a frente espera a trás em 9.288 drenos/s de `macro memory` (~410 ms/s). `other busy` 35% (métodos
  do anel). E 5.257 draws/s recusados por falta de pipeline (27% dos draws; S13 e as outras recusas de `ocarina-plan.md`
  O0.20).
- **7.5-D2 muda de tamanho:** era uma deixa de custo de ~5% medida no FE (7.5.20). Num jogo que pede um report de
  oclusão por draw, o desenho de 7.5.23 (o report sela o pacote) custa quase metade da thread que limita o jogo. **Passa
  a item de prioridade alta**, classe contrato, com desenho e revisão antes do codador.
- **O que a diretriz de 2026-11-10 muda aqui (`AGENTS.md` 4 e 4.1):** o custo está muito acima do orçamento num jogo
  de referência, então a forma exata de hoje não fica como padrão a esse custo. O desenho pode propor uma forma mais
  barata como padrão (por exemplo, agrupar reports num pacote, ou responder de forma aproximada quando o jogo pede um
  report por draw), declarada como mitigação, com o exato selecionável.
- **O que não se sabe (hipóteses):** quanto dos 23 µs é o selo em si, o `Drain`, ou submits e fences que o pacote força;
  se o jogo lê cada report antes do draw seguinte (então o custo tem piso) ou só no fim do quadro (então os pacotes podem
  ser agrupados); quanto do FPS volta com esse custo zerado, já que `other busy` e os drenos da frente continuam.
- **Sem braço de comparação limpo:** o pai `c95aa82` não chega à cena 3D do Ocarina (binding cortado). O braço que
  isola os segmentos é um commit do `tempo` sem `f4f46c9`, e só vale depois de ler o caminho.
- **Próximo passo (planejador, leitura, antes de qualquer desenho):** seguir um report de `ZPassPixelCount64` desde o
  `WriteCounter` até o fence, em `query_cache.h`, `sample_segments.h` e `vk_query_cache.cpp`, e dizer por pacote o que é
  selado, submetido e esperado. O rascunho sai dessa leitura.
- **O que derrubaria:** o custo estar em outro lugar do span (por exemplo o lock) e não nos pacotes; o FPS ao andar não
  mudar com `query prepare` reduzido.

#### 7.5.27 Rascunho: muitos reports por pacote, e o orçamento de pacotes em voo (planejador, 2026-11-10; sobre `e6058f1`; classe contrato; espera revisão)

Responde a 7.5.26 (7.5-D2, item O7 do Ocarina). Lido em `vk_query_cache.cpp` (`SamplesStreamer`) e em
`query_cache/sample_segments.h`. Nada rodou; o usuário não pode rodar o jogo agora, então o que dá para adiantar é o desenho.

- **Problema (verificado por leitura; os números são os de 7.5.26):** cada report de `ZPassPixelCount64` custa, na thread de
  trás, tudo isto (`WriteCounter` → `Checkpoint`):
  1. sela um pacote (`Ledger::Seal`), que ocupa um dos **8** lugares do anel (`MaxPackets`; `buffers[MaxPackets]`);
  2. sai do render pass (`RequestOutsideRenderPassOperationContext`), grava uma barreira e um `CopyQueryPoolResults` com
     `WAIT` por span, e **um dispatch de compute** (`QueriesSegmentSumPass::Run`: conjunto de descritores, duas barreiras)
     que soma os slices ao `carry` e grava o `snapshot` do pacote;
  3. mais tarde, `SyncWrites` copia o `snapshot` para o endereço do jogo, um valor por report.

  Um lugar do anel só volta quando o pacote está com `cpu_done`, `gpu_done` e `published`, isto é, depois de um fence
  completo. Com 8 lugares e um report por draw, a cada 8 reports `Drain` força um fence (`SignalFence`) e **bloqueia** até
  a publicação: 19.149 reports/s ÷ 8 = 2.394/s, e o log conta 2.378 drenos/s (1.250 com 8 em voo mais 1.128 antes de um
  report), ~2.800 fences/s e até 4.840 submits/s. O `PrepareCounter` de 444 ms/s é essa espera.
- **Hipótese forte, não medida:** o item 2 (um render pass e um dispatch por draw) é boa parte do `other busy` de 34%
  do Ocarina (o `WriteCounter` roda dentro de um método que não é draw) e pesa na GPU. P3 de `perf-ledger.md` mediria.
- **Como era antes do 7.5 (referência; grau: lembrança do desenho herdado, a conferir pelo revisor em `c95aa82`):** o
  streamer acumulava as queries no banco e fazia a cópia e a soma de prefixos **uma vez por sincronização**, para todos os
  reports pendentes. O 7.5 trocou isso por um pacote por report para ter o valor absoluto atravessando submissões. A
  proposta abaixo devolve o agrupamento sem perder o absoluto.
- **Mecanismo proposto, em dois passos independentes:**
  - **Passo 1, o orçamento do anel (pequeno; tira a espera):** `MaxPackets` deixa de ser 8. Passa a um valor em que o
    dreno por orçamento vire raro no Ocarina e o custo de memória seja desprezível (64 pacotes: 64 × 2 KiB de `samples`
    mais os `snapshot`; os bancos são `MaxPackets + 2`). `Ledger::Seal` procura o lugar livre com dois laços aninhados em
    `MaxPackets`; passa a uma lista de livres. Efeito esperado (hipótese): os drenos caem de ~2.400/s para ~300/s e o
    `PrepareCounter` de ~44% para poucos por cento. O item 2 acima continua por report.
  - **Passo 2, muitos reports por pacote (o conserto):** um report **não sela**. Ele encerra o slice ativo e registra
    "report na posição k do pacote aberto". O pacote sela por pressão (256 slices), como hoje, e **numa sincronização
    quando tem report pendente**. No selo: uma cópia de resultados por span, como hoje, e **um** dispatch que grava no
    `snapshot` do pacote a **soma de prefixos** dos slices (um `u64` por slice, com o `carry` na entrada e na saída). O
    report lê `snapshot[k]`: `Packet::ReportOffset()` deixa de ser zero. Um render pass interrompido e um dispatch por
    pacote, não por report.
- **O que o passo 2 muda no contrato de 7.5.23 (é o ponto para o revisor):** hoje "nenhuma sincronização sela a cauda;
  só report e pressão selam", porque um pacote sem report selado dentro do commit de um fence já decidido como stub
  ficava esperando resultado que ninguém submeteu (7.5.19). Com o report sem selar, a regra passa a ser: **uma
  sincronização sela a cauda se, e só se, ela tem report**; `SyncPending` devolve verdadeiro com report na cauda, então
  esse fence não é stub. Cauda sem report continua sem selo. A decisão "tem report na cauda" tem de ser tomada **antes**
  de o fence decidir se é stub, no mesmo lugar em que `HasPendingSync` é lido hoje.
- **Dono, thread e lifetime:** os mesmos de 7.5.23. O `Ledger` continua do produtor; `Totals` e `Complete` continuam do
  fencing. Um pacote passa a ter uma lista de reports (índice da query e posição), imutável depois do selo.
- **Não muda:** o valor publicado de cada report (absoluto no ponto do report); `Reset` e épocas; os drivers `cpu_only`
  (somam na CPU; passam a completar vários reports por pacote com a mesma soma parcial); o limite de 256 slices; TFB e
  primitivas; a espera forçada de 7.5.19.
- **Mitigação, se o passo 2 ainda custar demais no Ocarina (`AGENTS.md` 4.1; não proposta agora):** responder os reports
  de um mesmo quadro com o valor do quadro anterior. Só com evidência de que o jogo usa o report como "visível ou não" e
  depois de medir o passo 2.
- **Testes (`tools/query-segments-harness`, `tools/query-publication-harness`):**
  - passo 1: os casos de orçamento reescritos para o valor novo, sem número mágico (dreno exatamente com o anel cheio;
    lugar livre reutilizado na ordem certa; anel cheio de pacotes não publicados ainda bloqueia `Begin`);
  - passo 2: N reports num pacote publicam N absolutos distintos, iguais aos de N pacotes de um report (o oráculo é o
    caminho de hoje); report na posição 0 e na 255; report sem slice entre dois reports (valor repetido); `Reset` entre
    reports do mesmo pacote; sincronização com cauda sem report não sela e o fence é stub; com report, sela e não é stub;
    `cpu_only` e GPU dão o mesmo valor (o modo `EDEN_QUERY_SEGMENT_VALUES=1` continua conferindo um contra o outro);
  - mutações: `ReportOffset` sempre zero; prefixo sem o `carry`; selo em toda sincronização; nenhum selo em
    sincronização; report que não encerra o slice; lista de livres devolvendo lugar ocupado. Controle 0.
- **Medidas e validação (Windows, quando o usuário puder):** Ocarina andando ~30 s, perfil `base`:
  `tools/perf-report` com a janela dita; pacotes por segundo contra reports por segundo (novo contador), drenos, fences e
  submits por quadro, `PrepareCounter`, `other busy`; FE na praça contra a âncora (o saldo de `perf-ledger.md` 2 não pode
  piorar); triagem com `EDEN_QUERY_SEGMENT_VALUES=1` nos dois jogos (zero divergência CPU contra GPU). Passo 1 e passo 2
  entram como commits separados, medidos em partidas separadas.
- **O que derrubaria:** o jogo ler o resultado de cada report antes do draw seguinte (render condicional por draw): aí o
  valor tem de existir a cada report e o agrupamento não se aplica; os contadores de `Split drains` e uma contagem de
  "report lido antes do selo" dizem. O `PrepareCounter` não cair com o passo 1 (a espera seria outra).
- **Perguntas ao revisor:** (1) a regra nova de selo em sincronização reabre o defeito de 7.5.19 por algum caminho
  (`WaitForIdle`, o consumidor condicional, a espera forçada)? (2) o passo 1 sozinho tem algum limite que o 8 protegia
  (bancos, anel de `downloads`, o harness de progresso)? (3) o agrupamento de antes do 7.5 era como descrito?
- **Pare se (para o codador, depois do fechamento):** o report precisar de valor antes da sincronização seguinte; a
  decisão de stub do fence não puder ver "report na cauda" sem lock novo; o passo 1 pedir mudar o tamanho dos bancos.


#### 7.5.28 Parecer do desenho sobre `84d3f30` (revisor, 2026-11-10)

**Veredito:** bloqueado. [B] abertos: 7.5-B4, 7.5-B5 e 7.5-B6. Peça nova: rascunho 7.5.27, classe contrato.

A direção atende à prioridade de fazer o Ocarina rodar rápido e cabe no contrato de sincronização e memória de
`architecture-plan.md` 2.2: agrupa o trabalho do streamer existente, preservando os valores por report. O custo de
7.5.26 justifica o trabalho; a queda esperada dos drenos e do tempo ainda é hipótese, não ganho demonstrado.

- **[B] 7.5-B4: o predicado proposto não é o que decide a submissão do fence.** Verificado em `84d3f30`:
  `fence_manager.h`, `SignalFence`, lê `ShouldFlush` antes do commit; `QueryCacheBase::HasUncommittedFlushes` consulta
  `HasUnsyncedQueries`, que em `SamplesStreamer` retorna apenas `!pending_flush.empty()`. `SyncPending` só alimenta
  `HasPendingSync`/`NotifyWFI`. Logo mudar apenas esse helper, como o mecanismo descreve, permite cauda com report,
  `pending_flush` vazio, fence stub e selo dentro do commit: o ciclo de 7.5.19 reaparece. A frase final do rascunho exige
  a ordem correta, mas atribui a consulta ao método errado e deixa essa ligação sem contrato.
  **Fecha quando:** o fechamento especificar como reports abertos participam do predicado de flush antes de
  `SignalFence`, além do predicado de sincronização; compatibilizar a guarda antes/depois de `CommitAsyncFlushes`.
  Testar com o `FenceManager` real e decisões de produção: só report aberto, nenhum outro cache pendente,
  `WaitPendingFences(true)` e `Drain`, além de WFI/condicional; mutação que omite o report aberto da decisão prévia
  deve falhar por asserção, com resgate da espera. Cauda sem report continua sem criar pacote no commit.
- **[B] 7.5-B5: Reset entre reports não tem representação de época definida.** Verificado: `sample_segments.h`,
  `Packet`, guarda uma única `epoch`; `Ledger::Reset` descarta a cauda e incrementa a época; `Totals::Complete` zera
  apenas ao trocar a época do pacote. `SamplesStreamer::ResetCounter` também libera as referências da cauda.
  Com reports agora abertos, `draw(5), R1, Reset, draw(7), R2` precisa preservar R1=5 e R2=7. Manter Reset como hoje
  perde as fatias de R1; somar um único prefixo com um único carry não representa esse corte. O teste solicitado
  não substitui a decisão de contrato.
  **Fecha quando:** definir a fronteira de época e a posse das referências/reports no Reset (por exemplo, selar o
  trabalho reportado antes de mudar de época, ou representar explicitamente cortes), incluindo CPU, GPU e carry.
  Cobrir a sequência acima, Reset sem draw, pacote anterior ainda em voo e mutações que apaguem R1 ou mantenham
  seu carry em R2. A escolha da solução fica com o planejador.
- **[B] 7.5-B6: o snapshot por slice não define o valor do report sem slice.** Verificado: hoje `Checkpoint` chama
  o redutor mesmo com `count=0` e reserva snapshot de um `u64`. O desenho troca isso por um valor por slice, mas
  exige report na posição zero e reports repetidos sem slice. Antes do primeiro draw ou logo depois de Reset,
  não existe elemento do prefixo para ler; no limite de 256 slices também é preciso distinguir posição de fim
  de índice de elemento. **Fecha quando:** fixar a convenção de posições/offsets e o armazenamento do valor de
  entrada (carry ou zero da época), capacidade/alinhamento de snapshot e downloads, para zero a 256 slices.
  Casos CPU/GPU: report inicial zero, report vazio após pacote com carry não zero, dois reports sem draw e
  último report no limite; mutações de offset e de carry precisam derrubar esses casos.
- **[D] 7.5-D7: limitar slices não limita reports.** (Verificado) reports repetidos não acrescentam slices, mas
  a lista proposta cresce; a pressão de 256 deixa de limitar esse armazenamento. Alternativa: orçamento explícito
  para reports e selo por essa pressão, preservando o mesmo valor para posições repetidas e drenando sem locks.
- **[D] 7.5-D8: custo e tamanho do passo 1.** (Verificado) `buffers` e `downloads` usam `MaxPackets`, e
  `MaxBanks=MaxPackets+2`; `SamplesQueryBank::BANK_SIZE` continua 256. Não encontrei um limite independente de oito
  nesses arrays. Aumentar para 64 aumenta também 10 para 66 query pools, resultados CPU, alocações Vulkan e metadados:
  128 KiB de samples não é o custo total. Alternativa: declarar esse total e medir os dois passos separadamente;
  esclarecer que o “Pare se” impede mudar a capacidade de cada banco, não o número de bancos já proposto.
  A lista livre só pode receber lugar após `cpu_done`, `gpu_done` e `published`; manter teste de geração e publicação.
- **[D] 7.5-D9: proteger o consumidor real e o diagnóstico de prefixos.** (Verificado) `SyncWrites` filtra reports
  reescritos/invalidados e `Complete` publica o valor final antes das operações; ambos hoje tratam um report.
  Alternativa: ampliar testes para vários reports no mesmo endereço, invalidação de um só, timestamps e condicional;
  comparar CPU/GPU em cada posição reportada, não apenas no último total do pacote. O desempenho do caminho por report
  deve ser medido no Ocarina andando e nos demais jogos que o exercitem, conforme `perf-ledger.md` 0/2.
- **Fora do diff:** nada novo; trata-se de desenho. Mecânicas em `history/mechanical-lot-2026-11-10.md` M5.2 e Perf.1.

**Respostas ao rascunho (verificado por leitura):** a nova regra pode ser segura com B4 resolvido; `HasPendingSync`
sozinho não fecha o ciclo. O limite de oito não está embutido nos arrays citados, mas a retenção até publicação continua
obrigatória. Em `c95aa82`, `SamplesStreamer::PresyncWrites` copia spans de `pending_sync`, calcula offsets de vários
reports e chama `queries_prefix_scan_pass->Run` quando há acumulação; confirma o agrupamento por sincronização, com
essa condição, não um dispatch incondicional. Isso não prova a nova implementação nem resolve Reset automaticamente.

**Rodou:** só leitura do desenho, contextos 7.5.19/23/26, código e harness de progresso; `git diff --check` documental.
**Não rodou:** harnesses, mutações, compilação ou jogo: nenhum código deste desenho existe; não se repetiram as
validações de M5. Windows e A/B permanecem devidos; nenhuma queda de custo foi medida nesta revisão.
Próximos ids: 7.5-B7 e 7.5-D10.

#### 7.5.29 Desenho fechado do passo 1: anel de 64 pacotes (planejador, 2026-11-10; sobre `e824966`)

Fecha **só o passo 1** de 7.5.27. O parecer 7.5.28 não tem [B] contra ele (os três são do passo 2); a deixa 7.5-D8 está
incorporada. Sem mecanismo que o revisor não tenha visto: segue ao codador sem delta. **O codador lê só esta seção.**
Classe contrato (mexe no orçamento de um streamer com espera), mudança pequena.

- **Problema (verificado em `vk_query_cache.cpp`, `SamplesStreamer`, e `sample_segments.h`; medido em 7.5.26):** um
  pacote ocupa um de `MaxPackets = 8` lugares até estar com `cpu_done`, `gpu_done` e `published`. Com um report por draw,
  a cada 8 reports `Drain` força um fence e bloqueia até a publicação: ~2.400 vezes por segundo no Ocarina, 44% da thread
  de trás em `PrepareCounter`.
- **Mecanismo:**
  1. `VideoCommon::Samples::MaxPackets` passa de 8 para **64**. Tudo o que hoje se dimensiona por ele acompanha:
     `buffers`, `downloads`, e `MaxBanks = MaxPackets + 2`.
  2. `Ledger::Seal` deixa de procurar o lugar livre com dois laços (seriam 64 × 64 por selo, 19 mil vezes por segundo):
     o `Ledger` guarda os lugares ocupados numa máscara de 64 bits. Um lugar só volta à máscara em `Retire`, isto é,
     com as três condições de `Packet::Retirable`; nunca antes.
  3. Nenhuma outra regra muda: quem sela, quando drena (com o anel cheio), o que `Drain` espera.
- **Custo declarado (7.5-D8; verificado nos tamanhos):** de 10 para 66 query pools de 256 queries (`SamplesQueryBank`),
  cada um com 2 KiB de resultados na CPU; de 8 para 64 pares de buffers de dispositivo (2 KiB de `samples` e 8 B de
  `snapshot`); metadados na mesma proporção. Ordem de centenas de KiB. Criados uma vez, na construção do streamer.
- **Dono, thread e lifetime:** não muda.
- **Não muda:** o valor de nenhum report; a capacidade de cada banco (256); `MaxSlices`; as regras de selo de 7.5.23; a
  espera forçada de 7.5.19; `cpu_only`.
- **Testes (`tools/query-segments-harness`, `tools/query-publication-harness`):** os casos que hoje dependem de 8
  passam a usar a constante; dreno exatamente com o anel cheio e não antes; lugar devolvido só depois de publicado, e
  reutilizado; dois pacotes em voo nunca dividem lugar (com 64 selos seguidos e retiradas fora de ordem de publicação);
  geração de banco continua validada. Mutações, por asserção, controle 0: lugar devolvido antes de `published`; máscara
  que não marca o lugar no selo; dreno com o anel em 63; dreno nunca.
- **Medidas e validação:** os dois harnesses com `run.sh`, `gpu.sh`/`fence.sh` e mutações; `msvc-check` com
  `--all-lines -- src/video_core/renderer_vulkan/vk_query_cache.cpp`. **Windows:** Ocarina andando ~30 s, perfil `base`,
  `tools/perf-report` com a janela dita: drenos por segundo, fences e submits por quadro, `PrepareCounter`, `other busy`,
  FPS; triagem com `EDEN_QUERY_SEGMENT_VALUES=1` (zero divergência). FE na praça contra a âncora: o saldo de
  `perf-ledger.md` 2 não pode piorar. Esperado (hipótese): drenos de ~2.400 para ~300 por segundo.
- **Deixas do revisor:** 7.5-D8 incorporada (custo total acima; o "Pare se" é sobre a capacidade de cada banco, não o
  número deles; lugar só volta depois das três condições). 7.5-D7 e 7.5-D9 são do passo 2 (7.5.30).
- **Pare se:** algum caminho depender de `MaxPackets` caber em menos de 64 (índice de 3 bits, array fixo fora dos
  citados); a capacidade de um banco tiver de mudar; o harness de progresso travar com 64 (seria um limite que o 8 escondia).

#### 7.5.30 Delta do passo 2: respostas a 7.5-B4, B5 e B6 (planejador, 2026-11-10; sobre `e824966`; volta ao revisor como delta)

Os três bloqueantes de 7.5.28 são aceitos; nenhum é contestado. Este é o texto que muda no passo 2 de 7.5.27; o resto do
rascunho vale. **Não vai ao codador antes do parecer do delta, nem antes de o passo 1 ser medido** (se o passo 1 bastar
para o Ocarina ficar jogável, o passo 2 espera a rodada de otimização).

- **7.5-B4, o predicado de flush (verificado em `fence_manager.h`, `SignalFence` e `ShouldFlush`, e em `query_cache.h`,
  `CommitAsyncFlushes` e `HasUncommittedFlushes`):** o fence decide se é stub por `HasUnsyncedQueries` **antes** do commit.
  Então `SamplesStreamer::HasUnsyncedQueries` passa a ser "há pacote em `pending_flush` **ou há report na cauda
  aberta**", e `HasPendingSync` o mesmo com `pending_sync`. Com isso, na ordem de `SignalFence`: `ShouldFlush` vê o report
  aberto e o fence não é stub; `CommitAsyncFlushes` → `NotifyWFI` → `PresyncWrites` sela a cauda **porque ela tem report**;
  o pacote nasce dentro do commit de um fence que já vai submeter. A guarda "born inside a fence commit" de
  `CommitAsyncFlushes` continua coerente: a máscara de antes já tem o streamer. Cauda sem report: os dois predicados dão
  falso e nada sela, como hoje. Teste com o `FenceManager` real (`query-publication-harness`, `fence.sh`): só report
  aberto e nenhum outro cache pendente; `WaitPendingFences(true)`; `Drain`; WFI e o consumidor condicional. Mutação: o
  report aberto fora de `HasUnsyncedQueries` tem de cair por asserção (com o resgate da espera do harness), não por travar.
- **7.5-B5, `Reset` entre reports:** `ResetCounter` com report na cauda **sela primeiro** (o mesmo `Checkpoint` de
  hoje, com dreno antes se o anel estiver cheio, como `WriteCounter` faz) e só então descarta e troca a época. A cauda
  sem report é descartada como hoje. Um pacote continua com uma época só, e `Totals` e o `carry` não mudam. Custo: um
  pacote por `Reset` que vem depois de um report, no máximo o de hoje. Casos: `draw(5), R1, Reset, draw(7), R2` publica 5
  e 7; `Reset` sem draw; `Reset` com o pacote anterior ainda em voo. Mutações: `Reset` que apaga R1; `carry` de R1 em R2.
- **7.5-B6, convenção de posições:** o `snapshot` de um pacote tem **`MaxSlices + 1` valores**. O valor 0 é a **entrada**
  do pacote (o `carry` de entrada, ou zero quando o pacote abre uma época); o valor `k` é a entrada mais os `k` primeiros
  slices. Um report guarda `k` = slices encerrados no pacote antes dele, de 0 a 256, e lê `snapshot[k]`
  (`ReportOffset = k × 8`). Report antes do primeiro draw lê o valor 0; dois reports sem draw entre eles têm o mesmo
  `k`. O `carry` de saída é `snapshot[count]`. O buffer de `snapshot` e o de `downloads` do diagnóstico crescem para
  `(MaxSlices + 1) × 8` bytes. Na CPU, `Totals::Complete` dá os mesmos valores parciais. Casos CPU e GPU: report inicial
  zero; report vazio depois de pacote com `carry` não zero; dois reports sem draw; último report com 256 slices.
- **7.5-D7 incorporada:** orçamento de reports por pacote igual a `MaxSlices + 1`; ao atingi-lo, o report sela por
  pressão, pelo mesmo caminho de hoje. **7.5-D9 incorporada:** casos com vários reports no mesmo endereço, um deles
  invalidado ou reescrito, e com timestamp; o diagnóstico `EDEN_QUERY_SEGMENT_VALUES=1` compara CPU e GPU em cada posição
  reportada.


#### 7.5.31 Parecer do delta de 7.5-B4, B5 e B6 sobre `e2992db` (revisor, 2026-11-10)

**Veredito:** aprovado. [B] abertos neste desenho: nenhum. 7.5-B4, 7.5-B5 e 7.5-B6 fechados no desenho;
a implementação e suas mutações ainda serão revisadas no diff.

Escopo: somente o delta 7.5.30 e seus efeitos sobre 7.5.27. O passo 1 permanece fechado em 7.5.29; o passo 2 espera
sua medida e o fechamento do planejador. Leitura na árvore `d4cc6a0`: o commit posterior ao solicitado trata do S13,
sem alterar os caminhos examinados. Nenhuma mecânica nova incluída.

- **7.5-B4 atendido (verificado por leitura):** o novo `HasUnsyncedQueries` inclui reports abertos antes de
  `FenceManager::SignalFence` consultar `ShouldFlush`; `HasPendingSync` faz o presync selar esses reports no commit.
  Em `query_cache.h`, `HasUncommittedFlushes` e a máscara `before` consultam o mesmo predicado. Assim, o pacote pode
  nascer no commit sem aparecer como trabalho inesperado e sem viajar num fence stub. Pacotes já selados continuam
  contados por `pending_flush`. Cauda sem report não provoca selo, inclusive quando outro streamer dispara o presync.
  WFI e o consumidor condicional chamam `NotifyWFI`, portanto também tornam os reports disponíveis pelo caminho
  existente; não precisam antecipar a publicação CPU. O teste e a mutação que retiram o report aberto da decisão
  prévia são os critérios corretos para a implementação.
- **7.5-B5 atendido (verificado por leitura):** selar antes do Reset conserva os spans e reports da época antiga no
  pacote imutável; só a cauda sem report é descartada. `Ledger::Reset` troca a época, `Totals::Complete` zera ao trocar
  a época do pacote e o redutor recebe `reset_epoch` quando ela muda. Isso representa R1=5 e R2=7 na sequência pedida,
  sem exigir duas épocas num pacote. Os valores parciais de cada report ainda precisam ser produzidos por Complete,
  como explicitado no item B6 do delta; preservar Totals significa preservar o acumulador entre pacotes, não deixar
  sua API atual de um único resultado como a implementação final.
- **7.5-B6 atendido (verificado por leitura):** as 257 posições separam entrada e resultados após cada slice.
  `snapshot[0]` vale carry ou zero da época, `snapshot[k]` cobre k slices e a saída é `snapshot[count]`; o report vazio
  não acessa elemento inexistente e o report depois do slice 256 cabe. Snapshot e download com 2056 bytes cobrem o
  último `u64`, em offset 2048. O redutor precisa gravar a entrada também com count zero. CPU/GPU, carry não zero,
  report repetido e limite de capacidade estão nos casos exigidos.
- **7.5-D7/D9 incorporadas (verificado):** orçamento de 257 reports limita a lista mesmo sem draws; comparação por
  posição reportada protege prefixos intermediários, e os casos de reescrita/invalidação/timestamp foram mantidos.
- **[D] 7.5-D10:** o ponteiro de harness em 7.5.30 aponta `query-publication-harness/fence.sh`, que compila
  `fence_manager_deferred.cpp` e `fence_shutdown.cpp`, não a simulação de presync/commit dos segmentos.
  Evidência: os scripts atuais e `query-segments-harness/progress.cpp`. Alternativa: colocar os novos casos no
  harness de progresso, executado por `query-segments-harness/run.sh`, usando decisões de produção para ambos os
  predicados e o selo; conservar `fence.sh` como regressão adicional. O nome do script não substitui essa cobertura.
- **[D] 7.5-D11:** o novo Drain no Reset merece caso de reentrada. (Verificado) `Drain` chama `SignalFence`, cujo
  commit volta a `PresyncWrites`; com reports abertos, esse presync agora pode selar a própria cauda que Reset queria
  selar. Alternativa: explicitar no fechamento o invariante que reserva capacidade para a cauda e reavaliar seu estado
  após Drain, evitando selo duplicado ou tentativa de selar o anel cheio. Testar Reset junto ao limite, com reports
  pendentes e publicação atrasada; não esperar segurando lock necessário ao fencing. Os chamadores diretos atuais
  `RasterizerVulkan::ResetCounter` e `QueryCacheBase::CounterReset` não adquirem lock nesse caminho.
- **Fora do diff:** nada novo. Não reabri o passo 1 nem os demais itens.

**Rodou:** só leitura do delta, parecer anterior, predicados, Reset, redutor, consumidores e scripts dos harnesses;
`git diff --check` documental. **Não rodou:** testes, mutações, build ou jogo, pois este delta é desenho e não há
implementação nova a executar. Nenhum ganho de desempenho foi medido. A medida do passo 1 continua sendo condição
para decidir a execução do passo 2; a aprovação não autoriza dispensar esse requisito.
Próximos ids: 7.5-B7 e 7.5-D12.

#### 7.5.32 Desenho fechado do passo 2: muitos reports por pacote (planejador, 2026-11-10; sobre `e71294a`)

Substitui, para o passo 2, o rascunho 7.5.27 e o delta 7.5.30; responde aos pareceres 7.5.28 e 7.5.31 (sem [B] aberto).
**O codador lê só esta seção.** Classe contrato. **Entra depois do passo 1 (7.5.29) no `dev`, em commits separados**, para
que os dois possam ser medidos um contra o outro (o passo 1 sozinho roda na árvore Pai, `vibeden.ps1 pai -Commit <sha>`).

- **Decisão de ordem (planejador, com o usuário sem poder rodar o jogo em 2026-11-10):** 7.5.30 dizia para medir o passo 1
  antes de codar o passo 2. O passo 2 passa a ser implementado já, sem esperar a medida, porque o que ele tira (um render
  pass interrompido e um dispatch de compute **por draw**) o passo 1 não toca, e o Ocarina está a ~7 FPS. A medida
  separada continua obrigatória antes do `main`; se o passo 2 não mostrar ganho sobre o passo 1, ele sai.
- **Problema (verificado em `vk_query_cache.cpp`, `SamplesStreamer::WriteCounter` e `Checkpoint`):** cada report sela um
  pacote: sai do render pass, grava barreira e `CopyQueryPoolResults` por span e roda um dispatch
  (`QueriesSegmentSumPass::Run`). No Ocarina são ~19 mil por segundo, um por draw (7.5.26).
- **Mecanismo:**
  1. **O report não sela.** `WriteCounter` encerra o slice ativo e acrescenta à cauda aberta um registro
     `(índice da query, k)`, com `k` = slices já encerrados na cauda (0 a `MaxSlices`). Não há `Checkpoint` nem dreno ali,
     salvo o item 4.
  2. **Quem sela:** a pressão de slices, como hoje; e uma **sincronização, se e só se a cauda tem report**. Para isso
     `SamplesStreamer::HasUnsyncedQueries` passa a ser "há pacote em `pending_flush` ou há report na cauda", e
     `HasPendingSync` o mesmo com `pending_sync`. Na ordem de `FenceManager::SignalFence`: `ShouldFlush` lê o predicado
     antes do commit, então o fence não é stub; `CommitAsyncFlushes` → `NotifyWFI` → `PresyncWrites` sela a cauda. Cauda
     sem report: os dois predicados dão falso e nada sela, mesmo quando outro streamer dispara o presync.
  3. **O que o selo produz:** as cópias de resultados por span, como hoje, e **um** dispatch que grava no `snapshot` do
     pacote `MaxSlices + 1` valores: o valor 0 é a entrada (o `carry`, ou zero quando o pacote abre uma época; gravado
     também com zero slices); o valor `k` é a entrada mais os `k` primeiros slices. O `carry` de saída é
     `snapshot[count]`. Cada report lê `snapshot[k]`: `ReportOffset` vira `k × 8`. `snapshot` e o `download` do
     diagnóstico crescem para `(MaxSlices + 1) × 8` bytes. `Complete` produz os mesmos parciais na CPU, um por report,
     e marca cada query; `Totals` continua sendo o acumulador entre pacotes.
  4. **Orçamento de reports por pacote:** `MaxSlices + 1`. Ao atingi-lo, o próximo report sela por pressão antes de se
     registrar, pelo caminho de hoje (dreno se o anel estiver cheio, depois `Checkpoint`).
  5. **`ResetCounter` com report na cauda sela primeiro** e só então descarta e troca a época; cauda sem report é
     descartada como hoje. **Invariante (7.5-D11):** o dreno que precede esse selo chama `SignalFence`, cujo commit
     volta a `PresyncWrites` e pode selar a própria cauda. Por isso `Reset` (e o item 4) **reavalia a cauda depois do
     dreno**: sela só se ela ainda tiver report e houver lugar no anel; nunca sela duas vezes nem com o anel cheio. Nada
     espera segurando lock de que o fencing precise (os chamadores `RasterizerVulkan::ResetCounter` e
     `QueryCacheBase::CounterReset` não seguram lock nesse caminho; confirmar).
  6. **`SyncWrites`** percorre os reports de cada pacote, com o filtro de reescrito e invalidado por report, e copia
     `snapshot[k]` para o endereço de cada um.
  7. **Contadores sob `BackStats::Enabled()`**, na linha `Sample segments`: reports por segundo ao lado dos pacotes, e
     selos por sincronização.
- **Dono, thread e lifetime:** os de 7.5.23. A lista de reports é do `Ledger` enquanto a cauda está aberta e do pacote,
  imutável, depois do selo.
- **Não muda:** o valor publicado de cada report; `MaxSlices`; o anel e o dreno do passo 1; a espera forçada de 7.5.19;
  a regra "cauda sem report não sela"; TFB e primitivas.
- **Testes:**
  - **no harness de progresso** (`tools/query-segments-harness`, `progress.cpp`, pelo `run.sh`; 7.5-D10), com as decisões
    de produção para os dois predicados e o selo: só report aberto e nenhum outro cache pendente; `WaitPendingFences(true)`;
    `Drain`; WFI e o consumidor condicional; cauda sem report com outro streamer pendente (não sela);
  - valores: N reports num pacote iguais aos de N pacotes de um report (oráculo: o caminho de hoje); report inicial zero;
    report vazio depois de pacote com `carry` não zero; dois reports sem draw; report com 256 slices; o 258º report sela;
    `draw(5), R1, Reset, draw(7), R2` publica 5 e 7; `Reset` sem draw; `Reset` com pacote anterior em voo; `Reset` com o
    anel cheio, reports pendentes e publicação atrasada (7.5-D11); vários reports no mesmo endereço, um invalidado, um
    reescrito, um com timestamp; CPU e GPU iguais em cada posição (`EDEN_QUERY_SEGMENT_VALUES=1`, `gpu.sh`);
  - `fence.sh` do `query-publication-harness` continua como regressão;
  - mutações, por asserção (com o resgate de espera do harness, nunca por travar), controle 0: report aberto fora de
    `HasUnsyncedQueries`; fora de `HasPendingSync`; selo em toda sincronização; `ReportOffset` sempre zero; prefixo sem a
    entrada; entrada não gravada com zero slices; `Reset` que apaga R1; `carry` de R1 em R2; selo duplo depois do dreno;
    report que não encerra o slice; orçamento de reports ignorado.
- **Medidas e validação:** os harnesses acima e `msvc-check` com
  `--all-lines -- src/video_core/renderer_vulkan/vk_query_cache.cpp src/video_core/renderer_vulkan/vk_compute_pass.cpp`.
  **Windows:** Ocarina andando ~30 s, três braços: antes dos dois passos, só o passo 1, os dois. `tools/perf-report` com a
  janela dita: reports e pacotes por segundo, drenos, fences e submits por quadro, `PrepareCounter`, `other busy`, FPS.
  Triagem `EDEN_QUERY_SEGMENT_VALUES=1` no Ocarina e no FE (zero divergência). FE na praça contra a âncora
  (`perf-ledger.md` 2). Imagem: nada que dependa de oclusão pode mudar (objetos sumindo ou piscando seriam o sinal).
- **Deixas do revisor:** 7.5-D7 incorporada (item 4). 7.5-D9 incorporada (testes de endereço repetido, invalidação,
  timestamp e comparação por posição). 7.5-D10 incorporada (os casos vão no harness de progresso; verificado pelo
  revisor nos scripts, não reli). 7.5-D11 incorporada (invariante do item 5 e o caso de `Reset` no limite).
- **Pare se:** o jogo precisar do valor de um report antes da sincronização seguinte e o caminho de hoje o entregava (um
  consumidor que lê sem passar por `NotifyWFI`); a reavaliação depois do dreno pedir um lock novo; o redutor não puder
  gravar 257 valores num dispatch.

#### 7.5.33 Relato: passo 1, anel de 64 pacotes (codador, 2026-11-10; `7a2499b..f976522`)

Pedido: 7.5.29, classe contrato. Um commit de código (`f976522`). Nada do passo 2 (7.5.32) e nenhuma regra de selo mudou.

- **`MaxPackets` 8 → 64** (`sample_segments.h`). O que o `vk_query_cache.cpp` dimensiona por ele acompanha sem tocar no arquivo:
  `MaxBanks = MaxPackets + 2` (66 bancos de 256 queries), `buffers` e `downloads` (64 cada). A capacidade de um banco (256) não mudou.
- **Máscara no `Ledger`** (`used`, 64 bits): `Seal` pega o lugar livre mais baixo (`std::countr_one`), marca o bit e,
  se a máscara estiver cheia com orçamento livre, lança `logic_error` (invariante; o orçamento de pacotes é conferido antes).
  O bit só é limpo em `Retire`, ao tirar o pacote da frente, isto é, com `Packet::Retirable` (CPU, GPU e publicação). `static_assert`
  de que `MaxPackets <= 64`.
- **Pare se (conferido):** nenhum caminho de produção depende de `MaxPackets` caber em menos de 64 (índices são `size_t`;
  `buffers`, `downloads`, `bank_pool` são `std::array` dimensionados pela constante: `vk_query_cache.cpp:155, 474, 483, 487`;
  `vk_compute_pass.cpp` só usa `MaxSlices`). A capacidade de um banco não mudou. O harness de progresso não travou.
  **Um limite escondido pelo 8 achei no harness da GPU, não na produção:** `tools/query-segments-harness/gpu.cpp` modela
  o snapshot do pacote `b` em `b * 256` de um buffer fixo de 2048 bytes (o streamer tem um buffer por lugar,
  `vk_query_cache.cpp:201-203`). Com 64 lugares dava SIGSEGV. O buffer passa a ter `max(2048, MaxPackets * 256)` bytes. Lacuna local, sem contrato.
- **Casos que dependiam de 8** (`query_segments.cpp`, `progress.cpp`): passam a usar a constante. O caso de pressão sem reports
  rodava 9000 slices (35 pacotes) e deixaria de drenar; agora roda `2 * MaxPackets * MaxSlices + 1000`. O caso do "nono pacote"
  virou "pacote além do anel".
- **Casos novos:** (a) dreno exatamente com o anel cheio e não com 63 (estendi o caso do orçamento, `Prepare` com 63 não
  drena); (b) `Sample ring slots go back only after the three conditions and are reused`: lugar de pacote com CPU e GPU prontos e
  sem publicação não é entregue a um selo novo, mesmo com o anel meio vazio; 64 em voo têm 64 lugares distintos; o 65º é
  recusado; sai em ordem; os dois lugares devolvidos são os mais baixos livres e reusados; (c) `Sample in-flight packets never share a ring
  slot...`: 20 000 selos com conclusão fora de ordem de um subconjunto aleatório, cada um conferindo que nenhum lugar é
  de dois pacotes. O `Seal` que deve passar é capturado e afirmado como resultado não vazio, não como exceção: o executor de
  mutações não conta exceção escapada como derrubada por asserção.

**Medido (eu, uma rodada cada).**
- `tools/query-segments-harness/run.sh`: `-O2`, ASan+UBSan e TSan, ordem declarada e sementes 11 e 12 (9 execuções):
  13 casos / 1 410 691 asserções por execução (a soma varia só com o gerador aleatório do caso novo); progresso: 7 casos / 40.
  `gpu.sh` (lavapipe, llvmpipe LLVM 20.1.2): 2 casos / 21 203, igual à base.
- `mutants.py`: **25 de 25 derrubadas por asserção** (eram 21), controle 0 de 13. Quatro novas:
  `drain-with-ring-at-63`, `slot-mask-not-marked-at-seal`, `slot-mask-not-released`, `slot-freed-before-publication`. A
  última só cai com o anel meio vazio (com o anel cheio o orçamento de pacotes lança antes da máscara): por isso o
  primeiro bloco do caso (b). Os pedidos "dreno nunca" e "lugar devolvido antes de `published`" já eram cobertos por
  `packet-budget-not-drained` e `free-before-publication`, mais a nova `slot-freed-before-publication` (a máscara, não a retirada).
- `query-publication-harness`: `run.sh` (9 × 6 casos / 21) e `fence.sh` (as 6 rodadas, 11 casos / 846 a 911) passam. O
  `mutants.py` de lá derruba 16 (1 + 4 + 11) e **`flags-or-not-atomic` sobrevive**; **conferido na base `7a2499b`: sobrevive igual**,
  então não é desta entrega (esse harness nem inclui `sample_segments.h`). Fica registrado como item aberto do harness.
- `msvc-check 7a2499b`: 2 verificados, 0 achados; `--all-lines -- vk_query_cache.cpp`: 1 verificado, 0 achados.

**Não compilou na nuvem:** `vk_query_cache.cpp` (o `msvc-check` analisou a sintaxe; ele só mudou de tamanho de arrays, sem edição).
**Só o Windows confirma (7.5.29):** Ocarina andando ~30 s, perfil `base`, `tools/perf-report` com a janela dita: drenos por segundo
(hipótese: de ~2 400 para ~300), fences e submits por quadro, `PrepareCounter`, `other busy`, FPS; triagem com
`EDEN_QUERY_SEGMENT_VALUES=1` (zero divergência); FE na praça contra a âncora (`perf-ledger.md` 2: o saldo não piora).
**Custo declarado (não medido):** 66 pools de 256 queries (2 KiB de resultados cada na CPU) e 64 pares de buffers de dispositivo
(2 KiB `samples` + 8 B `snapshot`) criados uma vez na construção do streamer; ordem de centenas de KiB.

#### 7.5.34 Relato: passo 2, muitos reports por pacote (codador, 2026-11-10; `2261a3f..3af9926`)

Pedido: 7.5.32, classe contrato, em commit separado do passo 1. Um commit de código (`3af9926`); as peças dependem umas das outras
(contrato do `Ledger`, redutor, adaptador, harness), então não dividi. Não mexi em `MaxSlices`, no anel nem na regra "cauda sem
report não sela".

**O que mudou.**
- **`sample_segments.h`.** `Report {query, slices, absolute}` e `MaxReports = MaxSlices + 1`. O `Ledger` tem uma lista de reports na cauda
  (`AddReport`, `TailHasReport`, `TailReports`, `ReportsFull`); `Seal()` a passa ao pacote, que a guarda imutável (`Packet::reports`,
  no lugar de `Packet::report`). `Seal(report)` continua aceitando um report e o põe no fim da cauda (a forma dos casos antigos).
  `Ledger::Reset` com report não selado lança (nada falha em silêncio). `Totals::Complete` preenche o valor de cada report (o total
  depois dos `slices` primeiros, a partir do `carry` da época) e devolve o total do fim do pacote.
- **Predicados e selos (helpers de produção, os mesmos que o harness de progresso executa).** `SyncPending` e `FlushPending` dão
  verdadeiro também com report na cauda; `FlushPending` é o que `HasUnsyncedQueries` responde ao `ShouldFlush`, antes do commit, e por
  isso o fence é real. `Presync` sela se, e só se, a cauda tem report **e há lugar no anel**; `PrepareReport` (o `WriteCounter`)
  sela só com a cauda em `MaxReports`; `SealReportsForReset` (o `ResetCounter`) sela antes do descarte, reavalia a cauda depois do dreno
  e sela uma vez. `ReportsToSync` escolhe o que o `SyncWrites` grava.
- **Redutor** (`queries_segment_sum.comp`): grava `count + 1` entradas no `snapshot`; a 0 é a entrada (o `carry`, ou zero na primeira do
  epoch; gravada também com zero slices) e a `k` é a entrada mais os `k` primeiros slices; o `carry` de saída é a última. O
  `snapshot` e o download do diagnóstico crescem para `MaxReports * 8` bytes (`vk_compute_pass.cpp`, `vk_query_cache.cpp`).
- **Adaptador** (`vk_query_cache.cpp`): `WriteCounter` não chama `Checkpoint`; `Complete` marca cada query com o valor do seu report; o
  diagnóstico `EDEN_QUERY_SEGMENT_VALUES=1` compara CPU e GPU em cada posição de report e no fim do pacote; o `SyncWrites` copia
  `snapshot[k]` por report. Contadores novos sob `BackStats::Enabled()` na linha `Sample segments (7.5.32)`: reports/s, pacotes
  por sincronização, por lista de reports cheia, por `Reset`, por limite de 256 slices e por bloqueio de banco, e os drenos.

**Decisões locais (lacunas, não de contrato).**
- `Presync` **não sela com o anel cheio** (`InFlight() < MaxPackets`). É a leitura literal de "nunca sela ... com o anel cheio" (item 5):
  o dreno que enche o anel roda a sincronização do seu fence antes de esperar, e um `Seal` ali lançaria. A cauda espera o dreno e
  quem drenou (`Prepare`, `PrepareReport`, `SealReportsForReset`) a reavalia.
- No `Reset` com reports, a cauda **inteira** vai ao pacote, inclusive os slices depois do último report. É inofensivo (cada report
  lê o seu prefixo, a época troca e o pacote libera as referências ao completar), e evita um descarte parcial.
- A escolha do `SyncWrites` virou função pura (`ReportsToSync`) para ser testada no harness, que não compila o adaptador: reports
  reescritos ou invalidados saem; entre dois no mesmo endereço, só o mais recente grava (**um** `vkCmdCopyBuffer` leva os valores
  de um pacote e a especificação proíbe regiões de destino sobrepostas); todos os não pulados recebem `IsHostSynced`. Em regra o
  `IsRewritten` já os separa; isto é a defesa.
- O nome `sample_packets_report` saiu da linha de estatísticas (não há mais pacote "por report").

**"Pare se" (conferido por leitura; nenhum valeu).**
1. *Consumidor que lê um report antes da sincronização seguinte.* `QueryCacheBase::AccelerateHostConditionalRendering` chama
   `NotifyWFI` nos três modos que leem valor (`Conditional`, `IfEqual`, `IfNotEqual`); `NotifyWFI` passa a selar a cauda com
   report (`HasPendingSync`), então o snapshot existe quando ele lê. O valor em memória do guest sai de uma operação do fence que só
   roda depois do `Pop`, como antes. Não achei leitor sem `NotifyWFI`.
2. *Lock novo.* A reavaliação depois do dreno não toma lock: `Maxwell3D::ProcessCounterReset` → `RasterizerVulkan::ResetCounter` →
   `QueryCacheBase::CounterReset` não seguram lock (como o `Query` → `CounterReport` → `WriteCounter`, que já drenava).
3. *O redutor não gravar 257 valores num dispatch.* Grava: o caso do harness com pacotes de 256 slices confere as 257 entradas na GPU.

**Medido (eu, uma rodada cada; `2261a3f` como base).**
- `query-segments-harness/run.sh`: `-O2`, ASan+UBSan, TSan, ordem declarada e sementes 11 e 12 (9 execuções): **24 casos / 1.428.282
  asserções** por execução (eram 13 / 1.410.691); progresso **12 casos / 77** (eram 7 / 40). `gpu.sh` (lavapipe, LLVM 20.1.2):
  **3 casos / 22.540** (eram 2 / 21.203).
- Casos novos (unidade): valores por posição (zero inicial, report vazio com `carry`, dois sem draw, fim do pacote); N reports
  num pacote contra N pacotes de um (oráculo: o caminho antigo, 3 sementes, ~1.000 reports cada); 256 slices e as 257 posições; o 258º
  report sela antes; o report encerra o slice; `draw(5), R1, Reset, draw(7), R2` publica 5 e 7; `Reset` sem report não sela nem
  drena; `Reset` com pacote em voo; `Reset` com o anel cheio e a sincronização do dreno selando a cauda ou não (7.5-D11: uma vez só, nunca
  em anel cheio); os predicados e o `Presync` (com a cauda sem report, com report, com o anel cheio); a escolha do `SyncWrites` (endereço
  repetido, pulado, o mais recente). Progresso: os cinco cenários do desenho (report só na cauda e o fence real; `WaitPendingFences(true)`;
  dreno com anel cheio; WFI sem fence; cauda sem report com outro streamer pendente). GPU: o redutor contra a CPU em cada posição de report,
  e 300 reports num pacote além do orçamento.
- `mutants.py`: **42 de 42 derrubadas por asserção** (eram 25), controle 0 de 24. 17 novas, mais uma reescrita (`old-report-endpoint` virou
  `report-offset-always-zero`) e as duas do harness de progresso reescritas para o novo predicado (`sync-seals-open-tail`,
  `open-tail-counts-as-pending-sync`). As novas:
  - selo e predicados: `sync-seals-every-tail`, `sync-seals-into-full-ring`, `report-open-not-sync-pending`, `report-open-not-flush-pending`;
  - `Reset`: `reset-erases-reports`, `reset-keeps-carry`, `reset-seals-twice-after-drain`, `reset-not-drained`;
  - registro do report: `report-does-not-end-the-slice`, `report-budget-ignored`, `report-budget-not-drained`;
  - escolha do `SyncWrites`: `report-write-overlap-kept`, `report-write-skip-ignored`;
  - harness de progresso: `open-report-not-sync-pending`, `open-report-not-flush-pending` (o report aberto fora de cada predicado);
  - redutor: `gpu-entry-not-written` (entrada não gravada com zero slices), `gpu-prefix-without-entry`.

  Quatro só caem por asserção porque o teste captura a exceção que a mutação provoca (o executor não conta exceção escapada como
  derrubada): `reset-erases-reports`, `report-does-not-end-the-slice`, `report-budget-ignored` e `sync-seals-into-full-ring`.
- `query-publication-harness/fence.sh`: passa (9 × 6 casos / 21). Não rodei o `mutants.py` dele: não inclui `sample_segments.h` e
  tem o `flags-or-not-atomic` preexistente (7.5.33).
- `msvc-check 2261a3f`: 6 arquivos, **5 verificados, 1 não verificado, 0 achados**. O não verificado é `vk_compute_pass.cpp` (faltam os
  cabeçalhos SPIR-V gerados, `astc_decoder_comp_spv.h`); `--all-lines` em `vk_query_cache.cpp` e `vk_compute_pass.cpp`: 1 e 1, 0 achados.

**Não compilou na nuvem:** `vk_query_cache.cpp` (só a sintaxe pelo `msvc-check`), `vk_compute_pass.cpp` (nem isso: sem os cabeçalhos
gerados; a mudança é uma linha, o tamanho do `AddBuffer`), `back_thread_stats.cpp`. O redutor compila e roda no `glslangValidator`
e na lavapipe; o caminho `cpu_only` do adaptador só pela contabilidade da CPU do modelo.

**Só o Windows confirma (7.5.32, "Medidas e validação").** Ocarina andando ~30 s, perfil `base`, **três braços**: antes dos dois
passos, só o passo 1 (`f976522`, árvore Pai), os dois. `tools/perf-report` com a janela dita: reports e pacotes por segundo
(o relatório agora separa pacotes por sincronização, lista cheia, `Reset`, 256 slices, banco), drenos, fences e submits por quadro,
`PrepareCounter`, `other busy`, FPS. Triagem `EDEN_QUERY_SEGMENT_VALUES=1` no Ocarina e no FE (zero divergência; a linha traz
`reports=N`). FE na praça contra a âncora. Imagem: nada que dependa de oclusão pode mudar (objeto sumindo ou piscando seria o sinal).
Hipótese a derrubar: pacotes por segundo caem de ~19 mil para o número de fences; se o passo 2 não mostrar ganho sobre o passo 1, sai.

#### 7.5.35 Conferência do planejador sobre os relatos 7.5.33 e 7.5.34, e pontos para a revisão do diff (2026-11-10; sobre `5ef1b20`)

Leitura dos dois relatos, do `git diff --stat` de `7a2499b..3af9926` e de `Presync` em `sample_segments.h`; nenhum teste
repetido (contagens dos relatos e das linhas do `validation-log.md` batem; sem suspeita que peça teste profundo).

- **Passo 1 (`f976522`):** fiel a 7.5.29. O limite escondido pelo 8 apareceu só no harness da GPU, não na produção.
- **Passo 2 (`3af9926`):** fiel a 7.5.32, num commit só (as peças dependem umas das outras; declarado). Os três "Pare
  se" foram conferidos pelo codador por leitura.
- **Para o revisor olhar primeiro (decisões locais que tocam o contrato):**
  1. **`Presync` não sela com o anel cheio** (`TailHasReport() && InFlight() < MaxPackets`). É a leitura do item 5 de
     7.5.32, mas abre um caso que o desenho não descreve: uma sincronização chamada por um **consumidor** (o render
     condicional, por `NotifyWFI`) com o anel cheio não sela, e o valor do report ainda não existe no `snapshot`. O
     relato diz que quem drenou reavalia; falta ver o que o consumidor lê nesse instante e se ele pode chegar ali
     sem ter passado por um dreno.
  2. **Fence real sem pacote:** com report na cauda e o anel cheio, `HasUnsyncedQueries` dá verdadeiro (fence não é
     stub) e `Presync` não sela. Conferir que esse fence não deixa nada esperando e que a guarda "born inside a fence
     commit" continua coerente.
  3. **`ReportsToSync`:** entre dois reports do mesmo endereço num pacote, só o mais recente grava. Antes eram duas
     cópias em sequência e a última vencia; o resultado é o mesmo, mas a regra é nova.
  4. **`Reset` com report leva a cauda inteira ao pacote**, inclusive os slices depois do último report.
  5. **Cobertura da nuvem:** `vk_compute_pass.cpp` não passou nem pela análise de sintaxe (faltam cabeçalhos gerados); a
     mudança lá é o tamanho de um buffer. `vk_query_cache.cpp` e `back_thread_stats.cpp`, só sintaxe.
- **Fora da entrega (item aberto):** a mutação `flags-or-not-atomic` do `query-publication-harness` sobrevive também na
  base `7a2499b` (relato 7.5.33). Preexistente; `handoff-planner.md` 6.
- **Ferramenta de medida:** a linha de estatísticas passou a se chamar `Sample segments (7.5.32)` e ganhou reports por
  segundo e pacotes por origem; `tools/perf-report` continua lendo `PrepareCounter` e o span `query prepare`.

#### 7.5.36 Parecer do diff sobre `d71ac38` (revisor, 2026-11-10)

**Veredito:** bloqueado para o passo 2 (`2261a3f..3af9926`). [B] abertos: **7.5-B7 e 7.5-B8**.
**Passo 1 (`7a2499b..f976522`): aprovado**, sem [B], com Windows ainda devido.
Revisados fechamentos 7.5.29/32, relatos 7.5.33/34 e pontos 7.5.35.

- **[B] 7.5-B7:** WFI/consumidor e commit de fence podem deixar um report sem snapshot quando o anel está cheio.
  Evidência: `Samples::Presync` só sela com `InFlight() < MaxPackets`; `PrepareReport` só drena se a lista de reports
  estiver cheia. Sequência alcançável: 64 vezes report seguido de WFI, sem publicação concluída; o último WFI ocupa
  o 64º lugar sem drenar. Um novo report **sem draw** entra na cauda; o próximo `NotifyWFI` chama `Presync` mas não
  sela nem drena. `SyncWrites` só percorre `pending_sync`, que não contém esse report. Nenhum `PrepareCounter` é
  necessário entre esses comandos. `AccelerateHostConditionalRendering` chama esse WFI e depois lê o buffer pelo
  runtime: pode consumir o valor anterior. Se for um fence, `FlushPending` continua verdadeiro e o fence é real,
  mas `PushUnsyncedQueries` pode levar um lote vazio; a operação de publicação de `CounterReport` roda sem o
  `IsFinalValueSynced`, `FinishReport` retorna `NotFinal` e registra o erro em vez de publicar o valor. Um fence real
  e a guarda “born inside” não garantem que o report foi incluído: a máscara antes/depois continua igual.
  A sonda nova com os helpers reais confirmou report pendente fora de todo pacote após essa sincronização.
  **Fecha quando:** todo consumidor recebe o snapshot mais recente e todo fence que cobre a operação de report
  inclui seu trabalho antes da publicação, inclusive com o anel cheio; manter ausência de espera sob locks e
  ausência de fencing recursivo. Testar no harness de progresso **sem dreno imposto pelo teste**, com 64 selos
  por WFI, report sem draw e consumidor/fence em seguida, publicação atrasada e valor final verificável. As mutações
  devem detectar report deixado na cauda e operação publicada antes de o valor ficar final.
- **[B] 7.5-B8:** a deduplicação de `ReportsToSync` por endereço inicial não impede regiões de destino sobrepostas
  no comando de cópia novo. Evidência: dois reports não pulados nos endereços `A` e `A+4` são ambos selecionados;
  `SamplesStreamer::SyncWrites` usa tamanho 8 para ambos e `QueryCacheRuntime::SyncValues` agrupa a mesma página
  num único `CopyBuffer`: `[A,A+8)` e `[A+4,A+12)` se sobrepõem. `ReportSemaphore::Address()` passa o endereço sem
  impor alinhamento de 8/16, e o registro de reescrito em `CounterReport` compara só a chave inicial: não elimina
  esse caso. Antes eram comandos separados, um por pacote/report. A sonda nova confirmou a seleção dos dois.
  A regra [Vulkan, VUID-vkCmdCopyBuffer-pRegions-12482](https://docs.vulkan.org/spec/latest/chapters/copies.html#VUID-vkCmdCopyBuffer-pRegions-12482)
  proíbe que uma posição de memória pertença a mais de uma região de destino no comando.
  **Fecha quando:** a montagem dos comandos preserva a ordem e o resultado das escritas sobrepostas sem regiões
  inválidas no mesmo comando (ou prova e aplica uma restrição válida dos endereços guest). Testar endereços iguais,
  distintos disjuntos e parcialmente sobrepostos, incluindo pulado/reescrito, verificando regiões efetivamente
  emitidas e os bytes finais; deduplicar só por chave não satisfaz a condição.
- **[D] 7.5-D12:** o caminho comum de `SyncWrites` agora constrói mapa e vetores por pacote e percorre os reports;
  a economia esperada de dispatches é uma hipótese até medir o jogo. Alternativa: manter a medida em três braços
  de 7.5.32 e separar o custo por report/pacote do aumento de trabalho da cena; não há medida nova que demonstre
  violação do orçamento. O passo 1 continua medível sozinho em `f976522`.
- **Fora do diff:** `flags-or-not-atomic` continua uma lacuna preexistente do harness, conforme a contraprova na
  base registrada em 7.5.33; sem atribuição a esta entrega. B7/B8 vêm do comportamento novo do passo 2.

**Passo 1:** a máscara é marcada em `Seal`, liberada só em `Retire` após as três condições; o orçamento é
conferido antes do deslocamento de bit, inclusive com os 64 lugares ocupados. Arrays e bancos acompanham a
constante, e os testes cobrem lugar ainda não publicado e reutilização. Sem alteração da regra de selo nesse passo.

**Demais pontos do passo 2:** prefixos CPU/GPU incluem a entrada e os 257 valores possíveis; os tamanhos de
snapshot/download e descriptor range acompanham. `Reset` reavalia a cauda após o dreno sem lock novo, e levar
slices posteriores ao último report não altera o prefixo publicado nem carrega o valor para a época nova.
As decisões e mutações do harness de progresso são as de produção, mas o caso de anel cheio só verifica o dreno
explícito e deixa a cauda para outro fence: não prova o consumidor do B7. O teste de `ReportsToSync` confere
endereços iniciais distintos, sem conferir interseção de intervalos, deixando B8 descoberto.

**Rodou:** leitura de ambos os diffs, consumidores, fencing, publicação, adaptador, redutor, testes/mutações e registro;
sonda C++20 `-O2` contra `sample_segments.h` real, **2 cenários / 4 asserções**, confirmando as condições de B7/B8
(não são testes aprovando correção); consulta da regra Vulkan em `copy_buffer_common.adoc` do KhronosGroup/Vulkan-Docs;
`git diff --check` nas faixas e nos documentos. Contagens dos relatos conferidas, sem divergência.
**Não rodou:** nenhum harness, sanitizer, mutação ou análise de sintaxe já registrado para `f976522`/`3af9926`;
nenhum build Vulkan ou jogo. A sonda nova foi motivada pelos consumidores com anel cheio e pelas regiões parcialmente
sobrepostas; não executou fencing ou GPU. Os bloqueios são deduzidos pela ligação com os consumidores reais,
sem ocorrência atribuída aos jogos. Permanecem os limites de compilação e as medidas Windows de 7.5.33/34.

#### 7.5.37 Pedido: delta de 7.5-B7 e 7.5-B8 no passo 2 (planejador, 2026-11-10; sobre `453cc57`; classe contrato)

Os dois bloqueantes de 7.5.36 são aceitos sem contestação (7.5-B7 é o ponto 1 de 7.5.35; a sonda do revisor o
confirmou). O passo 1 está aprovado e não muda. **O codador lê esta seção e 7.5.32.** Volta ao revisor como delta.

- **7.5-B7, problema (verificado pelo revisor em `sample_segments.h`, `Presync` e `PrepareReport`; e em `query_cache.h`,
  `AccelerateHostConditionalRendering`):** com o anel cheio, um report entra na cauda sem dreno; a sincronização seguinte
  não sela (`InFlight() < MaxPackets` é falso) e o consumidor lê o valor anterior, ou um fence real publica a operação
  do report sem o valor final. Sequência: 64 vezes (report, WFI) sem publicação, mais um report sem draw, mais um WFI.
- **7.5-B7, decisão: reservar o lugar antes de aceitar o report.** Invariante novo do `Ledger`: **cauda com report implica
  lugar livre no anel.** Para isso:
  1. `PrepareReport` (o `WriteCounter`), antes de registrar um report: se o anel está cheio, **drena primeiro**, como o
     `WriteCounter` de antes do passo 2 fazia (mesmo lugar, sem lock, fora de commit de fence). Só então registra.
  2. Todo selo consome a cauda inteira (pressão de slices, lista de reports cheia, bloqueio de banco, `Reset`,
     sincronização), então nenhum pacote ocupa o lugar reservado enquanto a cauda tem report. O codador confere cada
     caminho de selo contra isso e diz no relato.
  3. `Presync` volta a ser "sela se, e só se, a cauda tem report". A condição de anel cheio sai do `if` e vira
     **invariante conferido**: cauda com report e anel cheio lança `logic_error` (nada em silêncio, `AGENTS.md` 5.1), em
     vez de pular o selo.
  4. A reavaliação depois do dreno em `Reset` e na lista cheia (7.5-D11) continua: o dreno pode ter selado a cauda.
- **7.5-B7, testes (harness de progresso, sem dreno imposto pelo teste):** 64 vezes (report, WFI) com a publicação
  atrasada; depois um report **sem draw** e (a) um consumidor por `NotifyWFI`, (b) um fence com a operação de publicação
  do report. Nos dois, o valor do report existe e é o certo antes de ser consumido ou publicado, e a operação termina
  com o valor final. Mutações, por asserção (com o resgate de espera do harness): `PrepareReport` sem o dreno com o anel
  cheio; `Presync` que pula o selo em silêncio; operação publicada antes de o valor ficar final. Controle 0.
- **7.5-B8, problema (verificado pelo revisor em `ReportsToSync`, `SamplesStreamer::SyncWrites` e
  `QueryCacheRuntime::SyncValues`):** dois reports não pulados em `A` e `A + 4` viram duas regiões de 8 bytes que se
  sobrepõem **no mesmo** `CopyBuffer`, o que a regra do Vulkan proíbe; deduplicar pelo endereço inicial não cobre isso.
- **Substituído por 7.5.40 (os lotes dependiam de ordem entre comandos sem barreira, 7.5-B9); não codar esta parte.**
- **7.5-B8, decisão: lotes de regiões disjuntas, na ordem dos reports.** `ReportsToSync` passa a devolver **lotes**: os
  reports são percorridos na ordem; um report cuja região `[endereço, endereço + tamanho)` cruza alguma região já posta
  no lote corrente **fecha o lote** e abre outro. `SyncWrites` emite um `SyncValues` por lote, em ordem. Isso preserva o
  resultado das escritas sobrepostas (a de depois vence nos bytes em comum), nunca põe duas regiões que se cruzam no
  mesmo comando e, no caso comum (endereços disjuntos), continua sendo um comando por pacote. A regra "entre dois no
  mesmo endereço só o mais recente grava" **sai**: endereço igual é só o caso de sobreposição total, e vira dois lotes.
  Reescrito e invalidado continuam pulados; todo report não pulado é marcado `IsHostSynced`.
- **7.5-B8, testes:** função pura com endereços iguais, disjuntos, parcialmente sobrepostos (`A` e `A + 4`), três em
  cadeia (`A`, `A + 4`, `A + 8`: o terceiro cruza o segundo, não o primeiro), e com um pulado no meio; a asserção
  confere as regiões de cada lote (disjuntas duas a duas) **e os bytes finais** de uma memória simulada contra a
  aplicação um a um na ordem. Mutações: lote que não fecha na sobreposição parcial; ordem dos lotes invertida;
  interseção testada só pelo endereço inicial. Controle 0.
- **7.5-D12:** descartada como mudança; a medida em três braços de 7.5.32 continua e separa o custo por report do custo
  por pacote. O custo do passo 2 só se afirma com ela.
- **Não muda:** o passo 1; os valores publicados; a regra "cauda sem report não sela"; `MaxSlices`; o redutor.
- **Verificação:** `query-segments-harness` (`run.sh`, `gpu.sh`, `mutants.py` completo), `query-publication-harness`
  (`fence.sh`), `msvc-check` com `--all-lines -- src/video_core/renderer_vulkan/vk_query_cache.cpp`. Um commit de código
  por bloqueante. Relato como 7.5.38.
- **Pare se:** algum caminho de selo não consumir a cauda inteira (o invariante do item 2 não valeria); o dreno em
  `PrepareReport` puder rodar dentro de um commit de fence ou com lock de cache; ou `SyncValues` não puder ser chamado
  mais de uma vez por pacote.

#### 7.5.38 Relato: correções do passo 2, 7.5-B7 a 7.5-B10 (codador, 2026-11-10; `85b827e..d789fb1`)

Pedido: 7.5.42, que manda ler 7.5.32, a parte de B7 de 7.5.37, 7.5.40 e ela. Classe contrato. Quatro commits de código, um por
bloqueante, na ordem de 7.5.42: `637ddfc` (B7), `a1b7586` (B8), `6b93a55` (B9), `d789fb1` (B10). Não toquei o passo 1, os
valores publicados, `MaxSlices` nem o redutor, e não codei os "lotes" de 7.5.37.

**7.5-B7, `637ddfc` (reservar o lugar antes de aceitar o report).**
- `PrepareReport` drena **primeiro** um anel cheio, como o `WriteCounter` de antes do passo 2 (mesmo lugar, sem lock, fora de commit
  de fence), e só então registra. Uma lista cheia sela no último lugar livre e reserva o seguinte de novo antes de o report entrar.
- `Presync` volta a ser "sela se, e só se, a cauda tem report". A condição de anel cheio virou o invariante conferido: cauda com report
  e anel cheio lança `logic_error`.
- **Os caminhos de selo contra o invariante (item 2 de 7.5.37; verificado em `vk_query_cache.cpp` e `sample_segments.h`).** Todo selo
  é `Ledger::Seal()`, que consome a cauda inteira e a esvazia: a pressão de slices (`Prepare`: `checkpoint` com `pause`), a lista de
  reports cheia (`PrepareReport`), o bloqueio de banco (`PrepareCounter`: `Checkpoint` quando `Slices() != 0`), o `Reset`
  (`SealReportsForReset`) e a sincronização (`Presync`). Nenhum deixa report na cauda depois de encher o anel, então nenhum pacote ocupa
  o lugar reservado enquanto a cauda tem report. O bloqueio de banco não sela uma cauda só de reports (sem slices): não cria pacote
  e não conta. Depois de cada selo que pode encher o anel (pressão, lista cheia) há um dreno, ou o próximo report o faz.
- A reavaliação de 7.5-D11 continua em `PrepareReport` e `SealReportsForReset`. Sob o invariante o dreno de lá só roda se ele
  tiver sido violado; mantive o código como defesa e o caso que o exerce constrói o estado à mão, com a fencing liberando um
  lugar entre o olhar do helper e o commit.
- **Testes.** Progresso, sem dreno imposto pelo teste (o `Query` registra pelo helper de produção, com o dreno que o streamer
  roda): 64 vezes (report, WFI) com a publicação atrasada, e um 65º report sem draw, com (a) o consumidor por `NotifyWFI` e (b) um
  fence com a operação de publicação; nos dois o report vai a um pacote e a operação termina com o valor certo (64). Unidade: anel
  cheio drena antes; lista cheia no último lugar reserva o seguinte; `Presync` com o anel cheio lança e não tenta selar.
- **Mutações (por asserção, com o resgate de espera).** `report-no-drain-at-full-ring` (em unidade e em progresso),
  `sync-skips-the-seal-in-silence`, `sync-seals-into-full-ring`, `report-list-seal-leaves-ring-full`. **A terceira que 7.5.37 lista,
  "operação publicada antes de o valor ficar final", não virou mutação nova minha**: o valor final do report é conferido no progresso
  (`last_value == 64` depois do fence), e o que a derruba é o que já existia, `free-before-cpu-consumer` (unidade) e
  `forced-release-runs-early` (progresso, sobre o `fence_manager.h`). Digo isso para o revisor não contar três novas.
- Um defeito do próprio harness, achado ao mutar: sem o dreno, o `Presync` lançava dentro de uma `jthread` do auxiliar
  `ReturnsWithoutRescue` e o processo abortava (o executor lê isso como erro, não como derrubada por asserção). O auxiliar agora
  captura a recusa e a conta como falha do caso.

**7.5-B8, `a1b7586` (região de destino sem cruzamento parcial dentro do pacote).**
- `Report` guarda o endereço e a largura (`[endereço, endereço + largura)`), fixados no registro. `Ledger::TailCrosses` compara a
  região nova com as da cauda: idêntica não faz nada; cruzamento **parcial**, inclusive contida (`A` com 8 e `A + 2` com 2), sela a
  cauda antes de o report entrar, pelo caminho da lista cheia (dreno, `Checkpoint`, lugar reservado de novo). A decisão é tomada
  **depois** do dreno, porque o commit dele pode ter selado a cauda. `ReportsToSync` ficou com "o mais recente grava" por endereço
  **e** largura; o parâmetro de endereço saiu (a região vem do report). Contador novo na linha `Sample segments`: pacotes por região
  que cruza.
- **Testes.** Os oito casos de 7.5.40 (iguais; disjuntos; `A` e `A + 4` com 8; `A` com 8 e `A + 4` com 4; `A` e `A + 4` com 4, que
  **não** cruzam; cadeia `A`, `A + 4`, `A + 8` (o terceiro cruza só o segundo); um report pulado no meio; o curto dentro do longo),
  pelo caminho de produção (`PrepareReport` + `Seal` + `ReportsToSync`), conferindo o número de pacotes, que as regiões escritas
  de um pacote são disjuntas duas a duas, **e** os bytes finais de uma memória simulada contra a aplicação um a um na ordem, com
  sentinela em volta. E o caso da decisão depois do dreno.
- **Mutações:** `cross-tested-by-start-address-only`, `cross-width-fixed-at-8`, `cross-decision-before-the-drain` (a "selo sem
  reavaliação"), `cross-not-sealed`, `cross-treats-identical-as-crossing`, `sync-dedupe-ignores-width`.

**7.5-B9, `6b93a55` (barreira entre cópias de valores).**
- O trecho que grava as cópias saiu de `QueryCacheRuntime::SyncValues` para `RecordQueryValueCopies` (`query_value_copy.h`, novo,
  na lista do CMake): **antes de cada** `CopyBuffer`, uma barreira de memória de escrita de transferência para escrita de transferência
  (estágio e acesso de transferência dos dois lados). Vale para todo chamador (amostras, TFB, primitivas). É um template sobre o gravador de
  comandos: o `vk::CommandBuffer` em produção, um gravador falso no teste.
- **7.5-D13 (incorporada).** O caso confere os estágios e as máscaras de acesso das duas pontas, a posição antes da cópia, que
  **todo** `CopyBuffer` do grupo passa por ela (1 e 3 destinos) e que as regiões chegam intactas. Mutações: `copy-barrier-removed`,
  `copy-barrier-reads-instead-of-writes` (acesso de destino), `copy-barrier-source-is-a-read`, `copy-barrier-wrong-stage`,
  `copy-barrier-only-before-the-first` (a de D13), `copy-barrier-after-the-copy`, `copy-last-destination-dropped`: 7 de 7.
- **Não conflita com `NotifyWFI`:** `QueryCacheRuntime::Barriers` grava uma barreira antes de tudo (escrita de memória para leitura e escrita de
  transferência) e outra depois (escrita de transferência para leitura e escrita de qualquer um); a nova é só entre cópias. Escopos
  complementares, nada a retirar.

**7.5-B10, `d789fb1` (largura do report).**
- `ReportWidth(has_timestamp)` (8 com timestamp, 4 sem) é calculada em `WriteCounter`, guardada no report e usada pelas duas rotas
  (GPU e `cpu_only`) e pela comparação de regiões. O valor continua no snapshot de 8 em 8 bytes; a cópia leva os bytes baixos.
- **Testes.** Report curto e longo, nas duas rotas, com sentinela `0xEE` em `A + 4` (e em volta); dois curtos adjacentes
  (`A` e `A + 4`) ficam no mesmo pacote e nada além deles muda. Mutações: `report-width-always-8`, `-always-4`, `-inverted`.
- **O que o teste não alcança:** a passagem do campo `width` para `HostSyncValues` e `CpuValue` (duas linhas em `SyncWrites`) está no
  adaptador, que o harness não compila; o modelo do teste aplica a mesma conta que essas duas linhas.

**"Pare se" (conferido por leitura; nenhum valeu).**
- *7.5.37:* nenhum caminho de selo deixa de consumir a cauda inteira (acima); o dreno de `PrepareReport` é o do `WriteCounter`
  (`CounterReport` → `RasterizerVulkan::Query` → `Maxwell3D::ProcessQueryGet`, sem lock de cache e fora de commit de fence); a
  parte de `SyncValues` mais de uma vez por pacote saiu junto com os lotes.
- *7.5.40:* a largura está em `WriteCounter` (`has_timestamp` chega lá); a barreira nova é complementar às de `NotifyWFI` (acima); o
  endereço do report só é atribuído em `WriteCounter` (`query->guest_address = address`, o único ponto do `SamplesStreamer`) e o
  report o copia no registro: não muda entre o registro e o selo.

**Medido (eu, uma rodada cada; `23ae305` como base).**
- `query-segments-harness/run.sh` (`-O2`, ASan+UBSan, TSan, ordem declarada e sementes 11 e 12; 9 execuções): **32 casos / 1.412.272
  asserções** por execução (eram 24 / 1.428.282 no relato 7.5.34; o caso de 9.000 slices já tinha mudado); progresso **13 casos / 96**
  (eram 12 / 77); `gpu.sh` (lavapipe): **3 casos / 22.540**, igual. `query-publication-harness/fence.sh` passa.
- `mutants.py`: **61 de 61 derrubadas por asserção** (eram 42), controle 0 de 32. 19 novas: as 4 de B7, 6 de B8, 7 de B9 (neste
  `copy-*`), 3 de B10, menos as que foram reescritas para o novo texto (`report-budget-not-drained` virou
  `report-list-seal-leaves-ring-full`; `reset-*` ganharam o caso renomeado de 7.5-D11).
- `msvc-check` sobre cada commit e `--all-lines`: 3 a 5 arquivos por faixa, **0 achados**, todos verificados
  (`vk_query_cache.cpp` e `query_value_copy.h` incluídos). `vk_compute_pass.cpp` não foi tocado desta vez.

**Não compilou na nuvem:** `vk_query_cache.cpp` (só a sintaxe pelo `msvc-check`: a instanciação de `RecordQueryValueCopies` com o
`vk::CommandBuffer` de verdade e as duas linhas de `SyncWrites` só o build do usuário compila) e `back_thread_stats.cpp`.
`query_value_copy.h` compila e roda no harness com o gravador falso. **Mudança de CMake:** `renderer_vulkan/query_value_copy.h` entrou na
lista de `video_core/CMakeLists.txt` (só cabeçalho).
**Só o Windows confirma:** build; os três braços de 7.5.32 (Ocarina andando; o relatório agora separa os pacotes por região que
cruza), com `EDEN_QUERY_SEGMENT_VALUES=1`; que a barreira por cópia não aparece como custo (uma por comando de cópia, que é um por pacote);
o contador de pacotes por região que cruza no Ocarina (se for alto, 7.5.40 manda rever a regra).
**Lacunas locais decididas:** `AddReport(query, address = 0, width = 8)` tem padrões para os casos de teste que não se importam com
a região (o adaptador passa os dois sempre); `ReportsToSync` perdeu o parâmetro de endereço.
**Parei por:** fim da entrega. Depois dele o passo 2 inteiro volta ao revisor como delta de 7.5-B7 a B10 (7.5.42). **7.5-B11 não foi
tocado.**

#### 7.5.39 Parecer de exame de rotina sobre `08a0bde` (revisor, 2026-11-10)

**Veredito:** bloqueado o desenho de correção de B8 em 7.5.37 enquanto não contemplar 7.5-B9 e a largura de B10.
[B] abertos deste exame: **7.5-B9, 7.5-B10 e 7.5-B11**; B7/B8 continuam conforme 7.5.36/37.
B11 é crítico preexistente independente, para ordenação pelo planejador, sem retirar a aprovação do passo 1.

Em exame de rotina das entregas e desenhos commitados no `dev` em 2026-11-10, foi constatado o seguinte ao
seguir causas, consequências e código adjacente. Este parecer registra achados por leitura, não uma ocorrência
medida em jogo. Os números 7.5.38 ficam reservados para o relato já pedido em 7.5.37.

- **[B] 7.5-B9:** dividir cópias sobrepostas em comandos sucessivos não estabelece a dependência de memória
  necessária para que a escrita posterior vença. Evidência: 7.5.37 manda emitir `SyncValues` por lote “em ordem”;
  `QueryCacheRuntime::SyncValues` (`vk_query_cache.cpp:1634-1639`) grava `CopyBuffer` sem barreira entre chamadas.
  `Scheduler::RequestOutsideRenderPassOperationContext` apenas encerra o render pass. `NotifyWFI` envolve o conjunto
  de `SyncWrites` em barreiras antes/depois, sem dependência entre as escritas internas. Dois lotes destinados a
  `[A,A+8)` e `[A+4,A+12)` deixam um conflito de escrita (WAW); ordem de submissão dos comandos não garante ordem
  das escritas conflitantes no Vulkan. O teste de memória simulada proposto já as executa em sequência na CPU e
  não verifica essa propriedade da GPU.
  **Fecha quando:** o desenho e a implementação estabelecem dependência de memória entre as cópias conflitantes
  (por exemplo, transferência/escrita → transferência/escrita), preservando os bytes finais na ordem dos reports.
  Verificar também conflitos entre pacotes e streamers que partilham o destino, e não só dentro de um pacote;
  o teste precisa alcançar a emissão da dependência e detectar sua remoção. A lacuna do adaptador é preexistente,
  mas o novo desenho de B8 depende diretamente dela: bloquear a solução proposta não é repetir B8.
- **[B] 7.5-B10 (tardio, preexistente):** a sincronização host de amostras escreve 8 bytes mesmo para um report
  curto de 4 bytes. Evidência: `SamplesStreamer::WriteCounter` guarda `HasTimestamp`, mas `SyncWrites`
  (`vk_query_cache.cpp:349-351`) passa sempre `sizeof(u64)` às duas rotas, GPU e CPU-only. O contrato do caminho
  de publicação distingue os formatos: `Maxwell3D::ProcessQueryGet` deriva `HasTimeout` de `short_query`;
  `QueryCacheBase::CounterReport` grava 8 bytes com timestamp e 4 sem ele (`query_cache.h:281-288`), assim como
  `SemiFlushQueryDirty`. Exemplo: report curto de valor 5 em A, com uma variável/sentinela em A+4; a sincronização
  host sobrescreve a sentinela com os 32 bits superiores do contador. A publicação posterior de apenas 4 bytes na
  memória guest não restaura o conteúdo adjacente do buffer host. Um consumidor GPU pode ler o valor errado mesmo
  com um único report, sem B8. Conferido na base `2261a3f`: o tamanho fixo de 8 já existia antes do passo 2.
  **Fecha quando:** a largura da escrita host acompanha o formato de cada report, preservando o passo de 8 bytes
  entre entradas do snapshot; testar sentinela em A+4 para report curto nas duas rotas e report longo de 8 bytes.
  O loteamento de B8 deve usar essa largura efetiva, não tamanho 8 fixo. Achado fora do diff, exposto ao conferir
  as regiões reais emitidas pelo adaptador; não é uma regressão atribuída a `3af9926`.
- **[B] 7.5-B11 (tardio, preexistente independente):** `IfEqual`/`IfNotEqual` pode desenhar sem comparar,
  inclusive em High, quando os operandos são queries pendentes. Evidência:
  `HostConditionalRenderingCompareValues` (`vk_query_cache.cpp:1450-1452`) faz `is_in_qc=true` para uma query
  encontrada e, por isso, `is_in_bc=false`. Com duas queries ainda não publicadas, `qc_dirty=true`; não ocorre
  o fallback inicial nem o caso de um operando externo zero. Mesmo em High, chega ao ramo `1491-1493`, que
  chama `EndHostConditionalRendering()` e retorna `true`. `Maxwell3D::ProcessQueryCondition`
  (`maxwell_3d.cpp:603-606`) interpreta esse retorno como tratamento pelo host, coloca `execute_on=true` e
  dispensa a comparação CPU. Exemplo: queries não nulas com valores 1 e 2 em `IfEqual` deveriam impedir o draw;
  queries iguais em `IfNotEqual` também. Nesse caminho, ambos os draws são permitidos sem condicional host.
  O ramo vem da base anterior às entregas de hoje (blame no ancestral `1098cea`); E10 do inventário descreve
  concessões fora de High, mas não demonstra correção desse ramo em High.
  **Fecha quando:** esse caminho compara os operandos sincronizados, ou retorna ao fallback CPU com os valores
  prontos antes da decisão. Testar condições verdadeiras/falsas nos dois modos, com duas queries pendentes,
  High e capacidade de renderização condicional, verificando a decisão efetiva de executar o draw. O planejador
  deve abrir/ordenar a correção pelo efeito em jogo; não há ocorrência medida que permita atribuir sintomas atuais.
- **Fora do diff:** B10/B11 são achados preexistentes encontrados ao seguir os consumidores/publicação.
  B9 afeta o desenho novo de 7.5.37 e pede conferência dos usos antigos do mesmo adaptador. Não reabre os demais
  itens já aprovados; o exame não equivale a uma auditoria integral de todos os backends.

**Rodou:** só leitura ampliada do histórico do dia, desenhos/relatos, ligação de recursos, prova de alcance escrito,
redutor, lifetime dos pacotes, publicação, sincronização e consumidor condicional; comparação com a base e blame;
`git diff --check` nos documentos. Nenhum código de produção foi alterado.
**Não rodou:** testes, mutações, compilação, validação Vulkan ou jogos. Não foram repetidas as rodadas já registradas.
As duas sondas anteriores de B7/B8 estão em 7.5.36 e não constituem reprodução executada de B9/B10/B11.

#### 7.5.40 Delta do desenho: 7.5-B8, B9 e B10 por uma regra só; 7.5-B11 vira item (planejador, 2026-11-10; sobre `93ce3a5`; volta ao revisor como delta)

7.5-B9 e 7.5-B10 são aceitos. **Esta seção substitui a parte de 7.5-B8 de 7.5.37 (os "lotes" saem); a parte de 7.5-B7 de
7.5.37 continua valendo e pode ser codada já**, em commit próprio. O que está aqui só vai ao codador depois do parecer.

- **Por que os lotes caem (7.5-B9, verificado em `vk_query_cache.cpp`, fim de `QueryCacheRuntime::SyncValues`):** o
  `CopyBuffer` é gravado sem barreira; dois comandos seguidos para regiões que se cruzam ficam com um conflito de
  escrita sobre escrita, e a ordem de gravação não garante quem vence. Os lotes dependiam disso.
- **Decisão, em três partes:**
  1. **Um pacote nunca leva duas regiões de destino que se cruzem parcialmente.** `PrepareReport` (o `WriteCounter`),
     antes de registrar um report, compara a região dele, `[endereço, endereço + largura)`, com as dos reports da
     cauda. Região **idêntica**: nada a fazer; o report antigo já fica fora da escrita (o `IsRewritten` de
     `CounterReport` e, como defesa, a regra "o mais recente grava" de `ReportsToSync`, agora por endereço **e**
     largura). Cruzamento **parcial**: o report **sela a cauda antes de entrar**, pelo caminho da lista cheia (dreno se
     o anel estiver cheio, `Checkpoint`, reavaliação depois do dreno), com contador próprio na linha `Sample segments`.
     Resultado: um comando de cópia por pacote, com regiões disjuntas, e nenhuma dependência de ordem dentro dele.
  2. **Dependência de memória entre comandos de cópia (7.5-B9):** `QueryCacheRuntime::SyncValues` grava, antes do seu
     `CopyBuffer`, uma barreira de memória de escrita de transferência para escrita de transferência. Vale para todo
     chamador (amostras, TFB, primitivas) e cobre pacotes sucessivos e streamers que escrevem no mesmo destino. É a
     lacuna que já existia quando cada report era um comando.
  3. **Largura do report (7.5-B10, preexistente; verificado pelo revisor em `SamplesStreamer::SyncWrites` e em
     `query_cache.h`, `CounterReport`):** a escrita host passa a ter 8 bytes com timestamp e 4 sem, nas duas rotas (GPU
     e `cpu_only`), como a publicação na memória do jogo já faz. O valor continua em `snapshot[k]`, de 8 em 8 bytes; a
     cópia leva os 4 bytes baixos. A comparação de regiões da parte 1 usa essa largura.
- **7.5-B11 (preexistente e independente, verificado pelo revisor em `vk_query_cache.cpp`,
  `HostConditionalRenderingCompareValues`):** com dois operandos que são queries ainda não publicadas, `IfEqual` e
  `IfNotEqual` encerram o render condicional do host e devolvem "tratado", e o draw sai sem comparação. **Vira item
  aberto**, ordenado pelo efeito em jogo (`AGENTS.md` 1 e 2): crítico só deduzido, sem ocorrência medida. Sobe de
  prioridade se o log do Ocarina mostrar esses dois modos em uso (falta um contador por modo; entra no pedido do item).
- **Custo (hipótese, a medir nos três braços de 7.5.32):** uma barreira por comando de cópia de valores, que agora é
  por pacote; um selo a mais só quando o jogo grava reports a 4 bytes um do outro. Se o Ocarina mostrar muitos selos
  por cruzamento parcial, o contador diz e a regra é revista.
- **Testes:**
  - parte 1, no harness de segmentos: endereços iguais (um pacote, uma escrita), disjuntos (um pacote, duas), `A` e
    `A + 4` com largura 8 (dois pacotes), `A` com 8 e `A + 4` com 4 (dois pacotes), `A` com 4 e `A + 4` com 4 (um
    pacote: não se cruzam), com um report pulado no meio; os bytes finais de uma memória simulada iguais à aplicação um
    a um; mutações: cruzamento testado só pelo endereço inicial; largura fixa de 8 na comparação; selo sem a
    reavaliação depois do dreno;
  - parte 2: a gravação do comando de cópia passa a ser alcançável por um harness (forma à escolha: o trecho que grava
    a barreira e a cópia extraído para uma função testável com um gravador falso de comandos); a asserção confere a
    barreira antes da cópia e a mutação que a remove tem de cair;
  - parte 3: sentinela em `A + 4` preservada por um report curto, nas duas rotas, e report longo gravando 8 bytes;
    mutação: largura fixa de 8.
- **Não muda:** o passo 1; a correção de 7.5-B7 (7.5.37); os valores publicados; o redutor.
- **Pare se:** a largura do report não estiver disponível em `WriteCounter` (o `has_timestamp` chega lá hoje); a
  barreira em `SyncValues` conflitar com as que `NotifyWFI` já grava em volta; o endereço do report puder mudar entre o
  registro e o selo.

#### 7.5.41 Parecer do delta de 7.5-B8, B9 e B10 sobre `510d975` (revisor, 2026-11-10)

**Veredito:** aprovado. [B] abertos neste delta de desenho: nenhum.
**7.5-B8/B9/B10 fechados no desenho**, pela regra de 7.5.40; a implementação ainda deve ser revista.
Não aprova o diff do passo 2: B7 e a execução das correções continuam pendentes. B11 permanece preexistente
independente, ordenado pelo planejador; sua correção não faz parte deste delta.

A separação antes do registro resolve B8 sem depender da ordem das regiões dentro de um comando: regiões
parcialmente sobrepostas ficam em pacotes diferentes; idênticas ficam sujeitas à supressão do report anterior,
com a defesa por endereço e largura em `ReportsToSync`. O endereço chega a `WriteCounter` e não é alterado
nesse caminho; `has_timestamp` também está disponível antes de criar a query. O selo consome a cauda inteira;
a reavaliação após o dreno mantém a correção compatível com a reserva de lugar de B7 em 7.5.37.

A barreira de memória transferência/escrita → transferência/escrita antes da cópia em `SyncValues` resolve a
dependência que faltava em B9. O local é compartilhado pelos consumidores, cobrindo comandos de pacotes e streamers
sucessivos, sem depender de render pass nem das barreiras externas de `NotifyWFI`. Estas não tornam a nova
barreira conflitante por si: são escopos complementares. A revisão do diff deve conferir a gravação real.

Para B10, 4 bytes sem timestamp e 8 com timestamp alinham o host à publicação de `CounterReport` e
`SemiFlushQueryDirty`; o passo de 8 bytes do snapshot permanece correto. A comparação de intervalos usa a
largura da escrita, permitindo dois reports curtos adjacentes sem selo desnecessário.

- **[D] 7.5-D13:** no gravador falso proposto para B9, conferir também os estágios e máscaras de acesso de
  origem/destino, além da posição da barreira. Uma barreira presente com escopo errado não prova a dependência.
  Alternativa: mutar a remoção e também o escopo transferência/escrita; conferir que todos os comandos de cópia
  emitidos pelo trecho real passam pela decisão testada, inclusive quando `SyncValues` agrupa vários destinos.
- **Fora do diff:** nada novo. A ordenação de B11 como crítico preexistente deduzido está registrada em 7.5.40;
  não se atribui a ele ocorrência em jogo. O alcance deste parecer é o delta B8/B9/B10, não uma nova auditoria.

O mecanismo serve à correção de oclusão sem trocar o redutor nem criar outro dono para o resultado. Seu custo
permanece hipótese: varredura dos intervalos da cauda, selos adicionais e barreira por cópia. O contador por
cruzamento e a medida em três braços continuam necessários; aprovação do desenho não atesta orçamento.

**Mecânica `3f4da35`:** já aprovada em S13.20, com S13b-D4 atendida. Não há mudança posterior nessa mecânica
que exija repetir a revisão ou a análise de sintaxe registrada.

**Rodou:** só leitura de 7.5.40, critérios de B8/B9/B10, entrada dos reports, selo/dreno, seleção e gravação das
cópias no adaptador compartilhado; `git diff --check` nos documentos.
**Não rodou:** nenhum teste, mutação, build, validação Vulkan ou jogo: delta de desenho sem implementação.
As rodadas e sondas anteriores não foram repetidas. O codador verifica os casos e mutações pedidos em 7.5.40;
o planejador decide D13 no fechamento, sem nova rodada de desenho por essa deixa.

#### 7.5.42 Fechamento das correções do passo 2 (planejador, 2026-11-10; sobre `329fcb4`)

O delta 7.5.40 foi aprovado em 7.5.41, sem [B]. **O codador lê, nesta ordem: 7.5.32 (o desenho do passo 2), a parte de
7.5-B7 de 7.5.37, 7.5.40 e esta seção.** Onde divergem, vale a mais nova.

- **O que entra, um commit de código por linha:**
  1. 7.5-B7: reservar o lugar no anel antes de aceitar o report; `Presync` sem a condição de anel cheio, que vira
     invariante conferido (7.5.37).
  2. 7.5-B8: um report cuja região cruza parcialmente a de outro na cauda sela a cauda antes de entrar; regiões
     idênticas ficam com "o mais recente grava", por endereço e largura (7.5.40, parte 1).
  3. 7.5-B9: barreira de escrita de transferência para escrita de transferência antes do `CopyBuffer` de
     `QueryCacheRuntime::SyncValues` (7.5.40, parte 2).
  4. 7.5-B10: largura de 4 ou 8 bytes na escrita host, nas duas rotas (7.5.40, parte 3).
- **7.5-D13 incorporada:** o teste do gravador falso de comandos confere, além da posição da barreira antes da cópia, os
  **estágios e as máscaras de acesso** de origem e de destino, e que **todo** `CopyBuffer` emitido pelo trecho real
  passa por ela, inclusive quando `SyncValues` agrupa vários buffers de destino. Mutações: barreira removida; barreira
  com o acesso errado (leitura no lugar de escrita); barreira só antes da primeira cópia de um grupo.
- **O parecer de exame de rotina (7.5.39) fica atendido** por 7.5.40 para B9 e B10; 7.5-B11 segue como item aberto.
- **Relato:** 7.5.38 (o número reservado), com uma linha no `validation-log.md` por commit de código ou uma só com a
  faixa. Depois dele, o passo 2 inteiro volta ao revisor como delta de 7.5-B7 a B10.
- **Pare se:** as condições de 7.5.37 e de 7.5.40.

#### 7.5.43 Parecer do delta de 7.5-B7, B8, B9 e B10 sobre `f09c9f5` (revisor, 2026-11-10)

**Veredito:** aprovado. [B] abertos: nenhum. **7.5-B7, B8, B9 e B10 fechados** no diff `85b827e..d789fb1`; o passo 2 de
7.5-D2 fica `aprovado`, com as medidas do Windows de 7.5.32 e 7.5.38 devidas. 7.5-B11 segue item independente (7.5.40).
Conferido contra 7.5.42 (7.5.32, parte de B7 de 7.5.37, 7.5.40) e o relato 7.5.38; os "lotes" de 7.5.37 não foram codados.

**Fidelidade ao fechamento (verificado, lido em `d789fb1`):**
- **B7:** `PrepareReport` drena o anel cheio antes de qualquer decisão e de novo depois do selo que o enche; `Presync` sela
  se a cauda tem report e lança com o anel cheio. Todo selo é `Ledger::Seal`, que leva a cauda inteira (`Prepare`,
  bloqueio de banco em `PrepareCounter`, `SealReportsForReset`, `PrepareReport`, `Presync`); report só entra por
  `WriteCounter`, depois de `PrepareReport`. O dreno roda em `CounterReport` → `WriteCounter`, sem lock
  (`RasterizerVulkan::Query` não toma nenhum; `cache_mutex` só depois) e antes de a operação do report ser registrada.
- **B8:** a região fica no `Report` no registro; `TailCrosses` é avaliado depois do primeiro dreno; região idêntica não
  sela; `ReportsToSync` deduplica por endereço e largura; contador `sample_packets_overlap` na linha `Sample segments`
  (12 campos, 12 argumentos, na ordem dos rótulos).
- **B9 e 7.5-D13:** `RecordQueryValueCopies` grava a barreira (estágio de transferência nos dois lados, escrita de
  transferência nos dois acessos) antes de **cada** `CopyBuffer`; é o único gravador de `SyncValues`, logo vale para
  amostras, TFB e primitivas. `SyncWrites` só é chamado por `NotifyWFI`, entre as duas barreiras de `Barriers`. A
  sobrecarga `PipelineBarrier(…, const VkMemoryBarrier&)` é a que `Barriers` já usa.
- **B10:** `ReportWidth` em `WriteCounter`, guardada no report e passada às duas rotas; `SyncValues` usa `size` na cópia e
  no `memcpy` da rota de CPU (bytes baixos). `CounterReport` publica 4 bytes sem timestamp e 8 de valor com ele.
  As duas linhas de `SyncWrites` que passam `report->address` e `report->width` não são alcançadas por harness (dito no
  relato): aceitas por leitura; nenhuma rodada do Windows mostraria uma largura errada ali.

- **[D] 7.5-D14:** o caso "A report with the ring full and a fence over it publishes the report with its final value"
  (`progress.cpp`) não identifica **qual** report publicou. Medido (eu, sonda abaixo): com `PrepareReport` e `Presync`
  como em `3af9926`, ele só cai em `report_drains == 1` e `real_fences >= 2`; `last_value == MaxPackets` passa, porque o
  64º report também vale 64, e nada confere que o 65º saiu da cauda. O dublê registra a operação do report no selo
  (`Query::Seal`); a produção a registra no report (`CounterReport`), então "operação publicada sem o valor final" não é
  representável ali. Com o código entregue a mutação `report-no-drain-at-full-ring` cai também pela recusa do `Presync`
  dentro do fence, por isso não é [B]: a parte "mutação que detecta operação publicada antes do valor final" do "fecha
  quando" de 7.5.36 fica atendida pelo mecanismo, e fecho B7 pela leitura acima e pela sonda aleatória. Alternativa,
  verificada (passa em `d789fb1` com 13 casos / 98 asserções; sem a correção cai com `63 == 64` e cauda com report):
  ```diff
  +    std::atomic<uint64_t> last_query{~uint64_t{0}}; // the query of the report whose operation ran last
  -            operation([this, p] { last_value.store(p->reports.back().absolute, std::memory_order_release); });
  +            operation([this, p] {
  +                last_value.store(p->reports.back().absolute, std::memory_order_release);
  +                last_query.store(p->reports.back().query, std::memory_order_release);
  +            });
       CHECK(rig.query.last_value.load(std::memory_order_acquire) == MaxPackets);
  +    CHECK(rig.query.last_query.load(std::memory_order_acquire) == MaxPackets); // the 65th report itself
  +    CHECK_FALSE(rig.query.ledger.TailHasReport());
       CHECK(rig.query.ledger.InFlight() == 0);
  ```
- **[D] 7.5-D15:** `TailCrosses` percorre a cauda a cada report (até 257 entradas). Medido (eu, nuvem, microbenchmark
  `-O2` de `PrepareReport` + `AddReport` com endereços disjuntos e a cauda enchendo, 5 rodadas): 154 a 181 ns por report,
  contra 4,1 a 4,5 ns sem a varredura. A 19 mil reports por segundo (7.5.26) seriam ~3 ms/s, ~0,3% de uma thread
  (hipótese para o jogo; pior caso, cauda sempre cheia): longe do teto de 5%, sem medida no Ocarina. A linha
  `Sample segments` não cronometra `WriteCounter`. Alternativa: medir nos três braços de 7.5.32 e, se `other busy` subir
  no braço dos dois passos, olhar aqui primeiro; um índice por balde de 8 bytes tira a varredura se ela aparecer.
- **[D] 7.5-D16:** a recusa nova de `Presync` não chega ao log. Verificado: não há `catch` em `gpu_thread.cpp` nem
  `set_terminate` em `src`; o `logic_error` derruba o processo sem linha que diga o invariante, como os outros do `Ledger`
  (7.5-D1). Alternativa: `PresyncWrites` e `Checkpoint` gravarem `LOG_CRITICAL` com o `what()` antes de relançar, como o
  construtor do `SamplesStreamer` já faz para a chave inválida.
- **[D] 7.5-D17:** `run.sh` do `query-segments-harness` passou a precisar dos cabeçalhos do Vulkan (`query_segments.cpp`
  inclui `query_value_copy.h`, que inclui `vulkan/vulkan_core.h`); o `README.md` do harness só os pede para o `gpu.sh` e a
  linha de dependências de `AGENTS.md` 6 não os cita. Nesta sessão: `apt-get install -y catch2 libvulkan-dev`. Falha na
  compilação, não com zero casos. Alternativa: uma linha nos dois textos.
- **Fora do diff:** nada.

**Rodou** (motivo: o invariante de B7 estava conferido só por leitura em cinco caminhos de selo, e os casos montam o estado
à mão; e a asserção de valor do caso do fence parecia não distinguir o 65º report):
- sonda aleatória C++20 sobre os helpers reais de `sample_segments.h` (`Prepare`, `PrepareReport`, `Presync`,
  `SealReportsForReset`, `DrainPackets`, `ReportsToSync`), com publicação atrasada, commit de fence que sela e regiões de
  4 e 8 bytes: quatro perfis (cruzamentos; lista cheia; report e WFI sem publicação; pressão de slices), `-O2`, 100 sementes
  de 30 mil a 60 mil passos cada e 200 de 20 mil no primeiro, mais ASan+UBSan com 10 sementes por perfil: **0 falhas** em
  ~6 milhões de reports. Conferiu: nenhuma recusa, nunca cauda com report e anel cheio, nenhuma região cruzada num pacote,
  memória final igual à aplicação um a um. Sensibilidade: sem a correção de B7 falha em 20 de 20 sementes; com
  `cross-not-sealed`, em 5 de 5;
- `progress.cpp` `-O2`: 13 casos / 96 asserções em `d789fb1` (confere com o relato); o mesmo contra o cabeçalho sem a
  correção de B7 (6 asserções caem em 2 casos, base de 7.5-D14); e com o diff sugerido;
- o microbenchmark de 7.5-D15; `git diff --check` na faixa. Nada disso foi commitado.

**Não rodou:** `run.sh` completo, `gpu.sh`, `mutants.py`, `fence.sh` e `msvc-check` (rodados e relatados em 7.5.38;
contagens conferidas com o `validation-log.md`); build Vulkan, `tests.exe` e jogo (fora da nuvem). `vk_query_cache.cpp` e
`back_thread_stats.cpp` continuam sem compilação real até o build do usuário; custo e ganho do passo 2 seguem hipótese
até os três braços.

#### 7.5.44 Fechamento das deixas do parecer 7.5.43 (planejador, 2026-11-10; sobre `4a442d6`)

Os dois passos de 7.5-D2 estão aprovados (7.5.36 e 7.5.43). Nenhuma deixa volta ao revisor.

| Deixa | Decisão | Motivo e grau |
| --- | --- | --- |
| 7.5-D14 | incorporada | o caso do fence passa a identificar o report publicado; diff já verificado pelo revisor; `history/mechanical-lot-2026-11-10.md` M8 |
| 7.5-D15 | descartada por ora | ~0,3% de uma thread no pior caso (microbenchmark do revisor, hipótese para o jogo); mede-se nos três braços e, se `other busy` subir com os dois passos, é o primeiro lugar a olhar |
| 7.5-D16 | incorporada | a recusa do `Ledger` ganha `LOG_CRITICAL` antes de relançar (`AGENTS.md` 5.1); M8 |
| 7.5-D17 | incorporada | `libvulkan-dev` dito no README do harness e em `AGENTS.md` 6, neste commit |

#### 7.5.45 Ocarina com o S13c: o jogo zera o contador depois de cada report, e cada `Reset` sela um pacote; rascunho do passo 3 (planejador, 2026-11-11; build `42b3a6b`; partida `20261110-211430`; classe contrato; espera revisão)

**Medido, uma partida, perfil `base`, o usuário andando e girando a câmera dentro da cabana inicial** (log em
`docs/logs/2026-11-11-ocarina-s13c-42b3a6b/`; `tools/perf-report`, janelas de 60 a 84 s e de 89 a 134 s do log, nenhuma
estacionária: a cena muda com a câmera).

| | `fe5aea3` (antes do S13c) | `42b3a6b` |
| --- | --- | --- |
| FPS | 0,3 | **14,6 a 15,2** (quadro médio de 66 a 68 ms, p95 de 112 a 128 ms) |
| draws por quadro | — | 1.122 a 1.369 |
| trás ocupada | — | 86 a 90%; 57 a 62 ms por quadro; ~50 µs por draw |
| espera pelo jogo, por quadro | — | 0,1 a 0,8 ms: **a trás é o limite do quadro inteiro** |
| `query prepare` | 0,2% | 13 a 18% nas janelas; 31,6% no relatório de pico |
| `other busy` | — | 21 a 29% |
| reports de oclusão | — | 12 a 27 mil por segundo |
| **pacotes "from a reset"** | — | **12 a 27 mil por segundo** (27.465 de 27.548 reports no pico) |
| pacotes por sincronização | — | 24 a 119 por segundo |
| drenos com o anel cheio | ~2.400/s com o anel de 8 | 261/s; mais 143/s antes de report ou reset |

- **O que o passo 1 e o passo 2 fizeram:** o anel de 64 cortou os drenos por orçamento (de ~2.400 para ~400 por
  segundo). O passo 2 **não chegou a agir**: os pacotes por sincronização são dezenas por segundo e os por `Reset` são
  praticamente um por report.
- **Causa (verificado em `sample_segments.h`, `SealReportsForReset`, e no log):** o Ocarina faz, para cada draw testado,
  draw, report e **zerar o contador**. A regra de 7.5.42 e 7.5-B5 é "`Reset` com report na cauda sela primeiro". Com um
  `Reset` depois de cada report, cada report volta a ser um pacote: um render pass interrompido e um dispatch de compute
  por draw, agora dentro de `ResetCounter` (que roda num método fora de draw: é parte do `other busy`).
- **Rascunho do passo 3: o `Reset` não sela; ele marca.** O pacote passa a aceitar várias épocas:
  1. `ResetCounter` com report na cauda **não sela**: encerra o slice ativo e registra uma **marca de zeragem** na posição
     atual da cauda (o número de slices encerrados). Sem report na cauda, continua descartando a cauda como hoje.
  2. O redutor (`queries_segment_sum.comp`) recebe as marcas do pacote (um bit por posição, 257 bits) e calcula o
     prefixo **zerando a soma em cada marca**: `prefixo[k] = (marca em k ? 0 : prefixo[k-1]) + slice[k]`. A entrada do
     pacote (`snapshot[0]`) é o `carry`, ou zero se a posição 0 tem marca. O `carry` de saída é o último prefixo.
  3. Cada report continua lendo `snapshot[k]`: nada muda em `SyncWrites`, na largura, no cruzamento de regiões nem na
     barreira (7.5.40). `Totals::Complete` faz a mesma conta na CPU, com as mesmas marcas.
  4. A época (`epoch`) do pacote deixa de ser única: `Ledger::Reset` com marca não incrementa a época do pacote aberto; o
     que hoje depende de "uma época por pacote" (o `reset_epoch` passado ao redutor, a troca de época em `Totals`) passa a
     ser dito pelas marcas. Um `Reset` sem report na cauda mantém o comportamento de hoje (descarta e troca a época).
  5. Orçamento: as marcas não consomem slices; um `Reset` sem draw entre dois reports dá `k` igual e valor zero para o
     segundo, como hoje.
  6. Quem sela continua igual: sincronização com report na cauda, lista de reports cheia, região que cruza, 256 slices,
     bloqueio de banco. O invariante de 7.5-B7 (cauda com report implica lugar no anel) não muda.
- **O que este rascunho precisa que o revisor confira:** (1) se algum consumidor depende de a época mudar a cada `Reset`
  (a validação de geração dos bancos, `ValidateGeneration`, e as referências de slot liberadas no `Reset` de hoje:
  `ResetCounter` chama `CloseReference` para os spans da cauda descartada; com a marca, os slices de antes da zeragem
  continuam no pacote e são liberados quando ele completa); (2) o caso de 7.5-B5, `draw(5), R1, Reset, draw(7), R2`, tem
  de publicar 5 e 7 **num pacote só**; (3) se 257 bits de marca por pacote cabem no descritor do redutor sem mudar o
  layout de forma cara.
- **Efeito esperado (hipótese):** os pacotes caem de ~27 mil para a ordem dos fences por segundo; somem o render pass e o
  dispatch por draw; `query prepare` e a parte do `other busy` que é o `Checkpoint` do `Reset` caem. Não sei quanto do
  `other busy` é isso: P3 de `perf-ledger.md` mediria.
- **Testes (harness de segmentos e de progresso):** `draw(5), R1, Reset, draw(7), R2` num pacote, valores 5 e 7, CPU e GPU;
  N ciclos (draw, report, reset) num pacote contra N pacotes de hoje (oráculo: o caminho atual); marca na posição 0, na
  256, duas marcas seguidas, marca sem draw depois; `Reset` sem report na cauda continua descartando; `carry` de saída
  depois de uma marca. Mutações: marca ignorada no redutor; marca ignorada na CPU; marca que zera depois de somar o slice;
  `Reset` que volta a selar; `carry` de saída sem considerar a última marca. Controle 0.
- **Medidas e validação (Windows):** a mesma cabana, andando e girando a câmera: pacotes "from a reset" perto de zero,
  pacotes por sincronização, `query prepare`, `other busy`, tempo da trás por draw contra os ~50 µs de hoje, FPS;
  triagem `EDEN_QUERY_SEGMENT_VALUES=1` (zero divergência); nada sumindo ou piscando.
- **O que derrubaria:** o jogo ler o valor do report entre o report e o `Reset` de um jeito que exija o pacote selado (o
  consumidor passa por `NotifyWFI`, que sela; então não deveria); ou a maior parte do `other busy` não ser o `Checkpoint`.
- **Pare se (para o codador, depois do fechamento):** as marcas pedirem mudar o tamanho do `snapshot` ou a regra de quem
  sela; ou a liberação das referências de slot não puder esperar o pacote completar.

#### 7.5.46 Parecer do desenho do passo 3 sobre `9983ab7` (revisor, 2026-11-10)

**Veredito:** bloqueado. [B] aberto nesta peça: **7.5-B12**. O desenho dos passos 1 e 2 e o aceite de B7 a B10
continuam valendo; este parecer é a rodada única do rascunho novo de 7.5.45, apoiado em 7.5.32 e 7.5.42.

**Prioridade e evidência (verificado por leitura do log e do código):** agrupar resets atende à seção 1 de `AGENTS.md`:
o Ocarina já chega à cena a cerca de 15 FPS e a trás limita o quadro; não é uma limpeza deduzida. Na partida
`20261110-211430`, build `42b3a6b`, perfil `base`, o relatório de 121,535 s contém **27.548 reports/s**,
**27.465 pacotes/s por reset**, 83 por sincronização, zero por lista cheia/cruzamento/pressão/banco e 261 + 143
drenos/s. `PrepareCounter` dá 315.408 µs/s e `query prepare` 31,6% do tempo de parede nesse relatório.
`SamplesStreamer::ResetCounter` chama `SealReportsForReset`, cujo `Checkpoint` interrompe o render pass e despacha
o redutor. Isso sustenta o mecanismo do gargalo. Não prova a sequência exata de comandos de cada draw nem mede
quanto do `other busy` vem dele; a rodada é uma partida com câmera em movimento, sem janela estacionária.
As médias de FPS e os limites dessa medida permanecem em 7.5.45; nenhum ganho do passo 3 foi medido.

- **[B] 7.5-B12: uma única entrada `snapshot[k]` não representa os reports dos dois lados de um reset na mesma
  posição, nem simultaneamente o report anterior e o carry zerado.** **Evidência (verificado no contrato e em sonda):**
  7.5.45 itens 2, 3 e 5 mantêm um valor por posição, `ReportOffset = k × 8`, o carry de saída igual ao último prefixo
  e um reset que não acrescenta slice. `sample_segments.h:46–64`, `Report`, só identifica o report pela contagem de
  slices para essa leitura; `SamplesStreamer::SyncWrites` (`vk_query_cache.cpp:354–364`) copia de `ReportOffset`.
  Considere **endereços disjuntos**, ambos de 4 bytes: `draw(5), R1@A, Reset, R2@B`, sem draw entre reset e R2.
  O valor observável é **R1 = 5 e R2 = 0**, como o caminho atual produz. No pacote único proposto, os dois reports
  têm `k = 1` e leem o mesmo offset **8**. Nenhuma escolha do bit da posição 1 permite guardar os dois valores ali.
  Endereços diferentes impedem a supressão por reescrita; B8 também não sela essas regiões disjuntas.
  Há o mesmo conflito mesmo sem R2 nesse pacote: `draw(5), R1@A, Reset, sincronização` exige **snapshot de R1 = 5**,
  mas **carry de saída = 0**, para que um report vazio do pacote seguinte não herde 5. Logo não pode continuar
  valendo `carry = snapshot[count]` nesse caso. Marcar antes da leitura destrói R1; marcar depois preserva R1,
  mas exige distinguir o estado posterior. A recorrência escrita também precisa dizer se a marca fica antes
  ou depois do slice e de cada report, sem o codador decidir esse contrato.
  **Fecha quando:** o delta definir a identidade/posição dos reports de ambos os lados da zeragem, a ordem da
  aplicação das marcas, o valor de saída e a leitura efetiva no bind, com preservação de **5/0** no primeiro
  exemplo, **5/0** para report anterior/carry no segundo e **5/7** no caso de B5 (`draw(5), R1, Reset, draw(7), R2`).
  Cobrir também posição 0 com carry de entrada não zero e posição 256, nas rotas CPU e GPU, na cópia de valores e
  no diagnóstico por report. A comparação CPU/GPU deve ser conferida contra esses valores observáveis, não só
  contra a outra implementação do mesmo erro. Mutações devem pegar a perda da distinção e o carry antigo.
  Não exijo aumentar o snapshot nem escolher uma implementação: se o desenho precisar mudar essa restrição ou
  a afirmação de que `SyncWrites` fica intacto, o planejador precisa fechar a mudança de contrato antes de codar.

A direção cabe no contrato de oclusão de 7.5: mantém o ledger produtor, a conclusão serializada pelo fencing,
os mesmos bancos e a publicação de cada report. Não requer outro dono ou uma estrutura paralela; o bloqueante
é a representação de valores observáveis na fronteira do reset.

**B7 a B10 e contrato de 7.5 (verificado por leitura):**

- **B7, progresso e fence:** retirar o selo de `Reset` não enche o anel, não registra report novo e não muda a reserva
  feita por `PrepareReport`. A cauda continua contendo os reports; todo selo por sincronização, lista, cruzamento,
  slices ou banco deve consumir a cauda inteira. Assim continua possível o invariante "cauda com report implica
  lugar livre" e os predicados `SyncPending`/`FlushPending` continuam vendo o trabalho antes do commit do fence.
  Não há motivo para dreno novo em um reset que só marca. A implementação deve manter o dreno fora dos locks e a
  reavaliação da cauda quando um dreno existente faz commit e a sela; não reintroduzir o salto de `Presync` com anel cheio.
- **B8, regiões:** o reset não pode limpar a lista nem a proteção contra cruzamento dos reports anteriores. A regra
  vale para **todo o pacote**, atravessando marcas: regiões parcialmente cruzadas ainda selam antes de entrar;
  idênticas seguem "o mais recente grava"; disjuntas continuam juntas. O caso de B12 usa regiões disjuntas justamente
  para não ser resolvido por esse selo. Conferir as três relações também dos dois lados de uma marca.
- **B9/B10, cópia e largura:** as marcas não justificam retirar `RecordQueryValueCopies` nem sua barreira
  transferência/escrita → transferência/escrita antes de cada cópia, e não mudam os 4/8 bytes de `ReportWidth`
  nas rotas GPU e `cpu_only`. Pode ser necessário mudar a escolha da origem do valor por causa de B12; a ordem,
  os destinos e a largura continuam requisitos. Nenhum destes quatro bloqueantes anteriores é reaberto aqui.
- **Dono, geração e lifetime:** `ValidateGeneration` compara a geração **do banco**, não `Packet::epoch`.
  Cada `Begin` guarda `(banco, geração, slot)` e retém uma referência. Manter os slices anteriores à marca até
  `Complete` é compatível: não chamar o `CloseReference` do descarte nesses slices; `Complete` fecha cada referência
  uma vez após ler os resultados. A cauda descartada sem report continua liberada pelo produtor. O banco só recicla
  sem referências e com o tick livre (`SamplesQueryBank::IsDead`). `MaxSlices = 256`, `MaxReports = 257` e o anel de
  64 mantêm o orçamento físico; marcas não exigem outro banco nem espera. A máscara tem de pertencer à cauda/pacote,
  tornar-se imutável no selo e viajar por valor na gravação diferida, como os parâmetros atuais do redutor.

- **[D] 7.5-D18: o custo do FE precisa entrar no fechamento e na rodada, mesmo sem reset por report.**
  **Verificado por leitura:** `Totals::Complete` e `QueriesSegmentSumPass::Run` são comuns ao FE; um teste de marca
  por slice, uma máscara zerada/copiada por pacote e parâmetros novos também são pagos no pacote sem marca.
  Com a representação de D19 seriam 36 bytes de máscara por pacote e, numa redução que testa a máscara,
  até um teste por slice em cada rota CPU/GPU; não há ganho de selos por reset por report para compensar isso no FE.
  Não se deve acrescentar varredura de marcas em `StartCounter` por draw. O rascunho só pede Ocarina na seção de medidas. A referência FE `091218` em `8dc7044` mostra 74–85 pacotes/s
  por reports e 0–5 por pressão nos relatórios de 48,7 a 60,7 s, sem drenos; é **outro build**, anterior ao passo 2,
  e só dá ordem de grandeza, não o custo do passo 3. Não se transfere o ganho do Ocarina ao FE. As linhas
  posteriores à base desta revisão (`validation-log.md`, partida FE `211858`, `42b3a6b`) relatam reset em zero,
  mas deixam o A/B devido; o log dessa partida não está na pasta de evidência deste pedido e não foi reanalisado.
  **Alternativa:** explicitar o trabalho que permanece sem marcas, comparar no harness pacotes com a máscara vazia
  ao caminho atual (valores e carry, inclusive entre pacotes) e medir o FE na praça, perfil `base`, contra a âncora
  `c95aa82` e contra o mesmo lote sem o passo 3. Conferir draws por quadro, tempo de quadro/FPS e repartição, não só
  µs/draw; lançar o saldo em `perf-ledger.md` antes do `main`. Repetir alternando os braços se o resultado decidir
  o orçamento. Custo ainda não medido é [D]; não há evidência de custo acima do teto para um [B].
- **[D] 7.5-D19: os bits cabem em parâmetros pequenos; fechar a fiação e sua captura.**
  **Verificado por dimensionamento:** 257 bits são **9 palavras de 32 bits (36 bytes)**; com os dois parâmetros
  atuais seriam **44 bytes**, abaixo do mínimo Vulkan de 128 bytes para push constants. Hoje o redutor usa três
  storage buffers e uma faixa de push constants de 8 bytes (`vk_compute_pass.cpp:436–471`). **Hipótese de alternativa:**
  transportar a máscara em push constants evita um buffer/descritor e upload extras; não há necessidade demonstrada
  de mudar o layout de descritores por esses 36 bytes. Fechar representação host/GLSL, tamanho da faixa e captura
  por valor no `scheduler.Record`; não capturar a máscara mutável da cauda por referência. Testar bits 31/32,
  63/64 e 255/256 com o GLSL real e mutar a serialização, além de ignorar a marca. O modo sem marcas deve manter
  o prefixo antigo; a medida do FE continua devida qualquer que seja a representação escolhida.
- **[D] 7.5-D20: separar as zeragens internas da inicialização e das épocas descartadas.**
  **Verificado por leitura:** a primeira execução também depende de `gpu_epoch != packet->epoch` para não ler
  o buffer `carry` ainda não inicializado; a CPU começa com total zero. `Reset` sem report descarta a cauda e
  incrementa a época. Trocar só essas verificações por marcas que acabaram de ser descartadas perderia a zeragem
  da entrada. **Alternativa:** dizer no fechamento como o primeiro pacote e o primeiro depois de um descarte
  entram com zero, como um selo limpa a máscara para o próximo pacote e como a conclusão de um pacote antigo
  em voo continua usando seus próprios dados. Cobrir primeiro report sem reset explícito, descarte sem report
  com carry anterior não zero, reset após selo por cruzamento/lista cheia e conclusão com publicação atrasada;
  manter os testes de geração/refcount e progresso. Não achei consumidor externo que precise do número da
  época mudar em cada reset com report: os usos de `epoch` estão no ledger, totais, adaptador/redutor e diagnóstico.
- **[D] 7.5-D21: "from a reset = 0" sozinho não demonstra o agrupamento nem o ganho.**
  **Verificado por orçamento:** com 27.548 reports/s, só o limite de 257 reports já pede cerca de 108 pacotes/s,
  antes de considerar sincronizações, slices e bancos; não se deve exigir um pacote por fence. **Alternativa:**
  medir reports **por pacote**, todos os motivos de selo e drenos, `PrepareCounter`, `query prepare`, `other busy`
  e o quadro na cabana andando/girando. O selo por lista cheia, por cruzamento ou por banco pode substituir o
  motivo antigo e esconder ausência de ganho. A captura deve manter uma janela/caminho comparável e os draws
  por quadro; sem estacionariedade, usar razões para localizar o custo e declarar o limite da comparação de FPS.
  `EDEN_QUERY_SEGMENT_VALUES=1` é triagem separada, pois acrescenta download por pacote; não misturar seu custo
  com o perfil `base` usado para decidir desempenho. Imagem sem objetos sumindo/piscando continua necessária.
- **Fora do diff:** não há diff nesta peça. Foram lidos os consumidores de fence, selo, cópia e conclusão para
  conferir o alcance; nenhum novo crítico independente encontrado. B11 continua o item de 7.5.40, sem ocorrência
  nova atribuída a ele.

**Rodou:** sonda nova C++20 `-O2 -Wall -Wextra`, GCC 14.2.0, **5 asserções**, saída 0, sem avisos. Motivo:
verificar a colisão entre reports anteriores/posteriores à marca, ausente do mapeamento proposto.
O caminho **atual** (`SealReportsForReset`, `Ledger`, `Totals`) produziu 5 e 0; um `Packet` representando os dois
reports na mesma posição, como o rascunho pede, passou por `ReportsToSync`/`ReportOffset` reais: duas escritas
mantidas para destinos disjuntos, ambas lendo offset 8. A contradição entre snapshot final e carry foi conferida
por esses valores e pelo contrato do redutor; não foi implementado um novo redutor na sonda. Fonte temporária
fora do repositório, nenhum código commitado. Leitura do log e `.info` do Ocarina indicados em 7.5.45, da referência
FE acima e dos desenhos/consumidores; `git diff --check` nos documentos.

**Não rodou:** nenhum harness, mutante, sanitizer, `gpu.sh`, `fence.sh`, `msvc-check`, build Vulkan/MSVC, jogo ou
A/B novo: esta peça ainda é desenho. Nenhum teste já relatado em 7.5.38/43 foi repetido. A sonda nova usa valores
sintéticos e não executa GPU; as medidas de Windows citadas são do usuário, não desta sessão.
Retorno só do delta de **7.5-B12**; o planejador decide D18 a D21 no fechamento, sem outra rodada por essas deixas.

#### 7.5.47 Passo 3, delta de 7.5-B12: a zeragem ocupa uma posição do pacote (planejador, 2026-11-11; sobre `77cb82a`; classe contrato; volta ao revisor só por B12)

**Fechamento (planejador, 2026-11-11):** delta aprovado em 7.5.48 sem [B] nem deixa nova. Esta seção é o **desenho
fechado do passo 3** e vai ao codador como está, com 7.5.32 e 7.5.42.

**7.5-B12 aceito, sem contestação.** O rascunho de 7.5.45 guardava um valor por posição e punha a marca "na" posição: os
reports dos dois lados da zeragem liam a mesma entrada. Este delta substitui os itens 1 a 5 do rascunho; o item 6 e a
análise de 7.5.45 ficam. É o que o codador lê **depois** do parecer do delta, junto com 7.5.32 e 7.5.42.

- **Mecanismo: o pacote é uma sequência de passos, e a zeragem é um passo.** Um passo é um **slice** (uma query de
  oclusão, como hoje) ou uma **zeragem**. `snapshot[k]` é o valor depois dos primeiros `k` passos: um slice soma, uma
  zeragem põe zero. `snapshot[0]` é a entrada do pacote, como hoje (o `carry`, ou zero quando o pacote abre uma época).
  O `carry` de saída é a última entrada, sem exceção. Um report registrado depois de `k` passos lê `snapshot[k]`.
- **Os valores que B12 pede (conferidos à mão contra a recorrência; o teste confere contra estes números, não contra a
  outra rota):**

  | Sequência | Passos | Leituras |
  | --- | --- | --- |
  | `draw(5), R1@A, Reset, R2@B` | slice, zeragem | R1 lê a entrada 1 = **5**; R2 lê a entrada 2 = **0** |
  | `draw(5), R1@A, Reset, sincronização` | slice, zeragem | R1 = **5**; `carry` de saída = entrada 2 = **0** |
  | `draw(5), R1, Reset, draw(7), R2` (7.5-B5) | slice, zeragem, slice | R1 = **5**; R2 lê a entrada 3 = **7** |
  | `carry` de entrada 9, `R0, Reset, draw(4), R1` | zeragem, slice | R0 lê a entrada 0 = **9**; R1 lê a entrada 2 = **4** |
  | 255 slices, `R, Reset, R'` | 255 slices, zeragem | R lê a entrada 255; R' lê a entrada 256 = **0** |

- **Orçamento: `MaxSlices` passa a contar passos** (o nome pode ficar ou virar `MaxSteps`, decisão local): 256 passos,
  257 entradas, `MaxReports` 257 e o tamanho do snapshot **não mudam**. A zeragem consome uma posição do buffer de
  entrada do redutor, que ninguém escreve nem lê. Um `Span` não atravessa uma zeragem: a junção com o span anterior
  passa a exigir também que o deslocamento seja contíguo (`offset + count ==` posição atual).
- **`Ledger` e `ResetCounter`, por caso:**
  1. cauda **sem** report: descarta a cauda e troca a época, como hoje (as referências dos slices descartados são
     fechadas pelo produtor, como hoje). Uma cauda sem report nunca tem zeragem: a zeragem só entra depois de um report;
  2. cauda com report e **o último passo já é uma zeragem**: nada a fazer. O valor corrente já é zero, e um report de
     antes e outro de depois desse `Reset` leem a mesma entrada com o mesmo valor certo;
  3. cauda com report, último passo é slice (ou não há passo) e há lugar: encerra o slice ativo e acrescenta a zeragem.
     **Não sela, não interrompe o render pass, não despacha o redutor, não troca a época;**
  4. como o caso 3, mas com **256 passos**: sela como hoje (`SealReportsForReset`; o pacote seguinte abre época nova).
     É o caminho de hoje, com o seu dreno e os seus predicados; nenhum dreno novo.
- **Redutor (`queries_segment_sum.comp`) e `Totals::Complete`, a mesma conta:** um bit por passo (256 bits, 8 palavras);
  bit ligado: o passo põe zero e ignora a entrada; desligado: soma, como hoje. `reset_epoch` continua valendo só para a
  entrada 0. Com todos os bits desligados o resultado é o de hoje, bit a bit.
- **7.5-D19 incorporada:** a máscara vai em push constants (8 + 32 = 40 bytes, abaixo do mínimo de 128), sem descritor
  nem buffer novo. Ela pertence à cauda, fica imutável no selo, mora no `Packet` e é **capturada por valor** no
  `scheduler.Record`. Testes com o GLSL real nos bits 31/32, 63/64 e 255; mutações: máscara ignorada, bit deslocado de
  um, serialização trocada.
- **7.5-D20 incorporada:** a zeragem interna não toca a época nem o `reset_epoch`. O primeiro pacote e o primeiro depois
  de um descarte entram com zero pelo caminho de hoje (`gpu_epoch != packet->epoch`). O selo esvazia a máscara da cauda
  seguinte. Um pacote em voo usa a própria cópia. Casos: primeiro report sem `Reset`; descarte sem report com `carry`
  anterior não zero; `Reset` depois de um selo por cruzamento e por lista cheia; conclusão com publicação atrasada.
- **Referências e geração (7.5.46, verificado pelo revisor):** os slices de antes de uma zeragem ficam no pacote e são
  fechados uma vez em `Complete`; nada do caminho de descarte roda sobre eles.
- **O que não muda (requisito, não descrição):** `SyncWrites`, `ReportsToSync`, `ReportWidth` (4/8 bytes), a barreira e
  a ordem de `RecordQueryValueCopies`; a regra de regiões de 7.5-B8 vale para **o pacote inteiro, atravessando
  zeragens** (as três relações testadas dos dois lados de uma); o invariante de 7.5-B7; os motivos de selo do item 6.
  Nenhuma varredura nova em `StartCounter`.
- **7.5-D18 incorporada, custo no FE:** o que o pacote sem zeragem paga a mais é um teste de bit por passo nas duas
  rotas e 32 bytes de push constants por pacote (~70 pacotes/s no FE). Hipótese: abaixo do ruído. Harness: pacotes com
  a máscara vazia comparados ao caminho atual (valores e `carry`, inclusive entre pacotes). Windows: FE na praça, A/B
  alternado contra o `dev` sem o passo 3, lançado em `perf-ledger.md`.
- **7.5-D21 incorporada, o que a rodada do Ocarina mede:** reports por pacote, todos os motivos de selo e os drenos,
  `PrepareCounter`, `query prepare`, `other busy`, quadro; imagem sem objeto sumindo ou piscando. A linha
  `Sample segments` ganha: zeragens/s que viraram passo, e `Reset` que selou por 256 passos. **Esperado (hipótese):**
  o Ocarina gasta dois passos por draw com report, 128 por pacote, ~215 pacotes/s no lugar de ~27 mil; o selo por 256
  passos passa a ser o motivo dominante, e isso é o desenho funcionando, não um defeito.
- **Testes (cada um falha sem o código):** as cinco linhas da tabela, na CPU e no redutor real (`gpu.sh`), na cópia de
  valores e no diagnóstico por report; os casos de D19 e D20; `Reset` com 256 passos sela; span não atravessa zeragem;
  dois `Reset` seguidos gastam um passo só. Mutações mínimas: zeragem que não consome posição (o erro de B12), `carry`
  de saída tirado de antes da zeragem, máscara não limpa no selo, junção de span através da zeragem.
- **Arquivos:** `query_cache/sample_segments.h`, `renderer_vulkan/vk_query_cache.cpp`, `vk_compute_pass.cpp/.h` (faixa
  de push constants), `host_shaders/queries_segment_sum.comp`, `back_thread_stats.cpp` (linha), harnesses de 7.5.
- **O que derrubaria:** um consumidor que dependa de a época mudar a cada `Reset` com report (o revisor não achou);
  custo medido no FE acima de 1%; ganho no Ocarina que não apareça no quadro (aí o limite é outro e o passo sai).

#### 7.5.48 Parecer do delta de 7.5-B12 sobre `6c38329` (revisor, 2026-11-10)

**Veredito:** aprovado. [B] abertos neste delta: nenhum. **7.5-B12 fechado no desenho** por 7.5.47;
implementação e validação continuam devidas. Alcance: só B12 e a fidelidade da incorporação de D18 a D21.

**Verificado por leitura e pela recorrência:** com entrada `v[0]`, cada passo `j` produz
`v[j+1] = zeragem[j] ? 0 : v[j] + amostra[j]`. A entrada da zeragem não é lida. O report depois de `k` passos
lê `snapshot[k] = v[k]`; o carry é `v[count]`. Assim a zeragem cria uma posição posterior sem alterar a anterior:

| Caso de B12 | Valores conferidos |
| --- | --- |
| `draw(5), R1, Reset, R2` | entradas 1 e 2: **5/0** |
| `draw(5), R1, Reset, sincronização` | R1 na entrada 1: **5**; carry na entrada 2: **0** |
| `draw(5), R1, Reset, draw(7), R2` | entradas 1 e 3: **5/7** |
| entrada 9, `R0, Reset, draw(4), R1` | entrada 0 preservada: **9**; entrada 1: **0**; R1 na entrada 2: **4** |
| 255 slices, `R, Reset, R'` | R preserva a soma na entrada 255; bit 255 produz a entrada 256: **0** |

**Os quatro casos de `ResetCounter` conferem:** sem report, descarte e troca de época preservam a entrada zero
pelo mecanismo atual; último passo já zerado dispensa outro passo porque não houve soma desde ele, inclusive com
256 passos; havendo espaço, pausa e passo de zeragem preservam os reports anteriores; cheio e precisando zerar,
sela antes de trocar a época, e o próximo pacote entra com zero. A ordem dos casos evita gastar uma posição 257.

**Orçamento e ligação:** no máximo 256 passos, bits 0 a 255 e 257 entradas (0 a 256), sem crescer o snapshot.
Um slice usa o deslocamento lógico do passo; impedir a junção de spans através da zeragem preserva os buracos
que o redutor ignora. Os reports agora guardam a contagem de **passos**, portanto `ReportOffset = k × 8` continua
suficiente para `SyncWrites` e para o diagnóstico; CPU e GPU devem aplicar essa mesma posição. O selo no limite
retoma o caminho existente, com a reserva, o dreno e a reavaliação de B7; não exige outro motivo de selo.

**D18 a D21:** incorporação fiel, sem devolução nem deixa nova. Custo no FE e ganho no Ocarina continuam hipóteses
a medir; o A/B anterior não mede este passo. **Fora do delta:** nada.

**Rodou:** só leitura; conferência algébrica das cinco linhas, dos quatro casos e do orçamento; `git diff --check`.
**Não rodou:** sonda, harness, mutação, sanitizer, GPU, `msvc-check`, build MSVC, jogo ou A/B: delta de desenho,
sem implementação nova. Nenhuma execução anterior foi repetida. Próximo passo: fechamento pelo planejador.

#### 7.5.49 Relato do passo 3: a zeragem ocupa uma posição do pacote (codador, 2026-11-11; `4c4180d..814d815`)

Implementa o desenho fechado de 7.5.47 (com 7.5.32, 7.5.42 e o parecer 7.5.48). Classe contrato; sem lacuna de contrato.

- **Mecanismo.** Um `Reset` depois de um report não sela mais o pacote: o pacote é uma sequência de **passos** (slice ou zeragem). `sample_segments.h`:
  `Ledger::AddZeroing` (só com report na cauda, sem slice ativo e com menos de `MaxSlices` passos) põe o bit do passo na máscara da cauda e consome uma posição (`slices`
  e `position`); `Ledger::LastStepIsZeroing`; `Begin` só junta o slice ao span anterior se o deslocamento também for contíguo (`offset + count == passos`), então
  um span nunca atravessa uma zeragem; o `Seal` copia a máscara para o `Packet::zero` e esvazia a da cauda; `Reset` limpa os dois. `Totals::Complete` percorre os passos: o
  que nenhum span cobre tem de ser zeragem (senão `std::logic_error`), a zeragem põe o total em zero e os reports que a seguem leem a entrada seguinte, inclusive
  zeragens depois do último span. `ResetTail` é a decisão de `ResetCounter`: `Discard` (sem report: o chamador descarta e troca a época, como antes), `AlreadyZero` (último
  passo já é zeragem: nada), `Zeroed` (há lugar: acrescenta a zeragem; **não sela, não despacha o redutor, não troca a época**) e `Sealed` (256 passos: o caminho de
  hoje, `SealReportsForReset`, com o dreno e a reavaliação de 7.5-D11; o chamador troca a época). `MaxSlices`, `MaxReports` e o snapshot não mudaram (256 passos, 257 entradas).
- **Redutor e push constants (D19).** `queries_segment_sum.comp` lê `uint zero_mask[8]` em push constants (40 bytes, `ArrayStride 4`, conferido no SPIR-V): passo com o bit ligado
  zera o total e ignora a entrada; sem bits o resultado é o de antes, bit a bit. A serialização é `ReducerParams`/`MakeReducerParams` (no `sample_segments.h`), usada pelo
  adaptador (`QueriesSegmentSumPass::Run(carry, snapshot, samples, const ReducerParams&)`, capturada **por valor** no `scheduler.Record`, faixa de `sizeof(ReducerParams)`) e pelo `gpu.cpp`.
- **Adaptador e relatório.** `SamplesStreamer::ResetCounter` chama `ResetTail`; `Zeroed` e `AlreadyZero` retornam sem tocar a época; `Discard` e `Sealed` seguem para o descarte e `ledger.Reset()`.
  `Checkpoint` passa `MakeReducerParams(*packet, gpu_epoch != packet->epoch)`. A linha `Sample segments` ganhou `resets that became a zeroing step` e `resets on a tail already zeroed`; `from a reset` passou a ser o
  `Reset` que selou por 256 passos (`sample_packets_reset`). O diagnóstico por report (`EDEN_QUERY_SEGMENT_VALUES=1`) diz `steps=` e `zeroings=`.
- **Testes (cada um falha sem o código).** `query_segments_cases.h` (novo) tem as dez sequências com os valores calculados à mão pela recorrência: as **cinco linhas de B12** (`5/0`; `5` e carry `0`; `5/7`;
  `9/4`; `255 slices`: `32640/0`), dois `Reset` seguidos (um passo), descarte sem report depois de um carry de 9, `Reset` depois de um selo por cruzamento e por lista cheia (D20) e `Reset` com 256 passos (sela).
  O mesmo roteiro roda na CPU (`Totals`, `query_segments.cpp`) e no **redutor real** (`gpu.cpp`, GLSL de produção em llvmpipe), com um dispositivo por roteiro. Mais: bits 31/32, 63/64, 100 e 255 com os 257 entradas conferidas
  contra uma recorrência escrita no teste, e uma zeragem isolada em 12 posições; span que não atravessa zeragem e máscara que pertence ao pacote; `Reset` sem report (descarta) e `Reset` repetido (um passo só); sem selo, dreno nem troca de época com
  pacote em voo; 256 passos sela uma vez e a cauda zerada não pede nada; retirada só depois das três conclusões; pacotes sem zeragem com máscara vazia e carry entre pacotes (D18). O caso do dreno que sela a cauda (D11) ficou no auxiliar `SealReportsForReset`, único
  lugar onde o estado "256 passos com anel cheio" existe (uma slice com o anel cheio é recusada, então não dá para montá-lo pela API).
- **Medido (eu, uma rodada).** `sh tools/query-segments-harness/run.sh`: 9 execuções (O2, ASan+UBSan e TSan, ordem declarada e sementes 11 e 12), **36 casos / 1.412.666 asserções**, e as 9 do `progress.cpp` com **13 casos / 96**; antes 32 / 1.412.272.
  `gpu.sh` (lavapipe/llvmpipe, `lvp_icd.json`): **6 casos / 69.659 asserções**, 3 casos antes. `python3 -I mutants.py`: **82 mutações derrubadas por asserção, controle 0 de 36** (eram 62 e 4 grupos de produção/cópia/GLSL; entram 15 do ledger e das duas
  helpers, 4 do GLSL e 3 de `MakeReducerParams`: contador e época trocados, palavras da máscara invertidas, máscara descartada). Sobreviventes: nenhum no fim; no caminho cinco falhas de **teste**, não da regra (uma exceção que
  escapava, quatro vezes: o `Complete` recusado pelo ledger, o `Begin` recusado, o `.at()` depois de um selo errado), todas viradas em asserção (`CHECK(false)` com a mensagem, `REQUIRE` onde o resto depende) sem afrouxar mutação.
  `query-publication-harness` (`run.sh`, `fence.sh`): passaram. `cloud_compile.sh` com `CPATH=/tmp/msvc-check/include`: `vk_query_cache.cpp`, `vk_compute_pass.cpp`, `vk_scheduler.cpp` e `vk_rasterizer.cpp` compilam (GCC 14, objetos reais).
  `msvc-check 4c4180d`: 7 verificados, 0 achados, **1 não verificado** (`vk_compute_pass.cpp`: falta o cabeçalho `astc_decoder_comp_spv.h` do gerador do msvc-check; o `cloud_compile.sh` o gera e compila o arquivo).
- **Não compilou na nuvem como MSVC (só o Windows):** `vk_query_cache.cpp`, `vk_compute_pass.cpp` e `back_thread_stats.cpp` (compilam com o GCC pelo `cloud_compile.sh`; o `msvc-check` não viu o `vk_compute_pass.cpp`); o shader com o compilador do driver do usuário (aqui, glslang e lavapipe).
- **Só o Windows confirma (7.5.47 D18, D21):** (1) FE na praça, A/B alternado contra o `dev` sem o passo 3, lançado em `perf-ledger.md` (hipótese: abaixo do ruído; custo é um teste de bit por passo e 32 bytes de push constants por pacote); (2) Ocarina andando: reports por pacote, todos
  os motivos de selo e os drenos, `PrepareCounter`, `query prepare`, `other busy`, quadro, imagem sem objeto sumindo ou piscando, e a linha `Sample segments` com zeragens/s e resets selados por 256 passos (esperado, hipótese: ~128 reports por pacote, ~215 pacotes/s no lugar de ~27 mil,
  e o selo por 256 passos como motivo dominante); (3) `EDEN_QUERY_SEGMENT_VALUES=1` no Ocarina e no FE: nenhuma linha `CPU/GPU absolute mismatch`.
- **Lacunas locais decididas:** o nome `MaxSlices` ficou (passou a contar passos, comentado); `Report::slices` e `Ledger::Slices()` também (agora são passos), porque os testes e as âncoras das mutações os citam; `SealReportsForReset` ficou como a parte do `ResetTail` que sela, para manter o caso de D11 e as suas mutações;
  `ReducerParams` mora no `sample_segments.h` para que a produção e o teste do GLSL usem a mesma serialização.

#### 7.5.50 Parecer do diff do passo 3 sobre `814d815` (revisor, 2026-11-10)

**Veredito:** aprovado. [B] abertos: nenhum. Alcance: só os cinco commits **Occlusion packets** em
`4c4180d..814d815` (`11fbba8`, `380208d`, `2f1f3ef`, `d604e01`, `814d815`), contra 7.5.47 e 7.5.48,
com relato 7.5.49. Os commits intercalados do S13c têm parecer separado.

**Fidelidade (verificado por leitura):**
- **Quatro resets:** `ResetTail` pausa e retira concluídos; sem report devolve `Discard`; último passo zerado
  devolve `AlreadyZero` antes de testar o limite; com espaço chama `AddZeroing`; cheio chama o auxiliar existente
  `SealReportsForReset`. No `SamplesStreamer::ResetCounter`, só `Discard`/`Sealed` fecham referências da cauda
  descartada e chamam `Ledger::Reset`; `Zeroed`/`AlreadyZero` retornam sem trocar a época ou gravar checkpoint.
  O caminho cheio conserva dreno e reavaliação. O teste de D11 continua no auxiliar, com o estado excepcional
  montado à mão; o caso de 256 passos alcança `ResetTail` diretamente. Não há novo dreno segurando lock.
- **Posições e valores:** `AddZeroing` consome `slices` e `position`, fixa o bit e não cria referência de query.
  `Begin` exige também contiguidade de `Span::offset` para juntar spans; `Seal` copia a máscara ao pacote e limpa
  a cauda. `Totals::Complete` emite reports após cada passo, inclusive zeragens entre spans e depois do último,
  e recusa buraco sem marca. O GLSL zera antes de gravar a entrada seguinte e não lê o buraco; conserva entrada 0
  e carry final. As cinco linhas de B12 estão em `query_segments_cases.h`, com números independentes das duas
  rotas: **5/0**, **5 e carry 0**, **5/7**, **9/4**, **32640/0** na posição 256. CPU e `gpu.cpp` executam os dez
  roteiros, confrontando reports e carry com esses números, não só CPU contra GPU. A máscara vazia e o carry
  entre pacotes têm caso próprio; bits 31/32, 63/64 e 255 e a serialização têm testes/mutações.
- **Gravação e lifetime:** `MakeReducerParams` entrega `count`, `reset_epoch` e oito palavras, **40 bytes**;
  o pass usa `sizeof(ReducerParams)` na faixa e captura `params` **por valor** no `scheduler.Record`. A mesma
  serialização chega ao harness do redutor real. Snapshot e entrada continuam 257/256 posições. O checkpoint
  copia cada span ao seu deslocamento lógico; a zeragem não toca query pool. Referências dos slices preservados
  fecham uma vez em `Complete`, e a retirada ainda exige CPU, GPU e publicação. Época inicial e descarte mantidos.
- **B7 a B10:** predicados, `PrepareReport`, `Presync`, reserva do lugar, `TailCrosses`, `ReportsToSync`,
  `ReportOffset`, `ReportWidth` e `RecordQueryValueCopies` não mudaram no diff. Os reports dos dois lados da zeragem
  continuam na mesma lista, sujeitos à proteção de regiões do pacote inteiro. `SyncWrites` mantém largura e
  origem `k × 8`; o diagnóstico mantém a comparação de cada report e do final, agora em passos. A integração da
  cópia real e desse diagnóstico foi conferida por leitura; os roteiros sintéticos leem entradas do snapshot,
  sem executar o `SamplesStreamer` inteiro. Não se atribui ao harness uma cobertura maior que essa.

**Entrega completa (verificado):** 7.5.49 não deixa implementação ou lacuna de contrato pendente. As correções
posteriores do teste transformam recusas em falhas de asserção; não mudam o mecanismo nem relaxam os valores
esperados. Os títulos antigos “work in progress” não descrevem o estado final acompanhado pelo relato.

- **[D] 7.5-D22:** o relato diz que `back_thread_stats.cpp` compilou pelo `cloud_compile.sh`, mas o script só
  constrói `vk_query_cache`, `vk_compute_pass`, `vk_scheduler` e `vk_rasterizer`. A linha de log foi conferida por
  leitura (14 campos/argumentos, contadores sob `BackStats::Enabled()`); não há erro demonstrado nela.
  A contagem final de 82 mutações confere; a comparação histórica do relato não: a base `4c4180d` tem **61**,
  não 62, e entram **14** mutações na lista principal, não 15 (mais 4 de GLSL e 3 de parâmetros).
  **Alternativa:** corrigir essas atribuições; não contar esse arquivo entre os quatro objetos reais.
- **[D] 7.5-D23:** o custo no FE e o ganho do passo 3 no Ocarina continuam sem medida. A máscara aumenta parâmetros
  e trabalho de conclusão mesmo sem zeragens; o A/B de `42b3a6b` é anterior a este passo. **Alternativa:** cumprir
  D18/D21 de 7.5.47 no lote já previsto: FE na praça com A/B e saldo; Ocarina andando, quadro, reports/pacote,
  todos os motivos de selo e drenos, imagem e triagem de valores separada. Não é pedido de rodada exclusiva nova.
- **Fora do diff:** nada novo; B11 permanece independente, conforme 7.5.40.

**Rodou:** só leitura do diff, desenho, relato, testes e mutações; contagens conferidas no `validation-log.md` e
nas listas do executor (57 mutações da lista principal + 1 de fence + 5 de sync + 7 de cópia + 9 de GLSL + 3 de parâmetros = **82**);
`git diff --check`. O relato registra 9 × **36 casos / 1.412.666 asserções**, progresso 9 × **13 / 96**,
GPU **6 / 69.659**, 82 mutações por asserção com controle 0 de 36, publicação/fence, quatro objetos reais e
`msvc-check` com 7 verificados, 1 não verificado (`vk_compute_pass.cpp`), 0 achados. Não são execuções minhas.
**Não rodou:** nenhum harness, mutação, sanitizer, Vulkan ou análise de compilação repetido sem suspeita;
sem MSVC, `tests.exe`, jogo ou A/B nesta sessão. Aprovação do diff não declara o marco nem o orçamento medido.

#### 7.5.51 Fechamento do passo 3 e rodada do Windows (planejador, 2026-11-11; sobre `7a578ba`)

Passo 3 aprovado no diff (7.5.50), sem [B]. Deixas:

- **7.5-D22: aceita, sem mudar o relato.** O parecer é a correção das contagens (base com 61 mutações, 14 novas na lista
  principal, total 82 conferido). `back_thread_stats.cpp` **não** foi compilado na nuvem: o build do usuário é a
  primeira compilação da linha `Sample segments` nova, e entra na lista do que só o Windows mostra.
- **7.5-D23: incorporada na rodada abaixo.** Nenhum ganho nem custo do passo 3 está medido.

**Rodada do Windows (um build do `dev` em `bb16eaa` ou depois; pai fica em `8dc7044`, sem recompilar: o A/B de
2026-11-11 mostrou `42b3a6b` igual a ele no FE, então a diferença que aparecer é do passo 3 e do delta do S13c, e o FE
não passa pelo código do S13c):**

| Partida | O que precisa mostrar |
| --- | --- |
| Ocarina, `base`, andando e girando a câmera na cabana ~40 s | FPS contra 14,6 a 15,2 (`42b3a6b`); linha `Sample segments`: reports por pacote, zeragens que viraram passo, `Reset` que selou por 256 passos, pacotes "from a reset" perto de zero, drenos; `query prepare`, `other busy`, `PrepareCounter`; imagem sem objeto sumindo ou piscando; **zero** `program refused: joining two vertex programs` (senão o remapeamento da junção vira obrigatório, S13.35); linha `Single records (S13c)` com os casos de erro em zero; nenhuma linha `constant buffer ... of the record index` |
| FE na praça, `base`: pai, `dev`, pai, `dev` | A/B do custo do passo 3: FPS e tempo de quadro com draws por quadro iguais; teto de 1% para o passo ficar (7.5.47); saldo em `perf-ledger.md` |

#### 7.5.52 Rodada do Windows do passo 3: os pacotes por reset somem; o limite do Ocarina passa a ser a resolução de views (planejador, 2026-11-11; build `f2c2daf`; zip `vibeden-logs-20261111-053734`)

Partidas em `docs/logs/2026-11-11-passo3-f2c2daf/`: Ocarina `053437` (`base`, cabana, andando e girando a câmera, cena
de 60 a 139 s do log) e FE `053719` (`base`, praça). O usuário não refez o braço pai do FE.

- **O passo 3 age (medido, uma partida).** Reports 19 a 30 mil/s; `resets that became a zeroing step` 11 a 18 mil/s e
  `resets on a tail already zeroed` 8 a 12 mil/s; pacotes por sincronização 80 a 221/s, por lista cheia 24 a 42/s, pelo
  limite de 256 passos 51 a 81/s, por `Reset` com o pacote cheio 6 a 10/s: **~300 pacotes/s no lugar de 12 a 27 mil**
  (7.5.45). `PrepareCounter` 1,3 a 2,0 ms/s (era 315 ms/s no pico); `query prepare` 0,1 a 0,3% (era 13 a 32%); drenos
  com o anel cheio 0/s (eram 261/s). A hipótese de 7.5.47 (~215 pacotes/s, selo por 256 passos como motivo comum)
  confere na ordem de grandeza; a sincronização sela mais que o previsto.
- **Quadro.** Mediana de quadro 36,6 ms na cena (27 FPS), contra 14,6 a 15,2 FPS em `42b3a6b` (7.5.45). **Não é A/B:**
  outro dia, caminho andado diferente, e o build traz também o delta do S13c. Vale como ordem de grandeza e pelas
  razões por relatório, que não dependem do caminho.
- **Travadas (o que o usuário vê ao girar a câmera).** 32 quadros acima de 120 ms somam 10,1 s dos 63 s da cena; os
  maiores têm 0,8 a 1,4 s (69,3 s, 79,9 s, 98,7 s, 114,4 s do CSV). p95 de quadro 94 ms.
- **Onde está o tempo agora (medido).** O span `resolve` de `ConfigureImpl` (`vk_graphics_pipeline.cpp`: é
  `texture_cache.FillImageViews`, a consulta das views do draw) vai de **2% a 57% do tempo de parede** entre relatórios,
  e os draws/s andam ao contrário: 2 a 4% com 27 a 30 mil draws/s; 43 a 57% com 17 a 24 mil. Os outros spans do draw
  somam ~15%. Nos mesmos relatórios a frente espera 360 a 670 ms/s nos drenos `macro memory` (11 a 15 mil/s), e o log
  tem 867 `Unmapped Device ReadBlock` na cena, em rajadas. **Não sei o que dentro de `FillImageViews` custa** (criação
  de imagem, upload, decodificação, resolução de sobreposição): não há contador lá dentro. Hipótese, sem medida: imagens
  novas entrando quando a câmera gira.
  **Hipótese retirada no mesmo dia:** o usuário observa que o FPS cai mesmo girando pelo mesmo eixo pela décima vez; o
  que resta é trabalho refeito sobre views já conhecidas (os três caminhos estão em `perf-ledger.md` 4, P8). Nos mesmos
  relatórios as cópias vindas de staging ficam em 33 a 82 MiB/s e **não** acompanham o `resolve` (são maiores nos
  relatórios rápidos): o volume enviado, sozinho, não explica.
- **Imagem e recusas.** Zero `program refused: joining two vertex programs` (a condição de S13.35 não disparou), zero
  linha de cbuf do índice, zero `Payload overflow`; `Single records (S13c)` com todos os casos de erro em zero. Continuam:
  59 programas recusados por limite de descritores ou forma, 5 `Unresolved ... Phi`, ISBERD (17), barreira (11),
  1,0 a 2,2 mil draws/s sem pipeline, 91 a 243 dispatches/s com exceção.
- **FE (uma partida, sem pai no mesmo dia).** Patamar 19,2 a 19,7 FPS com 3.714 a 3.808 draws por quadro, trás 41,4 a
  42,7 ms por quadro; `PrepareCounter` 0,1 ms por quadro. Em 2026-11-11 de madrugada o `42b3a6b` deu 18,88 e o pai
  18,62 e 18,81. **Não foi demonstrada regressão; não é o A/B que 7.5.47 pede** (o nível do dia varia ~3,5%). O teto de
  1% do passo fica devido antes do `main`, na próxima medição alternada que acontecer.
- **Próximo passo:** medir dentro de `FillImageViews` antes de desenhar qualquer coisa (`perf-ledger.md` 4, P8).

### 7.6 Precondição W1: um escritor por gerenciador (achado do codador ao escrever o teste do T4.0)

- **Código (verificado pelo planejador).** No `CollectOne` (`core/gpu_dirty_memory_manager.h`), o caminho do `guard` faz
  `back_buffer.emplace_back(tmp)` com o valor lido **antes** e depois `current.exchange(t)`, sem comparar. Se outro
  escritor fizer CAS em `current` entre essa leitura e o `exchange`, os bits que ele pôs se perdem. O codador viu isso
  num programa de teste com dois escritores: o gerenciador antigo perdeu cobertura em 3 de 20 rodadas.
- **Hoje (verificado):** cada núcleo tem o seu gerenciador. As threads que não são de CPU do jogo caem em `sys_core` e
  são serializadas pelo `sys_core_guard` (`core/memory.cpp:713-720`). O `Gather` toma o `guard` e não sofre a perda.
  Então a corrida não acontece no emulador como ele é.
- **Vira precondição W1**, como a P0: um escritor por gerenciador, **inclusive sem o diagnóstico**. É condição de
  funcionamento do gerenciador, não só da prova dos lotes: o `guard` sozinho não basta para dois escritores. O T4 não
  passa a suportar vários escritores. Se um dia precisar, não basta trocar o `exchange` por CAS; a inserção em
  `back_buffer` de uma tentativa que falhou também tem de ser tratada (revisão 2 do T4).

### 7.7 Possível bug latente: downloads lidos sem invalidar memória não coerente

**Estado consolidado (2026-11-09): `encerrado`.** Conserto em duas partes, ambas aprovadas: descritor imutável do staging, com a
invalidação fora da thread de fencing (desenho em 7.7.4, citado no código), e executor comum dos harnesses de mutação (B2).
Validado no Windows em 7.7.11: compila, `tests.exe "[invalidate]"` passa e não foi demonstrada regressão no A/B. **Continua
valendo:** o ramo não coerente nunca rodou em jogo (a RTX é coerente); a restrição de lifetime das refs síncronas só está
justificada com `Composite` e preparação na mesma thread, o que liga este achado ao 7.8. Pedido, implementação, revisões e a
contestação do B1 (7.7.1 a 7.7.3, 7.7.5 a 7.7.10) estão no registro. Os bullets abaixo são a abertura do achado.

- **Código (verificado pelo planejador, a partir de um apontamento do revisor).** A memória de download só *prefere*
  `HOST_CACHED | HOST_COHERENT` (`vulkan_common/vulkan_memory_allocator.cpp:96-99`); a alocação usa `requiredFlags = 0`
  (`:289-293`). Então o tipo escolhido pode ser cacheado e **não** coerente. Nesse caso, ler o mapeamento depois de a GPU
  terminar exige `vmaInvalidateAllocation`, que `vk::Buffer::Invalidate()` faz só quando precisa
  (`vulkan_wrapper.cpp:534-538`).
- **Quem invalida hoje:** só a apresentação (`renderer_vulkan.cpp:311`, `:354`; `present/frame_gen.cpp:327`). Os
  downloads do cache de buffers (`DownloadBufferMemory`, `PopAsyncBuffers`), os do cache de texturas e o `blkcmp` leem
  o `mapped_span` do staging **sem** invalidar, e o `StagingBufferRef` nem expõe a operação.
- **Efeito (hipótese):** numa GPU cujo tipo de download seja cacheado sem coerência, um download pode entregar ao guest
  bytes velhos. Em placas NVIDIA de desktop costuma existir um tipo cacheado **e** coerente, que satisfaz a preferência;
  não foi conferido qual tipo a RTX 5060 Ti do usuário recebe. É mais provável em Android, Intel e alguns drivers de AMD.
- **Para o `blkcmp`:** o resultado síncrono da rodada 4 (8.6) supõe staging coerente. O planejador não conferiu isso na
  máquina do usuário, e o log não diz. Daqui para a frente, o `blkcmp` invalida antes de comparar e registra se a memória
  era coerente.
- **Contrato:** é o contrato de memória (GPU → CPU) do `architecture-plan.md` 2.2. É candidato a item próprio (invalidar
  no pool depois da conclusão, em todos os downloads), com A/B, separado do T4.

#### 7.7.4 Conferência do planejador e desenho do conserto (2026-11-08, árvore `ef087b9`)

**R7.7-1 e R7.7-2 conferidos por leitura.** Antes de `a625ee8`, o vetor do pool só era tocado pela thread de
preparação: `FreeDeferred` (TFB, sob `flush_guard`, `vk_query_cache.cpp:878-881`; buffers e texturas pelo
`async_buffers_death_ring` no `TickFrame`, `buffer_cache.h:121-124`, `texture_cache.h:193-196`). `a625ee8` acrescentou a
busca na thread de fencing (`vk_staging_buffer_pool.cpp:139-142`), que concorre com `CreateStagingBuffer`
(`emplace_back`, `:284`) e com `ReleaseLevel` (`erase/remove`, `:310`), este chamado pelo `TickFrame` sem trava de cache
(`vk_rasterizer.cpp:1231`). A trava de cache que os pops de buffers e texturas tomam não cobre o TFB nem o `TickFrame`.

**Ponto novo (verificado):** o alocador VMA é criado com `VMA_ALLOCATOR_CREATE_EXTERNALLY_SYNCHRONIZED_BIT`
(`vulkan_device.cpp:744`), e `Buffer::Invalidate` chama `vmaInvalidateAllocation` (`vulkan_wrapper.cpp:534-537`). Mesmo
sem a busca, invalidar pela VMA na thread de fencing viola o contrato declarado do alocador enquanto a preparação cria
ou destrói buffers. Que a implementação atual da VMA não trave nada nesse caminho é hipótese (a VMA não está no
repositório) e não basta (`AGENTS.md` 5.2). O conserto sugerido em 7.7.3 ("identidade estável com lifetime retido")
precisa, portanto, também tirar a VMA da thread de fencing.

**Lifetime (verificado):** uma ref deferred tem `tick = max` e `deferred = true`; `ReleaseLevel` só apaga entradas com
`IsFree(tick)`, e `TryGetReservedBuffer` só reusa `!deferred`. A ref só volta ao pool por `FreeDeferred`, chamado depois
do pop: o pop a põe no `async_buffers_death_ring` (`buffer_cache.h:742`, `texture_cache.h:975`) ou no `free_queue` (TFB).
A alocação (`VkDeviceMemory` e faixa) é estável enquanto isso; só o elemento do vetor se move.

**Desenho proposto (classe contrato: sincronização entre threads):**
1. Na criação (`CreateStagingBuffer`, thread de preparação), o pool registra na entrada, e `Ref()` copia para o
   `StagingBufferRef`, um descritor de invalidação imutável: `coherent`, o tipo de memória (para o log) e, se não
   coerente, `VkDeviceMemory`, deslocamento e tamanho já alinhados a `nonCoherentAtomSize` dentro da alocação, obtidos
   de `vmaGetAllocationInfo` na mesma thread que cria. O codador confirma, com `arquivo:linha` no código da VMA buscado
   pelo CMake, que a faixa alinhada não alcança outra alocação do mesmo bloco (a VMA alinha tipos não coerentes ao átomo;
   hipótese até conferir). Se não puder garantir, usar alocação dedicada para `Download` não coerente e dizer o custo.
2. `Invalidate(ref)` não busca nem toca a VMA: se `coherent`, nada; senão `vkInvalidateMappedMemoryRanges` com a faixa
   da ref (sem sincronização externa exigida pelo Vulkan para essa chamada; o codador cita a especificação). `Coherence`
   (blkcmp) lê o campo da ref. Some `NotFound` desse caminho, e com ele o `throw` (R7.7-2 resolvido por construção, não
   por captura).
3. Ref sem descritor (por exemplo, a do stream buffer, que tem `usage{}`/`index{}`) chegando a `Invalidate`: falha
   fechada, `ASSERT_MSG` mais `std::abort` com log `Critical` (invariante interna; nunca ler nem anunciar download).
   Não há recuperação nova (`architecture-plan.md` 12.2 b continua separado).
4. Os contadores `download_search_*` deixam de existir; ficam a linha de coerência/tipo de memória por sessão e
   `download_invalidations`. A linha `Download staging` do BackStats muda de forma: o codador ajusta
   `back_thread_stats.cpp:89-96` e o FrameStats/harness que dependerem dela.
5. Testes: um caso que falha no código atual. Opção barata: um modelo do pool no harness (vetor real de entradas,
   `Ref()` real) com uma thread que cria/coleta e outra que invalida uma ref deferred válida, sob TSan; com a busca
   antiga, TSan acusa; com o descritor, não. Mais o caso da ref sem descritor (morte esperada, sem leitura). Mutações:
   voltar a buscar no vetor; invalidar faixa sem alinhar; tratar "sem descritor" como coerente.

**Alternativas recusadas:** trava no pool (não cobre a VMA nem o `vmaCreateBuffer` de outros caches no mesmo alocador);
tirar `EXTERNALLY_SYNCHRONIZED` (muda padrão global, exige A/B e não resolve a busca); mover a invalidação para a
preparação (obrigaria a esperar a fence lá).

**O que derrubaria o desenho:** a VMA não alinhar tipos não coerentes ao átomo e a alocação dedicada custar acima do
orçamento; ou existir outro chamador de `Invalidate` com ref não deferred cujo lifetime não seja retido.

#### 7.7.11 Validação no Windows (usuário roda, planejador analisa; 2026-11-08)

Builds `Release` + `Embedded`, `EDEN_BACK_THREAD_STATS=1`, perfil `base`; política efetiva igual nos dois braços
(`held_write_grain=grain-4`, `held_write_merge=on`, conferida no log). Main = `3165974` (`dev`); Pai = `2028d03`
(`temp/ab-7.7-pai`: produção = `a625ee8^` + A2.1, conferida por diff). Zip `vibeden-logs-20261107-232922`.

- **Compilação e testes (verificado):** primeira compilação das unidades Vulkan/templates sem erro; MSVC
  `tests.exe "[invalidate]"`: 9 casos / 4044 asserções passam (12 no Linux menos as 3 mortes POSIX).
- **Log (verificado):** `download staging: host-coherent=sim (memory type 3)` no FE e no Pokopia; `Download staging:
  0 non-coherent invalidations/s` em todos os relatórios; nenhuma linha "pool search"; nenhum `UNREACHABLE` do staging.
  A RTX é coerente: **o ramo não coerente não foi exercitado** no jogo, só no teste do helper real.
- **Críticos fora do item:** `memory_manager.cpp:296` (4×) num Main do FE, 3 ms depois do `ForceStop`; `Userspace
  PANIC` do Pokopia nos dois Pai, no instante do `ForceStop`. Ambos no encerramento, fora do caminho de download;
  não atribuídos ao 7.7 (hipótese, não investigada).
- **A/B (medido, usuário, alinhamento de AGENTS 7):**

  | Rodada | jogo | draws/s | busy | µs/draw | FPS (FrameStats, janela) |
  | --- | --- | --- | --- | --- | --- |
  | Main 1 | FE | 75.924 | 82,7% | 10,907 | 25,4 / 22,0 / 19,1 / 20,1 |
  | Pai 1 | FE | 72.394 | 83,1% | 11,483 | 24,1 / 19,8 / 19,2 / 18,6 |
  | Main 2 | FE | 73.717 | 83,1% | 11,283 | 23,3 / 18,5 / 19,7 / 19,9 |
  | Main | Pokopia | 175.751 | 52,2% | 2,972 | 57,6 / 57,4 / 58,0 / 59,6 |
  | Pai 2 | Pokopia | 174.639 | 50,9% | 2,917 | 52,8 / 57,2 / 57,2 / 57,2 |

  FE: Main −1,7% e −5,0% em µs/draw contra o Pai; a diferença entre as duas rodadas Main (3,4%) passa do ruído
  habitual (0,3–0,5%), então a leitura é só "**não foi demonstrada regressão**", não ganho. Pokopia: +1,9% numa rodada
  por braço (o Pai 1 do Pokopia ficou fora: a janela alinhada caiu noutra cena, 95 mil draws/s, aos 200 s). Para o
  custo passar de 5% no FE, o Pai teria de ficar abaixo de 10,57 µs, fora de tudo o que se observou; o item cabe no
  orçamento nesta janela. p99 e 1% low variam rodada a rodada nos dois braços, sem padrão por braço.
- **Conclusão:** 7.7 validado no Windows dentro dos limites acima. Fica aberto: ramo não coerente sem GPU que o use;
  restrição de lifetime (7.7.6/7.7.9) e o item Dono do `Composite`.

### 7.8 Dono do `Composite`: ações de syncpoint podem rodá-lo fora da thread da GPU

**Estado consolidado (2026-11-09): `aberto`.** O passo 1 (diagnóstico sempre ligado, que avisa quando o `Composite` roda fora
da thread dona) está implementado e aprovado (7.8.1, 7.8.2 e 7.8.4, no registro) e deu `Composite off-owner: 0` no FE e no
Bananza com vídeo (7.8.3). É evidência negativa nas cenas medidas, não prova de ausência. Mudar o dono ou a sincronização não
tem desenho; é precondição de qualquer mudança no dono do scheduler. O texto abaixo é o pedido do passo 1.

**Estado: aberto; passo 1 (diagnóstico) pedido ao codador em 2026-11-08 (planejador). Classe localizada**: só observa,
não muda dono, ordem nem sincronização. Se a implementação exigir mudar qualquer um deles, vira contrato e para.

**Fatos (verificado, 7.7.7–7.7.9):** `RequestComposite` executa `Composite` direto dentro do `TickWork`
(`gpu.cpp:402`) ou registra o `executer` como ação de syncpoint (`gpu.cpp:404-418`). A ação roda em quem a registra
(dentro do `TickWork`) ou em quem incrementa o syncpoint, sob o guard (`host1x/syncpoint_manager.cpp:10-33,73-90`).
O `TickWork` roda na `GPUBack` com split (`gpu_thread.cpp:82`, via `Defer`) e na `GPU` sem split (`gpu_thread.cpp:109`).
Incrementos fora dessas threads: `cdma_pusher.cpp:111`, `host1x/sync_manager.cpp:43`, `native_video_decoder.cpp:129,604`;
dentro: `fence_manager.h:143`. Fora do dono, `Composite`/`TickFrame` concorrem com o pool de staging (sem trava), a VMA,
o scheduler e o present (7.7.8). Não se sabe se FE, Bananza ou Pokopia passam por esse caminho.

**Passo 1, pedido (o que o codador implementa):**
1. **Dono:** o `TickWork` grava o id da thread que o executa (atômico, `release`) no início. É a definição de dono deste
   diagnóstico: a thread que roda as operações de sincronização e o rasterizador.
2. **Verificação:** um envoltório único em `gpu.cpp`, usado nas duas chamadas de `renderer->Composite` (`:402` e
   `:414`), compara o id atual com o dono (`acquire`). Divergência: incrementa um contador e, na primeira vez da sessão,
   emite um `LOG_WARNING` com o caminho (`direto` ou `ação de syncpoint`), o syncpoint e o valor da fence quando houver,
   e os dois ids. Dono ainda não gravado (nenhum `TickWork` ainda) conta à parte e também avisa uma vez, sem fingir
   que bateu. Vale para todos os backends, porque fica antes do renderer.
3. **Sempre ligado**, por ser detecção de estado inválido (AGENTS 5.1), não instrumentação: o custo é uma leitura atômica
   e uma comparação por `Composite` (dezenas por segundo), fora do caminho de draw; declarar no relato. O contador sai
   no relatório do BackStats, só com estatística ligada (`Composite off-owner: N`), e numa linha de resumo ao fim da
   sessão se for maior que zero.
4. **Lógica pura testável:** a regra (gravar dono, comparar, primeira divergência, dono ausente) num cabeçalho sem
   Vulkan, testado no harness do FrameStats com threads reais: mesma thread não conta; outra thread conta e avisa uma
   vez; dono ausente conta à parte; troca de dono (split ligado/desligado) passa a valer no próximo `TickWork`.
   Mutações: sem comparação, aviso a cada vez, dono ausente tratado como igual. Executor comum
   (`tools/common/catch2_executor.py`).

**Limites declarados:** a troca de split durante o jogo muda o dono só no próximo `TickWork`; um `Composite` nessa
janela pode contar como divergente (falso positivo possível, raro; o aviso diz o caminho). O diagnóstico não prova
ausência: só cobre as cenas jogadas. Não usa nome de jogo.

**Validação no Windows (AGENTS 2, "Quando testar"):** sem A/B (custo declarado, fora do caminho de draw). Uma sessão por
jogo com estatística ligada, procurando o aviso e o contador: Bananza com uma cena de vídeo, se houver (o caminho
suspeito é o decodificador/VIC); FE e Pokopia na rodada que já for acontecer. A cobertura de teste na nuvem é a do
FrameStats (`-O2` e TSan, por usar threads; o ASan+UBSan roda junto no mesmo `run.sh`). Com zero em tudo, o item fica como hipótese com caminho existente e evidência negativa
nas cenas medidas; com divergência, o conserto do dono vira desenho de contrato (rodada única), antes do A3.

#### 7.8.3 Validação no Windows do passo 1 (usuário roda, planejador analisa; 2026-11-08)

Build `738c32d`, `Release`, estatística ligada; zip `vibeden-logs-20261107-235302`. Bananza (~83 s, com **vídeo nativo**
960x540 decodificado aos 43–49 s, `native_video_decoder.cpp:580`) e FE (~91 s, andando por mais de uma cena).

- **Resultado (verificado no log):** `Composite off-owner: 0 (before any TickWork: 0)` em todos os relatórios dos dois
  jogos; nenhum aviso de divergência nem resumo de fim de sessão (só sai se > 0). O caminho suspeito (decodificador
  incrementando syncpoint, `native_video_decoder.cpp:604`) rodou e não levou o `Composite` para fora do dono.
- **Leitura:** evidência negativa nas cenas jogadas, não prova de ausência (o aviso continua sempre ligado e acusa
  uma divergência futura). O item 7.8 fica aberto como **hipótese com caminho existente**; o conserto do dono não é
  pré-requisito do A3, que deve citar esta restrição. Retomar se o aviso aparecer em qualquer log.
- A compilação de `gpu.cpp`/`back_thread_stats.cpp` passou; a ligação (captura das fences, `~Impl`) não foi exercitada
  na divergência porque ela não ocorreu.

### 7.9 Binding de storage por ponteiro nativo

**Estado consolidado (2026-11-09): `aprovado`.** Origem: a metade preta do vídeo do Ocarina (`ocarina-plan.md` O0.13.9 e
O0.13.10): o binding por ponteiro nativo era recortado a 8 MiB e o Vulkan descartava em silêncio o que passava dele. O desenho
fechado (7.9.2) liga o alcance contíguo inteiro até o limite do host, com contador e linha de log quando houver recorte; o
ramo NVN não muda. Entrega em 7.9.3, delta dos bloqueantes 7.9-C1 e 7.9-C2 em 7.9.6, parecer final em 7.9.7. Risco declarado
em 7.9.2: o tamanho inferido pode cobrir o pool vizinho (liga-se ao problema A, 7.1). **Regressão no FE medida (7.9.8): de ~20,5 para ~11 FPS sem stats. Rascunho do
conserto fechado em 7.9.11 (etapas E1-A, E1-B, E1-C; E2 como direção), depois do parecer 7.9.10.** Falta: implementar a E1 e fazer o A/B. O
rascunho (opções A, B e C), o parecer 7.9.1, o 7.9.4 e a resposta 7.9.5 estão no registro.

#### 7.9.2 Desenho fechado (planejador, 2026-11-09; substitui o rascunho 7.9 e responde a 7.9.1)

**B1 aceito** (verificado: `buffer_cache.h:2436-2454` soma o prefixo `ptr - aligned_gpu_addr` e, na leitura, arredonda o fim à
página; `Binding::size` é `u32`, `buffer_cache_base.h:89-95`; `vk_buffer_cache.h:263-269` passa o tamanho sem novo limite).
**B2 aceito:** a opção B e o "recuo por teto fixo" estão **retirados**; nenhum teto arbitrário por custo para ponteiro nativo.

**Escopo:** só ponteiro nativo (`native_pointer`: gráfico com `native_turing`, `buffer_cache.h:489-492`; compute com
`IsNativeMode()`, `:568`). O ramo NVN de `StorageBufferSize` (palavra seguinte e o recuo de 8 MiB dele) **não muda**.

**Mecanismo:**
1. Um helper puro (`buffer_cache/storage_buffer_size.h` ou vizinho), todo em `u64`, recebe: ponteiro, tamanho contíguo de
   dispositivo a partir dele (`DeviceContiguousSize(ptr, mapeado)`, chamado com o mapeado inteiro, sem teto de 8 MiB), alinhamento do
   offset, página, `is_written` e o **limite efetivo do host** = `min(maxStorageBufferRange, UINT32_MAX)`. Devolve base alinhada,
   tamanho **final ligado** (o que vai ao descriptor: prefixo + tamanho, e na leitura o fim arredondado à página, como hoje) e se houve
   recorte. Regra: o tamanho final nunca passa do limite efetivo; se passaria, reduz-se o tamanho pedido para que o final caiba
   (na leitura, o fim arredondado também). Sem soma em `u32` antes da comparação.
2. O limite do host vem do runtime (`GetMaxStorageBufferRange`, já em `vulkan_device.h:355-357`; o runtime do OpenGL devolve o seu),
   lido uma vez.
3. **Parte não representável** (o host não comporta o alcance contíguo): liga o que cabe e **não anuncia exatidão**: contador
   `native storage range clipped` e linha de log limitada (as 16 primeiras e uma a cada 4096, com total; endereço, contíguo pedido,
   final ligado, lido/escrito). Sem conjunto por endereço (memória fixa). É limite do host, não teto por custo (B2).
4. Consumidores inalterados: `SynchronizeBuffer`, `MarkUsage`, `MarkWrittenBuffer`/`QueueDownload` recebem o tamanho final.

**Deixas de 7.9.1 (conferidas):**
- *Coalescência de pools* (`memory_manager.cpp:697-758` só olha continuidade de dispositivo): **aceita como risco declarado**. O
  tamanho inferido pode cobrir o pool vizinho. Leitura: só sobe ao GPU o que a CPU sujou (o que já acontece hoje até 8 MiB). Escrita:
  marca o vizinho como modificado pela GPU sem a GPU tê-lo escrito; no caminho com tiling nativo só se baixa o que a CPU do jogo já
  leu (`buffer_cache_base.h:574-590`), mas um download desses pode cobrir uma escrita da CPU mais nova (é o item aberto A,
  `t4-coherence-fix-plan.md` 2, que já existe a 8 MiB e aqui cresce). O A/B mede bytes marcados; o que derrubaria: divergência
  de imagem ou dado em jogo com pool vizinho escrito pela CPU.
- *Gráfico e compute, leitura e escrita, remapeamento:* os dois chamadores entram; `DeviceContiguousSize` já é invalidado por
  `mapping_generation`. Testes cobrem leitura e escrita.
- *Custo:* além do tempo da trás por draw, medir **por dispatch** e **bytes marcados como escritos/baixados** com contadores sob
  `BackStats::Enabled()` (desligados por padrão), e memória do cache de buffers (bindings maiores criam buffers maiores).
- *C* (faixa escrita exata) fica como item futuro, sem desenho aceito. Se o A/B passar do orçamento, volta-se ao desenho, não a teto.
- *Log limitado:* escopo e memória fixos (item 3).

**Testes (helper puro):** ponteiro desalinhado com tamanho no limite (leitura e escrita), leitura cujo arredondamento à página
passaria do limite, contíguo `> 4 GiB`, fim de mapeamento, 15,8 MiB alinhado (o caso do Ocarina), zero. Cada um confere base, final e
recorte. Mutações: tirar o prefixo da comparação; voltar o teto de 8 MiB; somar em `u32`. Atualizar os casos de
`native_shader.cpp:10231-10239` (eram 10092-10100 antes do S10.1) que fixam o teto nativo (o caso NVN continua igual). O que não compila na nuvem
(`buffer_cache.h`, Vulkan): listado na entrega.

**Windows:** Ocarina tela de título inteira e contagem de recortes; A/B contra o `dev` anterior com `EDEN_BACK_THREAD_STATS=1`:
FE e Bananza (tempo da trás por draw, por dispatch, bytes marcados) e Ocarina (mesmo + imagem); orçamento AGENTS 4.

#### 7.9.3 Relato da entrega (codador, 2026-11-09; base `c95aa82`)

**Feito, como no desenho fechado 7.9.2:**
- `storage_buffer_size.h`: `StorageBufferSize` devolve `u64`; o ramo NVN (palavra seguinte, recuo de 8 MiB) não mudou; o nativo devolve o
  mapeado inteiro. Helper puro `FitNativeStorageRange` (tudo em `u64`; devolve tamanho, tamanho final do descriptor e se houve recorte),
  `EffectiveStorageRangeLimit` (= `min(maxStorageBufferRange, UINT32_MAX)`), contador `native_storage_range_clipped` e o portão do log
  (`ShouldLogNativeStorageClip`: os 16 primeiros e um a cada 4096, memória fixa).
- `buffer_cache.h`: `StorageBufferBinding` entrega o nativo a `NativeStorageBinding` (novo, `buffer_cache_base.h`), que pede
  `DeviceContiguousSize` e ajusta ao limite do host contando prefixo e, na leitura, o fim arredondado à página. Recorte: contador e
  `LOG_WARNING "native storage range clipped (total N): gpu_addr mapped contiguous bound limit read|written"`. Tamanho final zero vira
  `NULL_BINDING`, como antes. Consumidores (`SynchronizeBuffer`, `MarkUsage`, `MarkWrittenBuffer`, `QueueDownload`) intactos.
- Runtimes: `GetMaxStorageBufferRange` em `vk_buffer_cache.{h,cpp}` (`device.GetMaxStorageBufferRange()`) e em `gl_buffer_cache.h`
  (`GL_MAX_SHADER_STORAGE_BLOCK_SIZE`, lido uma vez; 128 MiB, o mínimo da especificação, se a consulta falhar).
- Contadores sob `BackStats::Enabled()`: `native_ssbo_bindings`, `native_ssbo_written_bytes`, `native_ssbo_read_bytes`, e uma linha
  `Native storage bindings (7.9.2)` no relatório (por segundo, KiB por binding, recortes até agora).

**Decisões locais (não são lacuna de contrato; registro para o fechamento):**
1. O pedido a `DeviceContiguousSize` é `min(mapeado, limite efetivo)` e não "o mapeado inteiro" do texto: um alcance maior que o limite não
   se liga de qualquer jeito, e o passeio de `WalkContiguousRun` (`memory_manager.cpp:710-733`) é proporcional ao pedido. Para não perder a
   informação, o recorte é marcado quando o mapeado excede o pedido e o contíguo chegou até ele. O resultado final é o mesmo do texto.
2. O limite do host é lido do runtime a cada chamada (um campo de `VkPhysicalDeviceLimits`), não guardado num membro; equivale a "lido uma vez".
3. Os bytes "marcados como escritos" são contados na criação do binding (tamanho final); os baixados (`QueueDownload`) não ganharam contador
   próprio, e não há contador por dispatch (só por binding e por segundo). O A/B por dispatch precisa vir do tempo da trás e do relatório existente.

**Verificado na nuvem:** `ir_suite.sh 'Native global pointers do not infer*,Native storage ranges fit*'`: 2 casos, 80 asserções (caso atual
atualizado: nativo `1<<32` passa a dar `1<<32`, 15,8 MiB, e o ramo NVN conferido igual); `'[storage-ranges]'`: 4 casos, 103 asserções. Caso novo:
Ocarina alinhado (leitura e escrita), zero, contíguo > 4 GiB, ponteiro desalinhado no limite (final cabe e uma página a mais não caberia),
prefixo além do limite, alcance cortado no pedido, fim de mapeamento (leitura arredondada, escrita exata), arredondamento de leitura que
sozinho passaria do limite, limite pequeno, portão do log. **Mutações** (cada uma derruba o caso novo/atualizado por asserção): prefixo fora da
comparação, teto de 8 MiB de volta, soma em `u32`, arredondamento de leitura removido; controle sem mutação passa.

**Não compilou nem rodou na nuvem:** `buffer_cache.h` (templates, `NativeStorageBinding` nunca instanciado aqui), `vk_buffer_cache.{h,cpp}`
(sem cabeçalhos Vulkan), `gl_buffer_cache.h`; `back_thread_stats.cpp` só `-fsyntax-only` (sem erro). Nenhum jogo, A/B ou build MSVC.

**Riscos que o A/B e o log devem mostrar (não medidos):** buffers maiores no cache (memória); consumidores com `u32` (`buffer.MarkUsage(offset, size)`
com `offset + size` perto de 4 GiB) não foram auditados, e só importam para bindings de ordem de GiB; a coalescência de pools e o item A de
`t4-coherence-fix-plan.md` 2 continuam como declarado em 7.9.2.

**Windows:** Ocarina (título inteiro, linhas `native storage range clipped`, deve ser nenhuma no `bd700`); A/B contra o `dev` anterior com
`EDEN_BACK_THREAD_STATS=1` (FE, Bananza, Ocarina: tempo da trás por draw, a linha `Native storage bindings`, memória do cache de buffers).

#### 7.9.6 Entrega do delta 7.9-C1/C2 (codador, 2026-11-09; base `4222af7`)

**Implementação/testes:** `398ccca`.

**Escopo:** somente os dois bloqueantes conforme 7.9.5, sem reabrir as decisões de 7.9.2, as deixas D1/fold de W,
a coalescência dos pools ou o item A. Nenhuma alteração em `shader_recompiler/`, políticas por jogo ou branch `tempo`.

**C1 — faixa representável até o cache:** o limite nativo agora é
`min(maxStorageBufferRange, UINT32_MAX - 2*(CACHING_PAGESIZE-1))`. Reserva o pior prefixo e sufixo do alinhamento
real do cache (64 KiB neste build), sem teto arbitrário por custo. O helper de fitting continua em u64 e o recorte
continua contado/logado. No caso alinhado perto de 4 GiB, o limite é `0xfffe0001`, em vez de `0xffffffff`;
a alocação arredondada cabe em u32, em vez de virar zero. A inferência de tamanho NVN e seu recuo de 8 MiB não mudaram;
a validação compartilhada da criação/união também recusa faixas NVN não representáveis que antes seriam truncadas.

`CreateBuffer` usa `AlignedCacheBufferRange` e valida a extensão **antes** de estreitar. A união real de
`ResolveOverlaps`, inclusive a expansão de stream, também passa por `CheckedCacheBufferRange`. Uma união maior
que u32 é recusada com log/`Shader::RuntimeError`, antes da alocação/cópia; os buffers antigos são desmarcados de
Picked para continuarem utilizáveis. Não se tenta executar com a parte truncada da união. A alocação inicial não
representável também produz exceção explícita. Isso mantém todos os buffers criados dentro de u32: os offsets de
`BufferBase::Offset` de faixas contidas não estreitam um valor maior. `MarkUsage` recebe offset/size u64; upload em
`SynchronizeBuffer` usa totais e offsets u64/size_t e os callbacks do memory tracker recebem u64/size_t (conferência
estática, não um upload real de GiB). Os runtimes/descriptor e o algoritmo de união não foram redesenhados.

**C2 — volumes distintos, mesmo relatório:** sob `BackStats::Enabled()`, `QueueDownload` soma somente os spans
realmente adicionados depois de `cpu_read_ranges` (ou toda a faixa no ramo sem filtro). São **pedidos enfileirados,
antes da coalescência**: pedidos repetidos contam de novo. `PopAsyncBuffers` soma `end-start` depois de cada
`WriteBlockUnsafe`, dentro da interseção viva de `async_downloads`, não `copy.size`. São os bytes copiados ao guest
nesse caminho assíncrono, não todo download síncrono nem apenas SSBO nativo. O relatório preserva os bytes de binding
lido/escrito e acrescenta queued/copied MiB/s, com esses rótulos, e dispatches nativos recorded/s, todos tomados/resetados
na mesma chamada/janela. O denominador conta comandos nativos registrados (direto/indireto no Vulkan e OpenGL), não
rejeições anteriores ao registro nem conclusão na GPU. Desligado: somente a checagem do portão nos novos pontos;
sem soma atômica ou consulta a IsNativeMode. Não há promessa de custo zero ligado nem medição de custo de jogo na nuvem.

**Verificação reproduzível:** `sh tools/storage-cache-harness/run.sh` e
`python3 tools/storage-cache-harness/mutants.py` (Catch2 3.7.1, GCC 14.2, Boost 1.83, fmt 10.2.1 locais).
O harness extrai os corpos **reais** da árvore atual de NativeStorageBinding/CreateBuffer/ResolveOverlaps/JoinOverlap,
QueueDownload/PopAsyncBuffers, o bloco de formatação/tomada do relatório e os trechos de registro nos rasterizadores;
não copia a decisão num modelo. `BufferBase`, UsageTracker, RangeSet/OverlapRangeSet, constantes de página e helpers
são reais. Sinks falsos substituem alocação, driver, logger e memória guest. Não instancia o BufferCache completo nem
valida scheduler/fences reais. Métodos/trechos exatos e limites em `tools/storage-cache-harness/README.md`.

**Nuvem:** harness novo **5 casos/131 asserções off, 5/130 on**, em O2 e ASan+UBSan, sementes 1/11/12
(**12 execuções**; nenhuma falha). Regressão existente `ir_suite.sh '[storage-ranges]'`: **4/103**. Cobre leitura/escrita em quatro
desalinhamentos perto de 4 GiB, chamada real ao fitting e criação, último byte marcado, união que cabe/união obrigatória
ou por stream que não cabe, preservação dos buffers após recusa; downloads sem interseção/parciais/repetidos/sem filtro,
cópia com interseção menor que a publicação, bytes reais de saída, vazio/nulo; stats off, dispatch nativo/legado/rejeitado,
direto/indireto e formato/reset dos contadores. Mutações são cópias, classificadas pelo executor comum; crash/exceção,
seleção vazia e compilação falha nunca contam como derrubada.

**Mutações finais: 20/20 compiladas e derrubadas**, cada uma por exatamente um dos cinco casos isolados (100 execuções
mutantes). Quatro grupos: controles sem mutação **0/5** em cada; protocolo Catch2 42/42, executor **10/10** em cada.
A tentativa intermediária com uma mutação que deixava variável sem uso não compilou e não contou; a mutação foi
corrigida e **os 20 foram reexecutados** na rodada final. IDs e alterações exatas estão no `mutants.py` versionado.

| Área / mutações | Resultado | Caso que as derruba |
| --- | --- | --- |
| padding removido; narrowing restaurado; página omitida no chamador; narrowing da união; Picked após recusa | 5/5 | aligned native ranges (padding/chamador), overlap union (outras três) |
| filtro ignorado; contador pós-filtro removido; contador sem filtro removido; portão off da fila removido | 4/4 | Download counters |
| contar copy.size em vez da interseção; contador de cópia removido; portão off da cópia removido | 3/3 | Download counters |
| contar rejeitado Vulkan; contar legado Vulkan; retirar contador GL direto; retirar GL indireto | 4/4 | Native dispatch denominator |
| omitir queued/copied/dispatch no relatório; não resetar copied | 4/4 | Storage report |

**Compilou:** harness otimizado e ASan+UBSan, helpers e métodos extraídos instanciados; header completo
`buffer_cache.h` e `back_thread_stats.cpp` passaram em `-fsyntax-only`. **Não compilou por inteiro:**
`vk_rasterizer.cpp` (falta `vulkan/vulkan_core.h`) e `gl_rasterizer.cpp` (falta `glad/glad.h` na configuração disponível).
Não houve instanciação completa dos templates nos runtimes Vulkan/OpenGL, link do emulador, MSVC, GPU, jogo ou A/B.

**Windows, gates de 7.9.2 preservados:** build MSVC completo, Ocarina título inteiro e contagem de recortes (nenhum
esperado no bd700 de 15,8 MiB). A/B contra o dev anterior à implementação de 7.9 (`c95aa82`), com
`EDEN_BACK_THREAD_STATS=1` nos dois braços: FE/Bananza/Ocarina, tempo da trás por draw e por dispatch, bytes declarados
escritos, pedidos queued e cópias copied por dispatch nativo (estes dois contadores só existem no braço novo), memória
do cache e imagem; guardar `.info`, CSV e `logs -Pack`. Descartar a janela inicial como no método vigente. A ausência de
recorte não prova exatidão de acesso nem resolve a coalescência/item A. O delta C1/C2 segue para revisão independente;
não declarado aprovado pelo codador.

#### 7.9.7 Parecer do revisor: delta `398ccca` sobre `114be4a` (2026-11-09)

**7.9-C1 e 7.9-C2 encerrados no diff; sem [B] novo.** Conferidos 7.9.5, relato 7.9.6,
produção, corpos extraídos, fakes, casos e runner/mutações. Não é revalidação do resto de 7.9.

- **C1:** limite nativo desconta o padding das páginas reais de cache; `CreateBuffer`
  (`buffer_cache.h:1927-1938`) valida a faixa alinhada e a união antes de estreitar/alocar/copiar.
  União inválida desmarca os buffers Picked e lança erro, preservando os anteriores. Buffers criados
  continuam <=u32; Offset de uma faixa contida cabe, MarkUsage recebe u64 e os offsets/totais de
  upload são largos. O ramo NVN de inferência permanece; a proteção compartilhada de criação/união
  também o beneficia. Sonda O2 dos helpers reais: oito combinações leitura/escrita/desalinhamento
  perto de 4 GiB cabem sem zerar; as duas formas antigas que arredondavam a 4 GiB são recusadas.
  O teste entregue extrai criação/união reais e confere rollback, uso do último byte e os dois
  tipos de união excedente; o revisor não repetiu esse harness completo.
- **C2:** queued conta depois do filtro de cpu_read_ranges, ou toda a faixa no ramo sem filtro
  (`buffer_cache_base.h:586-599`); copied conta a interseção efetivamente passada a WriteBlockUnsafe
  em PopAsyncBuffers (`buffer_cache.h:737-743`). Repetições antes da coalescência e downloads
  síncronos fora do segundo contador estão declarados nos rótulos/relato. Os contadores têm escopo
  de todos os buffers, não só SSBO nativo. Dispatches nativos contam somente comandos registrados
  em Vulkan/GL, direto/indireto, sob portão e com IsNativeMode; não são chunks de worker nem conclusão
  de GPU. O mesmo bloco Report toma/reset os volumes e o denominador. Desligado, os pontos novos só
  consultam o portão; não encontrei soma ou consulta de modo nativo fora dele.

**[D] Limites preservados:** a recusa de união é uma falha explícita, não solução para executar essa faixa;
o caminho de faixa inicial inválida lança std::overflow_error, enquanto o da união traduz para
Shader::RuntimeError e registra log. Não confundir os dois tipos no relato nem tratar faixa recusada
como execução exata. O harness compila receitas extraídas com sinks falsos: não instancia o template
completo, não comprova fences/driver nem uma corrida com CPU. As 12 execuções O2/ASan+UBSan, 20 mutantes,
controles e 4/103 de regressão são relatos conferidos, não reexecuções desta revisão. Sem suspeita
concreta que justifique repetir essa bateria. Recorte falso de continuidade, pools/T4 e fold de W
continuam as deixas anteriores, fora do delta.

**Windows e custo:** O0.14 relata execução de `3151150`, já com C1/C2, contadores e zero recortes;
o revisor não releu o zip. Zeros de queued/copied nessa rodada não exercitam as cópias e não medem
o custo da marcação, nem estabelecem a causa da queda ao carregar o save. A/B de 7.9.6 contra
`c95aa82`, imagem, memória e orçamento permanecem. Nenhum gate novo de jogo foi acrescentado.

**Verificação própria:** leitura mais sonda C++20/GCC 14.2 O2 dos helpers/alinhamento, oito fits e duas
recusas; sem multi-GiB de alocação, template completo, driver, MSVC/Vulkan/GL, jogo/A-B ou nova execução
de harness/mutantes/sanitizers. Sem alteração de produção. S10.2/S10-B1 têm parecer separado, S10.4.

#### 7.9.8 Regressão no FE (planejador, 2026-11-09; `20261109-185446_Main_base_dd4242c`, zip `vibeden-logs-20261109-185452`)

**Medido (uma partida, `EDEN_BACK_THREAD_STATS=1`, praça do FE, relatórios de 46 a 58 s):** draws/s caem de 43,4 mil para 33,6 mil
enquanto a thread de trás fica em ~77% ocupada; o custo por draw do `prepare draw` sobe de 10,95 para 17,59 µs em 12 s (referência
antes do lote: 10,85 µs de **toda** a trás por draw; agora 17,4 a 23,2 µs). O trecho que cresce é `stage buffers` (12,7% → 25,0% do
tempo); `queries` fica em 0,1% (o 7.5 não aparece aqui). A linha `Native storage bindings (7.9.2)` mostra o motivo: ~24 mil bindings
nativos/s, **210 a 254 MiB por binding escrito**, crescendo com o tempo, "read" de 4,6 a 6,1 TB/s em tamanho de binding e a fila de
downloads em 4,4·10¹² MiB/s. Junto, a espera no lock do `OnCPUWrite` dobra (0,54 → 1,08 s/s): cada binding escrito marca centenas de MiB
como modificados pela GPU, e as escritas da CPU do jogo nessa faixa passam a ser seguradas.

**Perfil de CPU do usuário (Visual Studio, mesma build e jogo, só capturas de tela):** `Memory::Impl::HandleRasterizerWrite`
(lambda interna) com 36,5% do total e 28,8% de CPU própria, chamado por `Write32` (34,5%); `RtlBackoff` entre as principais (espera
ativa de lock); `WordManager::ForEachModifiedRange` dentro de `BufferCache::SynchronizeBuffer` com 4%. Coerente com o acima: as
escritas da CPU do jogo caem em páginas marcadas como modificadas pela GPU e disputam o lock com a thread de trás, que varre faixas
enormes por draw.

**Conclusão (medida, uma rodada; a causa aponta o 7.9 pelo nome da linha, não por A/B):** "o alcance contíguo inteiro" do 7.9.2 cobre,
no FE, a alocação inteira (heap) do jogo, e o custo por draw escala com ela. É o "o que derrubaria" da decisão do 7.9 (memória e custo
fora do orçamento). O risco declarado em 7.9.2 (o tamanho inferido cobre o pool vizinho) se confirmou como custo. **Próximo:** desenho
(planejador) para limitar o binding nativo ao que o programa alcança, sem voltar a cortar o caso do Ocarina (15,8 MiB); um braço de
confirmação barato é o mesmo `dev` com o binding nativo limitado a 32 MiB e contador de corte.

**A/B (usuário, 2026-11-09; zip `vibeden-logs-20261109-193644`; FE na praça, perfil `base`, uma rodada por braço, medido):**
`c95aa82` (pai do 7.9, sem 7.9/7.5/S11/`eb1ebc0`) contra `dd4242c`.

| Braço | draws/s (estável) | busy | busy ÷ draw | `stage buffers` | FPS (FrameStats) |
| --- | --- | --- | --- | --- | --- |
| `c95aa82` (pai) | 75–79 mil | 83% | ~10,8 µs | 6,4–6,5%, estável | 19,7–20,9 |
| `dd4242c` | 29–40 mil, caindo | 79–81% | 20–27 µs, subindo | 9,6% → 27,8%, subindo | 7,5–9,5 |

O pai reproduz a referência antiga (10,85 µs por draw, ~20,5 FPS). A diferença está entre os dois commits; o trecho que cresce é o
`stage buffers`, que no 7.9.9 se mostrou proporcional ao tamanho lido do binding nativo. O A/B cobre o lote todo entre os dois
commits; a atribuição ao 7.9 vem do trecho e da linha `Native storage bindings`, não de um braço só com o 7.9. Perfil do Visual
Studio do usuário, sem stats: as mesmas funções no topo (`ForEachModifiedRange` em `SynchronizeBuffer`, `memset`, `RtlBackoff`,
`CollectOne`). As partidas com o perfil `play` não geram FrameStats; ficam sem número.

#### 7.9.10 Parecer do desenho sobre `3b1f8ea` (revisor, 2026-11-09)

**Veredito:** bloqueado. [B] abertos: 7.9-B3. Peça nova 7.9.9, faixa `b8cb303..3b1f8ea`, classe contrato;
nenhuma mecânica pendente neste lote. O bloqueio é do critério de verificação da E1-B, não da equivalência proposta.
E2 foi revista como direção sujeita a fechamento próprio; este parecer não libera usar sua análise para estreitar marcas.

**Invariantes conferidos (verificado por leitura sobre `3b1f8ea`):**

- **I1:** o construtor escreve CPU/Untracked (`word_manager.h:41-50`); depois dele, nos caminhos usados, só
  `ChangeRegionState` (`:118-142`, CPU/CachedCPU com enable) e `FlushCachedWrites` (`:246-264`) ligam esses bits.
  `ForEachModifiedRange` (`:154-201`) só apaga; consultas e helpers de notificação não escrevem nas palavras.
  Busca dos consumidores em `src/` encontrou só `MemoryTrackerBase` usando `WordManager`; suas chamadas em
  `memory_tracker_base.h:73-145` não usam Untracked como tipo nem escrevem heap/Span. A criação do pool (`GetNewManager`)
  chama o construtor com estado inicial seguro. Recalcular o OU de todas as palavras depois dos callbacks preserva I1;
  quando CPU e Untracked estão zerados, o caminho pulado não emite faixa nem delta ao rastreador. Ver a ressalva D3.
- **I2:** `Track` atual (`usage_tracker.h:45-76`) marca máscaras nas bordas e todas as palavras estritamente internas.
  Trocar só esse miolo por bits em full preserva a união. Para palavra única, o novo OR com IsFull cobre o caso em que
  pages ficou zero; para várias, IsFull(first), AnyFull no intervalo aberto e IsFull(last), junto das máscaras e do laço
  atual (`:79-102`), cobrem primeira, miolo e última. Tamanho zero e consulta além da extensão continuam retornando antes
  desses testes. Toda palavra marcada por Track está em [dirty_begin, dirty_end); zerar também os grupos de full que
  intersectam esse intervalo no Reset é seguro, pois nenhum bit fora dele pode ter sido marcado desde o último Reset.
- **Arquitetura:** E1-A/B são contabilidade interna do contrato de Memória, nos donos e interfaces existentes;
  E1-C é experimento explícito, com recorte declarado e remoção após A/B. Sem seleção por jogo ou estrutura paralela.
  `OnCPUWrite` (`buffer_cache.h:172-187`), `NativeStorageBinding` (`:2475-2523`) e o ponto de análise do IR
  (`global_memory_to_storage_buffer_pass.cpp`, CollectStorageBuffers/StorageOffset) conferidos por leitura.

- **[B] 7.9-B3:** duas mutações da E1-B são equivalentes para o oráculo público especificado: retirar **só** IsFull(last)
  ou **só** AnyFull não muda IsUsed em estados alcançáveis por Track/Reset. Exigir sua derrubada por asserção como
  evidência de cobertura não é um gate executável. Evidência: toda palavra w marcada em full vem de um Track cujas
  bordas a < w < b recebem máscaras não vazias em pages. Se a consulta de várias palavras alcança esse w, então:
  (1) sua primeira palavra está depois de a e até w: IsFull(first) já responde true; (2) começa em a: as duas máscaras
  de sufixo da primeira palavra se intersectam; (3) começa antes de a: a é uma palavra interna da consulta e o laço
  existente acha pages[a] != 0. Isso vale também quando w é a última palavra consultada. Reset apaga todos esses
  estados juntos; a memória recente apenas omite Tracks idempotentes. Não há remoção seletiva para quebrar o argumento.
  A sonda finita descrita abaixo confirma, mas a justificativa não depende do número de palavras/blocks da sonda.
  **Fecha quando:** o fechamento distingue esses dois mutantes equivalentes e deixa de exigir kills por divergência
  pública deles, preservando a comparação com a referência e mutações não equivalentes. A retirada do IsFull do ramo
  de palavra única é não equivalente e deve ter cobertura explícita; um exemplo é Track(0, 12288) e IsUsed(4096, 1):
  a palavra 1 existe só em full. Não precisa mudar o mecanismo proposto nem inventar estado inalcançável para matar mutante.
- **[D] 7.9-D3:** a afirmação de I1 vale para os tipos usados por MemoryTrackerBase, não para qualquer chamada pública
  de WordManager. `ChangeRegionState(Untracked, true, ...)` também faria `state_words[index] |= mask` (`:128`), e
  Span/heap são públicos. Não encontrei esse uso na produção; portanto não é um terceiro escritor atual nem bloqueante.
  **Alternativa:** explicitar no fechamento/teste que “cada Type” são CPU/GPU/CachedCPU/Preflushable usados pelo consumidor;
  manter o gatilho de parada para novo escritor. Não ampliar a API nesta entrega por precaução.
- **[D] 7.9-D4:** “uma ou duas leituras de full por IsUsed” subestima o pior caso (verificado pelo algoritmo descrito):
  AnyFull pode varrer vários u64 do resumo e, sem acerto, ainda vem o laço de pages. A otimização de Track continua válida.
  **Alternativa:** declarar esse custo e incluir consultas largas sem acerto na medida do usage-tracker-bench; no diferencial,
  acrescentar casos dirigidos para palavra única, primeira, última, miolo e grupos de full nas palavras 63/64, além das sementes.
- **Fora do diff:** D3 veio da busca de todos os consumidores; nenhum defeito crítico independente encontrado.

**Rodou:** leitura do desenho/diff e dos caminhos acima; `git diff --check`. Sonda nova, motivada pela suspeita de
mutantes equivalentes: modelo reduzido da mesma união, quatro palavras de dois blocos, fecho de **448 estados alcançáveis**
por todas as faixas Track (Reset leva ao estado inicial), **16.128 consultas por variante**. Sem IsFull(last): 0 divergências;
sem AnyFull: 0; controle sem IsFull no ramo de palavra única: **320 divergências**. É sonda abstrata, não harness de produção.
**Não rodou:** protótipos/microbenchmarks nem os 5,6 milhões de consultas/40 sementes já registrados na linha de 2026-11-10
sobre `9344ef9`; o registro foi conferido, sem reproduzir nem transformar protótipo não entregue em teste do codador.
Nenhum harness do repositório, sanitizer, MSVC, jogo ou A/B: entrega só de desenho, sem mudança de produção; validações da
implementação e Windows permanecem as do rascunho. Nenhum arquivo de código foi alterado ou commitado pelo revisor.

#### 7.9.11 Desenho fechado: o custo do binding nativo deixa de crescer com o tamanho ligado (planejador, 2026-11-10; sobre `6fb0804`)

Substitui o rascunho 7.9.9 e responde ao parecer 7.9.10. **O codador lê só esta seção, e dela só E1-A, E1-B e E1-C.** O rascunho
e as evidências F1 a F9 estão, sem mudança de texto, em `history/gpu-contract-inventory-record.md`; uma citação antiga a "7.9.9"
vale lá. Lido e medido sobre `9344ef9`; o parecer não mudou código.

**O que se sabe.**

| Fato | Grau | Evidência |
| --- | --- | --- |
| FE na praça: pai `c95aa82` 20,0–21,5 FPS; `dd4242c` ~11 FPS, estável; com stats, 10,8 µs de trás por draw contra 20–27 µs | medido, uma partida por braço | F8, 7.9.8 |
| Cada draw gráfico liga leituras de ~270 MiB (~22 mil bindings/s); cada dispatch de compute liga uma escrita de ~34 MiB | medido | F1 |
| **R (leitura):** 42,6% da CPU da trás em duas estruturas que cobram pelo tamanho da faixa: `WordManager::ForEachModifiedRange` 27,2% (de `SynchronizeBuffer`) e `UsageTracker::Track` 15,5% (de `Buffer::MarkUsage`; o `memset` vem todo dele). O custo está nos draws gráficos; o compute tem 9,5% | medido, duas capturas do perfil, diferença ≤ 1 ponto | F6, F9 |
| **W (escrita):** uma escrita da CPU do jogo é segurada quando a página está marcada como modificada pela GPU (`BufferCache::OnCPUWrite`: `memory_tracker.IsRegionGpuModified` verdadeiro devolve `true`). O binding escrito de 34 MiB marca o pool inteiro | verificado em `buffer_cache.h`, `OnCPUWrite`, sobre `9344ef9` | — |
| W em números: peças seguradas por quadro ~49 mil no pai, ~490 mil no `dd4242c`; uma thread do jogo gasta 22,1% da CPU em `HandleRasterizerWrite` sem stats; `RtlBackoff` vem todo de `std::mutex` disputado (`_Mtx_unlock` acordando quem espera) | medido | F8, F9, captura de 2026-11-10 |
| Memória do processo: 5.003 MB no pai, 5.436 MB no `dd4242c` (+434 MB) | medido, uma leitura por braço; memória de GPU não medida | capturas de 2026-11-09 e 2026-11-10 |
| `EDEN_BACK_THREAD_STATS` custa ≤ ~0,5 FPS no build saudável e mais no `dd4242c`; não é a causa | medido | F8 |
| `BufferCache::IsRegionGpuModified` (2,1% da trás) é uma consulta a `gpu_modified_ranges` por peça segurada aplicada: é custo de W, não cresce com a faixa. **Retira** a hipótese de F9 | verificado em `buffer_cache.h` | — |
| Qual mutex as threads do jogo disputam | hipótese: o do cache de buffers | F3, F9 |
| Contador `buffer downloads queued` sai perto de 2⁶⁴: defeito à parte (item localizado, fora daqui) | medido | F5 |

**Problema.** Dois custos crescem com o tamanho do binding e não com o que aconteceu na memória: (R) a contabilidade por draw
percorre a faixa inteira mesmo limpa; (W) a marca de escrita cobre o pool inteiro e segura as escritas da CPU do jogo nele.
O alcance largo do 7.9.2 fica: sem teto por custo (7.9-B2).

**Etapas. Cada uma é um prompt; a seguinte só se abre pela tabela de decisão.**

| Etapa | O que é | Muda comportamento? |
| --- | --- | --- |
| E1-A | `WordManager`: sair cedo de gerenciador sem página suja | não (mesma resposta) |
| E1-B | `UsageTracker`: miolo da faixa num resumo de um bit por palavra | não (mesma resposta) |
| E1-C | chaves de medida e contagem separada de bindings | só com a chave definida |
| E2 | alcance escrito provado no shader, primeiro só análise e log | não no passo 0 |

##### E1-A. `WordManager`: gerenciador sem página suja sai em O(1)

- **Arquivo:** `src/video_core/buffer_cache/word_manager.h`. Nenhum outro arquivo de produção.
- **Estado novo:** um membro `bool cpu_hint = true;` no `WordManager`.
- **Invariante I1:** `cpu_hint == false` implica que **todas** as palavras de `Span(Type::CPU)` e de `Span(Type::Untracked)` são
  zero. `true` não promete nada (é o valor seguro).
- **Onde ligar (`cpu_hint = true`), sem condição sobre a máscara:**
  1. em `ChangeRegionState`, quando `enable` e `type` é `CPU` ou `CachedCPU` (são as linhas que fazem `|= mask` em
     `state_words` e `untracked_words`);
  2. em `FlushCachedWrites` (faz `|= cached_bits` em `untracked_words` e `cpu_words`).
  O construtor já deixa `true` pelo valor inicial. Não há outro ponto que ligue bit nessas duas faixas (verificado: `grep` das
  atribuições em `word_manager.h`; `memory_tracker_base.h` não toca `heap` nem `Span`).
- **Saída cedo:** primeira instrução de `ForEachModifiedRange`: `if (clear && type == Type::CPU && !cpu_hint) return;`.
- **Onde desligar:** só no fim de `ForEachModifiedRange`, quando `clear && type == Type::CPU`: faz o OU de **todas** as
  `num_words` palavras de `CPU` e de `Untracked` (não só as da faixa pedida) e grava `cpu_hint = (ou != 0)`.
- **Por que a resposta é a mesma (verificado por leitura):** com as duas palavras em zero, o corpo por palavra de
  `ForEachModifiedRange(CPU, clear)` calcula `word == 0`, `CollectChangedRanges` não acrescenta faixa (`untracked & mask == 0`), os
  três `&= ~...` não mudam nada e `IteratePages(0)` não chama `func`.
- **Dono, thread e lifetime:** o `cpu_hint` só é lido e escrito dentro das funções do `WordManager` que já leem e escrevem as
  palavras; vale a mesma sincronização delas. Nenhum lock novo, nenhum acesso novo entre threads.
- **Não fazer:** máscara por palavra, mudança em `IterateWords`, mudança em `memory_tracker_base.h`, saída cedo para outro `type`
  ou para `clear == false`.
- **Teste novo** (em `src/tests/video_core/memory_tracker.cpp`, **antes** do caso `DeviceMemoryManager`, para o
  `tools/memory-tracker-harness` pegar): dois `WordManager` do mesmo tipo e endereço, cada um com o seu rastreador falso.
  Sequência aleatória com sementes fixas das operações que `memory_tracker_base.h` usa (`ChangeRegionState` com os tipos que o
  consumidor passa, `CPU`, `GPU`, `CachedCPU` e `Preflushable`, nunca `Untracked`, e os dois valores de `enable`, `ForEachModifiedRange` com `CPU`/`GPU`/`CachedCPU` e `clear` sim/não, `FlushCachedWrites`, `IsRegionModified`,
  `ModifiedRegion`), com faixas dentro, na borda e além do gerenciador. No gerenciador de **referência**, o teste grava
  `cpu_hint = true` antes de cada chamada: isso força o caminho antigo. Depois de cada operação, exige iguais: as faixas emitidas,
  os valores devolvidos, a lista de chamadas ao rastreador e o `heap` inteiro. Exige também que a saída cedo tenha acontecido pelo
  menos uma vez (senão o teste não prova nada).
- **Mutações (cada uma tem de derrubar o caso por asserção):** não ligar em `ChangeRegionState` para `CPU`; idem para
  `CachedCPU`; não ligar em `FlushCachedWrites`; recalcular sem as palavras `Untracked`; recalcular só sobre a faixa pedida; sair
  cedo sem olhar o `type`. **Não usar** "sair cedo sem olhar `clear`": é mutante equivalente (sem bit de CPU não há faixa a emitir).
- **Efeito esperado (medido em protótipo fora do repositório, g++ -O2, 20 mil chamadas, duas rodadas, uma máquina):**
  `ForEachUploadRange` sobre faixa limpa: 270 MiB de 8,2–9,2 µs para 0,34–0,35 µs; 34 MiB de 1,0 para 0,07–0,08 µs. Só pular a
  palavra limpa, sem o estado, deu 3,5 µs: por isso o `bool`.
- **Custo com a faixa suja ou sem binding largo:** uma leitura do `bool` por gerenciador visitado e, nos gerenciadores que
  entraram no caminho lento, 32 leituras a mais no fim.

##### E1-B. `UsageTracker`: o miolo vira um bit por palavra

- **Arquivo:** `src/video_core/buffer_cache/usage_tracker.h`. Interface pública (`Track`, `IsUsed`, `Reset`) e contrato do
  comentário do topo não mudam.
- **Estado novo:** `std::vector<u64> full;` com um bit por palavra de `pages` (tamanho `(num_pages >> 6) + 1`).
- **Invariante I2:** o bloco `b` da palavra `w` está em uso se o bit `w` de `full` está ligado **ou** o bit de `b` em `pages[w]`
  está ligado.
- **Ajudantes privados:** `IsFull(w)` e `SetFull(ini, fim)` sobre o intervalo de palavras `[ini, fim)`, que não faz nada quando
  `ini >= fim`. Só esses dois.
- **`Track`:** igual a hoje, menos o `std::fill` do miolo, que vira `SetFull(first + 1, last)`. As palavras `first` e `last`
  continuam recebendo a máscara em `pages`. A memória das 16 faixas recentes e `dirty_begin`/`dirty_end` não mudam.
- **`IsUsed`:** só a **primeira** palavra ganha o teste novo. No caso `first == last`:
  `IsFull(first) || (pages[first] & first_mask & last_mask) != 0`. No caso de várias palavras, onde hoje testa
  `(pages[first] & first_mask) != 0`, passa a `IsFull(first) || (pages[first] & first_mask) != 0`. O laço do miolo e o teste de
  `pages[last]` ficam **como estão**, sem consulta a `full`.
- **Por que basta a primeira palavra (7.9-B3; verificado pelo argumento do parecer 7.9.10 e por execução):** um bit de `full` em
  `w` só nasce de um `Track` cujas bordas `a < w < b` gravam máscara não vazia em `pages[a]`. Numa consulta de várias palavras
  que alcança `w`: se ela começa depois de `a`, a primeira palavra dela é miolo daquele `Track` e `IsFull(first)` responde; se
  começa em `a`, as duas máscaras de sufixo se cruzam em `pages[a]`; se começa antes de `a`, o laço do miolo acha `pages[a] != 0`.
  `Reset` apaga `pages` e `full` juntos. Escreva esse argumento num comentário junto do `IsUsed`.
- **`Reset`:** dentro do `if (dirty_begin < dirty_end)` existente, zera também `full` de `dirty_begin >> 6` até
  `((dirty_end - 1) >> 6)` inclusive.
- **Dono, thread e lifetime:** não muda (o `full` vive e morre com `pages`).
- **Não fazer:** mudar a granularidade de 64 B, a memória recente, quem chama `MarkUsage`, nem um terceiro nível.
- **Teste novo** (em `src/tests/video_core/upload_reorder.cpp`, que o `tools/upload-reorder-harness` roda): congele o
  `usage_tracker.h` de `9344ef9` como `src/tests/video_core/usage_tracker_flat.h`, classe `UsageTrackerFlat`, só para teste (o
  precedente é `usage_tracker_legacy.h`). Sequência aleatória com sementes fixas de `Track`, `IsUsed` e `Reset` nos dois, com
  extensões de zero a alguns MiB não múltiplas de 4 KiB e faixas pequenas, grandes, alinhadas a 4 KiB, sufixos até o fim e além da
  extensão. Cada `IsUsed` tem de dar igual; exija respostas `true` e `false` em quantidade (as duas acontecem).
- **Casos dirigidos, além das sementes (7.9-D4):** palavra só em `full` consultada sozinha (`Track(0, 12288)` e
  `IsUsed(4096, 1)` dá `true`; depois de `Reset`, `false`); consulta de várias palavras que começa numa palavra só em `full`;
  `Track` com mais de 64 palavras de miolo e consultas nas palavras 63, 64 e 65 (a virada de uma palavra de `full` para a outra).
- **Mutações:** `Reset` sem zerar `full`; `IsUsed` sem `IsFull(first)` no ramo de palavra única; sem `IsFull(first)` no ramo de
  várias palavras; `SetFull(first + 1, last + 1)`; `SetFull(first, last)`.
- **Efeito esperado (protótipo fora do repositório, nesta forma final, igual ao atual em 5,6 milhões de `IsUsed` com 40
  sementes, com ASan+UBSan):** `Track` sem acerto na memória recente: 270 MiB de 12,1 µs para 1,0 µs; 34 MiB de 1,5 para 0,13 µs. Rode o
  `tools/usage-tracker-bench` e relate.
- **Custo sempre presente:** um bit por 4 KiB de buffer a mais de memória; uma leitura de `full` por `IsUsed`. O laço do miolo
  do `IsUsed` continua o de hoje (proporcional à consulta quando não há acerto).

##### E1-C. Medida: chaves de experimento e contagem separada (commits próprios; saem do lote sem prender E1-A e E1-B)

- **Chaves:** `EDEN_NATIVE_SSBO_READ_CAP_MIB` e `EDEN_NATIVE_SSBO_WRITE_CAP_MIB`, inteiro de 1 a 4095, lidas uma vez na
  construção do `BufferCache`. Valor inválido: `std::invalid_argument`, como `EDEN_QUERY_SEGMENT_VALUES`
  (`vk_query_cache.cpp`, construtor de `SamplesStreamer`). Com alguma definida, uma linha `LOG_INFO` com os dois valores.
- **Efeito:** em `NativeStorageBinding`, `wanted` passa a `min(wanted, teto)` do lado correspondente (`is_written` escolhe), antes
  do cálculo de `request`. Sem chave, nenhum caminho muda.
- **Parte pura, com teste:** leitura do texto e o `min`, em `storage_buffer_size.h`, com casos junto dos `[storage-ranges]`.
- **Contadores (sob `BackStats::Enabled()`):** bindings nativos escritos e lidos separados na linha `Native storage bindings`,
  e quantos bindings cada chave cortou.
- **Registro:** as duas chaves em `kObservedNames` (`core/policy_registry.h`) e em `docs/env-switches.md`, como experimento com
  destino: **apagar depois do A/B desta seção**.
- **Interferência declarada:** com teto, o binding volta a ser cortado como antes do 7.9 (o defeito do Ocarina). Só para medir
  no FE, que roda com 8 MiB no pai.
- **Pare se:** adaptar o `tools/storage-cache-harness` pedir mais que acrescentar o membro novo aos fakes.

##### Rodada no Windows depois da E1 e decisão (do planejador e do usuário; não é tarefa do codador)

Build do `dev` com a E1; pai em `c95aa82`. Perfis novos no `vibeden.local.psd1`: `ssbo-r8` (`EDEN_BACK_THREAD_STATS=1` e
leitura a 8) e `ssbo-w8` (idem, escrita a 8).

1. `tests.exe` com os casos novos da E1-A e da E1-B.
2. FE na praça, `base`: pai e `dev`, duas rodadas alternadas; depois `ssbo-r8` e `ssbo-w8`, uma cada. Uma partida `play` do `dev`
   para o FPS sem stats.
3. Ocarina, tela de título inteira, zero linhas `native storage range clipped`, sem chave.
4. Bananza, `base`, contra o número do pai.

**Aceite da E1:** FE com tempo de trás por draw dentro de 5% do pai; Ocarina e Bananza como acima.

| Resultado no FE | Próximo |
| --- | --- |
| `dev` dentro de 5% do pai | 7.9 fecha sem E2; apagar as chaves; E2 fica como item aberto de coerência (problema A) |
| `dev` fora, `ssbo-w8` dentro | o resto é W: abrir E2 |
| `dev` e `ssbo-w8` fora, `ssbo-r8` dentro | sobrou custo de leitura: perfil novo (`DeviceContiguousSize` tinha 2,3%) e volta ao desenho |
| os três fora | perfil novo e volta ao desenho |

**Teto esperado da E1 (hipótese):** tirar os 42,6% leva os ~11 FPS a no máximo ~19; por isso a tabela já prevê a E2.

##### Deixas e bloqueante do parecer 7.9.10

- **7.9-B3: aceito** (verificado: o protótipo sem `AnyFull` e sem `IsFull(last)` deu a mesma resposta nos 5,6 milhões de
  consultas). Em vez de só tirar as duas mutações equivalentes, o fechamento tira do mecanismo as duas consultas que elas
  cobriam: não sobra linha que nenhum teste consiga derrubar. A mutação do ramo de palavra única entrou, com o caso do parecer.
- **7.9-D3: incorporada** (verificado em `memory_tracker_base.h`: os tipos passados são `CPU`, `GPU`, `CachedCPU` e
  `Preflushable`). O teste da E1-A usa só esses; o "Pare se" de escritor novo fica. A API não muda.
- **7.9-D4: incorporada em parte.** O custo declarado do `IsUsed` agora é exato (uma leitura) e os casos dirigidos entraram.
  **Descartada** a medida de consultas largas sem acerto no bench: sem o `AnyFull`, esse caminho é o laço de hoje, sem mudança.

##### E2. Alcance escrito provado no shader (direção, **não é para o codador da E1**; ganha fechamento próprio se a tabela pedir)

- **Ideia:** em `GlobalMemoryToStorageBufferPass`, calcular por descritor o intervalo de offsets que o programa escreve, relativo
  ao ponteiro, ou "ilimitado". `MarkWrittenBuffer` passa a receber só esse intervalo; ilimitado fica como hoje, contado e com uma
  linha de log por programa dizendo o que impediu a prova.
- **Ponto de entrada (verificado sobre `9344ef9`):** `CollectStorageBuffers`, onde a instrução entra em `info.to_replace`; o
  offset é o de `StorageOffset` (endereço baixo mais imediato, menos o ponteiro alinhado). O ramo de vários candidatos
  (`native_runtime_bounds`) é sempre ilimitado.
- **Regras de prova, risco e mutações:** as da primeira versão (registro, "D2"), que continuam valendo como rascunho.
- **Passo 0:** só a análise e a linha por programa, sem usar o resultado. Uma rodada do FE diz se o programa quente tem escrita
  limitada. Se não tiver por depender de dado lido, a E2 não alcança e abre-se a faixa relatada pelo shader, com desenho próprio.
- **Risco principal:** prova errada deixa escrita da GPU sem marca, em silêncio. Só o que está na lista de regras prova.

**Fora deste desenho, com destino:** limitar o alcance à alocação que o jogo declara (`SetGpuMemoryAttribute`, F4): entra se a
memória medida pedir (+434 MB hoje, sem a de GPU); repetição de `MarkRegionAsGpuModified` sobre faixa já marcada: só se o perfil
depois da E1 mostrar; F5: item localizado.

**Não muda em nenhuma etapa:** o ramo NVN; o alcance do 7.9.2 sem chave; W1 e P0; quem segura qual lock.
**O que derrubaria:** resposta diferente da referência em qualquer semente (E1-A, E1-B); `ForEachModifiedRange` e `Track`
continuarem no topo do perfil depois da E1 (R não seria a varredura); `ssbo-w8` sem ganho com `dev` fora do aceite (W não seria o
alcance escrito).
**Compilam na nuvem:** `word_manager.h`, `memory_tracker_base.h`, `usage_tracker.h`, `storage_buffer_size.h`, o passe do IR.
**Não compilam:** `buffer_cache.h` (templates), `vk_*`, `core/memory.cpp`.
**Pare se (todas as etapas):** aparecer leitura ou escrita do estado novo fora das funções listadas, acesso entre threads novo,
ou um ponto que ligue bit de `CPU`/`Untracked` fora dos dois citados na E1-A.

#### 7.9.12 Relato: etapa E1, custo do binding nativo proporcional à atividade (codador, 2026-11-10; `26b96e3..4963cde`)

Quatro commits de código, cada um compilável e com um efeito; o commit deste relato só tem documentos.

| Commit | Etapa | Muda |
| --- | --- | --- |
| `b908c99` | E1-A | `word_manager.h`: `cpu_hint`; caso novo em `memory_tracker.cpp`; seis mutações em `memory-tracker-harness/mutants.py` |
| `23c3614` | E1-B | `usage_tracker.h`: `full`, `IsFull`, `SetFull`; `usage_tracker_flat.h` congelado; quatro casos em `upload_reorder.cpp`; cinco mutações em `upload-reorder-harness/mutants.sh` |
| `3d253c7` | E1-C, parte pura | `storage_buffer_size.h`: `NativeStorageCaps`, `ParseNativeStorageCapMiB`, `ReadNativeStorageCaps`, `CapNativeStorageSize`; caso `[storage-ranges]`; `native-shader-harness/storage_caps_mutants.py` |
| `4963cde` | E1-C, ligação | construtor do `BufferCache` e `NativeStorageBinding`; quatro contadores e a linha do relatório; `kObservedNames`; `env-switches.md`; o membro novo no fake e um caso no `storage-cache-harness` |

**E1-A (verificado, `word_manager.h`).** O `cpu_hint` é lido em um ponto (primeira instrução de `ForEachModifiedRange`) e escrito em
três: `ChangeRegionState` (sobe quando `enable` e o tipo é `CPU` ou `CachedCPU`, antes do laço, uma vez por chamada),
`FlushCachedWrites` (sobe, primeira instrução) e o fim de `ForEachModifiedRange(CPU, clear)` (OU das `num_words` palavras de `CPU` e
de `Untracked`). Nenhum outro arquivo de produção lê ou escreve o membro; `memory_tracker_base.h` não mudou. O teste escreve
`cpu_hint = true` no gerenciador de referência, como o desenho pede.

**E1-B (verificado, `usage_tracker.h`).** `Track` troca o `std::fill` do miolo por `SetFull(first + 1, last)`; `IsUsed` consulta
`IsFull(first)` nos dois ramos e nada mais; `Reset` zera `full` de `dirty_begin >> 6` a `(dirty_end - 1) >> 6`. O argumento de
7.9-B3 está no comentário junto do `IsUsed`.

**E1-C (verificado).** As chaves são lidas no construtor do `BufferCache` (`buffer_cache.h`), antes de qualquer outro passo. Em
`NativeStorageBinding`, `wanted` é `CapNativeStorageSize(uncapped, native_storage_caps, is_written)`, antes de `request`. O membro
`native_storage_caps` só é escrito no construtor.

**Harnesses (2026-11-10, sobre `4963cde`, salvo onde diz).**

| Harness | Resultado |
| --- | --- |
| `memory-tracker-harness` | 32 casos / 90.298 asserções, `-O2` e ASan+UBSan (sobre `b908c99`; os arquivos não mudaram depois) |
| `upload-reorder-harness` | 91 casos; 6.205, 6.305 e 6.262 asserções (ordem declarada, sementes 11 e 12), `-O2` e ASan+UBSan; nenhum `[!shouldfail]` (sobre `23c3614`) |
| `list-diag-harness` (os casos T4.1 usam o `UsageTracker` real) | 135 casos, 132 passam e 3 falham como esperado; 816.390 asserções em `-O2` e TSan, 817.107 em ASan+UBSan; grão 4 B e 64 B; ordem aleatória 11 e 12; saída 0 (sobre `23c3614`) |
| `storage-cache-harness` | 6 casos / 153 ou 154 asserções (stats desligado ou ligado), `-O2` e ASan+UBSan, sementes 1, 11 e 12 |
| `native-shader-harness/ir_suite.sh '[storage-ranges]'` | 5 casos / 141 asserções |
| `policy-harness/run.sh` | 38 casos / 304 asserções em seis execuções, mais os cenários isolados; saída 0 |
| `frame-stats-harness` | 51 casos / 4.429 asserções, três builds |
| `command-list-harness` | 19 casos / 237 asserções e 12 casos / 98 asserções, nove execuções cada; saída 0 |

**Mutações (todas derrubadas por asserção, salvo onde diz).**

| Onde | Resultado |
| --- | --- |
| `memory-tracker-harness/mutants.sh` | controle 0 de 32; 8 de 8, das quais as 6 novas (`hint-not-raised-cpu`, `hint-not-raised-cached`, `hint-not-raised-flush`, `hint-lowered-without-untracked`, `hint-lowered-on-queried-words`, `exit-ignores-type`) |
| `upload-reorder-harness/mutants.sh` (só as 5 novas e `track-no-effect`) | controle 0 de 91; 6 de 6. O script conta caso que falha, não o tipo da falha: conferi à parte, rodando `[usage-summary]` em cada binário mutado das 5 novas, que a queda é por asserção (5 a 36 asserções falhas, nenhum sinal) |
| `native-shader-harness/storage_caps_mutants.py` | controle 0 de 5; 10 de 10. Na primeira rodada `parse-accepts-long-text` **sobreviveu**: faltava um texto longo que dá a volta em 64 bits; acrescentei `18446744073709551624` ao caso e ela caiu |
| `storage-cache-harness/mutants.py` | 30 de 30 (27 com stats, 3 sem), das quais 11 novas |

**Medidas (medido; nuvem, Xeon 2,1 GHz, g++ -O2, 20 mil chamadas, duas rodadas; programa de rascunho fora do repositório, com os
cabeçalhos reais e, para o antes, o `word_manager.h` de `26b96e3` e o `UsageTrackerFlat`).**

| Caminho | Antes | Depois |
| --- | --- | --- |
| `ForEachUploadRange` sobre 270 MiB limpos | 8,6–9,6 µs | 0,13 µs |
| `ForEachUploadRange` sobre 34 MiB limpos | 0,89–0,93 µs | 0,010 µs |
| `Track` de 270 MiB sem acerto na memória recente | 11,6 µs | 0,06–0,07 µs |
| `Track` de 34 MiB sem acerto | 1,46–1,49 µs | 0,014–0,015 µs |

`tools/usage-tracker-bench`, uma execução antes e uma depois (ns por chamada): `vertex 1..16 MiB, 24 cycling (recent miss)` 271 →
17,6; `vertex 8 MiB, offset changes each draw (miss)` 108 → 16,5; os outros seis cenários de `Track` e os quatro de `IsUsed` ficaram
dentro da variação entre as duas execuções do braço congelado (até ~40% nos cenários de poucos ns), com as mesmas contagens de
respostas `true`. Não foi demonstrada regressão no `IsUsed`; uma execução por braço não mede diferença de poucos ns.

**Custo com tudo desligado (verificado por leitura).** E1-A: uma leitura do `bool` por gerenciador em `ForEachModifiedRange`, uma
escrita por `ChangeRegionState` de `CPU`/`CachedCPU` e por `FlushCachedWrites`, e o OU de 32 palavras no fim de cada
`ForEachModifiedRange(CPU, clear)` que não saiu cedo. E1-B: um `u64` a mais por 256 KiB de buffer, uma leitura de `full` por
`IsUsed`, e `Reset` zera também a faixa suja de `full`. E1-C sem chave: por binding nativo, uma leitura do teto e duas comparações.

**msvc-check:** `sh tools/msvc-check/run.sh 26b96e3`: `12 file(s): 12 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s)`.

**Não compilou na nuvem:** `buffer_cache.h` e `buffer_cache_base.h` (templates; o `storage-cache-harness` compila o corpo real de
`NativeStorageBinding`, não o construtor), `back_thread_stats.cpp` (o bloco do relatório compila no mesmo harness), `gpu.cpp` (inclui
`policy_registry.h`).

**Só o Windows confirma:** o build; `tests.exe` com os casos novos; a linha `[NativeStorage] experiment ceilings` e as duas chaves
na `[Policy] observed` num log real; a linha `Native storage bindings` com a contagem por lado e os cortes; o que acontece com valor
inválido; o A/B da tabela de decisão de 7.9.11.

**Lacunas locais decididas.**

- E1-A: os dois testes de `enable` ficam antes do laço de `ChangeRegionState`, em dois `if` (um por tipo, para cada mutação ter o
  seu ponto). O caso novo confere também `BatchCalls` e usa o `WordManager` com os parâmetros do `MemoryTrackerBase` (4 MiB, 16
  palavras), 8 sementes de 3.000 operações.
- E1-B: a cópia congelada é `VideoCommon::Tests::UsageTrackerFlat`. Os casos têm nome `upload reorder: usage tracker, ...` porque
  o `mutants.sh` só roda casos com esse prefixo.
- E1-C: um membro só (`NativeStorageCaps native_storage_caps`). O texto aceito é só dígitos, até quatro (zeros à esquerda valem).
  O contador total `native_ssbo_bindings` ficou; entraram `native_ssbo_written_bindings`, `native_ssbo_read_bindings`,
  `native_ssbo_write_cap_cuts` e `native_ssbo_read_cap_cuts`. O corte conta quando `wanted != uncapped`, mesmo se o binding
  terminar nulo. A parte pura e a ligação são dois commits.
- E1-C, além do pedido: um caso novo no `storage-cache-harness` sobre o `NativeStorageBinding` real com teto, e o script
  `storage_caps_mutants.py`. A adaptação do harness pediu só o membro no fake; o caso é cobertura a mais, por escolha.

**Para o planejador e o revisor.**

- `std::invalid_argument` não é `std::runtime_error`, e o `catch` de `CreateGPU` (`video_core.cpp`) só pega `runtime_error`
  (verificado). Um valor inválido das chaves novas, como o de `EDEN_QUERY_SEGMENT_VALUES`, não vira "Failed to initialize GPU": a
  exceção sobe. Segui o desenho (mesmo tipo do precedente); o que o usuário vê é hipótese até rodar no Windows.
- Com teto, `request == wanted`, então o corte **não** sai como `native storage range clipped` (verificado em
  `NativeStorageBinding`); aparece na linha do construtor e, com stats, nos contadores de corte. Está declarado em `env-switches.md`.
- I1 depende de ninguém chamar `ChangeRegionState(Type::Untracked, true)`; hoje ninguém chama (7.9-D3, verificado em
  `memory_tracker_base.h`).
- O `command-list-harness` não compila com o fmt 9 do apt (`fmt::format_string` sem `get`); rodei com
  `CXX="g++ -isystem <fmt 10>"`, usando os cabeçalhos que o `ir_suite.sh` baixa. Preexistente, fora desta entrega.

#### 7.9.13 Parecer do diff sobre `4963cde` (E1-A, E1-B, E1-C) (revisor, 2026-11-10)

**Veredito:** aprovado. [B] abertos: nenhum.

Fidelidade a 7.9.11 conferida por leitura de `26b96e3..4963cde`:

- **E1-A (verificado, `word_manager.h`):** os únicos pontos que ligam bit de `CPU` ou `Untracked` são `ChangeRegionState` com
  `enable` e tipo `CPU`/`CachedCPU` e `FlushCachedWrites`; os dois sobem o `cpu_hint`. Com as duas faixas em zero o corpo de
  `ForEachModifiedRange(CPU, clear)` não muda palavra, não emite faixa e não chama o rastreador. O recálculo cobre as `num_words`
  palavras. `memory_tracker_base.h` não passa `Untracked` (7.9-D3 mantida como "pare se").
- **E1-B (verificado, `usage_tracker.h`):** o argumento de 7.9-B3 fecha nos três casos (consulta que começa depois, em cima ou
  antes da borda `a`); `Reset` zera `pages` e `full` pela mesma faixa suja; `SetFull` não tem shift indefinido.
- **E1-C (verificado):** sem chave `wanted == uncapped`; as chaves estão em `kObservedNames` e em `env-switches.md` com destino.
- **[D] 7.9-D5:** valor inválido das chaves lança `std::invalid_argument` no construtor do `BufferCache` e ninguém a pega
  (`CreateGPU` só pega `runtime_error`, como o relato diz): o processo cai sem linha no log, contra `AGENTS.md` 5.1. Igual ao
  precedente `EDEN_QUERY_SEGMENT_VALUES`. Alternativa: `LOG_CRITICAL` antes de lançar, nos dois; as chaves da E1-C morrem no A/B.
- **[D] 7.9-D6 (hipótese de custo que a E1 não toca; não pede rodada nova):** o binding lido de ~270 MiB tem dois custos
  proporcionais à **atividade** do jogo na faixa, não ao tamanho, e por isso fora de E1-A e E1-B:
  1. *Rearme do rastreio.* `SynchronizeBuffer` limpa os bits de CPU da faixa e volta a rastrear as páginas (`ForEachModifiedRange`
     → `UpdatePagesCachedBatch`); a escrita seguinte do jogo em cada uma cai no caminho lento (`HandleRasterizerWrite` →
     `OnCPUWrite` sob `buffer_cache.mutex` → `WriteMemory`, que desrastreia), e o draw seguinte sobe a página inteira e rearma. Com
     ~22 mil draws/s, toda página do heap escrita entre dois draws paga isso (verificado por leitura; volume não medido).
  2. *Upload sempre em ordem.* `MarkUsage` marca a faixa inteira como usada a cada draw, então `CanReorderUpload` é falso para
     qualquer upload nesse buffer até o `Reset` do quadro: cada página suja vira cópia em ordem, com
     `RequestOutsideRenderPassOperationContext` e duas barreiras (verificado em `upload_reorder_flow.h`, `CanReorderUpload`, e
     `vk_buffer_cache.cpp`, `CopyBuffer`).
  As linhas que já existem respondem na rodada da tabela de 7.9.11, sem braço novo: "Guest CPU writes" (`written` contra `held`),
  a permissão de reordenar (`reorder can/cannot`) e os caminhos de cópia, pai contra `dev` e contra `ssbo-r8`. Se `dev` ficar
  fora do aceite com `ssbo-r8` dentro, é aqui que eu olharia antes de um perfil novo.
- **[D] 7.9-D7:** `UsageTracker::Reset` ainda zera `pages` pela faixa suja inteira (~550 KiB por quadro com 270 MiB) e o laço
  do miolo do `IsUsed` continua proporcional à consulta. Declarado em 7.9.11 e desprezível hoje; só anoto para não reaparecer
  como surpresa num perfil.
- **Fora do diff:** F5 (`buffer downloads queued` perto de 2⁶⁴). Sondei `Common::RangeSet::ForEachInRange` (2 milhões de operações
  aleatórias): com tamanho maior que zero nunca devolve faixa invertida; com **tamanho zero** o `boost::icl` assere em debug e, em
  release, devolve faixas de tamanho zero. Não explica F5 (segue aberto), mas consulta de tamanho zero é comportamento
  indefinido da biblioteca: [D] para quem pegar o item F5.

**Rodou:** só leitura do diff, mais a sonda do `RangeSet` (fora do repositório, `-O1`, com e sem `NDEBUG`). **Não rodou:** os
harnesses e mutações da E1 (relatados em 7.9.12 e na linha de `26b96e3..4963cde` do `validation-log.md`, contagens conferidas
no relato; código sem mudança desde então); `buffer_cache.h` não compila na nuvem; Windows e A/B pendentes.

#### 7.9.14 Leitura do revisor: primeira rodada com a E1 (2026-11-10; zip `vibeden-logs-20261109-221626`)

Nota para o planejador, que faz a análise da rodada e a linha dela no `validation-log.md`. Duas partidas com
`EDEN_BACK_THREAD_STATS=1`, perfil `base`, FE na praça, uma por braço: `20261109-221511_Main_base_c41d8ef` (com a E1; fechada por
`ForceStop`, sem CSV) e `20261109-221623_Pai_base_c95aa82`. Relatórios de 62,9 s (`dev`) e 52,0 s (pai); FPS do FrameStats. Mais
cinco capturas do perfil do Visual Studio do `dev` **sem** stats. Tudo **medido, uma partida por braço**.

| Por quadro (mesma cena: 3.720 draws nos dois) | Pai | `dev` com E1 |
| --- | --- | --- |
| FPS | 19,4–20,1 | 11,6–11,9 |
| draws/s; `busy` da trás | 74,4 mil; 82,8% | 44,3 mil; 68,8% (31% ociosa) |
| `stage buffers` por draw | 0,91 µs | 0,72 µs |
| `lock wait` da trás | 1,7 ms | 9,3 ms |
| `list start (held guest writes)` | 1,05 ms | 5,5 ms |
| `clear` | 0,15 ms | 5,0 ms |
| peças seguradas | 48,9 mil | 491 mil |
| faixas seguradas aplicadas (lotes × faixas depois de juntar) | 0,9 mil | 3,5 mil |
| `OnCPUWrite`: espera pelo lock, somada nas threads | 52 ms | 88 ms |
| frente esperando o jogo submeter | 8,8 ms | 26,5 ms |

- **R está resolvido (medido):** `stage buffers` por draw ficou abaixo do pai e, no perfil sem stats, `ForEachModifiedRange` e
  `Track` saíram das cinco primeiras da trás (eram ~42% em F9). A E1 fez o que o desenho dizia.
- **O FPS não mudou (medido):** ~11,9 contra os ~11 de antes. A trás deixou de ser o limite (31% ociosa); o limite passou para
  o jogo: a frente espera a submissão três vezes mais por quadro.
- **O que sobrou tem a forma de W (medido o volume; a causa segue a de 7.9.11):** dez vezes mais peças seguradas por quadro, o
  mesmo número de F8. Cada uma é um `Write32` pelo caminho lento: no perfil, a thread do jogo gasta 20,2% em
  `HandleRasterizerWrite` (22,1% em F9) e `CollectOne` é a maior CPU própria. Na trás, o excesso por quadro vem de esperar o lock
  dos caches (+7,6 ms), aplicar as seguradas (+4,5 ms) e do `clear` (+4,9 ms).
- **7.9-D6, item 1 (rearme do rastreio): retirado.** O que o derrubaria era `written` igual ou menor: 1.152/s no `dev` contra
  12.155/s no pai. Não há mais escritas pelo caminho não segurado; há menos.
- **7.9-D6, item 2 (upload em ordem): reatribuído a W.** `reorder cannot` é 43,3 mil/s no `dev` (um por draw) contra 15,5 mil/s
  no pai, mas o número bate com as faixas seguradas aplicadas (839 lotes × 49,9 = 41,9 mil/s; no pai 1.128 × 16,3 = 18,4 mil/s):
  são as seguradas indo por `InlineMemoryImplementation`, não páginas sujas entre draws.
- **`clear` de 0,3% para 6,0% da trás: sem atribuição.** Não tem span próprio. O pai é anterior ao lote inteiro (7.5, S10, S11),
  então não é do 7.9 por construção; pelo que li, o `Clear` só ganhou o `PrepareCounter` do 7.5 e segura o `texture_cache.mutex`.
  Pede um braço que separe (o `a99d42c`, pai do 7.5, serve) antes de qualquer hipótese.
- **Coerente com 7.5-B2, sem provar:** `Native acquires: ready 477/s, ready after releasing fences 0/s, suspended 0/s`. No FE o
  acquire está sempre pronto, a espera forçada nunca roda, e por isso o FE não trava.
- **F5 repete:** `buffer downloads queued` em 4,37·10¹² MiB/s.
- **Observação:** 2.710 `assert false` em `memory_manager.cpp` (`Read<T>` sem ponteiro) nos 0,2 s depois do `ForceStop` do `dev`;
  o pai, fechado pelo menu, não tem nenhum. Efeito do fechamento forçado, não analisado.

**Para a tabela de decisão de 7.9.11:** o `dev` está fora do aceite. Falta o braço `ssbo-w8`, que é o que confirma W e abre a E2;
com os números acima, o `ssbo-r8` deixou de ser necessário para decidir (o lado lido já custa menos que no pai).

#### 7.9.15 Leitura do revisor: braço de escrita a 8 MiB (2026-11-10; `eden_log.txt` e `frametimes_2026-11-09-22-24_..._s1.csv`, enviados soltos)

Nota para o planejador, continuação de 7.9.14. Uma partida do `dev` `c41d8ef` com `EDEN_BACK_THREAD_STATS=1` e
`EDEN_NATIVE_SSBO_WRITE_CAP_MIB=8` (confirmado no log: `[NativeStorage] experiment ceilings: read 0 MiB, written 8 MiB` e
`[Policy] observed`), FE na praça. Relatório de 54,4 s; FPS do CSV em janelas de 5 s. **Medido, uma partida.**

| Por quadro | Pai (7.9.14) | `dev` base (7.9.14) | `dev` escrita a 8 MiB |
| --- | --- | --- | --- |
| FPS | 19,4–20,1 | 11,6–11,9 | 17,1–18,0 |
| draws/s; `busy` da trás | 74,4 mil; 82,8% | 44,3 mil; 68,8% | 67,2 mil; 91,2% |
| peças seguradas | 48,9 mil | 491 mil | 49,3 mil |
| `busy` da trás por draw | 11,1 µs | 15,5 µs | 13,6 µs |
| `lock wait` da trás por draw | 0,46 µs | 2,5 µs | 2,4 µs |
| `stage buffers` por draw | 0,91 µs | 0,72 µs | 0,91 µs |
| `clear` | 0,15 ms | 5,0 ms | 1,8 ms |
| `compute` por dispatch | 10,0 µs | 16,7 µs | 17,5 µs |
| `written` (escritas não seguradas pelo caminho lento) | 608 | 97 | 1.055 |

- **W confirmado (medido):** com a escrita cortada a 8 MiB as peças seguradas voltam ao nível do pai e o FPS sobe de ~11,9 para
  ~17,8. Pela tabela de 7.9.11 isso abre a E2. O alcance escrito responde por ~6 dos ~8 FPS perdidos.
- **Sobra ~11% (17,8 contra ~20), e a trás voltou a ser o limite** (91% ocupada, 13,6 µs por draw contra 11,1). O excesso por
  draw é quase todo `lock wait` (+1,9 µs): a trás esperando o lock dos caches. Somam-se `clear` e `compute` por dispatch, que
  não voltaram ao nível do pai.
- **De quem é a sobra: não dá para dizer com estes braços.** O pai é anterior ao lote inteiro. Candidatos, todos hipótese: o lado
  lido do 7.9 (`written` por quadro subiu 73% sobre o pai, o que reabre em parte o item 1 de 7.9-D6, que eu tinha retirado só
  com o braço base); o 7.5 (`clear`); o S11 (`compute`).
- **Braço que separa, sem build novo:** as **duas** chaves a 8 (`EDEN_NATIVE_SSBO_READ_CAP_MIB=8` e `..._WRITE_CAP_MIB=8`). O
  `dev` passa a cortar o binding como o pai fazia: se igualar o pai, a sobra é do lado lido do 7.9; se continuar ~11% abaixo, é
  do resto do lote e o 7.9 sai da lista.

#### 7.9.16 Leitura do revisor: braço com os dois tetos a 8 MiB (2026-11-10; segundo `eden_log.txt` e `frametimes_2026-11-09-22-29_..._s1.csv`)

Nota para o planejador, continuação de 7.9.15. `dev` `c41d8ef`, stats ligado, as duas chaves a 8 (confirmado no log:
`experiment ceilings: read 8 MiB, written 8 MiB` e `[Policy] observed`). Relatório de 54,1 s; FPS do CSV, janelas de 5 s.
**Medido, uma partida por braço; o ruído entre partidas não foi medido.**

| | Pai | escrita e leitura a 8 | só escrita a 8 | `dev` base |
| --- | --- | --- | --- | --- |
| FPS | 19,4–20,1 | 18,4–19,1 | 17,1–18,0 | 11,6–11,9 |
| `busy` da trás por draw | 11,1 µs | 13,1 µs | 13,6 µs | 15,5 µs |
| `lock wait` da trás (% do tempo) | 3,4% | 16,9% | 16,2% | 11,1% |
| `clear` | 0,3% | 3,5% | 3,2% | 6,0% |
| `compute` por dispatch | 10,0 µs | 9,7 µs | 17,5 µs | 16,7 µs |
| `written` por segundo | 12,2 mil | 11,3 mil | 18,7 mil | 1,2 mil |
| fences/s; submits/s | 308; 849 | 428; 1.073 | — | 279; 678 |

- **Divisão da perda (medido, uma partida cada):** alcance escrito ~6 FPS (11,9 → 17,8); alcance lido ~1 FPS (17,8 → 18,9); resto
  do lote, fora do 7.9, ~1 FPS (18,9 contra ~20).
- **Lado lido do 7.9:** com o teto de leitura, `compute` por dispatch e `written` voltam ao nível do pai. O custo lido que sobrou
  depois da E1 está no dispatch de compute (+7,8 µs cada) e nas escritas não seguradas (+65%). **Retira** o S11 como candidato
  ao `compute` (7.9.15). Cerca de 6% num item: no limite do orçamento de `AGENTS.md` 4; a decisão é do planejador.
- **O resto não é do 7.9:** com os dois tetos o `dev` corta como o pai, e `lock wait` (16,9% contra 3,4%) e `clear` continuam
  altos. **Verificado em `vk_rasterizer.cpp`, `PrepareDraw`:** `query_cache.PrepareCounter` fica entre `Mark(Pipeline)` e
  `Mark(LockWait)`, então o tempo dele é contado como "lock wait"; o `Clear` ganhou a mesma chamada. **Hipótese:** o custo é do
  7.5, pelo `Drain` de pressão (um fence e uma espera bloqueante pela thread de fencing): há 39% mais fences, 26% mais submits e
  a thread de fencing espera 77% mais (`Wait(tick) on other threads` 230 contra 130 ms/s). O span não separa `PrepareCounter` do
  lock, então isto não está provado.
- **Para o A/B do 7.5 (já pendente em `handoff-planner.md` 3):** é ele que confirma. Vale pedir ao codador, junto do delta de
  7.5-B2, um `Mark` próprio para o `PrepareCounter` e um contador de `Drain`, sob `BackStats::Enabled()`: sem isso o custo do 7.5
  continua escondido no span do lock.

#### 7.9.17 Bisect do usuário (2026-11-10)

O usuário testou cerca de dez commits no FE e fechou o par: `c95aa82` limpo, `4eb1959` sujo. `4eb1959` é o commit do 7.9.2 e
`c95aa82` é o pai direto dele (verificado no git). **Medido pelo usuário, relato sem logs.** Fecha por A/B a atribuição que 7.9.8
fazia pelo nome da linha: a regressão do FE entra inteira nesse commit. O revisor tinha desviado para o custo do 7.5 (7.5.20),
que é secundário (~1 FPS, não provado) e não deve disputar prioridade com este item.

**Branch de teste `tempo-revert-79` (pedido do usuário, 2026-11-10; não é entrega):** `dev` `bcff4e5` mais quatro reversões, na
ordem `4963cde`, `3d253c7`, `398ccca`, `4eb1959`. As três primeiras só saem porque `4eb1959` não reverte sozinho (conflito em
`buffer_cache.h` e `storage_buffer_size.h`). E1-A e E1-B ficam. O cache de buffers volta ao de `c95aa82` mais a E1. Rodou:
`msvc-check` contra o `dev` (7 verificados, 5 não verificados por Vulkan/glad, 0 achados) e `ir_suite.sh '[storage-ranges]'`
(3 casos / 35 asserções). Não rodou: build do Windows e jogo. Efeito esperado: FE perto do pai; vídeo do Ocarina de novo com a
metade preta (hipótese). O `tools/storage-cache-harness` some no branch e o `AGENTS.md` 6 ainda o cita lá.

**Rodada do branch (usuário, 2026-11-10; `20261109-233815_Pai_base_45dca14`, log, `.info` e CSV enviados soltos; uma partida, medido):**
compila no MSVC e roda. FE na praça, perfil `base`: 19,0–19,6 FPS (pai `c95aa82` 19,4–20,1; dois tetos 18,4–19,1; `dev` base
11,6–11,9). Peças seguradas 937 mil/s (nível do pai). A trás fica em 12,6 µs por draw contra 11,1 do pai, com a mesma assinatura
dos braços que têm os segmentos do 7.5 (7.5.20): `lock wait` 17,2%, `clear` 3,4%, 439 fences/s e 1.114 submits/s (22,6 e 57 por
quadro). Leitura: revertido o 7.9 o FPS volta ao do pai dentro de ~0,5 FPS, diferença que uma partida por braço não resolve; a
trás continua ~13% mais cara por draw, fora do 7.9. Ocarina não foi rodado neste branch.

#### 7.9.18 Análise das rodadas e rascunho: o alcance do binding nativo passa a vir do programa (planejador, 2026-11-10; sobre `1025807`; classe contrato; **rascunho incompleto de propósito: faltam dois fatos, pedidos na rodada do fim**)

**Análise do planejador sobre 7.9.14 a 7.9.17 (conferidas as leituras do revisor; números dele, uma partida por braço).**

| Braço (FE na praça, `base`) | FPS | O que isola |
| --- | --- | --- |
| `c95aa82` (pai, sem 7.9 nem 7.5) | 19,4–20,1 | referência |
| `45dca14` (`tempo-revert-79`: 7.9 revertido, 7.5 e E1-A/B presentes) | 19,0–19,6 | 7.5 e o resto do lote: ~0,5 |
| `c41d8ef`, leitura e escrita a 8 MiB | 18,4–19,1 | o que o 7.9 custa mesmo cortado: ~0,5, dentro do ruído não medido |
| `c41d8ef`, só escrita a 8 MiB | 17,1–18,0 | alcance lido: ~1,2 |
| `c41d8ef`, sem chave (o `dev` de hoje) | 11,6–11,9 | alcance escrito: ~6 |

- Pela tabela de decisão de 7.9.11: o `dev` está fora do aceite e, com a escrita a 8 MiB, continua fora (17,1–18,0 contra
  19,4–20,1 do pai, cerca de −11%). O braço só de leitura não rodou; o de dois tetos (18,4–19,1) mostra que o resto é o lado
  lido, mais ~0,5 de fora do 7.9. A tabela não previa a soma: **são os dois lados**. A E2 de 7.9.11, só de escrita, não basta
  para o aceite; o lado lido custa ~6%, acima do orçamento de 5% por item (`AGENTS.md` 4).
- **Decisão vigente derrubada** (`handoff-planner.md` 5, "o custo se resolve na contabilidade e no alcance escrito, não com
  teto"): a parte "na contabilidade" caiu, a E1 fez o que prometia e o FPS não mudou (7.9.14). O que sobra é o **alcance**, dos
  dois lados.
- **Por que nenhum teto serve como regra (verificado e medido):** o FE precisa de alcance pequeno dos dois lados; o `bd700`
  grava 15,8 MiB (O0.13.9), e 16 MiB deixa 188 KiB de folga, que qualquer prefixo de alinhamento ou mudança de resolução
  come. Um teto é um palpite por jogo. Pode servir de mitigação declarada se a medida abaixo mostrar folga; não é o conserto.

**O problema, dito de uma vez.** Um ponteiro nativo não tem tamanho. O 7.9.2 liga e marca "tudo o que o ponteiro poderia
alcançar"; o custo do FE vem de tratar como lido e como escrito o que o programa nunca toca: ~270 MiB lidos por draw e ~34 MiB
escritos por dispatch. O que falta ao cache é o **alcance do programa**: de que offset a que offset, a partir do ponteiro,
aquele programa lê e escreve naquele draw ou dispatch.

**Direção (rascunho; mecanismo em três fontes, da mais forte para a mais fraca).**

| Fonte do alcance | Exatidão | Quando vale | Estado |
| --- | --- | --- | --- |
| **Provado:** intervalo de offsets calculado no IR, com folhas resolvidas no bind (imediatos, palavras de cbuf lidas na hora, id de invocação limitado pela grade do dispatch) | exato | o endereço é ponteiro mais expressão de folhas conhecidas | E2 de 7.9.11, estendida ao lado lido e às folhas de tempo de bind; regras no registro ("D2") |
| **Observado:** o próprio shader acumula o maior offset tocado e o relata; o cache liga o observado e detecta quando um programa passa dele | exato enquanto o observado vale; uma ultrapassagem é detectada, contada e corrigida no uso seguinte, não é silenciosa | qualquer programa, inclusive com offset vindo de dado lido | sem desenho; pede binding de relato nos pipelines nativos e leitura na conclusão do fence |
| **Conservador:** o alcance contíguo do 7.9.2 | exato, caro | sempre; é o ponto de partida e o recuo | no `dev` |

- O binding e a marca de escrita usam `min(contíguo, alcance)`; o resto do cache não muda. Sem alcance conhecido, vale o
  conservador, contado e com linha de log por programa dizendo o que impediu a prova.
- Uma escolha entre fontes entra como política da L4 (`core/policy_registry.h`), com o padrão decidido por A/B, não como
  `getenv` nem por jogo.
- **Não é para o codador ainda.** Qual fonte basta depende da forma dos programas quentes do FE, que ninguém leu.

**Fatos que faltam, e por que decidem.**

1. **A forma das escritas e leituras dos programas quentes do FE.** Se o endereço for "ponteiro + offset de cbuf + índice de
   invocação × passo", a fonte provada resolve o FE com exatidão e pouco código. Se o offset vier de dado lido de outro buffer
   (`LoadGlobal`), a prova não alcança e o caminho é o observado, que é maior. O `bd700` do Ocarina tem cadeia de ponteiro com
   produto de registradores (`history/native-shader-gaps-record.md` S7.1) e provavelmente fica no conservador, o que para ele
   está certo e não custa.
2. **Como o custo do FE varia com o tamanho, dos dois lados** (a medida que o pedido de 2026-11-10 já apontava): diz onde, dentro
   dos 34 MiB e dos 270 MiB, o jogo escreve, e se existe teto com folga para servir de mitigação enquanto o desenho fecha.

**Rodada que colhe os dois (build atual do `dev`, sem código novo do 7.9):**

1. FE na praça, `EDEN_BACK_THREAD_STATS=1`, uma partida cada: `EDEN_NATIVE_SSBO_WRITE_CAP_MIB=16`; `=32`; e
   `EDEN_NATIVE_SSBO_WRITE_CAP_MIB=8` com `EDEN_NATIVE_SSBO_READ_CAP_MIB=32`. Conferir no log a linha `[NativeStorage]
   experiment ceilings`.
2. FE com o cache de shaders do jogo fora do lugar (renomear `user\shader\04007EF01F8AE000`, guardando) e "dump guest shaders"
   ligado na aba de depuração (`dump_guest_shaders`): entrar na praça, esperar ~30 s, fechar. Enviar a pasta `user\dump` em
   zip. O dump só sai quando o pipeline é criado na partida, por isso o cache em disco precisa estar fora.
3. O mesmo dump no Ocarina, até a tela de título, depois que o conserto de O0.19 estiver no build.

| Resultado do item 1 | Consequência |
| --- | --- |
| escrita a 32 MiB perto da de 8 MiB (≥ ~17) | existe mitigação declarada com folga para o `bd700`: teto de escrita de 32 MiB como valor de política, enquanto o alcance provado não chega |
| só a de 16 MiB perto da de 8 MiB | sem folga para o `bd700`; teto não vira padrão |
| nenhuma | o jogo escreve logo depois do ponteiro; só o alcance do programa resolve |
| leitura a 32 MiB perto da de 8 MiB | o lado lido também admite teto como mitigação; conferir o Ocarina na cena 3D antes |

**Enquanto o desenho não fecha: que build usar.** FE: o `dev` com `EDEN_NATIVE_SSBO_READ_CAP_MIB=8` e
`EDEN_NATIVE_SSBO_WRITE_CAP_MIB=8` no perfil do jogo (18,4–19,1 FPS medidos), ou o `tempo-revert-79` (`45dca14`, 19,0–19,6).
Ocarina: o `dev` sem as chaves, depois do conserto de O0.19. As chaves são o experimento da E1-C, com destino; não são entrega.

**O que derrubaria a direção:** o FE com alcance exato dos dois lados continuar abaixo do aceite (o custo não seria o
alcance; os braços com teto dizem que é); um programa quente do FE com escrita real além de 8 MiB (o teto do pai já estaria
cortando dado, e o jogo roda certo com ele há semanas, o que é indício e não prova).

#### 7.9.19 Rascunho: ligar largo, marcar e sincronizar pela janela (planejador, 2026-11-10; sobre `f937625`; classe contrato; espera revisão)

Primeiro degrau da direção de 7.9.18, que não depende dos dois fatos que faltam. **Não muda nenhum padrão:** entra como dois
valores de política, desligados, para um A/B numa rodada.

- **Problema (verificado em `buffer_cache.h`, `BindHostGraphicsStorageBuffers` e `BindHostComputeStorageBuffers`):** o
  tamanho de um binding nativo faz três papéis com um número só: (1) o que o shader pode endereçar
  (`runtime.Bind*StorageBuffer(..., size, ...)`); (2) o que fica marcado como escrito pela GPU
  (`MarkWrittenBuffer(..., size)`: bit de página, `gpu_modified_ranges`, fila de download); (3) o que é sincronizado a cada uso
  (`SynchronizeBuffer(buffer, addr, size)`). O teto de 8 MiB de antes do 7.9 cortava os três e por isso o Vulkan descartava
  as gravações do `bd700`; o 7.9.2 alargou os três e por isso o FE paga (2) em escritas seguradas e (3) em páginas subidas e
  rearmadas por draw (7.9.14 a 7.9.16). O defeito do Ocarina era só do papel (1).
- **Mecanismo:**
  1. O binding nativo continua ligado até o alcance do 7.9.2 (papel 1 inalterado: nada volta a ser cortado, a linha
     `native storage range clipped` continua valendo só para o limite do host).
  2. Cada binding nativo ganha uma **janela**: os primeiros `W` bytes a partir do ponteiro, mais o prefixo de alinhamento,
     nunca maior que o tamanho ligado. Hoje `W` = 8 MiB, o tamanho com que o pai (`c95aa82`) ligava e com que FE, Bananza e
     Pokopia rodaram; é o lugar onde o alcance provado ou observado de 7.9.18 entra depois. A conta é uma função pura em
     `buffer_cache/storage_buffer_size.h`, ao lado de `FitNativeStorageRange`.
  3. Política `native_write_mark` (L4, `core/policy_registry.h`): `reach` (padrão; marca o tamanho ligado, como hoje) ou
     `window` (`MarkWrittenBuffer` recebe só a janela).
  4. Política `native_read_sync`: `reach` (padrão; sincroniza o tamanho ligado a cada uso, como hoje) ou `window`
     (sincroniza a janela a cada uso; o resto do alcance ligado, no primeiro uso de cada quadro que o cobre, pelo
     `frame_tick` do cache). Vale para o binding lido e para o escrito, que também é lido.
  5. `Buffer::MarkUsage` continua com o tamanho ligado nos dois valores: a decisão de reordenar uploads
     (`upload_reorder_flow.h`, `CanReorderUpload`) não muda.
  6. Contadores sob `BackStats::Enabled()`, na linha `Native storage bindings`: bytes ligados contra bytes marcados, e
     sincronizações do resto por quadro com os bytes que subiram. A linha `[Policy] effective` já diz o valor em uso.
- **O que cada valor garante (é o que o A/B e o usuário julgam):**

  | | `reach` | `window` |
  | --- | --- | --- |
  | `native_write_mark` | o de 7.9.2 | além da janela a gravação da GPU fica no buffer do host e os usos seguintes da GPU pelo mesmo buffer a veem; ela **não** chega à CPU do jogo, **não** segura escritas da CPU, uma página ali escrita pela CPU sobe inteira e apaga o que a GPU gravou nela, e um buffer despejado a perde. Antes do 7.9 essa gravação nem acontecia: nunca perde mais que o pai |
  | `native_read_sync` | o de 7.9.2 | além da janela o shader lê o dado da CPU como estava no primeiro uso do quadro: até um quadro de atraso. Antes do 7.9 lia zero |

  `native_write_mark=window` cabe na concessão de `AGENTS.md` 4 ("modo relaxado só para dado lido pela CPU do jogo"), com o
  resíduo declarado da página compartilhada. **`native_read_sync=window` não cabe:** relaxa dado lido pelo shader. Só vira
  padrão por decisão do usuário, depois do A/B; até lá é braço de medida.
- **Dono, thread e lifetime:** não muda. A janela vai no `Binding`; o registro "resto já sincronizado neste quadro" fica no
  `Buffer`, escrito e lido só pela thread dona do cache, sob o lock que os `BindHost*` já seguram.
- **Não muda:** o ramo NVN; o tamanho ligado; `DeviceContiguousSize`; W1 e P0; o caminho de várias faixas
  (`BindMultiRangeStorage`); as chaves de experimento da E1-C, que continuam até este A/B e saem depois dele.
- **Testes:** casos `[storage-ranges]` para a função da janela (ponteiro desalinhado, alcance menor que a janela, leitura
  com fim arredondado à página, 15,8 MiB alinhado: liga 15,8 e a janela dá 8); a decisão "quanto ligar, marcar, sincronizar
  agora e sincronizar uma vez por quadro" como função pura usada pelos dois `BindHost*`, com casos para os quatro pares de
  valores e para dois bindings no mesmo buffer com restos diferentes; registro das políticas em `policy-harness`. Mutações:
  marcar o tamanho ligado com `window`; sincronizar o resto a cada uso; nunca sincronizar o resto; a janela passar do
  ligado; `MarkUsage` encolher junto. Controle 0.
- **Medidas e validação (Windows, um build):** FE na praça, `base`, uma partida por braço e depois duas alternadas no braço
  que decidir: sem política; `EDEN_POLICY=native_write_mark=window`; as duas em `window`; contra `c95aa82`. Expectativa
  (hipótese, dos braços com teto): ~17,8 e 18,4–19,1 FPS. Ocarina com as duas em `window`: vídeo de abertura e título
  inteiros, zero `native storage range clipped`, cena 3D sem objeto faltando. Bananza e Pokopia abrindo com as duas.
- **Depois do A/B:** `native_write_mark=window` vira padrão por commit mecânico se o FE voltar e o Ocarina ficar inteiro;
  `native_read_sync=window` só com a decisão do usuário. Os valores `reach` ficam.
- **O que derrubaria:** o vídeo do Ocarina cortado ou parado com `native_write_mark=window` (algum consumidor do `bd700`
  dependeria da marca); FE com `window` longe dos braços com teto (ligar largo teria custo próprio além de marcar e
  sincronizar).
- **Pare se:** um binding nativo cair no caminho de várias faixas; a janela pedir estado fora do `Binding` e do `Buffer`;
  ou aparecer leitura do registro do `Buffer` fora da thread dona do cache.

#### 7.9.20 Fechamento e relato: a janela entra ligada, como mitigação; o alcance provado é o próximo degrau (planejador, 2026-11-10; `861b580..8b57186`)

**A peça não tem parecer.** O revisor do rascunho 7.9.19 foi derrubado pelo limite de uso da conta no meio da revisão, sem
commit. O usuário autorizou, na mesma noite, seguir sem esperar ("em último caso pode usar de hacks menos elegantes",
2026-11-10). Desenho e código vão juntos à revisão do diff (`AGENTS.md` 2), que continua devida antes do `main`.

**O que mudou em relação ao rascunho 7.9.19, e por quê.**

| Rascunho | O que entrou | Motivo |
| --- | --- | --- |
| duas políticas da L4, desligadas | duas chaves do experimento da E1-C (`EDEN_NATIVE_SSBO_MARK_WINDOW_MIB`, `EDEN_NATIVE_SSBO_SYNC_WINDOW_MIB`), **ligadas por padrão em 8 MiB**; `0` volta ao 7.9.2 | a meta do usuário é FE e Ocarina no mesmo build sem chave; a L4 pedia entradas, linha `[Policy] effective` e harness novos, e a E1-C já tinha leitura, registro e teste. Destino das chaves: política da L4, ou sair quando o alcance do programa entrar |
| lado lido só com decisão do usuário | lado lido ligado junto | a mesma autorização; continua sendo relaxamento de dado lido pelo shader, fora da concessão de `AGENTS.md` 4 como está escrita. **Fica registrado como exceção a confirmar pelo usuário depois da rodada** |
| padrão só depois do A/B | padrão antes do A/B | idem; a rodada abaixo é o A/B (padrão contra as duas chaves em `0`), e nada vai ao `main` antes dela |

**O que a pesquisa nos forks acrescentou (lido no código por um agente, 2026-11-10; `zortos293/Lichii`, branch `nx2`, topo
`d2eaae4`).** A mesma separação existe lá para a escrita de compute: `BindHostComputeStorageBuffers` marca
`min(tamanho, prefixo + extensão)` e liga e sincroniza o tamanho inteiro. A extensão vem de uma prova no IR
(`StoreExtentAnalysis` em `global_memory_to_storage_buffer_pass.cpp`, tipo `StorageWriteExtent` em
`storage_write_extent.h`; PR #816, merge `ee155a55`): limite superior do offset de cada store, afim em
`gl_LocalInvocationID` e `gl_WorkGroupID` com passos constantes não negativos, resolvido no dispatch com `block_dim` e
`grid_dim` do QMD; qualquer coisa fora disso (valor carregado, outra palavra de cbuf, índice de laço, escrita global não
rastreada, vários candidatos) deixa a marca no binding inteiro. O motivo declarado no PR é a forma do FE: ~130 dispatches
de skinning por quadro, cada um gravando dezenas de KiB, com a marca cobrindo dado da CPU. Nenhum fork tem alcance de
leitura; todos usam teto por tipo de ponteiro (8 MiB para ponteiro nativo, mais para ponteiro de tabela). **Consequência:**
a fonte "provada" de 7.9.18 tem implementação de referência para o lado escrito, e a janela desta entrega é o lugar onde
ela entra (`mark_size` do `Binding`). É o próximo pedido ao codador, como porte próprio com a origem citada; o nosso IR tem
os dois opcodes (`LocalInvocationId`, `WorkgroupId`). Que os programas quentes do FE sejam afins é hipótese.

**Relato (implementado pelo planejador, pela autorização acima).**

- **Feito (`8b57186`):** `storage_buffer_size.h` ganhou `NativeStorageWindow`, `ParseNativeStorageWindowMiB`, os dois
  campos de janela em `NativeStorageCaps` e `FarSyncRecord`; `Binding` ganhou `mark_size` e `sync_size`;
  `NativeStorageBinding` os preenche; `BindHostGraphicsStorageBuffers` e `BindHostComputeStorageBuffers` marcam a janela e
  chamam `SynchronizeStorageBinding`, que sincroniza a janela a cada uso e o resto uma vez por quadro e por faixa do
  buffer (`BufferBase::far_sync`, pelo `frame_tick` do cache); `Buffer::MarkUsage` continua com o tamanho ligado. O cache
  loga sempre `[NativeStorage] windows behind a native pointer`. Sob `EDEN_BACK_THREAD_STATS`, a linha `Native storage
  windows (7.9.19)`. As duas chaves entraram em `kObservedNames` e em `env-switches.md`.
- **Rodou (nuvem, GCC):** `ir_suite.sh '[storage-ranges]'`: 7 casos / 184 asserções (dois casos novos).
  `storage_caps_mutants.py`: 21 de 21 por asserção (10 antigas, 11 novas), controle 0 de 7. `storage-cache-harness/run.sh`
  (compila o `NativeStorageBinding` real): 12 execuções, 7 casos / 170 a 171 asserções (um caso novo); cinco mutações
  novas do binding no `mutants.py` dele: 5 de 5, controle 0 de 7. `policy-harness/run.sh`: saída 0 (38 casos / 304
  asserções mais os cenários). `msvc-check 861b580`: `8 file(s): 8 checked, 0 partial, 0 not checked, 0 failed; 0
  finding(s)`; e, com `--all-lines`, as unidades que instanciam o cache (`vk_buffer_cache.cpp`, `vk_rasterizer.cpp`,
  `vk_compute_pipeline.cpp`, `vk_graphics_pipeline.cpp`, `buffer_cache.cpp`, `back_thread_stats.cpp`,
  `vk_query_cache.cpp`): 7 verificadas, 0 achados; `gl_buffer_cache.cpp` não verificado (falta `glad`).
- **Não rodou:** as outras 30 mutações do `storage-cache-harness` e as do `policy-harness` (código delas sem mudança);
  sanitizers além dos que o `storage-cache-harness` já roda; nenhum teste de `SynchronizeStorageBinding` nem dos dois
  `BindHost*`, que só existem dentro dos gabaritos do cache: **a ligação entre a janela e as chamadas de marcar e
  sincronizar não tem teste na nuvem**, só a análise do `msvc-check`. Build MSVC, jogo e A/B: Windows.
- **Limite achado na leitura depois da entrega (verificado em `PrepareGroupedStorage` e `BindMultiRangeStorage`):** nos
  draws nativos os bindings de storage são agrupados (`grouped_storage`). Quando o grupo cabe numa faixa física só, cada
  binding segue pelo caminho comum e a janela vale; quando o grupo atravessa mais de uma faixa física, o binding vai por
  `BindMultiRangeStorage`, que sincroniza e marca cada segmento inteiro, **sem janela**. Um binding nativo é contíguo por
  construção, mas dois ponteiros em faixas vizinhas no endereço da GPU podem formar um grupo de dois segmentos. O
  relatório conta esses casos na linha `Native storage windows` (`9f770a6`); se o número não for zero no FE, o lado
  lido não foi todo coberto e a janela precisa chegar a esse caminho.
- **Lacunas locais decididas:** a janela vale também para a sincronização do binding escrito; um resto que estende ou
  toca a faixa já sincronizada no quadro é sincronizado inteiro de novo, e um disjunto substitui o registro (nunca pula
  byte; pode repetir uma varredura limpa).

**Rodada do Windows (é o A/B desta mudança).** FE na praça, `base`: `dev` sem chave; `dev` com as duas janelas em `0`;
pai `c95aa82`; duas partidas alternadas no braço que decidir. Passa se o `dev` sem chave ficar em ≥ ~19 FPS e o braço em
`0` reproduzir os ~11. Ocarina sem chave: vídeo de abertura e título inteiros, zero `native storage range clipped`, cena
3D sem objeto faltando nem atrasado; se algo quebrar, repetir com `EDEN_NATIVE_SSBO_SYNC_WINDOW_MIB=0` e depois com
`EDEN_NATIVE_SSBO_MARK_WINDOW_MIB=0` para dizer qual janela foi. Bananza e Pokopia abrindo. Conferir a linha
`[NativeStorage] windows` em cada log.

**O que derrubaria:** o vídeo do Ocarina cortado ou parado com a janela de marca (algum consumidor do `bd700` dependeria
da marca: a saída é subir a janela de marca ou trocar a fonte pela extensão provada); objeto um quadro atrasado com a
janela de sincronização (a saída é `0` nesse lado e aceitar ~1 FPS no FE); FE longe de 18,4–19,1 (ligar largo teria
custo próprio).

#### 7.9.21 Parecer do desenho e do diff sobre `9f770a6` (revisor, 2026-11-10)

**Veredito:** bloqueado. [B] abertos: 7.9-B4. Faixa `861b580..9f770a6` (três commits; código em `8b57186` e `9f770a6`),
desenho e relato em 7.9.18 a 7.9.20, lida em `a3837a1`. O mecanismo está certo e cabe na arquitetura: três papéis do
tamanho separados no `Binding`, função pura da janela ao lado de `FitNativeStorageRange`, registro por `Buffer` na thread
dona; nada por jogo; o caminho exato continua selecionável (chaves em `0`). O que bloqueia é a ligação entre a janela e as
chamadas de marcar e sincronizar, que nenhum teste exerce. Lido com `AGENTS.md` 4.1 (`a3837a1`, posterior à faixa), que o
pedido manda considerar. Respostas às cinco perguntas primeiro, todas em `src/video_core/buffer_cache/`; graus: verificado
por leitura, salvo onde diz outra coisa.

- **Pergunta 1, o que apaga uma gravação da GPU além da janela de marca.** Além da janela a gravação existe só no buffer do
  host: não entra em `gpu_modified_ranges` nem no bit GPU do `memory_tracker`, nem na fila de download (`MarkWrittenBuffer`).
  - `SynchronizeBuffer` (`buffer_cache.h`): **reenvia da memória do jogo.** Sobe o que o `memory_tracker` dá como
    modificado pela CPU (`ForEachUploadRange`), descontando só `gpu_modified_ranges`, que não cobre a parte além da janela. Com
    página de 4 KiB (`word_manager.h`, `BYTES_PER_PAGE = DEVICE_PAGESIZE`), basta um byte escrito numa página para a página
    inteira subir sobre o que a GPU gravou nela. Quem marca essas páginas como da CPU: escrita do jogo (`OnCPUWrite` não
    segura, porque a página não é GPU; vai a `WriteMemory`), `CachedWriteMemory` (inclusive o inline do I2M, que com a marca
    do 7.9.2 ia direto ao buffer por `InlineMemoryImplementation`), invalidação do rasterizador e o `DeleteBuffer` do despejo.
    Também `DMACopy`, que chama `SynchronizeBuffer` na origem antes de copiar.
  - `CreateBuffer`: **copia.** O buffer novo é zerado e cada antigo entra por `JoinOverlap`; o que não estava em buffer
    nenhum sobe da memória do jogo, como antes.
  - `JoinOverlap`: **copia** (`runtime.CopyBuffer` do buffer inteiro; `DeleteBuffer(overlap, true)` não marca CPU). A
    gravação sobrevive à junção.
  - `ResolveOverlaps`: não toca conteúdo; só escolhe e alarga (`stream leap`). A área nova sobe da memória do jogo, que ali
    não tinha gravação da GPU.
  - Despejo, `RunGarbageCollector` → `DownloadBufferMemory` → `DeleteBuffer(id, false)`: **reenvia da memória do jogo.**
    `DownloadBufferMemory` baixa só o que é GPU no `memory_tracker` e em `gpu_modified_ranges`, então a parte além da janela
    não volta à memória do jogo; `DeleteBuffer` marca o buffer inteiro como CPU, e o buffer recriado sobe a memória antiga.
    Só alcança buffer sem uso por 60 a 120 quadros.
  - Fora da lista, `DMACopy`: copia no host (o destino recebe a gravação), mas o espelho de `gpu_modified_ranges` não leva
    nada da parte além da janela; o destino fica sem marca e sujeito ao primeiro item.
  - Consequência que a tabela de 7.9.19 diz pela metade: a gravação além da janela **nunca chega à memória do jogo**. Quem lê
    a memória do jogo (a CPU, o upload de uma imagem do cache de texturas que alie esse endereço, o `tmp` final da
    `DMACopy`) vê o valor antigo. Os consumidores do `bd700` que o O0.13.9 lista são dispatches de compute (os da cadeia
    depois do `900`), que leem pelo buffer do host; para eles a janela é inócua por esta leitura (hipótese até a rodada, como
    o "o que derrubaria" de 7.9.20 já diz).
- **Pergunta 2, `SynchronizeStorageBinding` e `FarSyncRecord::Claim`: dentro de um `frame_tick`, nenhum byte é pulado; o
  limite de "um quadro" é o da apresentação, não de tempo.**
  - `Claim` só responde "não" para `[from, to)` contido no intervalo gravado com o mesmo `tick`. O intervalo gravado é sempre
    união de faixas sincronizadas inteiras nesse `tick` (une só faixas que se tocam ou se cruzam; uma disjunta substitui).
  - Dois bindings no mesmo buffer: restos que se cruzam viram a união; restos disjuntos alternados se substituem e cada uso
    sincroniza de novo. Pula nada; custa (7.9-D12).
  - Buffer recriado no meio do quadro: o `Buffer` novo nasce com `tick = ~0` e sincroniza no primeiro uso. O conteúdo veio
    por `JoinOverlap`, então também não perde.
  - O que o desenho chama "um quadro" é `frame_tick`, avançado só em `BufferCache::TickFrame`, chamado só no fim de
    `RendererVulkan::Composite` (`rasterizer.TickFrame()`). Sem apresentação, o resto além da janela não volta a ser
    sincronizado: o atraso não tem limite de tempo. Dentro do quadro, o que a CPU escreve depois do primeiro uso só chega no
    quadro seguinte. Num anel escrito aos poucos, isso é ler a volta anterior, não só "atrasado" (7.9-D9).
- **Pergunta 3, `mark_size` e `sync_size` coerentes: sim.** Os dois nascem em `NativeStorageBinding` junto com `size` e
  `device_addr`. Nenhum dos outros escritores muda esses campos: `UpdateStorageBuffers` e `UpdateComputeStorageBuffers` mexem
  só em `buffer_id`; `PrepareGroupedStorage` em `buffer_id` e nos `segment_*`; `ResolveMultiRangeStorage` só nos
  `segment_*`; `DeleteBuffer` só em `buffer_id`. `Bind*StorageBuffer` substitui o `Binding` inteiro, e o binding não nativo
  sai com os dois em zero ("o tamanho todo"). Os usos ainda fazem `min` com `size`. Nuance sem efeito prático: o prefixo
  da janela segue o `is_written` da criação (`gpu_prefix` ou `device_prefix`). Um binding usado como escrito com a máscara
  acumulada ou deixado velho (ver "Fora do diff") marca com o outro prefixo, diferença menor que o alinhamento de storage.
- **Pergunta 4, quando um binding nativo cai em `BindMultiRangeStorage` por `PrepareGroupedStorage`: pela leitura, não
  deveria cair.** O limite que 7.9.20 diz ter achado não se sustenta assim:
  - Um binding nativo é contíguo no dispositivo desde o próprio início (`DeviceContiguousSize`). `VirtualRangeCache::Query`
    corta segmentos exatamente nas descontinuidades de dispositivo (`GetSubmappedRangeImpl` divide quando o endereço de
    dispositivo não continua). Sozinho, ele dá um segmento.
  - `GroupStorageRanges` (`storage_range_groups.h`) só agrupa faixas que se cruzam: `address >= end` abre grupo novo, então
    dois ponteiros vizinhos que só se tocam não formam grupo. Duas faixas nativas que se cruzam compartilham as páginas do
    cruzamento, logo o mesmo deslocamento GPU→dispositivo, e a união é contígua: um segmento.
  - No lote nativo (`BeginStorageBatch` com `native_turing` ou `IsNativeMode()`), os bindings vêm do mesmo sinalizador por
    `StorageBufferBinding`, então todos são nativos.
  - Sobram duas rotas, ambas hipótese: (a) os dois critérios de contiguidade divergirem (o cache `contiguous_runs`, por
    geração, contra o `VirtualRangeCache`, com invalidação adiada); (b) um binding velho não nativo deixado pelo
    `return` de `BindComputeStorageBuffer` quando o cbuf não está habilitado ("Fora do diff").
  - O contador de `9f770a6` deve ficar em zero. Se não ficar, é uma dessas duas, não "vizinhos no endereço da GPU" (7.9-D11).
    `ResolveMultiRangeStorage` (lote não nativo) também não pega um binding nativo: com um segmento sai em `found->size() < 2`.
- **Pergunta 5, regras (decisão do usuário):** os dois relaxamentos (padrão mudado antes do A/B; dado lido pelo shader até
  um quadro atrasado) estão hoje sob `AGENTS.md` 4.1, que cita este item como primeiro caso. Conferi as obrigações de 4.1:
  - evidência da encruzilhada: 7.9.18, tabela de braços, FE contra Ocarina, um caminho bom para cada;
  - mecanismo exato e quando: alcance provado, 7.9.20, Lichii `StoreExtentAnalysis`;
  - o que fica relaxado e para quem: tabela de 7.9.19, incompleta (7.9-D8 e 7.9-D9);
  - padrão e motivo: 7.9.20;
  - volta ao exato, selecionável: chaves em `0`, conferido em `NativeStorageWindow` e no caso do harness;
  - linha de log com o valor efetivo: `[NativeStorage] windows`, sempre emitida no construtor do cache;
  - contador de quando age: parcial (7.9-D10);
  - o que derrubaria: 7.9.20;
  - `handoff-planner.md` 5: presente;
  - subseção própria no doc do item: não há; as obrigações estão espalhadas em 7.9.18 a 7.9.20 (forma).

  Nenhuma obrigação falta de todo; o que falta é precisão, por isso [D]. O choque com a regra não é [B] (`AGENTS.md` 2 e
  4.1); a confirmação depois da rodada é do usuário (7.9-D13).
- **[B] 7.9-B4: a ligação entre a janela e as chamadas de marcar e sincronizar não tem teste.** O rascunho 7.9.19 pedia "a
  decisão quanto ligar, marcar, sincronizar agora e uma vez por quadro como função pura usada pelos dois `BindHost*`", com
  casos dos pares de valores e de dois bindings no mesmo buffer, e as mutações "marcar o tamanho ligado", "sincronizar o
  resto a cada uso", "nunca sincronizar o resto" e "`MarkUsage` encolher junto". O fechamento 7.9.20 tirou isso sem pôr na
  tabela "O que mudou" (só em "Não rodou"). Evidência: nenhum teste nem harness compila `SynchronizeStorageBinding`, `BindHostGraphicsStorageBuffers` ou `BindHostComputeStorageBuffers`
  (busca por esses nomes em `src/tests` e `tools`; as âncoras de `tools/storage-cache-harness/extract.py` são
  `ResolveOverlaps`, `JoinOverlap`, `CreateBuffer`, `PopAsyncBuffers` e `NativeStorageBinding`). Por construção, sobrevivem
  a todo teste da nuvem:
  - `if (now == size) return;` → `return;` (o resto nunca mais é sincronizado: o atraso de um quadro vira permanente, sem
    linha nem contador que mude);
  - ignorar o `Claim` (volta o custo do 7.9.2 só no lado lido);
  - `mark` → `size` num dos dois `BindHost*` (volta o custo do lado escrito num dos dois motores).

  Os testes que entraram cobrem as peças puras (`NativeStorageWindow`, `FarSyncRecord`, `NativeStorageBinding`), não a
  costura, e o relaxamento declarado depende dela (`AGENTS.md` 5.1 e "o rótulo segue a consequência"). Fecha quando:
  - a decisão sai dos dois `BindHost*` para uma forma que um harness compile: uma função pura em `storage_buffer_size.h` que
    devolva marca, faixa de agora e faixa do resto para um `Binding` e um `FarSyncRecord`, usada pelos dois; ou
    `SynchronizeStorageBinding` e a conta da marca extraídas pelo `storage-cache-harness`, com `SynchronizeBuffer` e
    `MarkWrittenBuffer` falsos que registram as faixas;
  - casos: janela agora e resto no primeiro uso; resto não repetido no mesmo `frame_tick` e repetido no seguinte; dois
    bindings no mesmo buffer com restos cruzados e disjuntos; `Buffer` novo (registro novo) sincroniza de novo;
    `sync_size == 0` e `mark_size == 0` dão o tamanho todo; marca igual à janela e `MarkUsage` com o tamanho ligado;
  - as quatro mutações acima, mais "`MarkUsage` com a marca", cada uma derrubada por asserção, controle 0.

  Não impede a rodada do Windows (é o A/B, e o código está certo pela leitura); impede o `main`.
- **[D] 7.9-D8 (o que a janela de marca relaxa, dito por inteiro):** trocar "não chega à CPU do jogo" por "não chega à
  memória do jogo". Listar quem a apaga (escrita da CPU, inline do I2M e invalidação, por página de 4 KiB; despejo) e quem
  não a vê (CPU, cache de texturas que alie o endereço, a cópia em memória do jogo da `DMACopy`). É a precisão que 4.1 pede
  em "o que fica relaxado e para quem".
- **[D] 7.9-D9 (o limite do atraso):** escrever "até a próxima apresentação (`TickFrame` no `Composite`); sem apresentação,
  sem limite; dentro do quadro, o que a CPU escreve depois do primeiro uso só chega no quadro seguinte". O "objeto um quadro
  atrasado" do "o que derrubaria" passa a incluir "dado de anel da volta anterior". Alternativa, se aparecer: limitar também
  por número de usos ou por tempo, além do `frame_tick`.
- **[D] 7.9-D10 (contador de quando o relaxamento age):** `native_ssbo_far_syncs` conta as sincronizações feitas, não as
  puladas, e as puladas são o relaxamento do lado lido. Alternativa barata: contar `Claim == false`, com bytes, no mesmo
  `if`. No lado escrito, os bytes ligados e não marcados saem de `native_ssbo_written_bytes - native_ssbo_marked_bytes`;
  vale dizer isso na linha.
- **[D] 7.9-D11 (o "limite achado" de 7.9.20):** o mecanismo descrito ("dois ponteiros em faixas vizinhas") não forma
  grupo de vários segmentos (pergunta 4). Corrigir o texto e o comentário em `BindMultiRangeStorage`, e manter o contador
  como guarda das duas rotas que sobram. O "Pare se" de 7.9.19 ("um binding nativo cair no caminho de várias faixas") não
  disparou.
- **[D] 7.9-D12 (restos disjuntos alternados no mesmo buffer):** o `FarSyncRecord` guarda uma faixa. Dois bindings com
  restos disjuntos usados alternadamente sincronizam o resto a cada uso: correto, mas é o custo do 7.9.2 para aquele buffer.
  O contador mostra (mais de uma sincronização por buffer e quadro). Alternativa, se o FE mostrar: duas a quatro faixas por
  buffer.
- **[D] 7.9-D13 (regras; decisão do usuário):** padrão mudado no `dev` antes do A/B e dado lido pelo shader relaxado. Cabem em
  4.1 com as obrigações cumpridas, exceto a precisão de D8 a D10; falta a subseção própria que 4.1 pede (hoje espalhada em
  7.9.18 a 7.9.20). `env-switches.md` cita "7.9.19 e 7.9.21" para as chaves; o certo era 7.9.20 (7.9.21 é este parecer).
  Mecânico.
- **Fora do diff:** [D] `BindComputeStorageBuffer` liga o bit em `enabled_compute_storage_buffers` (e em `written_*`) antes do
  `return` "cbuf index is not enabled". O dispatch usa então o `Binding` deixado pelo dispatch anterior naquele índice, com
  outro ponteiro, outra janela e, se vier de outro modo, sem ser nativo. Preexistente e independente do diff; achado ao
  procurar os escritores do `Binding` (pergunta 3). Pedido ao planejador.

**Rodou:** leitura do diff, dos caminhos das perguntas e de `virtual_range_cache.h`, `storage_range_groups.h`,
`memory_manager.cpp` (`GetSubmappedRangeImpl`, `DeviceContiguousSize`), `renderer_vulkan.cpp` (`Composite`) e
`vk_rasterizer.cpp` (`TickFrame`, `BeginStorageBatch`). `msvc-check 8b57186 --all-lines` sobre `9f770a6`, porque esse
commit não tem linha no `validation-log.md` nem registro de verificação: `3 file(s): 3 checked, 0 partial, 0 not checked, 0
failed; 0 finding(s)` (precisou de `libboost-dev`).
**Não rodou:** os harnesses e as mutações de `861b580..8b57186` (relatados com contagem em 7.9.20 e na linha do registro, que
batem); sondas das mutações de 7.9-B4 (sobrevivem por construção: nenhum alvo compila aquelas linhas); sanitizers (sem
suspeita de memória); build MSVC real, jogo e A/B (Windows).

#### 7.9.22 Exceção de `AGENTS.md` 4.1: as janelas do binding nativo; fechamento das deixas 7.9-D8 a 7.9-D13 (planejador, 2026-11-10; sobre `0d4d056`)

Lugar único das obrigações de `AGENTS.md` 4.1 para as duas janelas. **Substitui** a tabela "O que cada valor garante" de
7.9.19 e o parágrafo "Limite achado na leitura depois da entrega" de 7.9.20; o resto de 7.9.18 a 7.9.20 continua valendo
como problema, mecanismo e relato. Não muda código: o que as deixas pedem de código está no lote mecânico
(`history/mechanical-lot-2026-11-10.md`, M6). 7.9-B4 continua aberto e não é tratado aqui.

- **Evidência da encruzilhada (medido, uma partida por braço, ruído não medido; tabela de 7.9.18):** o Ocarina precisa
  do binding nativo ligado além de 8 MiB (o `bd700` grava 15,8 MiB, `ocarina-plan.md` O0.13.9; cortado, o vídeo de
  abertura quebra); o FE, com o binding inteiro marcado e sincronizado, cai de 19,4–20,1 para 11,6–11,9 FPS, e volta a
  18,4–19,1 com os dois lados cortados a 8 MiB. Cada caminho funciona para um dos dois jogos; nenhum para os dois.
- **O mecanismo exato que serviria aos dois, e quando:** o alcance do programa (7.9.18). Lado escrito: alcance provado
  no IR, rascunho em 7.9.23. Lado lido: nenhum fork resolve; a fonte "observada" de 7.9.18 não tem desenho.
- **O que a janela de marca relaxa, e para quem** (`EDEN_NATIVE_SSBO_MARK_WINDOW_MIB`; verificado em `buffer_cache.h`,
  `MarkWrittenBuffer`, `SynchronizeBuffer` e `DeleteBuffer`; o resto da lista é a leitura do revisor em 7.9.21, pergunta
  1, conferida por amostragem). Uma gravação da GPU além da janela existe **só no buffer do host**: não entra em
  `gpu_modified_ranges`, no bit de GPU do `memory_tracker` nem na fila de download. Portanto:
  - **nunca chega à memória do jogo.** Não a veem: a CPU do jogo; o cache de texturas, se uma imagem aliar o endereço;
    a cópia em memória do jogo da `DMACopy`;
  - **é apagada** quando a página de 4 KiB em que está sobe de novo da memória do jogo: por escrita da CPU (não é
    segurada, porque a página não está marcada como da GPU), pelo inline do I2M e `CachedWriteMemory`, por invalidação
    do rasterizador, e pelo despejo do buffer (60 a 120 quadros sem uso; o buffer recriado sobe a memória antiga);
  - **sobrevive** à junção de buffers (`JoinOverlap` copia no host) e é vista pelos usos seguintes da GPU pelo mesmo
    buffer. A `DMACopy` a leva ao destino no host, sem marca: o destino fica sujeito ao item anterior.

  Antes do 7.9 essa gravação era descartada pelo Vulkan: a janela nunca perde mais que o pai `c95aa82`.
- **O que a janela de sincronização relaxa, e para quem** (`EDEN_NATIVE_SSBO_SYNC_WINDOW_MIB`; verificado em
  `SynchronizeStorageBinding`, `FarSyncRecord::Claim` e `RendererVulkan::Composite`). Além da janela, o shader lê o dado
  da CPU como estava na primeira sincronização daquela faixa do buffer **desde a última apresentação**: o `frame_tick`
  só avança em `BufferCache::TickFrame`, chamado no fim do `Composite`. Logo: o atraso vai até a próxima apresentação;
  **sem apresentação não tem limite de tempo**; dentro do quadro, o que a CPU escreve depois do primeiro uso só chega
  no quadro seguinte; num anel escrito aos poucos isso é ler a volta anterior, não só "um quadro atrasado". Vale para
  o binding lido e para o escrito. É dado lido pelo shader: fora da concessão de `AGENTS.md` 4, coberto só por 4.1.
- **Padrão escolhido e por quê:** 8 MiB nas duas, sem chave. É o tamanho com que o pai ligava e com que FE, Bananza e
  Pokopia rodaram; a meta do usuário é FE e Ocarina no mesmo build sem chave. Autorização do usuário de 2026-11-10,
  para este caso.
- **Como voltar ao exato (continua selecionável):** cada chave em `0` devolve o 7.9.2 naquele lado (verificado em
  `NativeStorageWindow` e no caso do `storage-cache-harness`).
- **Log e contadores:** a linha `[NativeStorage] windows behind a native pointer` sai sempre, na construção do cache,
  com os dois valores efetivos. Com `EDEN_BACK_THREAD_STATS`, a linha `Native storage windows`: bytes marcados por
  segundo (o que ficou ligado e não marcado é `written` da linha `Native storage bindings` menos esse número) e
  sincronizações do resto **feitas**. Falta contar as **puladas**, que são o relaxamento do lado lido agindo: M6.
- **Caminho exato que a exceção substitui:** o 7.9.2 (ligar, marcar e sincronizar o alcance contíguo inteiro).
- **O que a derrubaria:** vídeo do Ocarina cortado ou parado com a janela de marca; objeto atrasado, ou dado de anel da
  volta anterior, com a janela de sincronização; FE longe de 18,4–19,1 FPS; o alcance do programa substituir a janela
  (7.9.23 para a marca).
- **Decisão do usuário (2026-11-10, com as rodadas de 7.9.30 e 7.9.34): 8 MiB fica como padrão das duas janelas.** Veio
  junto com a diretriz "velocidade e compatibilidade vencem arquitetura rígida" (`AGENTS.md` 1 e 4.1). As chaves em `0`
  continuam selecionando o comportamento exato.

**Deixas do parecer 7.9.21.**

| Deixa | Decisão | Motivo e grau |
| --- | --- | --- |
| 7.9-D8 | incorporada | texto acima; mecanismo principal verificado no código, lista completa conferida por amostragem; `env-switches.md` corrigido neste commit |
| 7.9-D9 | incorporada | texto acima; verificado (`TickFrame` só no `Composite`). A alternativa de limitar também por usos ou por tempo fica descartada por ora: muda o mecanismo de uma mitigação com saída prevista; volta se a rodada mostrar dado atrasado numa cena sem apresentação |
| 7.9-D10 | incorporada | contar `Claim == false` com bytes e dizer na linha o que é ligado e não marcado: M6, mecânica. Verificado: `native_ssbo_far_syncs` só conta as feitas |
| 7.9-D11 | incorporada | o "limite de várias faixas" de 7.9.20 **não se sustenta** e fica **retirado**: dois ponteiros vizinhos que só se tocam não formam grupo, e faixas nativas que se cruzam dão um segmento (leitura do revisor em `storage_range_groups.h` e `virtual_range_cache.h`; não reli os dois arquivos: grau do parecer). O contador `native_ssbo_multi_range` fica como guarda das duas rotas hipotéticas (critérios de contiguidade divergentes; binding velho não nativo) e deve dar zero; o comentário de `BindMultiRangeStorage` é corrigido em M6 |
| 7.9-D12 | descartada por ora | correto e contado (mais de uma sincronização do resto por buffer e quadro); duas a quatro faixas por buffer só se o FE mostrar o custo na rodada |
| 7.9-D13 | incorporada | esta subseção é a que 4.1 pede; `env-switches.md` passa a citar 7.9.20 e 7.9.22. A confirmação do padrão é do usuário (acima) |
| Fora do diff | item aberto | `BindComputeStorageBuffer` liga os bits `enabled` e `written` antes do `return` de "cbuf index is not enabled" e deixa o `Binding` do dispatch anterior naquele índice (verificado). Preexistente, vem do upstream; `handoff-planner.md` 6 |

#### 7.9.23 Rascunho: alcance escrito provado no IR (planejador, 2026-11-10; sobre `0d4d056`; classe contrato; espera revisão)

**Substituído pelo desenho fechado 7.9.26.** Fica aqui porque o parecer 7.9.24 o cita; o codador não lê esta seção.

Próximo degrau de 7.9.18 (fonte "provada") para o lado escrito de compute. Porte próprio, não em bloco, da ideia de
`zortos293/Lichii`, branch `nx2`, `d2eaae4`, PR #816 (`docs/reference/lichii-nx2-d2eaae4/`: `storage_write_extent.h.txt`,
`StoreExtentAnalysis` em `global_memory_to_storage_buffer_pass.cpp.txt`, `BindComputeStorageBuffer` em
`buffer_cache.h.txt`). O nosso passe tem 704 linhas contra 2227 do deles e não tem as tabelas de ponteiro nem os
conjuntos `unbounded_writes`/`untracked_writes`: o que entra é a prova, escrita para o nosso passe.

- **Problema (verificado em `buffer_cache.h`, `NativeStorageBinding`):** a marca de um binding nativo escrito é a
  janela `W` (8 MiB), um palpite nos dois sentidos. Marca demais quando o programa grava pouco (hipótese para o FE, do
  motivo declarado no PR #816: ~130 dispatches de skinning por quadro, dezenas de KiB cada; aqui medimos ~34 MiB ligados
  por dispatch escrito, 7.9.9 F1). Marca de menos quando grava além de `W` (o `bd700` grava 15,8 MiB), e aí vale o
  relaxamento de 7.9.22. Falta ao cache saber até onde aquele programa grava naquele dispatch.
- **Mecanismo:**
  1. **Tipo e resolução, cabeçalho puro novo** `shader_recompiler/storage_write_extent.h`: `StorageWriteExtent`
     (`bounded`, `const_end`, passos por componente de `gl_LocalInvocationID` e de `gl_WorkGroupID`), `Resolve` (com as
     dimensões do bloco e, se o dispatch não for indireto, da grade; devolve os bytes alcançados a partir do ponteiro ou
     "desconhecido") e `Merge` (máximo por componente; um desconhecido torna tudo desconhecido).
  2. **Prova, no `GlobalMemoryToStorageBufferPass`, antes do `Replace`** (lê os endereços do jogo; não cria nem muda
     instrução). Para cada store ou atômico rastreado a um ponteiro só, o endereço baixo (`TrackLowAddress`) tem de ser
     `palavra do ponteiro + c + Σ passo·id`, com:
     - folhas: imediato `U32`; a palavra de cbuf **daquele** descritor, uma vez; `CompositeExtractU32x3` de
       `LocalInvocationId` ou de `WorkgroupId`;
     - operações: `IAdd32`, `ISub32` de constante, `IMul32` por constante não negativa, `ShiftLeftLogical32` por
       imediato. Todas são aritmética exata módulo 2^32, então o endereço é a forma afim módulo 2^32;
     - limites: início (`c` mais o imediato do `IAdd64`) não negativo; fim (início mais o tamanho do store) e cada
       passo cabem em 32 bits; profundidade limitada; ciclo (valor carregado por laço) é desconhecido.

     Qualquer outra coisa (valor lido de memória, outra palavra de cbuf, `Phi`, seleção, máscara, 64 bits) deixa o
     descritor **desconhecido**, com o motivo contado (item 5).
  3. **Quando um descritor pode ser provado:** programa nativo (`env.HasNativeRegisterCopies()`), estágio de compute, e
     **nenhuma escrita global do programa ficou sem `Replace`** (rastreio que falhou, ou vários candidatos). Motivo
     (verificado em `spirv_emit_context.cpp`, ramo `native_global_bounds`): a escrita que continua global é roteada em
     execução para o buffer cuja base é a mais próxima abaixo do endereço, que pode ser qualquer descritor. Um store sem
     prova envenena o descritor inteiro (`Merge`), nunca é pulado.
  4. **Descritor:** `StorageBufferDescriptor` (`shader_info.h`) ganha `write_extent`; `JoinStorageInfo` faz o `Merge`
     quando os dois lados escrevem.
  5. **Nada em silêncio, na tradução:** por programa de compute nativo com descritor escrito, contagem de descritores
     provados e não provados, e o motivo do primeiro store sem prova (opcode ou regra), numa linha `LOG_INFO(Shader,
     ...)` com limitador em função pura no molde de `ShouldLogNativeStorageClip` (`storage_buffer_size.h`); não uma
     quinta cópia do "32, depois 1024" (`ocarina-plan.md` O0.19.4, O5-D7).
  6. **Cache:** `vk_compute_pipeline.cpp` passa `desc.write_extent` a `BindComputeStorageBuffer`, que resolve com
     `block_dim_*` e, se `GetIndirectComputeAddress()` for vazio, `grid_dim_*` do `launch_description` que já lê. O
     resultado chega a `NativeStorageBinding`, onde uma função pura nova em `storage_buffer_size.h` decide a marca:
     provado, `min(tamanho ligado, prefixo + alcance)`; senão, a janela, como hoje. `sync_size`, o tamanho ligado e
     `MarkUsage` não mudam.
  7. **Braço do A/B:** chave de experimento `EDEN_NATIVE_SSBO_MARK_EXTENT=0` (ignora a prova; a marca volta à janela),
     lida junto das outras em `ReadNativeStorageCaps`, em `kObservedNames` e em `env-switches.md`. **Destino:** apagada
     depois do A/B. Não é política da L4 porque não é escolha duradoura: a prova é um limite superior do que o programa
     grava, e marcar por ela é o comportamento exato.
  8. **Contadores sob `BackStats::Enabled()`**, na linha `Native storage windows`: bindings escritos de compute com
     marca provada e sem, e os bytes marcados por prova.
- **Efeito na exceção de 7.9.22:** para o binding com prova, o relaxamento da janela de marca **acaba** (a marca cobre
  toda gravação do programa, inclusive além de `W`). Sem prova, a janela continua. O lado lido não muda.
- **Dono, thread e lifetime:** a prova vive na tradução e vai por valor no `Info` do programa; a resolução roda na
  thread dona do cache, em `BindComputeStorageBuffer`, com o QMD do dispatch em curso. Nenhum estado novo no cache
  além de um valor a mais no caminho até o `Binding`.
- **Não muda:** o IR e o SPIR-V emitidos; programas NVN (têm a palavra de tamanho) e estágios gráficos (sem ids de
  invocação; ficam na janela, contados como sem prova); o tamanho ligado e a sincronização; o caminho de várias faixas;
  W1 e P0; `CACHE_VERSION` (o `Info` é refeito a cada criação de pipeline: grau de `ocarina-plan.md` O0.19.2, a
  conferir pelo codador para `storage_buffers_descriptors`).
- **Fica para um segundo passo, só com evidência:** as operações inexatas da referência (`BitwiseAnd/Or/Xor`,
  `UMin/UMax`, `SelectU32`, `Phi`, `BitFieldUExtract/Insert`, deslocamento à direita) e o guarda de 2^16 das
  multiplicações em metades de 16 bits. Cada uma pede um argumento próprio de solidez, e o guarda depende da forma que
  o **nosso** lowering dá ao `IMAD` (`lower_to_maxwell.h`), que não é a deles. Os motivos contados no item 5 dizem, na
  primeira rodada, se os programas quentes do FE precisam delas. Que eles caibam no subconjunto exato é **hipótese**.
- **Testes:**
  - `[storage-write-extent]`, cabeçalho puro: `Resolve` (bloco com dimensão zero; indireto com e sem passo de grupo;
    grade com zero; estouro) e `Merge` (desconhecido envenena; máximo por componente);
  - `[store-extent]`, pelo passe real no `ir_suite.sh`: ponteiro mais imediato; mais `local.x × passo`; com
    `WorkgroupId`; passo por deslocamento; dois stores no mesmo descritor (máximo); atômico de 64 bits (tamanho 8);
    desconhecidos: início negativo, valor de `LoadGlobal`, outra palavra de cbuf, `Phi` de laço, programa NVN, estágio
    gráfico, e **uma escrita global não substituída torna todos os descritores desconhecidos**;
  - solidez por força bruta: para cada forma afim dos casos, o teste percorre todas as invocações de blocos e grades
    pequenos, calcula o maior fim de store pela fórmula com que montou o IR e exige `Resolve` maior ou igual, e igual
    nas formas exatas;
  - `[storage-ranges]` e `storage-cache-harness`: a função da marca (alcance menor que `W`; maior que `W` e menor que
    o ligado; maior que o ligado; sem prova; prefixo de ponteiro desalinhado) e o `mark_size` que o
    `NativeStorageBinding` real produz com e sem prova;
  - mutações, cada uma derrubada por asserção, controle 0: fim sem o tamanho do store; store sem prova pulado em vez
    de envenenar; condição da escrita global ignorada; passo de grupo ignorado no `Resolve`; indireto resolvido como
    grade 1; `Merge` com mínimo; início negativo aceito; ciclo tratado como zero; palavra de outro cbuf aceita como
    ponteiro; marca sem o prefixo; marca sem o `min` com o ligado; chave em `0` ignorada.
- **Medidas e validação:** harnesses acima, `policy-harness/run.sh` (`kObservedNames`), `msvc-check` com as unidades
  do Vulkan. **Windows, um build:** FE na praça, `base`: a linha de tradução (provados, não provados, motivos) e os
  contadores; FPS e `busy` por draw sem chave contra `EDEN_NATIVE_SSBO_MARK_EXTENT=0`, alternados se decidir. Ocarina:
  vídeo e título inteiros; se o `bd700` tiver prova, os bytes marcados passam de 8 para ~15,8 MiB nele. Custo com tudo
  igual (5.10): uma resolução (até seis multiplicações) por descritor escrito por dispatch nativo, e a prova uma vez
  por tradução de programa de compute nativo.
- **Depois da rodada:** se todo binding escrito quente do FE tiver prova, o usuário decide se o binding **sem** prova
  volta a marcar o alcance inteiro (`EDEN_NATIVE_SSBO_MARK_WINDOW_MIB` com padrão `0`); com isso o lado escrito sai da
  exceção de 7.9.22, que fica só com a janela de sincronização.
- **O que derrubaria:** os programas quentes do FE sem prova no subconjunto exato (abre o segundo passo, pelo motivo
  contado); FE com prova e marca maior que a janela (o custo de marcar seria real, não excesso); um store provado que
  grave além do alcance resolvido (defeito da prova: o teste de força bruta existe para isso).
- **Pare se:** o alinhamento usado em `StorageOffset` (`host_info.min_ssbo_alignment`) e o de `NativeStorageBinding`
  puderem divergir (o prefixo da marca deixaria de ser o do shader); `storage_buffers_descriptors` for serializado em
  disco; a prova pedir mudar o IR ou o `Track`; a resolução pedir estado guardado entre dispatches.

#### 7.9.24 Parecer do desenho sobre `b951a00` (revisor, 2026-11-10)

**Veredito:** bloqueado. [B] aberto nesta peça: **7.9-B5**. 7.9-B4 continua aberto, independente, no parecer 7.9.21.
Peça nova: rascunho 7.9.23, alcance escrito provado, classe contrato; sem diff de implementação. Leitura sobre `b951a00`,
trazido pelo `dev` (os dois commits posteriores até `71183a9` só tocam o lote mecânico e o runner do S10).

**Mecanismo aceito (verificado por leitura do desenho e dos consumidores atuais):**

- **Arquitetura:** cabe no contrato de memória de `architecture-plan.md` 0 e 2.2: o tradutor produz metadado conservador,
  e o cache o consome na thread dona com o estado do dispatch; não há regra por jogo, estado aprendido nem nova estrutura
  de coerência. A prova pode substituir a janela só no lado escrito e nos bindings que conseguir provar; a exceção de
  7.9.22 continua no restante. Não é preciso trazer as operações inexatas da referência para esse primeiro passo.
- **Solidez da forma afim:** `global_memory_to_storage_buffer_pass.cpp`, `StorageOffset`, subtrai a palavra baixa do
  ponteiro alinhado em aritmética U32. Com coeficiente do ponteiro exatamente um, constante final não negativa e passos
  não negativos, o offset emitido é `(prefixo + c + Σ passo·id) mod 2^32`; o valor matemático não negativo é um limite
  superior. Somar a largura do store e limitar ao tamanho ligado cobre as gravações que o binding representa, mesmo
  quando a soma modular dá a volta. Não exige que toda a expressão do endereço de 64 bits seja provada: a análise precisa
  corresponder ao offset que `Replace` de fato emite. `Merge` por máximo de cada componente é conservador, sem prometer
  o menor limite possível para stores com máximos diferentes. A aritmética do analisador e do `Resolve` precisa ser
  verificada antes das operações para que o próprio cálculo não estoure (D15).
- **Escrita sem substituir:** `spirv_emit_context.cpp`, `EmitContext::DefineGlobalMemoryFunctions` (ramo
  `native_global_bounds`), escolhe a base mais próxima abaixo do endereço entre todos os descritores. Invalidar todas as
  provas se qualquer escrita global ficar fora de `to_replace` é a condição conservadora certa; só invalidar os
  candidatos daquela instrução não basta. `GlobalMemoryToStorageBufferPass` deve contabilizar também a saída de
  `CollectStorageBuffers` por falha em `TrackLowAddress`, além da falha de `Track` e dos vários candidatos.
- **Cache e persistência:** `vk_pipeline_cache.cpp`, `PipelineCache::LoadDiskResources`/`CreateComputePipeline`, recarrega
  o ambiente e chama `TranslateProgram`, passando `program.info` ao `ComputePipeline`; não recarrega um vetor serializado
  de `StorageBufferDescriptor`. Manter `CACHE_VERSION` é compatível com esse caminho. `vk_pipeline_cache.cpp`, construção
  de `host_info`, e `vk_buffer_cache.cpp`, `BufferCacheRuntime::GetStorageBufferAlignment`, usam o alinhamento do mesmo
  `Device`: não encontrei a divergência que acionaria o primeiro "Pare se". A resolução tem lugar no binder que roda a
  cada `ComputePipeline::Configure`, não num valor calculado só ao traduzir ou criar pipeline.

**Achados:**

- **[B] 7.9-B5: o plano de testes não protege a seleção do QMD e do modo indireto usada na resolução.** Evidência
  (verificado por leitura): 7.9.23 testa `Resolve` com arrays já montados e `NativeStorageBinding` com alcance já resolvido,
  mas introduz entre eles uma decisão nova em `buffer_cache.h`, `BufferCache<P>::BindComputeStorageBuffer`: montar o bloco,
  escolher a grade e omiti-la com `kepler_compute->GetIndirectComputeAddress()`. `tools/storage-cache-harness/extract.py`,
  `generate`, extrai hoje `NativeStorageBinding`, não esse binder; o plano não acrescenta caso dessa montagem. A mutação
  "indireto resolvido como grade 1" dentro de `Resolve` não testa um chamador que lhe passe uma grade fictícia de 1.
  Contraexemplo deduzido, não executado: um store U32 em `p + 4 * WorkgroupId.x` resolve 4 bytes com grade 1; um indireto
  que execute dois grupos grava até o byte 8, e deveria resultar desconhecido na CPU. O helper pode estar correto e todos
  os casos previstos passarem se o chamador usar `{1,1,1}` para indiretos. Com `local_stride.x = 4`, passar bloco 1 onde o
  QMD tem bloco 2 dá a mesma subestimação mesmo em dispatch direto. É falha potencial de coerência, não só de cobertura
  estatística; o caminho novo não pode depender apenas de arrays que o teste monta por conta própria (`AGENTS.md` 5.3).
  **Fecha quando:** o fechamento põe no harness o adaptador de produção que lê as dimensões e o estado de indireto e leva
  a resolução até o `Binding` (por exemplo, extraindo `BindComputeStorageBuffer` com engine/runtime falsos), sem redeclarar
  a decisão no substituto. Casos: mesmo programa e ponteiro em dois dispatches com blocos/grades diferentes; indireto com
  passo de grupo (desconhecido, cai na janela) e indireto sem esse passo (prova local válida); direto conhecido maior que
  a janela. Mutações no adaptador real: ignorar o indireto/passar grade 1 e usar dimensões fixas no lugar das do dispatch,
  cada uma derruba caso por asserção, controle 0. Pode compartilhar a extração com 7.9-B4; não precisa de outro harness.
  Este [B] é do desenho novo, não reabre o mecanismo aceito nem a entrega das janelas.
- **[D] 7.9-D14: a origem arquivada não está autenticada pelo SHA declarado.** `reference/README.md` registra que os
  arquivos foram baixados pelo branch e não conferidos por hash. O texto é útil para estudar a ideia, mas não prova que
  `StoreExtentAnalysis` seja o conteúdo de `d2eaae4`/PR #816. Alternativa: antes do porte, conferir os arquivos com a origem
  fixada pelo SHA completo e registrar a conferência; enquanto isso, citar como snapshot não verificado. A prova própria
  é revisada por seus requisitos, não pela autoridade do fork.
- **[D] 7.9-D15: reforçar as bordas aritméticas e a composição no oráculo.** `StorageOffset` usa módulo 2^32, e o rascunho
  só explicita força bruta em blocos/grades pequenos. Alternativa: além desses casos, variar a palavra baixa do ponteiro
  perto de `UINT32_MAX`, o prefixo de alinhamento, somas/produtos perto dos limites, deslocamentos 0/31 e inválidos,
  subtrações com intermediário negativo e fim final válido, e coeficiente do ponteiro diferente de um. Comparar com o
  offset U32 efetivo mais a largura, não só com a fórmula matemática usada para montar o IR. Cobrir também `JoinStorageInfo`
  com lido+escrito nos dois sentidos, escrito+escrito e desconhecido: o plano nomeia o `Merge` puro, mas o join precisa
  preservar o envenenamento e não deixar um descritor só lido apagar a prova do escrito. São pontos de atenção da
  implementação; não identifiquei contraexemplo à regra afim exata proposta.
- **[D] 7.9-D16: explicitar a compatibilidade do chamador OpenGL.** `gl_compute_pipeline.cpp`,
  `ComputePipeline::Configure`, chama a mesma API de quatro argumentos de `BufferCache<P>::BindComputeStorageBuffer`.
  O rascunho só cita a passagem de `write_extent` pelo Vulkan. Alternativa: declarar que OpenGL continua sem prova por
  argumento opcional desconhecido, ou propagar também ali; a primeira forma preserva o escopo e o comportamento atual.
  Conferir o chamador ao mudar a assinatura compartilhada.
- **[D] 7.9-D17: o diagnóstico precisa permitir localizar o programa quente que não teve prova.** O item 5 promete uma
  linha limitada por programa; sem hash e identificação do descritor, um motivo como `Phi` não permite ligar o resultado
  ao dump do FE nem decidir o segundo passo. Alternativa: incluir identidade estável do programa e `(cbuf_index,
  cbuf_offset)`, distinguir falha estática de resolução desconhecida por indireto/estouro, e manter os totais de bindings
  sob BackStats mesmo quando o limitador suprimir a linha. Hipótese: os primeiros programas traduzidos podem consumir o
  limite antes dos dispatches quentes; a rodada deve continuar interpretável nesse caso.
- **Fora do diff:** nada novo. O binding antigo com cbuf desabilitado de 7.9.21 permanece com o planejador; não foi
  reclassificado nesta revisão. Nenhuma proposta de código de produção foi aplicada.

**Rodou:** só leitura do rascunho, contexto, referência e consumidores reais; conferência dos caminhos de tradução,
cache em disco, alinhamento, resolução e marca; `git diff --check` dos documentos. Contraexemplos acima são deduções,
não medições nem execuções de mutantes.
**Não rodou:** harnesses, mutações, sanitizers, `msvc-check`, build MSVC, jogo e A/B: é desenho sem implementação;
nenhum teste anterior foi repetido. A implementação deverá executar a validação de 7.9.23 com o acréscimo de 7.9-B5.
Próximos ids: 7.9-B6 e 7.9-D18.

#### 7.9.25 Relato: a ligação da janela com marcar e sincronizar ganha teste, 7.9-B4 (codador, 2026-11-10; `ec5e32a..30e493f`)

Sobre `d2bcf66` (o prompt) e rebaseado em `ec5e32a`. Classe localizada. O número é 7.9.25 porque 7.9.22 a 7.9.24 já estavam
tomados no `dev` quando a entrega saiu (o prompt dizia 7.9.22).

- **Feito:** a decisão que os dois `BindHost*StorageBuffers` repartiam virou a função pura `PlanNativeStorageUse` em
  `storage_buffer_size.h`, ao lado de `FarSyncRecord`. Recebe `size`, `mark_size`, `sync_size`, o offset do binding no
  buffer, o `frame_tick` e o `FarSyncRecord` do buffer; devolve `NativeStorageUse` (`mark`, `used`, `sync_now`,
  `sync_rest_size`). `BufferCache::SynchronizeStorageBinding` chama a função, pede `SynchronizeBuffer(sync_now)` e, se
  `sync_rest_size != 0`, `SynchronizeBuffer(device_addr + sync_now, sync_rest_size)` mais o contador `native_ssbo_far_syncs`;
  devolve o plano, e os dois `BindHost*` usam `use.used` em `MarkUsage` e `use.mark` em `MarkWrittenBuffer`. Mesmos valores
  de antes (`mark_size == 0` e `sync_size == 0` dão o tamanho todo, `min` com `size`); a única diferença de ordem é que o
  `Claim` agora é feito antes do primeiro `SynchronizeBuffer`, que não toca o `FarSyncRecord`. Não mudou comportamento da
  janela, padrões, chaves nem `BindMultiRangeStorage`.
- **Testes novos (dois níveis):** (1) caso `Native storage use plans the window now and the rest once per frame, and marks
  only the mark window` em `native_shader.cpp` (`[storage-ranges]`): janela agora e resto no primeiro uso; resto não repetido
  no mesmo `frame_tick` e repetido no seguinte; dois bindings no mesmo buffer com restos cruzados (união), disjuntos
  (substitui) e com o resto dentro da janela do outro (não coberto); registro novo sincroniza de novo; `sync_size == 0` e
  `mark_size == 0` dão o tamanho todo sem `Claim`; marca igual à janela e `MarkUsage` com o tamanho ligado; binding vazio
  e janela maior que o binding. (2) Caso `Storage binding synchronizes its window now and the rest once per frame per
  buffer` em `tools/storage-cache-harness/cases.cpp`, que roda o `SynchronizeStorageBinding` **real** (extraído por
  `extract.py`, com `SynchronizeBuffer` falso que registra as faixas e `frame_tick` no fake do cache) e confere as faixas e o
  contador.
- **Contagens:** `ir_suite.sh '[storage-ranges]'`: 8 casos / 224 asserções, passa (antes da entrega: 7 casos / 184).
  `storage-cache-harness/run.sh`: 12 execuções, 8 casos / 182–183 asserções, passam. Mutações:
  `storage_caps_mutants.py` **33 de 33** derrubadas por asserção (21 antigas e 12 novas `use-*`), controle 0 de 8;
  `storage-cache-harness/mutants.py` **42 de 42** (35 antigas e 7 novas `sync-*`; 3 no modo sem estatísticas, 39 no com estatísticas), controle 0 de 8.
- **As cinco mutações pedidas:** "marcar o tamanho ligado" = `use-mark-is-bound-size`; "sincronizar o resto a cada uso" =
  `use-rest-every-use` e `sync-rest-every-use`; "nunca sincronizar o resto" = `use-rest-never` e `sync-rest-never-asked`;
  "`MarkUsage` encolher junto" = `use-usage-shrinks-with-sync-window`; "`MarkUsage` com a marca" = `use-usage-with-mark`.
  Nenhuma sobreviveu.
- **Uma mutação minha sobreviveu na primeira rodada:** `use-rest-claims-from-start` (reivindicar `[offset, offset + size)` em
  vez do resto) passava, porque nenhum caso tinha o resto de um segundo binding dentro da janela do primeiro. Reforcei o
  **teste** (não a mutação) com esse caso e a mutação passou a cair. As quatro mutações seguintes do arquivo não tinham
  rodado nessa primeira rodada (o executor para na primeira sobrevivente); rodaram todas na segunda.
- **msvc-check:** `sh tools/msvc-check/run.sh d2bcf66 --all-lines -- vk_buffer_cache.cpp vk_rasterizer.cpp`: 2 verificados,
  0 achados (precisou `libx11-dev` e `libav*-dev`). Para o harness, o fmt 10.2.1 do `ir_suite.sh`.
- **Não coberto, dito:** a fiação dentro de `BindHostGraphicsStorageBuffers` e `BindHostComputeStorageBuffers` (que os dois
  usem `use.used` e `use.mark`, e o `needs_sync` do compute) continua sem teste: nenhum harness compila esses métodos. O que
  ficou coberto é a decisão (função pura) e a costura de sincronização (método real). Uma troca de `use.mark` por `size` num
  dos dois `BindHost*` sobrevive; é a parte do [B] que o fechamento pedia como "forma que um harness compile" e que não cabe
  sem extrair os `BindHost*` (lacuna para o planejador decidir, não decidi).
- **Não compilou na nuvem:** `buffer_cache.h` (templates, só pela análise de sintaxe do `vk_buffer_cache.cpp` e
  `vk_rasterizer.cpp`) e o resto do build; a primeira compilação real é a do usuário. Só o Windows confirma o efeito no jogo
  (nada muda: mesma decisão).

#### 7.9.26 Desenho fechado do alcance escrito provado (planejador, 2026-11-10; sobre `ada0dbd`)

Substitui o rascunho 7.9.23 e responde ao parecer 7.9.24. **O codador lê só esta seção** (e os arquivos de
`docs/reference/lichii-nx2-d2eaae4/` como estudo). 7.9-B5 aceito como o parecer pede; o fechamento não traz mecanismo,
dono, thread nem escopo que o revisor não tenha visto, então segue ao codador sem delta (`AGENTS.md` 2). Classe contrato.
**Só depois de 7.9.27 e de M6 no `dev`** (mexem nos mesmos arquivos).

- **Problema (verificado em `buffer_cache.h`, `NativeStorageBinding`):** a marca de um binding nativo escrito é a janela
  `W` (8 MiB), um palpite nos dois sentidos: marca demais quando o programa grava pouco (hipótese para o FE) e de menos
  quando grava além de `W` (o `bd700` grava 15,8 MiB; aí vale o relaxamento de 7.9.22). Falta ao cache saber até onde
  aquele programa grava naquele dispatch.
- **Mecanismo:**
  1. **Cabeçalho puro novo** `shader_recompiler/storage_write_extent.h`: `StorageWriteExtent` (`bounded`, `const_end`,
     passos por componente de `gl_LocalInvocationID` e de `gl_WorkGroupID`), o motivo (`enum`, item 5), `Resolve` (bloco
     e, se houver, grade; devolve bytes a partir do ponteiro ou "desconhecido") e `Merge` (máximo por componente; um
     desconhecido torna tudo desconhecido). Toda soma e todo produto são conferidos **antes** de operar; estouro,
     dimensão zero do bloco ou da grade e passo de grupo sem grade dão "desconhecido".
  2. **Prova em `GlobalMemoryToStorageBufferPass`, antes do `Replace`**, sem criar nem mudar instrução. Para cada store
     ou atômico de `to_replace`, o endereço baixo (`TrackLowAddress`, com o imediato do `IAdd64`) tem de ser
     `palavra do ponteiro + c + Σ passo·id`:
     - folhas: imediato `U32`; a palavra de cbuf **daquele** descritor, com coeficiente exatamente um;
       `CompositeExtractU32x3` de `LocalInvocationId` ou de `WorkgroupId` com índice imediato;
     - operações: `IAdd32`; `ISub32` de constante; `IMul32` por constante não negativa; `ShiftLeftLogical32` por
       imediato menor que 32. São aritmética exata módulo 2^32, a mesma do offset que `StorageOffset` emite;
     - limites: constante final (com o imediato) não negativa; fim (mais a largura do store) e cada passo em 32 bits;
       profundidade limitada; ciclo é desconhecido; qualquer outro opcode é desconhecido.
  3. **Quando um descritor pode ter prova:** programa nativo (`env.HasNativeRegisterCopies()`), estágio de compute, e
     **nenhuma escrita global do programa fora de `to_replace`**. Contam as três saídas de `CollectStorageBuffers`: falha
     de `TrackLowAddress`, falha de `Track` e vários candidatos (verificado pelo revisor em `spirv_emit_context.cpp`,
     ramo `native_global_bounds`: a escrita que fica global vai em execução para qualquer descritor). Um store sem
     prova envenena o descritor inteiro; nunca é pulado.
  4. **Descritor:** `StorageBufferDescriptor` (`shader_info.h`) ganha `write_extent`, o motivo e um detalhe `u32` (o
     opcode do primeiro nó sem prova, ou zero). `JoinStorageInfo`: escrito com escrito faz `Merge`; escrito com só
     lido, nos dois sentidos, **preserva** a prova do escrito; desconhecido envenena.
  5. **Nada em silêncio.** Motivos: `Proven`, `NotWritten`, `NotNativeCompute`, `GlobalWriteLeft`, `NotAffine` (com o
     opcode), `NegativeStart`, `OutOfRange`, `TooDeep`. Na tradução, `PipelineCache::CreateComputePipeline`
     (`vk_pipeline_cache.cpp`, onde existe `key.unique_hash`) emite, para cada programa nativo com descritor escrito
     sem prova, uma linha `LOG_INFO` com o hash do programa, `(cbuf_index, cbuf_offset)`, o motivo e o detalhe, mais os
     totais do processo (provados e sem prova). Limitador em função pura no molde de `ShouldLogNativeStorageClip`
     (`storage_buffer_size.h`), com orçamento inicial que não se esgote antes dos programas quentes (512 linhas, depois
     uma a cada 1024); não uma quinta cópia inline do padrão (`ocarina-plan.md` O0.19.5).
  6. **Cache.** `BindComputeStorageBuffer` ganha um parâmetro `const Shader::StorageWriteExtent&` com padrão
     "desconhecido". `vk_compute_pipeline.cpp` passa `desc.write_extent`; **`gl_compute_pipeline.cpp` não muda** e
     continua sem prova (declarado; conferir que compila). Um método do cache, o **adaptador**, lê `block_dim_*` do
     `launch_description`, lê `grid_dim_*` só se `GetIndirectComputeAddress()` for vazio, chama `Resolve` e entrega o
     resultado a `StorageBufferBinding` → `NativeStorageBinding`. Lá, uma função pura nova em `storage_buffer_size.h`
     decide a marca: com alcance resolvido, `min(tamanho ligado, prefixo + alcance)`; senão a janela, como hoje.
     `sync_size`, o tamanho ligado e `MarkUsage` não mudam. A resolução roda a cada `ComputePipeline::Configure`,
     nunca guardada da tradução.
  7. **Braço do A/B:** chave de experimento `EDEN_NATIVE_SSBO_MARK_EXTENT=0` (ignora a prova; a marca volta à janela),
     lida em `ReadNativeStorageCaps`, com valor inválido lançando como as outras, em `kObservedNames` e em
     `env-switches.md`, e na linha `[NativeStorage] windows`. **Destino:** apagada depois do A/B. Não é política da L4:
     marcar pelo limite provado é o comportamento exato, não uma escolha duradoura.
  8. **Contadores sob `BackStats::Enabled()`**, na linha `Native storage windows`, por segundo: bindings escritos de
     compute nativo com marca provada; sem prova estática; com prova e resolução desconhecida (indireto, estouro,
     dimensão zero); e os MiB marcados por prova. Valem mesmo quando o limitador do item 5 suprime a linha.
- **Efeito na exceção de 7.9.22:** no binding com prova resolvida o relaxamento da janela de marca acaba. Sem prova ou
  sem resolução, a janela continua. O lado lido não muda.
- **Dono, thread e lifetime:** a prova vive na tradução e vai por valor no `Info`; a resolução roda na thread dona do
  cache, com o QMD do dispatch em curso; nenhum estado guardado entre dispatches.
- **Não muda:** o IR e o SPIR-V emitidos; programas NVN e estágios gráficos (ficam na janela, motivo
  `NotNativeCompute`); OpenGL; o tamanho ligado e a sincronização; `BindMultiRangeStorage`; W1 e P0; `CACHE_VERSION`
  (verificado pelo revisor: `LoadDiskResources` e `CreateComputePipeline` chamam `TranslateProgram`; nenhum vetor de
  descritores é lido do disco).
- **Fica fora, para um segundo passo só com evidência:** operações inexatas (`BitwiseAnd/Or/Xor`, `UMin/UMax`,
  `SelectU32`, `Phi`, `BitField*`, deslocamento à direita) e o guarda de 2^16 das multiplicações em metades. Os motivos
  do item 5 dizem, na rodada, se os programas quentes do FE precisam delas; que caibam no subconjunto exato é hipótese.
- **Testes:**
  - `[storage-write-extent]`, cabeçalho puro: `Resolve` (dimensão zero; indireto com e sem passo de grupo; estouro em
    soma e em produto) e `Merge`;
  - `[store-extent]`, pelo passe real (`ir_suite.sh`): ponteiro mais imediato; `local.x × passo`; `WorkgroupId`;
    deslocamentos 0 e 31; dois stores (máximo); atômico de 64 bits; subtração com intermediário negativo e fim válido;
    desconhecidos, cada um com o motivo certo: início negativo, coeficiente do ponteiro 0 e 2, `LoadGlobal`, outra
    palavra de cbuf, `Phi` de laço, deslocamento 32, programa NVN, estágio gráfico, e **cada uma das três saídas de
    escrita global** tornando todos os descritores desconhecidos; `JoinStorageInfo` nos quatro pares (7.9-D15);
  - **oráculo de força bruta:** para cada forma afim, com a palavra baixa do ponteiro variada inclusive perto de
    `UINT32_MAX`, prefixos de alinhamento diferentes e blocos e grades pequenos, o teste calcula para toda invocação o
    **offset U32 efetivo** (a conta módulo 2^32 de `StorageOffset`) mais a largura e exige que todo fim dentro do
    tamanho ligado seja menor ou igual à marca que a função pura dá para o `Resolve` daquele dispatch; nas formas sem
    volta, igual;
  - **adaptador real no `storage-cache-harness` (fecha 7.9-B5):** o método de produção que lê bloco, grade e o modo
    indireto é extraído e roda com motor e memória falsos que só guardam dados, **sem redeclarar a decisão**, até o
    `mark_size` do `Binding`. Casos: mesmo programa e ponteiro em dois dispatches com blocos e grades diferentes;
    indireto com passo de grupo (cai na janela, contado como resolução desconhecida); indireto sem passo de grupo
    (prova local vale); direto com alcance maior que a janela; chave em `0`;
  - `[storage-ranges]`: a função da marca (menor que `W`; entre `W` e o ligado; maior que o ligado; sem prova;
    ponteiro desalinhado);
  - **mutações, cada uma por asserção, controle 0.** No adaptador real: ignorar o indireto ou passar grade 1; dimensões
    fixas no lugar das do dispatch. Na prova: fim sem a largura; store sem prova pulado; cada saída de escrita global
    ignorada; início negativo aceito; ciclo como zero; outra palavra de cbuf aceita; coeficiente 2 aceito. No
    cabeçalho: passo de grupo ignorado; `Merge` com mínimo; conferência de estouro removida. No join: só lido apaga a
    prova. Na marca: sem o prefixo; sem o `min`; chave em `0` ignorada.
- **Medidas e validação:** os harnesses acima, `policy-harness/run.sh`, `msvc-check` com
  `--all-lines -- vk_buffer_cache.cpp vk_compute_pipeline.cpp vk_pipeline_cache.cpp gl_compute_pipeline.cpp` (o último
  pode sair `not checked`: listar). **Windows, um build:** FE na praça, `base`: linhas de tradução e contadores; FPS e
  `busy` por draw sem chave contra `EDEN_NATIVE_SSBO_MARK_EXTENT=0`, alternados se decidir. Ocarina: vídeo e título
  inteiros; com prova no `bd700`, a marca dele passa de 8 para ~15,8 MiB. Custo com tudo igual (5.10): uma resolução
  (até seis multiplicações conferidas) por descritor escrito por dispatch nativo; a prova, uma vez por tradução.
- **Deixas do revisor:** 7.9-D14 incorporada: commit e arquivo citam a origem como "ideia de `zortos293/Lichii`
  PR #816, snapshot não conferido por hash em `docs/reference/`"; a prova vale pelos requisitos daqui, não pela
  autoridade do fork (a conferência por SHA não foi feita: a sessão do planejador não lê repositórios fora do escopo).
  7.9-D15 incorporada (bordas, oráculo pelo offset U32 efetivo, `JoinStorageInfo`; conferência antes de operar).
  7.9-D16 incorporada (OpenGL sem prova por parâmetro com padrão; verificado: `gl_compute_pipeline.cpp` usa a mesma
  API). 7.9-D17 incorporada (hash do programa e descritor na linha, motivo estático separado da resolução
  desconhecida, totais sob `BackStats`; verificado que o hash só existe em `CreateComputePipeline`, por isso a linha
  sai de lá e o motivo viaja no descritor).
- **Pare se:** o alinhamento de `StorageOffset` e o de `NativeStorageBinding` puderem divergir; a prova pedir mudar o
  IR ou o `Track`; a resolução pedir estado entre dispatches; o adaptador só couber no harness com a decisão
  redeclarada num falso; `operator<=>` ou algum hash de `StorageBufferDescriptor` for usado como chave em algum lugar
  (os campos novos mudariam a identidade).

#### 7.9.27 Pedido de complemento de 7.9-B4: a marca e o uso entram no método testado (planejador, 2026-11-10; sobre `ada0dbd`)

Conferência do relato 7.9.25 (leitura do diff `ec5e32a..30e493f`; contagens do relato, não repetidas): `PlanNativeStorageUse`
e o `SynchronizeStorageBinding` extraído cumprem os casos pedidos em 7.9.21, sem mudar valor. **Falta uma das mutações que
7.9-B4 lista como obrigatórias:** "`mark` → `size` num dos dois `BindHost*`" ainda sobrevive, como o próprio relato diz,
porque `buffer.MarkUsage(offset, use.used)` e `MarkWrittenBuffer(..., use.mark[, true])` ficaram nos dois `BindHost*`, que
nenhum harness compila. Correção incompleta, sem divergência: volta ao codador como delta, antes de ir ao revisor
(`AGENTS.md` 2). Classe localizada.

- **Pedido:** o método extraído passa a fazer também as duas chamadas, na ordem de hoje (sincroniza, `MarkUsage`,
  `MarkWrittenBuffer`), recebendo `is_written` e `needs_sync`; cada `BindHost*` fica com uma chamada a ele e o
  `runtime.Bind*StorageBuffer` com `size`. Nome à escolha (o atual deixa de descrever o que faz). No harness,
  `MarkUsage` e `MarkWrittenBuffer` falsos que só registram.
- **Casos:** escrito com marca menor que o ligado (marca registrada igual à janela, uso igual ao ligado); não escrito
  (nenhuma marca); `needs_sync` repassado; `mark_size == 0` (marca o tamanho todo).
- **Mutações, por asserção, controle 0:** marcar o tamanho ligado; `MarkUsage` com a marca; marcar sem `is_written`;
  `needs_sync` fixo.
- **Resíduo aceito, a declarar no relato:** que cada `BindHost*` chame o método, com o literal de `needs_sync` certo
  (`true` só no compute), e ligue `size`. Fechar isso pede extrair os `BindHost*` inteiros; fica para o revisor julgar
  no delta.
- **Não muda:** nenhum valor, nenhuma ordem de efeito, `BindMultiRangeStorage`.
- **Verificação:** `ir_suite.sh '[storage-ranges]'`, `storage-cache-harness` (`run.sh` e `mutants.py`),
  `storage_caps_mutants.py`, `msvc-check` com `--all-lines -- vk_buffer_cache.cpp vk_rasterizer.cpp`. Relato como
  7.9.28, linha no `validation-log.md`.
- **Pare se:** o falso precisar redeclarar a decisão; ou a ordem das três chamadas tiver de mudar.

#### 7.9.28 Relato: a marca e o uso entram no método testado, complemento de 7.9-B4 (codador, 2026-11-10; `314a7d3..99d241c`)

- **O que mudou:** `BufferCache::SynchronizeStorageBinding` virou `SynchronizeAndMarkStorageBinding(buffer, binding, is_written,
  needs_sync)`. Depois das sincronizações faz `buffer.MarkUsage(buffer.Offset(binding.device_addr), use.used)` e, se
  `is_written`, `MarkWrittenBuffer(binding.buffer_id, binding.device_addr, use.mark, needs_sync)`: a ordem de hoje (sincroniza,
  uso, marca). Cada `BindHost*StorageBuffers` chama o método (gráfico `needs_sync = false`, compute `true`) e liga `size` no
  `runtime.Bind*StorageBuffer`. Nenhum valor nem ordem mudou; `BindMultiRangeStorage` intocado. Devolve o `NativeStorageUse`,
  que os casos de 7.9.25 já usavam.
- **Harness:** o `extract.py` extrai o método com o novo nome; `fakes.h` ganhou `MarkWrittenBuffer` falso e `Buffer::MarkUsage`
  que só registram, mais `call_order` (`S`, `U`, `M`). Os casos de 7.9.25 passam a chamar com `false, false`. Caso novo
  "Storage binding records its use and its write mark after the synchronization": escrito com marca menor que o ligado
  (marca registrada igual à janela, uso igual ao ligado, ordem `S S U M`); não escrito (uso, nenhuma marca); `needs_sync`
  repassado; `mark_size == 0` marca o tamanho todo. O falso não redeclara a decisão (a decisão segue sendo `PlanNativeStorageUse`).
- **Mutações novas (`mutants.py`), cada uma derrubada por asserção:** `mark-is-bound-size`, `usage-is-mark`,
  `mark-without-is-written`, `needs-sync-fixed`. Todas derrubam 1 de 9 casos.
- **Medido (eu, uma rodada):** `storage-cache-harness/run.sh`: `opt` e `asan`, stats off e on, sementes 1, 11 e 12, 12
  execuções, 9 casos, 196 asserções (stats off) e 197 (on), todas passaram. `mutants.py` completo: 3 de 3 (stats off) e 43
  de 43 (stats on: 41 + 1 + 1) derrubadas por asserção; controle 0 de 9 (sem mutação). `ir_suite.sh '[storage-ranges]'`: 8 casos, 224 asserções.
  `storage_caps_mutants.py`: 33 aplicadas e derrubadas, controle 0 de 8. `msvc-check 314a7d3 --all-lines` sobre
  `buffer_cache.h`, `vk_buffer_cache.cpp` e `vk_rasterizer.cpp`: 3 verificados, 0 achados (com as bibliotecas ffmpeg e X11
  instaladas; sem elas o `vk_rasterizer.cpp` fica `not checked`).
- **Resíduo aceito (declarado em 7.9.27):** que cada `BindHost*` chame o método com o literal de `needs_sync` certo (`true` só
  no compute) e ligue `size`. Fechar isso pede extrair os `BindHost*` inteiros; fica para o revisor julgar no delta.
- **Não compilou na nuvem:** `buffer_cache.h` como template do emulador (o harness compila o método extraído, não o `BufferCache`
  real); o build do usuário é a primeira compilação com o `Buffer` do Vulkan. **Só o Windows confirma:** o build.

#### 7.9.29 Parecer do delta de 7.9-B4 e do diff de M6 sobre `5ac98fa` (revisor, 2026-11-10)

**Veredito:** aprovado. [B] abertos nesta peça: nenhum. **7.9-B4 fechado; M6 aprovado; M1-D1 atendida.** Classe localizada.
Faixas do pedido: `d2bcf66..30e493f` (implementação efetiva `ec5e32a..30e493f`, rebase declarado em 7.9.25),
`314a7d3..99d241c` (complemento de 7.9-B4) e `62ce93b..90d5cbc` (M6). Fechamentos: 7.9.21 e 7.9.27;
pedido/relato de M6 em `history/mechanical-lot-2026-11-10.md`. Não reabre a revisão das janelas nem a exceção de 7.9.22.

**7.9-B4 (verificado por leitura):**

- `storage_buffer_size.h`, `PlanNativeStorageUse`, concentra a decisão real: `mark_size == 0` e `sync_size == 0`
  significam tamanho todo; as demais janelas são limitadas por `size`; `used` permanece `size`. O resto chama
  `FarSyncRecord::Claim` com `frame_tick` e offsets relativos ao buffer, começando depois de `sync_now`.
  O registro continua por buffer; restos contidos não repetem, cruzados são unidos e disjuntos substituem o registro.
- `buffer_cache.h`, `SynchronizeAndMarkStorageBinding`, executa o plano: sincroniza a janela e o resto solicitado,
  registra `MarkUsage` com `use.used`, depois marca `use.mark` apenas se `is_written`, passando `needs_sync`.
  `tools/storage-cache-harness/extract.py`, `generate`, extrai esse corpo de produção; `fakes.h` só fornece os dados
  e registra as chamadas/argumentos. A decisão não foi copiada para o falso. A declaração compartilhada em
  `buffer_cache_base.h` acompanha o nome e os parâmetros novos.
- `tools/storage-cache-harness/cases.cpp`, casos `Storage binding synchronizes its window now and the rest once per
  frame per buffer` e `Storage binding records its use and its write mark after the synchronization`, conferem faixas,
  quadro seguinte, buffer novo, ausência de resto, marca menor que o ligado, marca zero, condição de escrita, passagem
  de `needs_sync` e ordem `S S U M` (sem escrita, `S S U`). `native_shader.cpp`, caso
  `Native storage use plans the window now and the rest once per frame, and marks only the mark window`, cobre também
  restos cruzados/disjuntos e as janelas independentes pelo helper real.
- `tools/storage-cache-harness/mutants.py`, `GROUPS`, altera os corpos extraídos: não pedir o resto, pedi-lo em todo uso,
  sincronizar desde o endereço errado, usar o tamanho ligado na janela, compartilhar o registro entre buffers,
  marcar `use.used`, usar a marca no `MarkUsage`, ignorar `is_written` e fixar `needs_sync`. As mutações de
  `storage_caps_mutants.py` alteram o helper de produção. Assim, as partes que faltavam em 7.9.21 estão nos alvos
  compilados, e não apenas em campos devolvidos que o cache poderia ignorar.
- **Resíduo de 7.9.27/28 aceito por leitura:** os dois `BindHost*StorageBuffers` inteiros continuam fora do harness.
  Conferi em `buffer_cache.h`: o gráfico chama `SynchronizeAndMarkStorageBinding(buffer, binding, is_written, false)`;
  compute chama com `true`; ambos conservam `size = binding.size` nos dois ramos de `runtime.Bind*StorageBuffer`.
  Não resta uma conta independente de marca ou de uso nesses chamadores. A sequência de efeitos permanece sincronizar
  → uso → marca → binding; `BindMultiRangeStorage` preserva seu caminho anterior. A alteração interna de calcular
  `Claim` no plano antes da primeira sincronização não acrescenta espera nem muda o produtor: `SynchronizeBuffer` faz
  uploads, sem consumir/alterar `far_sync` nem avançar `frame_tick`. Não identifiquei mudança de dono ou lifetime.
  Este aceite não declara cobertura automática dos literais dos chamadores; o diff deles continua sendo a evidência.

**M6 (verificado por leitura):**

- `buffer_cache.h`, `SynchronizeAndMarkStorageBinding`, conta pulada somente no ramo sem `sync_rest_size`, com resto
  existente (`use.sync_now != binding.size`) e `BackStats::Enabled()`: uma ocorrência e `binding.size - use.sync_now`
  bytes. Não conta a primeira sincronização do resto, janela que cobre tudo ou `sync_size == 0`. `PlanNativeStorageUse`
  e as chamadas de sincronizar/usar/marcar não mudam em M6; nenhum campo novo de estado no `Buffer` ou no `Binding`.
- `back_thread_stats.h`, `Shared`, ganha os dois atômicos; `back_thread_stats.cpp`, `Report`, usa `Take` nos dois,
  apresenta ocorrências/s e MiB/s, explica o ligado e não marcado como a diferença para `written`, e descreve a guarda
  de várias faixas com `expected 0`. O comentário de `BindMultiRangeStorage` e o do contador abandonam a hipótese
  retirada de que ponteiros vizinhos formariam várias faixas. Fora das estatísticas, não há nova atualização de contador;
  permanece a verificação de habilitação do ramo diagnóstico.
- `extract.py`, `generate`, inclui a própria instrução `LOG_INFO` de janelas em `ReportWindows`, sem redefinir formato
  nem argumentos. `cases.cpp` confere valores formatados, texto da guarda e zeragem dos dois contadores. O caso da
  sincronização usa também 16 MiB com janela de 4 MiB: os 12 MiB pulados distinguem o resto da janela, resolvendo a
  sobrevivente declarada em M6.1. As nove mutações novas atingem o método/relatório reais extraídos; o gate removido
  roda com stats off, e as mutações de valores com stats on. Não há afirmação de runner completo verde após a correção:
  o relato e o registro distinguem a execução interrompida e os nomes executados depois.

**Mecânica de M1-D1 (verificado):** `5ac98fa` retira o `.pyc` versionado, acrescenta `__pycache__/` e `*.pyc` ao
`.gitignore` e inclui em M1.1 a correção datada do relato. `git ls-files` não retorna bytecode. A linha histórica antiga
foi preservada; o registro deste parecer documenta a conclusão da limpeza. Sem alteração de lógica dos harnesses.

- **[D] M6-D1: a mutação de troca não é a descrita no pedido/relato.** `tools/storage-cache-harness/mutants.py`,
  `GROUPS`, entrada `skipped-counters-swapped`, troca
  `native_ssbo_skipped_syncs` por `native_ssbo_far_syncs`; não troca `native_ssbo_skipped_syncs` com
  `native_ssbo_skipped_bytes`, os dois contadores novos de M6. O pedido dizia "uma mutação que os troque" e M6.1 diz
  "os dois contadores trocados". É divergência de fidelidade da evidência (verificada no diff), não defeito dos
  contadores: o caso real exige separadamente uma ocorrência e 8 MiB, depois mais 12 MiB; por dedução, trocar os dois
  valores também violaria essas asserções. As mutações de omitir cada contador e errar os bytes já foram derrubadas.
  A divergência não mascara a falha dos contadores no caso existente, por isso não é [B]. Alternativa: nomear a mutação atual como troca de
  categoria, acrescentar a troca literal dos dois contadores novos, executá-la por asserção e corrigir o relato e o
  registro por acréscimo. A troca literal não foi executada nesta revisão.
- Próximos ids do 7.9 preservados: 7.9-B6 e 7.9-D18; próximo do M6: M6-D2.
- **Fora do diff:** nada novo. O alcance escrito provado (7.9.26) e o binding com cbuf desabilitado seguem nos itens
  próprios. O comentário antigo de "at most one frame late" no método não amplia a garantia: vale a precisão já
  registrada em 7.9.22 (até a apresentação; sem apresentação, sem limite de tempo).

**Rodou:** só leitura dos diffs, pedidos, relatos e caminhos vizinhos; conferência estática dos alvos de extração,
dos chamadores e do inventário de mutações; `git diff --check` dos documentos. Nenhum harness ou mutante executado.
**Contagens conferidas, não repetidas:** 7.9.25: oito casos / 224 asserções de `[storage-ranges]`, 33 mutações puras,
controle 0 de 8; cache em 12 execuções, oito casos / 182–183 asserções, 42 mutações, controle 0 de 8.
7.9.28: nove casos / 196–197 asserções em 12 execuções; mutações 3 stats off + 43 stats on, controle 0 de 9;
`[storage-ranges]` e suas mutações continuam 8 / 224 e 33. M6: dez casos / 214–215 asserções em 12 execuções;
nove novas mutações derrubadas por asserção e controle 0 de 10, com correção da sobrevivente e execução nominal da
cauda declaradas. Inventário estático: 42 mutações em `30e493f`, 46 em `99d241c`, 55 em `90d5cbc` (4 off + 51 on).
`msvc-check` relatado: 7.9.25 dois verificados / 0 achados; complemento três / 0; M6 três / 0, mais `--all-lines` nos
dois arquivos indicado em M6.1, 0 achados. Contagens e limites batem com as três linhas de 2026-11-10 do registro.
**Não rodou:** harnesses, mutações, sanitizers e `msvc-check` já relatados (sem inconsistência que justifique repetição);
runner completo de M6 após o ajuste do caso (a cobertura da cauda foi relatada por nome); build MSVC do cache real e
linha de janelas num log real (Windows). As janelas ainda exigem a rodada de jogo/A/B de `handoff-planner.md` 3;
fechar 7.9-B4 não valida o padrão de 8 MiB nem autoriza sozinho avançar o `main`.

#### 7.9.30 Rodada do Windows das janelas: FE na meta, Ocarina na cena 3D (planejador, 2026-11-10; build `90c3bae`; zip `vibeden-logs-20261110-084225`)

Quatro partidas do `dev` `90c3bae` (`Release`, `EDEN_BACK_THREAD_STATS=1`, `gpu_accuracy=Low`), **uma por braço**; ruído
não medido. `base` é o `dev` sem chave (janelas de 8 MiB); `win0` tem as duas janelas em `0` (o 7.9.2 exato). Configuração
conferida nas linhas `[NativeStorage] windows` e `[Policy] observed` de cada log. O pai `c95aa82` não rodou hoje: a
referência é a de 7.9.18 (19,4–20,1 FPS, medida ontem). Método de `AGENTS.md` 7: descartado o primeiro relatório acima de
40 mil draws/s, usados os cinco seguintes; FPS das janelas de 5 s do `[FrameStats]` no mesmo trecho.

| FE na praça | draws/s (média dos 5) | `busy` por draw | `busy` | FPS por janela de 5 s |
| --- | --- | --- | --- | --- |
| `base` (`20261110-083807`) | 72.663 | 11,38 µs (10,96–11,86) | 81–84% | 19,8 · 18,8 · 19,5 · 19,4 · 20,0 |
| `win0` (`20261110-083643`) | 48.234, caindo de 52,7 para 44,4 mil | 11,43 µs, subindo de 9,93 para 12,90 | 52–57% | 17,3 · 16,4 · 14,2 · 12,7 · 11,5 · 12,1 |

- **FE (medido, uma partida por braço):** sem chave, 18,8 a 20,0 FPS, dentro da faixa do pai de ontem; com as janelas em
  `0`, a cena degrada até ~11,5–12, o número de 7.9.18. **O critério de 7.9.20 foi cumprido.** No braço `win0` a thread de
  trás fica ociosa quase metade do tempo com o mesmo custo por draw: o que limita ali não é ela (coerente com 7.9.14: o
  custo está nas escritas seguradas e no que sobe por draw; hipótese quanto ao lugar exato, não medido nesta rodada).
- **Quanto o relaxamento age no FE `base` (contadores do M6, primeiro log real):** ligado por bindings escritos
  ~138 GiB/s, marcado ~33 GiB/s; sincronizações do resto feitas ~115/s e **puladas ~51 mil/s** (~14 TiB/s de alcance não
  revarrido). Guarda das várias faixas: 0/s nos quatro logs, como 7.9.22 previa.
- **Ocarina (`20261110-084219` `base`, `20261110-084023` `win0`):** os dois braços passam do vídeo, do título e da carga
  e chegam à cena 3D (17 a 19 mil draws/s, 28–30 FPS); `native storage range clipped` zero nos dois; nenhuma linha de
  `nvoglv64`. O usuário relata "tudo nos conformes" até ali. A cena sai **lavada, quase branca** (imagem do usuário); os
  dois logs têm as mesmas recusas, nas mesmas quantidades, então a janela não é a causa (verificado nos logs; **o usuário confirmou em 2026-11-10 que a cena sai branca
  nos dois braços**). Logs em `docs/logs/2026-11-10-janelas-90c3bae/`. Análise em `ocarina-plan.md` O0.20.
- **Não rodou:** pai no mesmo dia; segunda partida por braço; Bananza e Pokopia; `tests.exe`; a medida de memória.
- **Defeito de diagnóstico visto (aberto, `handoff-planner.md` 6):** no FE, nos dois braços, a linha `Native storage
  bindings` diz "buffer downloads queued ... 4.382.336.584.391 MiB/s", ~2^64 bytes por relatório: um contador dando a
  volta. No Ocarina o campo é plausível (0 a 696 MiB/s). Número impossível num relatório é falha de `AGENTS.md` 5.1.
- **Decisão que a rodada pede ao usuário (7.9.22):** confirmar ou não 8 MiB como padrão de cada janela. O planejador
  recomenda confirmar as duas: é o único braço que cumpre a meta do FE, e o Ocarina não distingue os braços no log. A
  confirmação não dispensa repetir o A/B antes do `main`: duas partidas do FE, alternadas, do `dev` sem chave contra o
  pai `c95aa82` (`vibeden.ps1 pai -Commit c95aa82`), porque a referência do pai é de outro dia e cada braço só tem uma
  partida.
- **Consequências:** M5 liberado (`history/mechanical-lot-2026-11-10.md`); o plano B (tetos a 8 MiB) não é necessário.

#### 7.9.31 Relato: alcance escrito provado no IR e marca por ele no cache (codador, 2026-11-10; `4727400..559a45b`)

Implementa o desenho fechado 7.9.26. Classe contrato. Escrito e medido sobre `5a1e50a`; antes do push, rebase para
`4727400` (o `dev` tinha andado: docs, `vibeden.ps1` e a remoção de um `.pyc`, nenhum arquivo de código desta entrega; conflito
só em `env-switches.md` e nos docs do relato). As medidas abaixo são de antes do rebase e não foram repetidas depois dele. Nenhuma condição do "Pare se" apareceu (conferência
abaixo). Nada foi rodado em jogo: a nuvem não roda.

- **O que mudou, por commit:**

  | Commit | Efeito |
  | --- | --- |
  | `c636923` | `shader_recompiler/storage_write_extent.h` (novo, puro): `StorageWriteExtent`, `StorageWriteProof` (os oito motivos e `StorageWriteProofName`), `ResolveStorageWriteExtent`, `MergeStorageWriteExtent`. `StorageBufferDescriptor` ganha `write_extent`, `write_proof` e `write_proof_detail`, com padrão "não escrito, sem alcance". Nenhum comportamento muda |
  | `5fa8102` | `GlobalMemoryToStorageBufferPass`: `StoreExtentProver` e `ProveWriteExtents`, antes do `Replace`, só leitura do IR; as três saídas de `CollectStorageBuffers` anotam `global_write_left`; `JoinStorageInfo` junta as provas; `AddNVNStorageBuffers` dá o motivo `GlobalWriteLeft` ao descritor que marca escrito. O IR e o SPIR-V emitidos não mudam. Traz o `log_stub.cpp` do `ir_suite.sh` e o `store_extent_mutants.py` |
  | `31c1a79` | Cache: `BindComputeStorageBuffer` recebe o alcance (padrão "desconhecido"), o adaptador `ComputeStorageBufferBinding` resolve com o QMD e `PlanNativeStorageMark` decide a marca em `NativeStorageBinding`; chave `EDEN_NATIVE_SSBO_MARK_EXTENT`; contadores na linha `Native storage windows`; `vk_compute_pipeline.cpp` passa `desc.write_extent`; linha `[NativeStorage] no proven write extent` em `PipelineCache::CreateComputePipeline`. **Todos os testes da entrega estão aqui** (os dois commits anteriores compilam, sem teste próprio: separar o arquivo de testes pedia mexer na árvore com os executores de mutação rodando) |
  | `559a45b` | Só testes e lista de mutações, ajustados ao executor (abaixo) |

- **A prova (verificado no código desta entrega):** para cada store ou atômico de `to_replace`, `StoreExtentProver::Prove` avalia o
  endereço baixo de `TrackLowAddress` como múltiplos da palavra do ponteiro e dos IDs mais uma constante. Folhas: imediato
  `U32`; `GetCbufU32` do próprio descritor, ou o elemento 0 de um `GetCbufU32x2` dele (a forma em par que o `Track` nativo já
  aceita); `CompositeExtractU32x3` de `LocalInvocationId` ou `WorkgroupId` com índice imediato menor que 3. Operações:
  `IAdd32`; `ISub32` com subtraendo imediato; `IMul32` com um lado imediato de bit alto zero; `ShiftLeftLogical32` por imediato
  menor que 32. A constante anda em `u32`, com volta, como o offset emitido; os coeficientes nunca passam de 32 bits (a
  conferência vem antes da soma e do produto; passou, `OutOfRange`). No fim: coeficiente do ponteiro exatamente 1; início
  (constante mais o imediato do `IAdd64`, em `u32`) com o bit alto zero, senão `NegativeStart`; `const_end = início + largura`.
  **Por que o limite vale (argumento, conferido pelo oráculo):** o offset que `StorageOffset` emite é congruente, módulo 2^32,
  a `prefixo + constante + Σ passo·id`; com constante e passos não negativos essa soma sem volta é sempre maior ou igual ao
  offset `U32` real, e cresce com os IDs, então o valor nos maiores IDs limita todas as invocações.
- **Motivo e detalhe:** `write_proof_detail` é o opcode do primeiro nó recusado quando o motivo é `NotAffine`, e zero nos
  outros. `Phi` é o opcode 0 do IR: no `NotAffine` o zero quer dizer `Phi`; por isso a linha de log imprime o nome do opcode
  só para `NotAffine` e `none` para os demais.
- **Cache:** o adaptador só age em binding escrito de dispatch nativo. Sem prova: estado `Unproven`. Com prova: lê
  `block_dim_*`, lê `grid_dim_*` só sem `GetIndirectComputeAddress()`, chama `ResolveStorageWriteExtent` e passa
  `Resolved` com os bytes ou `Unresolved`. `PlanNativeStorageMark` dá `min(ligado, prefixo + alcance)` para `Resolved` com a
  chave ligada; nos outros casos a janela de marca de 7.9.19. `sync_size`, o tamanho ligado, `MarkUsage` e
  `BindMultiRangeStorage` não mudaram. Nada é guardado entre dispatches.
- **Conferência do "Pare se":**
  - *Alinhamento (verificado):* `StorageOffset` usa `host_info.min_ssbo_alignment`, que no Vulkan vem de
    `device.GetStorageBufferAlignment()` (`vk_pipeline_cache.cpp`, as duas inicializações de `host_info`);
    `NativeStorageBinding` usa `runtime.GetStorageBufferAlignment()`, o mesmo valor (`vk_buffer_cache.cpp`). A máscara do
    passe e o `AlignDown` do cache coincidem para potência de dois, que é o que o Vulkan garante. O OpenGL tem outra fonte dos
    dois lados e não recebe a prova.
  - *IR e `Track`:* não mudaram; a prova não cria nem altera instrução (caso "the instructions are replaced as before").
  - *Estado entre dispatches:* nenhum.
  - *Adaptador no harness:* extraído inteiro, com `StorageBufferBinding` e `NativeStorageBinding`; os falsos só guardam dados.
  - *`operator<=>` ou hash do descritor como chave (verificado, com limite):* removi o `operator<=>` de
    `StorageBufferDescriptor` numa cópia de trabalho e o frontend, os passes e `native_shader.cpp` compilaram; no backend
    SPIR-V e em `video_core`, que a nuvem não compila, só busca por texto (nenhuma comparação nem `std::hash` de `Info` ou do
    descritor).
- **Lacunas locais decididas:**
  1. Nomes: `StorageWriteProof`, `write_proof`, `write_proof_detail`, `NativeWriteReach`, `NativeStorageMark`,
     `PlanNativeStorageMark`, `ComputeStorageBufferBinding`, `NoteNativeStorageWriteProofs`.
  2. `AddNVNStorageBuffers` (`translate_program.cpp`) é o outro lugar que constrói o descritor: quando marca escrito
     (`stores_global_memory`) grava `GlobalWriteLeft` e alcance vazio. Sem isso o descritor sairia escrito com o motivo padrão
     `NotWritten`. **Sem teste na nuvem** (a função é local ao arquivo e só roda por `TranslateProgram`).
  3. Chave: aceita `0` e `1`; outro texto lança, com o nome da chave.
  4. Com a chave em `0`, os contadores de "marca por prova" ficam em zero e os de "sem prova" e "sem resolução" continuam.
  5. `MAX_DEPTH = 64`. `TooDeep` não é memorizado (depende de onde a caminhada começou); os demais resultados são.
  6. O limitador e a contagem da linha de tradução ficaram numa função modelo pura, para terem teste; a linha em si fica em
     `vk_pipeline_cache.cpp`.
  7. `ir_suite.sh` passa a ligar `log_stub.cpp`, um logger que descarta a mensagem: a saída "sem ponteiro" do passe chama
     `LOG_WARNING`, e sem o stub o caso morria com SIGSEGV. Só o logger; o resto continua não ligado.
- **O que o desenho pede e não deu para fazer como escrito:**
  - *Teste de "coeficiente do ponteiro 0" pelo passe real:* não é alcançável num programa nativo. O `Track` nativo só chega
    ao ponteiro por `IAdd32`, `Phi`, `SelectU32` e pelo elemento 0 de um par (`Track`, ramo `native_env`); pelos dois
    primeiros caminhos que a prova aceita o coeficiente é pelo menos 1, e `Phi` e `SelectU32` já dão `NotAffine`. A condição
    `pointer != 1` existe e o caso do coeficiente 2 a cobre (mutação `pointer-twice-accepted`).
  - *"Ciclo é desconhecido":* um ciclo no IR só passa por `Phi`, que é `NotAffine`; o limite de profundidade é a segunda
    barreira. A mutação pedida "ciclo como zero" é `phi-as-zero`.
  - *"Fim em 32 bits":* com início abaixo de 2^31 e largura até 16, a conferência `OutOfRange` do fim nunca dispara; está no
    código e não tem mutação. `OutOfRange` alcançável é o de passo.
- **Testes novos (`native_shader.cpp`):**
  - `[storage-write-extent]`, 2 casos: `Resolve` (dimensão zero de bloco e de grade; indireto com e sem passo de grupo; soma e
    produto na borda de 64 bits) e `Merge`.
  - `[store-extent]`, 5 casos pelo passe real: formas provadas; desconhecidos com o motivo; as três saídas de escrita global;
    `JoinStorageInfo` nos quatro pares e com escritor desconhecido; oráculo.
  - **Oráculo:** 8 formas (6 sem volta, 2 com volta), alinhamentos 16 e 256, 7 palavras de ponteiro (até `0xffffffff`), 4
    blocos, 3 grades, 3 tamanhos ligados. Para cada invocação avalia o operando de offset do `WriteStorage32` **emitido** (com
    a máscara de alinhamento) e exige que o maior fim dentro do ligado seja menor ou igual à marca de
    `PlanNativeStorageMark`; nas formas sem volta, que o maior fim seja exatamente `prefixo + alcance`.
  - `[storage-ranges]`, 2 casos: `PlanNativeStorageMark` e a chave; limitador e contagem da linha de tradução.
  - `storage-cache-harness`, 1 caso novo (fecha 7.9-B5) e o caso do relatório ampliado.
- **Medido (eu, uma rodada cada):**
  - `ir_suite.sh '[storage-write-extent],[store-extent],[storage-ranges]'`: **17 casos / 20636 asserções** (2 / 65; 5 / 19783; 10 /
    788; antes da entrega `[storage-ranges]` tinha 8 / 224).
  - `storage-cache-harness/run.sh`: `opt` e ASan+UBSan, stats off e on, sementes 1, 11 e 12: 12 execuções, **11 casos, 253
    (off) e 252 (on) asserções**.
  - `store_extent_mutants.py`: cabeçalho **13 de 13**, passe **37 de 37**, por asserção; controle 0 de 7. O passe rodou em
    quatro execuções por nome (10 + 10 + 9 + 9, menos a sobrevivente abaixo), porque a primeira parou nela.
    **Sobrevivente retirada da lista: `poisoned-buffer-proven-again`** (remove o salto de um buffer já desconhecido). É
    equivalente: sem o salto, o `Merge` com alcance desconhecido dá o mesmo resultado e o motivo já gravado só muda se um
    store seguinte falhar por outro motivo, o que nenhum requisito fixa.
  - `storage-cache-harness/mutants.py` completo: **84 de 84** por asserção (5 com stats off, 79 com stats on; 29 novas), controle 0
    de 11. Uma mutação nova não compilava com `-Werror` na primeira rodada (`mark-extent-without-min`); reescrita e refeita.
  - `storage_caps_mutants.py`: **49 de 49** por asserção (33 antigas, 16 novas), controle 0 de 10, em três execuções por nome.
  - Mutações pedidas pelo desenho e o nome que as cobre: adaptador `reach-ignores-indirect`, `reach-indirect-grid-of-one`,
    `reach-fixed-block`, `reach-fixed-grid`; prova `end-without-width`, `unproven-store-skipped`, as três
    `global-write-*-ignored`, `negative-start-accepted`, `phi-as-zero`, `other-cbuf-word-accepted`, `pointer-twice-accepted`;
    cabeçalho `resolve-group-stride-ignored`, `merge-minimum`, `resolve-overflow-unchecked`; join `join-reader-erases-proof`;
    marca `mark-extent-without-prefix`, `mark-extent-without-min`, `mark-extent-key-ignored`.
  - **Ajustes ao executor (`559a45b`):** ele só conta asserção como derrubada. O oráculo usava `FAIL` e passou a exigir o maior
    fim por dispatch; o teste da chave devolvia por exceção; uma asserção do caso novo lançava sob a mutação antiga
    `window-zero-refused` e saiu. As rodadas contadas acima são as de depois desses ajustes, menos as do cabeçalho e do passe
    (rodadas antes do último, que só tocou um caso `[storage-ranges]` e a lista de mutações) e as do `storage-cache-harness`
    (o harness não mudou depois).
  - `policy-harness/run.sh`: passou ("all selections and counts passed"; 38 casos / 304 asserções em 6 execuções, mais os 16
    processos isolados).
  - `msvc-check 5a1e50a`: **13 verificados, 0 parciais, 0 não verificados, 0 achados**. Com `--all-lines` nos quatro arquivos
    do desenho: 3 verificados, 0 achados, **`gl_compute_pipeline.cpp` `not checked`** (falta `glad/glad.h`); ele não mudou e
    chama a mesma API com o parâmetro novo no padrão.
  - **Não rodei:** os outros casos de `native_shader.cpp` (só as três tags); `mutants.py` do `storage-cache-harness` depois
    do último commit (não toca o harness); sanitizers nos casos do IR (o `ir_suite.sh` é `-O0` sem sanitizer).
- **Não compilou na nuvem:** `buffer_cache.h` como template do emulador (o harness compila os três métodos extraídos),
  `vk_compute_pipeline.cpp`, `vk_pipeline_cache.cpp`, `vk_buffer_cache.cpp`, `gl_compute_pipeline.cpp`,
  `back_thread_stats.cpp`: só a sintaxe pelo `msvc-check`. O build do usuário é a primeira compilação.
- **Resíduo declarado:** que `BindComputeStorageBuffer` chame o adaptador e que `ComputePipeline::Configure` passe
  `desc.write_extent` (uma linha cada; nenhum harness compila as duas); a linha `LOG_INFO` de `CreateComputePipeline`;
  o motivo gravado em `AddNVNStorageBuffers`.
- **Custo com tudo igual (5.10, não medido):** por descritor escrito de dispatch nativo com prova, uma resolução (até seis
  produtos conferidos) e uma comparação; sem prova, uma comparação. Na tradução, a prova uma vez por programa de compute
  nativo, com memória por instrução visitada. Fora de compute nativo, dois campos a mais copiados no descritor.
- **Só o Windows confirma:** o build; as linhas `[NativeStorage] no proven write extent` (quais programas quentes do FE ficam
  sem prova e por quê: que caibam no subconjunto exato é hipótese do desenho); os contadores novos da linha
  `Native storage windows`; FPS e `busy` por draw sem chave contra `EDEN_NATIVE_SSBO_MARK_EXTENT=0`; Ocarina, vídeo e título
  (com prova no `bd700`, a marca passa de 8 para ~15,8 MiB).
- **O que derrubaria:** uma invocação cujo store caia além de `prefixo + alcance` dentro do ligado (o oráculo com uma forma
  nova); alinhamento do passe diferente do do cache num backend que receba a prova; um programa em que um store escreva num
  descritor sem estar em `to_replace` e sem contar como escrita global.

#### 7.9.32 Conferência do planejador sobre o relato 7.9.31 e pontos para a revisão do diff (2026-11-10; sobre `58bb405`)

Leitura do relato e do `git diff --stat` de `4727400..559a45b`; nenhum teste repetido (contagens do relato e da linha do
`validation-log.md` batem entre si; sem suspeita que peça teste profundo do planejador). A entrega segue o fechamento
7.9.26. Cinco pontos saem do que o fechamento descreve e **o revisor não os viu no desenho**; vão destacados no pedido:

1. **Folha a mais:** a prova aceita, além de `GetCbufU32`, o elemento 0 de um `GetCbufU32x2` do descritor (a forma em par
   que o `Track` nativo já aceita). O fechamento só fala em "a palavra de cbuf daquele descritor".
2. **Constante em `u32` com volta e teste do bit alto**, no lugar de "constante final não negativa". O relato argumenta que
   é a mesma conta do offset emitido; a solidez é o que o oráculo confere.
3. **Arquivo de produção fora da lista do desenho:** `translate_program.cpp`, `AddNVNStorageBuffers`, grava o motivo
   `GlobalWriteLeft` no descritor que marca escrito. Sem teste na nuvem (declarado).
4. **Mutação sobrevivente retirada como equivalente:** `poisoned-buffer-proven-again`. O argumento está no relato; cabe ao
   revisor aceitar a equivalência ou pedir o caso.
5. **Harness mudou de natureza num ponto:** o `ir_suite.sh` passa a ligar `log_stub.cpp`, um logger que descarta. A regra
   "caso que alcança código não ligado dá SIGSEGV" continua para o resto; `AGENTS.md` 6 foi ajustado neste commit.

Também declarados no relato e a julgar no diff: as medidas são de antes do rebase (a diferença é só docs e `vibeden.ps1`);
os testes estão todos no terceiro commit; a fiação de uma linha em `BindComputeStorageBuffer` e em
`ComputePipeline::Configure` e a linha de log de `CreateComputePipeline` não têm harness; três itens do plano de testes
não são alcançáveis como escritos (coeficiente 0 do ponteiro, ciclo sem `Phi`, fim fora de 32 bits).

#### 7.9.33 Parecer do diff sobre `559a45b` (revisor, 2026-11-10)

**Veredito:** aprovado. [B] abertos da entrega: nenhum; 7.9-B5 fechado. 7.9-B6, abaixo, é crítico, preexistente e
independente do diff: cabe ao planejador abri-lo como item prioritário antes do próximo, conforme `AGENTS.md` 2.
A aprovação do alcance escrito não encerra a validação Windows de 7.9.26.

Peça nova, classe contrato: `4727400..559a45b`, lida na árvore `8dc7044`, contra o fechamento 7.9.26 e o relato 7.9.31.
As mudanças posteriores à faixa são só documentos; conferida também a mecânica de `AGENTS.md` 6 em `8dc7044`.

**Fidelidade ao fechamento (verificado por leitura):**

- O metadado pertence ao tradutor e é consumido pelo cache na thread dona, por dispatch. Serve ao contrato de memória de
  `architecture-plan.md` 0 e 2.2, sem seleção por jogo nem estrutura paralela de coerência. `StoreExtentProver` não altera
  instruções; a substituição e o alinhamento de `StorageOffset` permanecem iguais.
- `StoreExtentProver::Prove` exige coeficiente do ponteiro um, início não negativo, largura do store e passos válidos;
  toda operação aceita preserva a congruência módulo 2^32. `ResolveStorageWriteExtent` soma termos não negativos com
  conferência antes do produto/soma. `MergeStorageWriteExtent` toma máximos e um desconhecido envenena; `JoinStorageInfo`
  preserva a prova do escritor ao juntar um leitor. As três saídas de escrita global impedem toda prova, inclusive nos
  descritores que só eram lidos. Isso protege o alcance, mas não resolve o `is_written` preexistente de B6.
- `ComputeStorageBufferBinding` lê os seis campos do QMD atual e omite a grade no indireto; a prova local ainda vale sem
  passo de grupo. `NativeStorageBinding` entrega `min(ligado, prefixo + alcance)` pela função pura, sem mudar sincronização,
  tamanho ligado nem uso. `BindComputeStorageBuffer` chama o adaptador e `ComputePipeline::Configure` passa o alcance do
  descritor. As duas fontes do alinhamento Vulkan são `Device::GetStorageBufferAlignment` (`vk_pipeline_cache.cpp`,
  construção de `host_info`; `vk_buffer_cache.cpp`, `BufferCacheRuntime::GetStorageBufferAlignment`). OpenGL conserva o
  parâmetro padrão desconhecido. Não encontrei uso de comparação/hash do descritor como chave.
- **7.9-B5 fechado:** `storage-cache-harness/extract.py`, `generate`, extrai os três métodos reais até `Binding::mark_size`;
  motor e memória falsos fornecem dados. O caso novo muda as dimensões entre dispatches e cobre indireto, alcance maior
  que a janela e chave em zero. As quatro mutações obrigatórias do adaptador estão no executor e na rodada relatada.
- A chave tem parser estrito, valor efetivo no log, registro em `kObservedNames` e destino em `env-switches.md`.
  `NoteNativeStorageWriteProofs` conta mesmo após esgotar o orçamento; a chamada real em `CreateComputePipeline` leva hash,
  descritor, motivo e opcode. Contadores de uso continuam sob `BackStats::Enabled()`. A resolução também roda no braço
  `EDEN_NATIVE_SSBO_MARK_EXTENT=0`, como permite o custo declarado; o A/B mede a diferença da marca, não a ausência do adaptador.

**Cinco pontos de 7.9.32 e resíduos aceitos (verificado por leitura):**

1. O elemento zero de `GetCbufU32x2` só é aceito se banco e offset forem os do descritor; representa a mesma palavra baixa
   que `StorageOffset` relê com `GetCbufU32`. O elemento alto é recusado e há teste/mutação para ele.
2. A constante com volta em `u32` é válida: se o início final tem bit alto zero e os passos são não negativos, o offset
   emitido é congruente a `prefixo + início + Σ passo·id`; o resíduo modular é no máximo essa soma matemática. O máximo
   nos maiores IDs, mais a largura, limita todas as invocações. O oráculo avalia o operando emitido, inclusive ponteiros
   perto de `UINT32_MAX`, em vez de recalcular a expressão do analisador. O limite pode ser conservador.
3. `translate_program.cpp`, `AddNVNStorageBuffers`, só esvazia a prova quando marca escrito por escrita global restante;
   não reduz nenhuma marca nem muda o IR. A ausência de teste dessa fiação é aceita por leitura, com build Windows devido.
4. Retirar `poisoned-buffer-proven-again` é aceitável para o alcance: sem o salto, um store posterior provado cai no
   `Merge` com desconhecido, que continua desconhecido; nunca volta a `Proven`. Outro fracasso pode trocar o motivo,
   sem tornar a marca menor. A mutação `unproven-store-skipped` continua cobrindo o envenenamento obrigatório.
5. O logger ligado pelo `ir_suite.sh` descarta só mensagens; não substitui a decisão do passe nem as asserções.
   `AGENTS.md` 6 agora declara esse limite corretamente. Não conta como validação da linha real no emulador.

Os três casos inalcançáveis como escritos no desenho têm justificativa coerente com o `Track` nativo: coeficiente zero
não chega pelo subconjunto aceito, ciclo de SSA passa por `Phi` recusado, e início abaixo de 2^31 mais largura até 16 não
estoura `u32`. Coeficiente dois, `Phi`, profundidade e estouro de passos continuam testados. A diferença de
`5a1e50a..4727400` não toca produção/testes da entrega (documentos, logs, script Windows e remoção de `.pyc`); aceitas as
rodadas anteriores ao rebase e a concentração dos testes no terceiro commit, com os ajustes finais descritos no relato.

**Achados:**

- **[B] 7.9-B6 — fora do diff, preexistente: uma escrita global pode atingir um descritor só lido sem marcar a escrita.**
  Evidência (verificado em `8dc7044`, por leitura): `global_memory_to_storage_buffer_pass.cpp:515–521`,
  `CollectStorageBuffers`, marca escritos só os candidatos encontrados daquela instrução; o descritor criado em `:1059`
  conserva esse conjunto. Já `spirv_emit_context.cpp:974–989`, `EmitContext::DefineGlobalMemoryFunctions`, escolhe a base
  mais próxima abaixo do endereço entre **todos** os descritores, sem filtrar `is_written`. A máscara do cache copia
  `is_written` em `buffer_cache.h:578`; `SynchronizeAndMarkStorageBinding`, `:2040–2043`, só chama `MarkWrittenBuffer` com
  essa máscara. Dar motivo `GlobalWriteLeft` e alcance vazio ao descritor só lido não muda a máscara.
  **Contraexemplo deduzido, não executado:** três ponteiros no cbuf 1, em slots distintos, A=`0x100000`, B=`0x400000`,
  C=`0x200000`, cada um em alocação de 4 KiB separada. O programa lê C (usa o valor) e escreve em
  `Select(pred, A, B) + 0x100100`. O `Track` vê A/B, mantém o store global e ativa `native_global_bounds`; C entra só como
  leitor. Quando A é escolhido, o endereço é `0x200100`: o backend escreve em C+`0x100`, dentro do ligado de C. As marcas
  de A/B não cobrem C, e C não recebe marca. A memória do jogo fica desatualizada. `CheckCBufNVN` ignora banco diferente
  de zero, então `AddNVNStorageBuffers` não promove C. Isso vale também com janelas em zero.
  **Origem e consequência:** encontrado seguindo o requisito de envenenar todos os descritores até o roteador SPIR-V e
  a máscara do cache. O mesmo coletor, roteador e máscara já existem em `4727400`; esta entrega não os muda e, com uma
  escrita global restante, não usa alcance provado. Portanto não bloqueia este diff nem reabre o fechamento; é item
  crítico independente para o planejador antes do próximo.
  **Fecha quando:** todo destino que uma escrita global possa escolher receba a classificação e a marca de escrita
  correspondentes, ou o roteamento impeça comprovadamente a escolha indevida, com caso de regressão de terceiro
  descritor só lido e mutação por asserção; controle sem mutação verde. A solução deve preservar o endereço da escrita.
- **[D]:** nenhuma nova. Os resíduos de fiação e de compilação ficam declarados acima e em 7.9.31.
- **Fora do diff:** 7.9-B6, crítico independente, conforme a regra de `AGENTS.md` 2; nenhum outro achado.

**Rodou:** só leitura do desenho, diff, consumidores, executores e registro; `git diff --check` dos documentos do parecer.
**Não rodou:** nenhum harness, mutação, sanitizer ou `msvc-check` repetido. Conferidas no relato e no registro as
contagens de 17 casos / 20636 asserções, 12 execuções de 11 casos / 252–253 asserções, mutações 13 + 37, 84 e 49, controles
zero e 13 verificações de sintaxe sem achados. B6 é demonstração por leitura, sem novo executável ou rodada de jogo.
`buffer_cache.h` completo e backends não foram compilados; `gl_compute_pipeline.cpp` segue sem conferência de sintaxe
por falta de `glad`. MSVC, `tests.exe`, logs reais e FE/Ocarina com A/B continuam no lote de `handoff-planner.md` 3.
Próximos ids: 7.9-B7 e 7.9-D18.

#### 7.9.34 Rodada do Windows: `dev` contra o pai e o alcance escrito provado (planejador, 2026-11-10; build `8dc7044`; zip `vibeden-logs-20261110-092030`)

FE na praça, `Release`, `EDEN_BACK_THREAD_STATS=1`, método de `AGENTS.md` 7 (cinco relatórios depois do primeiro acima de
40 mil draws/s; FPS das janelas de 5 s do mesmo trecho, sem a primeira, que pega o fim da carga). Partidas alternadas:
`dev`, pai, `dev`, pai, e uma com `EDEN_NATIVE_SSBO_MARK_EXTENT=0`. Configuração conferida nas linhas do log.

| Braço | draws/s | `busy` por draw | FPS por janela |
| --- | --- | --- | --- |
| `dev` `8dc7044`, sem chave (`090920`) | 73.681 | 11,11 µs | 19,8 · 19,1 · 19,6 |
| pai `c95aa82` (`091047`) | 76.578 | 10,80 µs | 19,7 · 20,1 · 20,4 |
| `dev`, sem chave (`091218`) | 72.908 | 11,20 µs | 19,8 · 18,7 · 19,3 |
| pai (`091337`) | 75.862 | 10,90 µs | 19,7 · 20,0 · 20,2 |
| `dev`, `ext0` (prova ignorada; `091731`) | 70.419 | 11,75 µs | 18,8 · 18,4 · 18,6 |

- **`dev` contra o pai (medido, duas partidas alternadas por braço; as duas de cada braço diferem em menos de 1%):** o
  `dev` custa **+2,8%** de tempo da trás por draw (11,15 contra 10,85 µs) e tem −3,8% de draws/s; em FPS, ~19,4 contra
  ~20,0. Está dentro do orçamento de 5% por item e de 10% no total (`AGENTS.md` 4); a diferença junta o 7.5, o 7.9 e o
  resto do lote. **A meta 1 do usuário está cumprida no `dev` sem chave.**
- **Alcance escrito provado (medido, uma partida no braço `ext0`):** com a prova, o tempo da trás por draw cai **5,1%**
  (11,15 contra 11,75 µs) e os draws/s sobem 4%. A marca de bindings escritos cai de ~32,7 para ~2,1 GiB/s e o que volta
  ao jogo (`copied to guest`) de ~20 para ~6 MiB/s. Dos bindings escritos de compute, 3.919/s são marcados pela prova
  (2,5 MiB/s no total: centenas de bytes cada) e 480/s pela janela, por falta de prova; zero sem resolução.
- **Programas sem prova (linhas `[NativeStorage] no proven write extent`):** FE, 124 descritores provados e 43 não, em
  23 programas: `GlobalWriteLeft` 23, `NotAffine` por `BitFieldUExtract` 13, `CompositeExtractU32x4` 3, `IMul32` 2,
  `GetCbufU32` 2. Ocarina, 33 provados e 42 não, em 40 programas: `BitFieldUExtract` 28, `Phi` 6, `IMul32` 3,
  `GlobalWriteLeft` 3, `SelectU32` 2. **A hipótese de 7.9.26 se confirmou no FE** (os dispatches quentes cabem no
  subconjunto exato: 89% dos bindings escritos). O segundo passo, se valer a pena, começa por `BitFieldUExtract` (as
  metades de 16 bits das multiplicações), que é o motivo dominante nos dois jogos.
- **Não rodou:** segunda partida do `ext0`; Bananza e Pokopia; `tests.exe`; o Ocarina com `ext0` (o vídeo e o título
  passaram sem chave, relato do usuário).
- **Consequências:** o A/B contra o pai que 7.9.30 pedia antes do `main` está feito. A chave
  `EDEN_NATIVE_SSBO_MARK_EXTENT` cumpriu o A/B e pode sair (entra no M5). A decisão do usuário sobre o padrão das janelas
  (7.9.22) continua pendente; com a prova, a janela de marca só age nos bindings sem prova.
- **O Ocarina desta rodada** (queda de FPS ao andar) está em 7.5.26: o custo é do 7.5, não do 7.9.
- Logs em `docs/logs/2026-11-10-pai-alcance-8dc7044/`.
- **Correção (planejador, 2026-11-10, depois da auditoria de `perf-ledger.md` 3):** o "+2,8%" acima é só o tempo da
  thread de trás por draw. Em tempo de quadro o `dev` está **4,1% mais lento que o pai (−4,0% em FPS: 19,42 contra
  20,22)**: 1,2 ms a mais por quadro na trás e 0,9 ms fora dela. Continua dentro de 5%, por pouco. O ganho da prova, pela
  mesma conta, é de +3,8% em FPS.

#### 7.9.35 CQ2: o binding de storage guarda o que custou calcular, em vez de recalcular a cada draw (planejador, 2026-11-12; rascunho para revisão; sobre `28cb388a`)

**Problema (medido e lido).** Perfil `084755` (Ocarina parado na saída da cabana, `perf-ledger.md` 9): `NativeStorageBinding`
leva 4,28% da thread de trás. Dentro dele, `DeviceContiguousSize` dá 2,0% (1,18% de tempo próprio) e `GetMemoryLayoutSize`
0,64%: ~1 ms por quadro (estimativa). Lido em `buffer_cache.h`: a cada draw, `BindGraphicsStorageBuffer` lê o ponteiro no
cbuf e chama `StorageBufferBinding`. Ela percorre o layout (`GetMemoryLayoutSize`), procura o trecho contíguo até o limite
do host (`DeviceContiguousSize`, com um cache de 32 entradas, substituição circular, busca linear sob mutex) e traduz dois
endereços. O resultado vai para `channel_state->storage_buffers[stage][index]`, **sem as entradas que o produziram**, e
no draw seguinte tudo é recalculado, mesmo com o mesmo ponteiro e o mesmo mapeamento. O mesmo vale para
`BindComputeStorageBuffer` em cada dispatch.

**Referência que o rascunho não leu (achado ao montar o mapa, 2026-11-12):** o item 11 de `perf-ledger.md` 6, Fritchii
`19c35831`, "memo de binding de constant e storage buffer enquanto nada muda", é o mesmo mecanismo. Pelo `AGENTS.md` 4 e
11, o desenho tem de partir dele: ler o diff na tag mais nova, dizer o que se porta, o que muda e por quê (a chave aqui
inclui o alcance provado do 7.9 e a geração do mapeamento). O revisor pode bloquear este rascunho até isso estar escrito.

**Princípio (usuário, 2026-11-12): passar o valor entre as camadas, não recalcular.** O binding é função de entradas
pequenas, conhecidas no ponto da chamada. O resultado viaja com elas na própria posição do binding, e a camada de memória
só é consultada quando uma entrada muda.

**Mecanismo.** Cada posição de storage (gráfica por estágio e índice, e de compute por índice) guarda, junto do `Binding`,
a **chave** que o produziu: o ponteiro lido no cbuf; a palavra seguinte (o tamanho, no caminho Maxwell); `is_written`;
`native_pointer`; o alcance escrito provado (`NativeWriteReach`, quando há); e `mapping_generation` do `MemoryManager` no
momento do cálculo. No draw:
1. lê-se o ponteiro no cbuf (e a palavra seguinte, no Maxwell), como hoje. É a entrada que pode mudar sem aviso;
2. se a chave é igual à guardada e a geração é a mesma, o `Binding` guardado é o resultado, sem `GetMemoryLayoutSize`, sem
   `DeviceContiguousSize` e sem tradução;
3. se não, calcula como hoje e guarda o resultado com a chave nova.

A resolução de `buffer_id` (`FindBuffer`, em `DoUpdateGraphicsBuffers`) não muda: ela depende do conjunto de buffers do
cache, não do mapeamento.

**Por que é exato.** O resultado de `StorageBufferBinding` depende das entradas da chave, dos limites do dispositivo
(constantes durante a sessão) e do mapeamento. `Map`, `MapSparse` e `Unmap` sobem `mapping_generation` (`memory_manager.cpp`,
lido), e o cache de trechos de hoje já depende disso. O codador confere duas coisas e para se alguma falhar: que **nada mais**
(nem estado do cache nem registrador) entra no cálculo, e que a geração sobe **depois** de a tabela de páginas mudar, para
que nenhum leitor guarde um resultado antigo com a geração nova.

**O que não muda.** O resultado de cada binding, byte a byte. As marcas e a sincronização das janelas de 8 MiB
(`SynchronizeAndMarkStorageBinding`, 7.9.22), que continuam por draw porque dependem das escritas. Os contadores por draw
(`native_ssbo_*` e o de faixa cortada, `native_storage_range_clipped`) continuam contando **a cada draw**: a chave guarda os
bytes e se houve corte, e o reaproveitamento conta como um cálculo contaria. Sem isso, a linha `Native storage bindings`
mudaria de sentido.

**Contador novo:** na linha `Native storage bindings`, bindings reaproveitados e recalculados por segundo, e quantas
`DeviceContiguousSize` ainda vão ao percurso de páginas. Confirma ou derruba a hipótese do cache de 32 entradas
(`perf-ledger.md` 9).

**Testes.** A decisão (chave igual e geração igual → reaproveita) num cabeçalho puro com teste no `memory-tracker-harness`
ou num harness próprio: reaproveita com tudo igual; recalcula se muda o ponteiro, o tamanho seguinte, `is_written`, o
alcance provado ou a geração. Mutações: ignorar a geração; ignorar o alcance provado; ignorar `is_written`. A fiação no
`buffer_cache.h` (gabarito que não compila na nuvem) passa pelo `msvc-check` com `--all-lines` e pela rodada.

**Medida no Windows.** Ocarina parado na saída da cabana e andando, mais FE na praça: trás por draw e tempo de quadro contra
a partida anterior, na mesma rodada; contador de reaproveitamento perto de 100% parado; `Native storage bindings` com os
mesmos bytes por segundo de antes (prova de resultado igual).

**Classe:** localizada (muda como se chega ao resultado, não o resultado; uma thread só, a do bind). Se a leitura mostrar
que a posição é escrita por mais de uma thread, vira contrato e o codador para.

#### 7.9.36 Parecer do desenho CQ2 sobre `7c84528` (revisor, 2026-11-12)

**Veredito:** bloqueado. [B] abertos: 7.9-B7, 7.9-B8. Peça: 7.9.35. Volta só o delta dos dois pontos.

- **[B] 7.9-B7: a condição de exatidão que o rascunho manda o codador conferir já é falsa no código.** O rascunho pede
  que a geração suba **depois** de a tabela de páginas mudar. Evidência (verificado, lido em `7c84528`):
  `memory_manager.cpp`, `Map`, `MapSparse` e `Unmap` fazem `++mapping_generation` **antes** de `PageTableOp`,
  `BigPageTableOp` e do corpo do `Unmap`. `Map` roda em thread de serviço e o binding na thread de trás, sem o
  `command_map_mutex`. Sequência que guarda resultado velho com geração nova: a thread de serviço sobe a geração; a
  trás lê a geração nova e calcula com a tabela ainda antiga; a tabela muda; no draw seguinte a chave bate e o binding
  antigo é reaproveitado para sempre. O `contiguous_runs` de hoje tem a mesma janela (preexistente), mas o memo a
  estende de um trecho a todo o binding. O codador pararia aqui, e a correção mexe em contrato do `MemoryManager`
  (quem mais lê `CommandMapGeneration`), que não é dele decidir.
  Fecha quando: o desenho diz o mecanismo. O da referência serve: Fritchii `fritchii-v5.8.4` (`4f5c531`),
  `memory_manager.cpp`, `map_serial.fetch_add` no **fim** de `PageTableOp` e `BigPageTableOp` ("Bumped after each page
  table change"), e o leitor lê o serial **antes** da consulta ("a map in between makes the memo miss next time").
  Aqui caberia subir também depois (mantendo a subida de antes para quem já a usa), com o leitor lendo a geração antes
  de calcular. Teste do protocolo num cabeçalho puro: mapa entre a leitura da geração e o fim do cálculo faz o memo
  errar na consulta seguinte; a mutação "ler a geração depois do cálculo" derruba uma asserção.
- **[B] 7.9-B8: o desenho não parte da referência (`AGENTS.md` 4 e 11), como a própria nota de 7.9.35 admite.** Fecha
  quando o desenho diz o que porta, o que muda e por quê. Leitura feita nesta revisão, para o planejador conferir
  (verificado por leitura de `4f5c531`; nada do Fritchii rodou):
  1. **Memo de uniform** (`buffer_cache.h`, `BindGraphicsUniformBuffer`, `UniformBindMemo`): chave `binding_epoch`,
     `map_serial`, id do espaço de endereços, canal, endereço e tamanho; guarda o endereço de dispositivo e mantém o
     `buffer_id`. É o CQ2b.
  2. **Memo de storage** (`ResolveStorageBinding`, `StorageBindingMemo`): guarda **outro passo**, o `FindBuffer` mais
     `ResolveMultiRangeStorage`, com a mesma chave e `binding_epoch` (sobe quando um buffer é criado, unido ou
     apagado). É justamente o passo que 7.9.35 diz que "não muda". O que 7.9.35 propõe guardar (layout, trecho
     contíguo, tradução) a referência **não** guarda no binding.
  3. **Camada de memória:** `GpuToCpuAddress` tem um cache de tradução por thread, validado pelo serial (comentário:
     Eglantine `b1e650849e`, trás de 13,64 para 13,25 ms por quadro, medida deles); `MaxContinuousRange` tem um cache por
     thread de 1.024 entradas com hash, sem mutex, no lugar dos nossos 32 com busca linear sob mutex.
  4. Os dois memos da referência ficam atrás de `EDEN_NX2_EXP18` e desligam com fences exatas.
  O desenho precisa decidir entre (a) o memo por binding de 7.9.35, (b) os caches da camada de memória, que cobrem CQ2
  e CQ2b num lugar só, sem chave por consumidor, e (c) os dois. O contador de acertos do `contiguous_runs` que 7.9.35
  já propõe decide: sem ele, a hipótese "o cache de 32 se descarta sozinho" continua hipótese.
- **[D] 7.9-D18: entradas do cálculo que a chave não lista.** `NativeStorageBinding` lê `native_storage_caps` (as
  janelas de marca e de sincronização, que vêm de política) e `runtime.GetStorageBufferAlignment()` (verificado).
  Alternativa: o desenho diz que são constantes na sessão, com o ponto onde são fixadas, ou entram na chave.
  O espaço de endereços também: a posição é por canal, e a referência põe o id do `MemoryManager` na chave; custa um
  inteiro.
- **[D] 7.9-D19: efeitos por draw que o reaproveitamento precisa repetir, além dos que 7.9.35 lista.** O cálculo de
  hoje também soma `native_ssbo_marked_bytes`, `native_ssbo_extent_marks`, `native_ssbo_extent_unproven` e
  `native_ssbo_extent_unresolved`, e escreve o aviso limitado de faixa cortada (verificado, `NativeStorageBinding`).
  Alternativa: o memo guarda o registro pronto desses efeitos e um único ponto os aplica nos dois caminhos, com o
  teste "linha `Native storage bindings` igual com e sem memo" sobre a mesma sequência de bindings.
- **[D] 7.9-D20: classe.** Com 7.9-B7 a mudança toca a ordem de publicação da geração entre threads. O memo continua
  localizado; a parte do `MemoryManager` é contrato e merece commit e teste próprios.

**Rodou:** só leitura (`buffer_cache.h`, `memory_manager.cpp`, `memory_manager.h` em `7c84528`; `buffer_cache.h`,
`buffer_cache_base.h` e `memory_manager.cpp` do Fritchii `4f5c531`). **Não rodou:** nenhum harness nem medida; é
desenho sem código. Próximos ids: 7.9-B9 e 7.9-D21.

#### 7.9.36 CQ2: os pareceres 7.9-B7 e 7.9-B8 aceitos; o desenho volta para ser refeito a partir da referência (planejador, 2026-11-12)

- **7.9-B7 aceito:** `Map`, `MapSparse` e `Unmap` sobem `mapping_generation` **antes** de mudar a tabela, e `Map` roda
  em thread de serviço sem o `command_map_mutex`. Um memo chaveado nessa geração guardaria resultado velho com geração
  nova. O `contiguous_runs` de hoje tem a mesma janela (preexistente; vira item quando o CQ2 for refeito, porque o
  conserto é o mesmo).
- **7.9-B8 aceito:** a referência (Fritchii `4f5c531`) guarda outro passo (o `FindBuffer` e o `ResolveMultiRangeStorage`,
  com `binding_epoch` e `map_serial`), e o memo de uniform dela é o CQ2b.
- **7.9-D18 a 7.9-D20:** decididas no desenho refeito.
- **Estado:** `em desenho` de novo, autor o planejador, a partir da leitura do memo da referência. Não é caminho crítico
  (a imagem do Ocarina vem antes), e o ranking de M.2.1 continua valendo.

#### 7.9.37 CQ2 refeito a partir do memo da referência: geração publicada depois da tabela, três memos e o que fica para a rodada (planejador, 2026-11-13; rascunho para revisão; sobre `e40bd75a`)

Substitui o mecanismo de 7.9.35 (o problema e a medida de lá continuam valendo). Responde a 7.9-B7 e 7.9-B8 e decide
7.9-D18 a 7.9-D20 (parecer em 7.9.36). Classe por peça abaixo; cada peça é um commit com o seu teste.

**Referência lida (verificado por leitura de Fritchii `fritchii-v5.8.4`, `4f5c531`; nada do fork rodou).**
1. `memory_manager.cpp`: `map_serial.fetch_add(1, release)` no **fim** de `PageTableOp` e de `BigPageTableOp`, depois de
   `flush_modified()` e do `kind_map.Map`; `MapSerial()` lê com `acquire`. O `Unmap` passa pelas duas, então sobe também.
2. `buffer_cache.h`, `BindGraphicsUniformBuffer` com `UniformBindMemo` (bit 1 do `EDEN_NX2_EXP18`): chave
   `binding_epoch`, `map_serial`, id do espaço de endereços, canal, endereço e tamanho, mais a conferência de que o
   binding atual é o que o memo deixou (endereço de dispositivo e tamanho). No acerto, mantém o binding com o
   `buffer_id` e só marca o uniform como sujo. O serial é lido **antes** da tradução.
3. `ResolveStorageBinding` com `StorageBindingMemo` (bit 2): guarda o `FindBuffer` e o `ResolveMultiRangeStorage` quando
   deram um buffer só (sem segmentos); chave `binding_epoch` (lido **depois** da busca, porque um buffer criado por ela faz
   parte do que o memo guarda), `map_serial` (lido antes), id do espaço, canal, endereços, tamanho e `is_written`.
4. `binding_epoch` sobe em `ChangeRegister` (criação, união e remoção de buffer) e quando o buffer de índices inline é
   trocado.
5. Os dois memos desligam com `IsGPUFenceBehaviorAccurate()`: nesse modo o `FindBuffer` espera as escritas do buffer, e o
   acerto pularia essa espera.
6. Camada de memória: `GpuToCpuAddress` com cache de tradução por thread, 2.048 entradas, validado pelo serial
   (Eglantine `b1e650849e`; trás de 13,64 para 13,25 ms por quadro, medida deles); `MaxContinuousRange` com cache por
   thread de 1.024 entradas por hash do endereço, sem mutex.

**O que se porta, o que muda e por quê (7.9-B8).** Porte próprio (toca contrato do `MemoryManager` e o caminho de
binding de todos os jogos), com a origem citada no commit e no código.

| Peça | Origem | Aqui | Por quê |
| --- | --- | --- | --- |
| P1 geração publicada depois da tabela | item 1 | a subida de antes **fica** e entra uma depois, num escopo único | 7.9-B7; os consumidores de hoje continuam vendo a mudança começar |
| P2 memo do binding nativo de storage | sem par na referência (lá o equivalente é o item 6, por thread) | memo por posição, como 2 e 3 | é o passo nosso mais caro (4,28% da trás); o memo na posição pula tudo de uma vez, e a camada de memória só seria consultada na falta |
| P3 memo da resolução de storage | item 3 | igual, com a nossa geração no lugar do serial | o mesmo passo existe aqui (`UpdateStorageBuffers`, `UpdateComputeStorageBuffers`) |
| P4 memo de uniform (CQ2b) | item 2 | igual | idem; vértice e índice ficam de fora porque já pulam pelas flags sujas (`Dirty::VertexBuffers`, `Dirty::IndexBuffer`, lido em `buffer_cache.h`) |
| P5 caches por thread da camada de memória | item 6 | **fica para depois da rodada** | ver "O que fica para depois" |

Fica de fora da referência: o desligamento por chave de experimento (`EDEN_NX2_EXP18`). Os memos são exatos (não mudam
resultado), então não são escolha de comportamento (`AGENTS.md` 4: sem chave nova); o A/B é contra a árvore pai. O
desligamento com fence exata fica, porque ali o acerto mudaria o que roda.

**P1 (contrato, 7.9-D20): a geração sobe também depois de a tabela mudar.**
- Cabeçalho puro novo, `video_core/map_generation.h`: o contador atômico com `Read()` (`acquire`) e um escopo de mudança
  (`[[nodiscard]]`) que sobe o contador ao entrar e de novo ao sair (`release`), inclusive em retorno antecipado ou
  exceção. `Map`, `MapSparse` e `Unmap` abrem o escopo logo depois de tomar o `command_map_mutex` (quando ele existe), para
  que a subida de saída aconteça antes de soltá-lo. `CommandMapGeneration()` e `DeviceContiguousSize` passam a ler por
  `Read()`.
- **Protocolo do leitor, escrito no cabeçalho:** ler a geração **antes** de ler qualquer entrada da tabela; guardar o
  resultado com o valor lido; aceitar o guardado só se uma leitura nova der o mesmo valor. Uma mudança que começou antes ou
  durante o cálculo termina com uma subida depois dele, e o guardado nunca mais bate. Uma que terminou antes da leitura
  foi publicada pelo `release`/`acquire`.
- Por que a subida de antes fica: os leitores de hoje (`CmdDiag`: `vk_rasterizer.cpp`, `Prepare` e `Validate`;
  `nvhost_gpu.cpp`, `submitted_generations`; `dma_pusher.cpp`) leem sob o `command_map_mutex` compartilhado e não veem a
  diferença; fora do lock, ela só antecipa a falta. Custa um atômico por `Map`, que é raro.
- Fecha também a janela preexistente do `contiguous_runs` (Smell-D5), que já lê a geração antes de andar a tabela.
- Fora do escopo, preexistente e dito (5.2): as entradas da tabela são escritas sem atômico pela thread de serviço
  enquanto a trás pode lê-las. O protocolo garante que um resultado lido no meio de uma mudança não sobrevive a ela; a
  leitura em si continua como herdada.

**P2 (localizada): o binding nativo de storage guarda a chave e o resultado.**
- `BindGraphicsStorageBuffer` e `BindComputeStorageBuffer` continuam lendo o ponteiro no cbuf a cada draw (é a entrada
  que muda sem aviso). Antes de `GetMemoryLayoutSize`, `DeviceContiguousSize` e das traduções, `NativeStorageBinding`
  consulta o memo da posição (gráfico: estágio e índice; compute: índice, na linha `NUM_STAGES`, como a referência). As
  tabelas ficam no `BufferCache`, com o canal na chave, como na referência.
- **Chave:** canal, id do espaço de endereços (7.9-D18), ponteiro, `is_written`, estado e bytes do alcance escrito
  (`NativeWriteReach`) e a geração lida antes do cálculo (P1).
- **Fora da chave, com o motivo (7.9-D18):** `native_storage_caps` é lido uma vez no construtor do `BufferCache`
  (`buffer_cache.h`, construtor; chave inválida derruba o processo ali); `GetStorageBufferAlignment()` e
  `GetMaxStorageBufferRange()` são limites do dispositivo; `cbuf_index` só aparece no log do binding nulo, e resultado
  nulo não vai para o memo. Se a leitura do codador achar outra entrada do cálculo, ela entra na chave ou ele para.
- **Efeitos (7.9-D19 aceita):** o cálculo passa a produzir, além do `Binding`, um registro dos seus efeitos (bytes
  ligados, escrito ou lido, bytes marcados, marca pelo alcance, estado do alcance, corte e os dados do aviso de corte).
  **Uma função só** aplica o registro (estatísticas `native_ssbo_*`, o contador `native_storage_range_clipped` e o aviso
  limitado), chamada pelo cálculo e pelo acerto. A linha `Native storage bindings` conta o mesmo com e sem memo.
- **Não vai para o memo:** resultado nulo (continua contado e avisado por ocorrência, como hoje).
- **Contadores novos** na linha `Native storage bindings`: acertos e faltas do memo por segundo, e quantas
  `DeviceContiguousSize` foram ao percurso da tabela (`WalkContiguousRun`) por segundo. O último decide P5.

**P3 (localizada): a resolução de storage guarda o buffer achado (porte de 3).**
- `binding_epoch` no `BufferCache`, sobe em `ChangeRegister`. Aqui isso já cobre o buffer de índices inline: a troca dele
  passa por `DeleteBuffer`, que chama `Unregister` (lido em `UpdateIndexBuffer`; a referência precisou de uma subida
  própria porque apagava o slot direto). O codador confere que todo `slot_buffers.erase` passa por `Unregister` antes e
  para se achar um que não passe.
- Chave e ordem de leitura como na referência, com a geração de P1. Só guarda quando não há segmentos. Desliga com fence
  exata e com `UseGroupedStorage()` (que já zera o `buffer_id` antes). O acerto zera os campos de segmento, como
  `ResolveMultiRangeStorage` faria.

**P4 (localizada) = CQ2b: o binding de uniform guarda a tradução (porte de 2).**
- Como a referência: no acerto, o binding fica com o `buffer_id` (o `UpdateUniformBuffers` então pula o `FindBuffer`) e o
  uniform é marcado sujo quando `HAS_PERSISTENT_UNIFORM_BUFFER_BINDINGS`. Na falta, traduz como hoje e guarda.
- **Tradução que falha:** hoje `BindGraphicsUniformBuffer` desreferencia o `optional` sem conferir (verificado; é
  comportamento indefinido, 5.2). Entra o tratamento da referência: binding nulo, sem memo, e (aqui) um contador com aviso
  limitado, para não falhar em silêncio (5.1). É a única mudança de resultado do CQ2, declarada aqui para não ser ajuste de
  passagem.
- Os bancos de root table nativos (`NativeRootTables::IsBank`) são pulados no `UpdateUniformBuffers` e não mudam.

**O que fica para depois (aproveitar a obra, `AGENTS.md` 4), com a medida que decide:**
- **P5, caches por thread da camada de memória** (item 6 da referência; E1 de `perf-ledger.md` 9): depois dos memos, o
  caminho de binding só chega a `GpuToCpuAddress` e a `DeviceContiguousSize` na falta. Entra se, na rodada de P1 a P4, os
  percursos de `DeviceContiguousSize` por segundo continuarem altos com o Ocarina andando, ou se um perfil sem
  estatísticas ainda mostrar `GpuToCpuAddress` acima de ~1,5% de tempo próprio da trás. Custo que não se paga sem medida:
  64 KiB por thread que traduz.
- **E5** (`Settings::IsGPUFenceBehaviorAccurate()` lida a cada `FindBuffer`): não entra; o `FindBuffer` é chamado de muitos
  caminhos fora da atualização por draw, e guardar a configuração pede um ponto de invalidação. Com P3 e P4, a maioria das
  chamadas por draw some.

**O que não muda.** O resultado de cada binding, byte a byte (exceto o uniform não mapeado de P4). As marcas e a
sincronização das janelas
(`SynchronizeAndMarkStorageBinding`, 7.9.22), que continuam por draw. O sentido dos contadores por draw.

**Thread.** Os memos são lidos e escritos só na thread que faz o bind e a atualização (a trás, sob o mutex do cache de
buffers, como hoje). A geração é escrita pelas threads de serviço e lida pela trás: é o contrato de P1.

**Testes (no `storage-cache-harness`, que já extrai o `NativeStorageBinding` real; ampliar, não criar outro).**
- P1: o escopo sobe ao entrar e ao sair, inclusive em retorno antecipado; protocolo: uma mudança feita no meio do cálculo
  (gancho do falso) faz a consulta seguinte errar; uma feita antes da leitura dá acerto com o valor novo.
- P2: a mesma sequência de bindings com o memo e com ele desligado por parâmetro de teste (não por variável de ambiente)
  dá `Binding` iguais e contadores iguais (7.9-D19); falta a cada campo da chave que muda; resultado nulo nunca acerta.
- P3 e P4: a decisão num cabeçalho puro com as chaves (`buffer_cache/binding_memo.h`, pequeno), com casos de acerto e de
  falta por campo, pela geração e pela época.
- Mutações (por asserção, pelo executor comum): ignorar a geração; ler a geração depois do cálculo; tirar a subida de
  saída; ignorar `is_written`; ignorar os bytes do alcance; ignorar a época; não reaplicar os efeitos no acerto.
- `msvc-check` com `--all-lines` sobre `buffer_cache.h` e `memory_manager.cpp` (não compilam na nuvem).

**Medida no Windows.** Ocarina andando na saída da cabana (o ponto do perfil `084755`) e FE na praça; os dois com
estatísticas. Prova de resultado igual: `Native storage bindings` com as mesmas contagens e bytes por segundo, por draw,
da partida anterior. Ganho: tempo de quadro e trás por draw contra a âncora (`perf-ledger.md` 2); acertos perto de 100%
parado. Estimativa (hipótese): até ~4% da trás pelo P2, mais parte de 1,4–1,6% (`FindBuffer` e `virtual_ranges`) por P3 e
P4. Com a trás limitando o quadro na cabana (35,4 ms), isso seria da ordem de 1 ms por quadro.

**Classe (7.9-D20 aceita):** P1 é contrato (ordem de publicação entre threads), com commit e teste próprios; P2 a P4 são
localizadas. A peça inteira passa por esta rodada de revisão; só os [B] voltam.

**O que derrubaria:** uma entrada do cálculo fora da chave (o teste de sequência igual com e sem memo pega a que o falso
modela; a leitura do codador, as outras); uma escrita na tabela fora de `Map`, `MapSparse` e `Unmap` (hoje só eles chamam
`PageTableOp` e `BigPageTableOp`, verificado em `memory_manager.cpp`); acertos baixos na rodada (o memo não pagaria a
conferência).

#### 7.9.38 Parecer do delta CQ2 sobre `e0099dee` (revisor, 2026-11-13)

**Veredito:** aprovado. 7.9-B7 e 7.9-B8 fechados no desenho; [B] abertos no delta: nenhum.
Peça: 7.9.37, contra 7.9.36. A geração de P1 é contrato; os três memos de P2 a P4 têm dono na thread do cache.

P1 conserva a subida de entrada e acrescenta a de saída por escopo, antes de soltar o lock; o leitor guarda a geração
lida antes do cálculo. Isso impede que o resultado intermediário continue acertando depois de a alteração terminar,
como pediu B7, incluindo o cache `contiguous_runs`. Não transforma a consulta em snapshot atômico da tabela.

B8 agora tem resposta explícita: P3/P4 portam os memos da referência descritos no parecer anterior; P2 guarda nosso
cálculo nativo mais caro, e P5 só entra conforme medida posterior. Conferidos aqui `NativeStorageBinding`,
`BindGraphicsUniformBuffer`, `UpdateUniformBuffers`, `UpdateStorageBuffers`, `UpdateComputeStorageBuffers`,
`ChangeRegister`, `FindBuffer` e `DeviceContiguousSize`. A chave de P2 cobre os argumentos variáveis do cálculo;
as janelas/limites excluídos são fixados no cache/dispositivo. Resultado nulo não é guardado. O registro único de efeitos
nos dois caminhos atende D19; epoch após resolução, segmentos vazios no acerto e desligamento com fence exata são
necessários: `FindBuffer` realmente sincroniza escritas nesse modo. D20 foi incorporada com commit/teste próprios de P1.

- **[D] 7.9-D21: o teste puro de chaves não cobre os novos efeitos de P3/P4.** Alternativa: ampliar a extração/adaptador
  do `storage-cache-harness` também para os caminhos de uniform/resolução: uniform não mapeado vira nulo e conta, nunca
  acerta; um mapeamento posterior recupera o binding; desabilitar/religar e mudança de epoch invalidam; fence exata não
  pula a sincronização; acerto de storage limpa segmentos antigos. A mutação deve retirar o efeito na fiação real,
  além de alterar a igualdade da chave. A exigência geral de teste que falha sem a correção continua valendo no diff.
- **[D] 7.9-D22: o contador de geração não elimina a corrida preexistente da tabela.** P1 declara corretamente o limite:
  escritores e leitores ainda acessam entradas não atômicas sem exclusão comum. Logo, a prova pura é de invalidação do
  memo após publicação, não de ausência de data race nem de resultado coerente durante a mudança. Alternativa: manter
  esse limite no relato e não chamar P1 de conserto da sincronização da tabela; eventual correção pertence à camada de
  memória, sem multiplicar locks por consumidor. É preexistente e independente, não um bloqueio novo deste desenho.
- **[D] 7.9-D23: P5 tem um gatilho ainda qualitativo.** "Percursos continuarem altos" não fixa o critério. Alternativa:
  registrar chamadas e percursos por draw, acertos/faltas e percentual no perfil; decidir o investimento pelo custo que
  restar. Contagens por segundo entre partidas com draws diferentes não provam equivalência de efeitos; a comparação
  de P2 usa a sequência idêntica do harness, e a rodada normaliza por draw/cena.
- **Fora do diff:** nenhum bloqueante novo; 7.9-B6 continua no backlog como crítico deduzido independente.

**Rodou:** só leitura do delta e dos consumidores acima. A descrição da referência coincide com a conferência
registrada em 7.9.36; não foi reexecutado nem relido o fork nesta rodada. **Não rodou:** harness, TSan, mutações,
MSVC ou jogo: desenho sem código; os testes/medidas pedidos serão conferidos na entrega. Próximos ids: 7.9-B9/D24.

#### 7.9.39 Segunda leitura do delta CQ2 (re-revisão de 7.9.38, a pedido do usuário) sobre `661c7db` (revisor, 2026-11-13)

**Veredito:** aprovado, mantido. [B] abertos: nenhum. Leitura independente de 7.9.37 e do parecer 7.9.38 (`d6fa290`),
contra o código e contra o Fritchii `4f5c531` (o mesmo clone de 7.9.36). Não achei nada que 7.9.38 devesse ter
bloqueado.

- **P1 confere em todos os entrelaçamentos (verificado por raciocínio sobre o protocolo).** O contador só sobe. Um
  leitor que lê a geração enquanto qualquer escritor está dentro do escopo guarda um valor que a subida de saída desse
  escritor ultrapassa; um que lê antes de o escritor entrar é ultrapassado pela subida de entrada. Vale também sem o
  `command_map_mutex` e com dois escritores ao mesmo tempo. A tabela só muda por `PageTableOp` e `BigPageTableOp`, e só
  `Map`, `MapSparse` e `Unmap` as chamam (verificado em `memory_manager.cpp`).
- **A descrição da referência em 7.9.37 confere** com o que li em 7.9.36: `map_serial` no fim das duas funções de
  tabela, os dois memos e a ordem de leitura do serial e da época, o cache de `MaxContinuousRange` de 1.024 entradas e
  o de tradução de 2.048 (`CacheSize`, verificado agora).
- **P3 e P4 conferem com o nosso código.** `FindBuffer` no acerto só faz a espera do modo de fence exata, que o desenho
  desliga; fora isso é leitura da tabela de páginas do cache. `ResolveMultiRangeStorage` depende de `virtual_ranges`
  (mapeamento, coberto pela geração) e de `is_written` (na chave). `DeleteBuffer` já zera o `buffer_id` nas posições do
  canal atual e o único `slot_buffers.erase` está nele (verificado), então a época cobre o resto.
- **A "mudança de resultado" de P4 não deve aparecer em jogo (verificado no caminho, hipótese no efeito).** Hoje o
  `optional` vazio é desreferenciado; `FindBuffer` devolve `NULL_BUFFER_ID` para endereço de dispositivo zero, que é o
  que o binding nulo de P4 dá. O ganho é sair do comportamento indefinido e ter contador.
- **[D] 7.9-D24: nenhuma forma de conferir os memos em jogo.** O desenho tira a chave de experimento da referência
  (os memos são exatos, logo não são escolha de comportamento), e a prova de igualdade fica só no harness, com o falso.
  Se um memo acertar errado num jogo, o sintoma é imagem errada sem pista. Alternativa: um modo de conferência atrás de
  uma chave de diagnóstico que já existe (por exemplo uma parte do `EDEN_LIST_DIAG`, ou as estatísticas): no acerto,
  recalcula e compara, conta as diferenças na linha `Native storage bindings` e escreve a primeira. Custa o cálculo
  antigo, só com o modo ligado, e serve na primeira rodada do Windows. É o "verificador por amostragem" que
  `AGENTS.md` 8 lista como ainda inexistente, no menor tamanho possível.
- **[D] 7.9-D25: a premissa de P4 merece uma linha no relato.** No yuzu o binding de uniform é feito na escrita do
  registrador e o `buffer_id` já persiste entre draws (`UpdateUniformBuffers` pula o que está resolvido). O memo só
  rende quando o jogo religa o mesmo endereço a cada draw, que é o que o perfil mediu no Ocarina (27% das traduções).
  Alternativa: o contador de acertos de P4 separado do de P2 e P3, e o FE como controle (se ele não religa, o acerto
  dele fica perto de zero e o custo é a comparação da chave).

**Rodou:** só leitura (`buffer_cache.h`: `BindGraphicsUniformBuffer`, `UpdateUniformBuffers`, `UpdateStorageBuffers`,
`FindBuffer`, `ResolveMultiRangeStorage`, `DeleteBuffer`; `memory_manager.cpp`; `memory_manager.cpp` do Fritchii).
**Não rodou:** nada; é desenho sem código. Próximos ids: 7.9-B9 e 7.9-D26.

#### 7.9.40 CQ2: desenho fechado (planejador, 2026-11-13)

O desenho é 7.9.37, aprovado em 7.9.38 e 7.9.39, com estas decisões sobre as deixas:
- **7.9-D21 aceita:** os casos de P3 e P4 entram pela extração do `storage-cache-harness` na fiação real (uniform não
  mapeado vira nulo e conta; mapear depois recupera; época e geração invalidam; fence exata não pula a sincronização; acerto
  de storage limpa os segmentos), com mutação na fiação, além do cabeçalho de chaves.
- **7.9-D22 aceita:** P1 é dito como invalidação do memo depois da publicação, não como conserto da corrida da tabela.
- **7.9-D23 aceita:** os contadores novos saem por draw (chamadas, acertos, faltas, percursos de `DeviceContiguousSize`), e a
  rodada compara por draw na mesma cena.
- **7.9-D24 aceita:** modo de conferência atrás de `EDEN_BACK_THREAD_STATS=2` (chave que já existe; `env-switches.md` diz
  o que ela passa a fazer): no acerto, recalcula, compara, conta as diferenças na linha `Native storage bindings` e escreve
  a primeira. Sem o modo, nada disso roda.
- **7.9-D25 aceita:** contador de acertos de P4 separado dos de P2 e P3; o FE é o controle.
- **Ordem dos commits:** P1, P2, P3, P4, cada um com o seu teste. Classe: P1 contrato, P2 a P4 localizadas.

#### 7.9.41 Relato: CQ2 implementado (subagente codador, conferido só pelo planejador; 2026-11-13; `bbf5e420`, `68b2dd9c`, `85ca0973`, `15edb3fc`)

**Sem revisão do revisor (autorização do usuário, `native-shader-gaps.md` S15.69): pendente antes do `main`.**

- **P1 `bbf5e420`:** `video_core/map_generation.h` (contador e escopo de mudança); `Map`, `MapSparse` e `Unmap` abrem o escopo
  depois do lock; os leitores leem por `Read()`. Sem desvio do desenho.
- **P2 e D24 `68b2dd9c`:** memo do binding nativo de storage por posição; o cálculo virou `ComputeNativeStorageBinding`, sem
  efeitos, e `ApplyNativeStorageEffects` é o ponto único (estatísticas, corte, nulo) nos dois caminhos. Contadores por draw
  novos na linha `Native storage bindings`. `EDEN_BACK_THREAD_STATS=2` recalcula cada acerto, compara, conta e avisa o
  primeiro. Dois desvios pequenos: `GetMemoryLayoutSize` foi para dentro do caminho nativo (o acerto o pula), e o `ASSERT`
  do endereço desalinhado nomeia o `gpu_addr` em vez do `cbuf_index`.
- **P3 `85ca0973`:** memo da resolução de storage (porte do Fritchii `4f5c531`), `binding_epoch` em `ChangeRegister`.
- **P4 `15edb3fc`:** memo de uniform (porte), com a mudança declarada do uniform não mapeado (nulo, contador, aviso).
- **Rodou (subagente):** `storage-cache-harness`, 20 casos: 421, 467 e 474 asserções (estatísticas desligadas, ligadas e
  conferência), opt e ASan+UBSan, sementes 1, 11 e 12; 131 mutações, todas derrubadas por asserção; `msvc-check` 0 achados
  em 8 arquivos; os gabaritos de `buffer_cache.h` instanciados à mão num `clang -fsyntax-only` (o `msvc-check` não vê corpo
  de gabarito). **Conferência do planejador:** leitura do diff de `map_generation.h`, `memory_manager.cpp` e dos três
  caminhos de acerto em `buffer_cache.h` contra 7.9.37 e 7.9.40.
- **Fora do harness (dito pelo subagente):** o campo canal da chave de P3, o contador de percursos em `memory_manager.cpp`, e
  a ordem "subida de saída antes de soltar o lock" (só leitura).
- **Não compila na nuvem:** gabaritos de `buffer_cache.h`/`buffer_cache_base.h`, `memory_manager.cpp`,
  `back_thread_stats.cpp`, `gl_buffer_cache.cpp`.
- **Rodada:** `windows-pending.md`, linha "CQ2".

#### 7.9.53 Parecer dos diffs CQ2 e M17 sobre `84d19a3` (revisor, 2026-11-14)

**Veredito:** CQ2 `aprovado`; M17 fases 1 e 2 `bloqueado`. [B] novo aberto: **7.9-B9**.
Peças independentes: CQ2, fechamento 7.9.37/7.9.40, relato 7.9.41; M17, desenhos 7.9.42,
7.9.46/7.9.48/7.9.50, relatos 7.9.43/7.9.47/7.9.49/7.9.51, SHAs finais em 7.9.52.

- **[B] 7.9-B9: a identidade de candidato ignora o banco de constant buffer.** (Verificado)
  `global_memory_to_storage_buffer_pass.cpp:789-796`, `Track::add_candidate`, compara somente `offset` e
  `indirect`. `Select` entre entradas de tabelas em `cb0[0x120]+8` e `cb1[0x120]+8` perde uma das entradas;
  os holders continuam presentes e `untracked_global_accesses` não acusa a perda. O shader não tem o buffer
  correspondente para o ramo perdido, podendo ler zero ou atingir outro candidato. A comparação sem índice
  é herdada para ponteiros diretos, mas **M17 a usa para entradas novas**; portanto bloqueia este diff, não é
  uma exigência de reabrir o resto do rastreio. No R7 do `tempo`, o mesmo ponto está em
  `global_memory/address_tracking.cpp`, `Track`.
  **Fecha quando:** a deduplicação preserva toda a identidade `(index, offset, indirect)`, com caso de IR que
  escolha entradas de bancos diferentes no mesmo offset, leitura e escrita, mantenha as duas e continue global;
  a mutação que omite o banco derruba asserção. Não escolhe mecanismo além dessa invariante. A correção altera
  saída de tradução: atualizar a revisão/cache vigente na árvore em que for aplicada.
- **CQ2 aprovado por leitura:** P1 sobe geração antes/depois sob o lock já existente; P2 reaplica os mesmos
  efeitos no acerto; P3 mantém época do cache e não evita fence exata; P4 só conserva binding ainda igual e
  uniform não mapeado vira nulo contado. `EDEN_BACK_THREAD_STATS=2` recalcula o acerto e o cálculo vence.
  Relato de 20 casos/131 mutações conferido, não repetido. A geração não conserta a corrida herdada da tabela.
- **M17, restante conferido:** entradas estruturais incluem holder; acesso por entrada continua global;
  holder/entrada nula têm motivo; limites antes do `static_vector`; ordem determinística de orçamento;
  base phi resolvida depois da coleta; limite 128 só no compute Vulkan; duas metades da máscara percorridas
  em ordem; uso das máscaras/posições nos quatro pipelines conferido. Não há [B] novo independente nesses pontos.
- **[D] 7.9-D26:** custo de 66–106 bindings e roteamento linear por acesso ainda sem medida de jogo. A/B contra
  `direct` e volume de dispatches largos, junto da rodada já prevista; nenhuma afirmação de ganho antes dela.
- **[D] 7.9-D27:** a leitura da entrada no guest pela ligação e no holder do host pelo shader, o resto sincronizado
  uma vez por quadro e a palavra depois do array continuam limitações declaradas, não exatidão provada. A política
  permite recuar; zero no contador de entrada escrita pela GPU não prova equivalência de todos os valores.
- **Fora do diff:** 7.9-B6 continua item crítico separado, não foi corrigido nem declarado resolvido por esta revisão.

**Rodou:** sonda nova contra passe real, 1 caso / 2 asserções, uma falha; controle com só o banco acrescentado na
comparação, 1 caso / 2 asserções passam. Motivo, receitas e saídas em `history/reviewer-2026-11-14.md` 2.1.
**Não rodou:** harnesses/mutações/sanitizers/corpus já relatados, sem suspeita sobre as contagens; backend,
`buffer_cache.h`, pipelines, MSVC, jogo e A/B. As sondas não medem execução de GPU. Próximos ids: 7.9-B10/D28.

#### 7.9.54 7.9-B9: fechamento do planejador, identidade completa do candidato (planejador, 2026-11-14; sobre `c6fb0b1`)

- **Problema (verificado):** `ir_opt/global_memory_to_storage_buffer_pass.cpp`, `Track`, lambda `add_candidate`: `same`
  compara `offset` e `indirect` e deixa `index` de fora, embora `StorageBufferAddr` tenha os três e a comparação padrão
  (`operator<=>`) os use. Dois candidatos de bancos diferentes no mesmo deslocamento viram um; o segundo some sem contador.
  A sonda do revisor (`history/reviewer-2026-11-14.md` 2.1) é relato dele; o planejador conferiu a causa por leitura.
- **Decisão:** o [B] é aceito, sem contestação. A identidade passa a ser a do tipo inteiro (`index`, `offset`,
  `indirect`), **também para ponteiro direto** (`indirect == ~0U`), e não só para as entradas de M17: a omissão do banco no
  ponteiro direto é o mesmo defeito, só sem ocorrência conhecida (`AGENTS.md` 5.2), e dois caminhos de comparação
  seriam conhecimento duplicado. Consequência declarada: um acesso que hoje fica com um candidato direto e é rebaseado
  num storage buffer estático passa, quando houver outro banco no mesmo deslocamento, a dois candidatos e a acesso global
  com roteamento (o caminho que já existe para vários candidatos). Hipótese do planejador: nenhum programa do zip cai
  nisso; **a medida abaixo decide**, e o relato lista os programas que mudarem.
- **Mecanismo:** (1) `same` compara o `StorageBufferAddr` inteiro (a igualdade do próprio tipo, sem lista de campos à
  mão); o comentário acima da lambda deixa de dizer que o índice não é comparado. (2) O codador confere os outros pontos
  do passe e do backend que identificam candidato, entrada ou holder (deduplicação de `table_entries`, `array_slots`,
  `phi_bases`, a inserção do holder em `info.set`, o roteamento por acesso) e diz no relato, com símbolo, quais já usam o
  banco; um que não use é o mesmo [B] e entra no mesmo commit. (3) `CACHE_VERSION` sobe em `vk_pipeline_cache.cpp` e
  `gl_shader_cache.cpp` (a saída da tradução muda; `AGENTS.md` 11).
- **Dono, thread e lifetime:** não muda.
- **Não muda:** o orçamento de bindings e a ordem dele; a política `native_table_pointers`; quem não é nativo (o viés
  NVN devolve um candidato só); a regra "acesso por entrada continua global".
- **Testes:** em `src/tests/video_core/native_shader.cpp`, junto dos casos de tabela (`LoadTableEntry`, `TABLE_HOLDER`):
  compute que escolhe por `Select` entre a entrada `+8` de `cb0[TABLE_HOLDER]` e a de `cb1[TABLE_HOLDER]`, com leitura
  e com escrita: as duas entradas e os dois holders declarados, a escrita marcada nas duas, o acesso global, nenhum
  acesso não rastreado. Um caso irmão com ponteiros diretos de `cb0` e `cb1` no mesmo deslocamento. Mutação: tirar
  `index` da comparação derruba os dois por asserção.
- **Medidas e validação:** `ir_suite.sh` com o filtro dos casos de storage e de tabela, caso a caso contra a base; o
  caso oculto do zip (`[.native-shader-captured]`, com `EDEN_NATIVE_INFO_REPORT`) antes e depois: número de programas
  cujo conjunto de storage muda (esperado 0; qualquer outro número vai listado). `msvc-check` sobre a entrega. Windows:
  nenhuma partida própria; entra no build da primeira linha de `windows-pending.md`, que passa a ter este commit como
  ponto de build e o cache de shaders refeito.
- **R7 do `tempo`:** o mesmo reparo é devido em `global_memory/address_tracking.cpp` quando a branch for rebaseada sobre
  o `dev`; é de quem cuida da branch (`handoff-branch.md` de lá), não desta entrega.
- **Deixas:** 7.9-D26 e 7.9-D27 ficam como o parecer as deixou: a medida de custo vai na rodada já prevista e as
  limitações continuam declaradas em 7.9.46.
- **Pare se:** a medida no zip mostrar programa que perde binding por orçamento depois da correção, ou se a correção
  pedir mudança no backend além da identidade.

#### 7.9.55 Relato: identidade completa do candidato de storage, 7.9-B9 (codador, 2026-11-14; `c8b4e9f..c6a54c8`)

Um commit (`c6a54c8`), pelo fechamento 7.9.54. Classe localizada; nenhuma lacuna de contrato.

- **O que mudou (verificado):** `ir_opt/global_memory_to_storage_buffer_pass.cpp`, `Track`, lambda `add_candidate`: `same`
  passou a ser `o == result`, a igualdade do próprio `StorageBufferAddr` (índice, deslocamento e `indirect`), para ponteiro
  direto e para entrada de tabela; o comentário acima da lambda foi reescrito. `CACHE_VERSION` do Vulkan 46 para 47
  (`vk_pipeline_cache.cpp`, com a linha de histórico) e do OpenGL 24 para 25 (`gl_shader_cache.cpp`; o comentário que
  espelha o número do Vulkan dizia 45, atrasado desde o 46, e agora diz 47). Nada mais foi tocado.
- **Os outros pontos de identidade (verificado, por leitura, nomes de símbolo):** já usam o banco: `StorageBufferAddr` com
  `operator<=>` padrão (ordem e igualdade do `info.set`, `info.writes`, `info.set.contains/find/index_of`);
  `CollectPointerSlots` (`std::ranges::find(slots, pointer)` e o teste de `phi_bases`, que compara `other.index`);
  `DynamicTableEntries` (`std::ranges::find(entries, entry)`, entrada com `.index`); `ResolvePhiBases`
  (`array.index == phi_base.index`, `declared_slots`/`declared_entries` por valor inteiro); `BindPhaseTwoCandidates`
  (`info.set.contains`, o holder montado com `.index = entry.index`); `CollectStorageBuffers` (o holder inserido em
  `info.set` com `.index = candidate.index`); `MeetsBias` (`storage_buffer.index == bias.index`); `JoinStorageInfo`
  (compara `cbuf_index`, `cbuf_offset`, `count` e `indirect_offset`); no backend, `spirv_emit_context.cpp`,
  `table_entry_address` acha o holder por `cbuf_index`, `cbuf_offset` e `indirect_offset == ~0U`. Nenhum omitia o banco;
  o único era o `add_candidate`. O roteamento por acesso no backend lê os descritores do `info`, que já os traz com o banco.
  Backend GLSL: só vi que `glsl_emit_context.cpp` itera `storage_buffers_descriptors`; GLASM não li (hipótese: não deduplica por conta própria).
- **Harness:** `sh tools/native-shader-harness/ir_suite.sh`, GCC, `-O0`, Catch2 3.4.0. Filtro `[storage-table],[storage-array]`:
  base `c8b4e9f` 12 casos / 197 asserções, entrega 14 / 267, tudo passa. Filtro completo de armazenamento
  (`[storage-table],[storage-array],[storage-ranges],[storage-untracked],[storage-write-extent]`): base 25 casos / 1069
  asserções, entrega 27 / 1139, tudo passa (os 2 casos novos e 70 asserções são a única diferença; nenhum caso existente
  mudou de resultado).
- **Casos novos** (`native_shader.cpp`, junto de `LoadTableEntry`/`TABLE_HOLDER`; helper `LoadTableEntryIn` com o banco):
  "Candidates of two constant buffers at the same offset are two candidates, table entries" (`Select` entre a entrada `+8`
  do holder de cb0 e a de cb1, leitura e escrita: 4 descritores na ordem entrada/holder por banco, escrita só nas entradas,
  nenhum acesso não rastreado, o acesso continua global, 2 `LoadStorage64` dos holders) e "... direct pointers" (`Select`
  entre `cb0[0x120]` e `cb1[0x120]`: 2 descritores, escrita marcada nos dois, acesso global, nenhuma troca por `LoadStorage32`).
- **Mutação (verificada):** voltar a comparação a `offset` e `indirect` derruba os dois casos por **asserção**: o de tabelas
  em `REQUIRE(descriptors.size() == 4)` (3 == 4) e o de ponteiros diretos em `REQUIRE(descriptors.size() == 2)` (1 == 2);
  2 de 2 derrubadas, 71 asserções no filtro `[storage-table]`, 2 falhas. Sem a mutação, 0 falhas. Mutação desfeita (o arquivo
  do passe foi comparado byte a byte com a cópia boa).
- **Medida no corpus (medido, uma execução por braço, determinística):** `docs/dumps/shaders.zip` extraído fora do
  repositório (8524 arquivos), caso oculto `[.native-shader-captured]` (`NATIVE_IR_TEST=native_shader_captured.cpp`,
  `EDEN_NATIVE_SHADER_FIXTURES`, `EDEN_NATIVE_INFO_REPORT`), no `c8b4e9f` e na entrega. O relatório de informação não traz os
  descritores de storage; acrescentei **só em cópias de trabalho dos dois braços, fora do commit**, ao fim de cada linha, a
  contagem e a lista `índice:offset:indirect:count:is_written` de `storage_buffers_descriptors`. Resultado: **1766 programas
  traduzidos em cada braço (894 sem storage, 872 com), relatórios idênticos byte a byte depois de ordenados: 0 programas
  mudam o conjunto de storage** (nem a lista, nem `untracked_global`, nem `dropped`). Nenhum programa perde binding por
  orçamento, então a condição "Pare se" não vale. Hipótese do planejador confirmada neste corpus. O caso oculto termina com
  1 de 3 casos falhando **nos dois braços, com a mesma saída** (14 de 206 computes recusam com "constant read the emulator did
  not make", antes de chegar ao relatório; o fragmento/vértice terminam com 833 e 713 traduzidos): é defeito herdado do
  caso oculto neste ambiente, não da entrega; não investiguei a causa.
- **msvc-check:** `sh tools/msvc-check/run.sh c8b4e9f` sobre a entrega inteira (3 commits, incluindo o commit de ferramenta):
  `msvc-check: 4 file(s): 4 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s); 0 non-C++ file(s) out of scope; 0 informational C4244 line(s)`.
- **Não compilou na nuvem:** `vk_pipeline_cache.cpp` e `gl_shader_cache.cpp` (só uma constante e comentário; passaram pelo
  `msvc-check` como `checked`, que analisa a sintaxe, não o link). O passe e o teste compilam e rodam no harness.
- **Só o Windows confirma:** que o cache de shaders refeito (versão 47) abre e que os jogos de referência traduzem como antes
  (no corpus do Ocarina nenhum programa mudou; Pokopia/FE/Bananza não têm dumps neste zip). Sem partida própria, como o
  fechamento manda: entra no build da primeira linha de `windows-pending.md`.
- **Custo esperado:** nenhum caminho por draw, report ou dispatch tocado; é uma comparação a mais por candidato na tradução
  (uma vez por programa).
- **Lacunas locais decididas:** o comentário de espelho do GL passou a citar 47 e o `CACHE_VERSION` do GL subiu 1 (24 para
  25), não para o número do Vulkan, porque as sequências são independentes; o helper `LoadTableEntryIn` fica no namespace
  anônimo dos casos novos, em vez de ampliar `LoadTableEntry` (que tem muitos chamadores); o caso das tabelas escolhe pelo
  endereço baixo por `Select` e usa a palavra alta da primeira entrada, como o caso vizinho "an address from either of two entries".
- **Parei por:** fim da entrega.

#### 7.9.56 7.9-B9: leitura do planejador, rebase sobre `07c6dae` e integração no `dev` (planejador, 2026-11-14)

- **Leitura (verificado):** o diff de 7.9.55 faz o que 7.9.54 fechou: `add_candidate` compara o `StorageBufferAddr`
  inteiro; os outros pontos de identidade já usavam o banco (lista do relato, não refeita pelo planejador).
- **Rebase.** Entre o fechamento e a integração o `dev` recebeu a refatoração R1 a R7 (`07c6dae`): `Track` mudou para
  `ir_opt/global_memory/address_tracking.cpp` e os dois `CACHE_VERSION` passaram a ser base mais
  `Shader::TRANSLATION_REVISION` (`shader_recompiler/translation_revision.h`). O planejador rebaseou a entrega e
  resolveu o conflito de forma mecânica: a mesma linha no arquivo novo, e a revisão da tradução de 7 para 8 no lugar
  dos dois números (dá os mesmos 47 e 25 que o relato cita). **Os SHAs de 7.9.55 são os de antes do rebase;**
  correspondência: `c8b4e9f` → `1fff621`, `c6a54c8` → `4a07a34` (7.9-B9), `5f52e5a` → `f3b3b80` (S16-B1), `e767b8f` →
  `bd9b10c`. Com isso o reparo que 7.9.54 deixava devido na branch da refatoração está feito aqui.
- **Refeito na árvore rebaseada (relato de subagente, contagens conferidas contra 7.9.55):** `ir_suite.sh` com
  `[storage-table],[storage-array]`, 14 casos / 267 asserções; os cinco tags de storage, 27 / 1139; os dois casos novos,
  2 / 70; a mutação em `address_tracking.cpp` derruba os dois por asserção (`descriptors.size() == 4` e `== 2`);
  `msvc-check` sobre `07c6dae`: 3 de 3 conferidos, 0 achados. **Impressão digital da tradução**
  (`fingerprint.sh check`): revisão 7 → 8, cache do Vulkan 46 → 47, **0 programas com outra saída** em 1.766 módulos;
  o arquivo `docs/dumps/translation.fingerprint` foi regenerado (`a95d044`, só as duas linhas de cabeçalho mudam).
  Isso confirma, com o backend real, a medida de 7.9.55 feita com remendo local.
- **Os 14 computes que o caso oculto recusa** ("constant read the emulator did not make") são os de 7.9.47, já
  conhecidos e parte da impressão digital; não são achado novo.
- **Não rodou:** MSVC, jogo, A/B. **Sem parecer do papel revisor:** delta pedido em `inbox/reviewer.md`, item 25.

#### 7.9.57 Parecer do delta da identidade dos candidatos integrado (revisor, 2026-11-14; `9fb206d`)

**Veredito:** **7.9-B9 fechado**, M17 fases 1/2 `aprovado`, com Windows/custo ainda pendentes. CQ2 conserva seu aceite.
(Verificado por leitura) `global_memory/address_tracking.cpp`, `Track::add_candidate`, usa `o == result`: o tipo compara
índice, offset e indirect. O reparo também vale para ponteiros diretos; não ficou uma segunda comparação antiga no
arquivo movido pelo R7. `JoinStorageInfo`, conjuntos e ligação de holder mantêm o banco. Revisão compartilhada 8 dá
Vulkan 47/OpenGL 25; o fingerprint guardado foi atualizado na árvore integrada.

Relatos 7.9.55/56 conferidos contra implementação e casos novos: tabelas e ponteiros diretos entre bancos, leitura e
escrita, globais preservados e mutação sem banco; 27 casos/1.139 asserções e mutação dos dois casos no rebase, relato do
planejador/subagente; fingerprint com 0 programas alterados no corpus. Não repetidos. **7.9-B6 continua crítico
independente** e as deixas D26/D27 continuam como em 7.9.53.

**Rodou:** só leitura do delta integrado, testes e relatos. **Não rodou:** harness/corpus/mutações já relatados, MSVC,
GPU, jogo ou A/B. A revisão estrutural está em `history/reviewer-structure-2026-11-14.md`, G06/G09; a falha nova do
cache de objetos R1-B2 não invalida retroativamente um relato que usou pastas separadas. Próximos ids: 7.9-B10/D28.

#### 7.9.57 Ocarina não passa da carga do save em `d1930fc`: análise da partida `093557` (planejador, 2026-11-14)

Rodada: `docs/logs/2026-11-14-carga-d1930fc/`, uma partida, `base`, Ocarina. É o primeiro build do usuário depois de
`7dc0cfc8`: traz a fase 2 de M17 (7.9.46 a 7.9.52), a ordem das escritas de compute, R1 a R7 e 7.9-B9.

- **O que a partida mostra (medido, uma partida):** até os 42 s o jogo roda (40 a 60 FPS nas janelas do menu). Depois, no
  CSV, quadros de **27,7 s, 27,1 s e 19,4 s**, e 41 s sem nenhum present até a parada forçada aos 147 s. Cada parada
  começa logo depois das linhas de tradução de um dos quatro computes que a fase 2 passou a rastrear: `e28a0a96482ffe9c`
  aos 42,78 s, `c98a0371caf8c2c2` aos 69,96 s, o seguinte aos 98,6 s, o quarto aos ~117,7 s. Nos relatórios desses
  trechos a thread do Vulkan está 90% a 99% ocupada com 0 a 11 submissões/s e `record to submit` máximo de 26 s.
- **Mecanismo (verificado no código):** `vk_compute_pipeline.cpp`, `ComputePipeline::Configure`, grava um comando que
  espera `build_condvar` enquanto o pipeline não está construído; a espera roda na thread do Vulkan, que por isso
  aparece ocupada e não submete nada.
- **Causa (hipótese, forte):** o tempo de compilação desses quatro módulos no driver. Na nuvem, a impressão digital os
  emite com 0,84 a 1,14 MB de SPIR-V e 17,5 a 19,9 mil instruções de IR cada (`/tmp/native-fp/run/spv` da sessão;
  relato de ferramenta, não do driver). É o custo que 7.9-D26 deixou sem medida: o roteamento linear de cada acesso
  global por 66 a 106 candidatos. O log não tem o tempo de `vkCreateComputePipelines`; a atribuição é pela coincidência
  de quatro em quatro.
- **O que não é:** 7.9-B9. Os descritores novos em `cb3` (`0x650` em diante, passo 16) são os slots do array de
  ponteiros da fase 2 (declaração estrutural, sem poda por mapeamento); a comparação por banco não muda slot de array.
  Vários desses slots não são ponteiros neste draw (`gpu_addr=0x3f8000003f800000`, `0x8d`): ligam nulo, contado
  (`null so far: unmapped 376`), como 7.9.46 declarou. Os dois `assert false` de `memory_manager.cpp` (leitura de GPU
  não mapeada) aparecem junto e ficam por investigar; não param o jogo no `Release`.
- **Estado do item:** a fase 2 de M17 continua `aprovado` no parecer, e **a validação no Windows falhou** na carga do
  Ocarina (prioridade 1 de `AGENTS.md` 1: impede chegar ao jogo). **Contorno sem recompilar:** `EDEN_POLICY=native_table_pointers=direct` (só a fase 1), com o cache de shaders
  fora do lugar.
- **Próximo passo, nesta ordem:** (1) a partida de confirmação (`windows-pending.md`, primeira linha): com `direct` a
  carga passa? (2) se passar, o padrão volta a `direct` no `dev` (mitigação declarada, 4.1: o rápido que roda) e a fase
  2 fica selecionável; (3) desenho do roteamento compacto (uma função por tipo de acesso, ou um laço sobre uma tabela de
  bases e tamanhos, em vez da cadeia embutida em cada acesso), com a medida do tamanho do módulo na nuvem como critério
  antes de pedir partida; (4) tempo de construção de cada pipeline no log (linha por pipeline acima de um limiar), para
  a próxima vez não depender de coincidência.
- **O que derrubaria a hipótese:** a carga travar igual com `direct`.

#### 7.9.58 A carga do Ocarina passa: partidas `101435` (`direct`) e `101549` (`base`) em `d1930fc` (planejador, 2026-11-14)

Rodada: `docs/logs/2026-11-14-carga-d1930fc/`, as duas partidas novas, uma por braço, Ocarina, cache de shaders no
lugar (o que a `093557` deixou). O usuário relata que "agora carregou".

- **Medido (uma partida por braço):** as duas chegam à cena 3D. `101435`, `native_table_pointers=direct`: maior quadro
  2,29 s, 18,4 FPS na janela de 55 a 75 s, 2.754 draws por quadro, 16,5 µs de trás por draw. `101549`, padrão (`bind`):
  maior quadro 1,24 s, 19,2 FPS na janela de 42 a 58 s, 2.565 draws por quadro, 16,8 µs por draw. Os draws por quadro
  diferem 7%: **os dois FPS não são comparáveis** e não dizem nada sobre o custo da fase 2 (7.9-D26 continua sem
  medida).
- **A hipótese de 7.9.57 se mantém, mais forte (ainda hipótese):** o que a derrubaria era a carga travar com `direct`,
  e não travou. E com `bind` os mesmos quatro computes (`e28a0a96482ffe9c`, `c98a0371caf8c2c2`, `46ead977825609d9`,
  `a4a5ce9a34962bfd`) aparecem traduzidos aos 4,9 a 5,1 s do log, na carga do cache de pipelines, com o primeiro present
  aos 13,2 s: sem as paradas de ~27 s. É o que se espera se o custo era a primeira compilação no driver, que guarda o
  resultado. Coerente também com a `093557`: o PANIC do `prepo:u` (O1i, acontece em toda partida na entrada da cena)
  saiu lá aos 147,7 s, no instante da parada forçada: o jogo tinha acabado de passar da carga.
- **Decisão:** o padrão continua `bind`. O defeito que fica é **a primeira carga com o cache do driver frio**: ~27 s por
  compute da fase 2, quatro vezes. Que isso aconteça só uma vez por máquina e por versão de driver é **hipótese** sobre
  o cache do driver (ponto do revisor, 2026-11-14): nenhuma partida repetiu o cache frio. Sai da prioridade 1 (o jogo chega à
  cena) e fica como item de velocidade da carga, atrás da imagem. Voltar o padrão a `direct` não se justifica sem saber o
  que a fase 2 muda na imagem; **falta o relato do usuário sobre a imagem** nos dois braços (folhagem, névoa, a sombra
  que pisca), que é o que a primeira linha de `windows-pending.md` pergunta.
- **Defeito novo, só com `bind` (medido):** 453 linhas `memory_manager.cpp: assert false` na `101549` (15 a 20 por
  segundo na cena) e nenhuma na `101435`. São leituras de memória de GPU não mapeada feitas pela ligação de storage
  nativo (`buffer_cache.h`, as três leituras `gpu_memory->Read<u64>` junto de `ApplyNativeStorageEffects`: o ponteiro
  do slot, a entrada da tabela e a palavra seguinte), quando o slot declarado pela fase 2 não é ponteiro neste draw. O
  binding vira nulo e é contado, mas a leitura passa antes pelo `ASSERT` de `MemoryManager::Read`. No `Release` não
  para o jogo; suja o log e esconde um `assert` de verdade. **Item aberto (localizada):** conferir o mapeamento antes
  de ler e contar no motivo de nulo que já existe (`table entry unmapped` está em 0 enquanto os asserts são 453).
- **Fila que decorre:** (1) o relato de imagem do usuário; (2) a correção das leituras não mapeadas; (3) o tempo de
  construção de cada pipeline no log, acima de um limiar; (4) o roteamento compacto, com o tamanho do módulo medido na
  nuvem, para a primeira carga. Nenhum dos três últimos tem pedido ainda.
- **O item (3) já existe na branch `speed` e não se pede de novo** (aviso do planejador de lá, 2026-11-14; conferido:
  `b1456cd2..3ee5b043` estão em `origin/speed`, descritos em `docs/speed-round.md` V4.3 a V4.5 de lá). O V4 mede a
  espera da thread do Vulkan por compute não construído, que é o mecanismo de 7.9.57, e o tempo do driver por
  pipeline: linha `[Shaders] load:` na carga, `Shader builds:` no relatório periódico e `[Shaders] slow:` acima de 50 ms.
  Chega ao `dev` quando a `speed` vier; até lá a hipótese de 7.9.57 continua sem o tempo do driver medido.
- **Encaixe dessas linhas nos níveis do relatório** (`back-thread-split-plan.md` 3.29; sugestão do planejador da
  `speed`, aceita): grupo novo `shaders`, com `Shader builds:` no nível médio; `[Shaders] slow:` em qualquer nível (são
  raras: acima de 50 ms, no máximo 200 por partida); `[Shaders] load:` sempre. Quem fizer o rebase da `speed` sobre o
  `dev` aplica isso, e acerta o `perf_report.py`, que as duas linhas de trabalho mudam.

#### 7.9.59 Slot de storage em memória não mapeada: desenho curto e fechamento (planejador, 2026-11-14; sobre `54cc92c`; sem parecer do revisor, por ordem do usuário de fechar o `dev`)

- **Problema (verificado no código, medido no log):** `buffer_cache.h`, `StorageBufferBinding`, começa por
  `gpu_memory->Read<u64>(ssbo_addr)`, a palavra do slot no constant buffer (`endereço do cbuf + deslocamento`).
  `MemoryManager::Read` faz `ASSERT(false)` e devolve zero quando o endereço não está mapeado. Com a fase 2 de M17 os
  slots são declarados pela estrutura do programa, sem perguntar se existem neste draw: na partida `101549` isso dá 453
  asserts (15 a 20 por segundo na cena), e o zero lido é contado como `table holder null` (1.622 no fim da partida),
  **o motivo errado**. A entrada da tabela já é lida só quando mapeada (`table_entry.h`, `ResolveTableEntry`); o slot
  não. O mesmo vale para a segunda leitura do caminho NVN (`ssbo_addr + 8`).
- **Mecanismo:** (1) `MemoryManager` ganha uma leitura que não afirma: `TryRead<T>(addr)`, com o mesmo corpo de `Read`
  (inclusive o ramo do syncpoint) devolvendo vazio no lugar do `ASSERT`; `Read` passa a ser `TryRead` mais o `ASSERT`,
  para ninguém mais mudar de comportamento. (2) `StorageBufferBinding` lê o slot com `TryRead`; sem valor, o binding é
  nulo com um **motivo novo**, `NativeStorageNull::SlotUnmapped` ("a palavra do slot no constant buffer não está
  mapeada"), contado e avisado pelo caminho que os outros motivos já usam (`ApplyNativeStorageEffects`). (3) A segunda
  leitura do caminho NVN usa `TryRead`; sem valor vale zero, como hoje, e conta no mesmo motivo. (4) A decisão "slot sem
  valor vira nulo com este motivo" mora num cabeçalho puro ao lado de `ResolveTableEntry`, para o harness.
- **Custo:** nenhuma consulta a mais por binding (a leitura de hoje já faz a mesma busca de página); é caminho por
  binding de todo jogo, por isso o relato diz o que mudou nele linha a linha.
- **Texto que muda:** a linha `Native storage bindings` ganha o motivo novo em `null so far`; o `perf_report.py`
  (padrões de `null so far` das linhas `health`), o bloco `[Health]` (`native_null_*`) e os testes que conferem a lista
  de motivos acompanham.
- **Não muda:** o que é ligado quando o slot está mapeado; o memo de CQ2; `Read` para todos os outros chamadores.
- **Não fazer:** conferir o deslocamento do slot contra o tamanho do constant buffer (a "palavra além do fim do array"
  de 7.9-D27): é outra decisão, com risco de mudar jogo que hoje roda.
- **Testes:** no `storage-cache-harness`: slot não mapeado dá binding nulo com o motivo novo e **não** conta `table
  holder null`; slot mapeado com zero continua `table holder null`; slot mapeado com ponteiro segue como antes; a
  linha do relatório e o `[Health]` mostram o motivo. Mutação: tratar o slot sem valor como zero derruba o primeiro
  caso. `test_perf_report.py`: o sinal novo.
- **Validação:** `msvc-check`; `memory_manager.cpp` e os gabaritos de `buffer_cache.h` não compilam na nuvem. Windows:
  Ocarina `base medio` na cena: zero `assert false` de `memory_manager.cpp`, `table holder null` caindo e o motivo novo
  aparecendo no lugar.
- **Pare se:** `TryRead` não puder compartilhar o corpo de `Read` sem mudar o caminho rápido de `Read`; ou se o motivo
  novo exigir mexer na chave ou no conteúdo do memo de binding.

#### 7.9.60 Relato: slot de storage não mapeado vira nulo com motivo próprio (codador, 2026-11-14; `bd8bf40..` este commit e os três anteriores)

```text
Item: slot de storage em memória não mapeada (7.9.59). Commits: `9c4dfa6`, `3578648`, `e7d4b6a` e este (4 commits). Relato: `gpu-contract-inventory.md` 7.9.60.
Harnesses: storage-cache-harness: 29 casos (28 antes), opt e ASan+UBSan × estatísticas off/on/verify × sementes 1, 11 e 12 = 18 execuções, todas passam (1402 asserções off, 1409 on, 1356 verify); back-stats-harness: 13 casos / 368 asserções, 6 execuções (opt e ASan, ordem declarada e sementes 11 e 12); casos [health] (`NATIVE_IR_TEST=health.cpp ir_suite.sh`): 11 casos / 489 asserções; test_perf_report.py: 34 testes OK (33 antes).
Mutações: storage-cache-harness `mutants.py` inteiro: 180 de 180 derrubadas por asserção, controle 0 de 29 em cada um dos 9 grupos; das novas, 9 de 9 (`slot-unmapped-read-as-zero`, a pedida, derruba o caso novo; `slot-unmapped-as-holder-null`, `slot-unmapped-named-as-holder`, `slot-unmapped-sign-of-holder`, `slot-read-with-assert`, `slot-null-not-counted`, `size-word-read-with-assert`, `size-word-not-counted`, `report-slot-unmapped-omitted`). À mão, desfeitas: `HealthSignOf(SlotUnmapped)` trocado para o sinal do holder derruba `health.cpp:261` (1 de 11 casos); no `perf_report.py`, tirar o sinal novo ou lê-lo como `unmapped` derruba o teste novo (controle 34 OK).
msvc-check: msvc-check: 8 file(s): 8 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s); 0 non-C++ file(s) out of scope; 0 informational C4244 line(s).
Não compilou na nuvem: `memory_manager.cpp` (inteiro; o `msvc-check` só analisa a sintaxe, com as instanciações explícitas) e os gabaritos de `buffer_cache.h` no `BufferCache` real. Os corpos reais de `StorageBufferBinding` e vizinhos foram instanciados sobre o `FakeGpu` (harness, g++ `-Wall -Wextra -Werror`) e, à mão, com `clang++ -fsyntax-only` e as advertências que fazem as vezes do `/we` do MSVC (`-Wshadow`, `-Wshorten-64-to-32`, `-Wsign-compare`, `-Wswitch`, `-Wunused-*`) sobre o `cases.cpp` do harness: 0 diagnósticos.
Só o Windows confirma: Ocarina `base medio` na cena: zero `memory_manager.cpp: assert false`; `table holder null` caindo e `slot unmapped` aparecendo na linha `Native storage bindings` e como `native_null_slot_unmapped` no `[Health]`; o build MSVC de `memory_manager.cpp` e de `buffer_cache.h`.
Custo esperado: caminho por binding de storage de todo jogo (FE, Bananza, Pokopia, Ocarina). Nenhuma consulta a mais por binding (motivo abaixo); a diferença é o retorno `std::optional<u64>` de `TryRead` no lugar de `u64`, e um teste do motivo. Sem medida; cabe na próxima rodada de saldo que já for acontecer.
Lacunas locais decididas: (1) motivo novo por último em todas as listas; (2) slot não mapeado conta e avisa em todos os caminhos, inclusive NVN sem tabela, onde antes era nulo silencioso; (3) a palavra de tamanho NVN não mapeada conta no motivo, com aviso próprio (o binding não é nulo); (4) `FakeGpu::TryRead` só obedece a `unmapped_at`; (5) a explicação de cada uma vem abaixo.
Parei por: fim da entrega.
```

- **As linhas que mudaram em `StorageBufferBinding` (`buffer_cache.h`):** a primeira leitura passou de
  `const GPUVAddr gpu_addr = gpu_memory->Read<u64>(ssbo_addr);` para
  `const VideoCommon::SlotWord slot = VideoCommon::ResolveSlotWord(gpu_memory->TryRead<u64>(ssbo_addr));`, seguida de
  `if (slot.null_reason) { NativeStorageEffects{.gpu_addr = ssbo_addr, .is_written, .reach_state, .is_null = true,
  .null_reason = *slot.null_reason}; ApplyNativeStorageEffects(...); return NULL_BINDING; }` e de
  `const GPUVAddr gpu_addr = slot.value;`. No ramo NVN, `gpu_memory->Read<u64>(ssbo_addr + 8)` passou a
  `ResolveSlotWord(gpu_memory->TryRead<u64>(ssbo_addr + 8))`; sem valor, `NoteNativeStorageNull` e `NoteHealth` no
  motivo do slot e o aviso `NVN storage size word not mapped (slot unmapped, total N): ... read as zero` com o orçamento
  dos motivos; o valor usado continua zero. O resto da função não mudou.
- **Por que não há consulta a mais por binding (verificado no código):** `MemoryManager::TryRead`
  (`memory_manager.cpp`) é o corpo que `MemoryManager::Read` tinha, ramo do shim do syncpoint incluído: uma chamada a
  `GetPointer`, que faz a única tradução (`GpuToCpuAddress`), e o `memcpy`. `StorageBufferBinding` trocou uma chamada
  por outra, sem `GpuToCpuAddress` antes da leitura. `ResolveSlotWord` (`table_entry.h`) é `constexpr` e só testa o
  `optional`. `Read` passou a ser `TryRead` mais o `ASSERT(false)` e o mesmo `return {}`; `TryRead` está definido antes
  de `Read` no mesmo arquivo para poder ser expandido nele. **Medido num modelo, não no MSVC:** um arquivo com o mesmo
  formato (`TryRead` e `Read` como gabaritos com instanciação explícita no mesmo `.cpp`) compilado com `clang++ -O2` e
  `g++ -O2`: o `Read<u64>` gerado chama só `GetPointer` e a função do assert, sem chamar `TryRead`. O MSVC não foi
  conferido; se ele não expandir, o custo é uma chamada a mais em `Read` (o caminho de todos os outros chamadores), e
  aí a forma seria trocar para uma função auxiliar com `__forceinline`, que não existe no projeto hoje.
- **Lacunas locais, com o motivo:**
  1. `SlotUnmapped` entra por último em `NativeStorageNull`, em `Name`, em `HealthSignOf`, no sinal
     `native_null_slot_unmapped` (depois dos três de tabela, antes de `native_clipped`) e em `null so far`
     (`..., table entry null N, slot unmapped N;`). Por último porque é o que menos quebra leitores: o padrão
     `null, unmapped` do `perf_report.py` pega o primeiro `unmapped N` depois de `null so far:`, que continua sendo o
     primeiro motivo (o teste novo confere). O retorno de `HealthSignOf` para `Count` passou ao último motivo, como o
     comentário dele já dizia.
  2. O desenho pede o motivo novo "contado e avisado pelo caminho que os outros motivos usam". Apliquei aos três
     caminhos que leem o slot (tabela, ponteiro nativo, NVN) e ao compute, que passa por `StorageBufferBinding`. No
     caminho NVN sem tabela, um slot não mapeado era nulo **silencioso** (zero lido, `return NULL_BINDING`); agora sai
     como `native storage binding is null (slot unmapped, ...)`, com o nome "native" no aviso mesmo para um programa
     NVN, porque o aviso é o de `ApplyNativeStorageEffects`.
  3. A palavra de tamanho NVN não mapeada "conta no mesmo motivo" (7.9.59, passo 3), mas o binding não é nulo: o
     tamanho cai no recurso de sempre. Contei em `native_storage_null[SlotUnmapped]` e no sinal de saúde, cuja descrição
     diz isso, e não passei por `ApplyNativeStorageEffects`, cujo aviso diria "binding is null". O contador da linha
     `null so far` passa a incluir esses casos; com o descritor NVN alinhado a 16 bytes, a palavra seguinte cai na
     mesma página do slot, então isso é raro (hipótese, sem medida).
  4. `FakeGpu::TryRead` (harness) é vazio só para endereços de `unmapped_at`; a chave `unmapped`, que desmapeia tudo,
     continua valendo só para a tradução dos ponteiros, para que os casos antigos dos motivos do ponteiro (`Unmapped`,
     `NvnNullUnmapped`) continuem lendo o slot e medindo o que mediam. O fake conta as leituras (`try_reads`): o caso
     novo confere uma por palavra.
- **Não feito, como pede 7.9.59:** nada confere o deslocamento do slot contra o tamanho do constant buffer; a chave e o
  conteúdo do memo de CQ2 não mudaram (o nulo retorna antes de `NativeStorageBindingAt`; o caso novo confere que, ao
  remapear, a posição volta ao mesmo binding). `Read` não muda para nenhum outro chamador; a leitura da entrada da
  tabela continua com `Read`, depois da tradução de `ResolveTableEntry`.
- **Texto de referência que acompanha:** `docs/env-switches.md` (os nulos da linha `Native storage bindings`),
  `docs/architecture-plan.md` 12.6.6 (a lista de sinais) e os README do `perf-report` e do `storage-cache-harness`.

#### 7.9.61 Slot não mapeado: leitura do planejador e integração no `dev` (planejador, 2026-11-14)

- **SHAs no `dev`** (rebaseados sobre `9fb5ec8`; os de 7.9.60 são os de antes): `c04c456` `TryRead`, `ed81ee8` o motivo
  novo em todas as listas, `f8a5b2f` a ligação e o harness, `fe4daab` o relato.
- **Leitura (verificado no diff):** `MemoryManager::TryRead` é o corpo antigo de `Read` e `Read` é `TryRead` mais o
  `ASSERT`; `StorageBufferBinding` troca a leitura do slot por `TryRead` e devolve nulo com `SlotUnmapped` antes de
  qualquer outra coisa, sem tocar o memo; a decisão é `ResolveSlotWord`, pura, em `table_entry.h`. **Rodado pelo
  planejador:** `storage-cache-harness/run.sh` (29 casos, todas as execuções passam; precisa de `FMT_INCLUDE` com um
  fmt 10 ou mais novo, o do sistema é o 9) e `test_perf_report.py` (34). As 180 mutações, o `[health]`, o `back-stats` e
  o `msvc-check` (8 de 8, 0 achados): do relato.
- **Lacunas do codador, aceitas:** o motivo novo por último em todas as listas; o slot não mapeado passa a contar e a
  avisar também no caminho NVN sem tabela (antes era nulo calado); a palavra de tamanho NVN não mapeada conta no mesmo
  motivo com aviso próprio, embora o binding não fique nulo (o contador `slot unmapped` pode então incluir bindings que
  não são nulos: dito no texto do sinal).
- **Risco declarado, sem medida:** `Read` agora passa por `TryRead`. No GCC e no Clang a chamada é expandida no lugar
  (relato); **no MSVC não foi conferido**. Se não for, todo chamador de `Read` paga uma chamada a mais. Entra na medida
  de saldo do FE da próxima rodada; se o saldo piorar além do ruído, este é um suspeito a bissectar.
- **Não rodou:** MSVC, jogo. **Sem parecer do papel revisor**, nem do desenho nem do diff: `inbox/reviewer.md`, item 31.

#### 7.9.62 Parecer do desenho e diff do slot não mapeado sobre `49b4dc1` (revisor, 2026-11-14)

**Veredito:** aprovado. [B] abertos nesta peça: nenhum. Caixa 31, faixa `9fb5ec8..fe4daab`.

- **Contrato e prioridade (verificado):** a leitura opcional trata no responsável pelo binding o slot estrutural que
  não existe neste draw, sem assert e com motivo próprio. Reutiliza `ResolveSlotWord`, `NativeStorageEffects` e o
  canal de saúde; não muda dono, thread, memo, alcance, comandos ou seleção por jogo. É correção da classificação e
  do diagnóstico, não prova de que todos os candidatos M17 correspondam a dados válidos.
- **Leitura e chamadores (verificado):** `MemoryManager::TryRead` conserva o corpo antigo, incluindo o shim só de u32;
  `Read` conserva assert e zero na falha. A única busca de página continua em `GetPointer`. `StorageBufferBinding`
  retorna nulo antes do memo na falta da palavra; zero mapeado conserva o motivo anterior. NVN conta a falta da palavra
  de tamanho, continua o fallback de tamanho e usa aviso que não afirma binding nulo. Computação usa o mesmo caminho.
  Não acrescenta checagem de tamanho do cbuf; a limitação de 7.9-D27 continua declarada.
- **Sinais e testes (verificado):** motivo adicionado em enum, nome, saúde, relatório e leitor; a expressão do motivo
  antigo continua lendo o primeiro `unmapped`. O harness instancia a ligação real sobre `FakeGpu::TryRead`, confere
  falta/zero/valor, remapeamento e caminhos nativo/tabela/NVN/compute. O fake não testa `MemoryManager::TryRead` real;
  isso está declarado em 7.9.60. Casos e mutações relatados correspondem ao diff.
- **[D] 7.9-D28:** custo de `Read` depende de o MSVC expandir a chamada opcional; compilação bem-sucedida não prova
  expansão. O modelo GCC/Clang de 7.9.60 também não prova o código do MSVC. A rodada FE contra a âncora registra saldo
  +3,8% em tempo de quadro, uma partida por braço com draws/quadro diferentes em 0,5%; cobre triagem cumulativa,
  não atribui custo a este item. Alternativa se aparecer regressão atribuível: preservar o corpo único com expansão
  garantida, depois conferir o binário/medida. Não exige rodada exclusiva nem substitui 7.9-D26.
- **Limite do contador (verificado):** `null so far: slot unmapped` inclui palavra NVN de tamanho ausente sem binding
  nulo; desenho/relato e descrição do sinal declaram isso. Não interpretar o contador como total exato de bindings nulos.
- **Fora do diff:** nenhum crítico novo. A conferência de imagem/contadores no Ocarina foi dispensada pelo usuário
  para este marco (linha do marco em `windows-pending.md`); continua sem observação, não é resultado aprovado por jogo.

**Rodou:** só leitura de desenho/diff, consumidores, teste e relatos; `git diff --check` limpo.
**Não rodou:** storage 29 casos/18 execuções/180 mutações, health 11/489, back-stats 13/368, Python 34 e msvc-check 8/8
já relatados; sem suspeita concreta para repeti-los. Sem compilação do produto, MSVC, GPU ou jogo nesta sessão; build
MSVC e FE são relato do usuário sobre `547225b`. Este parecer não altera os gates antigos independentes de M17.

#### 7.9.63 Decisão sobre 7.9-D28 (planejador, 2026-11-14; sobre `fc573c7`)

**7.9-D28 fica para depois, sem ação agora.** Motivo: o saldo do FE em `547225b` contra a âncora no mesmo dia é −3,5% em
FPS, dentro do teto (`perf-ledger.md` 2), e nenhuma regressão foi atribuída a `Read`. O que a derrubaria: uma bissecção
que aponte custo para a leitura de slot (`MemoryManager::Read`/`TryRead`); aí entra a forma do revisor (corpo único com
expansão garantida, conferida no binário e medida). A conferência no Ocarina continua devida na próxima rodada dele
(`windows-pending.md`).

### Pendências de localização

**P1. Onde este fork produz os timestamps e as durações de GPU e de frame que o jogo lê.** Só localizado, com
`arquivo:linha`; não analisei qual deles o Ocarina usa nem como o controle de resolução dinâmica os consome
(pergunta 6 da seção 9 do plano de arquitetura).

| Tempo | Onde é produzido |
| --- | --- |
| Tick da GPU | `GPU::GetTicks` (`video_core/gpu.cpp:210-213`): `CoreTiming::GetGPUTicks` (`core/core_timing.cpp:240-244`, relógio de parede no multi-core, ticks da CPU convertidos no single-core) dividido pelo multiplicador do clock da GPU (`gpu.cpp:48`, configuração `gpu_clock`) |
| Timestamp escrito nos relatórios de semáforo e de query | `Maxwell3D::StampQueryResult` (`video_core/engines/maxwell_3d.cpp:557-561`); no cache de queries, na fence ou na hora (`video_core/query_cache/query_cache.h:283-286,300-304`); OpenGL `gl_rasterizer.cpp:441,453`; backend nulo `renderer_null/null_rasterizer.cpp:35` |
| Tempo de GPU lido por ioctl | `nvhost_ctrl_gpu::GetGpuTime` (`core/hle/service/nvdrv/devices/nvhost_ctrl_gpu.cpp:421-424`): devolve o tempo global do `CoreTiming` em nanossegundos, não os ticks da GPU |
| Vsync (evento que o jogo espera) | `Conductor::ProcessVsync` e `VsyncThread` (`core/hle/service/vi/conductor.cpp:76,86`), `VsyncManager::SignalVsync` (`vi/vsync_manager.cpp:15`), `GetDisplayVsyncEvent` (`vi/application_display_service.h:64`) |
| Ritmo e duração do frame na apresentação | `nvdisp_disp0::Composite` (`nvdrv/devices/nvdisp_disp0.cpp:101-105`): `ReportFrameInterval`, `SpeedLimiter::DoSpeedLimiting`, `PerfStats::EndSystemFrame`/`BeginSystemFrame`; `core/perf_stats.cpp:131-138` |
| Fatias de tempo de GPU do applet | `IWindowController::SetAppletGpuTimeSlice` é um stub (`am/service/window_controller.cpp:79-82`); `SetGpuTimeSliceBoost` em `am/service/applet_common_functions.cpp:87` (corpo não aberto) |

#### 7.9.42 M17, fase 1: storage atrás de tabela de ponteiros. Desenho (planejador, 2026-11-13; pré-revisão própria a pedido do usuário; sem revisão do papel revisor)

**Problema verificado** (`native-shader-gaps.md` S16.23; levantamento de 2026-11-13, relato de subagente conferido pelo
planejador nos pontos citados com arquivo). Em 40 programas nativos do Ocarina (17 vértices, 12 fragmentos, 11 computes) o
endereço de 72 acessos globais por programa vem de um ponteiro **carregado da memória para onde um ponteiro de cbuf
aponta** (uma tabela de cinco ponteiros, lidos em +0, +8, +16, +24 e +32 de `cb0[288]` nos vértices, `cb0[1312]` nos
fragmentos, `cb0[256]` nos computes). O nosso rastreio (`ir_opt/global_memory_to_storage_buffer_pass.cpp`, `Track`) só
aceita `GetCbufU32`/`GetCbufU32x2` de índice e deslocamento imediatos; atrás de um `LoadGlobal64` não acha nada e o acesso
vai para `++info.untracked_accesses`. Em execução o caminho global (`spirv_emit_context.cpp`,
`DefineGlobalMemoryFunctions`) só procura o endereço entre os buffers que o programa liga, e os da tabela não estão entre
eles: **a leitura dá zero**. O Lichii e o Fritchii ligam esses buffers; o usuário vê, fora da cabana, "só um chão verde
onde deveria ter folhagem". Que estes sejam os programas da folhagem é hipótese; o histórico da referência diz que os
registros da grama ficam de 11,7 a 17,7 MiB além da base de uma dessas tabelas (`ec6f7f289c`) e as sondas de luz a ~130 MiB
(`8193f926fa`, "a névoa branca").

**O que a referência faz** (Lichii `87d84d5`, igual ao Fritchii neste trecho): o descritor de storage ganha
`indirect_offset`; o passe declara, para cada ponteiro carregado, uma entrada `{cbuf, deslocamento, indirect}` mais o
"holder" `{cbuf, deslocamento}`; o acesso **continua global** e o backend escolhe, em execução, a base ligada mais próxima
abaixo do endereço, lendo o ponteiro da entrada **pelo buffer do holder**; o cache de buffers, na ligação, lê o holder e a
entrada da memória do jogo e liga o buffer apontado. Ela pergunta ao ambiente, **na tradução**, se cada ponteiro está
mapeado, guarda a resposta no cache em disco e reconstrói o pipeline quando um ponteiro que era nulo passa a existir. Em
gráficos só liga a forma de holder com deslocamento imediato (as formas com phi ou array estouraram o payload de
descritores e perderam o dispositivo, `749e026c14`). Para o tamanho precisou de três rodadas (8 MiB, 64 MiB, 1 GiB para
tabela só de leitura).

**Desenho.** Porte onde a solução dela é geral; nosso onde ela tem fragilidade conhecida.

1. **Tradutor (verificável na nuvem).**
   - *Porte:* `StorageBufferAddr::indirect` e `StorageBufferDescriptor::indirect_offset` (`~0U` = ponteiro direto), na
     ordenação e nas comparações (`JoinStorageInfo` inclusive).
   - *Porte, só a forma de holder imediato:* em modo nativo, um `LoadGlobal64` cujo endereço é um ponteiro de cbuf de
     índice e deslocamento imediatos mais um deslocamento imediato (≥ 0, múltiplo de 8) é um candidato `{índice,
     deslocamento, indirect}`; o holder entra no conjunto junto. Vale para vértice, fragmento e compute. Holder atrás de
     phi, de select ou de array em deslocamento calculado **não entra nesta fase** (é a fase 2).
   - O acesso com candidato de tabela fica global, com `native_runtime_bounds` e, se for escrita, `global_write_left`
     (como já acontece com vários candidatos: as provas de alcance escrito do programa caem; 7.9.26).
   - **Nosso: a declaração é estrutural, sem perguntar ao ambiente se a entrada está mapeada na tradução.** A resposta da
     referência depende da memória do jogo no instante da tradução, vai para o cache em disco e exigiu um mecanismo de
     reconstrução para o ponteiro que nasce nulo. Aqui a entrada declarada que não existir vira binding nulo na ligação,
     contado por motivo. Custo: nesta fase, no máximo cinco descritores por tabela, mesmo que algum nunca seja usado.
   - **Nosso: limite conferido.** Hoje `storage_buffers_descriptors` é um `static_vector` de 32 sem conferência; passar
     de 32 vira recusa com motivo (`storage buffer limit`), não estouro.
   - *Porte:* no backend, a base de um candidato com `indirect_offset` é o ponteiro lido pelo SSBO do holder
     (`(holder & (alinhamento − 1)) + indirect_offset`, dois `u32`); holder ausente = base `~0` (nunca escolhida).
   - `CACHE_VERSION` novo (a saída da tradução muda). O registro de ambiente do cache não muda: não há pergunta nova.
2. **Ligação (`buffer_cache.h`; não compila na nuvem).**
   - `BindGraphicsStorageBuffer` e `BindComputeStorageBuffer` recebem `indirect_offset`. Com ele: `holder =
     Read<u64>(cbuf.address + cbuf_offset)`; `holder == 0` → `NULL_BINDING`, contado ("holder nulo"); senão o endereço
     da entrada é `holder + indirect_offset` e segue o **mesmo** caminho de `StorageBufferBinding` com esse endereço,
     como ponteiro nativo puro (sem palavra de tamanho). Ponteiro nulo ou não mapeado: os contadores que o caminho
     nativo já tem (`ApplyNativeStorageEffects`).
   - **Tamanho: nada novo.** O nosso caminho nativo já liga o alcance mapeado inteiro até o limite do dispositivo e
     sincroniza 8 MiB a cada uso e o resto uma vez por quadro (`PlanNativeStorageUse`, `FarSyncRecord`; verificado em
     `storage_buffer_size.h`). Uma leitura a 130 MiB da base cai no "resto": vê o dado de uma sincronização por quadro.
     É a mitigação declarada de 7.9.22, que passa a valer também para estas entradas.
   - O memo de CQ2 (`NativeStorageMemoKey::pointer` é o ponteiro já resolvido) acerta sem mudança. As duas leituras
     (holder e entrada) não são memoizadas: são 10 `Read<u64>` por draw nos programas de vértice e fragmento afetados.
   - As quatro chamadas dos pipelines (Vulkan e OpenGL, gráficos e compute) passam `desc.indirect_offset`.
   - Máscaras e `NUM_STORAGE_BUFFERS` ficam em 32: estes programas vão de 2 para 7, de 5 para 10.
3. **Política (L4):** `native_table_pointers` = `bind` (padrão) ou `off` (o comportamento de hoje, para bissecção e
   A/B). Lida na tradução; como `native_form_bits`, o cache de shaders em disco não distingue os modos.
4. **Diagnóstico:** a linha `Native storage bindings` ganha os motivos novos (holder nulo, entrada nula, entrada não
   mapeada); o `.info` do `tools/native-ir-diff` imprime `indirect_offset` dos dois lados.

**O que não muda:** programa sem `LoadGlobal64` de ponteiro de cbuf; o caminho NVN; as janelas e o memo de 7.9; o
formato do registro de ambiente no cache em disco; OpenGL GLASM (sem suporte, como na referência: recusa, não silêncio).

**Limitações declaradas (iguais às da referência, ditas):**
- a ligação lê a entrada da **memória do jogo** e o shader a lê do **buffer do holder no host**; divergem se a tabela
  for escrita pela GPU e ainda não descarregada, ou pela CPU e ainda não enviada. A referência convive com isso
  (`82b68321a3` só rastreia). Contador sob `BackStats::Enabled()` quando a faixa do holder está marcada como escrita
  pela GPU;
- o resto além de 8 MiB sincroniza uma vez por quadro (7.9.22).

**Riscos e como aparecem:** mais descritores por draw em gráficos (a referência perdeu o dispositivo com as formas que
esta fase não inclui); custo por draw das leituras e das cinco ligações a mais (medir: A/B no Ocarina andando, mesmo
dia, com `native_table_pointers=off` como braço antigo e o cache de shaders separado).

**Testes e medidas de aceite.**
- Caso de IR que falha sem a mudança: `LoadGlobal64` de `cb[x]+8` seguido de acesso pelo ponteiro carregado → dois
  descritores (holder e entrada), acesso global, `native_global_bounds`; o mesmo com holder em phi → continua não
  rastreado (fase 2), contado.
- Emissão: módulo válido no `spirv-val`, com a leitura da base pelo holder.
- Zip (caso oculto, `EDEN_NATIVE_INFO_REPORT`): os 40 programas passam a zero acesso não rastreado; os 4 computes da
  fase 2 ficam como estão; 997 módulos válidos. `native-ir-diff` com `indirect_offset`: descritores iguais aos da
  referência nesses 40, salvo as entradas que ela poda por "não mapeado" (dito).
- Limite: caso que passa de 32 descritores → recusa com motivo.
- Windows: Ocarina fora da cabana com folhas e grama; a linha `Native storage bindings`; FPS contra o braço `off`.

**Pré-revisão do planejador (o que conferi e o que fica para o revisor do diff).**
- [conferido] `Track` nativo e o caminho de vários candidatos (`CollectStorageBuffers`); `MAX_SSBOS` 32 sem conferência;
  as janelas e a sincronização do resto por quadro; a assinatura de `BindGraphicsStorageBuffer`.
- [não conferido, relato do levantamento] as linhas da referência; que `Shader::Info` não entra no cache em disco; o
  comportamento de `Read<u64>` num holder não mapeado (o codador confere e, se puder lançar ou ler lixo, para e reporta).
- [decisão que diverge da referência, para o revisor olhar] a declaração estrutural, sem a pergunta de mapeamento.

**Fase 2 (não é este pedido):** array de ponteiros em deslocamento calculado e tabela atrás de slot dinâmico (os 4
computes de culling, 8 → até 64 descritores), que pede 64 buffers por estágio (máscaras de 64 bits no cache, caminho
quente) e uma decisão sobre podar por mapeamento. Desenho próprio depois da rodada da fase 1.

**Achados laterais do levantamento, abertos:** (a) um ponteiro direto que é nulo **na tradução** deixa de ser candidato
para sempre aqui (`IsCbufStorageBufferPointer`; a referência reconstrói o pipeline, `d1c00f1206`): falha silenciosa
possível, não medida; (b) a referência marca como escrito só até o alcance e, antes de confiar na prova, compara o resto
contra um instantâneo (`115e2dbbe1`): comparar com 7.9.26.

#### 7.9.43 Relato: M17 fase 1 implementada (codador; 2026-11-13; `cf922880..047d9535` e o commit deste relato)

```text
Item: M17 fase 1. Commits: `cf922880..047d9535` (4 commits) e o deste relato. Relato: `gpu-contract-inventory.md` 7.9.43.
Harnesses: storage-cache-harness: 23 casos (3 novos), opt e ASan+UBSan, estatísticas off/on/verify, sementes 1, 11, 12, todos verdes (510/517/464 asserções); ir_suite [storage-table],[storage-untracked]: 5 casos / 66 asserções; [native-shader],[native-gpu],[store-extent] caso a caso: 459 passam, as mesmas 3 falhas de `cf922880`; policy-harness: 49 casos / 502 asserções, scenarios.py verde; caso oculto [.native-shader-captured] sobre o zip: tabela abaixo.
Mutações: storage-cache, rodada completa do mutants.py: 149 de 149 derrubadas por asserção (18 novas), controle 0; IR 9 de 9 derrubadas, desfeitas; policy 5 de 5 novas, 64 de 64 no total; controles 0.
msvc-check: 24 file(s): 21 checked, 0 partial, 3 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: buffer_cache.h (templates), vk_compute_pipeline.cpp, vk_graphics_pipeline.cpp, vk_pipeline_cache.cpp, back_thread_stats.cpp (os quatro com sintaxe conferida pelo msvc-check); gl_compute_pipeline.cpp, gl_graphics_pipeline.cpp, gl_shader_cache.cpp (not checked: glad).
Só o Windows confirma: folhagem e grama fora da cabana; as linhas abaixo; o custo contra o braço off.
Custo esperado: por draw dos programas afetados, 2 Read<u64> e uma tradução de endereço por entrada (10 por draw nos de vértice e fragmento) e 5 ligações nativas a mais; com estatísticas, uma consulta a gpu_modified_ranges por entrada. Medida que falta: A/B no Ocarina andando.
Lacunas locais decididas: lista em "Decisões locais".
Parei por: fim da entrega.
```

**O que mudou, por commit.**
- `a31d5ec1` (ligação): `shader_info.h` `StorageBufferDescriptor::indirect_offset` (`~0U`, último campo, nas comparações
  padrão); `buffer_cache_base.h`/`buffer_cache.h` `BindGraphicsStorageBuffer`, `BindComputeStorageBuffer`,
  `ComputeStorageBufferBinding` e `StorageBufferBinding` recebem o deslocamento; em `StorageBufferBinding`, com
  deslocamento, a palavra do cbuf é o holder, `VideoCommon::ResolveTableEntry` (cabeçalho puro novo
  `buffer_cache/table_entry.h`) decide a entrada e o ponteiro, e o ponteiro segue por `NativeStorageBindingAt` (memo,
  janelas, alcance escrito), como ponteiro nativo mesmo se o chamador diz que o programa não é nativo; os nulos passam por
  `ApplyNativeStorageEffects` com os motivos novos de `NativeStorageNull` (`TableHolderNull`, `TableEntryUnmapped`,
  `TableEntryNull`, em `storage_buffer_size.h`); `back_thread_stats.h`/`.cpp`: contadores `native_table_entry_bindings` e
  `native_table_entry_gpu_written` e a linha; as quatro chamadas dos pipelines passam `desc.indirect_offset`.
- `3f6249e1` (tradutor): `global_memory_to_storage_buffer_pass.cpp`: `StorageBufferAddr::indirect`,
  `TableEntryCandidate` (forma de holder imediato), caso `LoadGlobal64` no `Track` nativo, candidatos distintos por
  deslocamento e entrada, acesso com candidato de tabela fica global (`native_runtime_bounds`, `global_write_left` na
  escrita) com o holder inserido, recusa acima de 32 (`RuntimeError` "Storage buffer limit: ..."), `JoinStorageInfo`
  compara `indirect_offset` e recusa a soma acima de 32; `translate_program.cpp` (busca do buffer do driver NVN) e
  `buffer_texture.h` (leitor de registro) não tomam uma entrada pela palavra do cbuf; `spirv_emit_context.cpp`
  `DefineGlobalMemoryFunctions`: base de entrada lida pelo SSBO do holder; `glsl_emit_context.cpp` e
  `glasm_emit_context.cpp` recusam o descritor; `host_translate_info.h` `native_table_pointers`; `CACHE_VERSION` 41
  (Vulkan) e 20 (OpenGL); testes em `native_shader.cpp` e o host do caso oculto.
- `b7ef48d6` (política): `policy_registry.h` entrada `native_table_pointers` (`bind` experimental padrão, `off` compat,
  sem apelido), `Snapshot::native_table_pointers_bind`, lida em `vk_pipeline_cache.cpp` e, só com SPIR-V, em
  `gl_shader_cache.cpp`; o caso oculto lê o mesmo snapshot; `env-switches.md`; testes e mutações da L4.
- `047d9535` (diagnóstico): `tools/native-ir-diff/drv.cpp` imprime `indirect` nas linhas `ssbo` dos dois lados.

**Reaproveitado.** O caminho nativo inteiro de 7.9 (`NativeStorageBindingAt`, `ComputeNativeStorageBinding`, os
contadores e o log limitado de nulos de Smell-D2), o memo de CQ2 (a chave já é o ponteiro resolvido), o caminho de vários
candidatos de `CollectStorageBuffers`, o `storage-cache-harness` (que já extrai o `StorageBufferBinding` real: os casos novos
passam por ele), o caso `[storage-untracked]` como modelo, o caso oculto e o `native-ir-diff` como estavam.

**Conferências que o prompt pediu (verificado).**
- `MemoryManager::Read` num endereço não mapeado (`memory_manager.cpp`, `Read`): `ASSERT(false)` e devolve `{}` (0). O
  `ASSERT` é o suave (`common/assert.h`: `LOG_CRITICAL` e `AssertFailSoftImpl`, que só para o processo com
  `use_debug_asserts`). Não lança nem lê lixo, então não parei; mas o 0 seria contado como "entrada nula" e cada ligação
  faria uma linha crítica, por isso a entrada só é lida depois de `GpuToCpuAddress` dizer que está mapeada. A leitura do
  holder é a de hoje (endereço do cbuf).
- `Shader::Info` não vai para o cache em disco: `SerializePipeline` (`shader_environment.cpp`) grava o número mágico, a
  versão, os ambientes (`GenericEnvironment::Serialize`: código, tipos de textura, valores de cbuf, classificação de
  ponteiros, tamanhos) e a chave; o programa é traduzido de novo na carga. O registro de ambiente não mudou.

**Zip (caso oculto, `EDEN_NATIVE_INFO_REPORT`, `EDEN_NATIVE_SPIRV_CHECK`; uma execução de cada braço; medido).**

| Estágio | Programas com acesso não rastreado: antes → depois | Acessos não rastreados: antes → depois |
| --- | --- | --- |
| vértice | 17 → 0 | 1.208 → 0 |
| fragmento | 12 → 0 | 904 → 0 |
| compute | 14 → 5 | 870 → 203 |
| **total** | **43 → 5** | **2.982 → 203** |

Os 5 que ficam: os 4 computes da fase 2 (`46ead977825609d9`, `81ae3d1dcfd15a60`, `c98a0371caf8c2c2`, `e28a0a96482ffe9c`,
8 → 64 na referência) e `a4a5ce9a34962bfd` (a referência não declara nenhum buffer nele; S16.23). Nenhum outro campo das
997 linhas mudou; as mesmas falhas de tradução e emissão (14 computes, 1 fragmento) nos dois braços; os 997 módulos
passam no `spirv-val --target-env vulkan1.3 --scalar-block-layout`; 38 módulos diferem de `cf922880`, exatamente os 38
programas. Com `EDEN_POLICY=native_table_pointers=off`: o relatório e os 997 módulos iguais aos de `cf922880` byte a byte.

Emissão (`02dbdd4796ce1704_vs`, um dos 17): a base da entrada é lida pelo SSBO do holder (`ssbo6`, o último descritor):

```text
%114 = OpAccessChain %_ptr_Uniform_u32 %c0 %u32_0 %u32_72      ; cb0 byte 288, a palavra baixa do holder
%115 = OpLoad %u32 %114
%117 = OpBitwiseAnd %u32 %115 %u32_15                          ; holder & (alinhamento - 1)
%118 = OpIAdd %u32 %117 %u32_0                                 ; + indirect_offset (entrada 0)
%120 = OpShiftRightLogical %u32 %118 %u32_2
%123 = OpAccessChain %_ptr_StorageBuffer_u32 %ssbo6 %u32_0 %122 ; palavra + 1
%125 = OpAccessChain %_ptr_StorageBuffer_u32 %ssbo6 %u32_0 %120
%127 = OpCompositeConstruct %u32x2 %126 %124
%129 = OpBitwiseAnd %u64 (OpBitcast %128) %u64_18446744073709551600
```

**Descritores contra a referência (`native-ir-diff` contra o Fritchii `fritchii-v5.8.4` `4f5c531`, com `indirect`
impresso dos dois lados; uma execução de cada árvore; medido).**

| | `cf922880` | `047d9535` |
| --- | --- | --- |
| programas com linhas `ssbo` diferentes | 53 | 16 |
| programas em que a referência liga mais | 44 (17 vs 2→7, 11 fs 2→7, 1 fs 4→9, 7 cs 5→10, 2 cs 3→8, 1 cs 2→3, 1 cs 1→2, 4 cs 8→64) | 6 (4 cs 8→64, 1 cs 2→3, 1 cs 1→2) |

Dos 38 programas que foram a zero, 37 têm os descritores da referência linha a linha, entradas e `indirect` inclusive. O
38º, `2fc477c1ee510edb_cs`, difere só no `written` de `0:80` (nós escrito, ela não), igual em `cf922880`: anterior a esta
entrega. A ferramenta responde "mapeado" para toda pergunta da referência, então nada foi podado por mapeamento nesta
comparação; em jogo a referência pode ligar menos.

**Decisões locais.**
- Nome e lugar: `video_core/buffer_cache/table_entry.h` (`ResolveTableEntry`, `TableEntry`, `NO_TABLE_ENTRY`); motivos
  novos no enum que já existia; `TableEntryCandidate` no passe.
- A entrada liga como ponteiro nativo também quando o chamador passa `native_pointer = false` (no gráfico ele vem de
  `native_turing`): a entrada não tem palavra de tamanho NVN.
- O holder também é declarado sem perguntar ao ambiente se está mapeado (a referência pergunta com
  `IsCbufStorageBufferPointer`). É o que torna contável o "holder nulo" do desenho; o `LoadGlobal64` da própria tabela
  continua dependendo da pergunta de hoje (caso "the holder is declared with its entry, without asking whether it is
  mapped").
- O contador de entrada em memória escrita pela GPU usa `gpu_modified_ranges.Intersects` direto, não
  `IsRegionGpuModified`: este não é `const` e soma os próprios contadores de consulta, que a medida mudaria.
- Recusa como `Shader::RuntimeError` ("Storage buffer limit: N storage buffers, at most 32"), também na junção dos dois
  estágios de vértice.
- Candidatos distintos por deslocamento **e** entrada; o índice do cbuf continua fora da comparação, como antes.
- O mutante existente `depth-on-color-bind-classified-compat` da L4 passou a casar só o seu `bind` (o novo modo também
  começa com `{"bind", "experimental",`).

**Onde me afastei de 7.9.42.**
- **38 programas, não 40.** Dois dos 11 computes que o desenho contou (`5bb08b77bba6d1d1`, 2→3, e `b8f58972561fa477`,
  1→2) não têm tabela: o buffer a mais da referência é direto (`indirect` ~0: `cb0+192` e `cb0+32`) e os dois não tinham
  acesso não rastreado. Ficam fora da fase 1 (observação abaixo).
- **OpenGL:** o desenho fala em GLASM recusar. Os dois backends de texto (GLSL e GLASM) recusam o descritor com
  `NotImplementedException`, e o cache do OpenGL só pede a forma com o backend SPIR-V; com GLSL e GLASM os programas ficam
  como hoje (acesso global sem buffer, que lê zero), sem linha própria. Se o planejador preferir a recusa visível também
  nesses dois, basta tirar a condição do backend em `gl_shader_cache.cpp`.
- **Contador de holder escrito pela GPU:** feito pela entrada (`holder + indirect`, 8 bytes) e não pela faixa inteira do
  holder: é a palavra que a ligação e o shader leem.

**Não feito.** Fase 2 (fora do pedido). Nada parado por lacuna de contrato.

**Windows (o que a rodada precisa mostrar).**
- Ocarina fora da cabana: folhas e grama onde hoje há só chão verde.
- Linha `[Policy] effective: ...` terminando em `native_table_pointers=bind (origin: default; experimental: new default;
  A/B against off owed before main; move the shader disk cache away when changing the mode; boundary: process)`.
- Linha `Native storage bindings (7.9.2): ...; null so far: unmapped N, no contiguous run N, empty range N, table holder
  null N, table entry unmapped N, table entry null N; table entries (7.9.42) X/s, of them in GPU-written memory Y/s; ...`
  (com `EDEN_BACK_THREAD_STATS=1`). Nulos de tabela também como `native storage binding is null (table holder null, total
  N): ...` (limitado).
- Nenhum `Storage buffer limit` nem perda de dispositivo, nem erro de descritor nos draws desses programas.
- A/B: o braço antigo é `EDEN_POLICY=native_table_pointers=off` no mesmo build, **com o cache de shaders tirado do lugar
  entre os braços** (os dois usam `CACHE_VERSION` 41, que já descarta o cache antigo na primeira partida); Ocarina andando,
  mesmo dia.

**Observações fora do escopo.**
- `5bb08b77bba6d1d1_cs` e `b8f58972561fa477_cs`: a referência liga um ponteiro direto (`cb0+192`, `cb0+32`) que nós não
  ligamos, sem acesso não rastreado aqui; vale olhar para onde vão esses acessos.
- `2fc477c1ee510edb_cs`: `0:80` escrito aqui e não lá (anterior).
- A linha `[NativeStorage] no proven write extent` de `vk_pipeline_cache.cpp` imprime `(cbuf, offset)` sem o `indirect`:
  uma entrada escrita aparece com o endereço do holder.
- GLSL e GLASM nunca trataram `native_global_bounds` (anterior a esta entrega).

**Adendo: a chegada de 2026-11-13 (`0059d95b`), pedido do planejador.** O caso oculto com `EDEN_NATIVE_INFO_REPORT` e
`EDEN_NATIVE_SPIRV_CHECK` sobre a pasta extraída da chegada (Ocarina com os `.env` novos, 11 `_ms` novos; Fire Emblem com
662 `.ash`), em `cf922880` e em `047d9535`, uma execução de cada (medido). A comparação com a referência acima continua no
zip antigo; esta é separada. Os `_uk.ash` (estágio não resolvido) não entram em nenhum dos três casos.

| Jogo, estágio | Traduzidos e emitidos (antes = depois) | Inválidos no `spirv-val` | Programas com acesso não rastreado: antes → depois | Acessos: antes → depois | Ganham descritor de tabela |
| --- | --- | --- | --- | --- | --- |
| FE, vs | 286 | 0 | 0 → 0 | 0 → 0 | 0 |
| FE, fs | 326 | 1 (antes e depois) | 0 → 0 | 0 → 0 | 0 |
| FE, cs | 50 | 0 | 0 → 0 | 0 → 0 | 0 |
| Ocarina, vs | 398 | 0 | 17 → 0 | 1.208 → 0 | 17 |
| Ocarina, fs | 463 | 0 | 12 → 0 | 904 → 0 | 12 |
| Ocarina, cs | 96 | 0 | 13 → 4 | 830 → 163 | 9 |
| Ocarina, ms | 22 | 0 | 4 → 0 | 556 → 0 | 4 (\*) |
| Ocarina, ts | 2 | 0 | 0 → 0 | 0 → 0 | 0 |

- Nenhuma falha de tradução nem de emissão nos três casos, antes e depois; um fragmento do Ocarina
  (`d53dc997ea241699_fs`) fica fora por `.env` sem estágio (escrito antes de S15.60). Os 1.643 módulos de `cf922880` e
  de `047d9535` diferem só nos 42 programas da tabela; nenhum outro campo das linhas do relatório mudou.
- **Fire Emblem não ganha nenhum descritor de tabela** (confirmado: nenhuma linha `ssbo` com `indirect` diferente de
  `~0U` nos 662, pelo `drv` do `native-ir-diff` desta árvore; nenhum módulo do FE mudou).
- **Nota (não corrigido):** `04007ef01f8ae000_2cc7874b7b861059_fs` traduz e emite, mas o módulo é inválido nos dois
  braços: `OpDecorate %gl_PrimitiveID BuiltIn PrimitiveId` num fragmento sem a capacidade `Geometry` (nem
  `Tessellation`/`MeshShading*`), que o `spirv-val` exige. Anterior a esta entrega.
- Os 4 computes que ficam são os mesmos de antes (`46ead977825609d9`, `c98a0371caf8c2c2`, `e28a0a96482ffe9c` da fase 2 e
  `a4a5ce9a34962bfd`); `81ae3d1dcfd15a60` não está nesta chegada.
- (\*) Mesh: o `drv` só lê vs, fs, gs e cs; os 4 `_ms` (`24f5348332181930`, `747433b8a99f771c`, `ed667121c65c5bcb`,
  `f8ecdc33b9ad28c8`, 139 acessos cada) contam pela queda dos acessos não rastreados a zero e pelo módulo que mudou; os
  descritores deles não foram impressos.

#### 7.9.44 M17, fase 2: array de ponteiros e tabela atrás de slot dinâmico, em compute. **Rascunho** (planejador, 2026-11-13; pontos 1, 3 e os testes reescritos em 2026-11-14 com a medida de 7.9.45; sem revisão)

**Estado:** rascunho, com a medida feita (7.9.45). Não vai ao codador antes de uma rodada de revisão (classe contrato:
muda o limite de bindings de storage de compute no cache de buffers). A rodada do Windows da fase 1 não precisa vir
antes do desenho, mas vem antes do código: se a folhagem que falta aparecer só com a fase 1, a prioridade desta cai.

**Problema.** Cinco computes do Ocarina (`46ead977825609d9`, `c98a0371caf8c2c2`, `e28a0a96482ffe9c`,
`81ae3d1dcfd15a60` e `a4a5ce9a34962bfd`; 7.9.45) ficam com 203 acessos globais não rastreados depois da fase 1 (7.9.43):
o ponteiro vem de um **array de ponteiros num cbuf, lido em deslocamento calculado** (`base + i * passo`), ou de uma
**tabela cujo holder está atrás de phi, select ou slot dinâmico**. Sem buffer ligado, a leitura dá zero. A referência
liga até 64 buffers em quatro deles (o quinto ela não traduz), e o histórico dela atribui a esse passe árvores, folhas, névoa e luz do sol
(`8262db06fc`); o usuário ainda vê falta de "algumas gramas e heras" depois da fase 1. **Que estes quatro sejam o que
falta é hipótese** (grau: histórico da referência, não medido aqui).

**O que a referência faz** (Lichii `87d84d5`, `ir_opt/global_memory_to_storage_buffer_pass.cpp`, lido pelo planejador):
- `DynamicPointerSlots` / `CollectPointerSlots`: reconhece `(i << n) + base` e `i * passo + base` (passo múltiplo de 8),
  seguindo phi e select do deslocamento; `NativePointerCandidates` declara **até 16 slots por array**, só os que o
  ambiente diz estarem mapeados **na tradução** (`IsCbufStorageBufferPointer`, `IsCbufIndirectStorageBufferPointer`);
- holder de tabela atrás de phi/select (até 8) ou de slot dinâmico vira "candidato de tabela": **só em compute** (em
  gráficos estourou o payload de descritores e perdeu o dispositivo, `749e026c14`), **só nos bindings que os outros
  buffers deixam livres** (segunda passada com `table_budget`), e o que não cabe fica de fora em silêncio;
- ponteiro carregado que compete com o par do cbuf (`competing_loaded_bound`): liga os dois; se estourar, volta ao par;
- `MAX_SSBOS` e `NUM_STORAGE_BUFFERS` em 64 para **todos** os estágios, máscaras `u64` em todo o cache de buffers;
- a resposta de mapeamento vai para o registro do ambiente no cache em disco, e o pipeline é reconstruído quando um
  slot que era nulo passa a existir (`NullStoragePointerSlots`, `d1c00f1206`).

**Desenho proposto.**

1. **128 bindings só em compute (nosso; era 64 no primeiro rascunho).** A medida (7.9.45) mostra que 64 não basta:
   a declaração estrutural dá 82 a 106 descritores nesses programas, e a própria referência, com 64, corta entradas de
   tabela em silêncio e **não traduz** um dos cinco (`a4a5ce9a34962bfd`, 76 > 64). `Info::MAX_SSBOS` vai a 128
   (capacidade do `static_vector` e do vetor `ssbos` do backend); o limite conferido pelo passe é por estágio: 32 em
   gráficos, 128 em compute, cortados pelos limites do dispositivo (nas duas placas do usuário o limite por conjunto é
   de 1 milhão para cima; `host-facts.txt`). No cache de buffers, só o lado de compute cresce: `compute_storage_buffers`,
   as duas máscaras de compute (que já são variáveis separadas das de gráficos, verificado em `buffer_cache_base.h`;
   passam a um par de `u64` ou `std::bitset<128>`, com um `ForEachEnabledBit` próprio), o memo de CQ2 de compute e
   `compute_storage_write_marks`. **O caminho de gráficos por draw não muda** (máscaras `u32`, 32 posições).
2. **Reconhecimento (porte).** As duas formas de deslocamento dinâmico, com phi e select do deslocamento; o holder de
   tabela atrás de phi, select (limite de 8) e slot dinâmico; `ShuffleIndex` e `CompositeExtractU32x2` como passagem.
   Só em compute. O acesso fica global com `native_runtime_bounds`, como na fase 1.
3. **Quais slots declarar: estrutural, sem pergunta de mapeamento (decidido pela medida de 7.9.45).**
   - Cada array declara os slots que o índice **pode** produzir quando isso sai do IR (phi de imediatos: nestes
     programas, 10 slots por array, e os padrões de base 128 e 288 são os mesmos arrays de base 64 e 224 com o índice
     deslocado); quando o índice não é limitável, os 16 da referência. É um aperto, não uma condição: com 128
     posições até a forma de 16 cabe (82 a 106).
   - **Não se porta o slot fantasma da referência:** folha imediata de uma phi de deslocamento só vira slot se for
     múltipla de 8 e couber num constant buffer (ela declara `cb4:1120403456`, que é a constante `100.0f`).
   - A forma que a referência não reconhece (`((i-4)<<4) + Phi(#3,#128)`, uma por programa) entra: base como phi de
     imediatos.
   - Orçamento determinístico quando ainda assim não couber: diretos, depois arrays por ordem de slot, depois tabelas;
     **o que ficar de fora é contado no `Info` e dito no log do pipeline**.
   - Na ligação, slot nulo ou não mapeado vira binding nulo, contado por motivo (como na fase 1).
   - **Limitação declarada:** palavra além do fim real do array que seja um endereço de GPU mapeado entra como base e
     pode roubar um acesso no roteamento pela base mais próxima. A referência tem o mesmo risco na tradução. O que se
     sabe (7.9.45): nos constant buffers gravados, o que vem depois do último ponteiro é dado não nulo que não parece
     endereço. As palavras dos arrays de fato não estão gravadas em lugar nenhum, e a declaração estrutural não as lê:
     para conferir, o dump precisa gravar a palavra de cada descritor de storage (item próprio, já na fila).
   - Poda por mapeamento na tradução (a da referência) **não entra**: traria resposta dependente do instante, registro
     novo no cache em disco e reconstrução de pipeline, para economizar posições que deixaram de ser escassas.
4. **Ponteiro carregado que compete com o par do cbuf:** porte, com a queda para o par **contada** quando estoura.
5. **Ligação.** Nada novo além do tamanho: cada entrada já passa por `ResolveTableEntry` (fase 1), com os motivos de
   binding nulo contados. Custo por dispatch: até 128 resoluções e, nas tabelas, duas leituras cada; são poucos
   dispatches por quadro (medir no log: `Native storage bindings` por segundo antes e depois).
6. **Política:** `native_table_pointers` ganha o valor `direct` (só a fase 1) entre `off` e `bind`, para bissecção.
   O caso oculto de compute ganha `EDEN_NATIVE_IR_DUMP` (falta medida em 7.9.45), em commit próprio.
7. `CACHE_VERSION` novo.

**Aproveitar a obra (seção 4):** E1 de `perf-ledger.md` (o `std::mutex` de `DeviceContiguousSize` por binding nativo)
pesa mais com até 128 bindings por dispatch: **fica para depois**, decide a medida do ponto 5. O achado lateral (a) de
7.9.42 (ponteiro direto nulo na tradução excluído para sempre) é da mesma área e **entra junto se 3a for o caminho**:
a declaração estrutural também dos diretos acaba com a pergunta de mapeamento na tradução; em commit próprio, com a
contagem de descritores a mais no zip (FE incluído) como medida.

**O que não muda:** gráficos (limite 32, máscaras, custo por draw); programas sem as formas novas; NVN; as janelas de
7.9.22 e o memo de CQ2.

**Riscos:** mais descritores por pipeline de compute (o AMD tem os mesmos limites grandes de storage por estágio:
conferir no `host-facts` da RX 9070 XT); base errada por palavra além do array (ponto 3); custo por dispatch.

**Testes de aceite (rascunho):** casos de IR por forma (shift, multiplicação, phi do deslocamento, base em phi de
imediatos, holder em phi, holder em slot dinâmico, competição com o par, folha imediata que não é slot), cada um falhando
sem a mudança; limite: 33 descritores em gráficos recusa, em compute passa; 129 em compute segue o orçamento, com o
contador. **Critério no zip (corrigido por 7.9.45):** não basta "zero acesso não rastreado", porque 15 acessos (3 por
programa) já contam como rastreados na fase 1 com folhas dinâmicas que nenhum descritor declara; o `Info` ganha a
contagem de folhas de ponteiro dinâmico não declaradas, e o aceite é zero nela **e** zero não rastreado nos **cinco**
programas (`a4a5ce9a34962bfd` incluído: os 203 acessos são dos cinco). Nenhum outro campo do relatório muda; módulos
válidos; `native-ir-diff`: diferenças contra a referência listadas (o fantasma, a forma a mais, os cortes de orçamento
dela). Windows: a folhagem que falta, a névoa e a sombra do sol; a linha `Native storage bindings` (bindings por segundo
antes e depois); FPS andando contra `direct`.

#### 7.9.45 Medida para o ponto 3 de 7.9.44 (planejador, 2026-11-14; levantamento de leitura por subagente, `dev` `1b3b73bd`, Lichii `87d84d5`; conferidos pelo planejador: o padrão `true` das duas perguntas de mapeamento em `environment.h` da referência, o resultado `FAIL Binding 76 storage buffers` e as cinco linhas do relatório de informação)

Saídas e scripts em `scratchpad/m17p2/` da sessão (não guardados); os comandos estão no fim.

**Os 203 acessos não rastreados são de cinco programas**, não de quatro: 41, 40, 41, 40 e 41
(`46ead977825609d9`, `c98a0371caf8c2c2`, `e28a0a96482ffe9c`, `81ae3d1dcfd15a60`, `a4a5ce9a34962bfd`; medido com o caso
oculto e os fatos da RTX). O `a4a5ce9a34962bfd` tem as mesmas formas dos outros.

| forma do endereço (classificação por script sobre o IR final; soma confere com o relatório) | 46ead | c98a | e28a | 81ae | a4a5 |
| --- | --- | --- | --- | --- | --- |
| ponteiro de array de cbuf, deslocamento `i*passo+base` | 17 | 16 | 16 | 16 | 18 |
| idem, deslocamento por phi ou select | 2 | 1 | 1 | 1 | 1 |
| leitura dinâmica com base em phi de imediatos (a referência não reconhece) | 1 | 1 | 1 | 1 | 1 |
| tabela, holder = array de cbuf em deslocamento dinâmico | 19 | 20 | 20 | 20 | 19 |
| tabela, holder em slot dinâmico por phi ou select | 1 | 0 | 0 | 0 | 0 |
| ponteiro dinâmico de cbuf competindo com o carregado da tabela dele | 1 | 2 | 3 | 2 | 2 |
| **não rastreados** | 41 | 40 | 41 | 40 | 41 |
| contados como rastreados na fase 1, com folha dinâmica não declarada (inferido da contagem) | 3 | 3 | 3 | 3 | 3 |

Nove dos acessos por array, em cada programa, são atômicos (soma e máximo): o passe **escreve** por esses ponteiros.
Arrays: `cb4`, passo 16, 24 slots efetivos em dois trechos (0 a 208 e 224 a 368); `cb3` a partir de 1616, passo 16, 10
slots. Holders de tabela: `cb4` 0 a 208 (e mais em dois programas).

| programa | fase 1 hoje | referência no `drv` (tudo mapeado) | estrutural, 16 slots | efetivo (índice limitado pelo IR) |
| --- | --- | --- | --- | --- |
| `46ead977825609d9` | 8 | 64: 43 + 21 entradas de tabela, o resto cortado | 82 | 56 |
| `c98a0371caf8c2c2` | 8 | 64: 59 + 5 de tabela | 82 | 56 |
| `e28a0a96482ffe9c` | 8 | 64: 59 + 5 de tabela | 98 | 66 |
| `81ae3d1dcfd15a60` | 8 | 64: 59 + 5 de tabela | 82 | 56 |
| `a4a5ce9a34962bfd` | 9 | **não traduz**: 76 > 64 | 106 | 57 |

- **O "64 da referência" é teto, não necessidade.** O `drv` do `native-ir-diff` responde "mapeado" a tudo (o padrão de
  `environment.h` dela); no emulador ela poda pelos ponteiros não nulos e mapeados no instante da tradução, e esse
  número real não é conhecido. As entradas de tabela que não cabem somem sem aviso.
- **As palavras dos slots não estão gravadas em lugar nenhum** (`.env` do zip e cache de pipelines: nenhuma palavra de
  `cb4`, nenhuma de `cb3` de 1616 em diante; uma entrada só por programa no cache). Motivo: o nosso tradutor só lê
  palavra de deslocamento imediato. "Quantos slots são ponteiros de verdade" não é medível sem uma partida.
- **Limite do array:** o índice é uma phi com folhas imediatas 0 a 9 mais o id global da thread; os 10 slots saem daí.
  Não é contador de laço, e o caminho da folha do id da thread não foi resolvido: **o limite de 10 é hipótese**, e por
  isso o desenho o usa só como aperto, com os 16 por baixo.
- **Depois do último ponteiro** de um array gravado (`cb0`, os diretos): palavras não nulas que não parecem endereço
  (`0x19f00384`, `0x19000385`). Analogia, não medida dos arrays dinâmicos.

**Ligação com os sintomas (hipótese, do histórico da referência):** `8262db06fc` diz que sem essa ligação o passe de
culling "escondia árvores, folhas, névoa e luz do sol". Aqui faltam parte da folhagem e a sombra do sol, e fora há uma
névoa branca; S16.32 não achou causa para a sombra no tradutor nem na oclusão. Esta fase é a candidata mais forte que
resta para os três, e sobe na ordem: é imagem errada num jogo de referência (seção 1 de `AGENTS.md`, nível 2).

Comandos: `shader_zip.py extract`; `NATIVE_IR_DIFF_OUT=… sh tools/native-ir-diff/run.sh <dump> /home/user/xlichx/src
'(46ead977825609d9|c98a0371caf8c2c2|e28a0a96482ffe9c|81ae3d1dcfd15a60|a4a5ce9a34962bfd)_cs\.ash$'`; o caso oculto de
compute com `EDEN_NATIVE_INFO_REPORT` e `EDEN_NATIVE_HOST_FACTS` da RTX; `pipeline_cache.py list` e `extract --hash …
--variants`. **Não feito:** IR de antes do passe (o caso de compute não tem `EDEN_NATIVE_IR_DUMP`); dispatches por quadro.

#### 7.9.46 M17, fase 2: desenho fechado (planejador, 2026-11-14; pré-revisão própria por ordem do usuário, sem revisão do papel revisor; substitui 7.9.44 para o codador, com a medida de 7.9.45)

**Por que agora e onde.** A medida pôs esta fase como candidata a três defeitos de imagem do Ocarina (folhagem que
falta, névoa, sombra do sol; hipótese). Vai em **duas etapas na branch `refactor-lowering`, sem entrar no `dev` antes de
a rodada do marco compilar e rodar a fase 1**: a etapa A (tradutor, toda verificável na nuvem) agora; a etapa B (cache
de buffers, não compila na nuvem) depois da rodada. As duas entram juntas.

**Etapa A, tradutor (`shader_recompiler`, testes).**
1. **Limites.** `Info::MAX_SSBOS` = 128. O limite que o passe confere é por estágio: gráficos 32
   (`Info::MAX_GRAPHICS_SSBOS`), compute o que o host disser em `HostTranslateInfo::max_compute_storage_buffers`
   (0 = 32), os dois cortados pelos limites de descritores do dispositivo. Os caches de pipelines (Vulkan e OpenGL)
   preenchem o campo com a constante do cache de buffers, **que nesta etapa continua 32**; os testes e o caso oculto
   usam 128. Acima do limite: o orçamento do ponto 5; a recusa `Storage buffer limit` continua para o que não é
   candidato de orçamento (diretos e entradas da fase 1).
2. **Arrays de ponteiros diretos (só compute, só nativo).** `GetCbufU32`/`GetCbufU32x2` de índice imediato e
   deslocamento `(i << n) + base` ou `i * passo + base` (passo múltiplo de 8, ≥ 8), seguindo phi e select do
   deslocamento, com `base` imediata **ou phi/select de imediatos** (cada folha válida é um array). Cada array declara
   16 slots (`base + k * passo`, k de 0 a 15), sem pergunta de mapeamento. Folha imediata de deslocamento só é slot se
   for múltipla de 8 e menor que `MaxConstBufferSize` (0x10000): o fantasma `cb4:1120403456` da referência não entra.
3. **Tabelas (só compute).** `LoadGlobal64` cujo holder é: um ponteiro de cbuf atrás de phi/select (até 8 holders), ou
   um slot de array dinâmico (as formas do ponto 2, 16 slots). `indirect` imediato, ≥ 0, múltiplo de 8. O holder de
   deslocamento imediato sem phi é a fase 1 e não muda. Passagens aceitas na busca: `IAdd32`, phi, select,
   `ShuffleIndex`, `CompositeExtractU32x2` de índice 0.
4. **Ponteiro carregado que compete com o par do cbuf** num phi/select: liga os dois, o acesso fica global.
5. **Orçamento determinístico, contado.** Ordem de entrada: diretos e fase 1; depois slots de array por
   `(cbuf, deslocamento)` crescente; depois entradas de tabela (com o holder) na mesma ordem. O que não couber no limite
   do estágio fica de fora e soma em `Info::storage_candidates_dropped`. Um acesso global com pelo menos um candidato
   ligado conta como rastreado; `Info::undeclared_dynamic_pointer_leaves` conta as folhas de ponteiro dinâmico (das
   formas acima ou não reconhecidas) que nenhum descritor cobre. Os dois campos vão para a linha do relatório
   (`EDEN_NATIVE_INFO_REPORT`) e para `NoteUntrackedGlobalAccesses` (o aviso por pipeline, com o hash).
6. **Backend:** o mecanismo de roteamento da fase 1 (base ligada mais próxima abaixo do endereço; base de entrada de
   tabela lida pelo SSBO do holder) não muda; só o número de bases. Relatar o tamanho dos cinco módulos antes e depois.
7. **Política:** `native_table_pointers` = `off` | `direct` (só a fase 1) | `bind` (padrão, fases 1 e 2);
   `HostTranslateInfo` carrega o nível. `docs/env-switches.md` e `policy-harness` no mesmo commit.
8. **`CACHE_VERSION`** de Vulkan e OpenGL sobe no commit que muda a saída.
9. **Ferramenta, commit próprio:** o caso oculto de compute aceita `EDEN_NATIVE_IR_DUMP`.

**Etapa B, ligação (depois da rodada; não é este pedido).** `NUM_COMPUTE_STORAGE_BUFFERS` = 128 no cache de buffers:
vetor de bindings, máscaras de compute (par de `u64` ou `bitset`), memo de CQ2 de compute, `compute_storage_write_marks`;
gráficos intocado. O dump grava a palavra de cada descritor de storage.

**O que não muda:** gráficos (nenhuma forma nova, limite 32); programas sem as formas; a fase 1; NVN; com
`native_table_pointers=direct`, relatório e módulos iguais byte a byte aos da base.

**Limitações declaradas:** a palavra além do fim do array (7.9.44, ponto 3); o roteamento cresce linearmente com o
número de bases (custo de GPU por acesso, a medir no Windows pelo tempo do dispatch e pelo FPS contra `direct`);
entrada de tabela lida da memória do jogo na ligação e do buffer do holder no shader (como na fase 1).

**Pré-revisão do planejador.**
- [conferido no código] as máscaras e vetores de compute já são separados dos de gráficos (`buffer_cache_base.h`); a
  fila de descritores de compute tem carga própria por quadro (`COMPUTE_FRAME_PAYLOAD_SIZE`, `vk_update_descriptor.h`),
  o estouro que derrubou o dispositivo na referência foi em gráficos; a recusa de limite atual está no fim do passe
  (`GlobalMemoryToStorageBufferPass`); os limites de descritores das duas placas não cortam 128 (`host-facts.txt`); a
  referência responde "mapeado" a tudo no `drv` e não traduz `a4a5ce9a34962bfd`.
- [relato de subagente, não conferido linha a linha] a classificação das formas e as contagens 82 a 106 de 7.9.45.
- [risco aceito] 128 bases numa função de roteamento: tamanho de módulo e custo de GPU não medidos antes do Windows.
- [para o revisor do diff] a divergência da referência em três pontos: 128 só em compute, sem poda por mapeamento, e os
  descartes contados.

**Testes e aceite da etapa A.**
- Casos de IR, cada um falhando sem a mudança (mutação dita): as duas formas de deslocamento; deslocamento por phi e por
  select; base em phi de imediatos, com uma folha desalinhada que não vira array; folha imediata fora de
  `MaxConstBufferSize` que não vira slot; holder atrás de phi; holder em slot dinâmico; competição com o par; as mesmas
  formas num programa de **vértice** não declaram nada; orçamento: limite 32 com 40 candidatos → 32 descritores na ordem
  do ponto 5 e `storage_candidates_dropped` = 8; política `direct` → só a fase 1.
- Zip inteiro, caso oculto com `EDEN_NATIVE_HOST_FACTS` da RTX e limite de compute 128: os cinco programas com zero
  acesso não rastreado, zero folha não declarada e zero descarte; contagem de descritores por programa (esperado pela
  medida: 82, 82, 98, 82, 106, sem o fantasma); **nenhum outro programa muda** de linha no relatório nem de módulo (FE
  incluído); módulos válidos no `spirv-val`. Com limite 32: os cinco com descartes contados, nenhum estouro.
- `native-ir-diff` nos cinco: diferenças contra a referência listadas e explicadas.
- Harnesses da área, mutações, `msvc-check`, `code-index`.

#### 7.9.47 Relato: M17 fase 2, etapa A, no tradutor; aceite do zip a 128 **não atingido** (codador, 2026-11-14; `a48aef5b..a90ba798` e o commit deste relato)

```text
Item: M17 fase 2, etapa A (7.9.46, pontos 1 a 9). Commits: `89dabad2`, `426ff4e8`, `a90ba798` (3) e o deste relato. Relato: `gpu-contract-inventory.md` 7.9.47.
Harnesses: ir_suite [storage-table],[storage-untracked],[storage-array],[store-extent]: 17 casos / 19.959 asserções (7 novos ou ampliados); [native-shader],[native-gpu],[store-extent] caso a caso: 470 passam, as mesmas 3 falhas da base (463 + 7); policy-harness: 50 casos / 547 asserções nos seis builds, scenarios.py verde; caso oculto sobre o zip inteiro: tabelas abaixo.
Mutações: passe 21 de 21 derrubadas por asserção (nenhuma por crash), desfeitas; policy-harness mutants.sh 72 de 72 (3 novas).
msvc-check: 10 file(s): 9 checked, 0 partial, 1 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: vk_pipeline_cache.cpp (sintaxe pelo msvc-check), gl_shader_cache.cpp (not checked: glad).
Só o Windows confirma: nada desta etapa sozinha (a etapa B liga os 128); com o limite 32 de hoje, os cinco programas mudam de 8-9 para 32 descritores.
Custo esperado: por dispatch dos cinco computes, até 32 ligações nativas (hoje 8-9) com o limite 32; com 128, até 128; módulos de 1,2-1,3 MB.
Lacunas locais decididas: lista em "Decisões locais".
Parei por: aceite do zip a 128 não atingido pelas regras de 7.9.46 lidas ao pé da letra (7.9.46: "zero descarte ... 82, 82, 98, 82, 106"); a regra é do planejador.
```

**O que mudou, por commit.**
- `89dabad2` (ferramenta, do codador anterior; conferido): o caso oculto de compute aceita `EDEN_NATIVE_IR_DUMP` (ponto 9).
- `426ff4e8` (política, ponto 7): `native_table_pointers` = `bind` | `direct` | `off`; `HostTranslateInfo::native_table_pointers`
  passa a enum de três níveis (`Shader::NativeTablePointers`, mesmos valores de `Core::Policy::NativeTablePointers`,
  conferidos por `static_assert` em `vk_pipeline_cache.cpp`); `env-switches.md`, testes e mutações da L4. Neste commit
  `direct` e `bind` traduzem igual (fase 1); sem `CACHE_VERSION`.
- `a90ba798` (tradutor, pontos 1 a 6 e 8): em `global_memory_to_storage_buffer_pass.cpp`, `DynamicArrayForms`,
  `CollectPointerSlots`, `DynamicTableEntries` (porte do Lichii `87d84d5`, com os desvios de 7.9.46), folhas de ponteiro
  dinâmico registradas no `Track` nativo, acessos com candidato de fase 2 pendentes até o orçamento
  (`BindPhaseTwoCandidates`), `StorageBufferLimit` por estágio; `Info::MAX_SSBOS` 128, `MAX_GRAPHICS_SSBOS` 32,
  `storage_candidates_dropped`, `undeclared_dynamic_pointer_leaves`; `HostTranslateInfo::max_compute_storage_buffers`
  (os dois caches de pipelines passam `VideoCommon::NUM_STORAGE_BUFFERS`, 32); `NoteUntrackedGlobalAccesses` diz os dois
  campos; a linha do `EDEN_NATIVE_INFO_REPORT` ganha `dropped=` e `undeclared_leaves=` no fim; o caso oculto aceita
  `EDEN_NATIVE_COMPUTE_STORAGE_BUFFERS` (só teste); `native-ir-diff` traduz com 128; `CACHE_VERSION` 44 (Vulkan) e 23
  (OpenGL).

**O trabalho herdado (13 arquivos sem commit, do codador anterior).** Lido inteiro antes de usar. Ficou quase todo: o
reconhecimento, o orçamento, a política, os campos e as réplicas do host seguem 7.9.46. Mudei: `JoinStorageInfo`
recusa com `>=` em vez de `==` (com a capacidade em 128 o `==` deixava de ser a guarda); o caso existente "More storage
buffers than a program can have" e a junção dos estágios de vértice usavam `MAX_SSBOS` como limite de gráficos e
quebravam com 128 (passam a `MAX_GRAPHICS_SSBOS`); dois casos novos tinham a expectativa errada (esqueciam que a leitura
da tabela pelo slot é ela mesma um acesso global: 3 não rastreados e 3 folhas em vez de 2 e 2; 41 descartes em vez de
25); o caso "holder behind a phi" ganhou o braço de compute (7.9.46 pede holder atrás de phi; só havia select). Nada foi
jogado fora. O trabalho foi separado em dois commits (política; tradutor) para a bissecção.

**Zip (caso oculto, fatos da RTX, `EDEN_NATIVE_INFO_REPORT`, `EDEN_NATIVE_SPIRV_CHECK`, `EDEN_NATIVE_SPIRV_OUT`; base
`89dabad2`; uma execução por braço; medido).**
- Limite 128 (`EDEN_NATIVE_COMPUTE_STORAGE_BUFFERS=128`), padrão (32) e `direct`: das 1.686 linhas, **só as dos cinco
  programas mudam** nos campos de antes; dos 1.686 módulos, só os cinco mudam; com `direct`, relatório (campos de antes)
  e os 1.686 módulos **iguais byte a byte** à base. As mesmas 14 falhas de tradução de compute nos quatro braços.
- Campos novos fora dos cinco: `undeclared_leaves=1` em três programas do FE (`3184f1ab53f37092_cs`, `543f140dc26e2160_fs`,
  `b31b1f0be44c6d0e_fs`), em todos os braços: um `LoadGlobal64` cujo endereço não é holder de cbuf (forma não
  reconhecida); nada mais muda neles (linha e módulo iguais). Com `direct`, os cinco dizem 27-28 folhas não declaradas.
- `spirv-val --target-env vulkan1.3 --scalar-block-layout`: os módulos que mudaram passam nos braços 32, 128 e sem limite.

| programa | base (fase 1) | limite 32: descritores / não rastreados / descartes / folhas | limite 128: descritores (palavras + entradas) / não rastreados / descartes / folhas | sem limite (regras ao pé da letra): palavras + entradas | módulo: base → 32 → 128 → sem limite |
| --- | --- | --- | --- | --- | --- |
| `46ead977825609d9` | 8, 41 não rastreados | 32 / 30 / 110 / 15 | 128 (102 + 26) / 0 / 14 / 0 | 142 (102 + 40) | 332 → 512 → 1.316 → 1.466 KB |
| `c98a0371caf8c2c2` | 8, 40 | 32 / 36 / 114 / 20 | 128 (106 + 22) / 0 / 18 / 0 | 146 (106 + 40) | 311 → 491 → 1.283 → 1.476 KB |
| `e28a0a96482ffe9c` | 8, 41 | 32 / 36 / 114 / 20 | 128 (106 + 22) / 0 / 18 / 0 | 146 (106 + 40) | 293 → 473 → 1.265 → 1.458 KB |
| `81ae3d1dcfd15a60` | 8, 40 | 32 / 36 / 114 / 20 | 128 (106 + 22) / 0 / 18 / 0 | 146 (106 + 40) | 311 → 491 → 1.283 → 1.476 KB |
| `a4a5ce9a34962bfd` | 9, 41 | 32 / 36 / 132 / 21 | 128 (118 + 10) / **4** / 36 / **3** | 164 (118 + 46) | 317 → 490 → 1.242 → 1.628 KB |

"Palavras" são os pares `(cbuf, deslocamento)` distintos com `indirect = ~0` (ponteiros diretos, slots e holders, que
coincidem com slots); "entradas" são os descritores de tabela. Sem limite (capacidade aumentada numa cópia de rascunho,
não commitada), os cinco chegam a **zero não rastreado, zero folha não declarada e zero descarte**: as regras cobrem
tudo, mas pedem 142 a 164 posições.

**Por que 142-164 e não 82-106 (explicado pelas regras de 7.9.46; medido com sonda temporária no passe).** A diferença
vem inteira da forma "base em phi/select de imediatos" (ponto 2) aplicada às phis que a busca encontra seguindo o
deslocamento (o deslocamento de várias leituras de `cb4` é uma phi de registrador que, em outros caminhos, guardava
outras contas). As bases em phi encontradas, por programa: `Phi(#3, #128)` (a prevista), `Phi(#8, #128)`,
`Phi(#2048, #224)`, `Phi(#4096, #224)` e, no `46ead`, `Phi(#137, #288)` de passo 64 (vindo de uma conta de deslocamento
do `cb5`). Cada folha alinhada vira um array de 16: `cb4` 8..248 (passo 16), 2048..2288, 4096..4336 e, no `46ead`,
288..1248 (passo 64). Com a forma desligada (variante de rascunho), os cinco ficam em 66, 82, 106, 82, 82 descritores
(42/58/76/58/58 palavras + 24/24/30/24/24 entradas), módulos de 0,84 a 1,14 MB, mas com **2 acessos não rastreados e 2
folhas não declaradas por programa** (as leituras de `Phi(#3, #128)`, que precisam da forma). Os números de 7.9.45 por
programa também não batem com essa variante (`46ead` 66 contra 82, `e28a` 82 contra 98): a atribuição da tabela de
7.9.45 parece trocada ou contada de outro jeito; não investiguei mais.

**`native-ir-diff` contra o Lichii `87d84d5` (drv com 128 do nosso lado; a referência responde "mapeado" a tudo).** Sem
o nosso limite, os nossos descritores contêm todos os da referência nos quatro que ela traduz, menos o fantasma
`cb4:1120403456` (excluído pelo ponto 2). Ela para em 64 (43 a 59 diretos + 5 a 21 entradas, o resto cortado em
silêncio) e não traduz `a4a5ce9a34962bfd` ("Binding 76 storage buffers"). O que temos a mais: as entradas que ela corta,
os arrays de base em phi e a forma `Phi(#3, #128)`. As outras diferenças de IR (12 hunks `FPClamp32`/`SelectF32` em três
programas) são anteriores a esta entrega.

**Decisões locais.**
- A ordem dos descritores continua a do conjunto ordenado (`(cbuf, deslocamento, indirect)`), como antes; a "ordem de
  entrada" do ponto 5 decide só **quem entra** no orçamento. Programas sem as formas não mudam de índice (medido: módulos
  iguais).
- Holders além do oitavo numa leitura de tabela contam em `storage_candidates_dropped` (nada some calado); nos cinco: 0.
- `IAdd32` da lista "passagens aceitas na busca" (ponto 3) vale para a busca do endereço do acesso (o `Track`, que já
  a segue), não para a do holder: holder mais um termo não é o holder, e a entrada lida pela palavra do cbuf seria outra.
  `ShuffleIndex` e `CompositeExtractU32x2` valem nas duas; a do holder também segue `ShuffleIndex` (a referência não).
- Escrita por candidato de fase 2: marca escrito nos slots e entradas declarados e deixa `global_write_left`, como a
  fase 1 com vários candidatos (7.9.42). Holder não é marcado escrito.
- `undeclared_dynamic_pointer_leaves` conta em todo programa nativo, em qualquer estágio e nível (é o que mostra os três
  do FE e as 27-28 folhas dos cinco com `direct`).
- O limite do estágio também é cortado por `max_descriptor_set_storage_buffers` (o único limite de storage do host em
  `HostTranslateInfo`).
- `EDEN_NATIVE_COMPUTE_STORAGE_BUFFERS` (1 a 128) só no caso oculto; as réplicas do host passam 32, como os caches.

**Onde me afastei de 7.9.46.** Em nada do mecanismo. O aceite do zip a 128 não foi atingido (acima); parei aqui como o
pedido manda, sem mudar regra.

**Para o planejador decidir (contrato).** Uma das três, ou outra: (a) restringir a base em phi a quando a phi está no
próprio deslocamento lido (sem passar por outra phi do deslocamento) — a `Phi(#3, #128)` dos cinco chega por
`Phi(Undef, ...)`, então isso a perderia, a menos que `Undef` seja pulada; (b) aceitar a base em phi só para folhas que
caiam dentro de um array já reconhecido de base imediata no mesmo cbuf; (c) manter as regras e levar a etapa B a 192 ou
256. O desenho também precisa conferir o tamanho: 1,2-1,6 MB de SPIR-V por compute (o roteamento cresce ~8 KB por base).

**Para a etapa B.** Dispatches por quadro: 80 a 110 (rodada do usuário de 2026-11-13). Por dispatch dos cinco, com as
regras de hoje: 102-118 palavras distintas de cbuf (resolução direta) + 10-26 entradas de tabela a 128; 102-118 + 40-46
sem limite (as palavras incluem os holders das entradas; quantos holders são também lidos como ponteiro direto não foi separado). Um memo de
ligação por `(cbuf, deslocamento)` resolve as palavras; cada entrada pede as duas leituras de 7.9.42.

**Não feito.** Etapa B (fora do pedido). Nenhuma rodada de jogo. A variante sem base em phi e a capacidade aumentada
foram só sondas de rascunho (não commitadas).

#### 7.9.48 M17, fase 2: ajuste do desenho fechado depois do relato da etapa A (planejador, 2026-11-14; decisão passada ao codador por mensagem e transcrita por ele)

**Texto do planejador** (passado por mensagem ao codador em 2026-11-14; transcrito em português pelo codador, sem mudar o
conteúdo). Substitui, no ponto 2 de 7.9.46, a frase "com `base` imediata **ou phi/select de imediatos** (cada folha válida
é um array)", e os itens de aceite do zip de 7.9.46 que não puderam ser cumpridos.

**Motivo.** A medida do codador (7.9.47): as regras de 7.9.46 ao pé da letra declaram 142 a 164 candidatos nos cinco
computes. As bases em phi encontradas pelas phis do deslocamento foram `Phi(#3, #128)` (a prevista), `Phi(#8, #128)`,
`Phi(#2048, #224)`, `Phi(#4096, #224)` e, no `46ead977825609d9`, `Phi(#137, #288)` de passo 64. O defeito é do desenho:
o ponto 2 deixou "base que é phi/select de imediatos" criar arrays, e isso transforma campos escalares e outras junções de
registrador em arrays de 16 slots (bases 8, 2048, 4096); a referência os poda com a pergunta de mapeamento, que nós não
temos.

**Regra que substitui "a base pode ser phi/select de imediatos".**
1. **Só uma base imediata cria array** (as formas portadas, como na referência).
2. Uma base que é phi/select de imediatos **não cria array nem descritor novo**. Cada folha L dela é tratada assim:
   - L não é slot de ponteiro (não alinhada a 8, ou não abaixo de `MaxConstBufferSize`): ignorada; não pode guardar
     ponteiro e não é contada em lugar nenhum.
   - L está num array **declarado por base imediata em qualquer lugar do mesmo programa**, mesmo constant buffer e mesmo
     passo (L == F.base + k * passo, com 0 <= k < `ARRAY_SLOTS`): a leitura é coberta por esse array; os candidatos dela
     são os slots dos arrays declarados que ela alcança (L + j * passo, j de 0 a `ARRAY_SLOTS` − 1) **que já estão
     declarados**; nenhum é acrescentado.
   - L é slot de ponteiro mas não está em array declarado: nenhum candidato; conta em `undeclared_dynamic_pointer_leaves`
     (é exatamente para isso que o contador existe).
   Isso exige conhecer os arrays de base imediata do programa inteiro antes de resolver as leituras de base em phi (uma
   primeira passada pelo programa, ou uma resolução adiada para o fim da coleta: escolha do codador, que diz qual). O
   resultado não pode depender da ordem dos blocos.
3. Um acesso cujas únicas folhas dinâmicas são folhas de base em phi sobre arrays declarados é rastreado pelos
   descritores desses arrays, como qualquer acesso com vários candidatos.
4. Todo o resto de 7.9.46 continua (holders, tabelas, ponteiros carregados que competem, ordem do orçamento, limites por
   estágio, política, contadores, `CACHE_VERSION`).

**Opções rejeitadas.** (c) manter as regras e levar a etapa B a 192 ou 256: módulos de 1,6 MB e 164 ligações por dispatch,
com 80 a 110 dispatches por quadro. (a) aceitar a base em phi só quando a phi está no próprio deslocamento lido: ad hoc
demais.

**Aceite novo (substitui os itens do zip de 7.9.46 que não puderam ser cumpridos).**
- Os cinco programas com limite de compute 128: **zero acesso não rastreado, zero descarte**; contagem de descritores
  como sair (a variante do codador sem a forma deu 66/82/106/82/82: dizer as finais e por que diferem dela, se diferirem;
  não gastar tempo conciliando com os 82/82/98/82/106 de 7.9.45, só dizer os dois). `undeclared_dynamic_pointer_leaves`
  pode ser diferente de zero só por folhas de base em phi fora de array declarado: listá-las por programa (cbuf, folha,
  passo) no relato. Se um acesso ficar não rastreado, parar e relatar a forma do endereço.
- Continua exigido: nenhum outro programa do zip muda de linha no relatório (fora os campos novos) nem de módulo, em 32,
  em 128 e com `direct`; `direct` igual byte a byte à base; limite 32 com descartes contados e sem estouro; `spirv-val`
  nos cinco; tamanhos dos módulos dos cinco em 128.
- Casos de IR novos, cada um derrubado por uma mutação: base em phi com folha num array declarado em outro lugar do
  programa por base imediata (coberta, sem descritor novo, acesso rastreado); o mesmo com a leitura de base imediata num
  bloco **depois** da leitura de base em phi (independência de ordem); base em phi com folha que é slot de ponteiro fora
  de array declarado (sem descritor, contada); base em phi com folha desalinhada (ignorada, não contada). Ajustar ou
  tirar os casos que afirmavam a regra antiga, dizendo quais.
- Rodar de novo o que a mudança pode afetar: os casos de storage/IR, o policy-harness só se a política for tocada,
  `msvc-check a48aef5b`, `code-index --check`.

#### 7.9.49 Relato: M17 fase 2, etapa A, ajuste de 7.9.48 (codador, 2026-11-14; `a0cd294e` e o commit deste relato)

```text
Item: M17 fase 2, etapa A, ajuste de 7.9.48. Commits: `a0cd294e` (1) e o deste relato. Relato: `gpu-contract-inventory.md` 7.9.49.
Harnesses: ir_suite [storage-table],[storage-untracked],[storage-array],[store-extent]: 18 casos / 19.986 asserções; [native-shader],[native-gpu],[store-extent] caso a caso: 471 passam (463 da base + 8 novos ou ampliados), as mesmas 3 falhas da base; caso oculto sobre o zip inteiro nos braços 128, 32 e `direct`: tabela abaixo. policy-harness não rodou (a política não foi tocada).
Mutações: 29 de 29 derrubadas por asserção, desfeitas (8 novas para a regra de 7.9.48; as 21 de 7.9.47 de novo, 5 com o padrão atualizado).
msvc-check: 10 file(s): 9 checked, 0 partial, 1 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: vk_pipeline_cache.cpp (sintaxe pelo msvc-check), gl_shader_cache.cpp (not checked: glad).
Só o Windows confirma: nada desta etapa sozinha (a etapa B liga os 128).
Custo esperado: com o limite 32 de hoje, até 32 ligações por dispatch nos cinco (hoje 8-9); com 128, 66 a 106; módulos de 0,84 a 1,14 MB.
Lacunas locais decididas: resolução adiada para o fim da coleta; forma da contagem (abaixo).
Parei por: fim da entrega.
```

**O que mudou (`a0cd294e`).** Em `global_memory_to_storage_buffer_pass.cpp`: `DynamicArrayForm` (antes `DynamicArrayForms`)
só cria array com base imediata; com base em phi/select de imediatos devolve as folhas e o passo. `CollectPointerSlots`
registra no `DynamicLeaf` os arrays de base imediata que reconhece (`arrays`) e as folhas de base em phi que podem guardar
ponteiro (`phi_bases`, com o `indirect` da leitura: `~0` para ponteiro lido do array, o deslocamento da entrada quando a
leitura é de tabela pelo slot); a folha que não pode guardar ponteiro é ignorada ali. `ResolvePhiBases`, chamada no
começo de `BindPhaseTwoCandidates`, resolve cada folha contra os arrays do programa inteiro. `CACHE_VERSION` 45 (Vulkan) e
24 (OpenGL).

**Decisões locais.**
- **Resolução adiada para o fim da coleta**, não uma primeira passada: os arrays e os slots declarados são juntados de
  todas as folhas antes de resolver qualquer uma, então a ordem dos blocos não muda o resultado (caso de IR nos dois
  sentidos).
- "Já declarados": slot com `indirect = ~0` que alguma folha declarou como ponteiro de array; entrada `(slot, indirect)`
  que alguma leitura de tabela declarou. "Array declarado": qualquer array de base imediata reconhecido no programa,
  também o de holders de uma leitura de tabela.
- **Contagem de `undeclared_dynamic_pointer_leaves`:** cada folha de base em phi fora de array conta uma vez (por leitura
  e por `indirect`); uma leitura sem nada ligado e sem essa folha conta uma vez, como antes. Assim uma leitura de base em
  phi descoberta não é contada duas vezes.
- Uma leitura cuja única forma é uma base em phi (folhas que podem guardar ponteiro) já entra como acesso de fase 2 na
  coleta (fica global, pendente do orçamento); se a resolução não lhe der candidato, fica não rastreada e contada.

**Casos de IR (mudados e novos; cada um derrubado por mutação).**
- Mudado: "a base that is a phi or select of immediates is one array per leaf..." (afirmava a regra antiga) virou "...
  declares no array of its own (7.9.48)": `Select(#3, #128)` sozinha não liga nada, 1 não rastreado, 1 folha; e, atrás de
  um select do deslocamento com um array de base imediata, o acesso é rastreado pelo array e a folha `#2048` ainda conta.
- Novos: folha num array declarado em outra leitura (`Select(#3, #144)` sobre o array de base 128: nenhum descritor novo,
  os dois acessos rastreados); independência de ordem (a leitura de base em phi num bloco coletado antes e depois da de
  base imediata); folha além dos 16 slots, entre dois slots e com outro passo (não coberta, contada); folhas que não podem
  guardar ponteiro (`#12`, `#0x10000`) ignoradas e não contadas.
- Mutações novas, todas derrubadas: folha sempre "no array"; folhas não registradas; folha desalinhada contada; resolução
  não chamada; resolução que acrescenta slots não declarados; folha descoberta não contada; resolução só contra os arrays
  da própria leitura; resolução na ordem de coleta (arrays acumulados acesso a acesso).

**Zip (caso oculto, fatos da RTX; base `89dabad2`; uma execução por braço; medido).** Em 128, 32 e `direct`, das 1.686
linhas e 1.686 módulos só os cinco programas mudam (campos de antes e módulo); `direct` igual byte a byte à base; as mesmas
14 falhas de tradução de compute; os três do FE com `undeclared_leaves=1` em todos os braços, como em 7.9.47. Os módulos
dos cinco passam no `spirv-val` em 128 e em 32.

| programa | limite 128: descritores (palavras + entradas) / não rastreados / descartes / folhas não declaradas | limite 32: não rastreados / descartes / folhas | módulo: base → 32 → 128 |
| --- | --- | --- | --- |
| `46ead977825609d9` | 66 (42 + 24) / 0 / 0 / 5 | 20 / 34 / 11 | 332 → 512 → 844 KB |
| `c98a0371caf8c2c2` | 82 (58 + 24) / 0 / 0 / 5 | 34 / 50 / 22 | 311 → 491 → 944 KB |
| `e28a0a96482ffe9c` | 82 (58 + 24) / 0 / 0 / 4 | 34 / 50 / 21 | 293 → 473 → 926 KB |
| `81ae3d1dcfd15a60` | 82 (58 + 24) / 0 / 0 / 5 | 34 / 50 / 22 | 311 → 491 → 944 KB |
| `a4a5ce9a34962bfd` | 106 (76 + 30) / 0 / 0 / 4 | 33 / 74 / 21 | 317 → 490 → 1.142 KB |

**Contagens.** As finais (66/82/106/82/82) são as da variante de rascunho sem a forma (7.9.47): as folhas cobertas (`#128`
e `#224`, passo 16) não acrescentam descritor; a diferença para a variante é a cobertura (lá 2 acessos não rastreados por
programa, aqui 0). 7.9.45 dizia 82/82/98/82/106 para `46ead`/`c98a`/`e28a`/`81ae`/`a4a5`; não conciliei.

**Folhas de base em phi fora de array declarado** (todas no `cb4`; a que tem "holder" é leitura de tabela pelo slot,
`indirect` 0):

| programa | folhas |
| --- | --- |
| `46ead977825609d9` | 2048 passo 16; 4096 passo 16; 288 passo 64; 8 passo 16; 8 passo 16 (holder) |
| `c98a0371caf8c2c2` | 2048/16; 4096/16; 8/16 em duas leituras; 8/16 (holder) |
| `e28a0a96482ffe9c` | 2048/16; 4096/16; 8/16; 8/16 (holder) |
| `81ae3d1dcfd15a60` | 2048/16; 4096/16; 8/16 em duas leituras; 8/16 (holder) |
| `a4a5ce9a34962bfd` | 2048/16; 4096/16; 8/16; 8/16 (holder) |

**`native-ir-diff` contra o Lichii `87d84d5`.** Os nossos descritores contêm todos os da referência nos quatro que ela
traduz, menos o fantasma `cb4:1120403456`; temos a mais 3 (`46ead`) e 19 (os outros três) entradas que ela corta no teto
de 64; `a4a5ce9a34962bfd` ela não traduz.

**Achado lateral (sem ação).** Os três do FE com `undeclared_leaves=1` têm um `LoadGlobal64` cujo endereço não é holder
de cbuf. No `3184f1ab53f37092_cs` (lido no IR depois dos passes, sem identificar qual dos `LoadGlobal64` é a folha), os
endereços de 64 bits são `PackUint2x32(CompositeConstructU32x2(Phi(...), Phi(...)))` em que a palavra baixa é uma phi de
palavras do `cb0` (`[432]`, `[352]`, `[360]`) somadas a deslocamentos calculados (`(x << 1)`, `IAdd32` de registradores)
e de valores inteiros (`SMin32(...) << 3`, selects): ponteiro de cbuf mais deslocamento não imediato dentro de uma phi,
forma que nenhuma das fases reconhece como holder.

**Não rodou.** Windows; policy-harness (política intocada); storage-cache-harness (cache de buffers intocado).

#### 7.9.50 M17, fase 2, etapa B: ligação de até 128 storage buffers em compute. Desenho fechado (planejador, 2026-11-14; pré-revisão própria por ordem do usuário, sem revisão do papel revisor)

**Por que agora.** A rodada da fase 1 que esta etapa esperava está feita (`native-shader-gaps.md` S16.34 a S16.36), e a
fase 2 é o teste da hipótese mais forte para a sombra que pisca (S16.35). A etapa A (7.9.47 a 7.9.49) deixa os cinco
computes com 66 a 106 descritores quando o limite de compute é 128; hoje o cache de buffers passa 32 e o tradutor corta
(20 a 34 acessos continuam sem buffer). Esta etapa sobe o limite **só no Vulkan e só em compute**.

**Fatos medidos que a condicionam.** 80 a 110 dispatches nativos por quadro no Ocarina e ~215 no FE (S16.34, S16.36),
quantos dos cinco programas não se sabe; por dispatch desses programas, 42 a 76 palavras de cbuf distintas e 24 a 30
entradas de tabela (7.9.49).

**Desenho.**
1. **Constantes** (`buffer_cache_base.h`): `NUM_STORAGE_BUFFERS` continua 32 e passa a ter `static_assert` de igualdade
   com `Shader::Info::MAX_GRAPHICS_SSBOS`; `NUM_COMPUTE_STORAGE_BUFFERS = Shader::Info::MAX_SSBOS` (128).
2. **Só o lado de compute cresce:** `compute_storage_buffers`, a linha de compute dos dois memos de 7.9.37
   (`native_storage_memo`, `storage_resolve_memo`; a forma fica a critério do codador: segunda dimensão em 128 ou vetor
   próprio de compute, desde que o acesso de gráficos não mude), e o que mais for indexado por posição de storage de
   compute (o codador lista no relato tudo o que achou com `NUM_STORAGE_BUFFERS` e diz, por ocorrência, gráficos ou
   compute).
3. **Máscaras de compute** (`enabled_compute_storage_buffers`, `written_compute_storage_buffers`): tipo de 128 bits num
   cabeçalho puro novo (dois `u64`; ligar, testar, limpar, contar, percorrer os bits ligados em ordem crescente), com
   harness na nuvem e mutações. **As máscaras `u32` de gráficos e o `ForEachEnabledBit(u32, …)` não mudam.**
4. **Quem passa o limite:** o cache de pipelines do Vulkan passa `NUM_COMPUTE_STORAGE_BUFFERS`; **o do OpenGL continua
   passando 32** (o usuário roda Vulkan; os limites de binding do GL não foram conferidos). A réplica do caso oculto
   (`native_shader_captured.cpp`) acompanha o Vulkan, e a chave de teste `EDEN_NATIVE_COMPUTE_STORAGE_BUFFERS` continua
   valendo para o braço de 32.
5. **Sem pergunta nova na ligação:** cada posição segue o caminho que já existe (`BindComputeStorageBuffer` com
   `indirect_offset`, `ResolveTableEntry`, os motivos de binding nulo contados). Slot nulo ou não mapeado sai cedo.
6. **Memo:** o de 7.9.37 já cobre o binding nativo por posição; passa a ter 128 posições na linha de compute. **Nada de
   memo novo nesta etapa**: primeiro a medida (ponto 7). As duas leituras de cada entrada de tabela ficam como na fase 1.
7. **Medida embutida** (sob `BackStats::Enabled()`, na linha `Native storage bindings` ou numa linha própria): dispatches
   por segundo de programas com mais de 32 storage buffers, bindings de storage por segundo vindos deles, e quantos
   desses saíram como binding nulo. É o dado que decide se a etapa seguinte precisa de memo por dispatch.
8. **O dump passa a gravar as palavras dos descritores** (commit próprio): quando o dump de shaders está ligado, as
   palavras de cbuf de cada descritor de storage de um programa nativo são lidas para o ambiente antes de gravar o
   `.env` (hoje só entram as que o tradutor leu, e a declaração estrutural não lê nenhuma: 7.9.45). Sem o dump ligado,
   nada muda. Se isso exigir mexer no formato do `.env` ou no registro do cache de pipelines, parar e reportar.
9. `CACHE_VERSION` do Vulkan sobe (a tradução dos cinco muda com o limite); o do OpenGL não precisa (continua em 32) e o
   codador diz se subiu assim mesmo.

**O que não muda:** todo o caminho de gráficos (constante, máscaras, vetores, custo por draw); o OpenGL; programas de
compute com até 32 descritores (mesmos índices, mesmas ligações); as janelas de 7.9.22; o roteamento no shader.

**Riscos declarados.** (a) `buffer_cache.h`, `buffer_cache_base.h`, os pipelines e o cache de pipelines **não compilam
na nuvem**: a primeira compilação é a do usuário; por isso o cabeçalho puro e o mínimo de lógica nova nos arquivos que
só o MSVC vê. (b) Custo por dispatch com até 106 posições (ponto 7 mede). (c) Módulos de ~1 MB nesses cinco programas:
compilação mais lenta na primeira vez. (d) A palavra além do fim do array (7.9.44, ponto 3).

**Volta sem recompilar:** `EDEN_POLICY=native_table_pointers=direct` devolve a fase 1 (os cinco voltam a 8 ou 9
descritores), com o cache de shaders fora do lugar.

**Testes e aceite.**
- Harness do tipo de máscara (ligar/testar/limpar/contar/percorrer nas duas metades, bit 63/64/127, ordem), com mutações.
- `storage-cache-harness` e os harnesses que cobrem cabeçalhos tocados; `msvc-check` sobre a entrega, zero achados, e a
  lista do que ele não confere.
- Caso oculto no zip **novo** (8.524 arquivos, `docs/dumps/README.md`, chegada `2026-11-14-ocarina-6423987`), fatos da
  RTX: com o limite que o Vulkan passa (128), os cinco programas com zero não rastreado e zero descarte; **nenhum outro
  programa muda** de linha nem de módulo contra a base desta etapa; `spirv-val`.
- Leitura cruzada obrigatória, dita no relato: toda ocorrência das duas máscaras de compute e de
  `compute_storage_buffers` no repositório, com o que mudou em cada uma (a nuvem não compila esses arquivos; o que
  protege é a leitura).

#### 7.9.51 Relato: M17 fase 2, etapa B, até 128 storage buffers em compute no Vulkan (codador, 2026-11-14; `3dc6b0fd..cdb86cf0`)

```text
Item: M17 fase 2, etapa B (7.9.50). Commits: `3dc6b0fd..cdb86cf0` (4 commits, branch `refactor-lowering`). Relato: `gpu-contract-inventory.md` 7.9.51.
Harnesses: storage-cache-harness: 27 casos / 1.303 a 1.356 asserções (conforme o modo), -O2 e ASan+UBSan, estatísticas off/on/verify, sementes 1, 11 e 12, em `3dc6b0fd` (25 casos) e em `90d661b0`; ir_suite [shader-dump-env]: 2 casos / 27 asserções; caso oculto [.native-shader-captured] sobre o zip inteiro (8.524 arquivos, fatos da RTX) na base `b78e8a56` e na entrega: tabela abaixo.
Mutações: 25 de 25 novas derrubadas por asserção (11 do cabeçalho, 11 das receitas extraídas, 3 do dump); mutants.py inteiro do storage-cache-harness em `90d661b0`: 171 de 171 derrubadas por asserção nos modos off, on e verify, controle 0 de 27 em cada grupo, saída 0.
msvc-check: 10 file(s): 9 checked, 0 partial, 1 not checked, 0 failed; 0 finding(s) (contra `b78e8a56`); `--all-lines` em `vk_buffer_cache_base.cpp` (a instanciação do `BufferCache` do Vulkan) e `vk_compute_pipeline.cpp`: 0 finding(s).
Não compilou na nuvem: `buffer_cache.h` e `buffer_cache_base.h` (templates; a instanciação do Vulkan passou pelo clang do msvc-check, a do OpenGL não: glad), `vk_pipeline_cache.cpp`, `vk_compute_pipeline.h`, `back_thread_stats.cpp` (sintaxe pelo msvc-check), `gl_shader_cache.cpp` (not checked: glad).
Só o Windows confirma: que os cinco computes ligam 66 a 106 storage buffers sem erro de validação nem queda de quadro; a linha nova da medida; a sombra que pisca (S16.35).
Custo esperado: caminho por dispatch de compute: nos cinco programas, 66 a 106 ligações por dispatch (eram 8 ou 9); quantos dispatches deles por quadro só a linha nova diz (Ocarina). Gráficos e computes de até 32 descritores: as mesmas operações; `MarkWrittenBuffer` percorre 128 ligações de compute (eram 32) a cada buffer apagado.
Lacunas locais decididas: forma dos memos (segunda dimensão 128 para todas as linhas); critério de "nulo" na medida; dump só no caminho vivo (abaixo).
Parei por: fim da entrega.
```

**O que mudou.**
- `3dc6b0fd`: cabeçalho puro `video_core/buffer_cache/compute_storage_mask.h`: `ComputeStorageMask` (dois `u64`; `Set`, `SetIf`,
  `Test`, `Reset`, `Count`, `None`, `ForEach` em ordem crescente) e `NoteWideComputeStorage` (a conta de um dispatch com
  mais de 32). Ainda sem uso no emulador.
- `90d661b0`: pontos 1, 2, 3, 5, 6 e 7. `NUM_STORAGE_BUFFERS` continua 32 com `static_assert` de igualdade com
  `Shader::Info::MAX_GRAPHICS_SSBOS`; `NUM_COMPUTE_STORAGE_BUFFERS = Shader::Info::MAX_SSBOS` (128), com `static_assert`
  contra `ComputeStorageMask::BITS`. Crescem só `compute_storage_buffers`, as duas máscaras de compute (agora
  `ComputeStorageMask`) e a segunda dimensão dos dois memos de 7.9.37. `ForEachEnabledBit(u32, …)` não muda; entra uma
  sobrecarga para `ComputeStorageMask`. Ponto 7: `NoteWideComputeStorageStats`, chamada no começo de
  `BindHostComputeStorageBuffers`, volta na hora com as estatísticas desligadas.
- `5a7732f5`: pontos 4 e 9. O cache de pipelines do Vulkan passa `NUM_COMPUTE_STORAGE_BUFFERS`; o do OpenGL continua com
  `NUM_STORAGE_BUFFERS` (só o comentário muda). `CACHE_VERSION` do Vulkan 46; **o do OpenGL não subiu** (continua 24: a
  tradução do OpenGL não muda). As duas réplicas do host no caso oculto passam 128;
  `EDEN_NATIVE_COMPUTE_STORAGE_BUFFERS` continua dando o braço de 32.
- `cdb86cf0`: ponto 8, em commit próprio (abaixo).

**Linha nova (ponto 7), dentro de `Native storage bindings (7.9.2)`, depois das entradas de tabela:** `dispatches with more
than 32 storage buffers (7.9.50) N/s, their storage bindings N/s, of them null N/s;`. Conta, por chamada de
`BindHostComputeStorageBuffers` (uma por dispatch configurado), o programa com mais de 32 posições ligadas, as suas
ligações e as que saíram nulas.

**Decisões locais.**
- **Memos:** segunda dimensão `NUM_COMPUTE_STORAGE_BUFFERS` em todas as linhas (a de compute é `NUM_STAGES`). As linhas de
  gráficos usam as 32 primeiras posições como antes; o acesso não muda. Custo: memória (as cinco linhas de gráficos
  ficam com 96 posições sem uso cada), nenhum caminho a mais.
- **"Nulo" na medida:** ligação com `device_addr == 0`, que é o `NULL_BINDING` de todos os motivos contados na mesma linha
  (e o caso em que `FindBuffer` devolve o buffer nulo). Uma ligação pulada por cbuf desligado ("Skipped binding SSBO")
  não é nula por esse critério (comportamento herdado: a posição fica ligada com o que tinha).
- **Medida por chamada de `BindHostComputeStorageBuffers`**, não em `UpdateComputeStorageBuffers`: esta repete quando um
  buffer é apagado no meio da atualização e contaria duas vezes.

**Ponto 8 (`cdb86cf0`).** Com o dump de shaders ligado, depois de criar um pipeline de compute **nativo** a partir do
ambiente vivo, as duas palavras do ponteiro de cada descritor de storage (`cbuf_offset` e `+4`, só nos bancos que o QMD
liga) são lidas para o ambiente e o programa é gravado de novo (`ShaderDumpEnv::ReadStorageDescriptorWords`; a lista vem de
`ComputePipeline::StorageBufferDescriptors`). **Não mexe no formato do `.env` nem no do registro do cache de pipelines:**
são mais leituras de cbuf do mesmo ambiente. Consequência dita: com o dump ligado, o registro que o cache de pipelines
grava para esse programa também guarda essas palavras (mesmo formato; o leitor só as usa se o tradutor as pedir). Fica
só no caminho vivo: um programa vindo do cache em disco tem `FileEnvironment`, que recusaria (exceção) uma palavra que
não gravou; o banco desligado não é lido porque `ComputeEnvironment::ReadCbufValue` tem `ASSERT` sobre ele. Fora do
ponto: gráficos e o dump depois de uma tradução que falhou.

**Zip (caso oculto, fatos da RTX `host-rtx5060ti-610.88`, `EDEN_NATIVE_INFO_REPORT`, `EDEN_NATIVE_SPIRV_CHECK`,
`EDEN_NATIVE_SPIRV_OUT`, backend com Sirit v1.0.5; uma execução por braço; medido).** Totais iguais nos dois braços:

| estágio | base `b78e8a56` | entrega |
| --- | --- | --- |
| compute | 206 programas (174 com `.env`), 14 falhas, 192 traduzidos e emitidos | igual |
| fragmento | 888 (49 sem `.env`, 6 com `.env` sem estágio), 833 traduzidos e emitidos | igual |
| vértice | 761 (48 sem `.env`), 713 traduzidos e emitidos | igual |
| mesh / task | 26 / 2 traduzidos e emitidos | igual |

As 14 falhas são as mesmas de 7.9.47 (12 "constant read the emulator did not make", 1 "Failed to track indirect branch").
Das 1.766 linhas do relatório e 1.766 módulos, **só os cinco mudam** (linhas comparadas ordenadas; módulos byte a byte):

| programa | base (32): não rastreados / descartes / folhas | entrega (128): não rastreados / descartes / folhas | módulo, bytes |
| --- | --- | --- | --- |
| `46ead977825609d9` | 20 / 34 / 11 | 0 / 0 / 5 | 511.632 → 844.232 |
| `c98a0371caf8c2c2` | 34 / 50 / 22 | 0 / 0 / 5 | 491.192 → 943.696 |
| `e28a0a96482ffe9c` | 34 / 50 / 21 | 0 / 0 / 4 | 473.160 → 925.680 |
| `81ae3d1dcfd15a60` | 34 / 50 / 22 | 0 / 0 / 5 | 491.192 → 943.696 |
| `a4a5ce9a34962bfd` | 33 / 74 / 21 | 0 / 0 / 4 | 489.812 → 1.141.708 |

`spirv-val --target-env vulkan1.3 --scalar-block-layout` sobre os 1.766 módulos de cada braço: 1.765 passam nos dois; a
mesma falha nos dois, `04007ef01f8ae000_2cc7874b7b861059_fs` (FE: `OpDecorate %gl_PrimitiveID BuiltIn PrimitiveId` sem a
capacidade), anterior a esta etapa. Os cinco passam.

**Leitura cruzada (o que a nuvem não compila).** Toda ocorrência de `enabled_compute_storage_buffers`,
`written_compute_storage_buffers`, `compute_storage_buffers`, `total_compute_storage_buffers`, `NUM_STORAGE_BUFFERS` e
`NUM_COMPUTE_STORAGE_BUFFERS` em `src` e `tools` (no commit `cdb86cf0`):

| onde | lado | o que mudou |
| --- | --- | --- |
| `buffer_cache_base.h`, constantes e `static_assert` | ambos | `NUM_COMPUTE_STORAGE_BUFFERS` novo; asserts de igualdade com `MAX_GRAPHICS_SSBOS` e com `ComputeStorageMask::BITS` |
| `buffer_cache_base.h`, `storage_buffers` | gráficos | nada (32) |
| `buffer_cache_base.h`, `compute_storage_buffers`, as duas máscaras | compute | 128; `ComputeStorageMask` |
| `buffer_cache_base.h`, `total_compute_storage_buffers` | compute | nada (`u32`; o desconto usa `Count()`) |
| `buffer_cache_base.h`, `native_storage_memo`, `storage_resolve_memo` | ambos (linha 5 = compute) | segunda dimensão 128 |
| `buffer_cache.h`, `UnbindComputeStorageBuffers` | compute | `Count()` e `Reset()` |
| `buffer_cache.h`, `BindComputeStorageBuffer` | compute | `Test`, `Set`, `SetIf`; o limite de posição é `size()` (128) |
| `buffer_cache.h`, `BindHostComputeStorageBuffers` e `NoteWideComputeStorageStats` | compute | `Test`; medida |
| `buffer_cache.h`, `DoUpdateComputeBuffers` (armazenamento agrupado) | compute | `Test` |
| `buffer_cache.h`, `UpdateComputeStorageBuffers` | compute | `Test`; linha `NUM_STAGES` do memo, índice até 127 |
| `buffer_cache.h`, `replace` em `MarkWrittenBuffer` | compute | nada no código (`std::span`); percorre 128 |
| `vk_pipeline_cache.cpp`, `max_compute_storage_buffers` | compute | 128 |
| `gl_shader_cache.cpp`, `max_compute_storage_buffers` | compute | nada (32), comentário |
| `global_memory_to_storage_buffer_pass.cpp`, `StorageBufferLimit`; `shader_info.h`; `host_translate_info.h` | ambos | nada (a etapa A já lê o limite) |
| `native_shader_captured.cpp`, as duas réplicas e `UserHost` | compute | 128; comentário |
| `native_shader.cpp` (quatro casos com 128 explícito), `native-ir-diff/drv.cpp` | compute | nada |
| `storage-cache-harness` `fakes.h` e `cases.cpp` | ambos | a réplica acompanha (constante, máscaras, memos, `ForEachEnabledBit`, campos que as receitas novas leem) |

Também conferido por leitura, sem mudança: o layout e a alocação de descritores do Vulkan dependem só dos tamanhos
(`DescriptorLayoutBuilder` e `NumDescriptorEntries` em `pipeline_helper.h`, `MakeBankInfo`/`AllocatePool` em
`vk_descriptor_pool.cpp`, `UpdateDescriptorQueue::Acquire` pelo número de entradas, o anel de descriptor buffer pelo
tamanho do layout com recuo para conjuntos quando não cabe); o descritor por push cai para os outros dois quando passa
de `MaxPushDescriptors`. O limite dinâmico de storage buffers de alguns drivers (`ShouldLimitDynamicStorageBuffers`)
continua contando compute; com ele ligado, as posições além do limite são puladas com o aviso de sempre.

**Mutações (todas por asserção, desfeitas).** Cabeçalho (11): palavra baixa em `Set`, `Test`, `Reset`, `Count`, `None` e no
percurso; `SetIf` sem o valor; percurso sem o deslocamento da palavra; limite exclusivo; nulos e ligações não contados.
Receitas extraídas (11): `SetIf` virando `Set`; `Unbind` sem limpar a escrita e sem descontar o total; posição além do
array aceita; total contado em toda ligação; portão das estatísticas tirado (modo off); dispatch não contado; nulo pelo
buffer em vez do endereço; limite de gráficos trocado pelo de compute; nulos e reset fora do relatório. Dump (3): segunda
palavra, primeira palavra, máscara de bancos ignorada.

**Não rodou.** Windows; o caso oculto com `EDEN_NATIVE_COMPUTE_STORAGE_BUFFERS=32` (a etapa A já tem esse braço, e o
tradutor não mudou); o resto do `native_shader.cpp` (o tradutor não mudou); policy-harness (nenhuma política tocada); a
instanciação do OpenGL (`gl_buffer_cache_base.cpp`, glad).

**O que a rodada no Windows precisa mostrar.** `[Policy] effective` com `native_table_pointers=bind`; com
`EDEN_BACK_THREAD_STATS=1`, na linha `Native storage bindings (7.9.2)` o trecho `dispatches with more than 32 storage
buffers (7.9.50) N/s, their storage bindings N/s, of them null N/s;` com N > 0 no Ocarina; nenhum `Storage buffer index
… exceeds maximum storage buffer count`; nenhum `Compute pipeline … failed` dos cinco hashes; o cache de shaders é
refeito (versão 46).

#### 7.9.52 Fase 2 de M17: leitura do planejador e integração no `dev` (planejador, 2026-11-14)

**Integrado por `--ff-only`:** a etapa A (`44776300`, `c917113e`, `43a9340a`, `9cf28f91`), a etapa B (`9afdb8fe`,
`9ded3a5c`, `1210e671`), o dump das palavras dos descritores (`044345e2`) e, do lote de `native-shader-gaps.md` S16.37, as
três chaves (`53a3a064`, `865369f0`, `005269a2`). São os SHAs depois do rebase sobre o `dev`; os relatos 7.9.47, 7.9.49 e
7.9.51 e S16.38 citam os de antes (`89dabad2`, `426ff4e8`, `a90ba798`, `a0cd294e`, `3dc6b0fd`, `90d661b0`, `5a7732f5`,
`cdb86cf0`, `76e2f1b0`, `0eb0903b`, `72083ed2`, na mesma ordem).

**O que o planejador leu (grau: leitura de diff, sem compilar):** o diff inteiro de `buffer_cache.h` e
`buffer_cache_base.h` (troca mecânica das duas máscaras de compute pelo tipo novo, `compute_storage_buffers` e a segunda
dimensão dos dois memos em 128, a medida sob `BackStats::Enabled()`; nenhum caminho de gráficos tocado);
`compute_storage_mask.h` inteiro (sem conversão implícita, então a sobrecarga nova de `ForEachEnabledBit` não disputa
com a de `u32`); os campos novos de `shader_info.h` e `host_translate_info.h`; quem passa o limite (Vulkan 128, OpenGL
32); `CanUsePushDescriptor` em `pipeline_helper.h` (um layout com mais descritores que `maxPushDescriptors` cai para
conjunto de descritores, que é o caso dos cinco programas); a regra de 7.9.48 em `DynamicArrayForms` antes do ajuste.
**Não leu:** o corpo novo do passe linha a linha (1.000 linhas com os testes), os três commits das chaves além do
relato, os harnesses. **Não conferido por ninguém na nuvem:** a compilação de `buffer_cache.h`, dos pipelines e do
cache de pipelines (o `msvc-check` confere sintaxe e a instanciação do Vulkan, não o OpenGL).

**Atribuição:** os commits da etapa B e das chaves trazem a linha de coautoria que a sessão do subagente indicou, que é
outra que a dos commits do planejador. Ficam como estão.

**Estado:** `implementado, aguardando Windows`. Pendência e roteiro em `windows-pending.md`, primeira linha. Sem
revisão do papel revisor (`inbox/reviewer.md`).

### 7.10 Imagem recriada a cada mudança de tamanho, com upload da memória do jogo

#### 7.10.1 Medida no Ocarina com os contadores do P8 (planejador, 2026-11-11; build `db36b27`; zip `vibeden-logs-20261111-060133`)

Partidas em `docs/logs/2026-11-11-p8-db36b27/`: Ocarina `055921` (`base`, cabana, girando a câmera pelo mesmo eixo; cena
de 58 a 124 s do log) e FE `060126` (`base`, praça). Linha `View resolution (P8)` (`history/mechanical-lot-2026-11-10.md` P8.1).

- **O que o `resolve` gasta é upload (medido, uma partida).** Em cada relatório o tempo do caminho "upload" (77 a 620
  ms/s) acompanha o span `resolve` (10 a 63%); entrada de tabela nova custa 2 a 6 ms/s, criação 1 a 4 ms/s, aliases
  zero. Parado, antes de girar (62 a 66 s): zero imagem criada, zero upload, `resolve` 2%.
- **O cache cria e apaga imagens o tempo todo enquanto a câmera gira:** 39 a 166 imagens criadas/s e 20 a 218 apagadas/s;
  primeiros envios 65 a 461 MiB/s; reenvios no mesmo endereço 24 a 275 MiB/s, **100% deles com os mesmos bytes do envio
  anterior**, em todos os relatórios.
- **Não é marcação por página nem tabela reescrita (as hipóteses 2 e 1 de P8 caem):** zero escrita marcou imagem como
  modificada em toda a partida; entradas reescritas zero enquanto gira.
- **A imagem campeã é a mesma em todos os relatórios e muda de tamanho:** endereço `0x8150c61000`, formato 105
  (`D32_FLOAT`), quadrada, com lado 1179, 1919, 1569, 1767, 1617, 1543, 1892, 1905, 1553, 1868, 1842, 1500, 1615 e 1908
  nos relatórios sucessivos, reenviada 3 a 17 vezes por intervalo de 4 s; 14 a 50 imagens distintas reenviadas por
  intervalo. **Leitura (hipótese forte, falta ver o TIC ou o alvo de render):** um alvo de profundidade de resolução
  variável (mapa de sombras ou buffer de resolução dinâmica) que o jogo redimensiona no mesmo endereço.
- **O mecanismo (verificado por leitura, `texture_cache.h`, `JoinImages`):** uma imagem pedida com outro tamanho no mesmo
  endereço é uma imagem nova; a antiga é apagada como sobreposição e a nova passa por `RefreshContents`, que envia a
  memória do jogo inteira (o comentário `TODO: Only upload what we need` está lá desde o yuzu). Para um alvo que a GPU
  vai limpar e desenhar, esse envio é trabalho jogado fora: são os bytes idênticos da métrica 1.
- **As travadas longas:** a pior chamada tem 740 a 784 ms de trabalho com 2 imagens criadas e 2 envios de 34.408 KiB, e
  volta a cada ~16 s (74, 90, 106 e 115 s). No CSV, 24 quadros acima de 120 ms somam 8,5 s de 53 s; mediana 36,3 ms.
  **Interferência da ferramenta:** o hash da métrica 1 roda dentro desse tempo; as travadas de 0,8 a 1,4 s já existiam
  no `f2c2daf`, sem o hash (7.5.52), então ele não as cria, mas a duração exata está inflada por ele.
- **Fork de referência (lido, `Frizti/Fritchii` `f66ea63`, `texture_cache.h`):** `JoinImages` tem o mesmo `TODO` e o
  mesmo `RefreshContents` incondicional. O `RefreshContents` deles tem caminhos que o nosso não tem (imagem `Unbacked`
  que não envia nada, envio por camada escrita, envio em pedaços). Nenhum trata o redimensionamento no mesmo endereço;
  não é porte direto.
- **FE, a mesma partida piora por causa do diagnóstico (hipótese forte).** FE `060126`: 7 a 15 FPS com 2.752 draws por
  quadro, `resolve` 21 a 43%, caminho "upload" 190 a 415 ms/s para 3 a 7 envios/s (~59 ms por envio; a pior chamada,
  593 ms para 4 envios de 5.472 KiB: ~9 MiB/s). No caminho de upload acelerado (`UploadImageContents`, ramo
  `AcceleratedUpload`) o `NoteUploadForStats` faz o hash de `mapped_span`, que é o **buffer de staging mapeado do
  Vulkan**: leitura de memória de escrita combinada, lenta. O Ocarina usa o outro ramo (`swizzle_data`, memória comum) e
  não sofre. O `f2c2daf`, uma hora antes e sem o P8, deu 19,2 a 19,7 FPS. **Correção pedida (mecânica):** nesse ramo,
  não ler o buffer mapeado; contar como "não hasheado". Confirma-se com o FE de volta a ~19,5.
- **O que fazer (rascunho de direção, sem desenho ainda):** não enviar a memória do jogo para uma imagem nova quando a
  sobreposição apagada no mesmo endereço era um alvo modificado pela GPU e nenhuma escrita da CPU tocou a faixa desde o
  último envio. É mudança de contrato do cache (quem é a fonte dos bytes de uma imagem recriada): pede desenho e
  revisão. A alternativa de reaproveitar a imagem maior com uma view do tamanho pedido fica para o desenho comparar.

#### 7.10.2 Correção de 7.10.1: quem apaga as imagens não está medido; FE confirmado sem as estatísticas (planejador, 2026-11-11)

- **Retirado de 7.10.1:** "a antiga é apagada como sobreposição" como mecanismo verificado. O que a leitura verifica é
  só a segunda metade: toda imagem nova passa por `RefreshContents` e recebe a memória do jogo (`JoinImages`). **Quem
  apaga** as 20 a 218 imagens por segundo o log não diz, e o código tem quatro caminhos (verificado por leitura,
  `texture_cache.h`):
  1. `JoinImages`, sobreposição resolvida (`ResolveOverlap`): a antiga é copiada para a nova e apagada;
  2. `JoinImages`, sobreposição ignorada (remapeada, ou mesmo endereço e tamanho numa faixa esparsa);
  3. `RunGarbageCollector`: com a memória de vídeo usada acima de `expected_memory`, apaga o que não é usado há 25
     quadros (10 no modo agressivo). Uma textura que sai do campo de visão por um segundo é apagada e volta com upload
     quando a câmera retorna: **casa com "cai mesmo girando pelo mesmo eixo pela décima vez"** e com os 14 a 50
     endereços distintos reenviados por intervalo, que uma imagem só de sombra não explica;
  4. `UnmapMemory`: o jogo desmapeia a faixa (o log tem rajadas de `Unmapped Device ReadBlock`).
  A imagem de profundidade que muda de lado continua medida; ela é um dos casos, não necessariamente o maior.
- **Antes do desenho, medir a causa (P8, métricas 7 e 8, `perf-ledger.md` 4):** imagens apagadas por caminho; memória
  usada contra `expected_memory` e `critical_memory`; e, das imagens criadas, quantas voltam a um endereço apagado há
  pouco, com a mesma descrição (recriação) ou com outro tamanho (redimensionamento). O conserto é diferente em cada
  caso: limite ou critério do coletor; não enviar memória para alvo recriado; ou tratar o desmapeamento.
- **FE sem as estatísticas (usuário, 2026-11-11, contador da tela, perfil `play`, build `db36b27`):** 20 a 21 FPS, raro
  19 ou 22. Confirma que a queda do FE em 7.10.1 vem do diagnóstico e não do jogo. Observação do usuário: o `play`
  costuma ficar ~1,5 FPS acima do `base` no FE; `AGENTS.md` 7 dizia "até ~0,5". Grau: observação de tela, não CSV;
  P4 de `perf-ledger.md` mediria.

#### 7.10.3 Quem apaga é o coletor: o teto de memória de vídeo é 7 GiB numa placa de 16 (planejador, 2026-11-11; build `d0ae8a1`; zip `vibeden-logs-20261111-062126`)

Partidas em `docs/logs/2026-11-11-p8-d0ae8a1/`: Ocarina `062001` e FE `062123`, `base`, com as métricas 7 e 8 do P8.

- **Todas as deleções do Ocarina girando a câmera são do coletor (medido, uma partida).** De 68 a 116 s: `the collector
  above the expected memory` 33 a 111/s e `above the critical memory` 0 a 122/s; **zero** por desmapeamento, zero por
  sobreposição copiada, zero por sobreposição não juntada, zero "outros". Parado (56 a 64 s): 4.461 MiB usados, zero
  deleção, zero upload, `resolve` 2%.
- **Os limites (medido na linha; origem verificada por leitura).** `expected_memory` 4.710 MiB e `critical_memory`
  6.348 MiB; usados 4.969 a 6.452 MiB enquanto gira. O log diz `Renderer.vram_usage_mode: Conservative` e `Available
  VRAM: 7.00 GiB`: em `vulkan_device.cpp` (`CollectPhysicalMemoryInfo`), fora do modo `Aggressive`, a memória de vídeo
  considerada é limitada a 6 GiB mais 1 GiB por fator de escala, qualquer que seja a placa. Os dois limites do cache
  saem desses 7 GiB (`texture_cache.h`, construtor). A placa do usuário tem 16 GB.
- **O ciclo:** o conjunto de texturas da cena passa de 4,7 GiB; acima disso o coletor apaga o que não é usado há 25
  quadros (10 acima do crítico); a câmera volta e a imagem é criada e enviada de novo. Origem das criadas enquanto gira:
  a mesma forma num endereço apagado há pouco 4 a 47/s (recriação pura), outro tamanho no mesmo endereço 4 a 30/s (o
  alvo de profundidade de 7.10.1), o resto sem imagem apagada nos dois últimos intervalos. Envios 65 a 474 MiB/s de
  primeira vez e 17 a 216 MiB/s reenviados, estes 100% idênticos.
- **O alvo que muda de tamanho alimenta o ciclo (verificado na linha):** cada tamanho novo é uma imagem a mais (~10
  MiB), e nenhuma é apagada pela junção (`an overlap copied into a new image` 0/s): ficam até o coletor. É lixo gerado
  a 4 a 30 imagens por segundo. Com o teto mais alto o coletor passa a tirar só o que está parado; **hipótese**, a
  rodada abaixo mede.
- **FE:** 19,45 FPS, 3.762 draws por quadro, trás 42,0 ms por quadro: o P8.3 corrigiu a interferência de 7.10.1. Mas o
  FE também vive acima do teto: **8.000 MiB usados contra 6.348 de crítico**, coletor acima do crítico 27 a 43
  imagens/s, 18 a 28 criadas/s. Lá custa pouco (upload 0 a 1 ms/s, `resolve` 3,9%): as imagens apagadas são pequenas.
- **Experimento, uma variável (o usuário roda):** opção do emulador `VRAM Usage Mode` em `Aggressive` (Gráficos,
  Avançado), mesmas duas partidas. Esperado no Ocarina: `expected` e `critical` perto da memória real, deleções do
  coletor perto de zero, upload e `resolve` baixos ao girar, travadas longas fora. Derruba a leitura: deleções e
  `resolve` iguais com os limites altos.
- **Depois do experimento, o que fica para desenho:** (a) o padrão do teto: `Conservative` com 7 GiB fixos protege
  placa de 8 GB e estrangula as maiores; um teto proporcional à memória real da placa é mudança de padrão (`AGENTS.md`
  4: A/B, e medida nos jogos de referência); (b) o alvo recriado a cada tamanho, com upload da memória do jogo, que
  continua sendo lixo e trabalho mesmo com memória sobrando.

#### 7.10.4 Requisito: placa de 8 GB é alvo; subir o teto não é o conserto (usuário, 2026-11-11)

O usuário pretende distribuir o emulador ("quem tem 8 GB vai sofrer?"). Consequências para o desenho de 7.10:

- **Subir o teto resolve só para quem tem memória sobrando.** Numa placa de 8 GB os ~7 GiB de hoje já são o teto certo
  (o sistema e o compositor ficam com o resto): ela roda como a do usuário roda hoje no modo `Conservative`. Não piora,
  mas não ganha nada com um teto proporcional.
- **O que serve às duas, em ordem:** (1) parar de gerar lixo: o alvo recriado a cada tamanho (4 a 30 imagens de ~10 MiB
  por segundo, 7.10.3) é memória que a cena não precisa; (2) o coletor escolher melhor: tirar primeiro o que foi
  substituído (alvos de tamanho antigo) e só depois textura viva que saiu da tela, com folga entre começar e parar de
  apagar; (3) recriar custar menos: o envio de uma imagem de 34 MiB leva ~375 ms na thread de trás (7.10.1), e fora
  dela a mesma troca deixaria de travar o quadro; (4) o teto proporcional, que é o ganho de quem tem 12 ou 16 GB.
- **O que falta saber (o experimento de 7.10.3 mede):** quanto a cena do Ocarina e a praça do FE ocupam **sem** o
  coletor apertando, isto é, o patamar de memória usada com o teto alto. Se o Ocarina estabiliza perto dos 4,5 GiB que
  usa parado, cabe em 8 GB depois do item (1); se sobe sem parar, o lixo é o problema dominante. No FE, os 8,0 GiB
  usados incluem tudo o que o processo tem na placa (a medida vem do orçamento de memória do driver, não só das
  texturas): falta a repartição.

#### 7.10.5 Experimento com o teto alto: as travadas caem, a memória enche em 30 s (planejador, 2026-11-11; build `d0ae8a1`; zip `vibeden-logs-20261111-062746`)

Ocarina `062734`, `base`, `vram_usage_mode: Aggressive` (`Available VRAM: 13.92 GiB`; limites 11.800 e 13.438 MiB), cabana,
girando a câmera de 91 a 148 s do log. Em `docs/logs/2026-11-11-p8-d0ae8a1/`. Uma partida; não é A/B (outro caminho).

- **Quadro:** 28,1 FPS de média de 115 a 148 s, mediana 33,1 ms, p95 54 ms (com o teto baixo, 7.10.3: mediana 37,4 ms,
  p95 105 ms). Nos 57 s girando, 8 quadros acima de 120 ms somam 3,1 s (eram 24 somando 8,5 s de 53 s); um de 1,58 s.
- **O coletor some enquanto há memória, e a memória não para de subir:** 4.438 MiB parado (87 s); girando, 5.883, 6.641,
  8.597, 10.423, 11.976, 12.896, 13.486 MiB em relatórios de 4 s, com **zero deleção** até passar do limite esperado aos
  107 s. São ~300 MiB/s de imagens novas numa cabana fechada. Depois o coletor entra e o uso oscila entre 9,2 e 11,7 GiB.
  **A cena não tem um tamanho estável: o que enche a memória é lixo** (medido). A pergunta de 7.10.4 está respondida:
  o conjunto vivo é o de parado, ~4,4 GiB, e cabe em 8 GB; o resto é gerado.
- **O gerador:** 18 a 104 imagens criadas por segundo o tempo todo; primeiros envios 56 a 292 MiB/s e reenvios no mesmo
  endereço 69 a 231 MiB/s, idênticos. Quando o coletor volta a apagar, a origem "outro tamanho no mesmo endereço"
  aparece a 13 a 37/s e passa da recriação pura (2 a 30/s). **Leitura (hipótese forte):** resolução dinâmica: ao girar,
  o jogo muda o tamanho dos alvos de render a cada quadro, e cada tamanho novo é uma imagem a mais no cache, enviada da
  memória do jogo e nunca apagada pela junção.
- **O que sobra com a memória folgada (relatório de 131 s, 40,7 mil draws/s):** trás ocupada 74,8%: draws 30,7% (dos
  quais `resolve` 8,0%), métodos fora de draw não atribuídos 22,7%, clear 8,1%, inline upload 6,2%, compute 4,6%,
  composite 2,4%. A frente drena a trás 22,5 mil vezes por segundo (18,5 mil por `macro memory`) e espera 607 ms/s.
- **Por que girar custa (medido):** parado o jogo manda 591 draws por quadro (41,6 FPS); girando, 1.366. O custo total da
  trás por draw é ~21 µs contra ~11 µs no FE: metade do tempo da trás no Ocarina não está nos draws.

#### 7.10.6 Rascunho do desenho: uma imagem nova não envia memória que ninguém vai ler, e o coletor tira primeiro o que foi substituído (planejador, 2026-11-11; classe contrato; espera revisão)

**Problema verificado.** `JoinImages` chama `RefreshContents` em toda imagem nova (`texture_cache.h`, comentário
`TODO: Only upload what we need`): um alvo de render criado com outro tamanho recebe a memória do jogo inteira antes de
o jogo limpá-lo. A imagem de tamanho antigo não é resolvida como sobreposição (`ResolveOverlap` com tamanho estrito),
fica como alias ou sobreposição ruim e só sai pelo coletor, que no modo normal **não** apaga imagem modificada pela GPU
(`must_download`) e, acima do limite, a apaga com download e `Finish`. Efeito medido: 7.10.3 e 7.10.5.

**Parte A, envio adiado (exata, sem relaxamento).** Uma imagem nova sem cópia de sobreposição a receber (nenhuma entrada
em `join_copies_to_do` e nenhum alias) não passa por `RefreshContents` em `JoinImages`: continua `CpuModified`, e o
envio acontece no primeiro `PrepareImage`, como já acontece com qualquer imagem marcada. Se esse primeiro uso for um
clear completo de alvo de render (`UpdateRenderTargets`, `is_clear && IsFullClear`), `PrepareImage` com `invalidate` já
limpa a marca sem enviar: o envio some exatamente quando o conteúdo ia ser coberto inteiro. Com cópias a receber, fica
como hoje (o envio tem de vir antes das cópias). O conteúdo final é o mesmo de hoje em todos os casos.
- A conferir na revisão: todo caminho que usa a imagem criada passa por `PrepareImage` antes de ler (views, blits de
  `GetBlitImages`, DMA, `TryFindFramebufferImageView`), e o estado `Tracked`/não rastreada de uma imagem que fica
  `CpuModified` depois de registrada é coerente com `WriteMemory` e `UntrackImage`.

**Parte B, imagem substituída (mitigação declarada, `AGENTS.md` 4.1).** Uma imagem é **substituída** quando outra é
criada no mesmo `gpu_addr`, com o mesmo formato, tipo, amostras, níveis e camadas e outra largura ou altura, e a antiga
foi modificada pela GPU. A substituída: (1) é a primeira escolha do coletor, em qualquer modo, quando não é usada há N
quadros (proposta: os 25 do modo de prioridade); (2) é apagada **sem download**.
- **O que relaxa e para quem:** o conteúdo que só a GPU tinha, na forma antiga, não é escrito na memória do jogo. Só
  importa a um jogo que redimensiona um alvo e depois lê pela CPU, ou amostra na forma antiga, o conteúdo de antes.
- **Evidência:** 7.10.5 (300 MiB/s de imagens novas; memória de 4,4 para 13,5 GiB em 30 s; travadas com o teto baixo).
- **Exato continua selecionável:** política L4 `superseded_images` com `collect` (padrão) e `keep` (hoje).
- **Log e contadores:** valor efetivo na linha `[Policy]`; na linha `View resolution (P8)`, imagens marcadas como
  substituídas, apagadas como substituídas e envios adiados que nunca aconteceram (clear completo primeiro).
- **O que a derrubaria:** imagem errada num jogo de referência com `collect` e certa com `keep`; ou a memória
  continuar subindo com ela ligada (o lixo é outro).

**O que não muda:** a resolução de sobreposições e aliases; os limites e os modos do coletor para o que não é
substituído; `WriteMemory`; o caminho acelerado e o assíncrono de envio; o padrão de `vram_usage_mode`.
**Fora deste desenho, na fila:** teto proporcional à memória da placa; envio fora da thread de trás; os drenos
`macro memory`; a repartição dos métodos fora de draw (P3).
**Testes:** o cache de texturas não tem harness. A regra de substituição e a decisão "adia ou envia" saem para um
cabeçalho puro (como `resolve_stats.h`), com casos e mutações; a fiação é conferida por leitura e pelo Windows.
**Medidas (Windows):** Ocarina girando a câmera, `Conservative` e `Aggressive`: memória usada estável perto do patamar
de parado, deleções "substituída", envios por segundo, `resolve`, quadros acima de 120 ms; imagem (sombras e o que usar
alvos redimensionados). FE na praça contra a âncora. Bananza e Pokopia abrindo.
**Perguntas ao revisor:** (1) a parte A é mesmo exata, ou há leitor da imagem recém-criada que não passa por
`PrepareImage`; (2) o critério de "substituída" pega só alvos redimensionados, ou também um caso legítimo de duas
formas vivas no mesmo endereço (atlas, níveis vistos como base); (3) apagar sem download pode deixar a memória do jogo
pior do que hoje em algum caminho que a lê (DMA, `DownloadMemory` de vizinhos).

#### 7.10.7 Parecer do desenho sobre `a491621` (revisor, 2026-11-11)

**Veredito: bloqueado.** [B] abertos: **7.10-B1 a 7.10-B4**, juntos abaixo. Peça nova, classe contrato,
rodada única; alcance: 7.10.6 sobre as medidas de 7.10.1 a 7.10.5, sem revisão do diff de diagnóstico P8.

**Prioridade e contrato.** Atacar envios dispensáveis e retenção de formas antigas serve à prioridade de fazer o
Ocarina rodar mais rápido e ao requisito de 8 GB; subir o teto sozinho não serve. Manter a decisão no cache de
texturas da thread de trás e selecionar a concessão por política cabe no contrato de memória de
`architecture-plan.md` 2.2 (verificado). A parte B pode ser mitigação de 4.1, sem exigir coerência perfeita de dados
de imagem como condição de entrada. Isso não torna a parte A exata nem autoriza perder bytes de comandos.

**Respostas às três perguntas (leitura em `a491621`).**

1. **A não é exata como escrita.** Views de shader passam por `VisitImageView` → `PrepareImageView`; blits passam por
   `PrepareImage` para origem e destino; a cópia DMA passa por `PrepareDmaImage` → `PrepareImage`. Uma imagem apenas
   `CpuModified`, ainda sem escrita GPU, também não entra na aceleração por `DmaImageId` nem em `IsDownloadable`.
   Porém `RescaleRenderTargets` pode chamar `ScaleUp` **antes** da preparação: é um leitor real (blit), não só uma
   troca de metadados. E eliminar `RefreshContents` tira tanto os bytes quanto a inicialização Vulkan que ele fazia;
   o braço `invalidate` não a repõe. Há ainda o clear parcial descrito em B1.
   `TryFindFramebufferImageView` **não prepara**: `AccelerateDisplay`, tanto Vulkan quanto OpenGL, recebe o handle
   diretamente. Os criadores atuais de views preparam antes de devolver o controle, sob o lock do cache; não achei
   uma exposição adicional de uma view nova ainda pendente só por esse retorno. Isso não elimina B1/B2, nem permite
   usar a apresentação como se fosse uma barreira de preparação (verificado por leitura, sem execução GPU).
   O estado registrado/não rastreado é coerente: `WriteMemory` já retorna para `CpuModified`, as deleções só chamam
   `UntrackImage` quando `Tracked`, e `StoreViewBank` recusa imagem `CpuModified`. Depois de um upload ou descarte
   válido, `TrackImage` passa a protegê-la. Não identifiquei bloqueante nesse estado em si.
2. **O predicado B não prova substituição.** Duas formas vivas no mesmo endereço podem satisfazê-lo. Nem a igualdade
   dos campos listados nem 25 quadros sem uso provam que todos os bytes antigos foram cobertos. Por exemplo, duas
   imagens lineares de mesma largura/pitch e alturas diferentes podem ser aliases no `JoinImages`; uma imagem
   `Strong` exige tamanho exato no `FindImage`, permitindo criar a outra forma. `AddImageAlias` copia a interseção,
   não a cauda da maior. Níveis vistos como base em endereços deslocados não satisfazem a igualdade de endereço;
   isso não torna o predicado exclusivo de alvos redimensionados. É uma escolha de descarte, com perda admitida,
   a delimitar e declarar como tal (D1), sujeita ao limite obrigatório B3.
3. **Sim, apagar sem download pode piorar a memória do jogo.** O coletor atual preserva uma imagem descarregável sem
   `BadOverlap` no modo normal e faz download antes de apagá-la sob pressão. `DownloadMemory` visita as imagens
   registradas e as baixa em ordem de `modification_tick`. Depois da remoção não encontra a versão antiga; um vizinho
   não restaura uma cauda que não cobre. DMA pode perder a origem acelerável e cair sobre bytes antigos da memória.
   Para leituras de dados pela CPU/shader essa é a concessão possível de B; para comandos, é B3. O coletor já pode
   descartar `BadOverlap` sem download: isso não é evidência de que todos os demais candidatos sejam descartáveis.

**Bloqueantes (todos desta peça).**

- **[B] 7.10-B1 — `is_clear && IsFullClear` não garante sobrescrita integral da imagem.** `IsFullClear`
  (`texture_cache.h:3078`) confere níveis/camadas e scissor, mas não quais attachments, canais ou aspectos serão
  escritos. `UpdateRenderTargets` (`:502`) aplica `invalidate` a todos os alvos ligados; `RasterizerVulkan::Clear`
  (`vk_rasterizer.cpp:717`) limpa só `clear_surface.RT`, respeita R/G/B/A, Z/S e máscara de stencil, e limita a área
  ao framebuffer. Contraexemplo: imagem RGBA nova, sem aliases/cópias, clear só de R com scissor desligado.
  Hoje o envio preserva G/B/A; pelo rascunho esses canais nunca são inicializados. Um segundo alvo ligado mas não
  limpo também perde o envio. O teste geométrico insuficiente é preexistente, mas A o expõe em toda criação elegível;
  não é achado independente. **Fecha quando:** o desenho só dispensa bytes comprovadamente cobertos pelo clear
  efetivo, preservando os demais, com casos de canais/aspectos parciais, outro attachment e área efetiva menor que a
  imagem. Não exige escolher aqui a implementação dessa prova.
- **[B] 7.10-B2 — faltam a inicialização do recurso e o leitor anterior a `PrepareImage`.** A imagem Vulkan nasce
  `UNDEFINED` (`vk_texture_cache.cpp`, `MakeImage`); `Image::UploadMemory` inicializa e faz a transição, e o ramo MSAA
  sem upload usa `TransitionImageLayout`. O braço `PrepareImage(invalidate)` (`texture_cache.h:2730`) só muda flags
  e rastreio. Mesmo um clear integral válido passa a usar uma imagem sem essa transição, enquanto o render pass
  declara `initialLayout = GENERAL` (`vk_render_pass_cache.cpp`, `AttachmentDescription`). Com escala ativa,
  `RescaleRenderTargets` → `Image::ScaleUp` → `BlitScale` pode ainda ler a original antes da preparação, assumindo
  `GENERAL` como layout de origem. Não basta que um envio posterior reconstrua os pixels. **Fecha quando:** o
  contrato distingue envio de bytes de inicialização/layout e cobre o clear sem upload e o rescale anterior ao uso,
  preservando os caminhos MSAA/acelerado/assíncrono anunciados. A verificação deve alcançar essas operações reais;
  um teste só de "adia ou envia" não demonstra esse requisito.
- **[B] 7.10-B3 — B pode apagar a única versão que um leitor de comandos precisa.** Nada no predicado distingue
  destino de render de outra imagem modificada pela GPU, nem prova que a forma nova cobriu a antiga. No caso das
  duas formas lineares acima (por exemplo RGBA 64×64 e 64×32, pitch de 256 B), a cauda GPU da maior pode conter
  palavras que serão lidas após os N quadros; criar a menor não sobrescreve as linhas 32 a 63.
  `Maxwell3D::ReadMacroMemory` e `RefreshParametersImpl` (`maxwell_3d.cpp:258,266`) chamam `MemoryManager::ReadBlock`
  com os caches; este chama `RasterizerVulkan::FlushRegion` → `TextureCache::DownloadMemory`. Hoje esse caminho
  pode obter a cauda da imagem maior; apagá-la sem preservar os bytes torna a mesma leitura silenciosamente antiga.
  É contraexemplo deduzido do código, não ocorrência afirmada no Ocarina. A exceção de 4.1 permite dado CPU/shader
  relaxado, **não parâmetros de macro, listas ou argumentos indiretos**. **Fecha quando:** o desenho garante uma
  fonte exata para esses consumidores mesmo depois do descarte, ou restringe o descarte por uma condição que prove
  que não elimina a versão necessária; com caso de perda da cauda seguido de leitura de comando. O simples `keep`
  selecionável não protege quem está no padrão `collect`.
- **[B] 7.10-B4 — falta o registro obrigatório da mitigação no handoff do planejador.** A parte B já traz evidência,
  perda declarada, `collect` como padrão para reduzir pressão/custo, retorno `keep`, log efetivo, contadores e
  falsificadores. Porém `handoff-planner.md` 5 não contém essa mitigação; 4.1 exige esse registro além do doc do item.
  **Fecha quando:** o planejador registrar a decisão de 7.10, com fonte e falsificador, nessa seção, coerente com
  o alcance final e com a preservação de comandos de B3. Não há regressão medida em outro jogo que exija decisão
  do usuário nesta revisão.

**Deixas para o fechamento; não voltam como nova rodada de desenho.**

- **[D] 7.10-D1 — nome, alcance e validade da marca.** A heurística admite duas formas vivas e `GpuModified` não
  significa exclusivamente alvo de render. Declarar todos os leitores/destinos afetados, inclusive DMA, aliases,
  formas lineares/3D e apresentação, ou delimitar a elegibilidade. Fechar quando uma marca nasce, deixa de valer
  após reuso/escrita/remapeamento e como identifica o mesmo backing/canal, em vez de só um número de endereço.
  Alternativa: tratar a marca como candidata à coleta, sem afirmar que a versão morreu. Preservar os caminhos de
  `DeleteImage` que invalidam views/bancos e retêm recursos de downloads já enfileirados; 25 quadros de LRU não
  substituem a validade dos recursos em trânsito (verificado: esses mecanismos já existem).
- **[D] 7.10-D2 — 8 GB é critério de aceitação, ainda não uma conclusão medida.** Em `062734` os 4.438 MiB são o
  uso parado; os contadores agregados não identificam o conjunto vivo máximo ao girar, nem quantos bytes a regra B
  alcança. Assim, a conclusão de 7.10.5 e da linha histórica do registro de que todo o resto é lixo excede a medida.
  O crescimento e a pressão são medidos; o patamar vivo de ~4,4 GiB é hipótese. Fechar o roteiro com orçamento de
  ~7 GiB para a placa de 8 GB, mantendo o teto baixo, girando e retornando às vistas por tempo suficiente para passar
  vários ciclos de coleta; uso estabilizado com folga, sem expulsar/recriar continuamente as mesmas formas nem
  corromper a imagem. `Aggressive` na placa de 16 GB é contraste, não a aprovação desse requisito. Separar bytes
  candidatos/retirados de uso real do driver (inclui outros recursos e destruição adiada); se a hipótese falhar,
  o conserto de 8 GB continua pendente, sem substituir a meta por aumento de teto.
- **[D] 7.10-D3 — custo e prioridade da coleta.** N=25 é idade proposta, não medida do melhor compromisso.
  `RunGarbageCollector` gasta seu orçamento também em candidatos recusados; conferir que imagens antigas preservadas
  não impedem chegar às substituídas. Fazer a escolha uma vez na criação e usar a estrutura de coleta, sem varrer
  todos os aliases por draw, cabe melhor no dono atual; a forma é decisão do codador/fechamento. Medir o caminho
  frequente no FE da praça (7.10.3: ~3.762 draws/quadro) e Ocarina, contra as âncoras, com log de política em ambos;
  A/B do padrão antes do `main`, sem prometer ganho a partir das partidas de caminhos diferentes de 7.10.3/5.
- **[D] 7.10-D4 — testes que discriminem o comportamento.** Além do classificador puro, incluir os contraexemplos
  B1/B2/B3 na fiação que realmente consome a imagem: clear integral dispensa bytes, clear parcial os preserva,
  primeiro sample/blit/DMA observa o conteúdo devido, escala/layout têm a ordem correta e comando não perde sua
  fonte. Cobrir reuso da forma antiga e download pendente durante coleta. Mutar a decisão e a chamada que a aplica;
  a preferência por um cabeçalho puro não prova a inicialização ou o consumidor real. Não se pede repetir as
  contagens/mutações do P8 já registradas.

**Fora da peça:** nenhum bloqueante independente aberto; B1 é preexistente exposto pela proposta. Não foi feita
auditoria geral dos backends ou do diagnóstico. **Rodou:** só leitura do código, dos docs e dos logs comprimidos
`062001`/`062734` já arquivados em `docs/logs/2026-11-11-p8-d0ae8a1/`; `git diff --check`.
**Não rodou:** harnesses, build, mutações, jogo, GPU ou A/B novos: a peça é desenho, os contraexemplos acima são de
leitura e não há implementação nova para executar; não foram repetidas as execuções relatadas em 7.10.1 a 7.10.5.

**Conferência complementar solicitada pelo usuário (2026-11-11):** relidos os caminhos de unmap/junção que
chamam `UntrackImage`, a criação das duas formas lineares (`FindImage`/`AddImageAlias`), a sincronização de aliases
e a inicialização Vulkan. Mantidos B1 a B4 e D1 a D4; nenhum achado adicional nesta conferência por leitura.
B4 é obrigação documental de 4.1; B1 a B3 são os impedimentos técnicos. A eficácia no orçamento de 8 GB continua
por demonstrar conforme D2, sem ser tratada como resultado do experimento de teto alto.

#### 7.10.8 Delta de 7.10-B1 a B4: a decisão é tomada na criação por um clear que cobre a imagem; nada fica relaxado (planejador, 2026-11-11; sobre `8100a4c`; classe contrato; volta ao revisor só pelos [B])

Os quatro bloqueantes de 7.10.7 são aceitos. O rascunho de 7.10.6 fica **substituído inteiro** por esta seção: as duas
partes mudam de mecanismo, e a mitigação da parte B é **retirada**. Decisão do usuário (2026-11-11): a máquina dele
fica em `vram_usage_mode: Conservative`, para o conserto ser medido no teto de 7 GiB.

**Ideia única.** O caso medido é um alvo de render criado com outro tamanho e limpo em seguida. Num clear que escreve
**todos** os bytes de uma imagem, duas coisas são verdade no hardware: os bytes que estavam na memória daquela imagem
não importam mais, e qualquer imagem cuja memória esteja toda dentro dela foi sobrescrita. As duas decisões são tomadas
**na criação da imagem pelo clear**, dentro de `JoinImages`, e em nenhum outro momento: não há estado adiado, marca
persistente nem mudança no coletor.

- **Predicado "o clear cobre a imagem" (fecha 7.10-B1).** Calculado por alvo, pelo rasterizador, com os mesmos
  registradores que `RasterizerVulkan::Clear` usa para gravar o clear, e passado ao cache junto do pedido do alvo. Vale
  para o alvo de cor de índice `clear_surface.RT` quando R, G, B e A estão ligados; vale para o alvo de profundidade
  quando o clear escreve todos os aspectos que o formato tem (Z; e S com máscara de stencil inteira, se o formato tem
  stencil). Em todos os casos: a imagem a criar tem um nível; o clear alcança todas as suas camadas; a área efetiva do
  clear (scissor, se ligado, e área do framebuffer) contém a largura e a altura inteiras da imagem; uma amostra por
  texel ou o caminho que o backend limpa por inteiro. **Qualquer dúvida é "não cobre".** Outro alvo ligado e não limpo,
  canal ou aspecto parcial e área menor dão "não cobre", e a imagem é criada e enviada como hoje. O `IsFullClear` e o
  `invalidate` das imagens que **já existiam** não mudam (o defeito preexistente que B1 aponta neles vira item à parte,
  7.10-D5 abaixo).
- **Criação por clear que cobre (fecha 7.10-B2).** Em `JoinImages`, quando o pedido traz o predicado verdadeiro e a
  imagem nova não tem cópia de sobreposição nem alias a receber, no lugar de `RefreshContents` ela é **inicializada sem
  bytes**: `runtime.TransitionImageLayout`, a mesma chamada do ramo MSAA sem envio; a marca `CpuModified` sai e a imagem
  passa a `Tracked`, como depois de um envio. A imagem sai de `JoinImages` no mesmo estado de recurso que tem hoje,
  então o `RescaleRenderTargets` que vem antes do `PrepareImageView` encontra uma imagem inicializada (o conteúdo que
  ele copia é indefinido e vai ser limpo). Com cópia ou alias a receber, tudo como hoje.
- **Imagens sobrescritas (substitui a parte B; fecha 7.10-B3).** Na mesma criação, toda imagem registrada cuja faixa
  de memória do jogo (`cpu_addr` a `cpu_addr_end`) está **inteira dentro** da faixa da imagem nova é apagada, sem
  download, pelo `DeleteImage` de sempre (que já invalida views e bancos e retém recursos de downloads enfileirados).
  É exato: o clear escreve todos esses bytes, e a fonte deles passa a ser a imagem nova, que fica registrada e
  modificada pela GPU; um leitor de comando (`ReadMacroMemory`, `RefreshParametersImpl`) que peça a faixa a recebe por
  `DownloadMemory` da imagem nova. **Uma imagem maior que a nova, ou que passa da faixa dela, não é tocada:** a cauda
  continua tendo a única versão dos seus bytes (o contraexemplo de B3), e ela segue as regras de hoje. Imagem esparsa,
  remapeada ou em decodificação assíncrona também não é tocada.
- **Condição de segurança da ordem:** a criação sem bytes e a deleção só valem se o clear for de fato gravado depois
  de `UpdateRenderTargets`. O codador confere todas as saídas de `RasterizerVulkan::Clear` (e do `Clear` do OpenGL)
  depois desse ponto; se existir saída sem gravar o clear, **para e relata**.
- **7.10-B4:** não há mais mitigação: nada do desenho relaxa dado nem comando, e não existe política nova. Não entra
  em `handoff-planner.md` 5; a retirada fica dita aqui.
- **O que não muda:** o coletor, seus modos e limites; `IsFullClear` e `PrepareImage`; a resolução de sobreposições e
  aliases; os caminhos de envio (acelerado, assíncrono, MSAA); `vram_usage_mode`.

**Deixas de 7.10.7, decididas.**
- **D1 (nome e validade da marca): sem objeto.** Não há marca; a decisão é do instante da criação.
- **D2 (8 GB é critério, não conclusão): incorporada.** Retiro de 7.10.5 a frase "o conjunto vivo é ~4,4 GiB e cabe em
  8 GB": o medido é o crescimento e a pressão; o patamar vivo é **hipótese**. Aceitação no Windows, com `Conservative`:
  Ocarina girando e voltando às mesmas vistas por tempo de vários ciclos de coleta; memória usada estável abaixo do
  limite esperado (4.710 MiB) ou, se acima, sem recriação contínua da mesma forma; imagem certa. Se a imagem maior que
  sobra (a "escada" de tamanhos decrescentes) ainda encher a memória, o conserto de 8 GB continua pendente e isso é
  dito, sem trocar a meta por subir o teto.
- **D3 (custo e prioridade da coleta): sem objeto para o coletor,** que não muda. Custo novo: o predicado, uma vez por
  clear; a varredura das imagens dentro da faixa, só quando uma imagem é criada por clear que cobre (usa o
  `ForEachImageInRegion` que `JoinImages` já percorre). Medida: FE na praça contra a âncora; Ocarina.
- **D4 (testes que discriminem): incorporada em parte.** Os dois predicados (cobertura do clear; faixa contida) saem
  para um cabeçalho puro com casos e mutações: canal parcial, só Z num formato com stencil, máscara de stencil parcial,
  outro índice de alvo, scissor menor, área do framebuffer menor, duas camadas, dois níveis; faixa igual, contida,
  maior, deslocada. A fiação (a chamada de `TransitionImageLayout`, a ordem com o rescale, a deleção) é conferida por
  leitura na revisão do diff e por contadores no Windows: **o cache de texturas não tem harness, e criar um não cabe
  neste item.** Fica dito como limite, não como cobertura.
- **7.10-D5 (novo, do planejador, a partir de B1):** o `invalidate` de `UpdateRenderTargets` para imagens existentes
  usa só a geometria (`IsFullClear`) e descarta as marcas de um alvo que o clear não escreve inteiro. Preexistente,
  deduzido, sem ocorrência medida: item aberto atrás deste (`handoff-planner.md` 5).

**Contadores (linha `View resolution (P8)`):** alvos criados por clear que cobre (sem envio) e seus bytes; alvos
criados por clear que não cobre, por motivo (canal ou aspecto, área, camadas ou níveis, cópia ou alias a receber);
alvos criados fora de clear; imagens apagadas por estarem dentro da faixa, e seus bytes.
**Medidas (Windows, `Conservative`):** as de D2; envios por segundo e `resolve` ao girar; quadros acima de 120 ms;
FE contra a âncora; Bananza e Pokopia abrindo.
**O que derrubaria:** os alvos novos do Ocarina não nascem de um clear que cobre (os contadores dizem qual motivo), ou
nascem e a memória continua subindo: o lixo é outro, e o desenho seguinte parte desses números.
**Pare se (codador):** saída do `Clear` sem gravar depois de `UpdateRenderTargets`; imagem criada pelo caminho de alvo
de render que outro leitor alcance antes de o clear ser gravado; `TransitionImageLayout` indisponível no OpenGL de
forma equivalente.

#### 7.10.9 Parecer do delta de 7.10-B1 a B4 sobre `7ec21ed` (revisor, 2026-11-11)

**Veredito: bloqueado.** [B] aberto: **7.10-B3**. **B1, B2 e B4 fechados no desenho.** Alcance: apenas
7.10.8 (substituto integral de 7.10.6), os bloqueantes e os caminhos que a correção toca.

- **B1 fechado (verificado por leitura):** o predicado por alvo agora exige canais/aspectos, máscara, camadas,
  níveis, amostras e área efetiva, com recusa na dúvida. Dispensa o envio somente para a imagem nova coberta;
  os casos parcial e de outro attachment preservam o envio. A condição de gravar o clear e a recusa se algum
  leitor alcançar a imagem antes dele fazem parte do contrato, a conferir na implementação.
- **B2 fechado (verificado por leitura):** `TransitionImageLayout` inicializa o recurso e transita de `UNDEFINED`
  para `GENERAL` (`vk_texture_cache.cpp`, `TextureCacheRuntime::TransitionImageLayout`), sem enviar bytes.
  Com flags/rastreio ajustados como descrito, o rescale anterior à preparação pode copiar conteúdo indefinido
  legalmente, que o clear integral sobrescreverá. O equivalente OpenGL permanece condição explícita de entrega.
- **B4 fechado:** a mitigação e sua política foram retiradas. O desenho pretende preservar dados e comandos;
  corrigir a prova de B3 é requisito desse mecanismo exato, não autorização de descarte relaxado.

**Bloqueante remanescente.**

- **[B] 7.10-B3 — conter a faixa alocada não prova que o clear sobrescreve os bytes da antiga.**
  `ImageBase::cpu_addr_end` inclui `CalculateGuestSizeInBytes`; para block-linear, esse tamanho inclui GOBs e
  padding (`util.cpp`, `CalculateLevelSize`). O clear cobre texels, não todo o padding da alocação. Contraexemplo
  deduzido do código: no mesmo endereço, antiga linear RGBA 16×1, pitch 64 B, modificada pela GPU; nova block-linear
  RGBA 1×1, um nível/camada/amostra e blocos de altura/profundidade zero. A antiga ocupa 64 B, contidos nos 512 B
  do GOB da nova; o clear completo da nova escreve apenas o texel de 4 B. Os bytes 4 a 63 continuam necessários.
  O caso alcança a criação sem cópias/aliases: `JoinImages::region_check` recusa a junção entre linear e
  block-linear. `FullDownloadCopies` da nova só baixa o texel; `SwizzleBlockLinearImage`/`SwizzleTexture`
  (`util.cpp`, `textures/decoders.cpp`) preservam os demais bytes da memória do jogo, que podem estar antigos.
  Apagar a antiga elimina a fonte GPU desses bytes: um `ReadMacroMemory` em endereço+4 não os recupera pela nova.
  **Fecha quando:** a regra provar cobertura dos bytes válidos da imagem apagada pelo clear e capacidade da nova
  fonte de publicá-los, considerando layout/padding, ou preservar a fonte dos bytes não cobertos. A contenção de
  intervalos sozinha não basta; incluir esse contraexemplo no teste da decisão de descarte.

**Duas formas lineares de B3 anterior:** a regra nova protege corretamente a maior RGBA 64×64 (16.384 B)
quando a nova é 64×32 (8.192 B), ambas com pitch 256 B: não há contenção. No sentido inverso, a menor está contida
em linhas efetivamente cobertas pelo clear da maior. Esse caso foi resolvido; não demonstra o caso geral acima.

**D1 a D4:** nenhuma decisão ficou infiel ao alcance declarado: não há marca nem alteração do coletor; 8 GB continua
critério a medir em `Conservative`, não conclusão dos 4,4 GiB parado; custo de criação e FE permanecem devidos;
D4 foi explicitamente incorporada em parte, com a limitação da fiação dita. Não reabertas nem criadas novas deixas.

**Rodou:** só leitura do delta e do código citado; `git diff --check`. **Não rodou:** build, harness, mutações,
GPU, jogo ou A/B: desenho sem implementação; nenhum teste relatado repetido. Nenhum bloqueante independente novo.

#### 7.10.10 7.10-B3 depois do delta: divergência levada ao usuário (planejador, 2026-11-11; sobre `13d4a3d`)

B1, B2 e B4 fechados em 7.10.9. **7.10-B3 continua aberto depois da revisão do delta**; pela regra de `AGENTS.md` 2
não há terceira rodada entre os papéis: os dois lados vão ao usuário.

- **O que o revisor mostrou, e eu aceito como fato:** a faixa de memória de uma imagem inclui o enchimento do layout
  (blocos de 64 B por 8 linhas no block-linear), e um clear escreve texels, não o enchimento. Uma imagem antiga cuja
  faixa cabe na nova pode ter bytes válidos que, no layout da nova, caem no enchimento e não são escritos pelo clear.
- **O que isso faz ao caso medido (conferido por conta, hipótese até haver teste):** com o mesmo formato e a mesma
  altura de bloco, o byte de um texel depende da largura da imagem. Trocando a largura, blocos válidos da antiga caem na
  última coluna de blocos da nova, que só é inteira quando a largura nova é múltipla de 16 texels (4 B por texel). Dos
  14 lados medidos da imagem campeã (1179 a 1919, 7.10.1), **nenhum** é múltiplo de 16. Uma regra que só apaga com
  cobertura provada byte a byte quase nunca apagaria no Ocarina: seria exata e inútil.
- **O que sobra em disputa:** os bytes da imagem antiga que caem no enchimento da nova. No hardware eles guardam o
  conteúdo antigo do alvo (valores de profundidade); apagando a antiga sem download, a memória do jogo fica com o que
  já tinha ali. **Revisor:** um leitor de comando (`ReadMacroMemory`, `RefreshParametersImpl`) pode pedir esses bytes, e
  `AGENTS.md` 4.1 não deixa relaxar comando; logo é [B]. **Planejador:** é dado produzido por render num alvo que o
  jogo acabou de redimensionar e limpar, não um comando; um comando morar no enchimento de um alvo de profundidade é
  dedução sem ocorrência, e a regra dos comandos pode ser guardada com um alarme em vez de proibir o descarte.
- **As três saídas:**
  1. **Apagar com alarme (recomendação do planejador).** A imagem contida é apagada na criação pelo clear que cobre; os
     intervalos de bytes não cobertos ficam numa lista curta até a próxima escrita na faixa; uma leitura de comando que
     os toque gera `LOG_ERROR` e contador (nada falha em silêncio) e passa a ser o gatilho para sair deste modo. Entra
     como mitigação de 4.1 **de dado**, com o exato selecionável por política (`keep`) e registro em
     `handoff-planner.md` 5. Custo: nenhum download.
  2. **Só apagar com cobertura provada.** Exato, sem mitigação. No Ocarina não age (acima): a memória continua
     enchendo e o coletor continua apagando com download e `Finish`.
  3. **Baixar a antiga antes de apagar.** Exato. Custa a leitura da GPU e o desentrelaçamento de ~10 MiB por imagem, a
     até 30 por segundo, na thread de trás: troca um custo por outro.
- **O que não está em disputa e segue igual nas três:** o predicado do clear (B1) e a criação sem bytes com
  `TransitionImageLayout` (B2), que já tiram o envio de ~10 MiB por alvo novo.

#### 7.10.11 Fechamento: passo 1 `desenho fechado` (alvo criado por clear que cobre); passo 2 com a decisão do usuário, espera o delta (planejador, 2026-11-11; sobre `ca64374`)

**Decisão do usuário (2026-11-11) sobre 7.10-B3:** a primeira saída de 7.10.10, **apagar com alarme**. O desenho sai em
dois passos para o codador começar pelo que 7.10.9 já aprovou.

**Passo 1, `desenho fechado` (o codador lê esta parte e os três primeiros itens de 7.10.8).** Aprovado em 7.10.9
(B1 e B2 fechados).
- O predicado "o clear cobre a imagem", por alvo, calculado pelo rasterizador e passado ao cache (7.10.8, primeiro
  item); na dúvida, não cobre.
- A criação por clear que cobre, sem cópia nem alias a receber: `TransitionImageLayout` no lugar de `RefreshContents`,
  marca `CpuModified` fora, imagem `Tracked` (7.10.8, segundo item). Tudo o mais como hoje.
- **Nenhuma imagem é apagada no passo 1.** No lugar, a medida do que o passo 2 alcançaria: na mesma criação, quantas
  imagens registradas têm a faixa inteira dentro da nova, e seus bytes (só contador, sob `BackStats::Enabled()`).
- Contadores, condição de ordem do clear, o que não muda, testes (cabeçalho puro do predicado, com os casos e mutações
  de 7.10.8, D4) e "Pare se": como em 7.10.8.
- **O que o Windows tem de mostrar (`Conservative`, Ocarina girando a câmera):** alvos criados por clear que cobre
  contra os outros, por motivo; envios por segundo e `resolve`; bytes de imagens contidas por segundo (o tamanho do
  passo 2); imagem certa. FE na praça contra o `d0ae8a1` do mesmo dia.

**Passo 2, rascunho com a decisão do usuário: apagar a imagem contida, com alarme (mitigação de `AGENTS.md` 4.1; espera o
delta do revisor só sobre o que é novo aqui).**
- **Mecanismo.** Na criação por clear que cobre, cada imagem registrada com a faixa inteira dentro da nova (e que não é
  esparsa, remapeada nem está em decodificação) é apagada sem download por `DeleteImage`. Para cada uma o cache guarda
  uma **entrada de descarte**: a faixa, a forma da antiga e a forma da nova. Dono: o cache de texturas, sob o `mutex`
  dele, como as outras estruturas; anel de 256 entradas; sai por `UnmapMemory` da faixa ou por rotação do anel
  (rotação contada).
- **O alarme.** Toda leitura pela GPU com os caches chega a `TextureCache::DownloadMemory` (por
  `RasterizerVulkan::FlushRegion`; é o caminho de `ReadMacroMemory` e `RefreshParametersImpl`). Ali, uma leitura que
  toca uma entrada pergunta a uma função pura se o intervalo lido contém **algum byte válido no layout da antiga e não
  válido no da nova**. Sim: `LOG_ERROR` limitado, com endereço e as duas formas, e contador. Não: contador de toque
  inofensivo. Layout que a função não modela (3D, vários níveis, linear contra block-linear, formato comprimido):
  todo toque é alarme.
- **O que relaxa e para quem:** os bytes da antiga que caem no enchimento da nova ficam com o conteúdo que a memória
  do jogo já tinha, e não com o que a GPU tinha desenhado. Para leitura pela CPU do jogo, sem alarme (a imagem apagada
  deixa de proteger as páginas); para leitura pela GPU, com alarme.
- **Evidência:** 7.10.3 e 7.10.5; a conta de 7.10.10 sobre os 14 lados medidos.
- **Padrão e volta ao exato:** política L4 `contained_images`, `discard` (padrão) e `keep` (o passo 1 sozinho); valor
  efetivo na linha `[Policy]`.
- **O que a derruba:** um alarme num jogo de referência (aí o caso deixa de ser dedução e o passo vira "só com
  cobertura provada" até haver publicação dos bytes); imagem errada com `discard` e certa com `keep`; ou a medida do
  passo 1 mostrar que as imagens contidas são poucos bytes.
- **Testes:** a função pura de cobertura, com o contraexemplo de 7.10.9 (linear 16×1 dentro do bloco de uma
  block-linear 1×1: alarme), larguras múltiplas e não múltiplas de 16, alturas diferentes, e mutações; a fiação por
  leitura e contadores, com o mesmo limite dito em 7.10.8 (D4).
- **Perguntas ao revisor (delta):** (1) `DownloadMemory` alcança todo leitor de comando, ou há leitura de comando
  que não passa por `FlushRegion`; (2) dono, thread e lifetime das entradas; (3) as obrigações de 4.1.

#### 7.10.12 Relato: passo 1, alvo criado por clear que cobre nasce sem os bytes do jogo; contadores na linha P8 (codador, 2026-11-11; `49c0f96..61bbd0e`)

Dois commits: `37fe178` (cabeçalho puro, casos, harness) e `61bbd0e` (fiação e contadores). Nenhuma imagem é apagada.
Base do prompt: `6bb4c84`; a faixa foi rebaseada sobre `49c0f96` (só documentos), e o que rodou abaixo rodou antes do
rebase, sobre os mesmos arquivos de `src` e `tools` (`git diff` vazio entre as duas pontas nesses caminhos).

**O que mudou.**
- **Predicado puro** (`video_core/texture_cache/clear_cover.h`, `ClearCover::Evaluate`): recebe o que o clear escreve
  (`Clear`), a área que todos os alvos ligados têm (`Area`) e a forma da imagem a criar (`Target`); devolve `Covers` ou o
  primeiro motivo, nesta ordem: canal ou aspecto (inclui alvo que o clear não escreve: outro índice de cor, profundidade num
  clear só de cor), camadas ou níveis (mais de um nível, 3D, camada que o clear não alcança), área (retângulo ou área do
  framebuffer menor que a imagem, mais de uma amostra, imagem sem texels). Máscara de stencil inteira é exatamente `0xFF`.
  `RangeInside` é o segundo predicado de D4 (faixa contida), usado só para contar.
- **Quem preenche.** `Clear`: cada rasterizador, antes de `UpdateRenderTargets`, com os registradores que o seu próprio
  `Clear` lê (`MakeClearCover` em `vk_rasterizer.cpp` e em `gl_rasterizer.cpp`). `Area` e `Target`: o cache
  (`TextureCache::ClearCoverArea`, `IsCreatedByCoveringClear`), que é quem monta o framebuffer e conhece a imagem criada.
- **Caminho no cache.** `UpdateRenderTargets(is_clear, clear_cover)` guarda o ponteiro em `render_target_clear` só durante
  `RescaleRenderTargets` (onde `FindColorBuffer` e `FindDepthBuffer` rodam); dali ele desce como argumento
  (`RenderTargetRequest`) por `FindRenderTargetView`, `FindOrInsertImage`, `InsertImage` e `JoinImages`. Os outros
  chamadores dessas funções passam nulo e não mudam.
- **Criação sem bytes.** Em `JoinImages`, no lugar de `RefreshContents`: quando o predicado vale e `join_copies_to_do`,
  `join_left_aliased_ids` e `join_right_aliased_ids` estão vazios, a marca `CpuModified` sai, `TrackImage`, e
  `runtime.TransitionImageLayout`, na mesma ordem do ramo MSAA de `RefreshContents`. Sobreposição sem cópia nem alias
  (`join_bad_overlap_ids`) não impede: ela não entrega conteúdo à imagem nova. Senão, `RefreshContents` como antes.
- **Contadores** (`BackStats::shared`, só com as estatísticas ligadas), item **(9)** da linha `View resolution (P8)`:
  alvos criados por clear que cobre e KiB não enviados; por clear que não cobre, por motivo (canal ou aspecto; camadas ou
  níveis; área, amostras ou clear que pode não rodar; cópia ou alias a receber); alvos criados fora de clear; imagens
  registradas com a faixa inteira dentro de um alvo criado por clear que cobre, e seus bytes de memória do jogo (fora as
  esparsas, remapeadas e em decodificação assíncrona, como no passo 2). A imagem nova ainda não está registrada nesse
  ponto e não se conta.

**Saídas do `Clear` depois de `UpdateRenderTargets` (verificado por leitura em `61bbd0e`).**
- **Vulkan** (`RasterizerVulkan::Clear`), três retornos antes do fim:
  1. `clamp_rect_to_render_area` falso (retângulo vazio depois do recorte): **não ocorre com o predicado verdadeiro.** O
     predicado exige origem em zero e extensão maior ou igual à da imagem, com `GetScissorState` sem escala (a mesma
     função do `Clear`); a escala preserva a origem zero e a função de escala do scissor nunca fica abaixo de
     `ResolutionScalingInfo::ScaleUp`. A área do framebuffer é `min(surface_clip, anexos)` (`Framebuffer::CreateFramebuffer`);
     `ClearCoverArea` calcula o mesmo mínimo pelos registradores e devolve zero se a área reescalada arredondar para zero,
     que é o único jeito de `render_area` zerar com alvo de tamanho não nulo.
  2. `!use_depth && !use_stencil`, depois do clear de cor: o predicado do alvo de profundidade é falso (nenhum aspecto).
  3. `aspect_flags == 0`: só sem aspecto pedido que o formato tenha; predicado falso.
  Os caminhos parciais (`blit_image.ClearColor`, `blit_image.ClearDepthStencil`) só rodam com canal ou máscara parcial,
  predicado falso. O clear adiado (`Scheduler::DeferColorClear`, `DeferDepthStencilClear`) só é desfeito por
  `RealizeDeferredClear`, que `EndRenderPass`, `RequestRenderpass` e `FlushDeferredClear` chamam antes de qualquer outro
  comando; `NotifySegment`, `CounterEnable` e `UpdateViewportsState`, entre o teste de `IsRenderPassActive` e o `Defer`, não
  abrem render pass (`vk_query_cache.cpp` só pede contexto fora de render pass).
- **OpenGL** (`RasterizerOpenGL::Clear`): nenhum retorno depois de `UpdateRenderTargets`.
- **Achado fora da letra do desenho, tratado como dúvida: renderização condicional do host.** Com
  `Maxwell3D::HostConditionalRendering()` verdadeiro, `DrawManager::Clear` não filtra o clear e o Vulkan o grava sob
  `VK_EXT_conditional_rendering`: `vkCmdClearAttachments` só executa se a condição valer (o clear adiado, por `loadOp`,
  não é afetado). É um clear gravado que pode não rodar. Não é uma saída do código do `Clear`, e a regra "qualquer dúvida é
  não cobre" o resolve sem escopo novo: os dois `MakeClearCover` devolvem retângulo vazio nesse estado (motivo "área").
  `HostConditionalRendering()` só é verdadeiro com condição real (`QueryCacheBase::AccelerateHostConditionalRendering`
  devolve falso para sempre/nunca), então isso não desliga o caminho comum. **Peço ao revisor conferir este ponto.**
- **Outras dúvidas resolvidas como "não cobre":** `clear_control.use_viewport_clip0` (nenhum backend aplica);
  OpenGL com `rasterize_enable == 0` (`GL_RASTERIZER_DISCARD` faz o driver ignorar clears); OpenGL com
  `rt_control.Map(RT) != RT` (o `glClearBufferfv(GL_COLOR, RT)` escreve o anexo mapeado, o Vulkan usa o slot `RT` direto);
  OpenGL com mais de uma camada (o `Clear` ignora `layer_count`); algum alvo ligado pitch-linear (`FindImage` casa imagem
  linear existente com tamanho arredondado, `IsPitchLinearSameSize`: o anexo pode ser menor que o registrador diz).
- **Leitor antes do clear:** entre a criação e a gravação, na mesma thread e sob `texture_cache.mutex`, só `ScaleUp`/
  `ScaleDown` (cópia de conteúdo indefinido de imagem inicializada, aceito em 7.10.9 B2) e `PrepareImageView`, que não lê
  bytes (`RefreshContents` sai no teste de `CpuModified`; a imagem não tem alias). Nenhuma condição de "Pare se".
- **`TransitionImageLayout` no OpenGL:** existe e é vazio (`gl_texture_cache.h`); o OpenGL não tem layout e a textura já
  nasce com armazenamento. É o que o ramo MSAA de `RefreshContents` já usa nesse backend. Equivalente; não parei.

**Verificado na nuvem.**
- `sh tools/clear-cover-harness/run.sh`: 24 casos, 57 asserções, `-O2` e ASan+UBSan, ordem declarada e aleatória (sementes
  11 e 12): tudo passa. Casos de D4 presentes: canal parcial, só Z com stencil, máscara parcial, outro índice, scissor
  menor, área do framebuffer menor, duas camadas, dois níveis; faixa igual, contida, maior, deslocada.
- `sh tools/clear-cover-harness/mutants.sh`: 41 mutações, todas derrubadas por asserção; controle sem mutação 0 de 24;
  cada um dos 24 casos é derrubado por pelo menos uma mutação.
- `sh tools/msvc-check/run.sh 6bb4c84`: `8 file(s): 6 checked, 0 partial, 2 not checked, 0 failed; 0 finding(s)`.
- Sonda fora do repositório (não é harness, não conta como rodada): as quatro funções novas que a nuvem não compila no
  lugar (`MakeClearCover` dos dois backends, `ClearCoverArea`, `IsCreatedByCoveringClear`), extraídas do texto real e
  compiladas com `clang -fsyntax-only` e os avisos do `msvc-check` contra `maxwell_3d.h`, `image_base.h` e
  `back_thread_stats.h` reais: nenhum erro ou aviso nas linhas delas.

**Não verificado na nuvem (limite dito em 7.10.8, D4).** A fiação não tem harness: quem preenche as estruturas, a chamada
de `TransitionImageLayout`, a ordem com o rescale e os contadores são leitura e Windows.

**Não compilou na nuvem:** `vk_rasterizer.cpp` e `gl_rasterizer.cpp` (`not checked`); os corpos de template de
`texture_cache.h` (analisados sem instanciar). `back_thread_stats.cpp` e os cabeçalhos passaram pelo `msvc-check`.

**Só o Windows confirma:** o build; item (9) no Ocarina girando a câmera, em `Conservative` (cobre contra os outros
motivos, KiB não enviados, bytes de imagens contidas por segundo); envios por segundo e `resolve` contra `d0ae8a1`; imagem
certa no Ocarina; FE na praça contra o `d0ae8a1` do mesmo dia; Bananza e Pokopia abrindo. OpenGL: sem rodada prevista.

**Custo.** Por clear (não por draw): montar `Clear` (leituras de registrador; no Vulkan, um `GetScissorState` a mais com
scissor ligado) e dois armazenamentos de ponteiro. Por imagem criada: um teste de ponteiro; se for alvo de render dentro de
clear, `ClearCoverArea` (até nove `ImageInfo`) e o predicado. Com as estatísticas ligadas, mais uma varredura
`ForEachImageInRegion` por alvo criado por clear que cobre. Com tudo desligado continuam: o `MakeClearCover` por clear e o
teste de ponteiro por criação. Não medido; a medida é a rodada acima.

**Lacunas locais decididas.**
- O predicado foi partido em três estruturas e a área do framebuffer é calculada pelo cache, não pelo rasterizador: o
  cache é quem define o tamanho do framebuffer (`render_targets.size`) e quem conhece a imagem criada.
- Uma amostra por texel é exigida sempre (a alternativa "ou o caminho que o backend limpa por inteiro" de 7.10.8 não foi
  usada): com MSAA os tamanhos dos registradores e dos anexos deixam de ser comparáveis.
- Com cópia ou alias a receber **e** predicado falso, o contador registra o motivo do predicado.
- Os bytes das imagens contidas são os de memória do jogo (`guest_size_bytes`), não a conta do coletor.
- Harness novo `tools/clear-cover-harness`, casos em `src/tests/video_core/clear_cover.cpp` (entram no `tests.exe`).

#### 7.10.13 Parecer do delta do passo 2 sobre `6bb4c84` (revisor, 2026-11-11)

**Veredito: bloqueado.** [B] abertos: **7.10-B5 e 7.10-B6**, ambos novos do mecanismo de alarme de 7.10.11.
A decisão do usuário em 7.10.10/11 encerra a escolha de B3: **apagar com alarme**. Não se exige voltar à cobertura
exata nem baixar a imagem antes de apagar.

- **[B] 7.10-B5 — `DownloadMemory` não observa todo consumidor de comandos.** `ReadMacroMemory` e
  `RefreshParametersImpl` passam por `MemoryManager::ReadBlock` → `FlushRegion` → `TextureCache::DownloadMemory`,
  mas `DmaPusher::Step` também consome `submitted_words` e usa `GpuGuestMemory<UnsafeRead>`; o snapshot nativo vem de
  `nvhost_gpu.cpp`, `SubmitGPFIFOImpl`, com `ReadBlockUnsafe`. Ambos escapam desse hook. Argumentos e contagem de draw
  indireto passam por `BufferCache::BindHostDrawIndirectBuffers`/`GetDrawIndirectBuffer`; dispatch indireto usa
  `RasterizerVulkan::DispatchCompute` → `ObtainBuffer(FullSynchronize)` → `SynchronizeBuffer`. Sincronizar o buffer
  não chama `TextureCache::DownloadMemory`. Assim, bytes descartados podem virar comando sem o alarme escolhido.
  O hook também não identifica a origem: `GPU::OnCPURead` pode provocar `FlushRegion`/`DownloadMemory`, inclusive
  por imagem vizinha, contrariando a promessa de CPU sem alarme se todo toque ali for chamado de leitura GPU.
  **Fecha quando:** o contrato enumera e cobre os consumidores de listas, macros e argumentos/contagens indiretos,
  inclusive snapshots/leitura insegura e leitura pelo host GPU, com identidade da faixa e ordem em relação ao descarte;
  distingue as leituras CPU quando necessário. Não autoriza consultar caches na frente do split: a observação tem de
  respeitar o dono na trás e a ordem do consumidor, com casos que discriminem esses caminhos fora de `FlushRegion`.
- **[B] 7.10-B6 — rotação do anel perde evidência ainda necessária ao alarme.** Depois de 257 descartes em faixas
  distintas, a primeira entrada pode sair mesmo sem unmap, escrita que substitua seus bytes ou leitura. Um comando
  posterior nessa faixa não alarma. Contar a rotação não detecta essa leitura nem prova que os bytes perderam
  validade; não cumpre a decisão de apagar com alarme. **Fecha quando:** o desenho mantém detecção enquanto a perda
  ainda puder atingir um consumidor, ou torna o esgotamento um estado explicitamente diagnosticado e tratado que
  não passe essas leituras como inofensivas. Definir também unmap parcial e reinício/reuso de memória: só uma prova
  de substituição ou fim de validade permite esquecer a parte afetada, sem apagar a evidência do restante.

**Dono e obrigações (verificado por leitura).** Cache de texturas/mutex é o dono correto na thread de trás;
faixa e formas devem sobreviver por valor ao `DeleteImage`, sem referências aos slots apagados. O mutex sozinho
não transfere a propriedade para leitores da frente (B5); o limite de lifetime é B6. Evidência, perda de dados,
`discard` padrão por decisão do usuário, `keep` selecionável, `[Policy]`, alarme/contador e falsificadores estão
escritos. O registro obrigatório **existe** em `handoff-planner.md` 5, inclusive a decisão do usuário: B4 não retorna.
O alarme e seu contador precisam funcionar com `BackStats` desligado; a eficácia/falsificador depende de B5/B6.
O custo das novas consultas em leitores frequentes fica para a medida antes do `main`, junto da validação de 8 GB.

**Rodou:** só leitura de 7.10.9 a 7.10.11 na base pedida e dos consumidores atuais, sem mudança posterior nesses
caminhos entre `6bb4c84` e `50bbb39`; `git diff --check`. **Não rodou:** harness, build, jogo, GPU, mutações ou A/B:
desenho sem implementação. Nenhuma execução relatada repetida; nenhum bloqueante independente novo.

#### 7.10.14 Parecer do diff do passo 1 sobre `50bbb39` (revisor, 2026-11-11; `49c0f96..61bbd0e`)

**Veredito: aprovado.** [B] abertos nesta peça: **nenhum**. Fiel ao passo 1 de 7.10.11 e aos itens de 7.10.8
que ele incorpora; não implementa o descarte do passo 2. B5/B6 de 7.10.13 não bloqueiam este diff.

**Conferência da fiação (verificado por leitura).** `MakeClearCover` em cada backend preenche canais, índice,
aspectos/máscara, camadas e retângulo conforme seu próprio `Clear`. O cache preenche área e forma pelo que liga ao
framebuffer; `Evaluate` recusa MSAA, 3D, níveis/camadas/área insuficientes. A área usa o mínimo do clip e dos anexos,
e recusa alvo linear cujo tamanho reaproveitado pode divergir. As recusas adicionais de viewport clip, descarte de
rasterização no GL, remapeamento de draw buffer no GL e camadas GL são conservadoras e fiéis a "na dúvida, não cobre".

O ponteiro do clear só vigora durante `RescaleRenderTargets`, sob o lock, e desce pelo pedido específico de cada
alvo até `JoinImages`; outros criadores mantêm argumento nulo. Sem cópia ou alias a receber, o caminho tira
`CpuModified`, chama `TrackImage` e `TransitionImageLayout` **antes** do rescale; senão mantém `RefreshContents`.
No GL a transição vazia é equivalente ao ramo já existente, com armazenamento alocado. O contador de faixas contidas
só roda com estatísticas ligadas, antes do registro da nova imagem, sem apagar imagens. `IsFullClear`, coletor e
envio nos demais casos permanecem como no desenho; a pendência preexistente 7.10-D5 segue à parte.

**Condição de execução do clear (verificado por leitura).** O ponto levantado pelo codador foi resolvido de forma
conservadora: `HostConditionalRendering()` dá retângulo vazio nos dois backends. `DrawManager::Clear` só filtra
`ShouldExecute`; ele não garante que um clear sob condição do host execute, logo a recusa é necessária. Os modos
sempre/nunca não ativam essa condição em `AccelerateHostConditionalRendering`. No Vulkan, os três retornos depois
de `UpdateRenderTargets` são incompatíveis com cobertura verdadeira do alvo correspondente; no GL não há retorno.
O clear adiado é realizado pelo scheduler antes da operação que o consome; os métodos entre a decisão de adiar e
`Defer*Clear` não abrem render pass que faça a chamada recusar. Não encontrei leitor dos bytes omitidos antes do clear:
o rescale encontra recurso inicializado e a preparação não tem upload pendente nem alias a sincronizar.

**Validação conferida, sem repetir:** relato 7.10.12 e registro concordam: 24 casos / 57 asserções, otimizado e
ASan+UBSan, ordens declarada e aleatórias 11/12; 41/41 mutações por asserção, controle 0/24 e cobertura dos 24 casos;
`msvc-check`: 6 verificados, 2 não verificados, 0 achados. Código do predicado, casos, mutações e contadores lidos.
A sonda extraída de sintaxe não é prova da fiação, como o relato declara. **Rodou nesta revisão:** só leitura e
`git diff --check`. **Não rodou:** nenhum teste repetido, build, GPU, jogo ou A/B novo. Faltam build Windows,
item (9)/imagem/custo no Ocarina em `Conservative` e FE contra `d0ae8a1`, conforme `handoff-planner.md` 3;
OpenGL sem rodada prevista é limite explícito. Nenhum novo [D] ou bloqueante independente.

#### 7.10.15 Rodada do Windows do passo 1: os alvos nascem do clear, e o lixo contido é grande; a pressão de memória continua (planejador, 2026-11-11; build `50bbb39`; zip `vibeden-logs-20261111-072301`)

Ocarina `072249`, `base`, `Conservative` (`Available VRAM: 7.00 GiB`), cabana, girando a câmera de 64 a 93 s do log. Em
`docs/logs/2026-11-11-710-passo1-50bbb39/`. O usuário não rodou o FE ("o Zelda não teve sucesso").

- **O passo 1 age como desenhado (medido, item (9)).** Alvos criados por clear que cobre, sem envio: 18 a 72/s, 71 a 261
  MiB/s não enviados. Criados por clear que não cobre: por canal ou aspecto 4 a 15/s, por área, amostras ou clear que
  pode não rodar 3 a 16/s; por camadas ou níveis 0; por cópia ou alias a receber 0. Criados fora de clear: 0. Cerca de
  dois terços dos alvos novos deixam de ser enviados.
- **O que o passo 2 alcançaria:** imagens com a faixa inteira dentro de um alvo criado por clear que cobre, 73 a 677 por
  segundo, 0,1 a 1,2 GiB/s. A conta repete a mesma imagem a cada criação em que ela está contida (nada é apagado), então
  é teto e não vazão; diz que o lixo contido é muito, não quanto exatamente.
- **Para o jogador nada mudou (medido):** nos últimos 30 s, mediana 36,7 ms, p95 111 ms, 27 quadros acima de 120 ms
  somando 7,7 s (em `d0ae8a1`, 7.10.3: mediana 37,4, p95 105). O coletor continua acima dos limites (65 a 170 imagens/s),
  a recriação com a mesma forma segue em 4 a 79/s, o caminho de envio em 167 a 577 ms/s e o `resolve` em 19 a 59%. O
  envio que saiu era de ~3,7 MiB por alvo; o que custa é reenviar as texturas vivas que o coletor apaga. **Era o
  resultado previsto para o passo 1 sozinho no teto de 7 GiB;** quem alivia a pressão é o passo 2.
- **Dois pontos que o passo 1 não pega:** a imagem `0x8150c61000` (`D32_FLOAT`, lado mudando) continua a mais reenviada
  em todos os relatórios, logo é criada por um caminho que não é o clear que a cobre (candidatos, sem medida: o motivo
  "canal ou aspecto", ou criação como textura amostrada antes de ser alvo); e a pior chamada de ~780 ms com 2 envios de
  34.408 KiB volta a cada ~16 s.
- **Outros jogos no mesmo zip, build `d0ae8a1`, `base`:** Pokopia `071641` a 60 FPS; Kirby Air Riders `071800` **parado na tela de carga** (usuário; os 60 FPS são da tela de carga: 480 draws/s, `SetTerminateResult` 0x4201 e `Userspace PANIC` aos 35,8 s do log; o estado conhecido de `game-notes.md` G2); Mario Tennis Fever `071937`, uma janela a 59 FPS e 36 leituras e escritas não mapeadas.

#### 7.10.16 Delta de 7.10-B5 e B6: o alarme segue a faixa, não um anel, e tem dois pontos de observação (planejador, 2026-11-11; sobre `65117c2`; volta ao revisor só por B5 e B6)

Passo 1 aprovado no diff (7.10.14). 7.10-B5 e B6 aceitos; substituem os itens "Mecanismo" e "O alarme" do passo 2 de
7.10.11. O resto do passo 2 (o que relaxa, política `contained_images`, evidência, o que a derruba) fica.

- **O que o descarte muda, por consumidor (verificado por leitura dos caminhos citados em 7.10.13).** Só quem lê
  **pelo cache de texturas** recebia os bytes que só a GPU tinha: `MemoryManager::ReadBlock` → `FlushRegion` →
  `TextureCache::DownloadMemory` (`ReadMacroMemory`, `RefreshParametersImpl`, `GPU::OnCPURead`). Os leitores inseguros
  (`DmaPusher::Step`, o snapshot de `SubmitGPFIFOImpl`) e o cache de buffers (`BindHostDrawIndirectBuffers`,
  `GetDrawIndirectBuffer`, `SynchronizeBuffer` do dispatch indireto) leem a memória do jogo e **já hoje** não recebem
  esses bytes, a não ser depois de o coletor baixar a imagem sob pressão, em momento que o jogo não controla. Para eles
  o descarte tira só esse download eventual. Mesmo assim ficam observados (abaixo), porque a decisão é alarme em todo
  consumidor de comando.
- **Registro (fecha 7.10-B6).** No lugar do anel: um **conjunto de intervalos** de memória do jogo, um por faixa de
  imagem descartada, com intervalos que se tocam ou se cruzam fundidos; guarda por intervalo a forma da antiga e a da
  nova do descarte mais recente e uma marca "formas diferentes já fundidas aqui". Nada sai por idade nem por rotação.
  Sai só o trecho que `UnmapMemory` desmapeia (o intervalo é partido; o resto fica). Escrita da CPU não tira nada
  (pode dar alarme a mais, nunca a menos). Dono: o cache de texturas, na thread de trás, sob o `mutex` dele; faixas e
  formas por valor. **Esgotamento tratado:** acima de 1.024 intervalos o descarte para (as criações seguintes agem como
  `keep`), com `LOG_ERROR` uma vez e contador; os intervalos já registrados continuam valendo. No caso medido os
  descartes repetem os mesmos endereços e se fundem.
- **Observação 1, pelo cache (precisa).** Em `TextureCache::DownloadMemory`: leitura que toca um intervalo pergunta à
  função pura se há byte válido na antiga e não na nova; com formas fundidas ou layout não modelado, todo toque conta.
  `LOG_ERROR` limitado e contador. **Vale para qualquer origem**, inclusive `OnCPURead`: retiro de 7.10.11 a frase
  "para leitura pela CPU, sem alarme"; o que fica sem alarme é só a leitura direta da CPU em página que deixou de ser
  protegida, que nenhum cache vê.
- **Observação 2, fora do cache (conservadora; fecha 7.10-B5).** O cache publica, a cada mudança, uma cópia imutável e
  ordenada dos intervalos (ponteiro atômico; leitura sem lock, sem consultar estado de cache nem o scheduler: é dado
  de diagnóstico, e a regra da frente do split continua valendo). Consultam essa cópia, com a faixa que vão ler:
  `DmaPusher::Step` (cada lista de comandos), o snapshot de `SubmitGPFIFOImpl`, e, na trás, o cache de buffers ao ligar
  ou sincronizar o buffer de argumentos e de contagem de draw indireto e o de dispatch indireto. **Qualquer toque na
  faixa é alarme** (`LOG_ERROR` limitado com o consumidor nomeado, e contador): comando lido de dentro da faixa de um
  alvo de render descartado já é o caso que derruba a mitigação, sem precisar decidir byte a byte. Custo com o conjunto
  vazio: uma carga atômica e um desvio por lista, por snapshot e por ligação de buffer indireto.
- **Ordem em relação ao descarte.** A cópia é publicada pela trás no descarte. Uma leitura da frente anterior à
  publicação lê memória de um momento em que, no emulador, a imagem antiga ainda existia sem ter sido baixada: é o
  comportamento de hoje, não um efeito do descarte. Depois da publicação, toda leitura observada alarma.
- **Alarme e contadores funcionam com `BackStats` desligado** (não são estatística).
- **Testes:** a estrutura de intervalos num cabeçalho puro (fusão, partição por unmap parcial, formas diferentes,
  esgotamento, consulta por faixa), com mutações; a função de cobertura como em 7.10.11. Os seis pontos de consulta são
  fiação: leitura na revisão do diff e a linha de log no Windows, com o limite dito em 7.10.8 (D4).
- **Custo a medir antes do `main`:** FE na praça (listas e draws indiretos por quadro) e Ocarina, junto da validação
  de 8 GB.

#### 7.10.17 Parecer do delta de 7.10-B5 e B6 sobre `9b05efe` (revisor, 2026-11-11)

**Veredito: aprovado.** [B] abertos neste delta: **nenhum**; **B5 e B6 fechados no desenho**. Alcance: somente
7.10.16 sobre o passo 2 de 7.10.11. A decisão do usuário sobre B3 permanece encerrada.

**B6 fechado.** O conjunto conserva as faixas sem expiração por idade/rotação; unmap parcial só subtrai o trecho
que deixou de valer. Fusão com perda de precisão resulta em alarme conservador. Parar novos descartes no esgotamento,
com erro/contador e preservação de tudo que já foi registrado, elimina o contraexemplo dos 257 descartes. Escritas
CPU não retiram evidência, como concessão conservadora explícita. Na fiação, o descarte que encontra o limite também
precisa estar representado ou ser recusado; a partição deve conservar a origem dos layouts, sem reinterpretar o
início do fragmento como origem de texels. São consequências da conservação descrita, a conferir no diff.

**B5 fechado.** O observador em `DownloadMemory` cobre as leituras por flush, agora incluindo CPU sem promessa de
filtrá-la. A cópia publicada cobre os caminhos que faltavam: cada lista no `DmaPusher::Step` (inclusive palavras já
capturadas), a captura em `SubmitGPFIFOImpl` e os argumentos/contagens indiretos no cache de buffers, tanto draw
quanto dispatch. O alarme conservador por toque dispensa reconstruir a cobertura do layout nesses consumidores.
A consulta de uma cópia imutável independente não é consulta ao estado mutável do cache nem ao scheduler: respeita
`AGENTS.md` 4 na frente do split. O conjunto continua pertencendo à trás, sob o mutex do cache.
A semântica de publicação exige que cada consulta retenha sua cópia até terminar, mesmo se a trás publicar outra
ou destruir o cache; trocar um ponteiro cru e liberar a cópia antiga imediatamente não a implementaria. Publicação,
identidade das faixas de memória do jogo e ordem das consultas com o descarte serão conferidas na fiação, sem acesso
novo da frente aos caches. A observação anterior à publicação não promete reparar uma leitura insegura já antiga.

**Afirmação sobre os leitores inseguros (verificado por leitura).** Correta quanto à leitura direta:
`ReadBlockUnsafe`/`GpuGuestMemory<UnsafeRead>` e `SynchronizeBuffer` não pedem ao cache de texturas os bytes que
continuam só na imagem GPU. O indireto também pode usar bytes já existentes no buffer host, sem reler a memória.
A ressalva de 7.10.16 é **estreita demais ao citar só o coletor**: `ReadMacroMemory`/`RefreshParametersImpl` por
`ReadBlock`, um `OnCPURead` que provoque flush, ou outro download anterior podem publicar a imagem na memória do jogo;
a leitura insegura posterior recebe então esses bytes. O descarte pode retirar essa publicação futura, não só a do
coletor. Isso não invalida os dois observadores novos nem reabre a escolha de B3; não se deve usar a ressalva como
prova de que o descarte nunca muda listas/indiretos.

**Obrigações de 4.1:** evidência e resultado limitado do passo 1 (7.10.15), perda declarada, padrão/`keep`, log
`[Policy]`, alarme e contadores independentes de `BackStats`, falsificadores e registro em `handoff-planner.md` 5
continuam presentes. A validação de eficácia/8 GB e o custo nos consumidores frequentes seguem devidos antes do
`main`. **Rodou:** só leitura dos docs e dos caminhos reais citados; `git diff --check`. **Não rodou:** harness,
build, mutações, jogo, GPU ou A/B: desenho sem implementação; nenhuma execução relatada repetida. Leitura na árvore
`5cee4fa`: o único delta posterior à base pedida corrige contexto documental de Kirby, sem mudar esta peça ou código.

#### 7.10.18 Passo 2, `desenho fechado`: apagar a imagem contida, com alarme (planejador, 2026-11-11; sobre `e0da5ad`)

Delta aprovado em 7.10.17 (B5 e B6 fechados), sem [B] nem deixa nova. **O codador lê esta seção, o passo 2 de 7.10.11 e
7.10.16.** Mitigação de `AGENTS.md` 4.1 por decisão do usuário (7.10.10), registrada em `handoff-planner.md` 5.

1. **Descarte.** Na criação de um alvo por clear que cobre (o ponto do passo 1 em `JoinImages`), cada imagem registrada
   com a faixa de memória do jogo inteira dentro da faixa da nova (`ClearCover::RangeInside`), que não é esparsa,
   remapeada nem está em decodificação assíncrona, é apagada sem download por `DeleteImage`. É a mesma seleção que o
   passo 1 já conta.
2. **Política L4** `contained_images`: `discard` (padrão) e `keep` (o passo 1 sozinho); valor efetivo na linha
   `[Policy]`; `docs/env-switches.md` no mesmo commit.
3. **Registro dos descartes:** o conjunto de intervalos de 7.10.16, num cabeçalho puro. Do parecer 7.10.17, como
   requisito: ao partir um intervalo por unmap parcial, cada pedaço **conserva a origem dos layouts** (endereço inicial
   da imagem antiga e da nova), sem tratar o começo do pedaço como origem de texels; o descarte que encontra o limite
   de 1.024 intervalos é **recusado antes de apagar** (a imagem fica, como em `keep`), com `LOG_ERROR` uma vez e
   contador.
4. **Observação 1** em `TextureCache::DownloadMemory`, para qualquer origem, com a função pura de cobertura; formas
   fundidas ou layout não modelado: todo toque é alarme.
5. **Observação 2**, pela cópia publicada, em `DmaPusher::Step` (cada lista, inclusive palavras já capturadas), no
   snapshot de `SubmitGPFIFOImpl` e no cache de buffers ao ligar ou sincronizar os buffers de argumentos e de contagem de
   draw indireto e o de dispatch indireto. Todo toque é alarme, com o consumidor nomeado. Do parecer, como requisito: a
   cópia é **retida por quem consulta até terminar** (por exemplo `std::shared_ptr` atômico), mesmo que a trás publique
   outra ou o cache seja destruído; trocar um ponteiro cru e liberar a anterior não serve. A frente só lê essa cópia:
   nenhum acesso novo a caches nem ao scheduler.
6. **Alarmes e contadores funcionam com `BackStats` desligado.** `LOG_ERROR` limitado (como as linhas do S13c) e
   contador por observação. Na linha `View resolution (P8)`, com as estatísticas ligadas: imagens descartadas e bytes;
   descartes recusados pelo limite; toques inofensivos da observação 1.
7. **Declaração corrigida (7.10.17):** os leitores inseguros e o cache de buffers não pedem bytes ao cache de texturas,
   mas hoje podem recebê-los depois de **qualquer** download que os publique na memória do jogo (coletor, `ReadBlock` de
   macro, `OnCPURead`); o descarte tira essa publicação futura. Por isso a observação 2 existe; não se afirma que o
   descarte nunca muda listas ou indiretos.
8. **O que não muda:** o passo 1; o coletor; `IsFullClear`; os caminhos de envio; `vram_usage_mode`.

**Testes:** cabeçalho puro dos intervalos (fusão, partição conservando a origem, formas diferentes, limite com recusa,
consulta por faixa) e a função de cobertura (o contraexemplo de 7.10.9, larguras múltiplas e não múltiplas de 16,
alturas diferentes), com mutações, no `clear-cover-harness` ou num vizinho. Os pontos de consulta e a publicação são
fiação: leitura na revisão do diff e Windows.
**Pare se:** um dos consumidores da observação 2 não tiver a faixa de memória do jogo à mão sem consultar caches na
frente; `DeleteImage` nesse ponto de `JoinImages` invalidar algo que a criação em curso ainda usa (ids em
`join_bad_overlap_ids` e nas listas de alias); a política não couber na L4 sem mudar o registro.
**Windows, `Conservative`:** Ocarina girando e voltando às mesmas vistas por vários ciclos de coleta: memória usada
(estável abaixo de 4.710 MiB?), deleções do coletor, recriação com a mesma forma, envios, `resolve`, quadros acima de
120 ms, **zero alarme**, imagem certa (sombras). FE na praça contra os 19,45 de `d0ae8a1`, zero alarme. Bananza e
Pokopia abrindo.

#### 7.10.19 Pacote da área: o que os forks já fazem aqui e o que entra junto (planejador, 2026-11-11; pedido do usuário)

**Falha minha, dita:** em 7.10.1 li o `texture_cache.h` do Fritchii no branch `nx2` e escrevi que o fork não tratava o
caso. A tag `fritchii-v5.7` trata, e `perf-ledger.md` 6 já listava os dois commits (itens 14 e 15). Lidos agora (mensagem
e lista de arquivos; o corpo do diff fica para quem portar):
- `f93124a6`: sem envio para o alvo de profundidade limpo em seguida, **inclusive quando ele é maior que os alvos de cor**
  (o caso deles: profundidade 1920x1024 sob cor 1280x720, criada a cada quadro; a regra do clear a recusava pela área
  dos alvos de cor); e o coletor, no modo de prioridade, faz **no máximo uma espera de GPU por quadro**, salvo falha de
  alocação (eles mediram um engasgo de 3 s ao cruzar o limite esperado, com um `Finish` por imagem baixada).
- `8921f9ba`: alvo de render substituído por outro de forma diferente que cobre a sua memória morre depois de 60 quadros
  sem uso, **sem download**; nunca para formas lidas pela CPU. Medido lá: VRAM de 7,8–10,5 para 5,2–5,7 GB e 42,2 →
  46,9 FPS no Ocarina.
O nosso passo 1 é a primeira metade de `f93124a6` com um predicado mais estrito; o passo 2 é o `8921f9ba` com alarme no
lugar da espera de 60 quadros. Os números deles são a melhor estimativa do que esperar.

**Otimizações documentadas da mesma área, decididas (`AGENTS.md` 4, "aproveitar a obra"):**

| Item (`perf-ledger.md` 6) | Decisão | Motivo e medida que decide |
| --- | --- | --- |
| 14, segunda metade: uma espera de GPU por quadro no coletor | **entra, passo 3a**, depois de medir | não relaxa dado, só o momento; ataca engasgo ao cruzar o limite, que é onde a placa de 8 GB vive. Falta o contador: esperas do coletor por segundo e o tempo delas (pedido no adendo abaixo) |
| 14, primeira metade, no caso que o nosso predicado recusa: profundidade maior que a área dos alvos de cor | **candidato, passo 3b** | no Ocarina 3 a 16 alvos/s caem no motivo "área" e a imagem `D32_FLOAT` campeã continua sendo reenviada (7.10.15). Tratar como coberto relaxa o conteúdo fora da área (dado, não comando): mitigação com política. Falta o contador que separe "profundidade maior que a área" do scissor |
| 15: alvo substituído e não contido (o maior que sobra quando a resolução diminui) | fica | só se a memória não estabilizar com o passo 2; aí é a regra dos 60 quadros deles, como mitigação |
| 18: sem envio para imagem que uma cópia sobrescreve inteira | não se aplica agora | medido: "cópia ou alias a receber" 0/s no Ocarina (7.10.15) |
| 12: `GetDeviceMemoryUsage` reaproveitado por 50 ms | fica | pequeno; sem medida de que pese aqui |
| 23: coletor limitado pelo commit do sistema e teto | fica | é a conversa do teto proporcional (7.10.4), depois do passo 2 |
| 17: pool de `VkImage` para alvo recriado | fica | medido: criação de imagem 1 a 4 ms/s (7.10.3); não é o custo |
| `fefw-recomp` 6 e 7 (`perf-ledger.md` 7): cache em disco de ASTC transcodificado; detalhe reduzido abaixo de 9 GiB | ficam | atacam o custo de recriar e o orçamento de 8 GB; entram se, com o passo 2, o coletor ainda apagar textura viva |

**Acréscimos do segundo levantamento (`perf-ledger.md` 6.1, 2026-11-11; grau: mensagem de commit, não conferido):**

| Item | Decisão | Motivo e medida que decide |
| --- | --- | --- |
| Eglantine `dbd9572`: apagar imagem sem percorrer as tabelas de todos os canais (362 → 3,7 µs por imagem) | **entra, passo 3c**, depois de ler o diff | o coletor já apaga 65 a 218 imagens/s no Ocarina e o passo 2 vai apagar mais; a 362 µs seriam 24 a 80 ms/s só de deleção. Falta medir o nosso tempo por deleção (contador na rodada do passo 2, se couber) |
| Eglantine `446c34a`: liberar a imagem apagada quando a GPU passa dela, não 8 quadros depois | **candidato, passo 3d** | é o que faz a memória liberada pelo passo 2 valer na placa de 8 GB |
| zortos `27226d2` (#141): o nosso passo 1, versão alvos de cor | já feito | serve de estimativa: lá os envios eram ~15% da trás |
| Fritchii `05899fd3`: páginas "velhas" | fica | outro caminho para o mesmo envio; lá foi ligado e desligado; o nosso passo 1 mais o 3b cobrem o caso medido |
| zortos `669751e2`, `78f38e07`: teto proporcional | fica | é o item do teto (7.10.4), agora com referência para portar |
| zortos `db3fdb29`: swizzle mais rápido; Eglantine `e4a2b2e`: só as camadas escritas de ASTC | ficam, para a frente de custo de envio | atacam o tempo de reenviar o que o coletor apaga; entram se as travadas de ~0,8 s continuarem depois do passo 2 |

**Risco para a leitura da rodada do passo 2 (`perf-ledger.md` 6.2, das notas do Fritchii; não conferido):** o coletor
decide pelo uso que o driver informa, e lá ~38% desse uso era folga dos blocos do alocador: apagar imagens não baixava o
número. Se o passo 2 apagar muito e a memória usada não cair, a causa a olhar primeiro é essa, não o desenho.

**Adendo ao passo 2 (só contadores, sob `BackStats::Enabled()`; classe mecânica; commit próprio):** na linha
`View resolution (P8)`, (a) esperas de GPU do coletor por segundo e o tempo delas, e imagens baixadas pelo coletor;
(b) o motivo "área" separado em "o alvo de profundidade é maior que a área do framebuffer" e o resto. A rodada do passo 2
passa a decidir também 3a e 3b.

#### 7.10.20 Relato: passo 2, descarte das imagens contidas com a política `contained_images`, o registro dos descartes e as duas observações; adendo de 7.10.19 (codador, 2026-11-11; `3a7a07f..74fa5b0` e `ce36789`)

Base do prompt: `302796b`. Cinco commits do passo 2, na ordem pedida, rebaseados sobre `3a7a07f` (só documentos; o que
rodou abaixo rodou antes do rebase, sobre os mesmos arquivos de `src` e `tools`): `88e7fda` (estrutura pura e testes),
`3230139` (descarte e política), `fecf89a` (observação 1), `42b19be` (observação 2), `74fa5b0` (reforço de dois casos).
O adendo mecânico de 7.10.19 é `ce36789`, à parte e já no `dev` antes deles.

**O que mudou, pelos itens de 7.10.18.**
1. **Descarte** (`TextureCache::DiscardContainedImages`, chamado no fim de `JoinImages` quando a imagem nasceu de clear
   que cobre). Seleção: a do passo 1 (`ClearCover::RangeInside`, fora esparsas, remapeadas e em decodificação
   assíncrona). Cada imagem é registrada, depois `UntrackImage`, `UnregisterImage` e `DeleteImage`, sem download. Caminho de
   deleção novo nas estatísticas: `ResolveStats::DeleteContained`.
2. **Política L4** `contained_images` em `core/policy_registry.h`: `discard` (padrão, classificada `experimental`, com a nota
   da mitigação na linha `[Policy] effective`) e `keep`; sem apelido. `Snapshot::discard_contained_images`. O registro
   ganhou uma entrada; a máquina (`common/policy.h`) não mudou. `docs/env-switches.md` no mesmo commit.
3. **Registro** (`texture_cache/discarded_ranges.h`, puro; `TextureCache::discarded_ranges`, sob o `mutex` do cache):
   `Set` funde o que se toca ou se cruza, guarda as formas do descarte mais recente e a marca `mixed`; nada sai por idade.
   `Remove` (só de `UnmapMemory`) parte o intervalo e cada pedaço fica com as formas do todo, logo com as **origens dos
   layouts** (`Shape::origin`). `Add` devolve falso com 1.024 intervalos quando o descarte seria um intervalo novo: a imagem
   **não é apagada**, `LOG_ERROR` na primeira vez e contador (`DiscardWatch::counters.refused_full`). Um descarte que cai
   num intervalo existente continua aceito com o conjunto cheio; um unmap pode passar de 1.024 ao partir (nada é largado).
4. **Observação 1** (`TextureCache::ObserveDiscardedRead`, primeira coisa de `DownloadMemory`, para qualquer chamador): por
   intervalo tocado, `mixed` ou `DiscardedRanges::LosesOldBytes` decide alarme (linha `[ContainedImages] alarm N (read
   through the texture cache)` com a faixa lida, o intervalo e as duas formas) ou toque inofensivo (contador).
5. **Observação 2** (`texture_cache/discard_watch.h`): `published` é um `std::atomic<std::shared_ptr<const Ranges>>`;
   o cache publica sob o lock depois de cada descarte registrado e de cada `Remove` que mudou algo, e o destrutor do
   cache (novo) retira a cópia. Quem consulta carrega o `shared_ptr` e o segura até terminar. Leitores, cada um com nome
   na linha e contador próprio: `DmaPusher::Step` (toda lista com palavras, lidas agora ou guardadas da submissão);
   `nvhost_gpu::SubmitGPFIFOImpl` (na captura); `BufferCache::UpdateDrawIndirect` (argumentos e contagem);
   `DispatchCompute` dos dois rasterizadores (argumentos do dispatch indireto). Todo toque é alarme.
6. **Independência de `BackStats`:** os contadores de `DiscardWatch::counters` e as linhas `LOG_ERROR` não olham
   `BackStats::Enabled()`. Linha limitada: as oito primeiras ocorrências e depois cada potência de dois, com o ordinal na
   própria linha (é assim que o total aparece sem as estatísticas). Na linha `View resolution (P8)`, item **(11)**:
   imagens descartadas e KiB; descartes recusados pelo limite; imagens mantidas por estarem ligadas como outro alvo;
   toques inofensivos da observação 1; e os totais de alarme desde o início do processo (observação 1 e cada leitor).
7. **Declaração de 7.10.17** respeitada: nenhum comentário ou linha de log afirma que o descarte não muda listas ou
   indiretos; os comentários da observação 2 dizem o contrário.
8. **Não mudou:** o passo 1 (o contador de imagens contidas dele continua, agora ao lado dos descartes), o coletor,
   `IsFullClear`, os caminhos de envio, `vram_usage_mode`.

**A função de cobertura (`LosesOldBytes`), e por que por GOB.** Decide por GOB (512 B: 64 B por 8 linhas), não por byte: um
GOB com qualquer texel da antiga conta como da antiga, e só um GOB que a nova enche conta como escrito. Erra só para o lado
do alarme. Fatos em que se apoia (verificado por leitura de `textures/decoders.cpp`, `SwizzleImpl` e `NativeGobOffset`): o
endereço de um texel é `offset_y + offset_x + (swizzled_x | swizzled_y)`, com os nove bits baixos dentro do GOB e os GOBs
alinhados a 512 B desde o primeiro byte da imagem; o tiling nativo troca os bits 5 e 6 do endereço, logo permuta bytes
dentro do mesmo GOB. Modela só: block-linear 2D, um nível, uma camada, uma amostra, sem profundidade de bloco, sem
compressão, 1, 2, 4, 8 ou 16 bytes por texel (o texel é copiado como uma sequência a partir do primeiro byte; outros
tamanhos podem atravessar o GOB). Linear, 3D, vários níveis ou camadas, comprimido: **todo toque é alarme**. Os números de
cada forma vêm de `VideoCommon::DiscardShape` (`texture_cache/util.cpp`), escrita ao lado de `SwizzleBlockLinearImage` com
os mesmos helpers e expressões do nível 0 (`AdjustTileSize`, `AdjustMipBlockSize`, alinhamento de stride 1).
**Limite:** `DiscardShape` não tem teste próprio (depende de `ImageInfo` e dos helpers de `util.cpp`); se ela divergir do
swizzle real, a função pura responde sobre um layout que não é o do emulador. Fica dito como ponto para o revisor.

**Condições de "Pare se", uma a uma.**
- **Faixa de memória do jogo à mão na frente:** os dois leitores da frente têm endereço virtual de GPU e o
  `MemoryManager` do canal, que já usam para a leitura insegura (`dma_pusher.cpp`, `memory_manager`; `nvhost_gpu.cpp`,
  `channel_state->memory_manager`). `ObserveGpuRead` traduz por `GpuToCpuAddress`, de 4 KiB em 4 KiB, e só quando há
  cópia publicada. É a tabela de páginas do espaço de endereços, não um cache nem o scheduler. Não parei.
- **`DeleteImage` nesse ponto de `JoinImages`:** no ponto exato do passo 1 (onde a imagem é inicializada) **invalidaria**:
  os laços seguintes leem `join_bad_overlap_ids`, e a imagem contida típica (mesmo endereço, outro tamanho) está lá. Por
  isso o descarte ficou **no fim de `JoinImages`**, logo antes de `RegisterImage`, ao lado da deleção das sobreposições
  fundidas que já existia: ali nenhuma lista da criação é lida de novo, os vínculos de sobreposição já estão montados e
  `DeleteImage` os desfaz pelo caminho normal. As listas de alias e `join_copies_to_do` estão vazias por construção
  (condição do passo 1). Mesma função, mesma thread, mesmo dono; entendi como lugar de helper e não como lacuna de
  contrato. **Peço ao revisor conferir.**
- **A política na L4 sem mudar o registro:** coube com uma entrada em `kEntries` e um campo no `Snapshot`; `common/policy.h`
  intacto. Quatro expectativas exatas da linha `effective` em `src/tests/common/policy.cpp` ganharam o sufixo novo.

**Decisão fora da letra do desenho, conservadora: imagem ligada como outro alvo não é descartada.** `DeleteImage` zera a
ligação do alvo e marca os alvos como sujos; `RescaleRenderTargets` então resolve tudo de novo. Se a imagem contida for a
de **outro** alvo do mesmo framebuffer, ela é recriada, e com dois alvos de mesma faixa cada criação apagaria a outra
sem fim. `DiscardContainedImages` mantém a imagem que tem view ligada em `render_targets` num slot que não é o que está
sendo criado (a view que o próprio slot substitui não protege: é o caso medido). Só reduz descartes; contador "kept
because bound as another target" no item (11). **Peço ao revisor conferir**, por ser condição que 7.10.18 não lista.

**Adendo de 7.10.19 (`ce36789`, mecânico).** Item **(10)** da linha P8, só com as estatísticas: (a) esperas de GPU do
coletor por segundo (um `Finish` por imagem baixada), o tempo dentro delas e imagens baixadas pelo coletor; (b) dentro do
motivo "área" do item (9), os alvos de profundidade que o clear cobriria se não fossem maiores que a área do framebuffer
(o predicado é perguntado de novo com o tamanho do próprio alvo como área; a resposta usada não muda).

**Verificado na nuvem.**
- `sh tools/clear-cover-harness/run.sh`: 53 casos (24 do passo 1, 29 novos), 2.292 asserções, `-O2` e ASan+UBSan, ordem
  declarada e sementes 11 e 12.
- `sh tools/clear-cover-harness/mutants.sh`: `clear_cover.h` 41 de 41 e `discarded_ranges.h` 61 de 61, por asserção;
  controles 0 de 24 e 0 de 29; os 53 casos caem com pelo menos uma mutação (dois não caíam com nenhuma na primeira
  passada: corrigidos em `74fa5b0`). Mutação equivalente fora da lista, dita no arquivo: tirar o recorte da leitura ao fim
  da imagem antiga (só limita a caminhada).
- `sh tools/policy-harness/run.sh`: 41 casos puros (3 novos), 337 asserções, `-O2` e ASan+UBSan, três ordens, mais os
  processos isolados; `mutants.sh`: 40 aplicadas e derrubadas, 5 delas novas de `contained_images`.
- `storage-cache-harness` (11 casos) e `command-list-harness` (19 e 12 casos): passam; rodados porque compilam métodos
  reais do `buffer_cache.h` e o `dma_pusher.cpp`. Os dois precisaram de um fmt mais novo que o do apt da sessão
  (`FMT_INCLUDE` e `CMD_DIAG_INCLUDES` apontando para os cabeçalhos do `msvc-check`); sem isso param no `logging.h`, antes
  e depois desta entrega.
- `sh tools/msvc-check/run.sh 302796b`: `17 file(s): 14 checked, 0 partial, 3 not checked, 0 failed; 0 finding(s)`.
  `dma_pusher.cpp` é verificado, e nele `ObserveGpuRead` é instanciada com o `MemoryManager` real.
- Sonda fora do repositório (não é rodada): `~TextureCache`, `ObserveDiscardedRead`, `DiscardContainedImages` e o trecho
  de `UnmapMemory`, extraídos do texto real e compilados com os avisos do `msvc-check` contra os cabeçalhos reais: sem erro
  nem aviso.

**Não verificado na nuvem (limite de 7.10.8, D4).** Toda a fiação: o descarte, a publicação, os seis pontos de consulta,
`DiscardShape`, as linhas de log e os contadores. É leitura e Windows.

**Não compilou na nuvem:** `nvhost_gpu.cpp`, `vk_rasterizer.cpp`, `gl_rasterizer.cpp` (`not checked`); os corpos de template
de `texture_cache.h` e de `buffer_cache.h` (não instanciados).

**Só o Windows confirma (lista de 7.10.18):** build e `tests.exe` (`[discarded-ranges]`, `[clear-cover]`,
`[policy-pure]`); linha `[Policy] effective` com `contained_images=discard`; Ocarina em `Conservative`, girando e voltando:
memória usada, deleções do coletor, recriação com a mesma forma, envios, `resolve`, quadros acima de 120 ms, item (11),
**zero linha `[ContainedImages]`**, imagem (sombras); o braço `EDEN_POLICY=contained_images=keep` se algo sair errado; FE
na praça contra `d0ae8a1`, zero alarme; Bananza e Pokopia abrindo; itens (10) para 3a e 3b.

**Custo.** Com nada descartado (FE, se nenhum alvo dele nascer de clear que cobre com imagem contida): por
`DownloadMemory`, um teste de vazio; por lista de comandos, por lista capturada e por draw ou dispatch indireto, uma carga
atômica de `shared_ptr` (com incremento e decremento de referência quando não nula) e um desvio. Com descartes registrados
(Ocarina): além disso, por lista, a tradução de endereço de 4 KiB em 4 KiB e uma busca binária por pedaço; por criação com
descarte, uma varredura `ForEachImageInRegion`, um `DiscardShape` por imagem e a cópia do conjunto (até 1.024 pares) na
publicação. Caminho por lista e por draw indireto: **medida devida** no FE (listas e indiretos por quadro) e no Ocarina,
como 7.10.16 já pede. Não medido.

**Lacunas locais decididas.**
- Granularidade da função de cobertura: por GOB (acima). Formas com números que não se deixam percorrer contam como não
  modeladas.
- A cópia publicada é global do processo (`DiscardWatch::published`), como `CmdDiag::active`: os leitores da frente não
  têm o cache à mão. Os endereços são de memória do dispositivo, únicos no processo.
- A observação do dispatch indireto ficou na chamada do rasterizador e não dentro de `BufferCache::ObtainBuffer`, que é
  compartilhado com outros chamadores e não saberia nomear o consumidor.
- A observação do draw indireto ficou em `UpdateDrawIndirect` (uma vez por draw indireto, com endereço e tamanho à mão), e
  não também em `BindHostDrawIndirectBuffers`, que sincroniza a mesma faixa no mesmo draw.
- Um alarme por leitura no máximo na observação 2; na observação 1, um por intervalo tocado.
- Bytes dos descartes no item (11): memória do jogo (`guest_size_bytes`), como no passo 1.

#### 7.10.21 Parecer do diff do passo 2 sobre `4ef53cd` (revisor, 2026-11-11; `302796b..74fa5b0`, `ce36789`, `95801bc`)

**Veredito: bloqueado.** [B] aberto: **7.10-B7**, abaixo. A mitigação e a decisão do usuário sobre B3 não são
reabertas; B5/B6 continuam fechados no desenho. Alcance: os oito itens de 7.10.18, os pontos pedidos em 7.10.20 e
os dois adendos de contadores.

**Bloqueantes (todos desta peça).**

- **[B] 7.10-B7 — o descarte não exclui toda imagem em processamento assíncrono.**
  `texture_cache.h`, `DiscardContainedImages`, filtra `AsynchronousDecode`, mas não `IsDecoding`.
  `QueueAsyncUnswizzle` põe apenas `IsDecoding` e guarda o `image_id` em `unswizzle_queue`; é alcançado por
  `RefreshContents` para BCn 3D grande com `gpu_unswizzle_enabled`, sem precisar de `AsynchronousDecode`.
  Uma imagem assim, com a faixa dentro de um novo alvo de formato incompatível (portanto sem cópia/alias a receber),
  passa pela seleção nova e é apagada. `DeleteImage` cancela `async_decodes`, **não** `unswizzle_queue`.
  No próximo `TickAsyncUnswizzle`, `slot_images[task.image_id]` acessa o slot apagado ou já reutilizado: pode abortar,
  usar objeto destruído ou enviar dados para outra imagem. É deduzido do código, sem ocorrência afirmada em jogo.
  O coletor já recusa `IsDecoding`; o caminho novo contorna essa proteção e viola o item 1 do desenho (fora imagens
  em decodificação assíncrona) e o item 8 (preservar o envio). O filtro igual no contador do passo 1 era só diagnóstico;
  agora ele governa uma deleção. **Fecha quando:** a seleção de descarte preserva imagens ainda referidas pelo
  processamento assíncrono, incluindo unswizzle com `IsDecoding` sem `AsynchronousDecode`, com um caso que distinga
  esse estado do idle e confira que a criação não apaga o slot ainda usado pela fila. Não exige corrigir neste
  delta todas as outras rotas antigas de deleção.

**Fidelidade restante (verificado por leitura).**
- **Itens 1/8, lugar da deleção e alvo ligado:** mover o helper para o fim de `JoinImages`, antes de `RegisterImage`,
  é coerente: as listas de sobreposição já foram consumidas, e `DeleteImage` desfaz os vínculos montados com a imagem
  nova. Nenhuma referência a uma candidata apagada é usada depois desses laços. Sem cópias/aliases por condição do
  passo 1, a mudança de ponto preserva a criação sem bytes. A guarda `bound_elsewhere` protege views de outros slots
  de cor e profundidade; a view do próprio slot substituído não protege. Evita a recriação recíproca e só reduz a
  atuação da mitigação, com contador explícito. Aceita como restrição conservadora; B7 é a exceção de fidelidade.
- **Itens 2/3:** política `contained_images=discard|keep`, padrão e nota de mitigação na L4, documentação e testes
  presentes. `Set::Add` vem antes de apagar e recusa faixa nova quando cheio; fusão mantém `mixed`, unmap parcial
  conserva `Shape::origin`. Nenhuma rotação ou escrita CPU remove evidência. Descarte usa o caminho normal de
  untrack/unregister/delete e preserva a retenção de downloads pendentes.
- **Itens 4/5, leitores e lifetime:** `ObserveDiscardedRead` é anterior ao retorno por ausência de downloads.
  Listas normais/capturadas, snapshot, argumentos/contagem de draw e dispatch nos dois backends têm observação.
  `UpdateDrawIndirect` roda em cada atualização de draw indireto, antes da sincronização; não é preciso repetir a
  consulta no bind. `published` usa `atomic<shared_ptr<const Ranges>>`, release/acquire; cada consulta retém a cópia
  local até terminar. Troca, unmap e destruição do cache não invalidam a cópia de quem já consulta. Na frente,
  `ObserveGpuRead` só lê essa cópia e `MemoryManager::GpuToCpuAddress`, por pedaços de 4 KiB: a mesma tradução de
  páginas usada para obter memória do dispositivo, sem consulta a cache ou scheduler. A observação do draw usa
  diretamente a faixa do dispositivo que o próprio cache de buffers sincroniza.
- **`DiscardShape` contra o swizzle real:** para os casos modelados, usa os mesmos `num_tiles`,
  `AdjustMipBlockSize` do nível zero e stride `AlignUpLog2(width, 1) * bytes_per_block` de `SwizzleBlockLinearImage`.
  A reagrupação por `new_bpp` em `SwizzleTexture` conserva bytes por linha e stride. Em `SwizzleImpl`, com profundidade
  de bloco zero, o passo de coluna é `512 << block_height`; a linha de blocos avança `gobs_in_x` vezes esse passo,
  exatamente o inverso de `GobAt`. `NativeGobOffset` troca bits 5/6 dentro do GOB. Só GOB inteiro da nova é dado como
  escrito, e qualquer texel da antiga torna seu GOB candidato: a aproximação é conservadora, inclusive origens
  diferentes. Formato/layout não modelado ou intervalo `mixed` alarma. Não encontrei divergência com o swizzle;
  continua sendo conferência por leitura, sem teste próprio desse adaptador.
- **Itens 6/7 e adendos:** alarmes e totais atômicos independem de `BackStats`; limitação das linhas conserva o ordinal.
  Contadores P8 distinguem descarte, recusa, outro alvo ligado e toques. A declaração da publicação de bytes foi
  corrigida. `ce36789` só conta downloads/esperas e a recusa de profundidade maior que a área, sem mudar a decisão;
  `95801bc` lê os budgets/estatísticas VMA uma vez por intervalo, com estatísticas ligadas, e não muda o coletor.

**[D] 7.10-D6 — precisão do relato da publicação.** 7.10.20 diz "depois de cada descarte registrado";
`DiscardContainedImages` publica uma vez no fim do lote, após as deleções aceitas. Registrar esse ponto de publicação
como o corte da observação 2; não afirmar que toda imagem ainda existe até ele. Não muda a regra já aceita de que
consultas anteriores à publicação não reparam leituras inseguras antigas. Não pede nova rodada de desenho.

**Validação:** relato e registro conferidos: clear-cover 53 casos / 2.292 asserções; mutações 41/41 e 61/61,
controles 0/24 e 0/29, os 53 casos discriminados; policy 41 casos / 337 asserções e 40/40 mutações; storage 11,
command-list 19 e 12; msvc-check 14 verificados / 3 não / 0 achados. Adendos: msvc-check 3 e 6 verificados,
0 achados. **Rodou nesta revisão:** só leitura do diff, chamadores, filas e swizzle; `git diff --check`.
**Não rodou:** nenhum harness/mutação repetido, build, GPU, jogo ou A/B novo. B7 é uma falha da fiação não coberta
pelos predicados puros, demonstrada por leitura. Windows, zero alarme/imagem, custo no FE e Ocarina e eficácia em
8 GB continuam conforme 7.10.18/20 e `handoff-planner.md` 3. Nenhum bloqueante independente novo.

#### 7.10.22 Rodada do Windows do passo 2: descarta sem alarme, mas a pressão e as travadas continuam (planejador, 2026-11-11; build `4ef53cd`; zip `vibeden-logs-20261111-082241`)

Ocarina `082238`, `base`, `Conservative`, cabana: parado de 76 a 84 s do log, girando de 88 a 112 s. Em
`docs/logs/2026-11-11-710-passo2-4ef53cd/`. Uma partida. O FE não veio neste zip.

- **O mecanismo age e não alarma (medido).** Linha `[Policy]` com `contained_images=discard`. Imagens descartadas 45 a 93
  por segundo, 58 a 190 MiB/s; zero descarte recusado; zero imagem mantida por estar ligada como outro alvo; **zero
  alarme** nas duas observações e zero toque inofensivo.
- **Para o jogador não melhorou (medido).** Girando, últimos 28 s: mediana 43,4 ms, p95 120 ms, 24 quadros acima de
  120 ms somando 6,4 s (passo 1 sozinho, 7.10.15: 36,7 ms, 111 ms, 27 quadros em 30 s). Parado: mediana 22,6 ms, nenhum
  quadro longo. Uma partida de cada, caminhos diferentes: não demonstra piora nem melhora, demonstra que o problema ficou.
- **A pressão continua.** Girando, memória usada 4.759 a 6.158 MiB contra 4.710 de limite esperado; coletor acima do
  esperado 5 a 110 imagens/s e acima do crítico 0 a 91/s; primeiros envios 97 a 151 MiB/s, reenvios 86 a 196 MiB/s;
  caminho de envio 166 a 621 ms/s; `resolve` 19 a 63%. Parado: 4.401 MiB, zero deleção do coletor, zero envio.
- **A folga do alocador é pequena aqui (medido; o risco de 7.10.19 não se confirma).** Heaps da placa: 3.931 a 5.865 MiB
  reservados em blocos, 3.549 a 5.604 alocados dentro deles: 260 a 400 MiB de folga, 5 a 10%.
- **O coletor quase não espera a GPU:** 0 a 87 esperas/s, 0 a 98 ms/s, e na maioria dos relatórios zero. O passo 3a
  renderia pouco. **Profundidade maior que a área do framebuffer: 0/s** em todos os relatórios: o passo 3b não se aplica.
- **Efeito novo do descarte, parado:** 84 a 93 imagens criadas por segundo "com a mesma forma num endereço apagado há
  pouco" e o mesmo número de descartes, com zero envio e `resolve` 2,4%. Antes do passo 2 eram zero criações parado.
  **Leitura (hipótese):** dois alvos transitórios que o jogo põe na mesma memória e limpa a cada quadro; cada criação
  apaga o outro. No hardware o conteúdo do primeiro morre mesmo; aqui custa criar e destruir ~3 imagens por quadro.
  Não aparece no quadro parado; fica contado.
- **O que os números dizem que sobra (hipóteses, em ordem):**
  1. **o conjunto vivo ao girar não cabe em 4,7 GiB.** O limite esperado é o orçamento de 7 GiB menos 2,4 GiB: o coletor
     começa a apagar com um terço do orçamento livre. As imagens que voltam são texturas ("em nenhum endereço apagado
     nos dois últimos intervalos" 27 a 143/s), não alvos;
  2. **enviar é lento demais:** a pior chamada tem 2 envios de 34.408 KiB em 700 a 780 ms, e 5 envios de 14.580 KiB em
     358 ms: ~40 a 90 MiB/s. Nenhum é acelerado nem ASTC (`not hashed` 0). Não sei em que etapa o tempo fica (leitura da
     memória do jogo com flush, desentrelaçamento, conversão, gravação);
  3. a imagem `0x8150c61000` (`D32_FLOAT`, lado mudando) continua a mais reenviada: nasce fora do clear que a cobre.
- **Decisões:** passos 3a e 3b **saem do pacote** (medidos, sem ganho a buscar). Entram, antes de qualquer desenho novo:
  (a) uma partida com `Aggressive` neste build, para ver se a memória agora estabiliza e em quanto (o tamanho real do
  conjunto vivo, que decide o limite para a placa de 8 GB); (b) a repartição do tempo de envio por etapa (P8, métrica
  13) e por que caminho a imagem campeã nasce.

#### 7.10.23 Perfil de CPU do usuário, 7.10-B7 e o que fazer (planejador, 2026-11-11; sobre `9c8bd9f`)

**Numeração:** o parecer do revisor e a análise da rodada saíram os dois como 7.10.21; a análise passou a **7.10.22**
(as linhas do `validation-log.md` e o commit `9c8bd9f` dizem 7.10.21 para ela).

**Perfil de CPU (usuário, Visual Studio, 22 s; cinco imagens na conversa; o jogo e o build não vieram ditos, leio como
o Ocarina girando pela presença de `DeleteImage` e de swizzle na trás):**
- No processo: `Tegra::Texture::ASTC::DecompressBlock` **12,35% de toda a CPU** (18.375 amostras; 5,05% próprias) e
  `stb_OptimizeColorsBlock` 1,78%: decodificação de ASTC na CPU seguida de recompressão para BC.
- **Causa (verificado por leitura):** o envio acelerado de ASTC na GPU só vale com `astc_recompression` em
  `Uncompressed` (`vk_texture_cache.cpp`, a função que decide o envio acelerado). Os logs do usuário têm `M-
  Renderer.astc_recompression: Bc3` (modificado; o padrão é `Uncompressed`), com `accelerate_astc: Gpu` sem efeito.
  Cada textura ASTC recriada é decodificada na CPU e recomprimida. É o "envio lento" de 7.10.22, hipótese 2.
- Na thread de trás (`GpuSplit::BackLoopImpl`, 15.237 amostras): `SwizzleImpl<0,16>` 5,6%, `SwizzleImpl<0,4>` 4,5%,
  `memcpy` 4,6% e **`TextureCache::DeleteImage` 4,1%**.
- **Consequências:** (a) experimento do usuário, uma variável: `ASTC Recompression` em `Uncompressed`, `Conservative`,
  mesmo roteiro: o envio passa à GPU e a textura ocupa mais memória (RGBA8 no lugar de BC3), então a pressão pode
  subir enquanto o custo por envio cai; o log decide; (b) `DeleteImage` a 4% da trás confirma o **passo 3c**
  (Eglantine `dbd9572`); (c) o swizzle a ~10% da trás põe o zortos `db3fdb29` na fila do custo de envio; (d) o destino
  que serve à placa de 8 GB é decodificar **e** recomprimir na GPU, ou guardar em disco o resultado
  (`perf-ledger.md` 6.2 e 7), não escolher entre CPU lenta e memória.

**7.10-B7 (parecer 7.10.21): aceito, sem contestação.** `DiscardContainedImages` filtra `AsynchronousDecode` e não
`IsDecoding`; uma imagem na fila de unswizzle assíncrono seria apagada com a fila ainda apontando para o slot. Delta
pedido ao codador: a seleção de descarte (e o contador do passo 1, que usa a mesma) deixa de fora toda imagem com
`IsDecoding`; caso que distinga esse estado do ocioso; mutação que tire o filtro. Volta ao revisor só por B7.

#### 7.10.24 A/B da recompressão de ASTC: sem ela as travadas longas somem, e a memória passa do crítico (planejador, 2026-11-11; build `4ef53cd`; zip `vibeden-logs-20261111-083725`)

Duas partidas do Ocarina, `base`, `Conservative`, cabana, girando a câmera; uma variável: `astc_recompression`. Em
`docs/logs/2026-11-11-710-passo2-4ef53cd/` (a partida `082238` de 7.10.22 saiu da pasta: `082639` é o mesmo braço).
Uma partida por braço, caminhos e durações diferentes: vale pelas razões por relatório, não como A/B de FPS.

| Girando | `Bc3` (`082639`, 92 a 108 s) | `Uncompressed` (`083706`, 64 a 90 s) |
| --- | --- | --- |
| Pior chamada de resolução por relatório | 8 a **873 ms** | 8 a **34 ms** |
| Caminho de envio | 57 a 598 ms/s | 41 a 171 ms/s |
| `resolve` | 8 a 61% | 7 a 19% |
| Envios acelerados (ASTC na GPU) | 0 | 10 a 86/s |
| Memória usada | 4.657 a 5.878 MiB | **6.244 a 6.910 MiB** (crítico: 6.348) |
| Deleções do coletor (esperado / crítico) | 8 a 113 / 0 a 132 por segundo | 0 a 45 / **74 a 260** por segundo |
| Recriadas com a mesma forma | 52 a 69/s | 127 a 187/s |
| Quadro, últimos 25 s | mediana 34,7 ms, p95 84 ms, 12 acima de 120 ms (3,7 s) | mediana 29,0 ms, p95 64 ms, 5 acima de 120 ms (1,1 s) |

- **Confirmado (medido, com o perfil de 7.10.23):** as travadas de centenas de milissegundos eram a decodificação de
  ASTC na CPU com recompressão. Com `Uncompressed` a pior chamada cai mais de vinte vezes.
- **O preço:** as texturas passam a RGBA8 e a memória fica acima do limite crítico o tempo todo; o coletor apaga em
  modo agressivo, até 260 imagens por segundo, e recria até 187. Como recriar ficou barato, o quadro melhora mesmo
  assim. Numa placa com menos memória real a conta pode virar.
- **Zero alarme** nas duas partidas.
- **O que fica decidido:** o destino é ter as duas coisas, textura pequena **e** envio barato: decodificar e
  recomprimir na GPU (referência: Fritchii, `bc_encoder.comp`, `perf-ledger.md` 6.2) ou guardar em disco o resultado da
  transcodificação (`perf-ledger.md` 7, item 6). Abre o item **7.11**. Enquanto isso, na máquina do usuário,
  `Uncompressed` é a melhor configuração medida. O passo 3c (deleção barata) sobe: com 200 deleções por segundo,
  `DeleteImage` a 4% da trás no perfil vai pesar mais.
- **Primeiro caso da sugestão por comportamento (`AGENTS.md` 4):** `accelerate_astc=Gpu` com recompressão ligada não
  usa a GPU, e o emulador não avisa. Uma linha de log no começo da partida dizendo que o ASTC será decodificado na CPU
  é mecânica e barata.

#### 7.10.25 O mesmo perfil de CPU em JSON (`tools/diagsession-json`): números por thread e três pistas novas (planejador, 2026-11-11)

O usuário converteu a captura de 7.10.23 com a ferramenta nova (`AGENTS.md` 7). Arquivo:
`docs/logs/2026-11-11-710-passo2-4ef53cd/perfil-cpu-20261111-082639_Main_base_4ef53cd_bc3.json.gz`. 26,5 s, amostra de 1 ms, 6,2 núcleos
ocupados em média, nomes de função resolvidos para o `vibeden.exe`. Braço `astc_recompression=Bc3`. **Só CPU amostrada:
espera e bloqueio não aparecem** (limite dito no README da ferramenta).

- **Substitui as percentagens lidas das imagens em 7.10.23:** a transcodificação de ASTC são **8 threads
  `ImageTranscode`, 15,6% da CPU do processo** (decodificação ~11%, compressão BC3 4,25%); de 10 a 16 s da captura elas
  somam quase quatro núcleos a mais (o único desvio de carga que a ferramenta aponta).
- **Onde a CPU do processo está:** código do jogo no JIT 41% (as threads `CPUCore_0`, `_4` e `_5` usam 81%, 65% e 66% de
  um núcleo); `GPUBack` 10,2% do processo, **64% de um núcleo**; `GPU` (a frente) 35% de um núcleo.
- **`GPUBack`, por inclusão na thread:** draws 38%; `Clear` 12,5%, quase todo em `UpdateRenderTargets` →
  `RescaleRenderTargets` (é onde os alvos são criados e, desde o passo 2, as imagens contidas apagadas); compute 11,6%;
  upload inline 5,5%. Por tempo próprio: o laço `BackLoopImpl` 15,9% (espera ativa pela frente), `SwizzleImpl` 9,1%,
  `DeleteImage` 2,9%, `CityHash64` 2,3% (**é o hash do P8: interferência do diagnóstico com as estatísticas ligadas**).
- **A frente gasta 55% da própria CPU em `GpuSplit::Drain`** (espera ativa pela trás): confirma por outro lado os drenos
  de 7.10.5.
- **Pistas novas (hipóteses, sem medida de efeito):**
  1. `Vulkan::TurboMode::Run` usa **3,2% da CPU do processo**. É a opção `force_max_clock`, ligada na configuração do
     usuário (`docs/config/README.md`): uma thread que mantém a GPU ocupada de propósito. Compete com o jogo pela GPU e
     pode explicar parte da leitura de "GPU a 70%" que o usuário faz no gerenciador de tarefas;
  2. três threads `bsdsocket` a ~8% de um núcleo cada, quase tudo em `KSpinLock::Lock` e na fila de prioridades do
     kernel emulado, num jogo parado numa cabana;
  3. **ruído da máquina:** o `TiWorker.exe` (instalador de componentes do Windows) usou o equivalente a um núcleo
     inteiro durante a captura, e o Visual Studio mais meio. As partidas desse horário têm esse vizinho.

#### 7.10.26 Relato: delta de 7.10-B7, a seleção do descarte deixa de fora toda imagem com `IsDecoding` (codador, 2026-11-11; base do prompt `13bc7b1`)

Classe contrato, delta de revisão, alcance fechado em 7.10.23. Um commit de código.

**O que mudou.**
1. `clear_cover.h` ganha `ClearCover::Candidate` e `ClearCover::Discardable` (puro, quatro booleanos: esparsa, remapeada,
   `AsynchronousDecode`, `IsDecoding`). A seleção deixa de ser uma máscara escrita duas vezes e vira esse predicado.
2. `texture_cache.h`: `DiscardCandidate(flags)` monta o `Candidate`; os **dois** pontos que usavam a máscara
   (`DiscardContainedImages` e o contador do passo 1 em `IsCreatedByCoveringClear`) chamam `Discardable`. Os dois ficam
   iguais por construção. Nenhum outro ponto mudou; `DeleteImage` continua sem purgar `unswizzle_queue` (fora do alcance, 7.10.21).
3. Testes em `src/tests/video_core/clear_cover.cpp`: um caso de imagem ociosa e de cada motivo sozinho, e o caso de B7
   (`IsDecoding` sem `AsynchronousDecode`, que a máscara antiga deixava passar), com o ocioso ao lado para distinguir os dois estados.
4. Mutações em `tools/clear-cover-harness/mutants.py`: `decoding-image-discarded` (tira o filtro de `IsDecoding`) e
   `async-decode-image-discarded` (tira o de `AsynchronousDecode`).

**Verificado.**
- `sh tools/clear-cover-harness/run.sh`: 55 casos (53 + 2), 2.299 asserções (2.292 + 7), `-O2` e ASan+UBSan, ordem
  declarada e aleatória (sementes 11 e 12); todas passam.
- `sh tools/clear-cover-harness/mutants.sh`: saída 0; `clear_cover.h` 43 de 43 (41 + 2) e `discarded_ranges.h` 61 de 61,
  por asserção; controles do executor como esperado. `decoding-image-discarded` é derrubada pelo caso de B7 (e só por ele);
  `async-decode-image-discarded`, pelo caso dos motivos sozinhos. Isso confirma que o caso novo falha sem a correção (5.3).
- `sh tools/msvc-check/run.sh 13bc7b1`: ver a linha do commit no `validation-log.md`.

**Não coberto.** O harness só vê o predicado puro; que `texture_cache.h` o chame nos dois pontos e que a fila de unswizzle
não fique com slot apagado é leitura (o diff tem as duas chamadas). Não há teste do cache de texturas. Sem rodada no Windows:
o efeito é deixar de apagar uma imagem na fila de unswizzle assíncrono (BCn 3D grande com `gpu_unswizzle_enabled`), caso raro.
Volta ao revisor só por B7.

#### 7.10.27 Parecer do delta de 7.10-B7 sobre `ff61062` (revisor, 2026-11-11; commit `8c7d9af`)

**Veredito: aprovado. B7 fechado.** [B] abertos neste delta: **nenhum**. Alcance restrito ao bloqueante de
7.10.21, à decisão de 7.10.23 e ao relato 7.10.26; os demais commits da base não são esta peça.

**Verificado por leitura:** `DiscardCandidate` traduz separadamente `IsDecoding` e `AsynchronousDecode`.
`ClearCover::Discardable` recusa qualquer um dos quatro impedimentos; `DiscardContainedImages` o consulta antes
de guardar o ID entre as candidatas, registrar ou apagar. O contador do passo 1 usa a mesma tradução e predicado.
Assim, uma imagem de `QueueAsyncUnswizzle`, marcada só com `IsDecoding`, permanece no cache enquanto a fila ainda
usa seu slot. A marca só sai ao concluir o trabalho; esse processamento e a seleção são da mesma thread de trás.
Não é necessário alterar `DeleteImage` ou outras rotas de deleção para fechar este bloqueante.

**Caso e mutação conferidos:** o caso novo recusa `.decoding=true` com `.asynchronous_decode=false`, recusa ambos
ligados e aceita o ocioso ao lado. `decoding-image-discarded` remove exatamente o termo `!image.decoding`: volta
a aceitar o primeiro estado, derrubando a asserção de B7. A outra mutação e o caso dos motivos isolados preservam
a proteção por `AsynchronousDecode`. A prova executável cobre o predicado real; a tradução das flags e as duas
chamadas no cache foram conferidas por leitura. Não se atribui ao harness um teste da fila ou do cache inteiro.

**Relato/registro conferidos, sem repetir:** 55 casos / 2.299 asserções, otimizado e ASan+UBSan, ordens declarada
e sementes 11/12; mutações 43/43 e 61/61, inclusive a nova derrubada pelo caso de B7; msvc-check 8 verificados,
0 achados. **Rodou nesta revisão:** só leitura e `git diff --check`. **Não rodou:** harness, mutações, build,
GPU, jogo ou A/B novos; os testes relatados não foram repetidos. Windows do delta e limites anteriores de
validação/custo permanecem. Nenhum novo [D] ou bloqueante independente; a mitigação por decisão do usuário não
foi reaberta.

#### 7.10.28 Resolução dinâmica: o que os forks fazem e o que nos falta (planejador, 2026-11-11; pedido do usuário)

**Por quê.** Com o ASTC resolvido (7.11.15), 18,6% da thread de trás do Ocarina andando é criar imagem e reenviar o
conteúdo (`perf-ledger.md` 2, perfil `181030`): 7,9 pontos pelo caminho das texturas dos draws (`FillImageViews` →
`JoinImages` → `RefreshContents`) e 10,7 pelos alvos criados no `clear`. O log mostra 30 imagens/s recriadas no mesmo
endereço com outro tamanho.

**Levantamento** (subagente, nos clones dos cinco forks; `Frizti/Lichii` é o mesmo repositório do Fritchii e os dois
Eglantine são idênticos: três históricos). Grau por linha: **conferido** = diff lido pelo planejador; **relato** = lido
pelo subagente; **mensagem** = só o texto do commit.

| # | Mecanismo | Onde | Padrão lá | Aqui |
| --- | --- | --- | --- | --- |
| 1 | **Sem envio para a imagem nova que uma cópia de alias sobrescreve inteira.** Em `JoinImages`, se uma das cópias de alias escreve todos os texels da imagem nova (2D, mesmo formato, todos os níveis e camadas desde a origem, alias modificado pela GPU e seguro), o envio e as cópias anteriores não são feitos. Mensagem: "Ocarina of Time resizes a shadow map every frame in parts of Kokiri Forest, always at the same address. Each size becomes a new depth target and a new texture, both copied from older sizes. Their uploads (4-7 MiB, two a frame) took up to 17% of the GPU back thread" | Eglantine `7795aac2a` (**conferido**); Fritchii `7d75f9133`, lambda `overwritten_by_copies` (relato); zortos `aa26fafa7`, `f9bb2e49c` (mensagem) | ligado | **não temos.** É o item 18 de `perf-ledger.md` 6, que 7.10.19 deixou de fora por um contador que só olha os alvos criados por clear ("cópia ou alias a receber", 0 a 1/s): o caminho das texturas não é contado |
| 2 | Sem envio para o alvo que um clear cobre inteiro | zortos `27226d256`; Fritchii e Eglantine | ligado | temos (passo 1, 7.10.12) |
| 2b | O mesmo para o alvo de profundidade **maior** que os de cor | Fritchii `f93124a6b` (relato) | ligado | não temos: é o passo 3b de 7.10.19. No log `180404`, andando, 14/s caem no motivo "área" e 13/s em "canal ou aspecto" |
| 3 | Páginas "velhas": imagem nova sobre memória que o coletor descartou nasce sem envio | Fritchii `05899fd36`, zortos #463/#818 (mensagem) | **desligado** no Fritchii (`34a362732`: piorou o `1% low` andando no Hyrule Field) | não temos; não é candidato agora |
| 4 | Pool de `VkImage` por forma exata | Fritchii `4f68b8a0c`, `3c09b1276`, `1b65dfe83` (relato) | ligado | não temos; tamanho que muda não acerta o pool, e o envio continua |
| 5 | Alvo movido para o endereço novo quando a forma é **igual** | Fritchii `07b38b3ca` (relato) | ligado | não temos; é para endereço que desliza, não para tamanho que muda |
| 6 | Alvo substituído por outro de forma diferente morre em 60 quadros, sem download | Fritchii `8921f9ba7`, `f549632af` (mensagem) | ligado | o nosso passo 2 (`contained_images=discard`) cobre o contido; o não contido é o item 15 |

- **Nenhum fork aloca a imagem no tamanho máximo para reaproveitá-la** quando o jogo muda a resolução (relato; grep da
  árvore na tag `fritchii-v5.8.4`). Todos continuam criando a imagem nova; o que tiram é o **envio**.
- **Hipótese que decorre (a confirmar por contador):** os 7,9 pontos do caminho das texturas são o caso do item 1: a
  sombra redimensionada vira alvo de profundidade e textura, e a textura nova é enviada da memória do jogo antes de a
  cópia do alias a sobrescrever. Os 7,3 pontos de envio sob o `clear` são os alvos que o nosso predicado recusa (2b e
  "canal ou aspecto").
- **Próximo passo:** porte próprio do item 1 pelo `7795aac2a` (muda `JoinImages`: classe contrato, desenho curto e
  revisor), com o contador que falta (imagens novas cujo alias cobre tudo, por segundo e bytes não enviados), e o 3b
  na mesma obra. Antes do desenho, a partida no modo normal de memória separa o que é do coletor.

#### 7.10.29 Log do Fritchii v5.7 na mesma cabana: eles quase não criam imagem (planejador, 2026-11-11; log do usuário, ~50 s finais)

O log normal do Fritchii já traz contadores a cada 600 quadros (o arquivo recebido cobre os segundos 462 a 512 da
partida, **todos andando** segundo o usuário; não foi copiado para o repositório, é de outro emulador).

| | Fritchii v5.7 | Vibeden `c572460`, `Bc3` (7.11.15) |
| --- | --- | --- |
| Imagens criadas | **30 a 137 por 600 quadros** (0,05 a 0,23 por quadro) | parado 2,0 por quadro (97/s); andando 9,6 por quadro (~200/s) |
| Famílias mais criadas | formato 105, larguras 1356 a 1375, quadradas, 4 a 10 de cada; formato 16 1280x720 | formato 105 1641x1641 reenviada 7 vezes num relatório |
| Imagens no cache / memória | ~1.990 imagens; 5.657 a 5.690 MiB (esperado 6.144) | 4.283 a 5.662 MiB (esperado 4.710, `Conservative`) |
| Apagadas | 62 a 138 por 600 quadros pela varredura fria; 11 a 24 mil "kept as read later" | parado 97/s, todas pelo descarte de contidas (95/s); andando ~230/s (descarte 99/s + coletor 130/s) |
| Envio em `clear` lento | ~1 por segundo, ~7,5 MiB em ~1,3 ms | `clear` 6,7 ms por quadro andando |
| Pior quadro em 10 s | 24,5 a 30,9 ms; 0 quadros acima de 33 ms | andando: mediana 45 ms |
| Frente esperando a trás | ~290 ms/s | ~705 ms/s |

- **Confirmado (log deles):** é resolução dinâmica. O formato 105 aparece em larguras que mudam de 1 em 1 pixel (1356 a
  1375).
- **A diferença não está em como eles tratam a troca de tamanho, e sim em quantas imagens criam: 40 a 100 vezes menos.**
  Lá cada tamanho já criado fica no cache e é reencontrado. Aqui a imagem é apagada e recriada.
- **Hipótese forte, a decidir com uma partida:** parado, criamos 97 imagens/s, apagamos 97/s, as 97 "com a mesma forma",
  e o descarte de contidas (`contained_images=discard`, passo 2) apaga 95/s. São 2 por quadro, sem coletor. Isso tem a
  forma de um pingue-pongue: o alvo A nasce de um clear e descarta a imagem B contida nele; no quadro seguinte o jogo
  usa B, que renasce e descarta A. A mitigação do passo 2 estaria fabricando a recriação que devia evitar. **Teste:**
  a mesma partida com `EDEN_POLICY=contained_images=keep`; se as criações parado caírem para perto de zero, é isso.
  O que derrubaria: criações iguais com `keep` (aí quem apaga é outro, e o contador (7) diz quem).
- O item 1 de 7.10.28 (sem envio quando a cópia do alias cobre) continua válido para as criações que sobrarem, mas
  passa a segundo: primeiro parar de apagar o que vai ser usado no quadro seguinte.

#### 7.10.30 Rodada `keep` contra `discard` no modo normal de memória: o pingue-pongue existe e não custa; o custo é o envio da sombra redimensionada (planejador, 2026-11-11; build `e96dfaa`; zip `vibeden-logs-20261111-192158`)

Ocarina, `Bc3`, `accelerate_astc=Gpu`, memória de vídeo em `Aggressive` (esperado 11.800 MiB), `EDEN_BACK_THREAD_STATS=1`,
~15 s parado e ~18 s andando; uma partida por braço: `191910` com `EDEN_POLICY=contained_images=keep` e `192139` com o
padrão `discard`. Em `docs/logs/2026-11-11-710-keep-e96dfaa/`. O build já tem a correção de 7.11-B4 (`58d4021`).

| | `keep` | `discard` (padrão) |
| --- | --- | --- |
| Parado: imagens criadas / apagadas | **0 / 0** por segundo | 89 a 97 / o mesmo |
| Parado: quadros (CSV, ~14 s) | 47,6 FPS, mediana 20,8 ms, 0 acima de 40 ms | 46,6 FPS, mediana 21,2 ms, 0 acima de 40 ms |
| Andando: imagens criadas / apagadas | 110 a 168 / **0** | 142 a 213 / ~120 |
| Andando: memória de textura | **7,2 → 12,7 GiB em 12 s**, até o coletor entrar (124/s) | 7,3 a 8,4 GiB |
| Andando: quadros (CSV, 18 s) | 25,7 FPS, mediana 37,6 ms, 647 acima de 40 ms por minuto, 13 acima de 100 | 25,7 FPS, mediana 36,8 ms, 617 por minuto, 7 acima de 100 |
| Andando: envios | 47 a 57/s; leitura 27 a 35 ms/s, unswizzle 80 a 90 ms/s | 63/s; leitura 37 ms/s, unswizzle 114 ms/s |

- **Confirmado: o pingue-pongue do descarte existe** (parado, 97 → 0 criações por segundo com `keep`). **Custo não
  demonstrado:** parado os dois braços dão o mesmo quadro (47,6 contra 46,6 FPS, uma partida cada). As imagens que ele
  recria nascem de clear, sem envio. A hipótese de 7.10.29, de que ele fabricava o custo, fica **retirada** como custo.
- **`keep` não serve:** andando, cada tamanho novo fica guardado e a memória sobe ~450 MiB por segundo. O descarte (ou
  uma regra de alvo substituído, como a do Fritchii) é necessário. O padrão `discard` fica.
- **O custo andando tem nome (medido, linha `Upload path`):** os três envios mais caros de cada relatório são todos do
  **formato 105, quadrados, de 1.717 a 1.915 de lado, 12 a 14,7 MiB, 8 a 14 ms cada**, no endereço `0x8150c61000`. É a
  sombra de resolução dinâmica. São ~50 a 60 envios por segundo, 110 a 150 ms por segundo de leitura e unswizzle na CPU,
  mais 24 a 33 ms/s do hash do diagnóstico. Nenhuma escrita do jogo marca imagem como modificada (contador (5) em zero),
  e os reenvios têm os mesmos bytes do envio anterior (100%): a memória do jogo não mudou, o envio é inútil.
  É o caso do item 1 de 7.10.28 (Eglantine `7795aac2a`: "4-7 MiB, two a frame").
- **O tamanho oscila mais aqui que no Fritchii:** lado de 1.343 a 1.915 nas nossas partidas, 1.356 a 1.375 no log deles
  (7.10.29). Hipótese: a resolução dinâmica reage ao nosso quadro instável, o que cria mais tamanhos e mais envios.
- **Modo de memória:** em `Aggressive` o coletor não age andando (com `discard`) e a média sobe de ~22 (7.11.15,
  `Conservative`) para 25,7 FPS. Partidas de dias e builds diferentes: indício, não medida.
- **Meta:** andando continuam ~620 quadros por minuto acima de 40 ms. Próximo passo: o desenho do porte do item 1 (sem
  envio quando a cópia de um alias cobre a imagem nova), com o contador que falta e o 3b.

#### 7.10.31 Revisão de 7.10.28 a 7.10.30: de onde vêm os envios e por que os tamanhos oscilam (planejador, 2026-11-11; sobre `87c023b`)

Revisão pedida pelo usuário antes de desenhar. Lido no código do `dev`, nos logs de 7.10.30 e nos forks.

**Corrigido (retiradas):**
- **"Os envios caros são o caso do item 1 de 7.10.28" (7.10.30): não demonstrado.** O formato 105 é `D32_FLOAT`
  (`surface.h`, `PIXEL_FORMAT_LIST`) e a linha `Upload path` diz que a imagem mais reenviada, `0x8150c61000`, foi criada
  como **"render target in a clear"**: é o alvo de profundidade da sombra, criado num clear que **não o cobre**. Os
  motivos contados andando são "canal ou aspecto" (9 a 17/s) e "área, amostras ou clear que pode não rodar" (7 a 20/s);
  "profundidade maior que a área do framebuffer" dá **0/s** (o passo 3b não é este caso). O contador não separa por
  formato, e não há medida de quantas dessas imagens têm cópia de alias que as cubra. No Fritchii a regra do clear é
  recusada quando há cópias pendentes (`JoinImages`, `overwritten_by_clear`: "join copies pending") e o envio cai então
  na regra das cópias (`overwritten_by_copies`, com o comentário "Ocarina of Time creates a D32 image at each new size
  of a dynamic-resolution target over the same memory, uploading 6-14 MiB of it each time"): o caso deles bate com o
  nosso em formato e tamanho, mas aqui falta o contador que diga qual regra pegaria.
- **"A resolução dinâmica reage ao nosso quadro instável" (7.10.30):** substituída pela causa abaixo, que tem
  referência.

**Achado novo: o relógio de GPU que o jogo lê está errado para título nativo do Switch 2.**
- **Verificado no `dev`:** todo timestamp de report sai de `GPU::Impl::GetTicks` (`video_core/gpu.cpp`):
  `CoreTiming::GetGPUTicks()` dividido por 256 em `Boost` (o padrão, e o valor das partidas: `System.fast_gpu_time:
  Boost`). Usam-no `QueryCacheBase::CounterReport` (`query_cache.h`, os dois `impl->gpu.GetTicks()`) e
  `Maxwell3D::StampQueryResult`. Não há distinção para canal nativo (`channel_state.native_abi`).
- **Referência (lida, diffs e mensagens):** zortos `2940d9fab` (#84, "use native nanosecond timestamps for Ampere") e
  `01ee235c1`, presentes no Fritchii desde a v5.7 (`video_core/gpu_timestamp.h`, `ReadGpuTimestamp`): "Switch 2 titles
  read report timestamps as nanoseconds and calibrate them against CPU time"; e "**Ocarina of Time sizes its dynamic
  resolution from GPU marker durations within a frame**". Lá o título nativo recebe nanossegundos do `CoreTiming`, e
  `Boost` divide por 4 só o tempo desde o último present (`Overclock` por 16). Com tempo exato o Ocarina ficava em
  854x480; com o divisor 4 subiu a 1920x1080. Não estava na tabela de `perf-ledger.md` 6.
- **O que isso explica (hipótese, com a medida que a decide):** o jogo espera nanossegundos e recebe um relógio ~417
  vezes mais lento (0,6144 tick por ns, dividido por 256). As durações que ele calcula não têm relação com o trabalho, e
  a escala da sombra **varre a faixa inteira**: lado de 1.343 a 1.915 nas nossas partidas (1.343 é 70% de 1.919), contra
  1.356 a 1.375 no log do Fritchii (7.10.29). Tamanho que não se repete é imagem nova a cada quadro: 140 a 210
  criações por segundo aqui, 30 a 137 **por 600 quadros** lá. A medida: a partida P-0 e o contador D1 de
  `perf-ledger.md`, "Plano do quadro andando".

**Achado novo: o `1% low` andando é tradução de shader na thread de trás.** Na partida `192139`, dos 8 quadros acima de
70 ms andando (72 a 301 ms), 5 coincidem no log com `LowerNativeCode` e `CreateGraphicsPipeline` na mesma janela; o de
301 ms tem 23 erros de `CreateGraphicsPipeline` e 20 traduções. Dos 51 erros da partida, 40 são "Buffer-backed texture
array bounds or descriptor limits ... the record index is not the same for the whole draw" e 11 "Unresolved
buffer-backed texture expression Phi" (as formas do S13d). São também os 57 draws por quadro recusados por falta de
pipeline. Os outros 3 quadros longos não têm linha no log: falta o diagnóstico D2.

**Fica como está:** o pingue-pongue do descarte existe e não custa (7.10.30); `keep` não serve; o levantamento dos
forks de 7.10.28 (nenhum aloca no tamanho máximo). **A ordem do trabalho** passa a ser a de `perf-ledger.md`, "Plano
do quadro andando do Ocarina".

#### 7.10.32 Rodada P-0: GPU Clocks em `Normal` tira um terço das criações e dá +24% andando; a memória cresce até o teto (planejador, 2026-11-11; build `e96dfaa`; zip `vibeden-logs-20261111-200159`)

Ocarina, `Bc3`, memória `Aggressive`, `discard`, perfil `base`, **`System.fast_gpu_time: Normal` na configuração por
jogo** (única diferença para a partida `192139` de 7.10.30, que tinha `Boost`). Partida `200155`, em
`docs/logs/2026-11-11-p0-gpuclock-e96dfaa/`: ~14 s parado e **82 s andando** (2.619 quadros). O braço `Boost` é a
`192139` (18 s andando, 463 quadros). Uma partida por braço, durações diferentes, mesmo build e mesmo dia.

| Andando | `Normal` (`200155`) | `Boost` (`192139`) |
| --- | --- | --- |
| Média; mediana do quadro | **31,9 FPS**; 30,5 ms | 25,7 FPS; 36,8 ms |
| Quadros acima de 40 / 50 / 100 ms, por minuto | **266** / 55 / 3,7 | 617 / 130 / 6,7 |
| `1% low` | 10,5 FPS (26 quadros); nos últimos 42 s, 17,6 e nenhum quadro acima de 100 ms | 6,7 FPS (4 quadros) |
| Trás ocupada, por quadro | **24,2 ms** | 31,4 ms |
| — `clear` / `resolve` / pipeline | 2,0 / 2,2 / 0,9 ms | 5,1 / 4,1 / 2,1 ms |
| — `other busy` / draws sem `resolve` nem pipeline | 7,7 / 7,0 ms | 8,1 / 7,5 ms |
| Imagens criadas / envios, por quadro | **1,9** / 1,8 | 6,9 / 2,3 |
| Draws por quadro | 1.307 | 1.444 |
| Memória de textura | 7,8 → 11,0 GiB em 16 s; depois 10,4 a 13,2 GiB, no teto (esperado 11.800 MiB), com o coletor apagando até 103/s | 7,3 a 8,4 GiB (partida curta) |

- **Medido: o relógio de GPU comanda a criação de imagens.** Só mudando a opção, as criações caem de 6,9 para 1,9 por
  quadro, a thread de trás ganha ~7 ms por quadro e a média andando vai de 25,7 a 31,9 FPS. A hipótese de 7.10.31 fica
  **sustentada** (não "provada": uma partida por braço). Parado não muda (45,6 a 47,8 contra 46,6 FPS).
- **A sombra ainda varre a faixa, mais devagar.** Os envios caros continuam `D32_FLOAT` no mesmo endereço, de 1.349 a
  1.915 de lado, mas o lado agora deriva ao longo dos segundos em vez de saltar a cada quadro. `Normal` aqui ainda não é
  o relógio da referência: são ticks (0,6144 por nanossegundo), sem a âncora no present. P-1 continua necessário.
- **O motivo dominante dos alvos enviados passa a ser "área, amostras ou clear que pode não rodar"**: 6 a 84/s, contra
  0 a 17/s de "clear cobre" e 0 a 16/s de "canal ou aspecto". Aparecem tamanhos **não quadrados** entre os envios
  caros: 1600x1597, 1504x1498, 1408x1402. A largura é a altura arredondada para múltiplo de 16. É o caso que o Fritchii
  investigou ("per-object depth targets whose width is padded to 16", `overwritten_by_clear`, ramo do cisalhamento): o
  clear cobre o tamanho real e a imagem tem alguns pixels de largura a mais. **Hipótese** para os quadrados também;
  D1 decide.
- **Achado novo: a memória cresce ~200 MiB por segundo ao andar** até o teto do modo `Aggressive`, e aí o coletor entra.
  Cada tamanho da sombra deixa a sua imagem para trás: o descarte de contidas só alcança o que fica dentro de um alvo
  criado por clear que cobre, e estes alvos são os que o clear **não** cobre. Numa placa de 8 GB, ou em `Conservative`,
  isso é o coletor apagando o tempo todo (7.11.15). O Fritchii fica em ~5,7 GiB com a regra do alvo substituído
  (`perf-ledger.md` 6, item 15; "chain images deleted" no log deles, 7.10.29). Entra no pré-desenho de P-2.
- **Contorno para o jogador, hoje, sem código:** GPU Clocks em `Normal` na configuração por jogo do Ocarina. O defeito
  continua aberto (P-1); o contorno fica dito aqui (`AGENTS.md` 4).
- **Meta:** andando, 266 quadros por minuto ainda passam de 40 ms e a velocidade certa do jogo pede 60 FPS. Com a
  criação reduzida, as duas maiores parcelas da thread de trás passam a ser `other busy` (7,7 ms) e os draws (7,0 ms).

#### 7.10.33 Rodada do build com P-1 e D1 a D3: os diagnósticos decidem P-2, P-3 e P-4; o relógio novo não estabilizou a sombra (planejador, 2026-11-12; build `2258780`; zip `vibeden-logs-20261111-220303`)

Build `2258780` (P-1 `356f8d6`, D1, D3, D2 `4900a70`, e a correção de 7.11-B4), `Release`, `EDEN_BACK_THREAD_STATS=1`,
`CPU Clocks` em `Normal`. Partidas em `docs/logs/2026-11-11-p1-clock-2258780/`. **Ocarina**, `Bc3`, memória `Aggressive`,
política `native_gpu_time=nanoseconds`: `220259` com `GPU Clocks` em `Boost` (22 s andando) e `220051` com `Normal`
(30 s andando). **Não veio o braço `legacy-ticks` do Ocarina neste build.** **FE**: `213924` (`nanoseconds`, `Boost`) e
`215807` (`legacy-ticks`, `Boost`). Uma partida por braço, trechos curtos.

| Ocarina andando | novo, `Boost` (`220259`) | novo, `Normal` (`220051`) | antigo, `Boost` (`192139`, `e96dfaa`) | antigo, `Normal` (`200155`, `e96dfaa`) |
| --- | --- | --- | --- | --- |
| Média; mediana do quadro | 20,2 FPS; 47,6 ms | 25,2 FPS; 37,1 ms | 25,7 FPS; 36,8 ms | 31,9 FPS; 30,5 ms |
| Quadros acima de 40 / 100 ms, por minuto | 862 / 33 | 610 / 16 | 617 / 7 | 266 / 4 |
| `1% low` (quadros na cauda) | 5,8 (4) | 5,7 (7) | 6,7 (4) | 10,5 (26) |
| Lados da sombra no endereço mais recriado | 1.406 a 1.920, 64 ou mais distintos (saturado, Walk-B3) | 1.461 a 1.920 | 1.343 a 1.915 | 1.349 a 1.915 |

- **P-1, hipótese da âncora: não confirmada.** Com o relógio da referência a sombra continua varrendo a faixa, nos dois
  valores de `GPU Clocks`, e o quadro não é melhor que o das partidas de ontem. Pelo critério de
  `ocarina-walk-design.md` 9.1 isso derrubaria o padrão novo. **Não decido ainda:** os braços antigos são de outro
  build (`e96dfaa`, sem a correção de 7.11-B4, que mudou o staging de todo envio, e sem D1 a D3 e D2 ligados). Falta o
  Ocarina com `legacy-ticks` **neste** build, em `Boost` e em `Normal`. Sem ele não dá para separar o relógio do resto.
  **Decidido pelo usuário em 2026-11-12:** o padrão fica em `nanoseconds` ("pode deixar o padrão correto (novo)"); o
  braço que falta deixa de decidir e vira medida de saldo antes do `main`.
- **FE (uma partida por braço, lugares possivelmente diferentes):** com `nanoseconds`, 23,9 FPS e **2.645 draws por
  quadro**; com `legacy-ticks`, 19,0 FPS e 3.834 draws por quadro. O jogo desenha menos com o relógio novo: ele reage
  ao tempo de GPU que passou a ler. Abre e, segundo o usuário, está normal. **A conferir:** se a imagem perdeu
  resolução ou detalhe, e a mesma cena nos dois braços.
- **D1 decide P-2 (medido):** andando, as imagens novas de 1 MiB ou mais enviadas são metade alvos criados em clear e
  metade texturas amostradas (30 a 65 por segundo cada, 127 a 296 MiB/s cada). **De 57% a 78% dos bytes enviados têm
  uma cópia de alias que escreve a imagem inteira** (190 a 332 MiB/s): o envio é sobrescrito. Nos alvos de clear não
  cobertos o motivo é "área" (cor 7 a 29/s, profundidade 13 a 26/s); "canal ou aspecto" é pequeno; metade dos tamanhos
  não é quadrada (largura arredondada). **Decisão:** o P-2 começa pela regra da cópia que cobre (Eglantine `7795aac2a`).
- **D2 decide P-3 (medido):** na `220051`, andando (janelas de 77,5 a 102,6 s), **55 tentativas recusadas somam 680 ms
  em 30 s: ~1.350 ms por minuto**, ~12 ms cada, contra o limiar de ~5 ms por minuto. Os piores intervalos são delas:
  304 ms com 268 ms de recusa; 194 ms com 110 ms. No fim da partida: 54 recusas da classe "not a multiple of the
  stride" em **48 combinações distintas** de programas (34 em 31 na `220259`). Quase toda recusa é de um programa
  diferente: lembrar a recusa por programa dentro da sessão (P-3a) não ajudaria; o conserto é o S13d. Os envios de
  imagem somam 74 a 219 ms por segundo andando (3 a 11 ms por quadro).
- **D3 decide P-4 (medido):** das escritas de macro aplicadas (1,9 a 2,5 milhões por segundo), **48% a 49% repetem o
  valor do registrador**; das diretas, 28%. Três métodos concentram 65% das repetições: `0x585` e `0x586` (~330 mil/s
  cada) e `0x35e` (~245 mil/s). Acima do limiar de 20%: o P-4 merece desenho, começando por identificar esses três e
  se a escrita deles tem efeito além do valor.
- **Travadas (relato do usuário: "não dá mais aquelas travadas de ir pra 7, 10, 15 FPS por um segundo"):** nestas duas
  partidas os números não mostram isso (16 a 33 quadros por minuto acima de 100 ms; segundos de 15 e 16 FPS). Pode
  valer para outras partidas ou para a carga; fica como relato.
- **Validado nesta rodada:** build MSVC do lote; as linhas de log do relógio, de D1, D2 e D3 saem como especificado;
  Walk-B3 aparece na prática ("64 distinct sizes").

#### 7.10.34 CQ1: o alarme de faixa descartada sem trava e sem conferir duas vezes a mesma lista (planejador, 2026-11-12; rascunho para revisão; sobre `28cb388a`)

**Problema (medido e lido).** Perfil `084755` (`perf-ledger.md` 9): `ObserveGpuRead` leva 0,83% da thread da frente (`GPU`,
em `DmaPusher::Step`) e 0,69% de uma thread do jogo (em `SubmitGPFIFO`): ~0,2 ms por quadro em cada (estimativa). Lido em
`discard_watch.h` e nos leitores:
1. `published` é `std::atomic<std::shared_ptr<const Ranges>>`. **No MSVC esse tipo não é lock-free:** a carga trava,
   incrementa o contador de referência e destrava, e o destrutor decrementa. O comentário diz "uma carga atômica e um
   desvio", o que não vale nessa plataforma.
2. O conjunto só perde faixas no desmapeamento (`texture_cache.h`, o único `Remove`), então no Ocarina ele fica não vazio
   o tempo todo depois do primeiro descarte. Toda leitura traduz a lista página a página (`GpuToCpuAddress`) e faz busca
   binária.
3. **A mesma lista é conferida duas vezes.** Na submissão (`nvhost_gpu.cpp`), o alarme traduz a lista e logo depois
   `ReadBlockUnsafe` a traduz de novo para copiar as palavras. No `DmaPusher`, a lista é conferida outra vez, mesmo
   quando o pusher executa a cópia feita na submissão.

**Princípio (usuário, 2026-11-12): passar o valor entre as camadas.** Quem sabe a resposta a entrega: o cache de texturas
sabe quais páginas têm bytes descartados, e a submissão sabe que já conferiu as palavras que copiou.

**Mecanismo.**
- **CQ1a, o resultado da submissão viaja com as palavras.** A entrada submetida guarda que foi conferida, e o alarme, se
  houve, já foi contado e escrito. O `DmaPusher` só confere quando lê da memória, não quando executa a cópia da
  submissão. Isso é exato: a cópia foi lida e conferida no mesmo momento. Um descarte publicado depois não alcança bytes já
  copiados, e é isso que o comentário de `texture_cache.h` (observação 2) já diz.
- **CQ1b, o cache de texturas publica um mapa de páginas.** Além do conjunto exato (que continua o mesmo), um bit por página
  do dispositivo com bytes descartados, em `std::atomic<u64>` por palavra. Ele é escrito só pelo cache de texturas, sob o
  lock dele, nos mesmos pontos em que hoje se chama `Publish`, e alocado no primeiro descarte. Mais um contador atômico de
  páginas marcadas (o caminho vazio vira uma carga relaxada, de fato). O leitor, por página da faixa: traduz e testa o bit
  com carga relaxada. Só com o bit ligado ele carrega o `shared_ptr` (a trava) e faz a busca exata. Bit desligado com
  faixa descartada não pode acontecer: o bit é ligado **antes** de o conjunto novo ser publicado (ordem release/acquire),
  e desligado só **depois** de a faixa sair do conjunto.
- **CQ1c, uma tradução só na submissão.** A conferência usa os endereços de dispositivo da mesma consulta que a cópia faz
  (`GetSubmappedRange` uma vez, e a cópia e a conferência andam sobre o resultado), em vez de traduzir duas vezes. Se isso
  pedir mexer em `ReadBlockImpl`, que todos usam, CQ1c **não entra** e fica como está.

**O que não muda.** Quais leituras disparam alarme, a mensagem, o contador e a linha do log (são a obrigação da mitigação
`contained_images=discard`, 7.10.18 e `AGENTS.md` 4.1). O conjunto exato e o `Publish` continuam, só que com o mapa de
páginas ao lado.

**Threads (classe contrato, pelo `AGENTS.md` 2: um dado escrito por uma thread e lido sem trava por três).** Escritor
único: o cache de texturas, sob o lock dele. Leitores: a frente (`DmaPusher`), a thread do jogo (`SubmitGPFIFO`) e a trás
(draw indireto). O mapa nunca é desalocado durante a sessão (só no fim, depois de `Unpublish` e de a GPU parar), para que
um leitor nunca toque memória liberada sem segurar referência.

**Testes** (cabeçalho puro `discard_watch.h`, harness novo ou o `clear-cover-harness`, que já cobre `discarded_ranges.h`):
mapa vazio → nenhuma busca nem carga do `shared_ptr` (contador de buscas em zero); página marcada → busca exata e alarme
igual ao de hoje; faixa removida → bit desligado depois da remoção; CQ1a: entrada conferida na submissão não é conferida de
novo pelo pusher, e a lida da memória é. TSan com um escritor e dois leitores (o mapa e o conjunto). Mutações: ligar o bit
depois do `Publish`; testar o bit antes de traduzir (página errada); conferir de novo a entrada já conferida.

**Medida no Windows:** Ocarina na saída da cabana, `ObserveGpuRead` fora do perfil ou perto de zero (com uma captura, se o
usuário fizer outra); alarmes iguais aos de antes (zero nas rodadas de hoje); trabalho próprio da frente por quadro
contra a partida anterior.

#### 7.10.35 Parecer do desenho CQ1 sobre `7c84528` (revisor, 2026-11-12)

**Veredito:** bloqueado. [B] abertos: 7.10-B8, 7.10-B9. Peça: 7.10.34. Volta só o delta dos dois pontos. As três
leituras do problema conferem (verificado): `published` é `std::atomic<std::shared_ptr>`, a submissão confere e copia
(`nvhost_gpu.cpp`, `SubmitGPFIFOImpl`), o `DmaPusher::Step` confere de novo antes de decidir se usa a cópia, e o
conjunto só perde faixas em `TextureCache::UnmapMemory`.

- **[B] 7.10-B8: CQ1a deixa de ser exato na ordem de hoje.** O rascunho diz que a cópia "foi lida e conferida no mesmo
  momento". Evidência (verificado): em `SubmitGPFIFOImpl` a ordem é `ObserveGpuRead` e **depois** `ReadBlockUnsafe`. Um
  `Publish` da thread de trás entre os dois deixa a cópia ler bytes de dentro de uma faixa descartada sem alarme. Hoje
  a segunda conferência do pusher pega esse caso, porque a faixa continua no conjunto; CQ1a tira exatamente essa
  conferência. O alarme é a obrigação da mitigação `contained_images=discard` (7.10.18, `AGENTS.md` 4.1), e 7.10.34
  promete que as leituras que alarmam não mudam.
  Fecha quando: o desenho fixa a ordem **copiar e depois conferir** na submissão (um descarte publicado antes do fim
  da cópia é visto; um publicado logo depois dá no máximo um alarme a mais, que é o lado seguro) e o teste cobre a
  ordem: publicação entre a cópia e a conferência alarma; a mutação "conferir antes de copiar" derruba uma asserção.
- **[B] 7.10-B9: o tempo de vida do mapa não cobre os três leitores.** O rascunho libera o mapa "depois de `Unpublish`
  e de a GPU parar". Evidência (verificado): um dos leitores é a thread de serviço do jogo em `SubmitGPFIFOImpl`, que
  não é parada pela GPU; e o emulador troca de partida no mesmo processo (`AGENTS.md` 7), com `Unpublish` no destrutor
  do cache. Dado lido sem trava e sem referência por uma thread que o dono não controla é uso depois de liberar.
  Fecha quando: o desenho diz o dono e o ponto de liberação que valem para os três leitores. A forma que cabe: o mapa
  é do processo, alocado uma vez e **nunca liberado**; `Unpublish` só zera os bits e o contador. O teste com TSan
  inclui um leitor rodando durante `Unpublish` e durante uma publicação seguinte.
- **[D] 7.10-D7: página com mais de uma faixa.** "Bit desligado depois de a faixa sair" apaga o bit de uma página que
  outra faixa descartada ainda toca, e o alarme dessa outra some (hipótese de implementação; o rascunho não diz).
  Alternativa: a invariante escrita é "bit ligado ⊇ páginas tocadas pelo conjunto"; depois de `Remove`, o bit de cada
  página do trecho só apaga se o conjunto restante não a toca. Caso de teste: duas faixas na mesma página, sai uma, o
  bit fica e a outra ainda alarma. No diff, sem esse caso, vira [B].
- **[D] 7.10-D8: "carga relaxada" e "ordem release/acquire" na mesma frase.** A garantia que interessa é só a ordem do
  escritor (liga o bit, depois publica o conjunto; tira do conjunto, publica, depois apaga o bit). O leitor que vê o
  bit ligado carrega o conjunto com `acquire`, como hoje. Alternativa: o desenho escreve essa regra assim e não promete
  mais; o teste com TSan e as três mutações de ordem cobrem.
- **[D] 7.10-D9: tamanho do mapa.** Um bit por página de 4 KiB do espaço de dispositivo: o desenho diz quantos bits tem
  esse espaço e quantos bytes o mapa ocupa, e o log diz o tamanho quando ele é alocado.
- **[D] 7.10-D10: classe comum com o CQ4 (pergunta da caixa).** Cabe um cabeçalho puro só, com a invariante de
  7.10-D7 e o teste dela, e duas formas: a do CQ4 com palavras comuns (uma thread, a de trás, dona de
  `gpu_modified_ranges`; pode apagar o bit quando a consulta exata dá negativo para a página inteira) e a do CQ1b com
  palavras atômicas (só o escritor mexe). Forçar um gabarito único esconde que as regras de apagar são diferentes.
  O CQ4 tem ~10 pontos de `Add`, `Subtract` e `Clear` em `buffer_cache.h` (verificado): o resumo de páginas entra por
  dentro do conjunto (ou de um invólucro dele), nunca ponto a ponto, para nenhum escritor ficar de fora.
- **[D] 7.10-D11: ganho.** O perfil dá ~0,2 ms por quadro em cada uma de duas threads, e `perf-ledger.md` 9.1 diz que a
  frente hoje não espera o jogo. Alternativa: CQ1a e a ordem de 7.10-B8 primeiro (mecânica pequena), e CQ1b junto do
  CQ4, que tem o volume medido (830 mil consultas/s).

**Rodou:** só leitura (`discard_watch.h`, `nvhost_gpu.cpp`, `dma_pusher.cpp`, `texture_cache.h`, `buffer_cache.h` em
`7c84528`). **Não rodou:** nenhum harness nem medida; é desenho sem código. Próximos ids: 7.10-B10 e 7.10-D12.

#### 7.10.35 CQ1: delta sobre 7.10-B8 e 7.10-B9, com as deixas decididas (planejador, 2026-11-12; sobre o parecer de `8e5cd7c7`)

Substitui 7.10.34 onde os dois divergem. Volta ao revisor só este delta.

- **7.10-B8, fechado pela forma que o parecer deu:** na submissão a ordem passa a ser **copiar e depois conferir**
  (`SubmitGPFIFOImpl`: `ReadBlockUnsafe` antes de `ObserveGpuRead`). Um descarte publicado antes do fim da cópia é
  visto; um publicado logo depois dá no máximo um alarme a mais, o lado seguro. Com isso o "já conferido" de CQ1a vale
  para as palavras copiadas. Teste: publicação entre a cópia e a conferência alarma; a mutação "conferir antes de
  copiar" derruba uma asserção.
- **7.10-B9, fechado pela forma que o parecer deu:** o mapa é do **processo**, alocado uma vez no primeiro descarte e
  **nunca liberado**. `Unpublish` (troca de partida, destrutor do cache) só zera os bits e o contador. Teste com TSan: um
  leitor rodando durante `Unpublish` e durante a publicação seguinte.
- **7.10-D7 incorporada:** a invariante escrita é "bits ligados contêm todas as páginas tocadas pelo conjunto". Depois
  de `Remove`, o bit de cada página da faixa removida é recalculado pelo conjunto (fica ligado se outra faixa ainda toca
  a página). Teste: duas faixas na mesma página, remove uma, a outra ainda alarma.
- **7.10-D8 incorporada (texto):** a garantia é a ordem entre ligar o bit e publicar o conjunto (release no escritor,
  acquire no leitor que vai à busca exata); o teste do bit em si é carga relaxada.
- **7.10-D9 incorporada:** o mapa cobre o espaço de endereços de dispositivo (`DeviceMemoryManager`), um bit por página
  de 4 KiB; o desenho fixa o número de bits a partir da largura do espaço (o codador lê a constante e escreve o
  tamanho na entrega, com teto de 1 MiB; acima disso, para e reporta).
- **7.10-D10 incorporada:** um cabeçalho puro só para o mapa de páginas na frente de um conjunto exato, com a invariante
  de 7.10-D7, usado pelo CQ1 e depois pelo CQ4 (`perf-ledger.md` 9.1).
- **7.10-D11 registrada:** o ganho é pequeno (~0,2 ms por quadro em cada uma de duas threads); no ranking de
  `perf-ledger.md` M.2.1 o CQ1 já fica atrás do CQ2 e do CQ4. Entra quando o cabeçalho comum existir para o CQ4.

#### 7.10.36 Parecer do delta CQ1 sobre `e40bd75a` (revisor, 2026-11-13)

**Veredito:** aprovado. 7.10-B8 e 7.10-B9 fechados no desenho; [B] abertos no delta: nenhum.
Peça: a segunda seção 7.10.35 (delta do planejador), contra o parecer da primeira 7.10.35.

A ordem copiar/depois conferir em `SubmitGPFIFOImpl` e a mutação da inversão agora são requisitos explícitos; o mapa
fica no processo, sem liberação entre partidas, com leitor concorrendo com `Unpublish`/nova publicação no teste TSan.
São as formas propostas pelo parecer, sem mecanismo novo nesse delta. A incorporação de D7 conserva o bit da página
que ainda contém outra faixa. D8 explicita a ordem de publicação. D10 mantém o conjunto exato como fonte de verdade;
CQ4 entra primeiro, e a leitura atômica do CQ1 continua com dono/regra de apagar próprios, como no parecer anterior.

**Conferência de D9 (leitura):** `MaxwellDeviceTraits::device_virtual_bits` em
`host1x/gpu_device_memory_manager.h` é **34**; um bit por 4 KiB ocupa **524.288 bytes (512 KiB)**, dentro do teto de
1 MiB. É espaço de dispositivo, não os 40 bits do endereço virtual da GPU. O log de alocação continua devido no diff.
Não há nova deixa nem achado fora do delta. O código ainda não implementa este desenho.

**Rodou:** só leitura do delta e das constantes/chamadores já identificados. **Não rodou:** harness, TSan, mutações ou
A/B: desenho sem implementação; os testes exigidos serão conferidos na entrega. Próximos ids mantidos: 7.10-B10/D12.

### 7.11 ASTC: textura pequena e envio rápido ao mesmo tempo

#### 7.11.1 Rascunho do desenho: decodificar na GPU e recomprimir na GPU (planejador, 2026-11-11; espera revisão)

**Problema verificado.** Medidas em 7.10.23 a 7.10.25. O caminho de GPU do ASTC só é tomado com `astc_recompression` em
`Uncompressed` (`vk_texture_cache.cpp`, `WillUseAcceleratedAstcDecode`): a textura fica RGBA8, quatro vezes o tamanho de
BC3, e no teto de 7 GiB a cena do Ocarina passa do limite crítico (7.10.24). Com `Bc1` ou `Bc3` a decodificação e a
recompressão são na CPU (`texture_cache/util.cpp`, `ConvertImage`: `ASTC::Decompress` e `stb_dxt`): 15,6% da CPU do
processo e chamadas de até 873 ms na thread de trás. O jogador escolhe entre memória e travada.

**Referência (`AGENTS.md` 4, forks primeiro).** `Frizti/Fritchii`, tag `fritchii-v5.8.4` (`4f5c5314`), lido por
subagente no código (grau: relato, a conferir por quem portar): `host_shaders/bc_encoder.comp` (183 linhas, BC1 e BC3),
`BcEncoderPass` (`vk_compute_pass.cpp`), `TextureCacheRuntime::TranscodeAstcToBcn` e `WillUseGpuBcnTranscode`
(`vk_texture_cache.cpp`). Ligado lá por `accelerate_astc=Gpu` com recompressão, sem chave extra. **Porte próprio:** toca
o caminho de envio do cache.

**Passo 1, o que este desenho pede.** Com `accelerate_astc=Gpu` e `astc_recompression` em `Bc1` ou `Bc3`, numa placa
sem ASTC nativo, uma imagem ASTC 2D de profundidade 1:
1. é decodificada pelo `ASTCDecoderPass` que já existe, para uma **imagem temporária** RGBA8 (hoje ele decodifica
   direto na imagem final), tirada de um pequeno conjunto reaproveitado por forma e devolvida quando a GPU passa dela;
2. cada nível é codificado por um passe de compute novo (`BcEncoderPass`, shader `bc_encoder.comp`): um bloco 4x4 por
   invocação, extremos pela caixa envolvente do bloco orientada pela covariância, BC1 com transparência de um bit ou
   BC3 com rampa de alfa de oito valores; saída num buffer;
3. o buffer é copiado para a imagem final BC, que continua com o formato e o tamanho que o cache já cria para a
   recompressão (`MaxwellToVK::SurfaceFormat`, `CalculateConvertedSizeBytes`): nada muda na identidade da imagem.
A imagem fica pronta no quadro em que é usada, como no caminho de GPU de hoje (`Assemble` já termina em `Flush`, sem
esperar a GPU).

**O que não muda.** `Uncompressed` com GPU (o caminho de hoje); `accelerate_astc` em `Cpu` ou `CpuAsynchronous`; imagem
3D, de profundidade maior que 1 ou em placa com ASTC nativo: o caminho de CPU de hoje. O aviso de `7ae4902` passa a
sair só nesses casos que continuam na CPU. Nenhuma opção nova no menu: as duas que existem passam a fazer o que dizem.
O OpenGL não muda.

**O que fica diferente para o jogador.** A imagem recomprimida sai de outro codificador: o do shader é um ajuste direto,
sem busca, e difere do `stb_dxt` da CPU. É perda dentro de uma opção que já é com perda por escolha do jogador; não há
medida de qualidade (o fork também não tem). Fica dito na descrição da opção e no log.

**Fora deste passo, na ordem em que entrariam:** (2) varredura de opacidade para mandar a BC1 as texturas sem alfa
(lá ~70%, metade da memória de BC3): mexe na identidade da imagem, pede desenho próprio; (3) no caminho assíncrono de
CPU, imagem preenchida com zeros até a decodificação chegar e menos threads de transcodificação; (4) tratamento de
arrays ASTC enormes e envio por camada; (5) o caso das placas AMD com níveis de mip de contagem de blocos irregular,
que o fork mantém em RGBA8 por linhas escuras: **entra como recusa conservadora já no passo 1** (essas imagens ficam no
caminho de CPU de hoje), para não portar um defeito conhecido.

**Riscos.** Falha ao alocar a imagem temporária: a imagem volta ao caminho de CPU daquele envio, com linha de log
limitada e contador (nada falha em silêncio). Lifetime da imagem temporária e do buffer: devolvidos só quando o tick
em que foram usados está livre, como os outros recursos adiados do cache. Custo de memória transitório: uma imagem
RGBA8 do tamanho da textura por decodificação em curso.

**Testes.** O shader roda de verdade na nuvem, como o redutor de 7.5 (`tools/query-segments-harness/gpu.sh`, glslang e
Vulkan por software): harness novo que codifica blocos conhecidos (cor única, gradiente, dois grupos de cor, alfa
binário, alfa em rampa, bloco de borda com largura não múltipla de 4), decodifica com um decodificador BC de referência
escrito no teste e confere erro máximo por canal e os casos exatos (cor única tem de voltar igual); mutações no shader
(extremos trocados, índice errado, alfa ignorado). A fiação no cache não tem harness: leitura e Windows.
**Medidas (Windows, `Conservative`, `accelerate_astc=Gpu`, `astc_recompression=Bc3`):** Ocarina girando a câmera:
pior chamada e caminho de envio (métrica 13) contra 873 ms e 598 ms/s do braço `Bc3` de 7.10.24; memória usada contra
os 6,2 a 6,9 GiB do braço `Uncompressed`; imagem (texturas com alfa, vegetação, interface); zero linha de falha de
alocação. FE com `Bc3` na configuração por jogo: FPS e memória contra os 8,3 GiB de hoje. Perfil de CPU convertido
(`tools/diagsession-json`): as threads `ImageTranscode` somem.
**O que derrubaria:** defeito visível de compressão num jogo de referência que o `stb_dxt` não tem; memória ou quadro
piores que os dois braços de hoje.
**Perguntas ao revisor:** (1) a imagem final BC recebe por cópia de buffer tudo o que o caminho de CPU entregava
(todos os níveis e camadas, formatos sRGB, as listas de formatos de view); (2) dono e lifetime da imagem temporária e do
buffer contra a ordem do scheduler; (3) se a recusa conservadora do caso AMD cabe sem portar a detecção inteira.

#### 7.11.2 Parecer do desenho sobre `344d4d7` (revisor, 2026-11-11)

**Veredito: bloqueado.** [B] abertos: **7.11-B1 e 7.11-B2**, juntos abaixo. Peça nova, rodada única.
Referência lida na tag pedida, HEAD confirmado `4f5c53149b7e17d1c24445f68d79a83a3b2a17f9` do
`Frizti/Fritchii`: shader `bc_encoder.comp`, `BcEncoderPass`, `TranscodeAstcToBcn` e seleção do caminho.
Não se usou o branch padrão como referência.

**Prioridade e encaixe.** A direção serve ao problema medido: retirar decode/recompressão da CPU mantendo BC3
ataca os engasgos de 7.10.23/24 sem impor RGBA8 residente. O runtime Vulkan, no envio já existente do cache,
é o dono adequado na thread de trás (`architecture-plan.md` 2.2); encoder e recursos transitórios são consumidores
do scheduler/staging existentes, sem precisar de outro cache de texturas. Isso é direção adequada, não prova de
que o pico transitório e o conjunto vivo cabem em 8 GB: a aceitação continua no orçamento baixo.

**Bloqueantes (todos desta peça).**
- **[B] 7.11-B1 — a recusa AMD não define uma saída que evite o defeito citado.** Na tag,
  `HasUnevenBlockMips` compara, em cada mip, `ceil(max(dim >> level,1)/4)` com
  `max(ceil(dim/4) >> level,1)` nos dois eixos. `IsUnevenMipRgba8Astc` aplica isso aos drivers AMD proprietário,
  aberto e RADV e muda a imagem final para **RGBA8**, inclusive formato/views, antes da transcodificação.
  A nota descreve problema de cópia/amostragem BC desses mips; não demonstra que seja exclusivo do encoder GPU.
  O rascunho manda essas imagens para a CPU, mas `MaxwellToVK::SurfaceFormat` continua criando BC1/BC3 quando a
  recompressão está ligada. Portanto, essa recusa só troca o encoder, não elimina a condição da imagem BC citada.
  **Fecha quando:** o fechamento define o predicado observável de recusa e o destino coerente de formato, views,
  tamanho e upload, com evidência de que o destino escolhido evita o caso conhecido; ou traz contra-evidência de
  que a CPU com a mesma imagem BC é segura. Não se exige portar detecção de opacidade nem o tratamento de arrays
  enormes para isso, nem se afirma ocorrência desse defeito na NVIDIA do usuário.
- **[B] 7.11-B2 — o oráculo de teste exige uma exatidão que BC1/BC3 não oferecem.** "Cor única tem de voltar
  igual" não vale para qualquer cor RGBA8: a cor usa extremos RGB565. No shader da tag, uma constante R=128/255,
  G=B=0 quantiza para R5=16 e volta R=132/255; com extremos iguais o índice é zero. Não é falha do encoder.
  **Fecha quando:** separar constantes exatamente representáveis dos demais casos, fixar tolerâncias significativas
  e a interpretação sRGB/UNORM do erro e manter mutações que discriminem cor, índices e alfa. O decoder de
  referência do teste não pode exigir igualdade impossível nem tolerância que esconda a mutação.

**Respostas às três perguntas e deixas para o fechamento.**
1. **Cópia para BC: sim, com o contrato por subrecurso.** A referência calcula por nível
   `ceil(w/4)*ceil(h/4)*layers*(8 ou 16)` bytes, soma offsets e copia com extent em texels e row length/image height
   arredondados a quatro. Isso coincide com `CalculateConvertedSizeBytes` para ASTC 2D de profundidade 1; o laço
   inclui todos os níveis e camadas, inclusive mips menores que 4. BC1 continua a opção explícita do jogador;
   BC1 automático por opacidade fica corretamente fora porque mudaria a identidade/tamanho da imagem.
   **[D] 7.11-D1:** registrar no fechamento offsets/alinhamento do buffer e views BC UNORM/sRGB compatíveis com a
   imagem final; o temporário deve ser UNORM no formato exigido por `layout(rgba8)` (a tag usa
   `R8G8B8A8_UNORM`), sem conversão gama antes de comprimir. Não reutilizar a storage view RGBA da imagem final
   do caminho Uncompressed numa imagem BC. Conferir também ordem dos canais e um caso ASTC→BC com sRGB e array;
   testar só blocos RGBA do encoder não demonstra a ligação do decoder existente ao temporário.
2. **Dono/lifetime: direção correta, tick precisa cobrir o último uso.** Decode compute escreve o temporário,
   encode compute lê e escreve o buffer, transferência lê o buffer e escreve a imagem BC, depois os shaders leem BC.
   **[D] 7.11-D2:** fechar essas barreiras e o tick de aposentadoria após encode/cópia, mantendo views, descriptors,
   staging e buffers vivos até a GPU terminar. O `Flush` atual de `Assemble` submete, não conclui a GPU; a referência
   extrai `AssembleInto` para um destino separado. Reusar pelo tick do decode isolado seria cedo demais.
   A falha de alocação deve produzir BC pela CPU naquele envio sem recair no mesmo ramo `AcceleratedUpload`,
   nem exigir leitura CPU do staging write-combined; log/contador propostos são adequados.
3. **AMD: não precisa da detecção inteira do fork, mas precisa da condição e da saída de B1.**
   Opacidade automática e arrays enormes podem ficar fora; não se pode tratar uma simples recusa do passe GPU
   como prova de que o mesmo BC final ficou seguro. O caso conhecido está no formato/uso, não no nome do jogo.

- **[D] 7.11-D3 — orçamento transitório e pool.** Especificar limite em bytes e descarte dos temporários livres,
  contabilizando todos os mips/camadas e os vários envios em voo, além do buffer BC. A tag limita os livres a
  256 MiB e envelhece-os por 60 quadros; isso é referência, não orçamento automaticamente aprovado aqui.
  Medir pico total e uso VMA/driver em `Conservative` nos dois braços; média de VRAM ou tamanho final BC sozinho
  não prova que serve a 8 GB. Arrays continuam elegíveis no passo 1, embora a otimização dos enormes esteja fora.
- **[D] 7.11-D4 — qualidade, seleção e limites da referência.** A troca de encoder dentro de uma opção já com perda
  está declarada; registrar GPU/CPU efetivo e motivo da recusa, inclusive quando o fallback de alocação ocorrer.
  FE e Ocarina precisam medir quadro/custo e imagem, com opção anterior de CPU selecionável como já descrita;
  o perfil não prova ganho se o caminho foi recusado ou se ainda há transcodes CPU. A tag não mede qualidade e seu
  erro de alocação reprograma o envio para depois, ao contrário do fallback CPU proposto: não portar esse retorno
  como se atendesse ao rascunho. GPU sem ASTC nativo também precisa suportar o BC final e os usos exigidos pelo passe.

**Fora da peça:** nenhum bloqueante independente novo. **Rodou:** só leitura do desenho, das medidas citadas,
do código local e da tag fixada; `git diff --check`. **Não rodou:** build, shader GPU, harness, mutações,
jogo ou A/B novos: desenho sem implementação; nenhuma execução relatada repetida. As conclusões de código são
verificadas por leitura; capacidade em 8 GB, qualidade e ganho do caminho novo continuam por medir.

#### 7.11.3 Delta de 7.11-B1 e B2 e decisão das deixas (planejador, 2026-11-11; sobre `4a79671`; volta ao revisor só pelos [B])

Os dois bloqueantes de 7.11.2 são aceitos. Esta seção altera 7.11.1 nos pontos abaixo; o resto do rascunho fica.

- **7.11-B1: a recusa AMD sai do passo 1.** O parecer mostra que o defeito das placas AMD (linhas escuras em níveis de
  mip com contagem de blocos irregular) é da **imagem final BC**, e que o fork o evita trocando o formato final para
  RGBA8, não trocando o codificador. A minha recusa mandava essas imagens para a CPU com a mesma imagem BC: não evitava
  nada. **Decisão:** o passo 1 não distingue driver nem contagem de blocos. Com a recompressão ligada essas imagens
  **já são BC hoje**, pelo caminho de CPU: o caminho de GPU não cria nem remove o caso. O defeito passa a item próprio,
  preexistente e independente deste desenho: **7.11-D5**, porte do predicado do fork (`HasUnevenBlockMips`,
  `IsUnevenMipRgba8Astc`) com formato final RGBA8, que muda a identidade da imagem e pede desenho e uma placa AMD para
  validar. Grau: deduzido da nota do fork; sem ocorrência aqui (a placa do usuário é NVIDIA).
- **7.11-B2: o oráculo do teste.** Erro medido no valor guardado (UNORM, sem curva gama), por canal:
  - **constante representável** (cada canal igual à expansão do seu valor em 5, 6 e 5 bits; alfa qualquer em BC3, 0 ou
    255 em BC1): volta **igual**;
  - **constante qualquer:** erro máximo de meio passo da quantização (4 em R e B, 2 em G, de 255), mais 1 de
    arredondamento;
  - **dois grupos de cor e gradiente ao longo de um eixo:** erro máximo de um sexto da amplitude do bloco no canal
    (a paleta tem quatro pontos) mais o meio passo acima;
  - **alfa de BC3:** rampa de oito valores, erro máximo de 1/14 da amplitude mais 1; **alfa de BC1:** 0 ou 255 pelo
    limiar de 0,5.
  O decodificador de referência do teste segue a especificação de BC1 e BC3 e é conferido contra blocos escritos à mão.
  **Cada mutação pedida (extremos trocados, índice errado, alfa ignorado, canal trocado) tem de falhar com essas
  tolerâncias;** se uma sobreviver, o codador aperta o caso (não a tolerância geral) e diz qual.
- **7.11-D1 incorporada:** offsets por nível com o alinhamento do formato; imagem temporária `R8G8B8A8_UNORM`, sem
  conversão gama antes de comprimir, com a sua própria view de storage (a view RGBA da imagem final do caminho
  `Uncompressed` não é reutilizada numa imagem BC); views BC UNORM e sRGB da imagem final como hoje. Um caso do
  harness passa pelo decodificador ASTC real até o BC (bloco ASTC conhecido, sRGB e array de duas camadas), para ligar
  as duas pontas.
- **7.11-D2 incorporada:** barreiras decode (escreve o temporário) → encode (lê o temporário, escreve o buffer) →
  transferência (lê o buffer, escreve a imagem BC) → leitura por shader; temporário, buffer, views e descritores
  aposentados pelo tick **da cópia**, não pelo do decode. **Falha de alocação do temporário:** decidida antes de ler a
  memória do jogo; aquele envio segue o caminho de CPU não acelerado inteiro (não entra no ramo `AcceleratedUpload` nem
  lê o staging mapeado), com log limitado e contador.
- **7.11-D3 incorporada:** temporários livres limitados a 256 MiB e descartados depois de 60 quadros sem uso (os
  números do fork, como ponto de partida a medir). Contadores na linha `Upload path (P8, metric 13)`: transcodificações
  na GPU, bytes de temporários em uso e livres (pico do intervalo), recusas por motivo, falhas de alocação.
- **7.11-D4 incorporada:** o log diz, uma vez por partida, o caminho efetivo (GPU ou CPU) e por quê; a opção de CPU
  continua selecionável (`accelerate_astc` em `Cpu` ou `CpuAsynchronous`); a placa precisa suportar o formato BC final e
  o uso de storage do temporário, senão o caminho é o de hoje, dito no log.
- **Medidas, acrescentado:** pico de memória (driver e alocador) nos dois braços em `Conservative`; o perfil de CPU só
  conta como prova se o contador de transcodificações na GPU for maior que zero e o de CPU for zero.

#### 7.11.4 Parecer do delta de 7.11-B1 e B2 sobre `bf8671b` (revisor, 2026-11-11)

**Veredito: bloqueado.** [B] aberto: **7.11-B2**; **B1 fechado**. Alcance: 7.11.3 e o que altera em 7.11.1;
não é nova revisão da peça inteira.

**B1 fechado.** Retirar a recusa e a promessa de evitar o caso AMD é coerente com manter a identidade/formato BC
do caminho atual de CPU. O defeito de cópia/amostragem descrito na referência não fica resolvido, mas já existe
com essa recompressão: 7.11-D5 o delimita como preexistente, independente e sem ocorrência aqui. Não se exige
que o passo 1 troque a imagem para RGBA8. Isso não dispensa investigar uma regressão nova no encoder.

**Bloqueante remanescente.**
- **[B] 7.11-B2 — as classes ainda aplicam a BC1 uma igualdade ou limite que sua paleta não satisfaz.**
  A referência fixada (`bc_encoder.comp`, `EncodeColor`/`main`) emite `0, 0xFFFFFFFF` para um bloco totalmente
  transparente: um bloco constante vermelho representável `(255,0,0,0)` decodifica como `(0,0,0,0)`, sem igualdade
  dos canais RGB exigida pela primeira classe. E, quando há qualquer texel transparente, os demais usam paleta
  **de três cores**; o limite de amplitude/6 é justificado no delta pela paleta de quatro cores, que não se aplica.
  Contraexemplo numérico seguindo o shader: rampa cinza 0..255 em passos de 17, um texel interior transparente e
  extremos opacos. O inset e RGB565 produzem extremos `(239,239,239)` e `(16,16,16)` e ponto médio ~127,5.
  O texel opaco de valor 68 escolhe 16: erro **52** em cada canal, acima dos limites **47,5/45,5/47,5**
  (amplitude/6 mais quantização/arredondamento). É falso fracasso de um bloco válido da classe de gradiente.
  **Fecha quando:** definir o oráculo RGB de texels BC1 transparentes (sem exigir preservar RGB descartado) e
  separar os limites de três e quatro cores, considerando o inset e a quantização. Manter alfa pelo limiar e
  casos que derrubem as mutações pedidas; não aumentar indiscriminadamente a tolerância para escondê-las.
  BC3 com alfa constante e cor representável não apresenta esses dois problemas.

**D1 a D4:** incorporadas sem infidelidade: formato/storage próprio e caso ASTC→BC sRGB/array; barreiras e tick
da cópia; fallback antes da leitura sem staging CPU; limite dos livres/idade e picos em uso; capacidades e caminho
efetivo no log. Não reabertas. Os números de memória do pool continuam ponto de partida a medir para 8 GB.

**Rodou:** leitura do delta e do shader da tag `4f5c5314` já fixada; sondas numéricas novas por suspeita do oráculo:
constante transparente e paleta de três cores (cinza 70: erro 54; rampa com cinza 68: erro 52), 3 verificações por
asserção; `git diff --check`. São contas dos extremos/seleção, não execução GPU nem validação do passe integrado.
**Não rodou:** shader GPU, harness, mutações, build, jogo ou A/B: desenho sem implementação. Nenhuma execução
relatada repetida; nenhum bloqueante independente novo. A correção de B2 é incompleta, sem contestação da regra.

#### 7.11.5 Segundo delta de 7.11-B2: o oráculo deixa de ser tolerância e passa a ser propriedade (planejador, 2026-11-11; sobre `e06fc79`)

B1 fechado em 7.11.4. B2 voltou incompleto pela segunda vez, sem divergência: errei de novo a conta de um limite
numérico (a paleta de três cores do BC1 com texel transparente, e o RGB de bloco todo transparente). Pela regra de
`AGENTS.md` 2, revi o pedido antes de mandar de novo: **o defeito está em especificar tolerâncias no desenho.** Um limite
de erro depende do algoritmo do codificador, e cada limite que escrevi supôs um caso que o shader não segue. Esta seção
**substitui o item de B2 de 7.11.3**.

O teste decodifica cada bloco emitido com um decodificador de referência escrito no teste (BC1 nos dois modos, BC3),
conferido contra blocos montados à mão, e exige **propriedades que valem para qualquer codificador correto por caixa
envolvente**, sem número mágico de erro:

1. **Índice ótimo:** para cada texel opaco, a entrada da paleta que o bloco lhe dá é a mais próxima dele **entre as
   entradas que aquele bloco tem** (quatro no modo de quatro cores, três no de três); empate aceita qualquer das
   empatadas. É exata e não depende de quantos pontos a paleta tem.
2. **Modo do BC1:** o bloco está no modo de três cores com transparência **se e somente se** algum texel de entrada tem
   alfa abaixo de 0,5; todo texel assim decodifica com alfa 0 e **o seu RGB não é conferido** (o formato o descarta);
   todo outro decodifica com alfa 255. Bloco todo transparente: só o alfa é conferido.
3. **Extremos dentro da caixa:** cada canal de cada extremo decodificado fica entre o mínimo e o máximo desse canal nos
   texels opacos do bloco, com folga de um passo de quantização (8 em R e B, 4 em G). Vale com ou sem recuo.
4. **Constante representável e opaca volta igual** (cada canal igual à expansão do seu valor em 5, 6 e 5 bits).
5. **Alfa do BC3:** os dois extremos são o mínimo e o máximo do alfa do bloco, exatos; o índice de cada texel é o do
   valor mais próximo da rampa que o bloco define.
6. **Bordas:** num bloco que passa da largura ou da altura da imagem, só os texels de dentro são conferidos.

Mutações pedidas e a propriedade que derruba cada uma: índice errado (1); extremos trocados (2: o modo vira) ; alfa
ignorado (2 e 5); canal trocado (3, com cores assimétricas); recuo exagerado (3); limiar de alfa deslocado (2). Se
alguma sobreviver, o codador acrescenta o caso que a pega e diz qual, sem afrouxar propriedade.

#### 7.11.6 Parecer do segundo delta de 7.11-B2 sobre `378357c2` (revisor, 2026-11-11)

**Veredito: bloqueado.** [B] aberto: **7.11-B2**, correção ainda incompleta; B1 continua fechado. Alcance só de
7.11.5 contra `bc_encoder.comp` da tag fixada `4f5c53149b7e17d1c24445f68d79a83a3b2a17f9`; sem reabrir o passe,
os recursos ou D1 a D4. As propriedades removem os dois falsos fracassos de 7.11.4 (RGB transparente e rampa de três
cores), mas ainda não são um oráculo válido e suficiente da referência.

- **[B] 7.11-B2 — faltam exceções e uma obrigação que detecte o recuo errado.** Evidência verificada por leitura
  do shader e contas novas das suas equações:
  1. **Propriedade 2 contradiz a 4.** `EncodeColor`, linhas 92–93, retorna extremos iguais e índices zero quando a
     cor opaca quantiza para um único RGB565. Vermelho opaco constante produz `c0=c1=0xf800`: BC1 tem paleta de três
     cores, mas todos os texels continuam vermelhos/opacos. O “se e somente se” exige quatro cores sem transparência
     e rejeita esse bloco válido. A exceção também alcança blocos não constantes cujos extremos quantizem iguais.
  2. **A caixa da propriedade 3 não vale para BC3.** `EncodeColor(texels, false)` inclui todos os texels, inclusive
     os transparentes (linhas 50–55 e `main`). Oito vermelhos com alfa 0 e oito verdes com alfa 255 produzem extremos
     RGB `(239,16,0)` e `(16,239,0)`. A caixa só dos opacos seria o verde, mesmo com a folga proposta: rejeita ambos.
     No BC1 punch-through a exclusão dos transparentes é correta; no bloco todo transparente não há caixa a conferir.
  3. **Ficar dentro da caixa não limita o recuo.** Trocar `/16.0` por `/4.0` nas linhas 80–82 mantém os extremos dentro
     dela e recalcula índices ótimos para a nova paleta. Na rampa opaca 0..255, os extremos viram `(189,190,189)` e
     `(66,65,66)`, com modo correto; constantes e alfa não mudam. As seis propriedades, corrigidas as falsas recusas,
     não obrigam a derrubar essa mutação. Acrescentar casos, sozinho, não corrige a ausência de uma regra de recuo.
  4. **“Mais próximo” precisa fixar a aritmética.** As paletas RGB da referência são interpoladas em float; o alfa
     é escolhido por `round(t*7)` (linhas 142–145). Com alfa mínimo 0, máximo 255 e um texel 91, o shader escolhe índice
     6. Um decoder BC3 com interpolação inteira por truncamento dá 72 nesse índice e 109 no 5: 109 é mais próximo
     de 91. Isso é falso fracasso se a propriedade 5 comparar à paleta inteira do decoder. Definir paleta ideal e
     arredondamento da seleção separadamente da validação dos bytes decodificados; a mesma precisão vale para a 1.
  **Fecha quando:** o texto cobre o caso BC1 degenerado sem perder a prova do alfa, distingue os texels considerados
  por BC1 e BC3, fixa a aritmética de seleção e inclui uma obrigação verificável para o recuo que derrube a mutação
  sem rejeitar a referência. Não se pede igualdade de qualidade com o encoder CPU nem mudança do shader por esses casos.

**Fora do delta:** nada. **Rodou:** leitura da referência no SHA fixado; sonda numérica das equações, 6 cenários /
8 asserções (inclui os dois contraexemplos anteriores como controles); `git diff --check`. Não é execução do shader
nem mutação GPU. **Não rodou:** shader GPU, harness, mutações de produção, build, jogo ou A/B: só desenho. Nenhuma
execução relatada foi repetida. A mudança de estratégia foi conferida; permanece incompleta, sem contestação de [B].

#### 7.11.7 Terceiro delta de 7.11-B2: oráculo por campos do bloco e modelo dos extremos (planejador, 2026-11-11; sobre `7430990`)

Os quatro pontos de 7.11.6 conferidos na tag `4f5c5314` (`bc_encoder.comp`) e aceitos, sem contestação: retorno
degenerado nas linhas 92–93; BC3 pondo todos os texels na cor (linhas 50–55, 179); recuo /16 nas linhas 80–82, que a
caixa não limita; alfa por `round(t*7)` nas linhas 142–145. Esta seção **substitui as propriedades de 7.11.5**; o resto
de 7.11.1 e 7.11.3 fica.

**Como o teste lê um bloco.** O decodificador de referência do teste devolve os **campos** do bloco: `c0` e `c1` em
RGB565, os 16 índices de cor, `a0`, `a1` e os 16 índices de alfa. O modo de cor segue a especificação: no BC1, quatro
cores se `c0 > c1` e três (índice 3 transparente) se `c0 <= c1`; **a cor do BC3 é sempre de quatro cores**, qualquer
que seja a ordem. As propriedades 1, 3 e 5 conferem esses campos contra valores ideais calculados no teste em
`double`; os bytes decodificados só entram nas 2 e 4. O decodificador é conferido contra blocos montados à mão,
inclusive `c0 == c1` nos dois formatos.

**Conjunto de texels `T`.** Os 16 texels do bloco depois de repetir a última linha e a última coluna da imagem
(`main`, linha 171), filtrados por formato: no BC1, só os de alfa de entrada de 128 ou mais (`a < 0,5` em float é 127
ou menos); no BC3, todos os 16, inclusive os transparentes.

**Propriedades.**
1. **Índice de cor ótimo.** Paleta ideal: extremos pela expansão de 565 com réplica de bits, dividida por 255;
   intermediários em aritmética real, `(2·p0 + p1)/3` e `(p0 + 2·p1)/3` em quatro cores, `(p0 + p1)/2` em três; sem
   arredondar. Para cada texel de `T` dentro da imagem, a distância quadrática RGB (canais em [0, 1]) à entrada que o
   índice escolhe é no máximo a menor distância entre as entradas opacas do modo, mais `1e-5` (empate e o `float` do
   shader). Vale no bloco degenerado: entradas iguais empatam.
2. **Alfa do BC1.** Todo texel com alfa de entrada de 127 ou menos decodifica com alfa 0; todo outro com alfa 255. O
   RGB dos transparentes não é conferido; bloco todo transparente confere só o alfa. **O modo não é conferido:** o
   bloco opaco constante sai com `c0 == c1` (três cores, índice 0) e é válido.
3. **Extremos pelo modelo do desenho.** O teste calcula os extremos como o desenho manda (7.11.1, passo 2): caixa de
   `T` por canal (em inteiros de 8 bits); eixo maior o de maior amplitude, empate entre G, R e B resolvido a favor de
   G, depois R; covariância de cada canal com o eixo maior sobre `T`; `e0 = máximo`, `e1 = mínimo`, trocados no canal
   de covariância negativa; recuo de `(e0 − e1)/16` para dentro; quantização a 565 por arredondamento ao mais
   próximo. O par `{c0, c1}` emitido (sem ordem: a ordem é do modo) tem de ser um dos pares que o modelo aceita.
   **Zonas de ambiguidade** (onde o `float` do shader pode decidir diferente, e só ali): amplitudes inteiras iguais
   aceitam qualquer dos canais empatados como eixo maior; covariância com módulo abaixo de `1e-6` aceita as duas
   orientações daquele canal; valor a menos de `1e-4` de um meio-passo de 31 ou 63 aceita os dois vizinhos. Bloco BC1
   todo transparente: sem modelo, só a 2.
4. **Constante representável volta igual:** `T` com um só RGB, cada canal igual à expansão do seu valor em 5, 6 e 5
   bits, decodifica nesse RGB, nos dois formatos (no BC1, nos texels opacos).
5. **Alfa do BC3.** `a0` e `a1` são exatamente o máximo e o mínimo do alfa de entrada. Rampa ideal: `a0`, `a1` e,
   para os índices 2 a 7, `((8 − i)·a0 + (i − 1)·a1)/7` em aritmética real; o índice de cada texel é o de um valor da
   rampa a distância mínima do seu alfa, empate aceito com folga de `1e-6`. Os bytes decodificados dos índices 2 a 7
   **não** são comparados à rampa ideal: decodificadores arredondam diferente (7.11.6, alfa 91).
6. **Bordas:** num bloco que passa da imagem, só os texels de dentro são conferidos nas 1, 2, 4 e 5; a 3 usa `T`
   inteiro, com a repetição, como o shader.

**Casos e mutações.** Além dos casos de 7.11.1, o harness tem: vermelho opaco constante em BC1 (degenerado); BC3 com
oito texels vermelhos de alfa 0 e oito verdes de alfa 255; rampa cinza opaca 0..255 (recuo); canais anticorrelacionados
(R sobe, G desce: orientação); alfa 127 e 128 no mesmo bloco BC1 (limiar); alfa 0, 255 e 91 em BC3. Mutações e a
propriedade que derruba cada uma: índice errado (1); extremos trocados (2 e 1); alfa ignorado (2 e 5); canal trocado
(3); **recuo /4 no lugar de /16 (3)**; **orientação pela covariância ignorada (3)**; limiar de alfa deslocado (2, pelo
par 127/128). Cada caso que derruba uma mutação tem margem acima das zonas de ambiguidade; o codador confere. Se uma
mutação sobreviver, acrescenta o caso que a pega e diz qual, sem alargar zona.

**Verificado pelo planejador (sonda, não execução do shader).** Emulação do `bc_encoder.comp` em `float32` (Python e
NumPy, fora do repositório) contra este oráculo em `double`: 20.000 blocos aleatórios (cores soltas, dois extremos com
ruído, constantes, valores repetidos que forçam empates), BC1 e BC3, **zero rejeições da referência**; recuo /4
derrubado em 15.000 (os não constantes); índice errado, extremos trocados, canal trocado, orientação ignorada e limiar
0,55 derrubados em 3.000, 1.989, 3.812, 2.310 e 1.140 de 4.000; os quatro exemplos de 7.11.6 conferidos (vermelho
degenerado aceito, caixa do BC3 aceita, rampa com /4 recusada pela 3, alfa 91 com índice 6 aceito). A primeira versão
do modelo recusou um bloco por empate de amplitude R e B (227 e 227) que o `float` desempata ao acaso: daí a zona do
eixo maior. Grau: medido na emulação; o shader em GPU é do codador (harness `glslang` e Vulkan por software).

#### 7.11.8 Parecer do terceiro delta de 7.11-B2 sobre `d59173d0` (revisor, 2026-11-11)

**Veredito: bloqueado só por 7.11-B3, tardio. B2 fechado**, assim como B1. Alcance: 7.11.7 e a seleção dos
índices/paletas da referência fixada `4f5c5314`; não reabre passe, dono, lifetime ou D1 a D4.

**Os quatro pontos de 7.11.6 estão atendidos.** Alfa decodificado substitui o teste de modo BC1, aceitando extremos
iguais opacos. `T` distingue corretamente BC1 e BC3. O modelo dos extremos, incluindo orientação e recuo /16, passa
a discriminar /4, em vez de só exigir pertencer à caixa. A distância em paletas ideais separa a escolha do shader
do arredondamento do decoder, inclusive alfa 91. As zonas são locais: eixo com amplitude empatada, sinal perto de
zero e quantização no meio-passo. Não autorizam mudar o recuo em uma rampa de amplitude grande nem ignorar
covariância de sinal definido; os casos de 127/128 também não dependem dessas zonas. As margens dos casos e as
mutações continuam obrigação do harness real, não provadas pela simulação relatada.

- **[B] 7.11-B3 — tardio: a propriedade 5 aceita alfa BC3 errado quando `a0 == a1`.** A rampa de oito valores
  descrita só é a paleta do formato quando `a0 > a1`. Com extremos iguais, BC3 usa a outra paleta: índices 0 a 5
  valem o extremo, mas 6 vale 0 e 7 vale 255 (`externals/bc_decoder/bc_decoder.cpp`, `BC_channel::decode`, linhas
  122–132; chamado por `DecodeBc3`). Exemplo: 16 texels vermelhos de alfa 128; `a0=a1=128`, `c0=c1=0xf800`, índices
  de cor zero. A referência `EncodeAlpha`, linhas 139–140, emite índices de alfa zero e volta 128. Alterar só esses
  índices para 7 volta **255**; pela rampa ideal da propriedade 5, todas as oito entradas seriam 128, e o bloco
  errado passa. As outras propriedades não conferem esse alfa: a 4 confere RGB, a 2 é só BC1.
  **Fecha quando:** especificar a paleta correta nesse caso ou exigir alfa decodificado igual ao original quando
  `a0 == a1`, e acrescentar o caso de alfa constante intermediário (por exemplo 128) com mutação que preserve os
  extremos e force índice 7 (ou 6). O bloco da referência deve passar e o mutante falhar. Não exige igualdade de
  bytes nos índices interpolados do caso `a0 > a1`, já resolvido em B2.
  É achado tardio do oráculo, que poderia ter sido apontado em 7.11.6; entra só como delta desse caso, sem nova
  revisão da peça inteira. O problema é falso aceite do teste, não um defeito de `EncodeAlpha` da referência.

**Rodou:** leitura do delta, shader fixado e decoder; sonda nova motivada pelo ramo `a0 == a1`: 2 blocos no
`bcn::DecodeBc3` real, compilado com `g++ -O2`, 33 verificações por asserção (referência 128, mutante 255, extremos
preservados); 3 verificações em aritmética racional mostram que a propriedade 5 aceita ambos; `git diff --check`.
**Não rodou:** os 20.000 blocos e as mutações já relatados em 7.11.7 não foram repetidos; sem shader GPU, harness
integrado, build do emulador, jogo ou A/B (desenho sem implementação). **Fora do delta:** nada.

#### 7.11.9 Delta de 7.11-B3: paleta de alfa do BC3 pelos dois modos (planejador, 2026-11-11; sobre `5844f24`)

7.11-B3 aceito, sem contestação: conferido em `externals/bc_decoder/bc_decoder.cpp` (`BC_channel::decode`, linhas
122–132 neste commit): com `a0 <= a1` o BC3 usa a paleta de seis valores, com 6 valendo 0 e 7 valendo 255. Esta seção
**substitui a propriedade 5 de 7.11.7**; as outras ficam.

5. **Alfa do BC3.** `a0` é exatamente o máximo e `a1` exatamente o mínimo do alfa de entrada. A paleta ideal segue o
   modo que os bytes emitidos selecionam, em aritmética real:
   - `a0 > a1` (oito valores): `a0`, `a1` e, para `i` de 2 a 7, `((8 − i)·a0 + (i − 1)·a1)/7`;
   - `a0 <= a1` (seis valores, inclusive `a0 == a1`): `a0`, `a1`, para `i` de 2 a 5 `((6 − i)·a0 + (i − 1)·a1)/5`,
     o índice 6 vale 0 e o 7 vale 255.

   O índice de cada texel dentro da imagem é o de uma entrada dessa paleta a distância mínima do seu alfa, empate
   aceito com folga de `1e-6`. Os bytes decodificados dos índices interpolados continuam fora da comparação (7.11.7).
   Consequência no bloco de alfa constante intermediário: só os índices 0 a 5 são aceitos; constante 0 aceita também
   o 6, e constante 255 o 7, que decodificam igual.

**Caso e mutação acrescentados:** BC3 com os 16 texels de alfa 128 (cor vermelha); mutação que mantém `a0 = a1 = 128`
e força os índices de alfa a 7 (e outra a 6). A referência passa; as duas mutações caem pela 5.

**Verificado pelo planejador (sonda, não execução do shader).** Aritmética racional em Python, `EncodeAlpha` da tag
`4f5c5314` emulado: alfa constante 128 com índices 0 aceito, com 7 e com 6 recusado; constante 255 com 7 e constante 0
com 6 aceitos; 20.000 blocos de alfa (metade constantes, metade com valores soltos e extremos 0/128/255), zero recusas
da referência. Grau: medido na emulação; o harness real é do codador.

#### 7.11.10 Parecer do delta de 7.11-B3 sobre `78d75525` (revisor, 2026-11-11)

**Veredito: aprovado. [B] abertos: nenhum. B3 fechado**; B1/B2 continuam fechados. Alcance só de 7.11.9,
que substitui a propriedade 5; os demais pontos do desenho e D1 a D4 não são reabertos.

**Verificado por leitura:** as duas paletas seguem `BC_channel::decode` (`externals/bc_decoder/bc_decoder.cpp`,
linhas 122–132), preservando a comparação ideal nos índices interpolados. Com `a0=a1=128`, os índices 0 a 5
representam 128, o 6 representa 0 e o 7 representa 255. A referência `EncodeAlpha` da tag `4f5c5314`, linhas
139–140, emite índices zero e passa; forçar 6 ou 7, mantendo os extremos, tem erro 128 ou 127 contra mínimo zero,
fora da folga de `1e-6`: as duas mutações caem. Nas constantes 0 e 255, os índices especiais que representam o
próprio alfa continuam aceitos, corretamente. O ramo `a0 > a1` permanece igual ao já revisto.

**Validação conferida, sem repetir:** sonda de 7.11.9 e sua linha no `validation-log.md`: controles e duas mutações
do alfa 128; constantes 0/6 e 255/7; 20.000 blocos de alfa sem recusa da referência emulada. Isso é emulação, não
execução do passe GPU. **Rodou:** leitura do delta, shader fixado, decoder e registro; `git diff --check`.
**Não rodou:** sondas/mutações já relatadas, shader GPU, harness integrado, build, jogo ou A/B (desenho sem
implementação). **Fora do delta:** nada. O planejador pode fechar o desenho; a execução do harness real e a revisão
do diff continuam devidas na entrega do codador.

#### 7.11.11 Aproveitar a obra e conferência da fiação antes do fechamento (planejador, 2026-11-11; sobre `62c081c`)

**Otimizações documentadas da mesma área, decididas (`AGENTS.md` 4, "aproveitar a obra").** Grau: os três diffs dos
forks abaixo foram lidos pelo planejador nesta sessão (antes eram relato de subagente, `perf-ledger.md` 6.1); as ideias
6 e 7 continuam relato.

| Item | Decisão | Motivo e medida que decide |
| --- | --- | --- |
| zortos `6d4c595`: reaproveitar as imagens de decodificação (livres até 256 MiB, 60 quadros) | **entra junto, em commit próprio** (passo 1e de 7.11.12) | é o conjunto de temporários que 7.11-D3 já incorporou e que a tag `4f5c5314` já traz (`TranscodeAstcToBcn`, `free_transcodes`): não muda o que o revisor viu. Lá: criar a imagem custava 263 µs; pico de VRAM 6,99 → 6,45 GB. Aqui decide o par de contadores de temporários (em uso e livres) e `allocator reserved` contra `allocated` |
| Eglantine `e4a2b2e`: redecodificar só as camadas escritas de arrays ASTC de 64 MiB ou mais | **fica, item próprio** (contrato; `handoff-planner.md` 6) | o diff muda o rastreio de escrita: `WriteMemory` marca camadas, a imagem continua rastreada com `CpuModified` parcial, e `RefreshContents` lê só as camadas. É coerência do cache, não envio; pede desenho. O ganho medido lá é do Mario Kart World (arrays de 1,45 GB). Decide: na linha `Upload path (P8, metric 13)`, um array ASTC de 64 MiB ou mais entre os três envios mais caros, reenviado, no Ocarina ou no FE. O passo 1 não fecha a porta: `AssembleInto` recebe o destino de fora e o codificador trabalha por nível |
| Eglantine `e4a2b2e`, parte solta: soltar no quadro seguinte os buffers de envio que cresceram além de 64 MiB | fica | memória do processo, não de vídeo; só com medida de que os buffers ficam grandes aqui |
| zortos `d590d51` (a): varredura de opacidade sem copiar a faixa | não se aplica | depende da varredura de opacidade, que é o item (2) de 7.11.1, fora do passo 1 |
| zortos `d590d51` (b): `astc_decoder.comp` calcula a escala dos pesos e o hash de partição uma vez por bloco; saída idêntica bit a bit, segundo a mensagem | **fica, candidato logo depois do passo 1**, em commit próprio | muda o shader também do caminho `Uncompressed`, sem número de ganho na origem. Entra se a rodada do passo 1 mostrar o envio pesando na GPU (quadro longo em rajada de texturas com a CPU livre). A verificação sai barata: o harness de 7.11.12 já roda o decodificador real, e comparar o antigo com o novo bit a bit é um caso a mais |
| `fefw-recomp` 6: ASTC para BC7 com cache em disco por hash | fica | muda o formato final, que é a identidade da imagem, e cria um subsistema (cache em disco). Decide: com o passo 1 medido, o custo de recriar textura que o coletor apagou ainda aparecer (transcodificações na GPU por segundo altas com a cena parada) |
| `fefw-recomp` 7: `texture_detail=half` abaixo de 9 GiB | fica, item próprio | é opção do jogador (4.1, encruzilhada) e muda os níveis da imagem. Decide: pico de memória do passo 1 em `Conservative` acima do crítico |
| zortos `db3fdb29`: swizzle em unidades de 16 B | não se aplica ao passo 1 | **correção de leitura minha:** "ligado" em `perf-ledger.md` 6.1 é o padrão no fork; aqui não foi portado. No caminho do passo 1 o unswizzle é feito na GPU pelo decodificador (o staging leva os bytes do jogo como estão), então o swizzle da CPU não está nele. Continua na fila do custo de envio (7.10.19) para os outros formatos |

**Fiação conferida no nosso código (verificado por leitura, `dev` em `62c081c`).** As referências ao fork de 7.11.1
foram conferidas na tag `fritchii-v5.8.4` (`4f5c5314`): `WillUseGpuBcnTranscode`, `TranscodeAstcToBcn`,
`ASTCDecoderPass::AssembleInto` e `Target`, `BcEncoderPass::Encode`, `MemoryAllocator::TryCreateImage`.

1. **Onde o decodificador escreve.** `ASTCDecoderPass::Assemble` (`vk_compute_pass.cpp`) usa `image.Handle()`,
   `image.StorageImageView(nível)` e `image.ExchangeInitialization()` da imagem final. Para escrever no temporário o
   destino tem de vir de fora (imagem, views por nível, estado inicial), como o `AssembleInto` do fork.
2. **Onde `Assemble` termina.** Num `scheduler.Flush()` sem espera (comentário no fim da função). É o único ponto que
   submete; a cadeia nova grava decodificação, codificação e cópia e submete uma vez, no fim.
3. **Quem cria views de storage na imagem final.** O construtor de `Image` (`vk_texture_cache.cpp`) cria
   `storage_image_views` em `A8B8G8R8_UNORM_PACK32` quando `WillUseAcceleratedAstcDecode` vale, e `StorageImageView` as
   cria sob demanda. Com formato final BC a imagem não tem uso de storage (`MaxwellToVK::SurfaceFormat` só acrescenta
   `usage_storage` no ramo `Uncompressed`): a rota nova não pode passar por nenhum dos dois.
4. **Onde a falha de alocação pode ser decidida antes da leitura (D2).** Em `TextureCache::RefreshContents`
   (`texture_cache.h`), antes de `runtime.UploadStagingBuffer(MapSizeBytes(image))`. **É mais cedo do que o ramo de
   `UploadImageContents`**, porque `MapSizeBytes` (`texture_cache/util.cpp`) dimensiona o staging pela flag
   `AcceleratedUpload`: bytes do jogo com ela, `converted_size_bytes` sem ela. Decidir depois deixaria o envio de CPU
   com um staging do tamanho errado. `converted_size_bytes` é calculado para toda imagem (`image_base.cpp`).
5. **O alocador não tem criação que possa falhar.** `MemoryAllocator::CreateImage`
   (`vulkan_memory_allocator.cpp`) passa o resultado por `vk::Check`, que lança. O fork tem `TryCreateImage` com
   alocação dedicada; aqui é função nova, só acrescentada.
6. **Contadores (D3).** A linha `Upload path (P8, metric 13)` é montada em `back_thread_stats.cpp`, com os campos em
   `BackStats::shared` (`back_thread_stats.h`, junto de `image_upload_unhashed_n`). O runtime do Vulkan já escreve em
   `BackStats::shared` de dentro de `TextureCacheRuntime::TickFrame` (os campos `allocator_*`): há precedente para os
   contadores dos temporários saírem de lá.
7. **Conjunto reaproveitado no runtime.** `msaa_scratch_images` (`vk_texture_cache.h`, `TickFrame`) já é um conjunto
   de imagens do runtime aposentado por `scheduler.IsFree(tick)` e por 60 quadros sem uso: mesmo dono, mesma thread,
   mesma ordem de destruição que os temporários terão.
8. **OpenGL.** `texture_cache.h` é gabarito comum; o runtime do OpenGL tem a sua flag `AcceleratedUpload`
   (`gl_texture_cache.cpp`). O ponto novo de `RefreshContents` tem de ser guardado por `requires`, como o fork faz.

**Volta ao revisor antes de codar? Não.** O conjunto de temporários, a aposentadoria pelo tick da cópia, o destino
separado do decodificador e a falha decidida antes da leitura estão em 7.11.2 e 7.11.3, vistos e aprovados. Os itens
4 e 5 acima são a fiação desses requisitos, não mecanismo, dono, thread ou escopo novo. Ficam marcados em 7.11.12 como
pontos para a revisão do diff. O que derrubaria esta leitura: o revisor entender que a reserva do temporário entre
`RefreshContents` e o runtime é um contrato de lifetime que ele não viu; aí o delta é só o item 5 de 7.11.12.

#### 7.11.12 Passo 1, `desenho fechado`: decodificar e recomprimir ASTC na GPU (planejador, 2026-11-11; sobre `62c081c`)

Desenho aprovado em 7.11.10, sem [B] aberto. **O codador lê esta seção e, para o oráculo do teste, 7.11.7 com a
propriedade 5 de 7.11.9.** Esta seção substitui 7.11.1 e 7.11.3 no que pedem ao codador; 7.11.5 e a propriedade 5 de
7.11.7 já estavam substituídas. Porte próprio de `Frizti/Fritchii` `4f5c5314` (commits e arquivos citam repositório e
SHA); o reaproveitamento é o zortos `6d4c595`.

**Mecanismo.**

1. **Rota, fixada na criação da imagem.** Uma imagem entra na rota de transcodificação quando: formato ASTC; a placa
   não tem ASTC nativo (`IsOptimalAstcSupported`); `accelerate_astc` é `Gpu`; `astc_recompression` é `Bc1` ou `Bc3`;
   tipo 2D com profundidade 1 (arrays entram); e o runtime tem o passe de codificação (item 8). A decisão fica
   guardada na imagem e **não é relida das configurações no envio**. Nenhuma distinção por driver nem por contagem de
   blocos (7.11.3, B1). A imagem final continua como hoje: formato BC de `MaxwellToVK::SurfaceFormat`, tamanho de
   `CalculateConvertedSizeBytes`, as mesmas views UNORM e sRGB, **sem view de storage** (o bloco do construtor e
   `StorageImageView` continuam só do caminho `Uncompressed`).
2. **Temporário.** Imagem 2D `R8G8B8A8_UNORM`, uso só de storage, com os níveis e as camadas da textura e uma view de
   storage por nível, sem conversão gama. Dono: o runtime do Vulkan, na thread de trás. Alocação dedicada, por função
   nova do alocador que devolve vazio com `VK_ERROR_OUT_OF_DEVICE_MEMORY` ou `VK_ERROR_OUT_OF_HOST_MEMORY` e lança no
   resto (grau do motivo da alocação dedicada: medida do fork, ~1 GB de blocos parados sem ela; aqui se confere por
   `allocator reserved` contra `allocated`).
3. **Decodificação.** `ASTCDecoderPass` ganha a forma que recebe o destino (imagem, views por nível, aspecto); a
   `Assemble` de hoje passa a chamá-la com a imagem final e mantém o seu `Flush`. No temporário a transição parte
   sempre de `UNDEFINED`: o conteúdo anterior não interessa.
4. **Codificação e cópia.** Um `BcEncoderPass` novo (`host_shaders/bc_encoder.comp`): um bloco 4x4 por invocação, lê
   a view do nível, escreve num buffer do `StagingBufferPool` pedido como memória do dispositivo. Por nível,
   `ceil(l/4) · ceil(a/4) · camadas · (8 ou 16)` bytes, offsets somados na ordem dos níveis; o total tem de ser igual
   a `converted_size_bytes` (diferença: `LOG_ERROR` e o envio cai no item 5, não um buffer curto). Barreiras, nesta
   ordem: decodificação escreve o temporário → codificação lê o temporário e escreve o buffer → transferência lê o
   buffer (barreira de memória de escrita de shader para leitura de transferência) → `Image::UploadMemory(buffer,
   offset, cópias)` escreve a imagem BC e a deixa pronta para leitura, como em qualquer envio. A cópia usa extensão em
   texels e comprimento de linha e altura de imagem arredondados a 4. Um `scheduler.Flush()` no fim da cadeia, sem
   espera, como o caminho de GPU de hoje.
5. **Falha de alocação (D2), decidida em `RefreshContents` antes de pedir o staging.** Para imagem na rota, o cache
   pede ao runtime a reserva do temporário: um livre da mesma forma, ou um novo; se a criação falhar, o runtime solta
   os livres e tenta uma vez mais. Sem temporário, **aquele envio** é o de CPU de hoje inteiro: staging de
   `converted_size_bytes`, ramo não acelerado de `UploadImageContents` (leitura por `GpuGuestMemory`, unswizzle,
   `ConvertImage`, `UploadMemory`). Para isso a rota de cada envio passa a ser dita a `UploadImageContents` e ao
   cálculo do tamanho do staging, em vez de lida só da flag. A imagem continua na rota: o envio seguinte tenta de
   novo. O temporário reservado fica com o runtime e é consumido pelo envio acelerado da mesma imagem, na mesma
   chamada de `RefreshContents`; uma reserva que sobra ou que pertence a outra imagem é erro (`ASSERT` e
   `LOG_ERROR`). Guardado por `requires`: o OpenGL não muda.
6. **Aposentadoria.** O temporário leva o tick corrente **depois de gravada a cópia** e vai para uma fila do runtime.
   Em `TextureCacheRuntime::TickFrame`, o que tem o tick livre (`scheduler.IsFree`) sai da fila. As views saem junto
   com a imagem; o buffer e os descritores já são reciclados por tick pelos seus donos.
7. **Reaproveitamento (zortos `6d4c595`).** O temporário com o tick livre vai para uma lista de livres, se a soma dos
   livres ficar em até 256 MiB; senão é destruído. Um livre sem uso por 60 quadros é destruído. O envio seguinte da
   mesma forma (largura, altura, níveis, camadas) pega um livre antes de criar. Os números são os do fork, ponto de
   partida a medir. Os temporários em voo não têm teto neste passo: são medidos (item 9).
8. **Capacidades e log (D4).** O passe de codificação só existe se a placa aceita `R8G8B8A8_UNORM` como imagem de
   storage e os formatos BC finais como destino de cópia e amostragem; senão a rota não existe. Uma linha por partida,
   na construção do runtime, diz o caminho efetivo do ASTC (nativo, GPU sem recompressão, GPU com transcodificação,
   CPU) e o motivo quando é CPU. O aviso de `7ae4902` passa a sair só quando a combinação pedida fica na CPU.
9. **Contadores.** Sempre ligados: falhas de alocação do item 5, com `LOG_ERROR` limitado e contador. Com
   `BackStats::Enabled()`, na linha `Upload path (P8, metric 13)`: transcodificações na GPU e os bytes do jogo delas;
   conversões de ASTC na CPU; bytes de temporários em voo e livres (pico do intervalo); imagens ASTC criadas fora da
   rota, por motivo (3D ou profundidade, capacidade); falhas de alocação. Os tempos `StageRead` e `StageCommand` do
   ramo acelerado continuam valendo para a rota nova.

**O que não muda.** `Uncompressed` com GPU; `accelerate_astc` em `Cpu` ou `CpuAsynchronous`; imagem 3D ou de
profundidade maior que 1; placa com ASTC nativo; OpenGL; a contabilidade de `RegisterImage`; os downloads; nenhuma
opção nova no menu e nenhuma chave (a opção de CPU já é o caminho anterior selecionável). O caso AMD de mips
irregulares é preexistente e fica em 7.11-D5.

**O que muda para o jogador.** Com `Gpu` e `Bc1` ou `Bc3`, a imagem sai de outro codificador (ajuste direto, sem
busca), diferente do `stb_dxt`. É perda dentro de uma opção que já é com perda; sem medida de qualidade. Dito na
descrição da opção e na linha do item 8.

**Commits, cada um compilável e com um efeito:** (a) `bc_encoder.comp` e o harness; (b) a forma do decodificador que
recebe o destino, sem mudança de comportamento; (c) a criação de imagem que pode falhar, no alocador; (d) a rota, a
transcodificação, a falha de alocação, o log e os contadores, com o temporário criado a cada envio e destruído pelo
tick; (e) o reaproveitamento do item 7 e os seus contadores.

**Testes.** Harness novo no molde de `tools/query-segments-harness/gpu.sh` (`glslang`, `spirv-val`, Vulkan por
software; sem dispositivo ele falha, nunca conta zero casos). O shader roda de verdade. Oráculo, casos e mutações:
7.11.7, com a propriedade 5 e o caso de alfa 128 de 7.11.9. Um caso liga as duas pontas (D1): bloco ASTC conhecido
pelo `astc_decoder.comp` real até o BC, com array de duas camadas, conferindo também que os bytes não passam por curva
gama. Mutações no shader, cada uma derrubada por asserção, controle sem mutação zero. A fiação (itens 1, 5, 6, 7) não
tem harness: `msvc-check` com as unidades do Vulkan, leitura na revisão do diff e Windows.

**Pontos para a revisão do diff (7.11.11):** a reserva do item 5 e o seu lifetime entre o cache e o runtime; a função
nova do alocador; o tick do item 6 tomado depois da cópia; a ausência de view de storage na imagem BC.

**Pare se:** entre a reserva e o consumo do item 5 puder começar outro envio (a leitura da memória do jogo reentrar no
cache de texturas); a imagem BC criada hoje não puder receber a cópia sem mudar uso ou flags de criação; o
`astc_decoder.comp` não escrever certo numa view `R8G8B8A8_UNORM`; o total do item 4 não bater com
`converted_size_bytes` em algum formato; a nuvem não tiver Vulkan por software para o harness.

**Windows, `Conservative`, `accelerate_astc=Gpu`, `astc_recompression=Bc3`, `EDEN_BACK_THREAD_STATS=1`.** Ocarina
girando a câmera: pior chamada e caminho de envio contra 873 ms e 598 ms/s do braço `Bc3` de 7.10.24; memória usada
contra os 6,2 a 6,9 GiB do braço `Uncompressed`; pico de memória do driver e do alocador nos dois braços; pico de
temporários em voo e livres; transcodificações na GPU maior que zero e conversões na CPU zero (só assim o perfil de CPU
conta como prova: as threads `ImageTranscode` somem); zero falha de alocação; imagem (texturas com alfa, vegetação,
interface). FE com `Bc3` na configuração por jogo: FPS e memória contra os 8,3 GiB de hoje. Uma partida com `Bc1`
abrindo com imagem certa.
**O que derrubaria:** defeito visível de compressão num jogo de referência que o `stb_dxt` não tem; memória ou quadro
piores que os dois braços de hoje; pico de temporários em voo que leve a memória acima do crítico (aí entra um teto
em voo, com desenho).

#### 7.11.13 Relato: passo 1, ASTC decodificado e recomprimido na GPU (codador, 2026-11-11; `2d503e0..82db15b`)

Implementado pelo desenho fechado 7.11.12, sem desvio de mecanismo, dono, thread ou escopo. Porte próprio de
`Frizti/Fritchii` `4f5c5314`; o reaproveitamento é o de `zortos293/lichii` `6d4c595`. Cinco commits, cada um compilável
e com um efeito, na ordem pedida:

- (a) `4b08e36`: `host_shaders/bc_encoder.comp` (o shader da tag, com o limiar de alfa do BC1 numa constante nomeada para
  a mutação) e `texture_cache/bc_transcode.h`, cabeçalho puro com o plano dos níveis (`LevelBytes`, `LevelOffset`,
  `TotalBytes`) e as constantes do passe (`EncoderParams`, `MakeEncoderParams`), usado pelo passe e pelo harness; harness
  `tools/bc-encoder-harness`. Nada chama o shader ainda.
- (b) `3ebe016`: `ASTCDecoderPass::AssembleInto(info, guest_size_bytes, Target, map, swizzles)`
  (`vk_compute_pass.cpp:627`), com `Target` = imagem, aspecto, se já tem conteúdo e a view por nível; `Assemble` monta o
  destino da imagem final, chama-a e mantém o `Flush`. Mesmas barreiras, despachos e views, na mesma ordem.
- (c) `e408649`: `MemoryAllocator::TryCreateDedicatedImage` (`vulkan_memory_allocator.cpp:302`): alocação dedicada,
  dentro do orçamento; devolve vazio em `VK_ERROR_OUT_OF_DEVICE_MEMORY` e `VK_ERROR_OUT_OF_HOST_MEMORY`, lança no resto.
  `CreateImage` não muda.
- (d) `c3822c7`: itens 1 a 6, 8 e 9. `BcEncoderPass` (`vk_compute_pass.cpp:736`); a rota
  (`TakesAstcTranscodeRoute`, `vk_texture_cache.cpp:1919`), decidida no construtor de `Image` pelo **formato da própria
  imagem** (BC1 ou BC3 de `MaxwellToVK::SurfaceFormat`, que é o que a criou) e guardada nela (`UsesAstcTranscode`,
  `AstcTranscodeBc3`), com `AcceleratedUpload` como a rota `Uncompressed`; a imagem BC não ganha view de storage (o
  bloco do construtor continua só sob `WillUseAcceleratedAstcDecode`). A reserva (`ReserveAstcTranscode`,
  `vk_texture_cache.cpp:2001`) é chamada por `RefreshContents` (`texture_cache.h:1319`) antes do staging; sem temporário,
  `accelerated` vira falso e esse envio é o de CPU inteiro: `MapSizeBytes(image, accelerated)` (sobrecarga nova em
  `util.cpp`; a antiga chama-a com a flag) e `UploadImageContents(image, staging, accelerated)`. Logo depois do envio,
  `CheckAstcTranscodeConsumed` (`texture_cache.h:1326`, `vk_texture_cache.cpp:2067`) confere que não sobrou reserva.
  Os dois pontos são guardados por `requires`; conferido nos objetos: a instanciação do Vulkan referencia os dois, a do
  OpenGL nenhum. `TranscodeAstcToBc` (`vk_texture_cache.cpp:2079`): decodificação no temporário a partir de `UNDEFINED`;
  um buffer do `StagingBufferPool` com `MemoryUsage::DeviceLocal`; um `Encode` por nível; barreira de memória de escrita
  de shader para leitura de transferência; `Image::UploadMemory` com extensão em texels e linha e altura arredondadas a
  4; o tick do temporário tomado **depois** da cópia gravada (`:2154`); um `Flush` sem espera. `TickFrame` destrói o
  que tem o tick livre. Log de uma linha por partida com o caminho efetivo; o aviso de `7ae4902` só sai quando a rota
  pedida fica na CPU por capacidade. Descrição da opção `astc_recompression` diz que, com GPU no Vulkan, a GPU recomprime
  com outro codificador.
- (e) `82db15b`: item 7. Livres até 256 MiB, destruídos depois de 60 quadros sem uso; a reserva pega um livre da mesma
  forma antes de criar; criação que falha solta os livres e tenta uma vez mais.

**Condições de "Pare se" conferidas, nenhuma disparou.** (1) Entre a reserva e o consumo só há o `ReadBlock` com
`CacheType::NoTextureCache`; `RasterizerVulkan::FlushRegion` só entra no cache de texturas com o bit `TextureCache`
(`vk_rasterizer.cpp:1093`): o envio não reentra no cache (verificado por leitura; e a reserva que sobrasse cai no
`CheckAstcTranscodeConsumed`). (2) A imagem BC já tem `TRANSFER_DST` (`ImageUsageFlags`, `vk_texture_cache.cpp:132`) e
recebe a mesma cópia de buffer que o caminho de CPU usa: sem mudança de uso ou flags. (3) O `astc_decoder.comp` escreve
certo numa view `R8G8B8A8_UNORM`: caso do harness, byte a byte, com Vulkan por software. (4) O total do item 4 é
`ceil(l/4)·ceil(a/4)·camadas·(8|16)` somado por nível, e `CalculateConvertedSizeBytes` (`util.cpp:612`) soma
`AlignUp(l,4)·AlignUp(a,4)·camadas/bpp_div`: iguais algebricamente para BC1 e BC3 (verificado por leitura); a
diferença, se houver, é conferida por envio e manda aquele envio à CPU com `LOG_ERROR`. (5) A nuvem tem lavapipe.

**Lacunas locais decididas.** Nomes: `TryCreateDedicatedImage`, `TakesAstcTranscodeRoute`, `ReserveAstcTranscode`,
`CheckAstcTranscodeConsumed`, `TranscodeAstcToBc`, `bc_transcode.h`. A rota exige que o formato BC da imagem seja o
mesmo que o runtime habilitou (uma mudança de configuração no meio da partida deixa a imagem fora da rota, contada como
capacidade). A capacidade do item 8 confere o formato BC escolhido nas variantes UNORM e sRGB. O consumo sem reserva
(defeito) faz como o fork: loga, afirma, remarca a imagem como modificada pela CPU e só faz a transição de layout, pois o
staging tem bytes do jogo e não convertidos. As falhas de alocação são um contador acumulado (nunca zerado), impresso na
linha `Upload path` e em cada `LOG_ERROR` (limitado a 16 e depois às potências de 2). Os picos de bytes de temporários
são tomados na reserva e em `TickFrame`; o reservado conta como "em voo".

**Rodou na nuvem.**
- `sh tools/bc-encoder-harness/gpu.sh` (glslang 15.1, spirv-tools, lavapipe do Mesa com LLVM 20.1.2, GCC 13, Catch2
  3.4): `[bc-encoder-ref]` 3 casos / 39 asserções; `[bc-encoder-gpu]` 16 casos / 6.356 asserções no `-O2`; o mesmo
  binário com ASan+UBSan, ordem aleatória, semente 11: 19 casos / 6.395 asserções. Inclui 16.384 blocos aleatórios por
  formato (sementes 11 a 14) contra as propriedades 1 a 6 de 7.11.7 com a 5 de 7.11.9, todos os casos de 7.11.1, 7.11.7 e
  7.11.9, e o caso das duas pontas: blocos ASTC *void-extent* (cor conhecida) pelo `astc_decoder.comp` real num
  temporário `R8G8B8A8_UNORM` de duas camadas, depois o codificador; os bytes do temporário batem exatamente (cores
  escolhidas onde uma curva gama mudaria o valor) e cada bloco BC decodifica na cor ASTC. O decodificador de referência do
  teste é conferido contra blocos montados à mão (os dois modos de cor, `c0 == c1` nos dois formatos, as duas paletas de
  alfa, índice de alfa atravessando a palavra de 32 bits).
- `python3 -I tools/bc-encoder-harness/mutants.py`: **13 de 13 derrubadas por asserção, controle 0 de 16**, cada uma
  pela propriedade que o desenho prevê (o runner confere o rótulo `P1`..`P5` na falha): índice errado (P1); extremos
  trocados (P2 no alfa binário, P1 no gradiente); alfa do BC1 ignorado (P2); alfa do BC3 ignorado (P5); canal trocado
  (P3); recuo /4 (P3, rampa cinza); orientação ignorada (P3, canais anticorrelacionados); limiar 0,51 e 0,49 (P2, par
  127/128); alfa constante 128 com índices 7 e com 6 (P5); e duas no cabeçalho das constantes (deslocamento em bytes e
  largura/altura trocadas). Margem: cada caso que derruba fica longe das zonas (empate de amplitude, covariância perto de
  zero, meio-passo): a rampa tem amplitude 255 (/4 dá 23 contra 29 em R), os canais anticorrelacionados têm covariância
  de módulo grande, o par 127/128 não depende de zona. Nenhuma mutação sobreviveu; nenhum caso foi acrescentado por
  sobrevivente.
- `msvc-check` sobre cada commit, com os cabeçalhos dos shaders gerados por um script local (o `glslangValidator` com as
  opções do CMake): (b) 2 arquivos, (c) 2, (d) 11 com 10 verificados (o `shared_translation.cpp` precisa do Qt), (e) 2;
  **0 achados** em todos.
- Objetos reais com g++ 13 (`-Wall -Wextra`): `vk_texture_cache.cpp`, `vk_texture_cache_base.cpp`,
  `vk_compute_pass.cpp`, `vulkan_memory_allocator.cpp`, `back_thread_stats.cpp`, `gl_texture_cache_base.cpp`,
  `texture_cache/util.cpp`: compilam, sem aviso nos arquivos tocados; clang 18 em `-fsyntax-only` nos mesmos e objeto das
  duas instanciações do gabarito (Vulkan e OpenGL), usado para conferir o `requires`.

**Não rodou.** O emulador inteiro não foi ligado (link), nem o MSVC; `shared_translation.cpp` não foi compilado (Qt). A
fiação (itens 1, 5, 6, 7) não tem harness, como o desenho previa: leitura na revisão e Windows. Os harnesses que só
incluem `back_thread_stats.h` (`storage-cache`, `command-list`, `native-shader`) não foram rodados: a mudança ali é só a
adição de campos, e a TU de `back_thread_stats.cpp` compila.

**Custo esperado.** Nenhum caminho por draw, report ou dispatch tocado. Por envio de imagem: um `if` a mais em
`RefreshContents` (a reserva só age em imagem da rota) e a conferência de reserva que sobrou (um `optional` vazio). Por
quadro: dois `erase_if` sobre listas de temporários, vazias fora da rota. O ganho e o custo da rota em si são a rodada de
7.11.12.

**Só o Windows confirma** (a rodada de 7.11.12): o build com o MSVC (`vk_*`, o gabarito do cache); a linha `ASTC path`
no início da partida; Ocarina girando a câmera em `Conservative`, `Gpu` e `Bc3`, com `EDEN_BACK_THREAD_STATS=1`: na linha
`Upload path`, transcodificações na GPU maiores que zero, conversões na CPU zero e falhas de alocação zero; pior chamada
e caminho de envio contra 7.10.24; memória contra o braço `Uncompressed`; picos de temporários em voo e livres e
`allocator reserved` contra `allocated`; imagem (alfa, vegetação, interface); FE com `Bc3`; uma partida com `Bc1`.

**Pontos para a revisão do diff (7.11.11), com onde olhar:** a reserva e o seu lifetime entre `RefreshContents` e o
runtime (`texture_cache.h:1314-1329`, `vk_texture_cache.cpp:2001-2077`); a função nova do alocador
(`vulkan_memory_allocator.cpp:302`); o tick tomado depois da cópia (`vk_texture_cache.cpp:2154`); a ausência de view
de storage na imagem BC (construtor de `Image`, ramo `Gpu`).

#### 7.11.14 Parecer do diff do passo 1 sobre `301aee0f` (revisor, 2026-11-11)

**Veredito: bloqueado por 7.11-B4.** B1/B2/B3 continuam fechados. Peça: produção e harness de
`da18b12..82db15b`, cinco commits `4b08e36` a `82db15b`, contra 7.11.12, 7.11.7/9 e as decisões de 7.11.11.

**Os quatro pontos marcados, por leitura.**
1. A reserva RGBA pertence ao runtime e à identidade da imagem; `RefreshContents` a pede antes de dimensionar o
   staging. O envio recebe `accelerated` explicitamente, inclusive no cálculo do tamanho, e o fallback lê/unswizzla/
   converte pela CPU. `ReadBlock(NoTextureCache)` não entra no cache de texturas (`MemoryManager::ReadBlockImpl` e
   `RasterizerVulkan::FlushRegion`), e o callback de view de `AssembleInto` é consumido na chamada, não retido por
   lambda. A reserva de **imagem** está coerente; o buffer de entrada tem o problema separado de B4.
2. `TryCreateDedicatedImage` usa alocação dedicada com orçamento, devolve vazio só nos dois OOM e passa os demais
   resultados por `vk::Check`; `CreateImage` não muda. VMA continua na thread dona. A limitação das views está em D7.
3. `TranscodeAstcToBc` registra decode, encode, barreira compute→transferência e `Image::UploadMemory`; só depois
   toma `CurrentTick` e retém imagem/views até `IsFree`. O buffer de saída vem do pool DeviceLocal. A lista livre
   confere a forma, é limitada a 256 MiB e envelhece; o reservado entra no pico em voo. O destrutor do rasterizador
   espera worker/GPU antes de destruir os membros.
4. A imagem BC conserva formato, usos e views de amostragem anteriores; a criação de storage views da imagem final
   continua só em `WillUseAcceleratedAstcDecode`. A rota nova usa exclusivamente as views `R8G8B8A8_UNORM` do
   temporário. As listas UNORM/sRGB da imagem BC e a contabilidade de registro não mudam.

- **[B] 7.11-B4 — o staging de entrada pode ser reciclado antes do seu uso pela GPU.** `RefreshContents` pede
  `UploadStagingBuffer` sem deferimento (`texture_cache.h:1324`), antes do `ReadBlock` coerente (`:1341`). Para um
  staging maior que `region_size` (16 MiB na configuração normal), o pool carimba o tick corrente ao alocar/reusar
  (`vk_staging_buffer_pool.cpp`, `CreateStagingBuffer` e `TryGetReservedBuffer`, linhas 238–259). A leitura ainda
  pode baixar um buffer modificado pela GPU: `NoTextureCache` exclui texturas, **não** buffers; `FlushRegion` chega
  a `DownloadBufferMemory` e a `runtime.Finish()` (`buffer_cache.h:2357–2366`). Assim, o staging pode ter tick T,
  `Finish` concluir T e o decoder só ser gravado em T+1. O `Flush` final não renova o tick desse staging. Um pedido
  posterior no mesmo bucket encontra `IsFree(T)` e pode sobrescrever os bytes enquanto o decoder de T+1 ainda os lê.
  Sonda do método real de reuso, extraído sem alteração, com clock/cache substitutos: staging de 32 MiB não é
  oferecido antes de T terminar; após o `Finish` simulado ele é oferecido com T+1 pendente; o controle deferido o
  retém. É prova da decisão do pool, não reprodução de artefato em jogo.
  **Fecha quando:** a entrada permanece reservada desde antes dessa leitura até receber o tick do seu uso real,
  inclusive se a leitura fizer `Finish`, com liberação também nos caminhos de saída/falha. Cobrir um staging acima
  do limite do stream com avanço de tick durante a leitura e tentativa de reuso antes da conclusão do decoder;
  o teste deve falhar sem a proteção. Não se exige um pool novo nem mudar o dono. O ramo acelerado antigo já tinha
  a condição, mas o diff passa a usá-lo para ASTC→BC, antes na CPU: é preexistente **exposto/dependência da entrega**,
  não um defeito independente para deixar fora pelo escopo (`AGENTS.md` 2).

- **[D] 7.11-D6 — manter a dependência de sincronização entre submissões explícita.** `CopyBufferToImage`
  (`vk_texture_cache.cpp:675`) não inclui shaders gráficos no destino de sua barreira final. A suspeita de bloqueio
  na rota nova foi **retirada** ao seguir o scheduler: o `Flush` de `TranscodeAstcToBc` separa a cópia dos consumidores;
  a submissão seguinte tem `UploadEndBarrier` incondicional, transferência→`ALL_COMMANDS`, memória escrita→lida,
  no command buffer de upload anterior ao principal (`Scheduler::SubmitExecution`, `UploadFlow::EmitSubmissionEnd`,
  `MasterSemaphore::SubmitQueue*`). A primeira abrangência inclui a transferência da submissão anterior. Isso
  cobre os consumidores da rota atual, mas remover esse `Flush` exigiria uma barreira local que cubra os shaders.
  Alternativa: tornar o helper de cópia suficiente por si, com validação própria; não é requisito novo deste diff.
- **[D] 7.11-D7 — o fallback OOM não cobre a criação das views do temporário.** Depois de criar a imagem, o laço
  de `CreateAstcTranscodeTemporary` chama `MakeStorageView`; `Device::CreateImageView` passa qualquer erro por
  `Check`, inclusive OOM. Esse caso propaga exceção em vez de soltar livres/tentar de novo/cair na CPU. A função do
  alocador atende ao contrato pedido para `vmaCreateImage`; a robustez do conjunto completo ainda tem essa limitação,
  sem ocorrência medida. Alternativa: tratar os dois OOM também ao montar as views e devolver vazio, preservando
  RAII e a propagação dos outros erros; se feito, cobrir falha em uma view intermediária.

**Fidelidade ao restante.** Shader conferido contra `4f5c5314` (mudanças de versão, comentários e helper do limiar,
sem mudar as equações); capacidades, log, contadores e seleção por imagem presentes. Reaproveitamento entrou em
commit próprio; não entraram opacidade automática, camadas sujas, otimização do decoder, BC7/cache em disco,
redução de detalhe nem distinção AMD. D1 a D4 incorporadas, ressalvados B4 e o alcance real dos testes.

**Validação conferida, sem repetir:** 7.11.13 e `validation-log.md`: referência 3 casos/39 asserções; GPU
16/6.356; ASan+UBSan 19/6.395; 13 mutações derrubadas por asserção, controle 0/16. Contados no código 3+16 casos e
11+2 mutações; o executor recusa seleção vazia/erro de compilação/crash como prova de mutação. O harness usa os
shaders reais e o layout comum, inclusive ASTC→RGBA8→BC com duas camadas e sem gama, mas não executa a cópia para
a imagem BC, o pool ou o scheduler de produção. Objetos, clang e `msvc-check` conferidos no relato; Qt não compilado.
**Rodou nesta revisão:** leitura do diff, caminhos citados, harness/runner/registro; sonda nova por suspeita B4,
3 cenários/4 asserções com `TryGetReservedBuffer` real extraído e clock/cache substitutos (`g++ -O2`);
`git diff --check`. Registro do harness acrescentado às tabelas de ferramentas, só documentação.
**Não rodou:** harness, mutações, sanitizers e objetos já relatados; sem MSVC, Qt, link, jogo ou A/B. Build,
qualidade, memória e ganho permanecem na rodada Windows de 7.11.12. Nenhum código de produção/teste foi commitado
pelo revisor. **Fora do diff:** B4 e a limitação de D6 vieram da leitura dos consumidores, com a classificação acima.

#### 7.11.15 Rodada do passo 1 no Windows e decisão sobre 7.11-B4, D6 e D7 (planejador, 2026-11-11; build `c572460`; zip `vibeden-logs-20261111-181243`)

Build `c572460` (`dev` com o passo 1 inteiro, `82db15b`, e o parecer 7.11.14), `Release`, perfil `base`,
`EDEN_BACK_THREAD_STATS=1`, `Conservative`, `accelerate_astc=Gpu`. Partidas em `docs/logs/2026-11-11-711-passo1-c572460/`.
Ocarina, mesmo roteiro nos dois braços (usuário): carga do save, ~15 s parado e ~15 s andando na cabana. Braços:
`180404` com `Bc3` e `175552` com `Uncompressed`. A carga começa a 41,7 s e a 56,5 s, respectivamente: as fases abaixo
estão alinhadas por essa diferença de ~15 s. A terceira partida, `180238`, é o FE e rodou **`Uncompressed`**: a
configuração por jogo do FE (`-C Renderer.astc_recompression: Uncompressed`) se sobrepõe ao `Bc3` global. Não serve
como braço `Bc3`. O perfil de CPU `181030` vem de uma **terceira partida** do Ocarina com `Bc3`, gravada só andando na sala (14,7 s, PDB casado; o log dela não veio no zip). Chegou em JSON.

| Ocarina | `Bc3` (`180404`) | `Uncompressed` (`175552`) |
| --- | --- | --- |
| Linha `ASTC path` | GPU decode and GPU transcode to BC3 | GPU decode to RGBA8, no recompression |
| Transcodificações na GPU / conversões na CPU / falhas de alocação | até 74/s na carga, 5 a 24/s andando / **0** / **0** | — |
| Pior envio por relatório, andando | 6,0 a 13,6 ms | 6,7 a 14,6 ms |
| Memória de textura, parado | 4.283 MiB | 6.252 MiB |
| Memória de textura, andando (crítico: 6.348) | **5.188 a 5.662 MiB** | **6.512 a 7.114 MiB** |
| Deleções acima do crítico, andando | 0 a 55/s | 71 a 245/s |
| Alocador, heaps locais (reservado), andando | 4,5 a 5,4 GiB | 5,9 a 6,7 GiB |
| Pico de temporários em voo / livres | 1.830 MiB na carga (41,7 s); 26 a 240 MiB andando / até 256 MiB | — |
| Quadros, parado (CSV, 13 s) | **47,2 FPS**, mediana 20,9 ms, p95 25,5, máx. 33 ms, 0 acima de 50 ms | 45,6 FPS, mediana 21,3 ms, p95 25,7, máx. 86 ms, 5 acima de 50 ms |
| Quadros, andando (CSV, 11 s do início) | **21,9 FPS**, mediana 45,4 ms, p95 59,8, máx. 92 ms, 0 acima de 100 ms | 20,8 FPS, mediana 46,7 ms, p95 66,2, máx. 198 ms, 3 acima de 100 ms |
| Trás por draw, parado | 25,1 µs | 25,3 µs |
| **Cauda no jogo, sem carga** (CSV, parado + andando, ~26 s, ~900 quadros) | `1% low` **13,1 FPS**, `0,1% low` **10,9** (= pior quadro, 92 ms); 0 quadros acima de 100 ms | `1% low` 9,4 FPS, `0,1% low` 5,0 (= pior quadro, 198 ms); 3 acima de 100 ms |
| Cauda parado | `1% low` 33,8 FPS | `1% low` 13,3 FPS |

- **Medido (uma partida por braço):** a rota faz o que o desenho pede. O ASTC é transcodificado na GPU, nenhum envio
  da rota cai na CPU e não há falha de alocação. A pior chamada de envio andando fica em 6 a 14 ms nos dois braços. No
  braço `Bc3` de 7.10.24, com CPU, ela chegava a **873 ms**. Com textura pequena e envio barato juntos, a memória de
  textura fica **abaixo do crítico** e as deleções no modo agressivo caem de até 245/s para até 55/s. O destino de
  7.10.24 foi alcançado na máquina do usuário.
- **Perfil (`181030`):** nenhuma thread `ImageTranscode`. A thread de trás fica com 13,8% do processo, 82% de um
  núcleo. O que resta de swizzle nela (`SwizzleImpl`, 8,6% da trás) é o unswizzle na CPU dos formatos que não são ASTC.
  O processo usa 6,0 núcleos em média, e o código do jogo (JIT) soma 48% das amostras.
- **Quadros por fase:** as fases foram separadas no CSV de quadros pelo critério do usuário: em torno de 43 a 49 FPS é
  parado; abaixo de ~25 é andando. Parado: segundos 36–49 do CSV (`Uncompressed`) e 34–47 (`Bc3`). Andando: os 11
  primeiros segundos, 51–62 e 49–60. Os relatórios de 4 s do log não servem para isso: o `perf_report` acusa janela não
  estacionária, porque cada relatório pega pedaços das duas fases. Os draws por quadro do log, nas janelas mal
  alinhadas, também não batem (946 contra 790). **Triagem, uma partida por braço:** o `Bc3` não regride em nenhuma
  fase. Parado ganha ~3,5% (47,2 contra 45,6 FPS). Andando ganha ~5% e corta a cauda: pior quadro 92 contra 198 ms, p95
  59,8 contra 66,2 ms. A carga tem travadas de ~1,1 a 1,2 s nos dois braços (máx. 1.196 e 1.073 ms): não é da rota.
  **Cauda (métrica 0 de `AGENTS.md` 7, decisão do usuário):** no trecho jogado o `Bc3` tem `1% low` de 13,1 contra 9,4
  FPS e nenhum quadro acima de 100 ms, contra 3. Com ~900 quadros o `0,1% low` é um quadro só (92 contra 198 ms): conta
  como indício. Para decidir pela cauda, o roteiro precisa de alguns minutos de jogo por braço.
- **Ponto de atenção, não derrubada:** 1,8 GiB de temporários RGBA8 em voo durante a carga (74 transcodificações no
  intervalo). A memória de textura ficou em 4,6 GiB e o alocador em 2,3 → 4,6 GiB: nada passou do crítico na placa de
  16 GB. A condição de derrubada de 7.11.12 (pico em voo que leve a memória acima do crítico) não ocorreu. Numa placa
  de 8 GB pode ocorrer: o teto em voo continua fora, como decidido, e volta com desenho se uma medida o pedir.
- **Mais um caso da sugestão por comportamento (`AGENTS.md` 4):** a configuração por jogo anulou em silêncio a escolha
  global de quem mediu. O resumo do `vibeden.ps1` já mostra `(per game)` em outras opções. Fica para a auditoria das
  opções do menu (`handoff-planner.md` 6).
- **Falta do Windows:** imagem (alfa, vegetação, interface: o usuário não relatou); FE com `Bc3` de fato (tirar o
  `Uncompressed` da configuração por jogo); uma partida com `Bc1`; e, depois da correção de B4, uma partida do
  Ocarina `Bc3` para confirmar que nada mudou.

**Decisão sobre o parecer 7.11.14.**
- **7.11-B4 aceito.** Conferido no pool: `TryGetReservedBuffer` carimba `CurrentTick()` ao entregar o buffer
  (`vk_staging_buffer_pool.cpp`, neste commit linhas 238–259). O fluxo, porém, só carimba a área de uma alocação no
  pedido seguinte (`GetStreamBuffer`, `sync_ticks`), depois do uso. Por isso o risco é dos buffers que saem de
  `GetStagingBuffer`: acima de `region_size`, e também os pequenos quando o fluxo está ocupado e cai nesse caminho.
  Isso vale para qualquer envio de `RefreshContents` e não só para a rota nova. A rota nova o expõe e depende dele.
  **Correção pedida:** em `RefreshContents`, o staging de entrada é pedido com `deferred = true` e devolvido com
  `FreeDeferredStagingBuffer` logo depois de gravado o seu último uso: o envio, o consumo da reserva e a barreira.
  A devolução vale em todo caminho de saída, inclusive exceção (guarda RAII). Fica para todos os envios do ponto, não
  só a rota. Motivo: o defeito é o mesmo, e um envio acima de 16 MiB sem a rota tem o mesmo risco. **Custo:** os
  envios pequenos deixam o fluxo pelo cache de staging por tamanho. Medida: linha `Upload path`, trás por draw e
  memória de staging no Ocarina e no FE, contra `c572460`. Se custar acima do ruído, o pedido volta estreitado, com
  desenho para o fluxo. O teste segue o "fecha quando" de 7.11.14; a forma é do codador.
- **7.11-D6 sem mudança:** o `Flush` de `TranscodeAstcToBc` continua e é a dependência que cobre os shaders. Quem tirar
  esse `Flush` precisa da barreira local que o parecer descreve.
- **7.11-D7 adiado, com motivo:** a falha de memória ao criar as views do temporário lança exceção e não passa em
  silêncio. Não houve ocorrência (0 falhas de alocação nesta rodada) e um teste que derrube a mutação exigiria uma
  costura no `Device` só para isso. Fica aberto em `handoff-planner.md` 6. Volta se aparecer numa placa de 8 GB.

#### 7.11.16 Relato: correção de 7.11-B4, staging de entrada segurado até o último uso (codador, 2026-11-11; `53dbf71..58d4021`)

Pedido: 7.11.14 ("fecha quando") com a decisão de 7.11.15. Um commit, `58d4021`.

**O que mudou.** `texture_cache/upload_staging.h` (novo): `DeferredUploadStaging<Runtime>`, guarda que pede o staging
com `UploadStagingBuffer(size, true)` no construtor e o devolve com `FreeDeferredStagingBuffer` no destrutor. Em
`RefreshContents` (`texture_cache.h`, neste commit linhas 1325–1342), o envio, a conferência da reserva do transcode
(`CheckAstcTranscodeConsumed`) e a barreira (`InsertUploadMemoryBarrier`) correm dentro do escopo da guarda; a devolução
acontece ao sair dele, em qualquer caminho, inclusive exceção, e carimba o tick corrente depois do último uso gravado
(o `FreeDeferred` real faz `tick = CurrentTick()`). Nos ramos acelerados, que terminam em `Flush`, esse tick já é o
seguinte ao do uso: conservador. Vale para todos os envios desse ponto no Vulkan, não só a rota. Os caminhos que saem
de `RefreshContents` antes do staging (imagem não modificada, MSAA, decodificação assíncrona, unswizzle assíncrono) não
mudam; os dois assíncronos já usam staging diferido próprio.

**Lacuna local decidida: o OpenGL fica de fora.** Verificado por leitura: o `UploadStagingBuffer` do OpenGL ignora o
`deferred` (`gl_texture_cache.cpp`, `TextureCacheRuntime::UploadStagingBuffer`) e o seu `FreeDeferredStagingBuffer`
age no pool de **download** (`gl_staging_buffer_pool.cpp`, `StagingBufferPool::FreeDeferredStagingBuffer`). Chamar a
guarda lá devolveria o índice errado. A escolha é `TextureCacheParams::DEFERRED_UPLOAD_STAGING` (Vulkan `true`, OpenGL
`false`), lida por `if constexpr`; a instanciação do OpenGL fica como antes. Não é mudança de dono nem de thread: o
staging continua do pool do runtime, na thread do cache. Se o OpenGL tiver o mesmo risco, é item próprio (o pool dele
cerca os envios por fence, outro mecanismo); não foi investigado.

**Teste.** `tools/upload-staging-harness` (novo, nas tabelas de `AGENTS.md` 6 e em `tools/README.md`): `extract.py`
copia **sem alteração** do `vk_staging_buffer_pool.cpp` as funções `Request`, `FreeDeferred`, `GetStagingBuffer`,
`TryGetReservedBuffer` e `GetCache`; `pool.cpp` as compila com substitutos do relógio de ticks (`CurrentTick`,
`IsFree`, `Flush`, `Finish`), da criação do buffer (mesmo carimbo de tick e mesmo nível do cache, sem Vulkan) e do
buffer de fluxo (só reconhecido), e usa o cabeçalho real da guarda. Casos:
- staging de 32 MiB (acima da região de fluxo de 16 MiB) segurado pela guarda; dentro da "leitura", um `Finish`
  conclui o tick da entrega; o uso é gravado no tick seguinte e há `Flush`. Antes de esse uso terminar, um pedido do
  mesmo tamanho **não** recebe o mesmo buffer; depois, os dois buffers voltam (dois pedidos, nenhum buffer novo).
  **Falha sem a proteção:** a mutação `guard-not-deferred` (o pedido antigo, sem diferir) é derrubada por asserção
  nesse caso;
- a devolução também acontece por exceção, com o carimbo do tick da devolução;
- abaixo da região de fluxo, o pedido diferido sai do fluxo (o custo declarado de 7.11.15).

**Rodou.** `sh tools/upload-staging-harness/run.sh`: 3 casos / 15 asserções no `-O2` em ordem declarada e aleatória
(semente 11), e com ASan+UBSan (semente 12). `python3 -I tools/upload-staging-harness/mutants.py`: **4 de 4 derrubadas
por asserção, controle 0 de 3**: a guarda sem diferir; a guarda sem devolução; o `FreeDeferred` do pool sem o novo
carimbo de tick; o `Request` do pool mandando o pedido diferido pequeno ao fluxo. Duas das mutações, aplicadas ao caso
pequeno com devolução, levavam o `FreeDeferred` real a não achar o buffer de fluxo e desreferenciar `end()` (crash,
que o executor recusa como prova); o caso pequeno passou a conferir o roteamento do pool sem devolver buffer de fluxo,
e a guarda sem diferir fica derrubada pelo caso principal. Uma mutação ficou de fora por equivalente: tirar
`!entry.deferred` de `TryGetReservedBuffer` não muda nada, porque o buffer diferido tem tick máximo e `IsFree` já o
recusa. `msvc-check` sobre `bf49b4e`: 4 arquivos, 3 verificados, **0 achados** (`gl_texture_cache.h` não verificado:
falta o `glad` na configuração da ferramenta). Objetos reais com g++ 13 de `vk_texture_cache_base.cpp` e
`gl_texture_cache_base.cpp` (as duas instanciações do gabarito): compilam, sem aviso nos arquivos tocados.

**Não rodou.** Sem link do emulador nem MSVC. O harness não executa o `RefreshContents` real nem a GPU: a fiação (o
escopo da guarda em volta do envio e da barreira) é leitura na revisão do diff.

**Custo esperado.** Por envio de imagem no Vulkan: o staging deixa o buffer de fluxo e vem do cache por tamanho
(procura linear num nível do cache; a primeira vez de cada tamanho cria um buffer), e a devolução procura o buffer no
seu nível. Não é caminho por draw. Medida pedida em 7.11.15: linha `Upload path`, trás por draw e memória de staging no
Ocarina e no FE contra `c572460`.

**Só o Windows confirma:** o build com o MSVC; a partida do Ocarina `Bc3` de 7.11.15 sem mudança de imagem e de
quadros; a medida de custo acima.

#### 7.11.17 Parecer do delta de B4 sobre `58d4021` (revisor, 2026-11-11; leitura em `76b68a59`)

**Veredito: aprovado. B4 fechado; [B] abertos neste item: nenhum.** Alcance só do bloqueante e da decisão de
7.11.15, contra o relato 7.11.16. D6 continua sem mudança; adiar D7 não contraria o parecer.

**Verificado por leitura:** `DeferredUploadStaging` pede `UploadStagingBuffer(size, true)` antes da leitura e não
é copiável. Seu destrutor devolve a referência ao pool, que troca o tick máximo pelo corrente em `FreeDeferred`.
Em `RefreshContents`, a guarda envolve envio, conferência da reserva e barreira; retorno e exceção depois da
construção passam pelo destrutor. Se a própria alocação lança, não existe referência entregue para devolver.
O tick após o `Flush` do ramo acelerado pode ser posterior ao uso: conserva o buffer por mais tempo, com segurança.
A opção de template é verdadeira só no Vulkan; o OpenGL conserva o caminho anterior, evitando devolver um upload
a seu pool de downloads. Ramos assíncronos e saídas anteriores à alocação não são alterados.

**Casos e mutações conferidos:** o caso de 32 MiB atravessa `Finish` na leitura e `Flush` depois do uso; exige
outro índice enquanto o uso está pendente e recuperação dos dois buffers depois. O caso de exceção verifica a
devolução e o tick; o pequeno verifica que o pedido diferido não entra no stream. O extrator copia as cinco funções
reais do pool sem reescrever a decisão. A mutação sem diferir repõe a condição de B4 e viola a comparação dos
índices; sem devolução perde o reaproveitamento; as outras cobrem o tick devolvido e o roteamento. O runner só aceita
falha de asserção, não crash. O harness cobre guarda/pool com relógio substituto; a posição da guarda no cache é leitura.

**Validação conferida, sem repetir:** 7.11.16 e registro de `58d4021`: 3 casos/15 asserções, otimizado em duas
ordens e ASan+UBSan; 4 mutações derrubadas, controle 0/3; objetos Vulkan/OpenGL e `msvc-check` (3/4 verificados,
0 achados, limite do glad declarado). A rodada de `e96dfaa` em 7.10.30 já inclui build MSVC e Ocarina com B4;
não isola seu custo. **Rodou:** leitura de diff, guarda, pool, casos, extrator, mutações e registros; `git diff --check`.
**Não rodou:** execuções já relatadas; novo build/jogo/A/B. Falta a comparação do custo dos envios pequenos fora do
stream, no Ocarina e no FE, e as demais pendências Windows do planejador. **Fora do delta:** nada.

## 8. O que não foi aberto

- `shader_recompiler/` além do trecho de memória global; o interior de `vk_query_cache.cpp` fora das linhas
  citadas; `texture_cache` fora do que está citado; o código de `vic.cpp` além da escrita.
- Os forks (Eglantine, Lichii): nenhuma afirmação sobre eles foi relida; as citações vêm dos planos.
- O backend OpenGL: só os pontos de leitura de `IsGPULevelHigh`.
- Execução: nada foi rodado; os caminhos "só com X" são leitura de código.
