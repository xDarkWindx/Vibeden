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

Estado atual; cada subseção guarda o que valia na data dela, e os títulos ("possível bug", "rascunho") são os da abertura do item.
O que falta rodar no Windows está em `handoff-planner.md` 3.

| # | Achado | Estado | Onde seguir |
| --- | --- | --- | --- |
| 7.1 | escrita segurada contra download assíncrono pendente (problema A) | **aberto**, contrato; reproduzido no harness, sem ocorrência medida em jogo | `t4-coherence-fix-plan.md` 2; `list-diag-design.md` 4 |
| 7.2 | avisos segurados em blocos de 64 B (problema B) | mitigado: grão de 4 B é o padrão; resíduo abaixo de 4 B ou desalinhado declarado | `t4-coherence-fix-plan.md`, resumo do topo |
| 7.3 | um `Gather` por vez por gerenciador | virou a regra **P0** (`AGENTS.md` 4) | 7.3 |
| 7.4 | `Collect` que cruza 2 KiB perdia bytes | corrigido (`dee6963`), A/B feito, chave removida | 7.4 |
| 7.5 | contador de oclusão zerado a cada submissão | implementado e aprovado (7.5.18); faltam o Windows, a triagem com `EDEN_QUERY_SEGMENT_VALUES=1` e o A/B | 7.5.15 (fechamento), 7.5.17 (relato e roteiro), 7.5.18 (parecer) |
| 7.6 | um escritor por gerenciador | virou a regra **W1** (`AGENTS.md` 4) | 7.6 |
| 7.7 | downloads lidos sem invalidar memória não coerente | encerrado: descritor imutável e executor comum aprovados, validado no Windows (7.7.11) | 7.7.6 a 7.7.11 |
| 7.8 | dono do `Composite` | **aberto**: o passo 1 (diagnóstico sempre ligado) está aprovado e deu 0 fora do dono no FE e no Bananza (7.8.3); a mudança de dono não foi desenhada e é precondição de mexer no dono do scheduler | 7.8, 7.8.3 |
| 7.9 | binding de storage por ponteiro nativo até o limite do host | implementado e aprovado (7.9.7); faltam o A/B e a medida de memória | 7.9.2 (fechamento), 7.9.6, 7.9.7 |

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

#### 7.5.1 Rascunho do desenho (planejador, 2026-11-08, árvore `567944c`; classe contrato, rodada única)

**Fatos novos (verificado):**
- A submissão zera: `Scheduler::SubmitExecution` → `EndPendingOperations` → `CounterReset(ZPassPixelCount64)`
  (`vk_scheduler.cpp:388,469-471`). `ResetCounter` pausa, **abandona** a query corrente e agenda `amend_value =
  accumulation_value = 0` (`vk_query_cache.cpp:198-211`).
- O fim de render pass **já** pausa e retoma o mesmo contador sem zerar: `EndRenderPass` desliga o
  `ZPassPixelCount64` (`vk_scheduler.cpp:488`, `CounterEnable(..., false)`), e o recomeço reserva outro slot
  (`StartCounter`, `vk_query_cache.cpp:169-183`). Uma query que atravessa render passes vira várias fatias
  (`size_slots > 1`) somadas no `PresyncWrites` pelo prefix scan (`:298-344`). Ou seja, a soma de fatias num mesmo
  intervalo de contagem já existe e é usada; a submissão é o único ponto que joga a contagem fora.
- O reset pedido pelo jogo é outro caminho e continua sendo reset: `Maxwell3D::ProcessCounterReset`
  (`maxwell_3d.cpp:657`) → `RasterizerVulkan::ResetCounter` (`vk_rasterizer.cpp:853-865`) → `CounterReset`.
- Os bancos têm contagem de referências e só são liberados fechados e sem referências (`bank_base.h:44-64`).

**Contrato (invariante):** o valor reportado de uma query de amostras é a soma das amostras de todos os draws entre o
último reset **do jogo** e o report, independente de quantas submissões o emulador fez no meio
(`architecture-plan.md` 2.2). Nenhum limite de recurso pode descartar contagem em silêncio (AGENTS 5.1).

**Mecanismo proposto:**
1. Na submissão, fechar (pausar) o contador de amostras em vez de zerar: `EndPendingOperations` chama `CounterClose`
   para `ZPassPixelCount64`, como o `EndRenderPass` já faz na prática. O reset do jogo não muda.
2. **Não portar** a segunda parte do PR #121 do Lichii (reset por limite de `BANK_SIZE`, 7.5 acima): se existir um
   limite de recurso para uma query longa, ele dobra a soma parcial no acumulador (o mesmo caminho do
   `PresyncWrites`) e continua; nunca zera.
3. Lifetime: uma query aberta que atravessa submissões mantém referência a todos os bancos das suas fatias até ser
   resolvida; nenhum banco é reciclado enquanto a fatia não foi lida.

**O que o codador precisa confirmar no código antes do fechamento (perguntas abertas, cada uma com `arquivo:linha`):**
- (Q1) Uma query que hoje atravessa render passes já cobre bancos diferentes? Se sim, a mesma lógica cobre submissões;
  se não, qual é o limite e o que acontece nele.
- (Q2) O `PresyncWrites`/`SyncWrites` roda com query aberta? A fatia aberta entra na soma da próxima sincronização
  sem ser contada duas vezes (`ReplicateCurrentQueryIfNeeded`, `:345`)?
- (Q3) O `AbandonCurrentQuery` da submissão hoje evita algum problema de lifetime (banco ou buffer de resolução
  liberado entre submissões) que o fechamento passaria a expor?
- (Q4) Drivers com caminho especial (`:236-241`, Qualcomm/ARM/Turnip) continuam corretos.

**Testes:** o streamer depende do Vulkan e não compila na nuvem. Proposta: extrair a contabilidade de fatias e
acumulação (quando abrir slot, quando somar, quando zerar) numa lógica pura testável com um fake de pool de queries,
com os casos de 7.5 acima (submissão no meio; o mesmo trabalho em partições diferentes dá o mesmo valor; query longa
por vários bancos; reset do jogo; retomada depois de pausa). Se a extração ficar grande demais, o codador para e
reporta, e o teste vira diagnóstico no Windows.

**Validação no Windows:** build; `tests.exe`; um diagnóstico temporário (chave declarada, destino: remoção depois do
A/B) que conte, por sessão, queries de amostras que atravessaram submissão; A/B no FE (ponto de medida) e uma cena
do Bananza, por ser mudança de padrão (AGENTS 4), com imagem conferida.

**Quem desenha o resto:** a investigação de Q1–Q4 pede código; o codador fecha o rascunho depois do A3/A4, ou antes
se o revisor achar que as perguntas mudam o mecanismo.

#### 7.5.2 Revisão do rascunho 7.5.1 (revisor, 2026-11-08, árvore `cf79fcb`)

**Veredito: ajustar; investigar Q1–Q4 antes do fechamento.** A direção de trocar o reset de submissão por pausa
preserva a distinção correta entre fronteira do host e reset do guest. **Ainda não está demonstrado que só essa
substituição cumpre a invariante de 7.5.1.** As perguntas podem decidir representação, checkpoints, retenção e caminho
de resolução; não são detalhes locais a deixar para depois de codar. Esta é a rodada única do rascunho, não um
fechamento nem uma implementação. Todos os caminhos abaixo foram apenas lidos; nenhum resultado Vulkan foi medido.

**Todos os bloqueantes:**

- **[B] B1 — soma multibanco e recursos de query longa ainda não têm mecanismo fechado.** Q1 tem um “sim” parcial:
  `renderer_vulkan/vk_query_cache.cpp:451-497` liga bancos por `next_bank`, aumenta `size_banks/size_slots` e adiciona
  uma referência por slot; `ApplyBankOp` percorre essa cadeia (`:411-425`). Portanto 256 slots não são um limite
  lógico da query. Mas isso **não prova** a implicação “a mesma lógica cobre submissões” do rascunho:
  `ApplyBanksWideOp<true>` agrupa/ordena por **índice físico** em `std::map` (`:429-447`), as cópias concatenam nessa
  ordem (`:256-284`) e o endereço final usa o offset do banco inicial mais `size_slots-1` (`:306-312`).
  O pool recicla índices antigos (`query_cache/bank_base.h:80-91`); uma cadeia temporal de um banco 1 para um 0
  reciclado não tem a ordem numérica presumida. Para uma query que pega o último slot de 1 e o primeiro de 0,
  copiar 0 antes de 1 coloca o offset calculado depois das duas fatias, não no final lógico delas. É um
  contraexemplo de contabilidade permitido pelas estruturas, não um defeito observado em jogo.
  Além disso, o scan é particionado em **2048** somas (`vk_compute_pass.cpp:460-506`); o shader com subgroups
  compara checkpoints com índices locais em `host_shaders/queries_prefix_scan_sum.comp:88,94-110`, enquanto o
  sem subgroups usa `buffer_offset` e arrays de 2048 (`queries_prefix_scan_sum_nosubgroups.comp:49-57,70-83`).
  O codador precisa conferir ordem, offsets, checkpoints e limites dos dois caminhos, inclusive além de 2048;
  não basta testar dois bancos novos em ordem crescente.
  **Requisito para fechar:** definir como cada fatia entra uma vez e na ordem lógica em todo tamanho suportado,
  inclusive reciclagem, e qual é o limite/ação de recursos. Sem report pendente, `PresyncWrites` retorna (`:235`):
  não existe hoje um checkpoint automático nesse caminho para dobrar a parcial como promete o passo 2. Só manter
  todas as referências pode crescer até o reset/report/consumo apropriado; o custo e o gatilho de eventual redução
  precisam ser fechados, sem reset por limite. Não se escolhe aqui entre mecanismos que atendam à invariante.

- **[B] B2 — o checkpoint entre resoluções não está provado para os consumidores CPU e GPU.** Q2 pode mudar o
  mecanismo, não só a chamada na submissão. `query_cache/query_cache.h:363-374,465-467` chama Presync/Sync no WFI
  e ao comprometer flushes. No streamer, `WriteCounter` pausa e cria um **snapshot** do intervalo, mas conserva a
  query corrente (`vk_query_cache.cpp:345-369`); draws posteriores podem estendê-la antes do Presync.
  Presync copia somente os intervalos dos reports em `pending_sync` (`:256`), mas dimensiona/escaneia por
  `num_slots_used` (`:249-252,323-325`). Só **depois** replica a query corrente inteira, agenda amend e abandona a
  corrente (`:334-342,518-544`). Assim, na sequência `reset → draw A → report R1 → draw B → WFI`, B pode estar na
  corrente replicada sem estar nas faixas copiadas de R1. É necessário definir se B fica para depois ou entra no
  checkpoint agora, mantendo CPU e GPU coerentes, sem presumir equivalência por haver prefix scan.
  Outro caso a conferir: com um único slot e sem carry anterior, o report usa o buffer cru e o acumulador GPU é
  preenchido com zero (`:298-330,341`); o caminho CPU, por outro lado, acrescenta `amend_value` ao report
  (`query_cache/query_cache.h:281-282`). Após sincronizar e recomeçar sem reset do guest, uma segunda fatia única
  não pode perder a anterior no resultado GPU só porque a correção CPU existe. Não afirmo valor medido desse caso.
  **Requisito para fechar:** tabela de transições/fronteiras (report, pausa, submissão, WFI, reset do guest e
  conclusão assíncrona), com quais slots foram copiados/consumidos e qual parcial cada consumidor usa; preservar a
  fatia posterior ao último report e impedir dupla soma. Incluir o ramo Qualcomm/ARM/Turnip: em `:240-244` ele
  limpa as filas e retorna **antes** de scan, replicação, amend e abandono. Um mecanismo que dependa desses passos
  para liberar bancos ou preservar a parcial não se aplica automaticamente a esse ramo (Q4).

**Respostas às perguntas e direção da investigação:**

| Pergunta | Resultado por leitura e possibilidade de mudar o mecanismo |
| --- | --- |
| **Q1** | Já há queries multibanco. **Sim, pode mudar:** é preciso resolver/provar ordem após reciclagem, fronteiras de 256/2048, retenção e redução de recursos (B1). O “sim” não autoriza reutilizar o scan sem essa prova. |
| **Q2** | Presync roda quando há report pendente e pode encontrar corrente mais longa/aberta; ele a pausa. SyncWrites publica os buffers preparados, não soma a corrente por si (`vk_query_cache.cpp:221-229`). **Sim, pode mudar:** a posição/abrangência do checkpoint e o carry CPU/GPU são parte do mecanismo (B2). |
| **Q3** | **Pode mudar**, se a investigação achar que a nova retenção exige outra fronteira de consumo/liberação. Há proteção além das refs: `SamplesQueryBank::IsDead` também exige `scheduler.IsFree(last_used_tick)` (`vk_query_cache.cpp:77-84`). Buffers de resolução são membros persistentes e reaproveitados por tamanho (`:547-590`), não destruídos a cada submissão. Não constatei UAF nem prova de que Abandon era necessário para evitá-lo. Rastrear refs, tick, cópias, Pop e callbacks antes de alterar esse ciclo. |
| **Q4** | **Sim, pode mudar:** o early return de `:240-244` não executa o mecanismo de resolução normal; o condicional host também tem bypass nesses drivers (`:1526-1531`). Fechar como o caminho CPU preserva valor e libera recursos sem depender dos passos omitidos; não declarar esses drivers validados pelo Windows/NVIDIA. |

**[D] Lifetime e dono:** manter bancos referenciados é a direção correta, mas refs por si não são toda a prova.
`Free` fecha refs (`vk_query_cache.cpp:500-515`); reports e réplica adicionam refs (`:364-365,534-535`);
`PopUnsyncedQueries` lê os resultados e soma (`:385-405`). `SyncOperation` só enfileira a função
(`fence_manager.h:73-75`); o release faz Pop **antes** dos callbacks (`:227-231`), no caminho de fencing.
O fechamento deve conservar essa ordem e os donos atuais: trás grava estado/commands, worker executa os comandos,
fencing consome resultados e callbacks. Não mover a soma para consulta concorrente a caches ou criar espera que
segure recurso do produtor. Nenhuma corrida nova é demonstrada por esta revisão.

**[D] Precisão e escopo:** `StartCounter` só usa `VK_QUERY_CONTROL_PRECISE_BIT` com nível High
(`vk_query_cache.cpp:178-180`; efeito já inventariado em 3.5 do plano). Separar “não perder/duplicar a acumulação
das fatias host” de “contagem numérica exata do hardware em todos os níveis”. Não prometer esta última pelo conserto
do reset nem mudar silenciosamente o nível/flag no mesmo item. Preservar o reset explícito do guest, habilitação,
pausa/retomada e os dois destinos do resultado (memória na GPU e publicação CPU).

**[D] Teste e diagnóstico:** a lógica pura deve ser a contabilidade **usada pela produção**, com fake apenas nos
recursos, não uma segunda implementação que passa sozinha. Cobrir os casos de 7.5 mais reports intermediários,
cauda sem report, ciclos de WFI, reciclagem fora da ordem numérica, 256/257 e 2048/2049 fatias, reset entre dois
reports e liberações atrasadas. Mutações precisam derrubar por asserção (AGENTS 5.3). Se a extração for inviável,
o codador para e registra o efeito/escopo da alternativa antes do fechamento; o diagnóstico Windows precisa
verificar os **valores** e retenção/liberação correspondentes. Contar apenas queries que cruzaram submissão e
conferir imagem não prova a invariante. O teste Vulkan real continua necessário para as partes não exercitadas pela
lógica pura (ordem de gravação, cópia/resolução e lifetime), com limites de plataforma declarados.

**[D] Validação e interferência:** build MSVC e testes Windows; manter o A/B FE/Bananza proposto, na mesma cena e com
configuração efetiva registrada, contra o pai da futura mudança. Confirmar que o caso de contagem atravessada foi
exercitado; frequência zero não valida a correção. Diagnóstico temporário desligado por padrão, com guarda no caminho
quente, chave/destino registrados; declarar qualquer pausa/flush/Finish extra que acrescente (o próprio Finish é um
ponto afetado). Usar medição sem essa interferência para custo normal, ou qualificar o custo instrumentado.

**Onde seguir/parar:** o codador investiga **agora, antes do fechamento**, Q1–Q4 e os contraexemplos B1/B2,
com `arquivo:linha`, alternativas necessárias e o que continua hipótese; sem implementar a troca de reset pelo
rascunho. O planejador confere os resultados e fecha o desenho, conforme AGENTS 2. Volta ao revisor antes de codar
somente pelos gatilhos de delta dessa seção. A investigação não exige terminar A3/A4 nem autoriza mudar seu escopo.

**Verificação desta rodada:** somente leitura de 7.5/7.5.1, AGENTS, handoff e contratos de arquitetura 2.2; scheduler,
streamer, bancos/pool, cache de queries, scan e shaders, fence manager, reset/habilitação no rasterizador e engine.
Nenhuma compilação, harness, sonda, mutação, execução de jogo, MSVC ou A/B: só leitura por pedido do usuário;
`SamplesStreamer`/Vulkan não compila na nuvem. Referência externa #121 não reconsultada e nenhum port feito.
`git diff --check` limpo; só documentação alterada.

#### 7.5.3 Investigação anterior ao fechamento (codador, 2026-11-08, base `f4672da`)

**Entrega: investigação e proposta, não desenho fechado.** Q1–Q4 mudam o mecanismo: **só substituir reset por
pausa não basta**. B1/B2 são contraexemplos válidos da representação/resolução atual; não foram observados em jogo.
Nenhum fonte, teste, shader ou A3/A4 foi alterado. O planejador precisa conferir esta proposta e fechar o desenho;
os gatilhos de delta de AGENTS 2 continuam valendo. Caminhos abaixo relativos a `src/video_core/`:
`V` = `renderer_vulkan/vk_query_cache.cpp`, `C` = `query_cache/query_cache.h`,
`P` = `renderer_vulkan/vk_compute_pass.cpp`, `S` = `host_shaders/queries_prefix_scan_sum.comp`,
`N` = `host_shaders/queries_prefix_scan_sum_nosubgroups.comp`. Assim, por exemplo, `V:306` identifica arquivo:linha,
não referência a um relato externo. Linhas conferidas nesta base.

**Graus:** “verificado” significa leitura do código, ou a sonda aritmética explicitamente indicada; não execução
Vulkan. “Proposta” é mecanismo a conferir/validar, ainda hipótese de implementação e custo, sem medição.

**Q1 / B1 — bancos, ordem e fronteiras (verificado).**

- A cadeia lógica já atravessa bancos: `V:451-497`; cada abertura acrescenta um slot e uma referência, e
  `ApplyBankOp` segue `next_bank`, respeitando `Size()` de cada banco (`V:411-425`). O fechamento antecipado no
  commit muda `bank_size` para os slots realmente usados (`V:376-382`, `query_cache/bank_base.h:55-60`).
  Portanto nem todo banco intermediário contém 256 slots. Não se pode calcular o endpoint usando divisão por 256.
- `BANK_SIZE=256` (`V:43`) é capacidade física, não teto lógico. Começando em banco vazio, 256 fatias cabem nele;
  a 257ª usa outro. Começando em `1:255`, a **segunda** já atravessa. Bancos novos crescentes podem esconder o erro:
  `ApplyBanksWideOp<true>` agrupa a união min/max por banco e itera `std::map` por índice físico (`V:429-447`);
  a cópia concatena essa ordem (`V:256-284`). O report calcula início + `size_slots-1` (`V:306-312`), presumindo
  que todas as fatias de seu intervalo estão contíguas e na ordem lógica no buffer.
- Reciclagem permitida: banco 0 fechado, sem refs e tick concluído; banco 1 corrente chega ao slot 255. O próximo
  banco pode ser o 0 (`query_cache/bank_base.h:80-91`, `V:82-84`), formando `1:255 → 0:0`. Para um report dessas
  duas fatias, a cópia põe `0:0` em byte 0 e `1:255` em byte 8. A fórmula do endpoint devolve **byte 16**, após
  os 16 bytes copiados. O buffer mínimo tem 2048 elementos (`V:549`), então não é necessariamente acesso fora
  da alocação: é leitura de posição **não preenchida por essa resolução**. Sonda aritmética confirmou o offset.
  A soma CPU segue a cadeia e é comutativa (`V:398-404`), logo não sofre esse erro de ordenação do prefixo GPU.
- Mesmo corrigindo o endpoint para a localização física final, um prefixo na ordem física não representa um prefixo
  temporal. Reports intermediários, resets e carry exigem um mapeamento lógico explícito. União de reports tampouco
  prova cobertura da corrente: `num_slots_used` conta todas as aberturas (`V:475`), mas a cópia só enumera
  `pending_sync` (`V:256`), inclusive intervalos reescritos/invalidados que só depois são filtrados (`V:292-296`).

**Os dois scans e 2048/2049 (verificado por leitura; sem compilação/execução dos shaders).**

| Fronteira/caminho | O que o código faz e consequência |
| --- | --- |
| Seleção | `P:441-446` escolhe S somente com basic/arithmetic/shuffle/shuffle-relative; N é um caminho real, não mero fallback teórico. |
| 256/257 | Um dispatch ainda; não resolve o problema da ordem dos bancos. S trabalha com 8 resultados por invocação e 256 invocações (`S:43-46`), N com 4 e 512 (`N:41-44`). |
| 2048 | Um dispatch completo (`P:463-464`). S executa scan local + entre subgroups (`S:125-170`); isso não prova toda largura de subgroup suportada. N tem defeito aritmético independente: em cada uma das 11 etapas só 512 invocações atualizam um elemento (`N:87,101-109`), embora haja 2048 elementos. O índice 2047 nunca é destino: nas etapas 0–9 o maior destino é 1023; na 10, 1535. Com 2048 entradas iguais a 1 e carry zero, seu resultado permanece **1**, não 2048. |
| 2049 | Dois dispatches, offsets 0 e 2048, limites locais 2047 e 0; min/max de reset continuam globais (`P:460-493`). S compara índices **locais** com min global (`S:88`) e deriva a invocação que grava carry do limite local (`S:94-110`). Ex.: reset global em 2048, min=max=2048: no segundo dispatch o elemento local 0 recebe o carry anterior, embora devesse começar em zero. N usa offset global para escolher base (`N:73`), mas lê `input_data[2048+...]` de arrays declarados com **2048** posições (`N:46-51,83`); também indexa `shared_data[max-1]` global numa memória compartilhada local (`N:132`). Não é suporte válido a uma segunda partição. |
| Última partição incompleta | Ambos carregam/gravam 2048 posições, sem guarda por quantidade (`S:91-92,122-123`, `N:82-83,124-125`). As alocações arredondam para potência de dois (`V:549-563`), mas os descritores expõem só `number_of_sums*8` (`P:467-468`). Para 257 ou 2049, acessos excedem o intervalo descrito; padding de alocação não prova validade nem inicialização. |
| Reset no meio | Os shaders adicionam o carry só antes do primeiro reset e subtraem o prefixo do último reset **para atualizar o carry** (`S:88-110`, `N:73,128-136`). Não subtraem esse prefixo de cada report posterior ao reset; não basta consertar os offsets de partição. |
| Dependência entre dispatches | O carry é SSBO compartilhado. A barreira posterior inclui compute-write → compute-read (`P:452,483-505`), portanto seria errado afirmar que não há dependência para leitura do carry. Não inclui destino SHADER_WRITE; a anterior tem origem TRANSFER_WRITE (`P:477-481`). Conferir também escrita/reuso do carry e snapshots na nova resolução; essa leitura não demonstra uma falha de barreira em execução. |

Sonda temporária Python, sem arquivo incorporado: simulação literal por etapas de `rd_id/wr_id` de N com vetor de
2048 uns deu endpoints 256→256, 257→257, 2048→1. Isso verifica o defeito de índice da aritmética determinística;
não é teste do shader real, de barreiras ou dos reports. Não se conclui que os casos 256/257 estejam corretos em Vulkan.

**Q2 / B2 — tabela do comportamento atual (verificado).** `F` abaixo é a lista lógica corrente; report guarda
snapshot do prefixo existente naquele instante. `A_cpu=amend_value`, `T_cpu=accumulation_value`;
`A_gpu` é o SSBO `accumulation_buffer`. Não são a mesma variável nem são atualizados na mesma fronteira.

| Evento/fronteira | Slots copiados/consumidos e estado resultante | Consumidor/parcial |
| --- | --- | --- |
| Habilitar/retomar | `C:190-200` chama Start; se não iniciado, reserva **novo** slot, estende F e grava BeginQuery (`V:169-183,472-497`). | Nenhuma publicação; preserva F enquanto não houver abandono. |
| Pausa/fim de render pass | EndQuery uma vez, `has_started=false`; não soma nem libera F (`V:187-195,213-214`, `vk_scheduler.cpp:489`). | Nenhum carry muda. Próxima retomada acrescenta slot, não reutiliza resultado já encerrado. |
| Report R | Pausa, duplica descrição de F e refs, põe R nas filas GPU/CPU (`V:345-369`); F continua viva e pode crescer. Sem F, R é zero marcado final (`V:356-358`). | Callback CPU é registrado depois (`C:265-312`); snapshot ainda não é valor final. |
| Submissão host atual | `vk_scheduler.cpp:388,469-471` chama Reset, que pausa, libera F e agenda zero de A_cpu/T_cpu; marca checkpoints e limpa `accumulation_since_last_sync` (`V:198-210`). Reports já criados conservam suas próprias refs. | Perda da continuidade entre submissões; GPU não recebe FillBuffer de zero nesse Reset, depende da resolução posterior. A troca por Close é necessária, insuficiente. |
| WFI sem report pendente | `C:363-374` pode retornar; mesmo chamado, Samples Presync retorna em `V:235`. | Não cria checkpoint; query longa sem report continua retendo F. |
| WFI com reports, ramo normal | Pausa; copia união dos reports, não F inteira; classifica report em cru ou scan por `accumulation_since_last_sync || size_slots>1` (`V:256-325`). Scan usa `num_slots_used`; sem multi, zera A_gpu (`V:327-330`). Depois replica F inteira para CPU, agenda `A_cpu=T_cpu`, abandona F, zera contadores de lote (`V:334-342,518-544`). | `SyncWrites` apenas publica descritores preparados (`V:221-229`). CPU ainda não consumiu queries; carry GPU pode cobrir quantidade diferente da réplica CPU. |
| Commit de flush/fence | `C:465-495` faz WFI, agenda unregister e move filas CPU; Push pausa e fecha banco (`V:376-382`). | Nenhuma soma CPU nesse passo. `SyncOperation` só enfileira (`fence_manager.h:73-75`). |
| Reset explícito guest | `engines/maxwell_3d.cpp:657-673` → `vk_rasterizer.cpp:854-860` → `V:198-210`. Abandona corrente; reports antigos permanecem, zero CPU é callback ordenado; checkpoints min/max guardam só primeiro/último reset do lote. | Nova época lógica, mas não há snapshot de carry próprio por época na representação atual. Não invalida retroativamente reports anteriores. |
| Conclusão assíncrona | Fencing espera fence real, Pop antes de callbacks (`fence_manager.h:260-265`; equivalente síncrono `:227-231`). Pop consulta query pool com WAIT (`V:86-90`), soma **cada snapshot inteiro**, marca final (`V:392-405`). Callback de R soma A_cpu, grava T_cpu e guest (`C:281-289`); réplica soma A_cpu, grava T_cpu e libera (`V:538-544`); depois amend copia T_cpu. | Não se somam reports cumulativos entre si: cada um recebe o mesmo amend de entrada do lote. Ordem de callbacks importa para reset/carry. Recursos dos reports saem no unregister posterior (`C:334-357`). |

**Qual parcial cada consumidor usa hoje (verificado):**

- **GPU (buffer cache, inclusive comandos/dados e condicional host):** usa só cópia do buffer cru ou prefix scan
  + A_gpu, conforme `V:298-325`; `SyncValues` copia offsets para buffers do guest no host (`V:1647-1656,1682-1698`).
  Não consulta A_cpu. Condicional de um valor chega a `HostConditionalRenderingCompareBCImpl`, que obtém o buffer
  sincronizado e resolve o predicado (`V:1475-1481,1445-1464`); não lê `query->value` para corrigir o carry.
- **Publicação CPU por callback:** snapshot cru somado em Pop, depois A_cpu (`V:398-405`, `C:281-289`);
  com timestamp grava 64 bits + timestamp, sem timestamp trunca para 32 bits. T_cpu recebe o resultado; só o amend
  agendado no checkpoint o torna base da próxima resolução (`V:335`). Não há soma CPU na mera submissão de comandos.
- **SemiFlush de leitura:** `query_cache/query_cache_base.h:65-72` usa `C:564-581`: quando final, copia
  `query->value` diretamente, sem adicionar amend ali. Como Pop marca final antes dos callbacks, esse flag sozinho
  não distingue cru de absoluto. A possibilidade de observação nessa janela é **hipótese de concorrência**, não
  corrida reproduzida; a proposta deve tornar o valor imutável/absoluto antes de anunciá-lo final, evitando depender
  dessa janela. `RequestGuestHostSync` libera fences (`C:585-586`), não é um novo cálculo de carry.
- **Fence relaxada:** `fence_manager.h:81-94,123-129` pode executar a operação antes do Pop; `C:273-279` detecta
  ausência do resultado e loga erro. É limite preexistente, não prova de publicação correta nesse modo. Um desenho
  que prometa a invariante para todo consumidor deve explicitar quando reports de amostras exigem conclusão real;
  adiar esses reports altera o custo/semântica desse modo e precisa constar do fechamento, sem mudar payloads de passagem.

**Contraexemplos B2 detalhados (deduções dos caminhos, valores não medidos em GPU):** as sequências abaixo
isolam Presync/Pop/callbacks, sem reset host adicional; ao precisar submeter para concluir, pressupõem a troca
proposta por pausa. No código atual, essa submissão acrescenta o reset já identificado e pode apagar também a
parcial CPU. São contraexemplos à suficiência da troca isolada, não relatos de execução do código modificado.

1. `reset → A → R1 → B → WFI`: R1 referencia A, F contém A+B. Só A é copiado; há dois slots usados. Se R1 tem
   um slot e não há carry, nem há scan: R1 GPU=A, A_gpu=0. A réplica CPU contém A+B e, após conclusão, A_cpu=A+B.
   Com `→ C → R2 → WFI` sem reset/submissão, R2 CPU=A+B+C, mas GPU usa cru C (o flag ficou false).
   Se R1 já tinha várias fatias, o scan passa a ler também a cauda não copiada ao calcular carry (`V:256,324,334`).
   A cauda não pode simplesmente ser descartada nem ser incluída retroativamente no valor de R1.
2. Mesmo sem cauda: `reset → A → R1 → WFI/conclusão → B → R2 → WFI`. Um slot em cada resolução:
   CPU R2=A+B, GPU R2=B; o FillBuffer de zero e o flag false são suficientes para a divergência (`V:298,327-341`).
3. `reset → A → R1 → reset → B → R2 → WFI`, com A/B de um slot, sem submissão intermediária: ambos reports
   são classificados como crus (`size_slots=1`, flag false), então A/B podem sair certos **nesse caso**. Mas com
   A de duas fatias e B de duas, ambos usam scan: o prefixo de R2 inclui A+B, embora o reset peça B. Subtrair A
   só do carry final não corrige o report (`S:92,107-110`, `N:125,132-136`). É necessário separar épocas no lote.
4. Reports múltiplos sem draws novos não representam deltas distintos: duplicam F (`V:360-365`). Somá-los como
   se cada report fosse trabalho novo duplica contagem. O checkpoint precisa de cursor de slots consumidos,
   não de contador de reports. WFI repetido sem novos slots também não pode consumir o carry de novo.

**Q3 — retenção, abandono e recursos (verificado; ausência de UAF não provada em execução).**

A corrente tem uma ref por slot (`V:474`), cada report e réplica adicionam suas refs (`V:364-365,534-535`);
Free as retira (`V:500-515`). Banco só recicla fechado + refs zero + tick livre (`query_cache/bank_base.h:63-64`,
`V:77-84`). Assim, pausar sem abandonar **retém** os bancos; não há evidência de que abandonar a cada submissão
seja necessário para evitar UAF. Pop termina de ler antes dos callbacks de réplica/unregister liberarem refs
(`fence_manager.h:263-265`, `V:538-544`, `C:480-495`). Essas proteções não autorizam reutilizar buffers sem garantir
ordem de todas as cópias/leituras: os buffers cru/intermediário e carry são persistentes, reutilizados por tamanho
(`V:547-590`), não destruídos na submissão. Uma implementação nova precisa de barreiras de reuso ou buffers por
pacote com aposentadoria pelo tick/consumo CPU; refs de bancos não protegem por si os VkBuffers.

Hoje não há limite finito de retenção para query legítima longa sem report: Presync retorna (`V:235`); refs da
corrente impedem reciclagem, e pool cresce (`query_cache/bank_base.h:80-91`). O pool só tenta reciclar o índice da
frente da fila, portanto um banco velho preso pode provocar alocações mesmo com outros mortos. Buffers de resolução
retêm o maior tamanho de cada classe até destruição; 32 entradas de tabela não são política segura de limite
(`V:549-587`: não há guarda para expoente >=32, nem para estreitamentos de offset/uniform para u32 em
`V:278`, `P:490-493`). **Não atribuir um teto seguro ao sistema atual.** Custos crescem com slots vivos,
reports duplicados e classes de buffers; não foram medidos.

**Q4 — Qualcomm proprietário / ARM proprietário / Mesa Turnip (verificado, não validado nessas GPUs).**

`V:238-244` pausa, limpa `pending_sync` e stash e retorna antes de cópias, scan, réplica, amend, abandono e zeragem
do lote. A fila CPU criada pelo report permanece (`V:368`); Pop soma o snapshot e callbacks publicam. Como F não é
abandonada no WFI, reports posteriores continuam incluindo suas fatias anteriores; A_cpu não avança pelo checkpoint
normal. Isso pode manter o valor CPU cumulativo enquanto F vive, mas retém seus bancos sem redução automática.
A submissão **atual** ainda os abandona/zera; só trocar por pausa transferiria essa retenção ilimitada para intervalos
entre resets. Não se pode depender da réplica/carry normal para esses drivers.

O bypass de dois valores em `V:1529-1531` encerra condicional host e retorna **true**: em
`engines/maxwell_3d.cpp:603-606` isso significa `execute_on=true`, não fallback CPU exato. Além disso o caminho de
**um** valor `V:1475-1481` não tem esse filtro de driver e ainda lê buffer cache. Logo não está provada correção do
consumidor GPU/condicional nesses drivers; publicação CPU eventual não resolve a visibilidade GPU no WFI. Não há
base para declarar esses drivers cobertos por NVIDIA/Windows. O motivo histórico do workaround e a viabilidade de
CopyQueryPoolResults nesses drivers continuam **hipóteses não investigadas externamente**; nenhum port do #121.

**Proposta de mecanismo para cumprir 7.5.1 (a conferir pelo planejador; não implementada).**

A unidade deve ser um **segmento de fatias ainda não consumidas de uma época de reset**, com sequência lógica
monotônica independente do índice do banco. O estado guarda época, cursor consumido, fatia ativa/fechada,
referências aos segmentos e snapshots de report `(época, posição final)`. Reset cria outra época; não apaga snapshots
anteriores. Um único caminho de checkpoint é usado por report, WFI e pressão de recursos, inclusive sem report.
A submissão só pausa; pode disparar checkpoint pelo limite, nunca reset lógico.

1. No **report**, fechar a fatia e fazer checkpoint exatamente até sua posição antes de aceitar trabalho posterior;
   o snapshot passa a apontar para um total absoluto imutável. Reports sem novos draws reaproveitam esse total
   (inclusive zero após reset), em vez de somar o prefixo novamente. Na **pausa/submissão**, só terminar a fatia;
   na retomada abrir outra. No **WFI**, consumir também a cauda sem report num checkpoint próprio, sem alterar
   snapshots anteriores. No **reset**, descartar apenas a cauda que não tem consumidor e abrir total zero da nova
   época; snapshots antigos continuam vivos até conclusão. Na **conclusão**, finalizar os totais CPU na sequência
   de checkpoints e publicar/liberar cada snapshot uma vez. Nada busca resultado de query ainda ativa.
2. Resolver cada segmento limitado em **ordem lógica**, fornecida por spans explícitos `(banco, geração, início,
   quantidade, offset lógico)`. Copiar uma vez cada slot desde o cursor anterior. Reports não indexam soma por
   `start_bank + size_slots`; apontam para o total imutável de seu checkpoint. Reduzir a soma do segmento a um u64
   e adicionar ao total da época: `T(e,k)=T(e,k-1)+sum(segmento_k)`, aritmética u64; reset só muda e.
   Uma redução serial GPU simples por segmento é alternativa conservadora ao prefix scan: não precisa de prefixos
   intermediários porque o report já fecha um segmento. Se mantiver scan, corrigir **ambos** shaders, cobertura,
   padding/descritores, reset e dependências; não reutilizar o scan atual como prova.
3. GPU mantém carry por época e snapshots imutáveis para os reports; uma única fatia também passa pelo **add do
   carry**, sem bypass cru nem zeragem por ser curta. Cada checkpoint escreve novo total e snapshot antes de
   publicar no buffer cache. CPU recebe os **mesmos spans/cursor**, soma deltas após GetQueryResults, e encadeia
   totais por época na ordem de eventos do fencing; cada report usa seu total absoluto, não `amend_value` global
   mutável. Marcar final só depois de absoluto para callback **e** SemiFlush. CPU/GPU usam a mesma fórmula, não
   necessariamente o mesmo armazenamento. Cauda B fica no checkpoint seguinte a R1; nenhum consumidor de R1 vê B.
4. Limite candidato concreto para fechar: **256 fatias por segmento**, no máximo **8 pacotes em voo** por streamer,
   contando pacotes de report/reset e os que ainda aguardam publicação CPU, não só queries abertas. Cada report
   mesmo sem novas fatias precisa ou compartilhar snapshot com lifetime contado, ou ocupar esse orçamento.
   No limite, pausar, selar/enfileirar o pacote (inclusive sem report), submeter e aposentar o mais antigo antes
   de reservar mais. A espera só cobre trabalho Vulkan **já submetido**, não espera guest nem segura mutex de
   cache/guard de fence necessário ao consumidor. Não chamar Finish/Flush recursivamente de SubmitExecution:
   pressão é tratada antes da reserva no dono de gravação; submissão apenas fecha operações já preparadas.
   Snapshots mantidos pelo cache após publicação devem perder refs aos slots e guardar só valor absoluto;
   mapas de endereços guest continuam custo separado do cache, não justificativa para reter query pools.
   Falha de alocação/device loss/limite inválido é erro explícito, nunca reset disfarçado. Constantes são proposta,
   não orçamento medido: fechá-las ou escolher outras antes de implementar.
5. Lifetime: pacote possui refs dos bancos até completar **CPU Pop + cópia/redução GPU**, usa geração para recusa
   de ID reciclado, e snapshots/carry não são sobrescritos antes de seus consumidores. Quando a corrente é
   transferida a um pacote, suas refs passam a ele; abandonar não libera dados não consumidos. Fazer progresso
   de aposentadoria pelo protocolo do fencing atual, sem mover dono dos caches/scheduler, sem consulta na frente
   do split e sem depender de Composite como dono. `fence_manager.h:263-265` é a ordem a preservar, não autorização
   para compartilhar novos campos mutáveis sem sincronização. Caps incluem épocas antigas ainda em voo.
6. Nos três drivers especiais, o checkpoint CPU e sua aposentadoria devem existir **mesmo sem scan GPU**. Opção
   conservadora: no WFI/consumidor GPU, submeter/esperar pacote e total CPU, subir snapshot absoluto ao buffer cache
   antes de continuar; condicional deve usar esse valor ou fallback CPU realmente sincronizado. Isso substitui o
   early return para reports de amostras; não habilita às cegas o caminho GPU evitado pelo workaround. O mesmo
   total CPU atende leitura e callback. O fechamento deve incluir reports de amostras que hoje são publicados cedo
   por fence relaxada: ou exigir conclusão para eles, com custo declarado, ou delimitar explicitamente a concessão
   já existente; não alegar invariante universal com `IsFinalValueSynced` falso.

**Por que a proposta satisfaz a contabilidade (argumento, não validação de implementação):** cada slot pertence a
um único segmento da época e avança o cursor uma vez; por indução, cada T é a soma desde o reset até seu checkpoint.
Report referencia o T de sua posição, sem depender dos checkpoints posteriores. Pausa/submissão só particionam essa
soma; pressão troca slots por total, sem apagar parcelas. Reset separa épocas e conclusão atrasada não muda o total
de outra época. A prova depende de cópias corretas, ordem/barreiras, lifetime e progresso da espera descritos acima;
ainda precisa dos testes Vulkan. Precisão do valor individual continua a da flag atual High (`V:178-180`), sem mudar
política de precisão nem prometer exatidão numérica do hardware com query não precisa.

**Alternativas e custos (estimados, não medidos):**

| Alternativa | Condição para cumprir a invariante | Custo/limite |
| --- | --- | --- |
| Segmentos + redução GPU proposta | Consertar representação e publicar carry/snapshots por época; caminho CPU especial sincronizado. | O(slots) cópias e soma; um dispatch por checkpoint com trabalho novo, refs/metadata O(slots em voo + reports). Report força checkpoint mais cedo; 256/8 limitam retenção a até 2048 fatias em pacotes, mais a construção limitada do corrente, e podem introduzir waits. Desempenho da redução serial/dispatch por report precisa A/B. |
| Preservar prefix scan em lotes | Mesmos spans/épocas/cursor e cap; corrigir S/N e barreiras, snapshots e cauda. | Menos dispatches por report se agrupar; mais complexidade de prefixos segmentados, descritores/padding e testes de subgroups; duas implementações GPU a validar, checkpoints <=2048 ou algoritmo multietapas correto. Cap não é reset. |
| Resolver tudo na CPU em cada fronteira necessária | Checkpoints/épocas idênticos; esperar conclusão, somar spans e subir valor antes de consumidor GPU. | Elimina os dois scans; maior número de submissões/esperas/readbacks/uploads e serialização CPU/GPU, inclusive WFI/report. Correto em princípio sem depender do scan, mas viabilidade/custo nos drivers especiais requer hardware. Bom caminho conservador, não “sem custo”. |
| Reter tudo até report/reset | Ordenação/scan/carry ainda precisam de correção; report não consome cauda futura. | Crescimento sem limite em query sem report; report repetido pode custar O(prefixo) CPU. Só serve se declarar limite com erro explícito, ou acrescentar redução/backpressure; reset por BANK_SIZE e descarte silencioso não atendem 7.5.1. |

**Extração pura usada pela produção: viável, com escopo maior que trocar uma chamada (proposta).** Extrair um
planejador de eventos/contabilidade sem Vulkan: recebe Start/Pause/Report/WFI/Submit/GuestReset/Complete e IDs de
recursos com geração; produz segmentos ordenados, snapshots de época, ações de reduzir/publicar/aposentar e estado
de orçamento. O streamer **deve usar essas decisões**, inclusive mapa de offsets/cursor e adição u64; o fake fornece
somente valores dos slots, alocação/ticks e atraso de conclusão. Totais CPU e pedidos ao redutor GPU derivam dos
mesmos segmentos; não testar um modelo que mantém outra lista/ordem que a produção ignora. Pool e APIs Vulkan,
gravação de comandos, shaders/barreiras e sincronização entre threads ficam no adaptador e exigem validação real.
Não se extraiu código agora; não há prova de tamanho final do diff nem teste novo declarado como cobertura.

Casos obrigatórios do futuro teste: B1 `1:255→0:0`, bancos fechados parcialmente e gerações recicladas; 256/257 e
2048/2049 fatias com partições distintas; B2 R1/cauda B, carry após fatia única, WFI repetido e sem report, múltiplos
reports no mesmo ponto, reset entre reports de várias fatias, zero após reset, conclusão atrasada de época anterior,
reports reescritos/invalidados e liberação após dois consumidores, cap sem reports e cap com muitos reports/épocas.
Comparar absoluto CPU e entradas/saídas do redutor GPU com soma de referência, incluindo overflow u64. Mutantes:
ordem física, endpoint antigo, cursor não avançado, cauda perdida/dupla, raw sem carry, reset afetando época antiga,
free antes do segundo consumidor e cap zerando. Cada um deve derrubar asserção pelo executor comum.

**Verificação desta entrega e próximo passo.** Leitura dos caminhos citados, duas sondas aritméticas temporárias
(offset reciclado e índices de N), `git diff --check`; nenhum harness de produção, mutação, sanitizer, MSVC, shader,
Vulkan, jogo ou A/B. Não se alterou código a compilar; `vk_query_cache.cpp`, `vk_compute_pass.cpp`,
`vk_scheduler.cpp` e templates de C foram apenas lidos (Vulkan não compila nesta nuvem, AGENTS 6).
O planejador confere e escolhe mecanismo, caps/esperas e alcance dos drivers/fences; novo mecanismo/contrato/thread
não visto exige delta ao revisor antes de codar. Depois: teste puro realmente compartilhado + mutações e teste Vulkan
com valores CPU/GPU, duas variantes do scan se mantidas, retenção/ticks/reciclagem e drivers especiais em hardware
próprio. Windows/NVIDIA não valida Qualcomm/ARM/Turnip. A/B FE/Bananza contra pai da futura mudança, nas mesmas
cenas/configuração e com diagnóstico que confira **valores**, não só frequência de travessia; declarar submits/waits
extras e medir custo normal sem instrumentação perturbadora. Nenhuma implementação autorizada por esta subseção.

#### 7.5.4 Decisão do planejador sobre 7.5.3 (2026-11-08, árvore `6f694f6`)

**Conferido:** a investigação mostra que trocar reset por pausa não basta (B1 ordem física/reciclagem e endpoint por
`start_bank + size_slots`; B2 cauda depois do report, bypass da fatia única, ramo dos três drivers). A proposta
(segmentos por época com cursor, snapshots absolutos, redução em ordem lógica, limites 256/8 com aposentadoria, CPU
e GPU pela mesma contabilidade) é coerente com a invariante de 7.5.1, mas é **um mecanismo novo** para o cache de
queries: estruturas, esperas por pressão de recursos e caminho próprio para os três drivers. Pelos gatilhos de AGENTS 2
voltaria ao revisor como delta antes de codar, e a implementação é grande, de risco (queries condicionam desenho e
lógica do jogo) e com custo a medir.

**Decisão: adiar o conserto e medir antes se ele importa nos nossos jogos.** O efeito de 7.5 em FE, Bananza e
Pokopia é hipótese: o relato externo é de outro jogo (OoT). A primeira fatia da pipeline preserva as submissões
(`architecture-plan.md` 5.2.2, item 4), então 7.5 não bloqueia a linha principal.

**Passo seguinte (classe localizada, diagnóstico sob `BackStats::Enabled()`):** contar, por relatório,
(a) quantas vezes a submissão zera o contador de amostras **com uma query de amostras aberta ou com fatias ainda não
reportadas** (`EndPendingOperations`, `vk_scheduler.cpp:469-471`; estado do `SamplesStreamer`), e (b) quantos reports
de amostras o jogo pede (`WriteCounter` do streamer, `vk_query_cache.cpp:345`). Uma linha no relatório do BackStats;
nada muda em execução. Isso não valida conserto nenhum (T1.3/7.5.2: frequência não prova correção); serve só para
priorizar: com (a) = 0 nos três jogos, 7.5 fica como lacuna conhecida de prioridade baixa; com (a) > 0, a proposta de
7.5.3 vai ao revisor como delta e entra na fila depois do A3/A4.
#### 7.5.5 Escolhas do planejador para o mecanismo de 7.5.3 (2026-11-08; delta ao revisor antes de codar)

**Mudança de prioridade (usuário, 2026-11-08):** o conserto pesado entra agora, sem esperar o diagnóstico de 7.5.4. O
relato externo do defeito (flashes brancos de um quadro) é justamente do Ocarina, que o usuário quer jogar junto com o
FE. O diagnóstico de 7.5.4 vira parte da validação (contar e conferir valores), não um portão.

**Mecanismo escolhido:** o de 7.5.3, itens 1–6, com estas escolhas fechadas:
1. **Redução serial na GPU por segmento** (primeira linha da tabela de alternativas), não o prefix scan atual: cada
   checkpoint fecha um segmento em ordem lógica e soma no total da época. Os dois shaders de scan saem do caminho de
   amostras (não são corrigidos nem reaproveitados como prova). Se a redução por dispatch custar acima do orçamento no
   A/B, a alternativa é agrupar segmentos, não voltar ao scan.
2. **Limites iniciais 256 fatias por segmento e 8 pacotes em voo por streamer**, como constantes nomeadas, com erro
   explícito (nunca reset) em falha de alocação ou limite inválido; o A/B decide se mudam.
3. **Três drivers especiais (Qualcomm/ARM/Turnip):** checkpoint e total pela CPU (item 6 de 7.5.3), substituindo o
   retorno antecipado para amostras; declarado como não validado no hardware (o usuário só tem NVIDIA).
4. **Fence relaxada:** manter a concessão existente e **delimitá-la** por escrito (reports de amostras publicados cedo
   continuam sem `IsFinalValueSynced`), sem esperas novas; a invariante vale para os demais caminhos.
5. **Contabilidade pura compartilhada** (extração de 7.5.3): obrigatória; o streamer usa as decisões dela, e os casos e
   mutantes listados em 7.5.3 são o mínimo.
6. Validação: build e `tests.exe`; diagnóstico com valores (não só frequência), desligado por padrão; A/B FE no ponto
   de medida e uma cena do Bananza contra o pai; Ocarina quando bootar (`docs/ocarina-plan.md`).

**Pergunta ao revisor (só o delta):** o mecanismo de 7.5.3 com as escolhas 1–5 cumpre 7.5.1 e as exigências de 7.5.2?
Algum [B] na redução serial, nos limites com aposentadoria, no caminho CPU dos três drivers ou na delimitação da fence
relaxada?
#### 7.5.6 Revisão do delta 7.5.3/7.5.5 (revisor, 2026-11-08, árvore `eb36db3`)

**Veredito: mecanismo aceito para o fechamento, sem [B] novo no delta.** O planejador pode consolidar 7.5.3
itens 1–6 com as escolhas de 7.5.5. Isso resolve **no desenho** os requisitos B1/B2 de 7.5.2; não declara o
bug corrigido nem autoriza implementar pelo rascunho antigo. Não é nova revisão geral de 7.5 ou do A3/A4.
Referências de código abaixo relativas a `src/video_core/`. Argumento verificado por leitura, sem resultado GPU.

**Bloqueantes desta parte:** nenhum. Os B1/B2 históricos ficam preservados em 7.5.2 como motivo da substituição
do mecanismo, não como pendências adicionais a esse desenho. A implementação ainda precisa demonstrá-lo.

**Por que o delta atende:**

- Segmentos limitados e spans com ordem lógica/geração substituem a concatenação física e o endpoint antigo
  (`renderer_vulkan/vk_query_cache.cpp:256-312,411-447`). Cursor consome cada fatia uma vez; checkpoints por pressão
  também sem report e 256/8 com aposentadoria resolvem retenção sem reset por limite. Cap inclui épocas antigas,
  pacotes aguardando CPU e snapshots de reports sem trabalho novo, como exige 7.5.3 item 4.
- T(e,k) absoluto imutável por checkpoint separa report, cauda, WFI e reset. Uma fatia passa pelo carry; reports
  repetidos reaproveitam valor, e reset não muda reports antigos. Elimina as duas falhas de B2 sem somar reports
  cumulativos como deltas. Final só depois do absoluto atende callback e SemiFlush, sem amend global posterior.
- Redução serial por segmento dispensa prefixos intermediários porque cada report delimita seu checkpoint.
  Retirar ambos os scans do caminho de amostras evita depender de sua ordenação/padding/partições antigas;
  não obriga consertá-los para consumidores fora deste recorte. CPU e pedidos GPU saem dos mesmos spans/cursor,
  com a mesma soma u64, não de um modelo paralelo.
- Nos três drivers especiais, 7.5.3 item 6 **inteiro** integra a escolha: checkpoint CPU, submissão/conclusão,
  upload do absoluto antes do consumidor GPU e condicional realmente sincronizado. Apenas remover o early return
  de Presync (`vk_query_cache.cpp:238-244`) não implementaria a escolha; publicação CPU eventual não a substitui.
  Fence relaxada está explicitamente fora da promessa universal de valor publicado, mantendo a concessão existente.

**[D] para o fechamento e revisão do diff:**

- **Drivers e condicional:** escrever o requisito de 7.5.3 item 6 por inteiro no fechamento. O bypass de dois valores
  (`vk_query_cache.cpp:1529-1531`) devolve execute-on, e o de um valor usa buffer cache (`:1475-1481`); conferir ambos,
  sem liberar o primeiro como se fosse fallback exato. Não há evidência de hardware Qualcomm/ARM/Turnip nesta rodada;
  Windows/NVIDIA não o valida. A escolha CPU é mecanismo conservador a verificar, não uma prova de driver.
- **Fence relaxada:** delimitar exatamente reports IsAFence e configuração que pode publicar cedo, conforme
  `query_cache/query_cache.h:252-264,273-279` e `fence_manager.h:81-94,113-129`. Não transformar a concessão em nova
  falha silenciosa nem usar flag final falsa como absoluto. Ela não relaxa lifetime/caps nem a obrigação de conclusão
  antes do consumidor GPU sincronizado. Distinguir nos logs os casos excluídos da invariante e os valores verificados.
- **Espera/aposentadoria:** o protocolo atual faz Pop antes dos callbacks (`fence_manager.h:260-265`), mas Flush/tick
  sozinho não executa Pop. A pressão sem report precisa fazer progresso de CPU **e** GPU sem esperar callback ainda
  não enfileirado, sem segurar cache/guard necessário ao fencing e sem Flush recursivo em SubmitExecution. Isso já é
  requisito de 7.5.3 itens 4–5: conferir a sequência concreta no diff e testar 9º pacote/épocas e ausência de reports.
  Não trocar essa exigência por aumentar o limite ou por tratar conclusão GPU como liberação CPU.
- **Redutor e custo:** ordenar query-copy → redução → consumidor e reuso de carry/snapshots, incluindo dependências
  de escrita além das de leitura. Soma é u64 com overflow modular; flag de precisão continua a vigente, sem prometer
  contagem exata em níveis não precisos. 256/8 são caps de fatias/pacotes, não bytes totais medidos dos bancos,
  buffers/metadata e cache de endereços. Declarar retenção física e waits; A/B decide o custo dos dispatches por report.
- **Validação:** contabilidade realmente usada pelo streamer e mutações de 7.5.3, valores CPU/GPU confrontados com
  oráculo independente, partições iguais/diferentes, cauda, reciclagem e conclusão atrasada. Se scans saem de amostras,
  não cobrar teste de ambos como mecanismo novo desse caminho. MSVC e A/B FE/Bananza contra pai da futura mudança;
  Ocarina quando bootar. Instrumentação de valores pode alterar submits/waits: custo normal medido sem ela.

**Verificação:** só leitura de 7.5.1–7.5.3/7.5.5 e das fronteiras relevantes de scheduler, streamer, cache e fencing,
com arquitetura 2.2. Nenhuma compilação, harness, sonda aritmética, mutante, sanitizer, consulta externa, Vulkan,
MSVC, jogo ou A/B; não repeti a investigação do codador sem suspeita nova que exigisse execução. As sondas de 7.5.3
continuam atribuídas àquela entrega. Próximo passo é o desenho fechado consolidado; retorno só pelo delta que
mudar mecanismo/contrato/dono/thread/escopo ou pelo futuro diff, conforme AGENTS 2.

#### 7.5.7 Desenho fechado do 7.5 (planejador, 2026-11-08, árvore `22f653a`)

O desenho é **7.5.3 itens 1–6 com as escolhas de 7.5.5**, aceito em 7.5.6 sem [B]. As deixas de 7.5.6 entram como
requisitos, sem mudar o mecanismo:
1. **Drivers especiais e condicional:** item 6 de 7.5.3 por inteiro; conferir os dois bypass do condicional
   (`vk_query_cache.cpp:1475-1481` de um valor, `:1529-1531` de dois valores, que hoje devolve execute-on) e não tratar o
   segundo como fallback exato. Declarado não validado em hardware (só NVIDIA disponível).
2. **Fence relaxada:** delimitar exatamente os reports `IsAFence` e a configuração que publica cedo
   (`query_cache.h:252-264,273-279`; `fence_manager.h:81-94,113-129`); sem flag final falsa usada como absoluto; a
   concessão não relaxa lifetime, limites nem a conclusão antes de consumidor GPU sincronizado; os logs separam os casos
   fora da invariante dos verificados.
3. **Espera e aposentadoria:** pressão sem report faz progresso de CPU e GPU sem esperar callback ainda não enfileirado,
   sem segurar cache ou guard que o fencing usa e sem `Flush` recursivo em `SubmitExecution` (o Pop acontece antes dos
   callbacks, `fence_manager.h:260-265`, e `Flush`/tick sozinho não faz Pop). Testes do 9º pacote, de várias épocas e
   sem nenhum report. Não trocar isso por limite maior.
4. **Redutor:** ordem query-copy → redução → consumidor, com dependências de escrita e de leitura, e reuso de carry e
   snapshots só depois dos consumidores; soma u64 modular; flag de precisão vigente (sem prometer contagem exata fora
   do nível alto); 256/8 são limites de fatias e pacotes, e a retenção física (bancos, buffers, metadados) e as
   esperas são declaradas.
5. **Validação:** contabilidade pura usada pelo streamer, mutações de 7.5.3, valores CPU e GPU contra um oráculo
   independente (partições iguais e diferentes, cauda, reciclagem, conclusão atrasada); os scans saem do caminho de
   amostras e não se cobra teste deles como mecanismo novo; MSVC, A/B FE e Bananza contra o pai (custo medido sem a
   instrumentação de valores), Ocarina quando bootar.

Ordem do codador: depois do K1 e dos dois [B] do A3/A4 (13.18).
#### 7.5.8 Execução interrompida: lifetime dos reports de fence relaxada (codador, 2026-11-08)

**Base `ddd4713`. 7.5 NÃO implementado/entregue.** Interrompido pela regra do usuário e do AGENTS 2:
lacuna de contrato de lifetime/escopo, não escolha de nome ou de helper. K1 e o delta B1/B2 de A3/A4
foram entregues antes, separadamente. Nenhuma exploração incompleta do 7.5 foi deixada no dev.

**Achado verificado por leitura, referências da base acima:**
- `src/video_core/engines/maxwell_3d.cpp:567-583`: Release curto marca `IsAFence` e encaminha o
  `query_type` do registro, sem limitá-lo a Payload. Assim o caminho abaixo também pode receber amostras.
- `src/video_core/query_cache/query_cache.h:250-264`: o streamer cria o report **antes** de receber
  o flag IsFence; `is_synced` é a concessão de fence, não prova de valor final. Condição exata:
  `(Default ? !High : !Balanced && !Accurate) && IsAFence`.
- `src/video_core/fence_manager.h:81-95`: nessa configuração SignalFenceCoalesced executa o callback
  imediatamente; não passa por Commit/Pop primeiro. O callback recusa valor sem IsFinalValueSynced
  (`query_cache.h:273-279`), como deve: não se pode publicar o zero inicial como absoluto.
- **Depois disso**, `query_cache.h:313-317` chama `streamer->Free(new_query_id)` e retorna **antes**
  de registrar o report em cached_queries. No SamplesStreamer existente, `vk_query_cache.cpp:367-368`
  já colocou esse ID em pending_sync e pending_flush_queries; `:500-506` solta as refs do snapshot e
  chama ReleaseQuery. `query_stream.h:126-141` devolve esse ID ao pool e reconstrói o objeto por
  placement-new no próximo BuildQuery que o retirar da fila.
- O rastreamento de invalidação/reescrita depende de cached_queries
  (`query_cache/query_cache_base.h:60`, `query_cache.h:317-329,545-550`). Só guardar um snapshot puro
  fora do slot não inclui o report cedo nesse protocolo de invalidação de endereço.

**Contraexemplo deduzido, NÃO reproduzido em GPU/harness:**
`draw A → report de amostras R1/Release curto em fence relaxada → draw B → report R2 → WFI/Pop`.
Escolha uma fila de slots livres inicialmente vazia. R1 entra nas filas de sync/flush, o callback cedo
recusa o valor não final e Free torna seu ID reutilizável. R2 pode receber o mesmo ID. As filas antigas
passam a encontrar o objeto de R2, não o snapshot de R1. Reter apenas os bancos/pacotes não conserva a
identidade do report. Se o guest sobrescrever/inutilizar o endereço após a liberação cedo, R1 também
não está no mapa que levaria a invalidação ao objeto retido. Não afirmo UAF de banco reproduzido nem
que esse fluxo ocorreu nos jogos; a perda de identidade/lifetime segue das operações acima.

**O ponto a fechar.** 7.5.5 item 4 mantém a concessão sem esperas novas; 7.5.7 item 2 afirma que ela
não relaxa lifetime, limites nem conclusão antes do consumidor GPU sincronizado. Isso deixa por
especificar o dono/identidade e a aposentadoria desses reports depois do Free cedo, incluindo quem
recebe invalidação/reescrita e quem remove o registro. Não posso substituir isso por flag final falsa,
ignorar a fence, aumentar o cap ou excluir o caminho da prova de lifetime.

Adiar a reutilização do slot no streamer resolve só uma parte: o retorno antes de cached_queries
continua sem encaminhar invalidações de endereço ao report. Registrar esses reports e retirá-los após
Pop, ou criar uma identidade independente com invalidação e aposentadoria próprias, muda o protocolo
entre QueryCacheBase, streamer e fencing; essa escolha de contrato não foi fechada como mecanismo em
7.5.3/7.5.5. Precisa do fechamento do planejador e, se introduzir mecanismo/dono/lifetime não visto,
do delta ao revisor, conforme AGENTS 2. A decisão deve dizer também o que acontece com a sobrescrita
CPU depois de Release cedo e antes da materialização GPU, sem transformar a concessão de leitura em
permissão de reutilizar dados ainda consumidos.

**Para retomar:** fechar esse ciclo no desenho e acrescentar o contraexemplo acima aos testes/mutantes:
slot reutilizado antes de Pop; endereço reescrito/invalidação após fence cedo; consumidores CPU e GPU;
nenhuma publicação de absoluto sem final. Os casos/mutantes e os limites 256/8 de 7.5.3 continuam
obrigatórios; não foram substituídos por esse achado. Não se reabriu a escolha de redução serial.

**Trabalho e validação desta tentativa.** Foi esboçada uma extração de contabilidade e uma adaptação
Vulkan, ainda sem compilação/testes, antes de perceber a interação de Free cedo com as filas/mapa.
Ao identificar o contrato, parei. Todo esse rascunho foi retirado da árvore e preservado somente como
scratch fora do repositório (`/workspace/work/7.5-exploration`), sem push de código parcial nem promessa
sobre sua correção. O dev de produção permanece no estado validado da entrega anterior.

Somente leitura da cadeia, confronto com 7.5.3/7.5.5/7.5.7 e `git diff --exit-code` após retirar o
rascunho (árvore limpa antes deste relato). **Zero casos do 7.5 executados**, nenhum mutante, sanitizer,
checagem de sintaxe Vulkan, shader, MSVC, tests.exe, jogo ou A/B. Não se compilou nenhum vk_* nem
kernel/core/gpu/buffer-cache vedado pelo AGENTS 6. Não há validação de vazamento deste item. O novo
harness e a validação real permanecem pendentes junto com a implementação, até fechar o contrato.

#### 7.5.9 Decisão sobre a lacuna de 7.5.8 (planejador, 2026-11-08, árvore `88f10c1`; delta ao revisor)

**Conferido:** como em 7.5.8. A concessão `is_synced` (`query_cache.h:263`) vale na **configuração padrão** do usuário
(`gpu_accuracy=Low`, comportamento de fence padrão: `!IsGPULevelHigh()`), para todo report com `IsAFence`. Nela o
callback roda cedo pela fence coalescida (`fence_manager.h:81-95`), recusa o valor não final (`query_cache.h:273-279`)
e o ID é liberado na hora (`:313-317`), embora o `SamplesStreamer` ainda o guarde em `pending_sync` e
`pending_flush_queries` (`vk_query_cache.cpp:367-368`). Para amostras, isso já é hoje uma publicação perdida (o
callback só registra o erro "not synchronized") mais um ID reutilizável ainda referenciado.

**Decisão (mecanismo):** a concessão de liberação cedo vale **só para reports cujo valor é final na criação** (o
streamer o marca `IsFinalValueSynced` no `WriteCounter`, como o Payload e o Stub). Um report de amostras (ou de outro
contador acumulado) com `IsAFence` segue o caminho normal mesmo com fence relaxada: entra em `cached_queries` (recebe
invalidação e reescrita), sua operação vai por `SyncOperation` (depois do Pop, na ordem do fencing) em vez da fence
coalescida, e é desregistrado e liberado pelo `pending_unregister` como os demais. Sem flag final falsa, sem espera
nova no produtor (a operação só roda quando o fencing chega nela), sem aumentar limites.

**Efeito declarado:** muda o padrão para reports de amostras com `IsAFence` em fence relaxada: passam a ser publicados
com o valor final, mais tarde (na ordem do fencing), em vez de não publicados. Entra no A/B do 7.5 (custo e imagem).
Payload e demais reports finais na criação não mudam.

**Testes acrescentados (7.5.8):** slot reutilizado antes do Pop (o contraexemplo `A → R1 fence → B → R2 → WFI`);
endereço reescrito e invalidado depois da fence cedo; consumidores CPU e GPU; nenhuma publicação de absoluto sem final;
Payload com fence relaxada continua com liberação cedo.

**Pergunta ao revisor (só este delta):** restringir a concessão aos reports finais na criação, com as amostras pelo
caminho normal, fecha a identidade, a invalidação e a aposentadoria pedidas em 7.5.8, sem [B] novo? Se sim, 7.5.7 +
7.5.9 é o desenho fechado.
#### 7.5.10 Revisão do delta 7.5.9 (revisor, 2026-11-08, árvore `cd25fdd`)

**Veredito: ajustar; resposta à pergunta final de 7.5.9: ainda não, dois [B] juntos abaixo.** A retenção das
amostras até Pop/callback resolve a reutilização prematura do ID no contraexemplo R1/R2 de 7.5.8 e as inclui
no mapa de invalidação. Porém, manter os reports finais na criação no caminho cedo e trocar os demais apenas
por SyncOperation deixa duas interações sem contrato suficiente. **7.5.7 + 7.5.9 ainda não é fechamento
liberado para implementar.** Não reabro redução serial, 256/8 ou o caminho dos drivers especiais.
Referências relativas à raiz; os contraexemplos são deduções por leitura, não reprodução Vulkan/jogo.

**Todos os bloqueantes desta parte:**

- **[B] B1 — uma publicação antiga adiada pode sobrescrever um report final mais novo.** Na configuração
  relaxada, considere `draw A → R1(amostras, IsAFence)@X → R2(Payload final, IsAFence)@X → fence normal/Pop`,
  sem invalidação CPU intermediária, com valores distintos. Pela proposta, R1 fica em cached_queries com a
  operação adiada; R2 continua publicando imediatamente e retornando após Free, **antes** da consulta ao mapa
  que marcaria o report anterior como IsRewritten (`src/video_core/query_cache/query_cache.h:264-296,313-329`).
  `RasterizerVulkan::Query` só encaminha CounterReport, sem invalidar X (`vk_rasterizer.cpp:1006-1008`). Quando
  a fence posterior faz Pop e executa a operação de R1, esta testa IsInvalidated e IsFinalValueSynced, mas
  escreve em X sem reconhecer a publicação posterior já feita (`query_cache.h:265-293`;
  `fence_manager.h:118-129,263-265`). Assim o valor mais novo de R2 pode ser substituído pelo antigo de R1.
  O caminho GPU também depende da marca de reescrita para omitir a escrita antiga
  (`vk_query_cache.cpp:287-313`); guardar R1 no mapa não basta se R2 cedo o ignora. Isso passa a importar
  justamente porque R1, antes recusado sem final, será publicado pelo delta. Vale também para outros reports
  finais no caminho cedo; não é resolvido pelo cap nem por reter bancos.
  **Para encerrar:** fechar a ordem/supressão das publicações sobrepostas entre o caminho adiado e o cedo,
  incluindo a retirada de cada identidade sem apagar o registro mais novo. Acrescentar R1 amostras → R2
  Payload no mesmo endereço aos testes CPU e GPU, com valores distintos, Pop atrasado, reescrita/invalidação
  e mutação que permita a publicação antiga vencer. Não basta verificar amostra contra amostra ou Payload
  isolado. A revisão não escolhe entre mecanismos que preservem essa ordem.

- **[B] B2 — SyncOperation não garante que haverá fencing para publicar/aposentar a amostra.** A função só
  acrescenta o callback a uncommitted_operations (`src/video_core/fence_manager.h:73-75`); não cria fence nem
  marca coalesced_pending. A liberação coalescida atual faz essa marca (`:81-95`), que dispara o progresso no
  fim de lista/idle (`:98-102,148-161`). Contraprova do desenho: fila inicialmente sem fence/coalescência
  pendente, `draw → Release curto de amostras não final → fim da lista`, CPU aguardando esse report, sem
  Payload/syncpoint/fence posterior. Com a troca literal por SyncOperation, fim de lista chama
  ReleaseFences(false) e idle chama FlushCoalesced/FlushCommands, mas nada cria a fence necessária
  (`src/video_core/dma_pusher.cpp:46-57`; `src/video_core/gpu.cpp:245-248`;
  `src/video_core/renderer_vulkan/vk_rasterizer.cpp:1294-1295,1338-1349`). Submit do scheduler ou WFI sozinho
  não é Commit/Pop/callback. Mesmo RequestGuestHostSync só chama ReleaseFences sem force
  (`query_cache.h:585-586`). O ID pode ficar retido e o valor nunca publicado, embora o trabalho GPU termine;
  pressão por um nono pacote não ajuda quando não chega mais trabalho.
  **Para encerrar:** declarar o gatilho e o dono que garantem Commit/submissão/conclusão/Pop/operação/retirada
  dessa nova classe de release, sem depender de outro comando guest nem esperar no produtor com locks.
  Testar uma única amostra fence seguida de idle/CPU esperando, sem outra fence/report, com conclusão
  atrasada e mutação que retire o gatilho. Manter também os testes de pressão/épocas sem reports de 7.5.7.

**[D] Demais pontos conferidos e limites:**

- Com o callback realmente adiado e coberto por uma fence, a ordem Pop → operações → UnregisterPending conserva
  o slot até a materialização; a retirada compara QueryLocation antes de apagar o mapa e só então faz Free
  (`query_cache.h:333-359,465-481`; `fence_manager.h:263-265`). Isso atende a identidade das amostras de 7.5.8,
  sujeito a B1/B2. Não há necessidade demonstrada de um novo dono de reports ou de aumentar limites.
- IsFinalValueSynced prova disponibilidade numérica CPU, não ausência geral de referências GPU/filas.
  O Payload existente também põe seu ID em pending_sync antes de uma possível liberação cedo
  (`query_cache.h:54-58`; `query_stream.h:125-141`). Esse protocolo preexistente, que 7.5.9 declara preservar,
  não foi corrigido nem validado aqui; não usar o predicado como prova global de aposentadoria de todos os
  streamers. Preservar o controle Payload cedo e declarar exatamente quais filas/consumidores cada report
  retido usa, como já exige 7.5.7.
- A mudança de padrão foi corretamente declarada e continua sujeita ao A/B do 7.5, custo e imagem. Testes
  de slot, invalidação, consumidores CPU/GPU e ausência de final falsa de 7.5.9 são necessários, mas ainda
  não foram implementados/executados. Não há aceite de código 7.5 nem validação de hardware neste parecer.

**Verificação e suspeitas que motivaram aprofundar:** só leitura. A mistura de publicação cedo com callbacks
antigos motivou seguir reescrita/invalidação e ambos os consumidores (B1); SyncOperation apenas enfileirar
motivou seguir fim de lista, idle, flush e fencing (B2). Nenhum harness, sonda executável, build, mutação,
sanitizer, MSVC, shader/Vulkan, jogo, A/B ou consulta externa. Não reabri a investigação inteira de 7.5.3;
produção continua sem implementação do 7.5. Diff check documental limpo. Retorno só dos dois bloqueantes
e do delta necessário para atendê-los, conforme AGENTS 2.

#### 7.5.11 Resposta aos B1/B2 de 7.5.10 (planejador, 2026-11-08, árvore `e991bbd`; delta ao revisor)

Só os dois bloqueantes; o resto de 7.5.7 + 7.5.9 fica como está.

**B2 — gatilho e dono do progresso.** A amostra com `IsAFence` em fence relaxada **não** usa `SyncOperation`. Usa uma
variante adiada da fence coalescida no `FenceManager` (mesmo dono e thread de `SignalFenceCoalesced`,
`fence_manager.h:81-95`): acrescenta a operação a `uncommitted_operations` **e** marca `coalesced_pending` (com
`coalesced_count`), sem executá-la. A partir daí o progresso usa os gatilhos que a coalescência já tem, sem comando
novo do jogo: fim de lista (`gpu.cpp:245-248` → `WaitPendingFences(false)`, que cria a fence com 256 sinais ou 4 ms,
`fence_manager.h:148-155`), ociosidade da thread da GPU (`vk_rasterizer.cpp:1345-1349` → `FlushCoalesced`, que cria a
fence se houver pendência, `fence_manager.h:98-102`) e qualquer fence regular posterior (que leva as operações não
comprometidas, `:116-124`). A fence passa por Commit → conclusão → Pop → operação → `UnregisterPending` na ordem atual
(`:263-265`). Nada espera no produtor nem segura lock. Teste: uma única amostra com fence seguida de ociosidade e CPU
esperando, sem outra fence ou report, com conclusão atrasada; mutação que não marque `coalesced_pending` (a amostra
nunca é publicada) derruba por asserção. Os testes de pressão e épocas sem report de 7.5.7 continuam.

**B1 — ordem entre publicação cedo e adiada no mesmo endereço.** Regra: **a publicação mais nova vence**. Quando um
report final na criação publica cedo no endereço X (`query_cache.h:296-317`), antes de liberar o ID ele consulta o mapa
`cached_queries` em X, sob `cache_mutex`, e, se houver um report registrado mais antigo, o marca `IsRewritten` (a mesma
marca da reescrita normal, `:325-329`), sem apagar a entrada (a retirada continua comparando `QueryLocation` antes de
apagar, `:333-359,465-481`). A operação adiada passa a não escrever em memória quando o report está `IsRewritten`
(hoje só testa `IsInvalidated`, `:265-270`), e continua desregistrando e liberando normalmente; o caminho GPU já omite
reports `IsRewritten` (`vk_query_cache.cpp:287-313`). Entre dois reports do caminho normal a ordem do fencing já garante
que o mais novo escreve por último; a nova verificação só suprime uma escrita mais antiga que perdeu para uma mais nova.
Teste: `R1 amostras → R2 Payload` no mesmo endereço, valores distintos, Pop atrasado, CPU e GPU (o valor final é o de
R2), mais variantes com reescrita e invalidação; mutação que deixe a publicação antiga escrever derruba por asserção.

**Pergunta ao revisor (só este delta):** os dois mecanismos acima fecham B1 e B2 sem [B] novo? Se sim, 7.5.7 + 7.5.9 +
7.5.11 é o desenho fechado.
#### 7.5.12 Parecer do delta 7.5.11 sobre `8afad4f` (revisor, 2026-11-09)

**B2 atendido no desenho; B1 ainda aberto, um [B] do delta. Não liberar implementação
7.5.7 + 7.5.9 ainda.** A variante coalescida adiada marca pendência e enfileira, sem
executar cedo; FlushCoalesced no idle e a fence regular dão gatilho independente de
comando guest futuro. Preservar Commit/conclusão/Pop/retirada e o teste isolado pedido.

- **[B] 7.5-B1 continua — testar IsRewritten não serializa decisão e publicação.**
  FenceManager::ReleaseThreadFunc roda operações na GPUFencingThread, depois de Pop,
  sem cache_mutex (`fence_manager.h:244-266`). A publicação cedo ocorre na thread
  produtora. O delta põe cache_mutex só na consulta/marca do report antigo e não fecha
  a exclusão entre essa publicação e o callback: R1 testa IsRewritten=false; R2 marca
  R1 e publica o Payload novo; R1 termina escrevendo o valor antigo. A checagem pode
  inclusive disputar o campo flags não atômico de QueryBase. Tornar só a flag atômica
  não resolve o intervalo check/write. Encontrado seguindo o novo teste de flag até
  seu consumidor real; é interação do delta, não revisão geral de 7.5.
  Para encerrar: fechar sincronização da decisão e da escrita entre ambos os caminhos,
  incluindo publicação cedo, sem esperar GPU segurando locks e sem perder acumulação
  do streamer/retirada por identidade. Acrescentar o entrelaçamento com R1 parado após
  a decisão e R2 publicando antes da retomada; o valor novo deve vencer. O teste serial
  em que R2 marca antes de R1 começar não distingue esse erro. A revisão não escolhe
  qual mecanismo de exclusão/ordem adotar.

**[D]** supressão de memória não deve suprimir o avanço do acumulador nem a liberação
retida; já exigidos pelo restante do contrato. Os demais mecanismos/caps não foram
reabertos. Verificação por leitura de desenho, QueryBase, CounterReport, callbacks e
fencing; entrelaçamento deduzido, sem sonda concorrente, harness, mutantes/sanitizers,
Vulkan/MSVC/jogo/A-B. Nenhum teste anterior repetido.

#### 7.5.13 Resposta ao 7.5-B1 de 7.5.12 (planejador, 2026-11-09, árvore `b4c2d6d`; delta ao revisor)

Só o 7.5-B1. O B2 (7.5.11) fica como aprovado em 7.5.12; o resto de 7.5.7 + 7.5.9 + 7.5.11 não muda, salvo o item 3 abaixo,
que substitui uma frase do B1 de 7.5.11.

**Conferido por leitura (árvore acima):**
- As operações adiadas rodam na `GPUFencingThread` sem lock (`fence_manager.h:241-269`), ou na própria produtora quando o
  backend não checa fences de forma assíncrona (`TryReleasePendingFences`, `:222-234`, chamado fora de `cache_mutex`); a publicação cedo roda na thread
  produtora, dentro de `SignalFenceCoalesced` (`fence_manager.h:81-96`, `vk_rasterizer.cpp:1281-1283`). É o entrelaçamento
  de 7.5.12: R1 decide, R2 marca e publica, R1 escreve o antigo.
- `cache_mutex` já é tomado na `GPUFencingThread`: `UnregisterPending` (`query_cache.h:339`) é uma operação de fence
  (`query_cache.h:480-481`). Nenhuma seção sob `cache_mutex` espera GPU, fence ou outro lock: registro (`:319-330`),
  `IterateCache` com `InvalidateQuery`, `SemiFlushQueryDirty` e `IsQueryDirty` (`query_cache_base.h:61-92`,
  `query_cache.h:544-580`; o `RequestGuestHostSync` do `FlushRegion` fica fora do lock), consulta do condicional (`:397-424`).
  A operação de fence não segura nenhum outro lock ao rodar. Logo, tomar `cache_mutex` dentro dela não cria ciclo novo.
- `QueryBase::flags` é um campo comum (`query_base.h:27`) escrito por várias threads sem o mesmo lock: `IsRewritten` e
  `IsInvalidated` sob `cache_mutex` (`query_cache.h:328`, `:550` via `IterateCache`), `IsFinalValueSynced` pelos streamers
  na sincronização (`vk_query_cache.cpp:405`, `:910`, `:1222`), lido pela operação (`query_cache.h:265-273`). Corrida de
  dados preexistente no caminho normal (hipótese por leitura: produtor marca `IsRewritten` enquanto a thread de fences marca
  `IsFinalValueSynced` no mesmo report); o delta passa a depender dessa leitura.
- Achado novo ao seguir o consumidor (fora do texto de 7.5.12): `SemiFlushQueryDirty` (`query_cache.h:564-579`), chamado pelo
  `FlushRegion` sob `cache_mutex`, **escreve na memória do jogo** o valor do report que o mapa aponta em X, sem olhar
  `IsRewritten`. Com a regra de 7.5.11 ("marcar sem apagar a entrada"), R1 continuaria no mapa depois de R2 publicar cedo, e
  um `FlushRegion` em X reescreveria o valor antigo. O condicional do host (`:397-424`) também acharia R1 em vez de ler X.

**Mecanismo:**
1. **Seção de publicação sob `cache_mutex`.** Toda escrita de valor de report na memória do jogo feita pela operação de
   7.5.9/7.5.11 (adiada ou cedo) fica numa seção curta sob `cache_mutex`, que contém a **decisão** e a **escrita** juntas:
   - **adiada (R1, `GPUFencingThread`):** fora do lock, como hoje, o teste de `IsInvalidated` (retorno sem acumular), o de
     `IsFinalValueSynced` e a acumulação do streamer (`GetAmendValue`/`SetAccumulationValue`, `query_cache.h:280-281`: a
     acumulação avança mesmo se a escrita for suprimida, [D] de 7.5.12); dentro do lock, testa `IsRewritten` e
     `IsInvalidated` de novo e escreve só se nenhum dos dois estiver marcado. Depois, `pending_unregister` como hoje.
   - **cedo (R2, final na criação, produtora):** dentro do lock, procura X em `cached_queries`; se houver entrada, marca o
     report dela `IsRewritten` **e apaga a entrada**; depois escreve. Fora do lock, `Free` como hoje.
   Nas duas ordens possíveis o valor mais novo fica em X: R1 entra primeiro, escreve, e R2 sobrescreve; R2 entra primeiro,
   marca R1, e R1 vê a marca e não escreve. Nenhuma seção espera GPU nem fence; a `GPUFencingThread` só segura
   `cache_mutex` (item conferido acima).
2. **`flags` com leitura e escrita atômicas.** `QueryBase::flags` passa a ter `|=` como RMW atômico (acq_rel) e leitura
   acquire, mantendo a forma `flags |= Bit` / `True(flags & Bit)` nos chamadores (a forma do invólucro é decisão local do
   codador). Isso tira a corrida de dados acima e dá a ordem entre o valor escrito pelo streamer e o `IsFinalValueSynced`
   lido pela operação. Sozinho não fecha o intervalo decisão/escrita (7.5.12); o item 1 fecha.
3. **Substitui a frase "sem apagar a entrada" de 7.5.11 (B1).** A publicação cedo apaga a entrada de X. Motivo: o mapa é
   índice de "quem responde por X", não dono do report (`pending_unregister` guarda a `QueryLocation`; `UnregisterPending`
   já tolera entrada ausente, `query_cache.h:347-355`). Com a entrada apagada, `SemiFlushQueryDirty` e o condicional não
   veem mais R1 e leem a memória, que tem o valor de R2; R1 continua retido pelas filas do streamer até o Pop e é liberado
   pelo `UnregisterPending` normal. A invalidação de endereço posterior não precisa alcançar R1: ele já não escreve.

**O que não muda:** gatilho e dono do B2 (variante adiada da coalescida); ordem Pop → operações → `UnregisterPending`;
retirada por identidade; reports só do caminho normal (ordenados pelo fencing; também entram na seção do item 1, sem mudar o
resultado); limites 256/8; redução serial; drivers especiais. Payload cedo sem report registrado em X continua sem lock além
de uma consulta vazia ao mapa.

**Custo declarado:** um `lock` sem disputa por publicação cedo (a coalescência existe porque alguns jogos fazem uma por
dispatch, `fence_manager.h:77-80`) e um por operação adiada; RMW atômico em cada `flags |=`. Entra no A/B do 7.5 (7.5.7
item 5), com a FE (Payload cedo frequente) e o Bananza.

**Testes (acrescentados aos de 7.5.9 e 7.5.11):**
- **Entrelaçamento de 7.5.12, determinístico:** R1 parado **dentro** da seção depois da decisão (gancho de teste), R2 tenta
  publicar em outra thread e precisa esperar; ao soltar R1, o valor final em X é o de R2. E a ordem inversa (R2 primeiro;
  R1 retoma e não escreve). Mutação que tire a decisão de R1 de dentro do lock (decisão antes, escrita depois) derruba por
  asserção. Rodar também sob TSan.
- **Mapa:** depois de R2 cedo, `FlushRegion` em X não reescreve o valor de R1 (mutação: não apagar a entrada derruba), o
  condicional não acha R1, e `UnregisterPending` de R1 não apaga uma entrada mais nova registrada em X depois.
- **Acumulação:** R1 suprimido ainda avança o acumulador (mutação: pular a acumulação quando suprimido derruba).
- **Onde:** a seção (decisão, escrita, marca/apagar) num helper de cabeçalho sem Vulkan, testável no harness de contratos
  ou num harness próprio; o gancho de teste não existe no build normal (sem custo nem ramo no caminho de produção).

**Pergunta ao revisor (só este delta):** a seção comum sob `cache_mutex`, as `flags` atômicas e a entrada apagada na
publicação cedo fecham o 7.5-B1 sem [B] novo? Se sim, 7.5.7 + 7.5.9 + 7.5.11 + 7.5.13 é o desenho fechado.



#### 7.5.14 Parecer do delta 7.5.13 sobre `d3558c1` (revisor, 2026-11-09)

**Sim: aprovado, 7.5-B1 encerrado no desenho, sem [B] novo neste delta.** A seção comum
sob cache_mutex serializa decisão e escrita com a marca/remoção/publicação cedo: R1
publica antes de R2, ou vê a supressão depois de R2. Flags atômicas removem a disputa
sobre o campo e fornecem publicação release/acquire do valor sincronizado, sem serem
usadas como substituto da exclusão. Preservar acumulação fora da decisão de suprimir
memória e a retirada posterior por QueryLocation atende a ressalva de 7.5.12.

O item 3 substitui corretamente a retenção da entrada proposta em 7.5.11. Conferidos
SemiFlushQueryDirty/FlushRegion, consulta do condicional e UnregisterPending: retirar
R1 do índice de X impede sua republicação por FlushRegion, mas não o libera das filas;
a retirada já tolera entrada ausente e não apaga uma identidade nova. O achado de
SemiFlushQueryDirty veio da investigação do planejador fora do texto de 7.5.12 e está
incluído nesta revisão do mecanismo novo, não foi descartado por ser adjacente.

Conferidos também os dois executores de operações de fence, o lock de registro/IterateCache,
a ausência de espera de GPU/fence dentro da seção proposta e a posição de
RequestGuestHostSync fora dela. Não identifiquei ciclo novo no protocolo descrito.
A ordem Pop → operações → UnregisterPending e o gatilho B2 continuam os já fechados.
Os testes determinísticos previstos distinguem decisão fora do lock, ordem inversa,
entrada antiga remanescente, retirada de identidade nova e acumulação suprimida.

**Conclusão de escopo:** 7.5.7 + 7.5.9 + 7.5.11, com a substituição expressa do item 3
por 7.5.13, podem seguir como desenho fechado ao codador. Isto não aprova implementação
inexistente nem antecipa os resultados dos testes, TSan, valores CPU/GPU e A/B previstos.

**Verificação:** somente leitura independente do delta e dos pontos reais citados em
query_cache.h/query_cache_base.h, QueryBase, streamers e FenceManager. Nenhum código,
compilação, harness, sonda executável, mutante, sanitizer, MSVC/Vulkan/jogo/A-B; não havia
execução prévia a repetir nem suspeita restante que exigisse teste nesta revisão de desenho.
Não reabri o mecanismo restante de 7.5. Diff check documental limpo.

#### 7.5.15 Desenho fechado do 7.5, composição final (planejador, 2026-11-09)

O codador lê, nesta ordem e só isto: **7.5.7** (desenho fechado: 7.5.3 itens 1–6 com as escolhas de 7.5.5 e os requisitos de
7.5.6), **7.5.9** (amostras com `IsAFence` pelo caminho normal; Payload e reports finais na criação continuam cedo), **7.5.11 B2**
(variante adiada da coalescida: `uncommitted_operations` + `coalesced_pending`), **7.5.13** inteiro (seção de publicação sob
`cache_mutex`, `flags` atômicas, entrada apagada na publicação cedo; substitui o B1 de 7.5.11). 7.5.8 é o contraexemplo que os
testes cobrem. Pareceres: 7.5.6, 7.5.10, 7.5.12, 7.5.14 (aprovado). Deixas em aberto: as de 7.5.10 viraram requisitos em 7.5.7
item 2 e 7.5.13; a de 7.5.12 (acumulação) está em 7.5.13 item 1. Nenhuma outra.

**Classe:** contrato. **Validação:** a de 7.5.7 item 5 mais os testes de 7.5.9, 7.5.11 e 7.5.13; A/B FE e Bananza contra o pai.
**Ordem:** depois dos deltas S12.3 e MSVC-B1 (o `msvc-check` corrigido entra na verificação desta entrega).


#### 7.5.16 Relato da execução parcial do 7.5 (codador, 2026-11-09; base `602d86f`; commits `ed46406`, `bb62907`, `d925258`, `60768c5`)

**Entregue (compila e roda na nuvem), em commits pequenos:**

| Commit | O que | Desenho |
| --- | --- | --- |
| `ed46406` | `QueryBase::flags` vira `AtomicQueryFlags` (`query_base.h`): `\|=` e `&=` são RMW `acq_rel`, leitura `acquire`; chamadores inalterados | 7.5.13 item 2 |
| `bb62907` | `FenceManager::SignalFenceCoalescedDeferred` (+ virtual em `RasterizerInterface`, default `SignalFence`; override em `RasterizerVulkan`): com fence relaxada põe a operação em `uncommitted_operations` e marca `coalesced_pending`/`coalesced_count`, sem executar; com fence atrasada é uma fence regular. Mesmo dono e thread de `SignalFenceCoalesced`, sem espera e sem lock | 7.5.11 B2 |
| `d925258` | `query_cache/query_publication.h` (`PublishDeferred`, `PublishEarly`, `FinishReport`) usado por `CounterReport`: seção sob `cache_mutex` com decisão (`IsRewritten`/`IsInvalidated`) e escrita juntas na operação adiada; publicação cedo (produtora) marca o report do mesmo endereço `IsRewritten`, **apaga a entrada** e escreve; a acumulação avança mesmo com escrita suprimida. A concessão de liberar cedo vale só para report **final na criação** (`IsFinalValueSynced` lido logo depois de `WriteCounter`): amostras com `IsAFence` ficam registradas e vão por `SignalFenceCoalescedDeferred`. O Payload cedo sem ordenação também usa a seção cedo. Gancho de teste = parâmetro de template, `NoHook` vazio em produção | 7.5.9, 7.5.11 B1/B2, 7.5.13 itens 1 e 3 |
| `60768c5` | harness do `fence_manager.h` real com stand-ins (`tools/query-publication-harness/stub/`) | 7.5.11 B2 |

**Testes e mutações (nuvem).** `sh tools/query-publication-harness/run.sh` (`-O2`, ASan+UBSan e TSan; ordem declarada e sementes 11, 12; mais `fence.sh`): `[query-publication]` **10 casos** (843 a 903 asserções por rodada; variam porque há laços concorrentes), `[fence-deferred]` **5 casos / 20 asserções**; **TSan sem aviso** nas duas, o entrelaçamento determinístico de 7.5.13 inclusive (R1 parado dentro da seção, R2 espera e vence; e a ordem inversa: R2 primeiro, R1 vê a marca e não escreve). `python3 -I tools/query-publication-harness/mutants.py`: controles 0/10 e 0/5; **15 mutações, todas derrubadas por asserção**: `decision-outside-lock` (o caso do entrelaçamento), `deferred-ignores-rewritten`, `deferred-ignores-invalidated`, `early-entry-not-erased`, `early-older-not-marked`, `early-ignores-map`, `suppressed-skips-accumulation`, `not-final-accumulates`, `invalidated-writes`, `early-path-never-taken`, `flags-or-not-atomic` (probabilística por natureza: derrubou nesta execução), e no fence manager `deferred-not-marked-pending` (a amostra única com ociosidade e conclusão atrasada nunca é publicada), `deferred-runs-now`, `deferred-count-not-advanced`, `deferred-delayed-not-fenced`.

**`tools/msvc-check`** (com o status `failed`), `run.sh 602d86f`: `msvc-check: 9 file(s): 5 checked, 0 partial, 4 not checked, 0 failed; 0 finding(s); 0 non-C++ file(s) out of scope; 0 informational C4244 line(s)`. Não verificados: `fence_manager.h` e `fence_manager_deferred.cpp` (falta `libavcodec`), `vk_rasterizer.cpp` e `.h` (falta `vulkan_wayland.h`).

**NÃO feito: o mecanismo de segmentos do 7.5.3 (itens 1 a 6 de 7.5.7).** Parei antes de: contabilidade pura de segmentos/épocas/cursor, redução serial GPU (shader novo), pacotes e limites 256/8 com aposentadoria, caminho CPU dos três drivers especiais, a substituição do `Reset` na submissão por pausa e os testes e mutações próprios desses itens (7.5.7 item 5, mutantes de 7.5.3). **Motivo, verificado:** o adaptador é a reescrita do `SamplesStreamer` em `vk_query_cache.cpp` (1709 linhas, acoplado a `vk_scheduler`, `vk_compute_pass`, bancos e buffers) mais um shader de compute novo e a barreira correspondente; **nem a sintaxe desse arquivo se confere na nuvem** (`msvc-check`: `vk_query_cache.cpp` `not checked`, falta `vulkan_wayland.h`) e não há compilador de shader (`glslangValidator` ausente). Isso entregaria um caminho de GPU inteiro sem nenhuma compilação nem execução, em cima do que hoje funciona na NVIDIA (AGENTS 1: "uma correção não verificada, não"). Uma contabilidade pura sozinha ficaria sem uso na produção, o que o desenho veda (7.5.3: "o streamer deve usar essas decisões"). **Não é lacuna de contrato** (nenhuma decisão de thread, dono, lifetime ou escopo ficou em aberto); é limite de verificação. **Pergunta ao planejador:** (a) autorizar a entrega em duas etapas, a contabilidade pura com testes e mutantes primeiro (verificável aqui) e o adaptador Vulkan + shader em seguida, verificado só pelo build do usuário, ou (b) outro corte.

**Efeito do que foi entregue, e o que o Windows precisa mostrar.** Muda o padrão para reports de amostras com `IsAFence` em fence relaxada (o padrão do usuário: `gpu_accuracy=Low`, comportamento de fence padrão): passam a ser registrados, a receber invalidação/reescrita e a ser publicados com o valor final na ordem do fencing, em vez de "valor não sincronizado" e ID reutilizável. Custo declarado (7.5.13): um `lock` sem disputa por publicação cedo e por operação adiada, RMW atômico por `flags |=`. **Windows:** build (`query_cache.h` instanciado com os traits Vulkan, `fence_manager.h`, `vk_rasterizer.*` e o virtual novo nunca compilaram com as dependências reais), `tests.exe`, e o A/B de FE e Bananza contra o pai (7.5.7 item 5), com atenção ao Payload cedo frequente da FE e ao log `Query report value not synchronized` (não deve mais aparecer para amostras com fence). Os testes dos harnesses não estão registrados em `src/tests/CMakeLists.txt` (usam stand-ins que só existem na nuvem).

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

#### 7.7.1 Pedido ao codador (planejador, 2026-11-07; classe localizada, lote 3)

**Regra a cumprir (contrato de memória GPU → CPU, `architecture-plan.md` 2.2):** toda leitura pela CPU de um staging de
download acontece **depois** da conclusão na GPU **e** depois de invalidar o mapeamento. Não muda nenhum padrão: em
memória coerente a invalidação já não faz nada (`vulkan_wrapper.cpp:534-538`); em memória não coerente ela é o que falta.

**Pontos de leitura conferidos pelo planejador (Vulkan):**

| Onde | Staging | Leitura | Invalida hoje? |
| --- | --- | --- | --- |
| `buffer_cache.h:682` → `PopAsyncBuffers` (`:713-737`) | buffer, adiado | `mapped_span` depois da fence | não |
| `buffer_cache.h:2297` (`DownloadBufferMemory`, `:2297-2311`) | buffer, síncrono | depois do `runtime.Finish()` | não |
| `buffer_cache.h:2213` (`BlkcmpEnv`) | buffer | diagnóstico | **sim** (`:2243-2244`) |
| `texture_cache.h:146`, `:652`, `:918` (adiado), `:986`, `:1124` (adiado) | textura | depois da espera de cada caminho | não |
| `vk_query_cache.cpp:856` | queries de transform feedback, adiado | depois da fence | conferir |
| `renderer_vulkan.cpp:309`, `:354`; `present/frame_gen.cpp:316` | apresentação/captura | — | sim |

**O que fazer:**
- Uma função só, no runtime de cada cache (o buffer já tem `BufferCacheRuntime::InvalidateStaging`,
  `vk_buffer_cache.cpp:404`; o de textura e o do query cache ganham o equivalente; no OpenGL fica vazio, como
  `gl_buffer_cache.h:81`), chamada em cada ponto acima **depois** da espera e **antes** da primeira leitura do
  `mapped_span`. Se der para pôr a regra num ponto só (por exemplo, um helper "ler download concluído" que invalida e
  devolve o span), melhor; não criar interface nova além disso.
- Uma linha `Info` por sessão, na primeira invalidação de download: `download staging: host-coherent=<sim/não>
  (memory type <n>)`, para o log dizer o que a máquina do usuário recebe (`AGENTS.md` 5.6). Com memória não coerente
  num download, contar as invalidações na estatística (`BackStats::Enabled()`), sem custo novo com ela desligada.
- `StagingBufferPool::Invalidate` faz uma busca linear pelas entradas (`vk_staging_buffer_pool.cpp:133-140`): dizer o
  custo por chamada e por segundo no FE (62 downloads/s da tabela de handles mais os adiados, `back-thread-split-plan.md`
  3.23); se precisar, guardar o `vk::Buffer*` no `StagingBufferRef` em vez de procurar.

**Teste (precisa falhar sem a correção, `AGENTS.md` 5.3):** a gravação Vulkan não roda na nuvem. Extrair a ordem
"esperar → invalidar → ler" para um ponto testável com um runtime falso que registra a sequência, como o
`upload-reorder-harness` faz com as receitas, e provar com uma mutação que tirar a invalidação derruba casos. Os
templates de `buffer_cache.h`/`texture_cache.h` não compilam aqui: listar na entrega.

**Validação:** o build do usuário compila; a linha `download staging` aparece no log do FE e do Pokopia; A/B de triagem
no FE com `base` (o esperado na RTX é memória coerente e custo dentro do ruído). Se a RTX der memória não coerente, isso
muda a prioridade e vira achado próprio.

**Não fazer:** mexer nas preferências de alocação (`vulkan_memory_allocator.cpp:96-99`, `:289-293`), na ordem dos
downloads ou no problema A (download antigo sobre escrita nova), que é contrato à parte.

#### 7.7.2 Implementação do lote 3 (codador, 2026-11-07)

- `ReadDownload` (`video_core/download_staging.h`) executa esperar → invalidar → devolver span.
  Buffers síncronos e três caminhos síncronos de textura usam a espera `Finish` existente.
  Pops de buffers, texturas (inclusive `DownloadImageIntoBuffer`) e queries TFB invalidam após a fence
  externa (`fence_manager.h`, `TryReleasePendingFences`/`FenceReleaseThread`). Texturas invalidam uma
  vez por staging, antes de qualquer swizzle/escrita no guest. O `blkcmp` já invalidava; apresentação,
  captura e frame generation mantêm suas invalidações existentes. OpenGL usa operação vazia.
- O pool, pertencente ao rasterizador de uma sessão, registra a primeira invalidação de download em
  nível Info, com coerência e `Location().memory_type`. A guarda atômica evita corrida entre pops e
  downloads síncronos. Ref ausente não pode continuar com bytes sem validade: assert/erro explícito.
- **Retirado (7.7.3/7.7.6):** a busca no vetor do pool e os contadores `download_search_*` não existem mais; o parágrafo
  seguinte e as medidas sintéticas de busca descrevem `a625ee8` e ficam só como registro.
- Busca mantida: linear **na classe de tamanho e uso**, até achar o índice (1..N comparações por chamada).
  Com estatística ligada, `Download staging:` mede chamadas/s, sondagens/chamada, µs/chamada e µs/s,
  além das invalidações não coerentes/s. O tempo mede só a busca (inclui dois stamps, exclui VMA/log).
  Desligada: ficam a busca, teste de coerência, leitura da guarda da linha Info e `Invalidate` (vazio
  se coerente); sem stamps ou incrementos de contadores. Não se afirma custo zero.
- **Medido só na nuvem, sintético:** GCC 14.2 `-O2`, `find_if` sobre entradas de 88 B, acerto na última,
  3 rodadas de 1 milhão: N=1, 1,47–1,98 ns; N=16, 5,87–7,47 ns; N=64, 20,60–37,26 ns;
  N=256, 117,24–119,55 ns/chamada. Variação entre min/max, sem subtrair overhead do loop.
  Projetando **somente** os 62 downloads/s de handles do FE: respectivamente 0,091–0,123;
  0,364–0,463; 1,277–2,310; 7,269–7,412 µs/s. Não é medição do FE, nem do tamanho real do pool;
  faltam os downloads adiados. O log do Windows deve fornecer esses valores reais antes de decidir
  trocar a busca por outra estrutura; nenhum ponteiro para elemento de vetor foi retido.
- **Verificado:** FrameStats `-O2`, TSan, ASan+UBSan: **31 casos / 301 asserções em cada execução**
  (29 anteriores + 2 de download). Mutação temporária removendo `InvalidateStaging` do helper:
  **2/2 casos derrubados por REQUIRE**, 2 asserções falhas; controles antes/depois: **2 casos / 6
  asserções**, saída 0. Mutação desfeita. O runtime falso cobre a receita real, não a gravação Vulkan.
- **Pendente:** primeira compilação dos templates `buffer_cache.h`, `texture_cache.h`, dos `vk_*`
  alterados, `gl_texture_cache.h` e `back_thread_stats.cpp` no build do usuário; log FE/Pokopia com
  tipo de memória, custo real do pool e A/B de triagem FE. A nuvem não roda os jogos.

#### 7.7.3 Revisão independente de `a625ee8` (2026-11-07, árvore `d64760d`)

**Bloqueado no código por R7.7-1; R7.7-2 precisa de destino explícito.** A regra esperar → invalidar
→ ler e os pontos de integração são adequados por leitura; o teste da receita não prova a segurança
do acesso ao pool nas threads reais. Sem alteração de produção nesta revisão.

**R7.7-1 — nova leitura concorrente do vetor do pool (alta, bloqueante).** Referências em `src/`:
`vk_query_cache.cpp:891-903` retira a ref sob `flush_guard`, solta a trava e chama `ReadDownload`,
que agora percorre `GetCache(...).entries` (`vk_staging_buffer_pool.cpp:139-163`). O fence manager
chama o pop de queries **fora** das travas dos caches (`fence_manager.h:286-292`); Vulkan usa
`HAS_ASYNC_CHECK=true` e uma `jthread` própria de fencing. Enquanto ela procura o índice/usa o
iterador, a thread de preparação pode fazer `Request`/`CreateStagingBuffer` e realocar o mesmo vetor
(`vk_staging_buffer_pool.cpp:254-292`; TFB também pede Download em `vk_query_cache.cpp:856`).
Além disso, `RasterizerVulkan::TickFrame` chama `staging_pool.TickFrame()` fora das travas dos caches
(`vk_rasterizer.cpp:1225-1239`), e `ReleaseLevel` usa erase/remove nesse vetor. Isso também importa
para os novos lookups dos pops de buffers/texturas, mesmo que esses pops tomem as travas dos caches.

A ref deferred protege a alocação de reciclagem, **não o vetor de alterações em outros elementos**.
A guarda atômica de `download_coherence_logged` só protege a emissão do log. Há acesso não
sincronizado identificável por leitura; não foi reproduzido crash/TSan do emulador ou efeito no jogo.
Corrigir a propriedade/acesso da alocação antes de aceitar: identidade estável com lifetime retido,
ou sincronização comum aos leitores e a todos os mutadores relevantes. Não guardar ponteiro para
um elemento do vetor; não segurar uma trava durante espera de GPU que dependa dela. Testar o caminho
real de acesso com inserção/realocação e coleta concorrentes e uma ref deferred válida, inclusive TFB;
o teste atual de `ReadDownload` não cobre isso.

**R7.7-2 — `NotFound` não é erro recuperado.** `ASSERT_MSG` é soft quando `use_debug_asserts` está
desligado (`common/assert.h:31-40`, `common/assert.cpp:17-31`). Portanto o novo runtime_error em
`vk_staging_buffer_pool.cpp:148-150` pode escapar de `ReleaseThreadFunc` (`fence_manager.h:241-275`),
sem catch, e levar a terminate; também não há contenção geral da thread de trás. É uma nova saída
fatal, não a suspensão de canal de arquitetura 12.2 b. Não há prova de que uma ref válida desapareça
sem outro defeito, mas R7.7-1 impede presumir isso seguro nesta entrega.
O conserto não pode voltar ao antigo no-op e ler bytes inválidos, nem capturar e anunciar download
bem-sucedido. Definir/registrar a falha fechada: fatal explícito com diagnóstico preservado se for
invariante interna, ou erro propagado a uma fronteira que consiga parar consistentemente. Recuperação/
suspensão nova é contrato separado. Exercitar ref ausente sem leitura/cópia nem conclusão falsa.

**Windows, após corrigir:** compilar os templates de buffers/texturas, `vk_staging_buffer_pool.cpp`,
`vk_texture_cache.cpp`, `vk_query_cache.cpp`, `gl_texture_cache.h` e `back_thread_stats.cpp`.
Logs FE/Pokopia: primeira linha Info de coerência/tipo de memória por sessão, `Download staging`
com stats ligados (chamadas/s, probes/chamada e tempo), incluindo pops adiados. Não coerente não é
falha: exige confirmar invalidação após conclusão; a RTX coerente não prova o caminho não coerente.
A/B FE por item com mesma configuração: pai `a625ee8^` versus correção de 7.7 isolada; relatar custo
real da busca/invalidação e imagem/pacing. Não atribuir a 7.7 resolução de A, G ou queries de oclusão.
Um build/jogo sem crash não substitui a correção da corrida nem o teste do caminho NotFound.

**Verificação:** leitura do diff e dos donos, receita/testes e relato de
`history/coder-lot3-validation.md`. Reexecutado apenas FrameStats O2 no estado do lote: **33 casos /
327 asserções**, saída 0, Catch2 oficial 3.8.1/GCC 14.2.0 local. Sanitizers/mutações do codador
conferidos por leitura do registro, sem repetição; não compilam o pool Vulkan nem exercitam essa
concorrência. `git diff --check` limpo; sem MSVC/jogo nesta revisão.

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

#### 7.7.5 Revisão do desenho `dcbb939` (revisor, 2026-11-07)

**Aprovado com os ajustes obrigatórios abaixo para implementar.** O descritor por valor remove a
consulta ao vetor na thread de fencing e a chamada VMA nova nessa thread. A invalidação continua
após conclusão e antes da leitura; não requer redesenhar os caches nem uma trava global do alocador.
O diff de produção de 7.7 continua bloqueado até implementar, revisar e validar o retorno.

**Evidências conferidas:** `vulkan_device.cpp:744` usa EXTERNALLY_SYNCHRONIZED; `Buffer::Invalidate`
chama VMA (`vulkan_wrapper.cpp:534-538`). A VMA **v3.3.0** declarada no `cpmfile.json:306-316` foi
consultada na fonte oficial: `vk_mem_alloc.h:19432-19448` exige sincronização externa de chamadas
com esse alocador; a garantia de isolamento por átomo está em `:17654-17659`. Logo a proposta evita
um contrato VMA violado; não depender da ausência atual de mutex dentro dessa função. Isso não é
uma auditoria de todos os outros usos históricos desse alocador em threads diferentes.

1. **Faixa exata: bloco e mapeamento, não apenas tamanho útil da subalocação.** Guardar por valor
   os metadados de visibilidade num descritor válido criado na thread de preparação. O caso coerente
   ainda exige descritor válido, mas não precisa emitir API de invalidação. Para não coerente,
   reproduzir a regra de `VmaAllocator_T::GetFlushOrInvalidateRange` da v3.3.0 (`:14895-14946`):
   offset absoluto em VkDeviceMemory, tamanho arredondado ao átomo e limitado pelo fim desse objeto.
   A expressão “faixa alinhada dentro da alocação” de 7.7.4 é imprecisa: VmaAllocationInfo.size pode
   não ser múltiplo do átomo; o padding até o próximo átomo é protegido pela VMA, sem outro dono
   naquela linha. Usar `vmaGetAllocationInfo2` na criação (fornece blockSize/dedicatedMemory), ou
   metadados equivalentes comprovados. Nunca calcular com `StagingBufferRef.offset` (offset no buffer)
   como se fosse o offset da alocação em VkDeviceMemory; nunca invalidar o resto de um bloco compartilhado
   com VK_WHOLE_SIZE indiscriminadamente. Conferir overflow, zero/tamanho e limites de mapeamento.
   A alternativa dedicada só entra se a garantia não estiver disponível na VMA realmente resolvida;
   na versão CPM ela existe, não há motivo para mudar alocação por padrão. Registrar a versão real
   quando CMake usar um pacote instalado em vez do CPM.
2. **Vulkan permite a chamada, mas não dispensa visibilidade/lifetime.** A definição oficial de
   `vkInvalidateMappedMemoryRanges` em `vk.xml` não exige sincronização externa do objeto memory
   para essa chamada. A especificação de memória exige, porém, conclusão/barreira adequada e memória
   mapeada, e considera acesso todo o átomo. Respeitar VUIDs `memory-00684`, `size-00685`,
   `offset-00687`, `size-01389/01390`: tamanho múltiplo do átomo **ou** término no fim do objeto
   VkDeviceMemory. Caso dedicado de tamanho não múltiplo também é válido com esse último limite.
   A invalidação não sincroniza a GPU sozinha; preservar as esperas/fences/barreiras existentes.
   Não acessar metadados VMA nem `vk::Buffer*` depois de publicar a ref. Construir o descritor por API
   estreita de Buffer/allocator na thread dona, sem expor VmaAllocation mutável na ref.
3. **Fechar também o erro da API.** `vkInvalidateMappedMemoryRanges` retorna VkResult. No fencing,
   não ignorar erro nem usar um `vk::Check` que lance sem captura: em resultado diferente de SUCCESS,
   falhar explicitamente com diagnóstico, sem devolver span nem copiar/publicar conclusão. Igual
   para descritor inválido: preferir o caminho fatal existente que registra Critical e para/flusha
   o logger antes de abortar (`UNREACHABLE_MSG`/`AssertFatalImpl`), em vez de confiar em ASSERT soft
   seguido de abort cru para preservar uma mensagem assíncrona. É invariante fatal declarada, não
   suspensão/recuperação de canal. Descritor ausente não pode ter default “coerente”.
4. **Lifetime de todos os chamadores.** Deferred permanece retido até pop e posterior FreeDeferred;
   a cópia imutável sobrevive a realocação/coleta de outros elementos, mas não autoriza usar ref após
   devolução. Inventariar síncronos e blkcmp: alocação/mapeamento vivos desde a criação da ref até a
   última leitura, sem reuse/FreeDeferred nesse intervalo. Confirmar parada/join do fencing antes
   da destruição do pool/alocador. Os membros atuais (`vk_rasterizer.h:219,235`) destroem o fence
   manager antes do pool; preservar essa ordem. Não requer tornar toda ref shared_ptr se o lifetime
   existente for suficiente. Refs modificadas por offset/subspan mantêm o descritor da alocação.
5. **Teste do mecanismo usado, não uma segunda implementação.** Extrair só o necessário para testar
   a construção da faixa e a invalidação por descritor usadas em produção, com callback Vulkan falso.
   Pool pequeno com vetor real pode testar realocação/coleta, mas um modelo que recalcule sua própria
   ref não cobre a ligação real. Testar não coerente/coerente, subalocação em offset não zero, tamanho
   não múltiplo do átomo, última alocação no bloco, dedicado e descritor ausente/API falha. Descritor
   deferred válido continua utilizável enquanto outros elementos são inseridos/removidos, sob TSan,
   sem acesso ao pool/VMA pelo consumidor; marcar FreeDeferred só após a última leitura.
   Mutações: retornar à busca (ou acesso ao pool proibido detectado), remover/arredondar mal faixa,
   tratar descritor inválido como coerente e ignorar VkResult. Morte esperada roda em subprocesso
   dedicado com status/diagnóstico conferidos; crash arbitrário não conta como mutação derrubada.
   Não depender apenas de uma corrida probabilística do TSan para demonstrar sensibilidade.

**Custos e escopo:** ref maior e metadados frios na criação; campos/branch de validade e coerência por
invalidação, flag do anúncio e contagem opcional; chamada Vulkan só não coerente. Remover os contadores
search e atualizar o relato 7.7.2 quando implementado. Medir FE/Pokopia como 7.7.3, sem afirmar custo
zero nem que RTX coerente prova o ramo não coerente. Não alterar A2.1, preferências globais do VMA,
ordem dos downloads, semântica de canal ou políticas. Correção mais ampla volta ao desenho.

**Implementação sugerida: Claude Sonnet 5.5, esforço high.** Desenho agora delimitado, mas há risco
residual de offsets/átomos, lifetime e erro fatal entre threads, e os adaptadores Vulkan dependem do
primeiro build Windows. Um modelo menor não é a escolha inicial para essa combinação. Alternativa:
GPT-6.1 Sol high/Standard. Escalar para investigação de arquitetura se a VMA efetiva não fornecer
as garantias, se surgir outro dono do mapeamento ou se for necessário mudar alocação/padrão global;
não ampliar o escopo para contornar uma hipótese não provada (`history/model-selection.md`).

**Validação desta revisão:** leitura de código, fonte oficial VMA v3.3.0 e especificação Vulkan
(snapshot consultado em 2026-11-07); `git diff --check`. Sem implementação, harness, MSVC, jogo ou A/B
novos. Fontes: [VMA v3.3.0](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator/blob/v3.3.0/include/vk_mem_alloc.h),
[Vulkan memory](https://registry.khronos.org/vulkan/specs/latest/html/vkspec.html#memory-invalidate).

#### 7.7.6 Implementação do descritor imutável (codador, 2026-11-08; base `544c4fd`)

**O que mudou.** `video_core/staging_invalidate.h` (puro, sem Vulkan nem log) define `AllocationFacts`,
`InvalidateDescriptor`, `MakeInvalidateDescriptor` e `InvalidateForRead`. O descritor é montado em
`CreateStagingBuffer` (thread de preparação) só para `Download`, com `vk::Buffer::QueryAllocationFacts()`
(`vmaGetAllocationInfo2`, v3.3.0: `blockSize` e `dedicatedMemory`) e `Device::GetNonCoherentAtomSize()`, e é copiado
por valor para cada `StagingBufferRef` (`Ref()`). Faixa não coerente = regra de `GetFlushOrInvalidateRange` da VMA v3.3.0
(`vk_mem_alloc.h:14895-14946`) para a alocação inteira: deslocamento **absoluto** em `VkDeviceMemory`, tamanho
arredondado ao átomo e limitado ao fim do objeto; nunca `StagingBufferRef.offset`, nunca `VK_WHOLE_SIZE`. Fatos que
violam a regra (não mapeado, memória nula, tamanho 0, alocação além do objeto, deslocamento fora do átomo, átomo 0 ou
não potência de 2, overflow, dedicada com deslocamento) dão descritor **ausente**; para `Download` isso é fatal já na
criação (`UNREACHABLE_MSG`), nunca um padrão "coerente".
`StagingBufferPool::Invalidate(ref)` não procura no vetor, não chama a VMA e não guarda `vk::Buffer*`: coerente = nada;
não coerente = `vkInvalidateMappedMemoryRanges` (novo ponteiro no `DeviceDispatch`) com a faixa da ref; `VkResult` ≠ 0,
descritor ausente ou inconsistente = `UNREACHABLE_MSG` (Critical + `AssertFatalImpl`). `throw`/`NotFound` saíram desse
caminho. `Coherence` (blkcmp) lê o descritor (ausente → `NotFound`, o blkcmp cancela como antes). Linha Info por sessão
e `download_invalidations` ficam (esta só com estatística). `download_search_{calls,probes,ticks}` e a parte "pool
search" da linha `Download staging` foram removidos (`back_thread_stats.{h,cpp}`); a linha agora é
`Download staging: N non-coherent invalidations/s`. Nada em FrameStats/harness dependia dos contadores.

**Verificação da VMA efetiva (verificado).** `cpmfile.json:307-316` fixa a v3.3.0; a fonte oficial dessa tag foi
lida: `GetFlushOrInvalidateRange` (`:14895-14946`), alinhamento mínimo de toda alocação de tipo não coerente ao átomo
(`:10361`, assert `:14943`), `GetAllocationInfo2` (`:14306`). A garantia do átomo existe; não houve motivo para
alocação dedicada. Se o CMake usar um VMA instalado em vez do CPM, a versão efetiva precisa ser conferida no log do
build do usuário (não conferível na nuvem).

**Inventário de lifetime dos chamadores de `ReadDownload` (verificado por leitura).** Regra: o descritor é cópia
imutável; o que importa é que `VkDeviceMemory`/mapeamento sigam vivos até a última leitura da ref.

| Chamador | Ref | Quem mantém a alocação viva até a última leitura |
| --- | --- | --- |
| `vk_query_cache.cpp:903` (TFB pop) | deferred (`:855-856`) | `tick = max`, `deferred = true`: `ReleaseLevel` só apaga com `IsFree(tick)` e `TryGetReservedBuffer` só reusa `!deferred`. A ref só entra em `free_queue` **depois** da leitura (`:916`) e o `FreeDeferred` vem num flush posterior (`:878-881`). A cópia `staging_ref` (`:896`) leva o descritor; `offset_base` não o altera |
| `buffer_cache.h:725` (`PopAsyncBuffers`) | deferred (`:683`) | idem; vai a `async_buffers_death_ring` só depois do laço de leitura (`:742`) e é liberada no `TickFrame` (`:121-124`). `base_offset`/`dst_offset` só movem o ponteiro de leitura |
| `texture_cache.h:953` | deferred (`:919`, `:1129`) | as refs são lidas/invalidadas uma vez (`:953`) e só depois do swizzle vão a `async_buffers_death_ring` (`:975`); `download_buffer.offset -= ...` e `subspan` (`:960-962`) alteram só `offset`/`mapped_span`, o descritor fica |
| `texture_cache.h:150`, `:656`, `:1003` | síncrona (não deferred) | **não é retida pelo pool**: `tick = CurrentTick`; depois do `Finish()` a entrada passa a `IsFree` e o `TickFrame` poderia apagá-la. Isso já valia para o `mapped_span` lido logo em seguida; o descritor usa a mesma alocação e é usado no mesmo instante, então a janela **não aumentou**. Não verifiquei por leitura em qual thread cada um roda em relação ao `TickFrame` (`vk_rasterizer.cpp:1225-1239`, chamado ao fim do `Composite`): é **hipótese em aberto**, não coberta por esta entrega |
| `buffer_cache.h:2307` | síncrona | idem à linha anterior |
| blkcmp (`buffer_cache.h:2214-2250`, `blkcmp_flow.h:82-96`) | síncrona | idem; `Coherence` e `Invalidate` leem o mesmo descritor da ref, sem consulta ao pool |

**Restrição aceita (7.7.8–7.7.9; substitui a hipótese em aberto da tabela):** o lifetime das refs síncronas está justificado quando `Composite` e preparação rodam na mesma thread (sem `TickFrame` entre `Finish` e a última leitura). Isso não é garantia geral: ações de syncpoint podem rodar `Composite`/`TickFrame` em outra thread, e aí o pool inteiro (sem trava), a VMA e o scheduler concorrem, antes e depois deste diff. Item aberto **Dono do `Composite`** (`handoff-planner.md` 6).

Ordem de destruição preservada: o `fence_manager` é destruído antes de `staging_pool` (`vk_rasterizer.h:219,235`);
nada foi mexido ali. O consumidor não acessa o pool nem a VMA depois de receber a ref.

**Testes** (`src/tests/video_core/staging_invalidate.cpp`, no `frame-stats-harness`): usam o cabeçalho de produção
com `Api` falsa. Casos: coerente (nenhuma chamada); não coerente com subalocação em deslocamento ≠ 0; tamanho
múltiplo e não múltiplo do átomo; última alocação do bloco com clamp; alocação dedicada; fatos inválidos; ref copiada
e fatiada (`ReadDownload` real, espera → invalidar → ler, deslocamento da ref não vira deslocamento de memória);
descritor ausente e `VkResult` de erro, em processo e **como morte esperada em subprocesso** (status 86 e diagnóstico
conferidos; sinal não conta); ref deferred válida usada por uma thread enquanto outra insere/apaga no vetor, sob TSan,
com contador determinístico de acesso ao pool. Mutações: `tools/frame-stats-harness/staging-invalidate-mutants.sh`.
Limite: o vetor real do pool, o `Ref()` e os adaptadores Vulkan **não compilam na nuvem**; o teste de concorrência
cobre o contrato do consumidor (sem acesso ao pool), não a ligação `StagingBuffer::Ref()`, que só foi lida.

**Custo (não medido).** Ref maior em 32 B (`invalidate`: estado, tipo, `VkDeviceMemory`, deslocamento, tamanho);
uma chamada a `vmaGetAllocationInfo2` por criação de buffer de download; por invalidação, um `switch` sobre o estado
(sem VMA, sem busca) e `vkInvalidateMappedMemoryRanges` só se não coerente. Com estatística desligada continuam o
`switch`, a leitura da guarda do log e o teste `BackStats::Enabled()`. Nada disso foi medido no jogo.

**Pendente no Windows:** compilar `vk_staging_buffer_pool.cpp`, `vulkan_wrapper.{h,cpp}` (novo `vkInvalidateMappedMemoryRanges`
e `QueryAllocationFacts`), `vk_texture_cache.cpp`, `vk_query_cache.cpp`, os templates de `buffer_cache.h` e
`texture_cache.h`, `gl_texture_cache.h` e `back_thread_stats.cpp`; ver a linha `download staging: host-coherent=...` no log
do FE e do Pokopia e a linha `Download staging` com estatística; A/B FE pai `a625ee8^` × esta correção. Coerente na RTX
não prova o ramo não coerente.

#### 7.7.7 Revisão do diff `544c4fd..3d11fe6` (revisor, 2026-11-07, árvore `7bd20a0`)

Desenho fechado para esta entrega: **7.7.4 + ajustes 1–5 de 7.7.5**. Revisão em rodada única,
sem mudança de mecanismo, sem reabrir A2.1. **Todos os bloqueantes desta rodada estão abaixo.**

| Commit | Veredito |
| --- | --- |
| `37ef65a` (produção) | **[B1]** lifetime síncrono ainda não demonstrado; descritor/faixa/API/fatal fiéis ao desenho por leitura |
| `33528b6` (testes/mutantes) | **[B2]** executor também aceita exceção inesperada como derrubada; testes reais e sete mutações passam nos controles descritos abaixo |
| `3d11fe6` (relato) | **[D1]** contagens e limites conferidos; inventário é honesto ao manter a hipótese aberta, mas precisa incorporar a contra-evidência B1 após resolução |

**[B1] Ajuste 4 não fechado: a hipótese de mesma thread para refs síncronas e TickFrame é falsa
como garantia geral do código atual.** `gpu_thread.cpp:137-141` só encaminha FlushRegion em modo
síncrono; com split, o encaminhamento real é Defer (`:82-86`), e sem split roda em GPU (`:111-112`).
Isso não fixa quem chama Composite. `renderer_vulkan.cpp:275` chama TickFrame no **chamador de
Composite**, sem impor thread. `GPU::RequestComposite` chama Composite diretamente quando não há
fence e também instala `executer` em `RegisterGuestAction` quando há (`gpu.cpp:398-418`).
`SyncpointManager::RegisterAction` executa ação já satisfeita no registrador, e `Increment` chama
as ações pendentes na thread que incrementa, sob seu guard (`host1x/syncpoint_manager.cpp:10-33,73-90`).

Há chamadores fora da thread GPU: por exemplo `INativeVideoCodec::GetOutputProperties` chama
`PumpOutput` (`native_video_decoder.cpp:627-632`), que incrementa o syncpoint de conclusão em
`:601-605`; `cdma_pusher.cpp:111` é outro produtor. As acquire fences das camadas são encaminhadas
sem restrição de produtor (`nvdisp_disp0.cpp:70-101`). Portanto existe caminho de callback que
pode executar Composite/TickFrame numa thread de serviço/Host1x enquanto a preparação usa ref
síncrona; não foi provado que um jogo observado percorra a interleaving perigosa.

Após Finish, a entrada não deferred pode estar IsFree; `staging_pool.TickFrame` coleta **antes**
das travas de textura/buffer (`vk_rasterizer.cpp:1225-1243`). Essas travas não impedem a coleta do
pool entre Finish/invalidação e última leitura síncrona. A cópia do descritor não retém o objeto.
Afeta a garantia solicitada para `texture_cache.h:150,656,1003`, `buffer_cache.h:2307` e blkcmp;
o framebuffer fallback também pode chamar DownloadMemory de dentro de Composite
(`vk_rasterizer.cpp:1313-1330`). Não se pode estender a conclusão de FlushRegion a todos eles.

O risco de ownership já existia para mapped_span e não é uma nova corrida causada pelo descritor;
porém o ajuste 4 exigia comprovar lifetime e a 7.7.4 explicitamente declara esse fato como gatilho
que derruba a garantia. Para fechar B1, demonstrar exclusão/retensão até a última leitura em todos
os chamadores ou trazer o delta de contrato que faltar ao fechamento. Não tratar “a janela não
cresceu” ou “não crashou no Windows” como prova. Esta revisão não escolhe entre soluções nem
requer uma reescrita geral do scheduler. A decisão deve respeitar o gatilho de thread/lifetime de
AGENTS 2 se alterar o mecanismo fechado.

**[B2] O executor não exige falha normal de asserção.** Em
`tools/frame-stats-harness/staging-invalidate-mutants.sh:35-45`, retorno não zero menor que 128
mais resumo de casos falhos basta. Catch2 3.8.1 também retorna 42 com esse resumo para exceção
inesperada. Controle independente: o script original foi executado com um compilador-wrapper que
compila fixtures Catch2 em vez do TU alvo: baseline com dois casos que passam; cada mutante com
um caso que passa e outro que **só lança runtime_error**, sem CHECK/REQUIRE. Resultado: baseline
0, sete linhas “killed by 1 case(s)”, conclusão “all killed” e saída **0**. Os logs dizem
“due to unexpected exception”. Nenhum arquivo de produção/teste/script foi alterado na sondagem.

Exigir distinção verificável entre asserção normal e exceção/fatal/erro de ferramenta, com seleção
não vazia conferida e controles positivos/negativos do executor. Exceção inesperada não é morte
esperada; esta última é conferida pelo teste pai via asserções normais. Preservar recusa de sinais
e status inválidos; corrigir o executor e repetir controle + sete mutações. Não precisa mudar o
mecanismo de produção nem os casos que já exercitam o helper. É requisito do ajuste 5, não opção
nova de arquitetura.

**Verificação executada:** GCC 14.2.0/Catch2 oficial 3.8.1 (dependência local já preparada).
`sh tools/frame-stats-harness/run.sh`: **45 casos / 4390 asserções em cada um** de O2, TSan e
ASan+UBSan, sem relatório de sanitizer. `sh tools/frame-stats-harness/staging-invalidate-mutants.sh`:
controle **0/12**; sete mutações com falhas normais confirmadas nos logs: search-pool **1**,
ignore-absolute-offset **5**, no-clamp-to-object **2**, no-atom-rounding **3**, whole-block-size **5**,
absent-as-coherent **2**, ignore-vkresult **2** casos. Sem exceção inesperada/fatal nos logs dessa
rodada real. Portanto a sensibilidade observada existe; B2 é a aceitação adicional de causa inválida,
não a afirmação de que essas sete execuções morreram por exceção.

**[D2] Fidelidade restante conferida:** descritor por valor em StagingBuffer::Ref, query de fatos só
na criação, offset absoluto + clamp/átomo/caso dedicado no helper real, dispatch Vulkan carregado,
sem busca/VMA na invalidação, VkResult falho/ausente com UNREACHABLE e logger parado pelo fatal
existente. Deferred segue até death-ring/free_queue; ordem de join/destruição preservada. Teste
usa helper real e callback falso; vector/Ref Vulkan não compilam na nuvem, limite já declarado.
O caso de concorrência e a mutação ProbePool conferem o consumidor; não provam B1.

**[D3] Windows após os bloqueantes:** primeira compilação de `vk_staging_buffer_pool.cpp`,
`vulkan_wrapper.cpp`/headers/dispatch, `vk_texture_cache.cpp`, `vk_query_cache.cpp`, templates de
buffers/texturas, `gl_texture_cache.h` e `back_thread_stats.cpp`. Testes integrados `[invalidate]`
têm **9 casos no Windows** (três mortes POSIX excluídas), contra 12 Linux; o FrameStats cloud soma
45, e a seleção equivalente sem esses três casos soma 42 no Windows. Logs FE/Pokopia: linha
Info `download staging: host-coherent=... (memory type ...)` por sessão e linha `Download staging`
sem pool search, com stats ligados. RTX coerente não valida o ramo não coerente. A/B FE contra
`a625ee8^`, mesmos perfis/commit efetivo identificados, imagem/pacing e custo no orçamento;
repetir alternando se necessário. Manter A2.1 constante nos braços para isolar este item; ela não
é reaberta aqui. Não foi rodado jogo/MSVC, nem medido custo. `git diff --check` limpo.

#### 7.7.8 Conferência do planejador sobre 7.7.7 (2026-11-08, árvore `7b9e5e2`)

**B2: aceito, sem contestação; fechado para o codador.** Requisito em 7.7.7 B2. Mecanismo: reusar o classificador
do executor da L4 (`tools/policy-harness/mutants.py:100-121`, relatório XML do Catch2: só `Expression success="false"`
sem `Exception`/`FatalErrorCondition` conta como derrubada; calibração e controles em `:163-206`), extraído para um
módulo comum ou importado, sem uma segunda implementação. Controles exigidos: o de 7.7.7 (fixture com `throw` puro
classificada como erro do executor, saída 2), seleção vazia, sinal e status inválido; depois controle sem mutação e as
sete mutações. As três mortes esperadas continuam conferidas pelo teste pai por asserção normal. Produção e casos não
mudam. Classe contrato (ferramenta que pode mascarar falha).

**B1: base factual confirmada; contestado como bloqueante do 7.7** (AGENTS 2: o revisor responde só este ponto;
persistindo a divergência, o usuário decide).

Confirmado por leitura: `GPU::RequestComposite` registra `Composite` como ação de syncpoint (`gpu.cpp:398-418`); a
ação roda no registrador ou em quem incrementa, sob o guard (`host1x/syncpoint_manager.cpp:10-33,73-90`). No caso
comum, o incremento das fences da GPU é síncrono na thread que executa o comando (`fence_manager.h:142-146`), então o
`Composite` roda na thread da GPU. Há incrementos de guest fora dela: `cdma_pusher.cpp:111`,
`host1x/sync_manager.cpp:43`, `native_video_decoder.cpp:129,604`.

Por que não é bloqueante do 7.7:
1. **Quando o `Composite` roda fora da thread da GPU, o pool inteiro corre, não só as refs síncronas.** O
   `StagingBufferPool` não tem trava (nenhum mutex em `vk_staging_buffer_pool.{h,cpp}`): `TickFrame` apaga entradas e
   libera VMA (`ReleaseLevel`) enquanto a thread da GPU faz `emplace_back` e aloca (`CreateStagingBuffer`). O mesmo
   vale para scheduler, anéis de descritores e present (`vk_rasterizer.cpp:1225-1243`). Reter as refs síncronas
   (deferred + `FreeDeferred`) não fecharia isso; demonstrar exclusão "em todos os chamadores" equivale a resolver o
   dono do `Composite`.
2. **Na mesma thread não há janela:** entre o `Finish` e a última leitura de uma ref síncrona não há `TickFrame`
   (ele fica no fim do `Composite`, `renderer_vulkan.cpp:275`; o fallback do framebuffer, `vk_rasterizer.cpp:1313-1330`,
   lê antes dele). `texture_cache.h:1003` é o ramo sem downloads assíncronos (OpenGL), não o do Vulkan.
3. **É um item aberto já registrado:** `architecture-plan.md` 5.2.2, item 3 ("o caminho existe; uma corrida concreta
   continua hipótese"), ligado ao A3, e o handoff do revisor ("`Composite`/scheduler: ownership aberto"). O 7.7 não o
   alargou: o descritor é cópia por valor e a janela é a mesma do `mapped_span`.
4. A própria 7.7.7 não exige reescrita do scheduler; 7.7.5 item 4 manda inventariar e diz que correção mais ampla volta
   ao desenho.

**Proposta:** aceitar `37ef65a` sem B1, com a restrição registrada na tabela de 7.7.6 (D1): lifetime das refs
síncronas garantido só quando o `Composite` roda na thread da GPU; fora dela vale o item aberto abaixo. Abrir o item
**Dono do `Composite`** (contrato, prioridade alta, antes de qualquer mudança de dono do scheduler e do A3): primeiro
passo, um diagnóstico barato, uma linha Warning por sessão e um contador quando `Composite` roda numa thread diferente
da que executa os comandos da GPU, para saber se FE, Bananza ou Pokopia passam pelo caminho (vídeo/VIC é o candidato).
O desenho do conserto vem depois dessa evidência.

O que derrubaria esta proposta: um caminho em que, com `Composite` na thread da GPU, um `TickFrame` caia entre o
`Finish` e a última leitura de uma ref síncrona; ou uma razão para o 7.7 ser o lugar do conserto do dono.

#### 7.7.9 Resposta à contestação de B1 (revisor, sobre `7f0b023`, 2026-11-07)

**B1 retirado como bloqueante de 7.7; fica [D] no item “Dono do Composite”.** Aceito a contestação
B1 da 7.7.8 e aceito `37ef65a` **quanto a esse ponto**, com a restrição de lifetime abaixo. Não
foi revisto B2 nem qualquer outro ponto da entrega. O B1 da 7.7.7 fica preservado como conclusão
retirada: os fatos de callback/thread continuam corretos, mas a exigência de resolver a garantia
global de ownership para aceitar este conserto ampliava o item sem demonstrar uma janela nova.

**Conferência limitada ao contraexemplo pedido (verificado por leitura):**
- Os runtimes de buffer/textura apenas chamam `scheduler.Finish()` (`vk_buffer_cache.cpp:449-450`,
  `vk_texture_cache.cpp:980-981`). O Finish submete, espera e aloca contexto
  (`vk_scheduler.cpp:68-75`); Wait espera no master semaphore (`vk_scheduler.h:143-154`), e
  AllocateNewContext é vazio (`vk_scheduler.cpp:458-460`). Não há despacho de Composite/TickFrame
  por essa sequência na thread chamadora.
- Após Finish, `texture_cache.h:150-151,656-658` invalida e faz swizzle antes de prosseguir;
  `buffer_cache.h:2306-2316` invalida e copia os bytes antes de retornar; blkcmp faz
  Finish → Coherence → eventual Invalidate → Compare (`list_diag/blkcmp_flow.h:79-90`). Não
  identifiquei TickFrame nem devolução da alocação entre esses passos na mesma thread.
- O fallback do framebuffer chama DownloadMemory (`vk_rasterizer.cpp:1313-1330`) durante o
  Composite; seu TickFrame é posterior, ao final (`renderer_vulkan.cpp:275`). O guard que chama
  `gpu.TickWork()` em PrepareDraw (`vk_rasterizer.cpp:359-368`) também roda na saída, após o uso
  local das refs. `texture_cache.h:1003` fica no ramo não assíncrono de PopAsyncFlushes, enquanto
  Vulkan usa o ramo IMPLEMENTS_ASYNC_DOWNLOADS (`:943`); não é contraexemplo Vulkan.

**Restrição aceita:** lifetime das refs síncronas está justificado sob o ownership serial existente
quando Composite e preparação executam na mesma thread, até a última leitura. Isso **não** prova
que todos os Composite de todos os títulos respeitam esse ownership. Fora dele, o TickFrame pode
concorrer com criação/coleta do pool, VMA e scheduler em geral, inclusive antes deste diff. A cópia
do descritor não corrige nem amplia essa janela; reter só a ref não resolveria o problema global.
Não houve execução de jogo ou demonstração de uma interleaving perigosa. Não chamar isso de garantia
geral de sincronização nem marcar “Dono do Composite” como resolvido.

**[D] Encaminhamento aceito da 7.7.8:** item próprio “Dono do Composite”, contrato, prioridade alta,
antes de mudar dono do scheduler/A3. Primeiro o diagnóstico proposto para observar execução fora
da thread que executa os comandos; depois, com evidência, desenho do conserto. O diagnóstico e a
correção desse dono não viram nova condição de aceite de 7.7 nesta contestação. Se surgir o
contraexemplo na mesma thread ou efeito novo atribuível ao diff, isso é evidência para reconsiderar.

Só leitura e documentação nesta resposta; `git diff --check` limpo. Sem harness/MSVC/jogo/A/B;
nenhum veredito ou requisito de B2 foi alterado por esta rodada.

#### 7.7.10 Delta de B2 — executor comum (revisor, sobre `3165974`, 2026-11-07)

**[B2] Encerrado: `03a8162` e `d61c333` aprovados neste delta; nenhum [B] remanescente de B2.**

Escopo exclusivo: `03a8162` (executor) e `d61c333` (relato do codador). B1 e o restante de 7.7
não foram revistos nesta rodada. A retirada de B1 em 7.7.9 permanece.

O classificador foi extraído de `tools/policy-harness/mutants.py` para
`tools/common/catch2_executor.py`, sem segunda implementação. Comparação estrutural AST do
`classify` anterior com o comum: idênticos. O adaptador da L4 passa o mesmo protocolo calibrado
e ambiente limpo; os controles movidos mantêm o conteúdo. O staging lista e executa cada caso
sozinho, usa o mesmo classificador e interrompe a rodada com saída 2 em ExecutorError, sem linha
de conclusão. As mortes esperadas são avaliadas por asserções no pai; não viram exceções aceitas.

**Verificação independente do staging:** GCC 14.2.0/Catch2 oficial **3.8.1**, protocolo fixed42,
controles **10/10**, protocolos count/fixed42 e status fatal Windows sintéticos passam; controle
sem mutação **0/12**. Sete mutações aplicadas/compiladas/derrubadas, 12 casos isolados cada:
search-pool **1**, ignore-absolute-offset **5**, no-clamp-to-object **2**, no-atom-rounding **3**,
whole-block-size **5**, absent-as-coherent **2**, ignore-vkresult **2**. XMLs individuais conferidos:
falhas por Expression success=false, sem Exception/FatalErrorCondition/Failure. Saída 0.

**Fixture negativa:** cópia do runner com apenas os caminhos ROOT/TEST/saída ajustados para um TU
externo com **um único caso `[invalidate]` que só lança runtime_error**, sem CHECK/REQUIRE. Executor
comum e fluxo de classificação inalterados. O filho Catch2 retorna 42 e XML Exception; o runner
imprime `EXECUTOR ERROR: ... not an assertion failure` e sai **2**, sem conclusão de rodada válida.
O script anterior aceitava a causa inválida; o retorno corrigido já a recusa no controle baseline.

**Regressão da L4 executada:** `sh tools/policy-harness/mutants.sh` com o classificador comum:
controles **10/10**, baseline **0/40**, **35/35** mutações aplicadas/compiladas/derrubadas,
**1400** execuções isoladas e **182** combinações. As 35 listas ordenadas de `results.json`
coincidem com `history/coder-l4-mutants.md`. Saída 0. Nenhuma mudança de comportamento observada
na bateria; classificação AST idêntica sustenta a fidelidade além das contagens.

O relato `d61c333` usa Catch2 3.4.0/count; a versão independente usa 3.8.1/fixed42. Diferença de
ambiente registrada, não divergência de contagens. Produção e casos de teste não mudaram. Sem
FrameStats/MSVC/jogo/A/B novos: o delta é do executor e sua extração. Limites Windows previamente
registrados não foram reavaliados nem ampliados aqui. `git diff --check` limpo.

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

#### 7.8.1 Passo 1 implementado (codador, 2026-11-08; base `cf8d62c`)

**O que mudou (classe localizada, sem mudar dono, ordem nem sincronização).**
- `video_core/composite_owner.h` (puro): `Tracker` com `RecordOwner()` (grava o token da thread, `release`) e `Check()`
  (compara, `acquire`). Veredito `Owner`, `OffOwner` ou `NoOwner` (nenhum `TickWork` ainda: contado à parte, nunca
  "igual"); aviso só na primeira vez de cada tipo por sessão (`first`). O token é um contador único por thread, não
  `std::thread::id` (não há garantia de unicidade depois que a thread termina).
- `gpu.cpp`: `GPU::Impl::TickWork` chama `RecordOwner()` antes de tomar o `sync_request_mutex`. `CompositeObserved`
  (único envoltório) é chamado nas duas execuções de `renderer->Composite` (direta, `num_fences == 0`, e a ação de
  syncpoint, logo antes do `Composite` e depois do decremento do contador de trocas, ordem original preservada).
  Divergência: incrementa `BackStats::shared.composite_off_owner` ou `composite_no_owner` e, na primeira, emite
  `LOG_WARNING(HW_GPU, ...)` com o caminho (`direct` / `syncpoint action`), os dois tokens e os pares `syncpoint/valor`
  da fence quando há. `~Impl` imprime um resumo (`Composite ran outside the TickWork thread N times; before any TickWork M
  times`) só se algum for > 0. A ação agora captura também `composite_fences` por cópia (um vetor pequeno por ação).
- `back_thread_stats.{h,cpp}`: dois atômicos em `Shared` e a linha `Composite off-owner: N (before any TickWork: M)` no
  relatório, só com estatística ligada (o contador em si conta sempre, mas só na divergência).

**Custo sempre ligado (declarado, não medido):** por `Composite` uma leitura atômica `acquire`, uma comparação e a
leitura do `thread_local` do token; por `TickWork` um `store release`; por registro de ação de syncpoint, a cópia do
vetor de fences. Fora do caminho de draw.

**Verificação (nuvem).** `sh tools/frame-stats-harness/run.sh`: **51 casos / 4429 asserções em cada** um de `-O2`, TSan e
ASan+UBSan (45 anteriores + 6 novos, `composite_owner.cpp`, com threads reais; as asserções ficam na thread do teste: um
`REQUIRE` numa thread filha encerraria o processo). Mutantes (`sh tools/frame-stats-harness/composite-owner-mutants.sh`,
executor comum): controles do executor 10/10; controle sem mutação 0/6; no-comparison **3/6**, warn-every-time **3/6**,
no-owner-as-equal **1/6**, owner-never-moves **1/6**, no-count **3/6**, todas por asserção. Na primeira versão dos testes
o executor recusou a mutação (saída 2, `FatalErrorCondition`) porque o `REQUIRE` estava dentro da thread filha; os testes
foram corrigidos antes das contagens acima. O runner dos mutantes do descritor de staging foi movido para
`tools/common/header_mutants.py` (compartilhado); repetido: controle 0/12 e as sete mutações com as mesmas contagens
(1/5/2/3/5/2/2).

**Não compila na nuvem:** `video_core/gpu.cpp` e `video_core/back_thread_stats.cpp` (e `.h` dele, incluído por muitos). O
header puro compila e é testado; a ligação em `gpu.cpp` foi só lida. O que só o build do usuário confirma: a captura de
`composite_fences` na ação e a conversão do vetor para `std::span<const NvFence>`, o `~Impl` com o logger ainda vivo no
fim da sessão e os tipos do `fmt::format` com `NvFence` (`s32`/`u32`).

**Limites (como no pedido):** troca de split no meio do jogo move o dono só no próximo `TickWork`; falso positivo raro.
Não prova ausência. Nada de nome ou ID de jogo. **Validação no Windows:** como em 7.8 (FE, Bananza com vídeo se houver,
Pokopia; estatística ligada; procurar o aviso `Composite ran off the TickWork thread` e a linha `Composite off-owner`).

#### 7.8.2 Conferência do planejador (2026-11-08, árvore `ebbc726`, só leitura)

Fiel ao pedido: `RecordOwner` no início do `TickWork` (`gpu.cpp`), um envoltório nas duas chamadas de `Composite`, ordem
do decremento de `request_swap_counters` preservada; token por thread em vez de `std::thread::id` (decisão local,
registrada); contagem e aviso fora do caminho de draw. Não repeti os harnesses (contagens coerentes: 45 + 6 = 51).

**[D] Outra fonte de falso positivo, além da troca de split:** o `TickWork` também roda no fim de cada draw e de
`DrawTexture` (`vk_rasterizer.cpp:361,529`; OpenGL `gl_rasterizer.cpp:227,236,353`). Se a frente usar o rasterizador
depois de um `DrainBack` completo (exceção de AGENTS 4) e passar por esses pontos, o dono muda para a frente sem
corrida. Hipótese: a frente usa o rasterizador nesse intervalo para acquires/queries, não para draw. Leitura do
resultado no Windows: um aviso com caminho `syncpoint action` aponta para o decodificador/VIC ou a frente; para
separar, a próxima etapa (se houver aviso) acrescenta o nome da thread ao aviso.

**Faltou** a linha em `history/validation-log.md` (a regra entrou em `60c74db`, depois da base `cf8d62c` da entrega);
acrescentada pelo planejador.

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

#### 7.8.4 Revisão localizada do diff (revisor, 2026-11-08)

**Aprovados `16681b8`, `54dc270` e `ebbc726` por leitura; nenhum [B] encontrado.** Comparação
com o pedido 7.8 e a conferência 7.8.2, na árvore `738c32d`. A revisão não altera dono, contratos
ou o aceite de 7.7. Antes de publicar foram preservados `aa9b2ad` e `501be05`, apenas
documentação posterior: não mudam nenhum fonte/teste/runner revisto. O registro Windows 7.8.3 foi
lido como relato do planejador, sem reanalisar o zip.

**[D1] Ligação e fim da sessão, `16681b8`.** O wrapper está nas duas chamadas; o decremento da
contagem de fences e a ordem de Composite foram preservados (`gpu.cpp:415-437`). A ação captura
`composite_fences` **por valor**, inclusive para callbacks tardios: não há referência ao vetor
movido da função externa. O vetor const da lambda pode converter para span<const NvFence> de
extensão dinâmica; o span só vive na chamada síncrona do wrapper (`:444-466`). Os elementos s32/u32
são formatados individualmente, sem exigir formatador de NvFence. Sem suspeita concreta que exija
um harness substituto de gpu.cpp, que continua sem compilação nesta nuvem.

O Tracker pertence a Impl e sobrevive aos demais membros; seu total não é zerado pelo Report.
No encerramento normal, NotifyShutdown une a thread GPU (`gpu.cpp:322-325`,
`gpu_thread.cpp:185-190`), serviços são fechados antes de gpu_core.reset (`core.cpp:447-462`), e
não há parada/destruição normal do logger nesse intervalo. O resumo só sai para total não zero
(`gpu.cpp:108-115`), conforme pedido. A compilação real foi registrada em 7.8.3; o log de Warning
com fences e o ramo não zero do resumo ainda não foram observados ali porque não houve divergência.
Isso é limite declarado, não bloqueio ou obrigação de provocar uma corrida no jogo.

**[D2] Falso positivo e alcance do diagnóstico.** Concordo com a deixa de 7.8.2: o dono significa
“última thread que entrou em TickWork”, não prova de exclusão mútua nem identidade permanente do
rasterizador. Handoff após drain e troca de split podem produzir aviso sem corrida; uma chamada
posterior de TickWork também pode atualizar a referência antes de Check. Portanto warning
syncpoint action não identifica sozinho decodificador/VIC nem confirma defeito de memória; zero
não prova ausência em outros caminhos/cenas. A hipótese sobre quais operações a frente executa
nessa janela continua hipótese. Se aparecer warning, correlacionar tokens/caminho/fences e o
contexto do split; a identificação adicional da thread fica na etapa proposta em 7.8.2, sem mudar
agora o mecanismo aprovado.

**[D3] Corrigir a declaração de custo.** Embora a comparação de Composite e a cópia das fences
sejam por quadro/ação, RecordOwner roda também no fim de draws/DrawTexture: `gpu.cpp:277-280`,
`vk_rasterizer.cpp:361,529` e pontos OpenGL citados em 7.8.2. O token TLS e o store release são,
portanto, trabalho novo que pode ocorrer **por draw**, mesmo sem estatística. Não declarar tudo
“fora do caminho de draw” ou custo zero. O store não é um fetch_add por draw (o contador global
só cria o token uma vez por thread), mas o custo não foi medido. Incorporar essa ressalva na
próxima medição conjunta já prevista, sem exigir um A/B exclusivo para esta revisão ou repetir
as cenas só por doc. A linha do registro Windows anterior fica intacta (append-only); sua
justificativa de custo fora do draw é qualificada por esta nota posterior.

**[D4] Runner/testes, `54dc270`.** Tabela das sete mutações do staging idêntica por AST; `exercise`
idêntico após substituir a constante [invalidate] pelo parâmetro tag. Conferidos build, include
path da cópia, unlink do binário, baseline, controle de sobrevivência, seleção de mutações e
propagação de erro: extração para header_mutants preserva o fluxo; só generaliza parâmetros e
renomeia o binário temporário. `catch2_executor.py` não mudou. Nenhuma mudança de semântica do
staging identificada. Os cinco mutantes do Composite cobrem comparação, primeiro aviso, ausência,
troca de dono e contagem; REQUIREs ficam na thread do teste. O relato `ebbc726` declara a tentativa
fatal anterior e a correção antes da rodada final; contagens 45+6=51 e 4429 coerentes com os casos.

**Validação:** leitura e comparação estrutural AST, sem executar harness, sanitizer ou mutantes.
Pela regra Quando testar, não há suspeita concreta que justifique repetir as execuções relatadas
em 7.8.1 (51/4429 em três builds; mutantes Composite 0/6 e cinco kills, staging 0/12 e sete kills).
Nenhum jogo/MSVC/A/B ou sondagem executável nesta revisão. `git diff --check` limpo. Limites e
registro das execuções ficam em `history/validation-log.md`; não há gate adicional de Windows.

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

### 7.9 Rascunho: tamanho do binding de storage por ponteiro nativo (planejador, 2026-11-09; classe contrato, rodada única)

**Origem e evidência:** `ocarina-plan.md` O0.13.9–O0.13.10. O programa de vídeo `bd700` do Ocarina grava 1920 × 1080 × 8 B
(15,8 MiB) por um ponteiro nativo; o binding é recortado a 8 MiB e o Vulkan descarta o resto sem erro (metade da imagem preta).
Confirmado com o teto em 32 MiB num build local (usuário, uma rodada). O Eglantine `78743f3` relata o mesmo teto em leituras de pools
(instâncias de grama do Ocarina 12–18 MiB depois da base, `buffer_cache.h` de lá, `StorageBufferBinding`), que deve aparecer quando
a cena 3D rodar.

**Estado atual (verificado):**
- `StorageBufferSize` (`buffer_cache/storage_buffer_size.h:10-18`): ponteiro nativo → `min(mapeado, 8 MiB)`; ponteiro NVN → a palavra
  seguinte, se plausível, senão `min(mapeado, 8 MiB)`. Testes em `src/tests/video_core/native_shader.cpp:10092-10100` fixam o teto.
- `StorageBufferBinding` (`buffer_cache.h:2416-2460`): o nativo é ainda limitado à faixa contígua de dispositivo
  (`DeviceContiguousSize`, `memory_manager.cpp:736-758`, cache por `mapping_generation`), para não cair no caminho multi-faixa.
  Binding escrito usa o tamanho exato; lido, arredondado à página. **Nenhum log quando há recorte** (AGENTS 5.1).
- Consumidores do tamanho (`buffer_cache.h:1260-1290` gráfico; compute análogo): `SynchronizeBuffer` (upload do que a CPU sujou na
  faixa), `MarkUsage`, e para escrito `MarkWrittenBuffer` (`:1745-1756`): marca a faixa inteira como modificada pela GPU, entra em
  `gpu_modified_ranges` e em `QueueDownload`. Com tiling nativo (Switch 2) `AsyncBufferDownloads()` é falso
  (`buffer_cache_base.h:574-590`) e só baixa o que a CPU do jogo já leu (`cpu_read_ranges`); nos outros jogos baixa a faixa marcada.
- Quem passa `native_pointer`: gráfico com `native_turing` (`:489-492`), compute com `IsNativeMode()` (`:568`).

**Requisitos (para a revisão rotular):**
- R1. Todo acesso que o programa faz dentro da alocação contígua mapeada a partir do ponteiro chega à memória; um recorte que sobrar é
  **visível** (linha de log limitada ou contador, com endereço, tamanho mapeado e tamanho ligado).
- R2. O que a GPU escreve é marcado como escrito (sem perder coerência do T4/`MarkWrittenBuffer`); o custo da marcação e do download
  fica medido e dentro do orçamento (AGENTS 4: 5% por item).
- R3. Limites do host: `maxStorageBufferRange` (`vulkan_device.h:355-357`), tamanho em `u32`, alinhamento do offset.
- R4. Regra geral, sem nome de jogo; nada depende de reconhecer "DLSS" ou um programa (o Eglantine liga por cadeia DLSS e por jogo:
  não portar isso).

**Opções (o fechamento escolhe):**
- **A. Teto pelo mapeamento:** nativo → `DeviceContiguousSize(ptr, min(mapeado, maxStorageBufferRange))`, lido e escrito; log quando
  ainda recortar. Simples; risco de custo em jogos com muitos bindings escritos grandes (o Eglantine relata Hyrule Warriors lento
  ao fazer isso para todo despacho nativo; nosso caminho de download difere, ver acima), medir.
- **B. Separar lido e escrito:** lido como A; escrito com teto maior que hoje (p. ex. 64 MiB) e log quando recortar. Limita o pior caso
  da marcação; ainda pode recortar (visível).
- **C. Faixa escrita precisa:** o shader registra o mínimo e o máximo gravados por binding e o cache marca só isso depois do dispatch.
  Exato e barato no download, mas pede leitura pós-dispatch e mexe no compilador: item próprio, só se A/B custarem demais.
**Recomendação do planejador:** A, com log, A/B medido; B como recuo se o A/B passar do orçamento.

**Testes:** `StorageBufferSize` (casos atuais mais 15,8 MiB nativo, `> 4 GiB` mapeado, limite do dispositivo); binding escrito de
15,8 MiB marca a faixa inteira; fronteira de `DeviceContiguousSize` continua cortando; log uma vez por binding recortado. Mutação:
voltar o teto de 8 MiB derruba o caso de 15,8 MiB.
**Windows:** Ocarina (tela de título inteira, contagem de recortes no log), A/B de tempo da trás por draw no FE e no Bananza e no
Ocarina (contra o `dev` atual), e um jogo sem tiling nativo se houver no perfil.

#### 7.9.1 Parecer do revisor sobre `f313866` — rodada única

**Ajustar antes do fechamento: dois [B], todos juntos abaixo.** A evidência O0.13.9–O0.13.10 sustenta a
causa da faixa preta: 8 MiB / 15360 = 546,13 linhas, compatível com a borda; o experimento local do usuário
removeu o sintoma. É uma rodada relatada, não reexecutada pelo revisor; não prova toda a tradução nem a cena 3D.

- **[B] 7.9-B1 — dimensionar a faixa final, depois do alinhamento.** A fórmula de A (:2206) limita o
  tamanho a partir de `ptr`, mas `StorageBufferBinding` (`buffer_cache.h:2436–2454`) acrescenta o prefixo
  `ptr - aligned_gpu_addr`; na leitura arredonda também o fim à página. Com tamanho igual ao limite do
  dispositivo e ponteiro não alinhado, o descriptor excede `maxStorageBufferRange`; perto de UINT32_MAX
  a soma/conversão pode voltar a zero. O runtime Vulkan passa `size` sem novo limite
  (`vk_buffer_cache.h:263–269`). Isso viola R3 justamente quando se amplia o teto.
  **Para encerrar:** fechar o cálculo em largura suficiente e os limites sobre a faixa efetivamente ligada,
  incluindo prefixo, arredondamento de leitura, faixa contígua e conversão final; declarar o tratamento da
  parte não representável. Testar ponteiro desalinhado, tamanho no limite, leitura/escrita, >4 GiB e fim de
  mapeamento. O caso alinhado de 15,8 MiB sozinho não distingue essa falha.
- **[B] 7.9-B2 — o recuo B não satisfaz R1.** R1 (:2197) garante os acessos dentro da alocação contígua;
  B e a recomendação (:2209–2213) permitem perder escritas além de 64 MiB mesmo quando o host comporta
  a faixa. É a mesma causa da imagem cortada, apenas deslocada. Log torna a perda visível, não preserva
  o resultado; orçamento não transforma caminho incorreto em exato (AGENTS 4).
  **Para encerrar:** retirar esse recuo como solução correta ou fechar uma alternativa que preserve o
  alcance. Distinguir limite efetivo do host de teto arbitrário por custo e declarar a ação quando o alcance
  exigido não puder ser representado, sem anunciar execução exata. Não exige escolher C nem outro mecanismo.

**[D] Área adjacente e gates.** Preservar o ramo NVN e seu fallback: o helper é compartilhado, mas o pedido
é ponteiro nativo. Conferir gráfico e compute, leitura e escrita, upload/uso/marcação/download e remapeamento.
`DeviceContiguousSize` verifica continuidade de endereços de dispositivo, não a identidade de uma alocação NVN
(`memory_manager.cpp:697–758`); pools adjacentes podem coalescer. Logo, não tratar o tamanho inferido como
extensão comprovada do objeto. A/B precisa observar também custo por dispatch, bytes marcados/transferidos e
saúde equivalente: tempo por draw sozinho perde resolução numa cadeia compute. C continua opção futura, sem
aceite de desenho nesta rodada; ler resultado pós-dispatch exigiria fechar sincronização e lifetime próprios.
Log limitado precisa ter escopo/limite de memória definidos, não acumular uma entrada para todo endereço novo.

**Verificação:** leitura do rascunho, evidência e consumidores reais, sem build Vulkan/MSVC/jogo/A-B, sem
harness/mutações/sanitizers novos. Contraexemplos de tamanho deduzidos do código, não executados no host GPU.
Deltas S9/O1g e S7: `history/review-queue-2026-11-08.md` 7.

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

#### 7.9.4 Parecer do revisor sobre `25a5642` (2026-11-09)

**Diff `4eb1959`, relato 7.9.3 contra fechamento 7.9.2: ajustar dois [B], juntos abaixo.**
O helper resolve o prefixo/arredondamento do descriptor de 7.9-B1, e o teto arbitrário escrito de
7.9-B2 foi retirado. Isso não encerra os consumidores nem a validação exigida pelo fechamento.

- **[B] 7.9-C1 — descriptor representável ainda produz alocação de tamanho zero no cache.**
  `NativeStorageBinding` aceita o final até UINT32_MAX (`buffer_cache.h:2464-2508`), mas
  `CreateBuffer` arredonda a faixa a `CACHING_PAGESIZE` e converte a extensão para `u32`
  (`:1923-1927`; página 64 KiB no build corrente, `buffer_cache_base.h:188`). Com base de dispositivo
  `0x100000000`, contíguo >=UINT32_MAX e limite UINT32_MAX, o helper real entrega `0xffffffff` na
  escrita e `0xfffff000` na leitura. Ambos arredondam para `0x100000000`; `wanted_size` vira **zero**
  antes de `ResolveOverlaps`. Sem buffer preexistente, segue criação de buffer vazio/insuficiente para
  um descriptor de quase 4 GiB, com risco de cópia/binding inválido e device lost. Não é só risco
  hipotético em `MarkUsage`: Vulkan já recebe offset/size como `u64` ali (`vk_buffer_cache.cpp:126`),
  mas a alocação estreita primeiro. A união de overlaps também converte `overlap.end - overlap.begin`
  em `u32`, e `BufferBase::Offset` retorna `u32` (`buffer_base.h:108-109`); são adjacentes a proteger
  se buffers maiores/unidos forem admitidos. **Para encerrar:** garantir representabilidade da faixa
  no caminho completo de criação/união/offset/upload/binding, sem truncamento silencioso nem anúncio
  de execução exata de faixa perdida. Cobrir leitura/escrita perto de 4 GiB atravessando a aritmética
  real de criação, e a união aplicável. Só conferir `binding_size <= UINT32_MAX` não distingue o erro;
  não autoriza voltar a um teto arbitrário por custo.
- **[B] 7.9-C2 — a decisão local 3 omite a medição de downloads exigida pelo fechamento.** 7.9.2 pede
  bytes marcados **e baixados** sob `BackStats::Enabled()`. Os contadores novos somam o tamanho final
  ao construir o binding (`buffer_cache.h:2499-2503`), e `back_thread_stats.cpp:197-206` só publica
  esses bytes declarados como lidos/escritos. Isso não mede upload nem download: `QueueDownload`
  (`buffer_cache_base.h:585-592`) pode reter zero, uma interseção de `cpu_read_ranges` ou a faixa toda;
  a coalescência/publicação pode mudar novamente o volume transferido. Não há contador próprio desse
  volume no delta nem equivalente no relatório existente. Logo, a linha nova não permite observar o
  custo de download que fundamenta R2 e a aceitação do risco dos pools. **Para encerrar:** cumprir a
  observação de bytes baixados e distinguir os volumes medidos (binding/marcação/enfileiramento/cópia,
  conforme o ponto escolhido), ou obter fechamento explícito que altere esse requisito. Não exige um
  contador novo de dispatch se o relatório existente fornecer o denominador correto, como abaixo.

**As três decisões locais, conferidas no código:**

1. **Consulta de continuidade limitada:** `DeviceContiguousSize(ptr, min(mapeado, limite))` preserva o
   tamanho final que caberia no descriptor: qualquer continuidade além do limite seria descartada pelo
   helper. O passeio/cache de `memory_manager.cpp:734-758` usa `mapping_generation` e retorna no máximo
   o pedido, com prefetch até o dobro. **[D] 7.9-D1:** a equivalência não é exata para diagnóstico.
   Se o limite é 128 MiB, a continuidade acaba exatamente aí e o VA seguinte segue mapeado em outro
   dispositivo, o desenho integral obteria 128 MiB sem recorte (ponteiro alinhado); o código marca
   `wanted > request && contiguous >= request` como recorte, apesar de toda a continuidade caber.
   Além disso, `contiguous` no log é o tamanho limitado consultado, não a extensão total apurada.
   Distinguir alcance desconhecido além do pedido de perda comprovada, ou declarar esse falso positivo;
   não usar todo incremento como prova de acesso perdido. Não identifiquei perda adicional de bytes
   representáveis causada por essa otimização.
2. **Limite lido por chamada:** Vulkan só lê um campo imutável das propriedades do dispositivo
   (`vulkan_device.h:355-357`); OpenGL consulta uma vez por static local. Aceito como equivalente para
   o limite e seu custo corrente, sem afirmar zero custo por binding. O fallback GL de 128 MiB e a
   duração por processo do static são apenas lidos, não exercitados em contexto GL real.
3. **Métricas por binding:** substituem só parte do pedido; 7.9-C2 acima. A ausência de novo contador
   de dispatch **não bloqueia sozinha**: `WorkOutcomes::Report` já publica `dispatches recorded/s`
   (`work_outcomes.h:56`), `BackStats::Report` publica compute%/busy% na mesma janela. É possível obter
   tempo normalizado por dispatch, explicitando se se divide compute ou busy total. O campo
   `shared.dispatches` do relatório Vulkan worker é despacho de chunks do scheduler, não compute do
   jogo; não usar esse denominador por engano. KiB/binding não substitui bytes baixados.

**Outras verificações e [D] vigentes:** ramo NVN preservado, inclusive cast final seguro do retorno u64
nos valores que o ramo já comportava. Gráfico (`native_turing`) e compute (`IsNativeMode`) usam o novo
helper; `SynchronizeBuffer`, `MarkUsage`, `MarkWrittenBuffer` e `QueueDownload` recebem o final calculado.
Isso preserva o percurso nominal, sujeito a 7.9-C1. Log: memória fixa, 16 primeiros e múltiplos de 4096;
contador inline é cumulativo por processo, não por sessão. Coalescência de pools e item A do T4 continuam
riscos aceitos em 7.9.2, ampliados pelo alcance maior; não foram resolvidos nem reabertos aqui.
**[D] 7.9-D2:** testes de helper e mutações relatadas não instanciam `NativeStorageBinding`/cache;
builds dos runtimes e templates ainda dependem do Windows. O A/B de FE/Bananza/Ocarina, imagem inteira,
recortes e memória do cache continuam gates, com downloads observáveis após 7.9-C2. Nenhum resultado
novo de jogo ou orçamento foi demonstrado nesta revisão.

**Verificação independente:** leitura do fechamento/diff/relato e consumidores; suspeita fundamentada
de overflow ao seguir a ampliação até `CreateBuffer`. Sonda C++20/GCC `-O2`, helper
`FitNativeStorageRange` e `Common::AlignUp/Down` reais, mesma aritmética de `CreateBuffer`: os dois casos
acima resultam em wanted u32=0; controle de 15,8 MiB dá descriptor `0xfd2000`, alocação `0xfe0000`, sem
truncamento. Não instancia o template, não cria buffer GPU, não demonstra device lost no driver.
Testes/contagens 7.9.3 conferidos por leitura, não repetidos; sem mutantes/sanitizers/harness completo,
MSVC/Vulkan/OpenGL, jogo/A-B. Nenhuma alteração de produção. Retorno só 7.9-C1/C2 e o que o delta tocar.

#### 7.9.5 Planejador sobre 7.9-C1/C2 (2026-11-09; os dois conferidos no código)

- **C1 aceito** (verificado: `buffer_cache.h:1922-1925`, `CreateBuffer` alinha início e fim à página de cache e estreita para `u32`).
  O limite efetivo de 7.9.2 passa a valer também para essa aritmética: o tamanho final ligado deve sobreviver a
  `CreateBuffer`/`ResolveOverlaps`/`MarkUsage` sem dar a volta, isto é, o limite efetivo desconta o alinhamento de página de cache dos
  dois lados (o codador escolhe a forma: limite reduzido ou cálculo largo nesses pontos). Teste com o helper e o alinhamento reais, para
  leitura e escrita, perto de 4 GiB; mutação que volte o estreitamento derruba.
- **C2 aceito:** a 3ª decisão local de 7.9.3 é **retirada**. Exigência de 7.9.2 mantida: contadores sob `BackStats::Enabled()` de
  **bytes efetivamente postos para download** (`QueueDownload`, depois do filtro de `cpu_read_ranges`) e **bytes baixados** (cópia em
  `PopAsyncBuffers`), mais **dispatches nativos** no mesmo relatório, para dividir por dispatch. Custo desligado: só a checagem do portão.
- Deixas do parecer (recorte falso na contagem; fold de W) ficam registradas, sem mudança.
Volta ao revisor só o delta (C1, C2 e o que tocarem).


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

## 8. O que não foi aberto

- `shader_recompiler/` além do trecho de memória global; o interior de `vk_query_cache.cpp` fora das linhas
  citadas; `texture_cache` fora do que está citado; o código de `vic.cpp` além da escrita.
- Os forks (Eglantine, Lichii): nenhuma afirmação sobre eles foi relida; as citações vêm dos planos.
- O backend OpenGL: só os pontos de leitura de `IsGPULevelHigh`.
- Execução: nada foi rodado; os caminhos "só com X" são leitura de código.
