# Registro de `list-diag-design.md`

Seções movidas de `docs/list-diag-design.md`, com o texto e os rótulos como estavam. Só consulta: o que vale hoje está no doc.

<!-- moved from docs/list-diag-design.md -->

#### 3.7.8 Os 2,6 vezes mais lotes de aplicação com o diagnóstico ligado (8.4): hipóteses lidas no código

Fato medido (8.4): sem o diagnóstico ~400 lotes/s (27,5 trechos, 10,2 páginas); com ele ~1 040/s (10,7 trechos, 4,6
páginas); trechos por segundo parecidos (~11 mil). O contador do lote é `OnCachedWrites` com dados
(`vk_rasterizer.cpp:959`). **Só hipóteses; nada foi tentado.**

1. **O `buffer_cache.mutex` fica mais tempo ocupado pela aplicação, e o escritor espera nele.** `NoteApply` varre o
   ledger **por faixa**, sob o mutex (`buffer_cache.h:145`, dentro de `CachedWriteMemory`); com ~20% dos avisos
   registrados e vida de 6 ms, há centenas de registros vivos (**estimativa**, não medida) e dezenas de faixas por
   lote. O escritor, para uma página que ainda não "lembra", chama `OnCPUWrite`, que toma o **mesmo** mutex
   (`vk_rasterizer.cpp:998`). Mais espera na CPU do jogo muda quando os avisos chegam em relação às chamadas de
   `InvalidateGPUCache`.
2. **Sobreposição de rajadas.** As chamadas vêm da thread de trás e das listas e fences
   (`gpu_thread.cpp:79,106`, `fence_manager.h:139`), **não** das escritas; um lote tem dados se alguma escrita
   caiu entre duas chamadas. Escritas mais lentas alongam as rajadas, e mais chamadas caem dentro delas: lotes
   **mais frequentes e menores**, com o total de trechos igual. Isso bate com o formato do que foi medido (2,6×
   mais lotes, 2,6× menos trechos por lote) **e é só uma leitura**.
3. **A taxa de chamadas sem o diagnóstico não é conhecida.** `invalidate_calls` e `invalidate_empty` existem só com o
   diagnóstico ligado (`counters.h`, `protocol.h:163-195`); o `BackStats` não conta chamadas, só lotes com dados.
   Os 54 509 chamadas e 48% vazias do 8.4 são totais da sessão, os ~1 040 lotes/s são do último intervalo: **não
   se comparam**. Sem a taxa de chamadas sem o diagnóstico, não se separa "mais chamadas" de "mais chamadas com dados".
4. **Descartadas pela direção (lido):** o custo de `GatherAll` e de `MakeBatch` (6 `GatherT<true>`, 2 `fetch_add`
   `seq_cst`, o `std::function` por núcleo, `MakeBatch` em `O(finais × pré)`) alonga a chamada e deveria **juntar**
   mais avisos por lote, o contrário do medido. O `gather_epoch` continua incrementado nas duas variantes
   (`gpu_dirty_memory_manager.h:126`), então o "esquecimento" de páginas lembradas pelo escritor
   (`core/memory.cpp`, `ForgetBefore`) não difere.

**O que o T3a.1 muda:** o escritor perde, em 7/8 das páginas (`N = 8`), tudo menos o hash e o `CollectT<true>`; nas
amostradas, 1 leitura de relógio em vez de até 9 e sem linha compartilhada; a aplicação varre `1/N` das faixas e
cada varredura vê `1/N` dos registros vivos (custo da varredura ~`1/N²`, **estimativa**), o que ataca (1). Se com
`N = 8` os lotes/s voltarem para ~400, a causa estava no custo por aviso ou na varredura sob o mutex. Se ficarem em
~1 040, a causa está no que o T3a.1 **não** muda (`CollectT<true>` ou o `Gather`/`MakeBatch`/`BeginApply` de cada
chamada). **Experimento que separa as duas, só com variável de ambiente:** `EDEN_LIST_DIAG_SAMPLE` enorme (2^20:
quase nada amostrado) deixa só o custo fixo; se a perturbação persiste, é do caminho fora da amostra. Para (3),
proponho (**fora do escopo aprovado, a decidir**) dois contadores só no `BackStats`, sem o diagnóstico:
chamadas de `InvalidateGPUCache` e chamadas vazias.

#### 3.7.10 Notas da implementação (`c700e86`)

Nada do protocolo dos slots, dos lotes ou da P0 mudou. Escolhas onde o texto deixava margem:
- `cov_expired` dos textos é o contador `notice_expired` (a reciclagem de registro não encerrado); não há um segundo.
- O piso é um teto sobre **lotes** (`lote <= piso`): ao subir para `hi`, os lotes anteriores ainda não aplicados também ficam
  incompletos. Os testes 3 e 4 mostram os dois efeitos (um estouro declara incompleto o lote inteiro do núcleo, mesmo o bloco
  que tem registro; o lote `s2 + 2` fica completo).
- `Counters` perdeu os campos do escritor; `Protocol::Sums()` os soma e `Snapshot()` junta os dois grupos para o relatório e o
  instantâneo da violação. As leituras com a execução em andamento levam o prefixo `(aprox.)`.
- Em `ledger.h`: `Register` recebe `now` (a única leitura de relógio) e os contadores/`WriterShared` do núcleo; `Mark` só lê o
  relógio para `Popped` e `Applied`. Pontos de parada novos: `w.after_open`, `w.after_overflow`, `w.before_open_clear`,
  `r.before_reclaim_cas`, `r.between_state_loads`, `a.after_open_read`, `a.after_sweep`, `l.before_clear`, `l.after_clear`.
- Mutantes (só nos testes): `NaiveNoCoverage` (nunca sobe o piso) e `NaiveNoOpenFlag` (nunca liga `open`).
  `LIST_DIAG_FORCE_MUTANT=coverage|open` liga um em todos os testes: o primeiro derruba 6 dos 52 casos, o segundo 2.
- Teste 9: `src/tests/video_core/list_diag_t3a_frozen.h` é a cópia congelada do T3a (`1d41515`) em `namespace T3aFrozen`; ela usa
  o mesmo gerenciador real, então os dois lados têm o D1.
- **Conferência do planejador (`6598a02`):** os três builds reproduzidos na nuvem (112 701 asserções em 52 casos, sem falha).
  Mutantes no binário `-O2`, três rodadas cada: `coverage` derruba sempre os mesmos 6 casos (30 asserções, número que varia
  com o estresse); `open` derruba sempre os testes 6 e 7, e o teste 10 (`list_diag.cpp:2053`/`:2058`) também o pega em 2 de 3
  rodadas. É sensibilidade a mais do estresse, não confiável, como o codador disse.
- T3a.1b (o cursor de `Register` avança `kScan` no estouro) implementado em `5e94a57`; o teste "T3a.1b" cobre o caso.
- Teste 13 é só "o contador do escritor não se mexe com o diagnóstico desligado"; o resto do desligado já era coberto por
  "off, nothing changes".

#### 3.8.9 T3a.2b: `blkcmp` assíncrono (desenho, sem código)

**Objetivo e o que continua sendo.** Confirmar as ocorrências nos jogos **sem `Finish` extra e sem submissões a mais**, para o
resultado do `blkcmp` valer também para a execução normal de GPU. **Continua sendo execução instrumentada**: há uma cópia a
mais, barreiras a mais e a reordenação do upload fica restrita nas faixas observadas (`MarkUsage`). O resumo diz isso. A versão
síncrona (3.8.1 a 3.8.8) continua como modo padrão até a assíncrona ser verificada pelo usuário; a escolha é uma variável
(`EDEN_LIST_DIAG_BLKCMP_MODE=sync|async`). **Nada disto está implementado. A IMPLEMENTAÇÃO espera o T4.1** (o `UsageTracker` sem UB
e conservador; ponto 2): nada de contornar o rastreador com outro mecanismo (por exemplo, desligar a reordenação global).

**1. Captura na posição de hoje.** A primeira linha de `InlineMemoryImplementation` (`buffer_cache.h:2114-2118`), antes de
`ClearDownload`, nunca depois de `SynchronizeBuffer` (3.8.1: o `SynchronizeBuffer` sobe faixas da CPU, `:2002-2014`). Buffer por
consulta (`page_table`, `IsInBounds`), sem `FindBuffer`. Tudo o que muda é **depois da captura**: em vez de `Finish`, a cópia fica
pendente (ponto 4).

**2. Proteção contra TODAS as sobrescritas relevantes, não só o upload final.** O que pode gravar nos bytes lidos entre o
registro da cópia e a sua execução, e como cada um fica atrás da cópia:

| Sobrescrita possível | Como é ordenada depois da cópia |
| --- | --- |
| O upload final (`InlineMemoryImplementation`, `:2123-2133`) | `CanReorderUpload` (`vk_buffer_cache.cpp:448-458`) devolve `false` se `IsRegionUsed(dst_offset, size)` (`:455`); o upload vai pelo `Record` do cmdbuf principal (`:487-499`), depois da cópia, e não pelo `upload_cmdbuf`, que executa antes (`:480-486`) |
| Os uploads do `SynchronizeBuffer` (`MappedUploadMemory`, `:2093-2094`, `CanReorderUpload` por cópia) | o mesmo teste, cópia a cópia, contra as faixas marcadas |
| Outras escritas em ordem de comando (`CopyBuffer` do cache, `ClearBuffer`, DMA) | gravadas no cmdbuf principal **depois** da cópia, em ordem de gravação; a ordem entre elas é a das barreiras (ponto 3) |
| Substituição do buffer (`JoinOverlap`, `buffer_cache.h:1891-1912`, `DeleteBuffer`, `:2254`) | a cópia lê o `VkBuffer` antigo; o novo recebe a cópia do antigo **depois** dela, em ordem. **Não há prova de que o anel de destruição cubra a cópia** (revisão de `825c5b3`, item 2): `DelayedDestructionRing::Tick()` (`delayed_destruction_ring.h:20-23`) avança um índice e destrói o vetor daquela posição **sem consultar fence nem tick da GPU**; o cache o avança uma vez por `TickFrame` (`buffer_cache.h:118`), e `TICKS_TO_DESTROY` é 6 ou 8 frames (`buffer_cache_base.h:525-527`). Frames não são ticks da GPU: com a GPU atrasada mais que isso, o `VkBuffer` pode ser destruído antes de a cópia executar. O staging diferido protege o **destino**, não a **fonte**. **Decisão:** reter a fonte até o maior tick, marcando as entradas, e devolvê-la ao anel (abaixo, "Retenção da fonte") |

**`MarkUsage` da região lida.** O mecanismo que alimenta `CanReorderUpload` é `Buffer::MarkUsage` (`vk_buffer_cache.cpp:125-128`,
`usage_tracker.h:40`). A marca cobre **os bytes lidos (as partes `at_risk`)** e, para o upload final, o par exato
`(buffer.Offset(dest_address), copy_size)` que ele testa (3.8.2, versão anterior desta seção). **Depende do T4.1**: o rastreador
tem de ser conservador, sem UB: nenhum bloco tocado deixa de ser marcado nem reconhecido, **inclusive** faixas que cruzam 64 B,
que cruzam a página do rastreador, que terminam exatamente no fim e de tamanho zero; hoje ele sai sem marcar quando o buffer passa
do rastreador (`usage_tracker.h:51-53`, `:71-73`) e tem deslocamento indefinido para tamanho < 64 B (`:92-94`). A conferência
`IsRegionUsed` logo depois do `MarkUsage` continua, como descarte contado (`blkcmp_discard_reorder_unprotected`): se o rastreador
não reconhece a marca, **não se compara**.

**3. Dependências Vulkan nos dois sentidos.** `MarkUsage` ordena só a reordenação do upload; **não substitui barreiras**.
- *As escritas anteriores ficam visíveis à cópia:* `runtime.CopyBuffer(staging, buffer, copies, true)` grava a barreira anterior
  (`READ_BARRIER`: escrita de memória → leitura/escrita de transferência, `vk_buffer_cache.cpp:466-471`, `:489-491`), a mesma
  que o `DownloadBufferMemory` usa (`:2176-2189`).
- *A cópia termina de ler antes das sobrescritas posteriores:* a barreira posterior (`WRITE_BARRIER`, de `TRANSFER` para
  gráficos/compute, `:492-499`) dá a dependência de execução. Uma leitura seguida de escrita (WAR) precisa só de dependência de
  execução, e ela existe no fim do `Record` da cópia; os `CopyBuffer` posteriores têm a barreira anterior própria.
- *A escrita no staging fica visível à CPU: invalidação (revisão de `825c5b3`, item 1).* A alternativa "a espera do tick a torna
  visível" **sai**: a conclusão da GPU não substitui a invalidação de memória não coerente (a memória de download só *prefere*
  `HOST_CACHED | HOST_COHERENT`, `vulkan_memory_allocator.cpp:96-99`, e a alocação usa `requiredFlags = 0`, `:289-293`; inventário 7.7).
  Depois de `IsFree(tick)` e **antes** da comparação, o `blkcmp` invalida o staging por `StagingBufferPool::Invalidate(ref)` (3.8.10).

**Retenção da fonte (revisões de `825c5b3` e de `29ea216`).** O ajuste anterior (segurar o buffer até o tick **da cópia**) destruía cedo
demais: o buffer pode ter **outros usos depois da cópia** (cópia no tick `T`, outro uso em `T+1`, `DeleteBuffer`, `T` termina com `T+1` ainda
executando), e pode haver **várias capturas pendentes da mesma fonte**. A regra é:
- **Todas as capturas da fonte:** `DeleteBuffer` (`buffer_cache.h:2254`; o `delayed_destruction_ring.Push` está em `:2312`) percorre a fila do
  `blkcmp` e considera **todas** as entradas pendentes cujo `buffer_id` é o deste buffer e que ainda não foram marcadas `source_released`.
- **O maior tick:** o buffer é retido até o **maior** `tick` entre essas entradas, e não até o da primeira (uma cópia mais nova pode estar
  num tick maior; o uso posterior à cópia mais nova **não** é coberto por nenhum dos ticks das cópias, e por isso a retenção usa
  `max(tick das cópias, CurrentTick() no momento do DeleteBuffer)`: o tick de agora cobre tudo o que já foi gravado até a remoção).
- **Contra o reuso do `buffer_id`:** todas essas entradas são marcadas `source_released` na mesma passada (o `SlotVector` pode dar o mesmo
  `buffer_id` a um buffer novo, e uma entrada marcada nunca mais retém o buffer novo; uma entrada **nova**, capturada depois, é sobre o
  buffer novo e não sobre o removido).
- **O objeto vai para a lista de retenção** `BufferCache::blkcmp_held_` (`{Buffer, tick}`), **em vez de** ir para o anel. A lista é
  esvaziada nos mesmos pontos de conclusão, quando `IsFree(tick)`.
- **No fim da retenção, devolve ao mecanismo normal de destruição adiada:** quando `IsFree(tick)`, o objeto é **empurrado para o
  `delayed_destruction_ring`** (`Push`, o mesmo de `:2312`), **nunca destruído direto**. A alternativa seria provar que todos os usos anteriores
  à remoção terminaram, o que exige uma garantia mais ampla que esta; devolver ao anel mantém a garantia que o resto do cache já
  supõe depois da retenção.
- O caminho normal do `DeleteBuffer` (sem entrada pendente, ou diagnóstico desligado, ou modo síncrono) **não muda**. `JoinOverlap`
  (`:1911`) e o coletor de lixo (`:79`) chegam por `DeleteBuffer`. A retenção não força submissão.

**4. Staging reservado até a comparação na CPU terminar, com o mecanismo diferido.** `runtime.DownloadStagingBuffer(total, true)`
(`vk_buffer_cache.cpp:392`, `vk_staging_buffer_pool.cpp:103-108`): o `TryGetReservedBuffer` marca a entrada com `tick = max` e
`deferred = true` (`:200+`), e nenhuma outra requisição a reaproveita (`is_free` exige `!entry.deferred`, `:187-189`) até o
`FreeDeferred` (`:110-120`), que grava `tick = CurrentTick()` e `deferred = false`. **Quem libera, e uma vez só:** a entrada da fila
do `blkcmp` tem um estado (`em voo` → `comparando` → `liberada`) e é a **única dona** do `StagingBufferRef`; a liberação
(`runtime.FreeDeferredStagingBuffer`) acontece no mesmo passo que tira a entrada da fila, sob o `buffer_cache.mutex`, que
serializa todos os pontos de conclusão (ponto 7). O `FreeDeferred` tem `ASSERT(it->deferred)` (`:117`): uma segunda liberação
acusa. A fila é **separada** do `async_buffers_death_ring` do download normal (`buffer_cache.h:119-123`, `:739`), e o `index`
do staging é único, então os dois nunca liberam o mesmo.

**5. Payload próprio e imutável.** Na captura, a entrada **copia** os bytes comparados do `inlined_buffer` (só as partes
`at_risk`, ≤ 4096 B no total, num vetor da própria entrada), mais o mapeamento das partes `(addr, size, desl_no_staging)` e os
metadados `{addr, size, mask, lots, papel da thread, tick, instante do sorteio}`. Nada guarda ponteiro para o `tmp_buffer` (que
o próximo `CachedWriteMemory` reaproveita, `buffer_cache.h:159-162`), para o `BlkcmpRequest` `thread_local` (que o escopo apaga) nem
para um `Buffer` (que `DeleteBuffer` pode remover): a comparação só precisa do staging, que a entrada possui, e do payload copiado.

**6. Conclusão ligada à submissão que contém a cópia.** Depois de gravar a cópia, a entrada guarda `tick = runtime.CurrentTick()`
(`vk_buffer_cache.cpp:431-433`), lido **depois** do `Record` (a cópia está no contexto desse tick; nenhuma submissão acontece
dentro de `Record`: ela é explícita, `vk_scheduler.cpp:67-75`; **a conferir na implementação**, com uma asserção de que o tick não
mudou entre antes e depois da gravação). **Por que a leitura depois do `Record` basta** (revisão de `825c5b3`, item 4): os ticks só
crescem; a cópia foi gravada no contexto de tick `T0`, e `T1 = CurrentTick()` lido depois é `>= T0`, então esperar `IsFree(T1)` é
conservador (no pior caso uma submissão alheia entre a gravação e a leitura atrasa a conclusão). O que seria **inseguro** é ler antes
da gravação. `RecordWithUploadBuffer` só grava no chunk ou chama `DispatchWork()` (`vk_scheduler.h:107-113`); quem avança o tick é o
`SubmitExecution`, explícito (`vk_scheduler.cpp:67-75`). **A exclusão entre os produtores do scheduler é requisito próprio, não só do argumento do tick**
(revisão de `29ea216`): o `Record` mexe em estado compartilhado do scheduler (o chunk, o contexto), e um tick que só cresce não torna seguras
chamadas concorrentes. A captura grava a cópia sob o `buffer_cache.mutex`, na thread que aplica, e só é correta se **nenhuma outra
thread grava no scheduler ao mesmo tempo**: é a convenção que o resto do código do rasterizador já segue (a trás, ou a frente depois de
`DrainBack`; 3.3). A implementação assíncrona a declara como precondição, como a P0, e **não** a faz valer, nem a detecta por completo. A comparação
"tick antes == tick depois da gravação" detecta **só mudança de contexto durante a captura** (uma submissão no meio); **não**
detecta toda violação da exclusão, porque dois produtores podem gravar ao mesmo tempo sem mudar o tick. A exclusão continua
sendo precondição, sem mecanismo novo. A cópia terminou quando `runtime.IsFree(tick)` (`KnownGpuTick() >= tick`,
`vk_master_semaphore.h:42`), a mesma regra pela qual o pool reaproveita um staging (`vk_staging_buffer_pool.cpp:187-189`).
**Nunca** o syncpoint do guest nem um callback de fence do jogo (em Fast eles correm cedo), e **nunca** forçar uma submissão:
`Finish`, `Flush` e `Wait` ficam fora. Uma entrada cujo tick não passou fica pendente, sem custo.

**7. Fila limitada e encerramento.**
- *Limites:* `EDEN_LIST_DIAG_BLKCMP_INFLIGHT` pedidos em voo (padrão **8**) e **64 KiB** de staging em voo (a soma de `total`). No limite, a
  observação **nova** é descartada (`blkcmp_discard_queue_full`) **sem bloquear** e sem sair do ramo normal do upload.
- *Onde a comparação roda:* na CPU, sob o `buffer_cache.mutex`, em **dois pontos de conclusão**: (a) no começo de
  `BufferCache::BlkcmpCapture` (a thread que aplica, a de trás ou a da frente depois de `DrainBack`), no máximo 4 entradas por
  chamada; (b) em `BufferCache::TickFrame` (`buffer_cache.h:85-123`, sob o mutex em `vk_rasterizer.cpp:1194-1197`), todas as
  prontas. Em ambos: `IsFree(tick)`, comparar o staging com o payload copiado (3.8.3), contar, **liberar o staging**, tirar da fila.
  O `papel da thread` contado é o da **captura**, guardado na entrada, não o de quem conclui. **Não** se usa o `PopAsyncBuffers`
  (`buffer_cache.h:728-736`) para processar a comparação: ele é o caminho do download publicado (problema A) e acoplar um ao
  outro misturaria os dois diagnósticos.
- *Encerramento (revisão de `825c5b3`, itens 2 e 3).* Ordem: (1) no resumo (`NotifyShutdown`, `gpu.cpp:255`), **primeiro** processa toda
  entrada cujo tick já é livre (invalida, compara, libera), e **depois** classifica o que sobra na fila como **pendente** (tick ainda
  não livre). "Pendente" nunca inclui uma entrada concluída e não processada. A identidade impressa ali sai marcada
  **fotografia intermediária** (pendentes ainda podem completar). (2) Na destruição do `BufferCache`, o corpo de
  `RasterizerVulkan::~RasterizerVulkan` já executou `scheduler.WaitWorker()` e `scheduler.Finish()` (`vk_rasterizer.cpp:249-252`) e o
  `RendererVulkan::~RendererVulkan` faz `WaitIdle` (`renderer_vulkan.cpp:201-204`); os membros são destruídos em ordem inversa da
  declaração, então `buffer_cache` (`vk_rasterizer.h:230`) vai antes de `staging_pool` (`:219`), os dois **depois** do `Finish`. É esse caminho,
  e não o destrutor do pool sozinho, que garante a GPU ociosa. Ali: o que tem tick livre é comparado e liberado; o que sobra (tick
  que não ficou livre, por exemplo dispositivo perdido) conta `blkcmp_cancelled` e **não é liberado** nem comparado, e as
  retenções da fonte seguem o mesmo critério. A **identidade final** é a impressa por essa destruição (`blkcmp final: drawn = compared
  + descartes + pendentes + cancelados`), depois de classificar os três.

**Contadores novos:** `blkcmp_pending` (medidor: entradas em voo agora, e `blkcmp_pending_max`), `blkcmp_cancelled`,
`blkcmp_discard_queue_full`, `blkcmp_discard_reorder_unprotected`, `blkcmp_latency_us_sum/_max/_n` (da captura à conclusão). A
identidade passa a ser `drawn = compared + descartes + pendentes + cancelados`, com o resíduo, só no resumo final. O modo vem na
linha "ligado" e no resumo (`blkcmp=async inflight=.. bytes=..`).

**Perturbação declarada (hipótese, a medir):** uma cópia de até 4 KiB, duas barreiras, a perda da reordenação **das faixas
marcadas**, o adiamento do reset do rastreador desse buffer até o `TickFrame` seguinte, e a comparação na CPU depois. Sem `Finish`,
o custo por comparação não cresce com a fila da GPU, então o orçamento padrão pode subir: **20/s sustentado, rajada 20 é um orçamento
experimental, não uma conclusão** (revisão de `825c5b3`, item 5): tirar o `Finish` remove aquela espera, **não toda a interferência**; continuam as
barreiras, as restrições de reordenação e a pressão na fila. A confirmar pela medição de `blkcmp_latency_us_*`, do `other busy` e do
`blkcmp_pending_max`.

**Testes.**
*No harness* (a máquina de estados é código de `list_diag/`, sem Vulkan, com um **relógio de ticks falso** e um **pool falso que
conta as liberações**): a entrada guarda o payload por cópia (mudar o buffer de origem depois da captura não altera a
comparação); só conclui quando o tick é livre (antes: pendente); conclusão fora de ordem de ticks; liberação **exatamente uma vez**
por entrada (a segunda tentativa não libera e é acusada); limite de pedidos e de bytes (`queue_full`, sem bloquear, a entrada nova
descartada); o papel da thread é o da captura; encerramento: comparados, pendentes e cancelados separados e a identidade; nenhum
`Finish`, `Flush` ou `Wait` chamado pelo caminho (o pool falso conta); o orçamento e o sorteio como na versão síncrona.
*Só por leitura e no build do usuário:* que o `MarkUsage` impede de fato a reordenação (precisa do T4.1); as barreiras e a
visibilidade ao host (ponto 3); que o tick lido depois do `Record` é o da cópia (ponto 6); o `delayed_destruction_ring` (ponto 2);
a liberação do staging deferido no `BufferCache` real; o custo. A confirmação é o log: `blkcmp_discard_reorder_unprotected` perto de
zero, `blkcmp_pending_max` abaixo do limite, `cancelled` zero em encerramento limpo, e as diferenças da versão síncrona
reaparecendo (ou não) com o mesmo padrão.


**Revisão de `825c5b3` (pelo revisor, conferida pelo planejador): o que falta antes de implementar o assíncrono. Os cinco pontos estão
incorporados acima (3.8.9, pontos 2, 3, 6 e 7, "Retenção da fonte" e o orçamento) e a invalidação está desenhada na 3.8.10.**
1. **Visibilidade do staging:** a memória de download não tem coerência garantida (`vulkan_memory_allocator.cpp:96-99`,
   `:289-293`; inventário 7.7). Sai a alternativa "a espera do tick a torna visível": a conclusão da GPU não substitui a
   invalidação de memória não coerente. O pool passa a dar acesso a `vk::Buffer::Invalidate()` (`vulkan_wrapper.cpp:534-538`)
   para o staging, e ela é chamada depois de `IsFree(tick)` e antes da comparação. O `StagingBufferRef` hoje só entrega o
   mapeamento. **O `blkcmp` síncrono também precisa disso**, depois do `Finish`, e deve registrar se a memória era
   coerente: o resultado da 8.6 supõe coerência.
2. **Vida do buffer fonte:** `DelayedDestructionRing::Tick()` (`delayed_destruction_ring.h:20-23`) avança e destrói uma
   posição sem consultar fence nem tick da GPU, e o cache de buffers o avança no `TickFrame`. O staging diferido protege o
   destino, não a fonte. Antes da implementação, documentar qual espera garante que a cópia terminou antes de o buffer
   fonte ser destruído. Se não houver, segurar o recurso até o tick da cópia. O mesmo para a afirmação de que o pool só é
   destruído com a GPU ociosa: citar o caminho de encerramento, porque o destrutor sozinho não prova isso.
3. **Encerramento:** "pendente" inclui toda entrada que ainda está na fila, mesmo com o tick concluído e sem comparação
   processada. A identidade final sai **depois** de classificar comparados, pendentes e cancelados, ou aparece marcada como
   fotografia intermediária.
4. **Tick depois do `Record`:** procede (`RecordWithUploadBuffer` não avança o tick; `SubmitExecution` avança), e
   continua dependendo da exclusão entre os produtores do scheduler.
5. **20/s** é orçamento experimental. Tirar o `Finish` remove aquela espera, não toda a interferência: continuam as
   barreiras, as restrições de reordenação e a pressão na fila.
**Revisão de `29ea216` (pendências da versão assíncrona, antes do código dela). O texto acima (3.8.9, "Retenção da fonte" e a exclusão
entre os produtores) e a 3.8.10 já a incorporam:**
- **A retenção da fonte pode destruir cedo demais.** O buffer pode ter usos depois da cópia (cópia no tick T, outro uso em
  T+1, `DeleteBuffer`, T termina com T+1 ainda executando), e pode haver várias capturas pendentes da mesma fonte. Ajuste
  mínimo:
  - considerar todas as capturas da fonte e usar o maior tick;
  - marcar todas as entradas contra o reuso do `buffer_id`;
  - no fim da retenção, **devolver o objeto ao mecanismo normal de destruição adiada**, nunca destruí-lo direto.
  A alternativa seria provar que todos os usos anteriores à remoção terminaram, o que exige uma garantia mais ampla.
- **A exclusão entre os produtores do scheduler** não é só requisito do argumento do tick: o `Record` mexe em estado
  compartilhado do scheduler, e um tick que só cresce não torna seguras chamadas concorrentes.
- **`staging=coherent` numa rodada nova** vale para as alocações daquela rodada; não prova o tipo das alocações antigas. A
  evidência que conta é a medição nova, com a invalidação certa.

### 8.3 Plano de teste no FE e no Bananza (usuário, em casa)

Orçamento: `docs/architecture-plan.md`, 12.1 (até 5% de draws/s por item). **`EDEN_BACK_THREAD_STATS` ausente** nas
medições de draws/s, para o diagnóstico não medir a si mesmo. O diagnóstico escreve no log do emulador
(`user\log\eden_log.txt`): as linhas de evento na hora (no máximo 1 descarga por segundo) e o **resumo ao fechar o jogo**
(`GPU::NotifyShutdown`); o bloco periódico por segundo só aparece com `EDEN_BACK_THREAD_STATS=1`, que **não** se usa nas
medições de draws/s.

PowerShell novo a cada rodada, mesmo build, mesmo lugar e mesma câmera:

| Rodada | PowerShell | O que medir |
| --- | --- | --- |
| A (referência) | `.\eden.exe` (sem `EDEN_LIST_DIAG`) | draws/s; repita A duas vezes para o ruído |
| B (T3a) | `$env:EDEN_LIST_DIAG="pop,blk"; .\eden.exe` | draws/s e o log |

Alternar A, B, A, B, **na praça** e **no palácio** do FE, GPU em Fast, o mesmo método de draws/s que você usa hoje.
Anotar também os degraus de FPS. Fechar o jogo pelo menu (para o resumo sair no log) em cada rodada B.

**Bananza**, onde o chão some, GPU em Fast, com o split como está (sem `EDEN_GPU_SPLIT=0`): uma rodada
`$env:EDEN_LIST_DIAG="pop,blk"`, o tempo que for preciso para o chão aparecer ou não, e fechar pelo menu.

**O que deve aparecer no log** (com `EDEN_LIST_DIAG=pop,blk`; sem a variável **nenhuma** linha `[ListDiag]`):
1. na partida do GPU, **uma** linha: `[ListDiag] ligado: partes=pop,blk; resumo ao fechar o jogo e totais a cada 30 s`.
   Se ela não está no log, a variável não chegou ao processo (outro PowerShell, ou o exe não é o build novo);
2. a cada ~30 s, linhas `[ListDiag][total] ...` (os contadores não nulos), para o log ter dados mesmo se o jogo for morto;
3. na hora, `[ListDiag][pop] hit/applied/never` e `[ListDiag][blk]` quando houver ocorrência (pode não haver nenhuma);
4. ao fechar pelo menu, `[ListDiag][summary] ...` (e uma linha por núcleo com as chamadas ao `Gather`).

**O que me mandar** (de `user\log\eden_log.txt`; `Select-String -Path user\log\eden_log.txt -Pattern "ListDiag"`):

1. **Todas** as linhas `[ListDiag][summary]` (os contadores totais e, por núcleo, as chamadas ao `Gather`);
2. **qualquer** linha com `P0`: `precondicao P0 violada` (se existir, o resto do diagnóstico daquela sessão não é confiável);
3. as **primeiras 20** linhas `[ListDiag][pop]` e as **primeiras 20** `[ListDiag][blk]` (são as 32 primeiras de cada tipo, depois uma
   amostra; 20 bastam);
4. os números de draws/s de cada rodada, e o hash do commit do build.

O que cada contador diz e **não** diz está em 4 e 5 e em 9: `pop_over_notice` e `blk_gpu_bytes_at_risk` são **limites
superiores** (aviso registrado, não escrita concluída; bytes em risco, não perdidos), e uma rodada com zero ocorrências
**não** invalida a janela nem os blocos (seção 0).

### 8.4 Medições do T3a (rodada 2, 2026-11-05)

**Rodadas (medido pelo usuário).** Build de `fc22def`. A string de versão do log diz `bold-dirac-tppzm7-32e6e17`, mas
a linha `[ListDiag] ligado ... totais a cada 30 s` só existe a partir de `fc22def` (`list_diag.h:150`; ausente em
`32e6e17`, conferido com `git grep`), e as macros estão na frente nos dois jogos, o que só acontece com `8ee3728`:
a string está velha (cache do CMake). FE: quatro rodadas no **mesmo lugar** (25 s depois de carregar o save,
parado), sem VSync, só `EDEN_BACK_THREAD_STATS=1` nas quatro (diferente do 8.3, mas igual entre elas), mais
`EDEN_LIST_DIAG=pop,blk` em b e d (conferido pela linha `ligado`). Split padrão (`2`), macros na frente em todas.
Nenhuma violação de P0 nas três rodadas com diagnóstico.

**Custo no FE (medido, `Back thread:` dos logs, amostras de 4 s depois da subida):**

| Rodada | Diag | draws/s (média) | Trás ocupada |
| --- | --- | --- | --- |
| a | desligado | 81 577 (5 amostras, 40-56 s) | 86,7% |
| c | desligado | 80 602 (5 amostras, 40-56 s) | 87,2% |
| b | `pop,blk` | 65 137 (5 amostras, 42-58 s) | 78,2% |
| d | `pop,blk` | 64 641 (5 amostras, 44-60 s) | 78,2% |

Desligado 81 090, ligado 64 889: **−20,0%** de draws/s, com ruído de ~1% entre as rodadas iguais. A linha de
base (`history/planner-2026-11.md`, Anexo A 6, −18%) se confirma no mesmo lugar.

**O custo está distribuído, não só nas threads do jogo (correção da revisão 4; medido, mesmos relatórios).** A thread
de trás fica menos ocupada (86,98% → 78,21%) porque recebe menos trabalho, mas o `other busy` sobe de 15,2% para
20,2% do tempo de parede, com `prepare draw` igual por draw (7,56 → 7,60 µs). Há também uma **perturbação de
comportamento**: os lotes de escritas seguradas passam de ~400/s (27,5 trechos cada, 10,2 páginas) para ~1 040/s
(10,7 trechos, 4,6 páginas; último relatório de cada rodada). O total de trechos por segundo fica parecido (~11 mil). Ou seja, o diagnóstico
**reparte a mesma aplicação em 2,6 vezes mais lotes**. Isso multiplica os custos por lote na thread de trás
(travas, varreduras de `NoteApply`), e as janelas A e B são observadas sob um agrupamento diferente do que existe
sem o diagnóstico. A causa é **hipótese**: escritores mais lentos espalham os avisos no tempo. Os dois lados
(escritor e aplicação) precisam ser medidos de novo.

**Custo do lado do escritor (verificado no código; quanto cada item pesa é hipótese).** São ~555 mil avisos/s
(b: 24,4 mi em 44 s; d: 25,0 mi em 44,7 s), e **80% vão para overflow**:
- `Ledger::Register` (`list_diag/ledger.h:160-210`) examina até `kScan = 8` slots (`:25`) e chama `Expired` em
  cada slot publicado. `Expired` lê o relógio a cada chamada (`:354-358`; `steady_clock::now`, `hooks.h:17-21`).
  Um aviso que vai para overflow pode custar até 8 leituras de relógio, mais 8 cargas `seq_cst`.
- Os contadores são `std::atomic<u64>` adjacentes numa `struct` só (`counters.h:20`, `:36-43`). `notice_registered`,
  `notice_overflow` e `notice_applied` estão na mesma linha de cache e são incrementados pelos seis núcleos do
  jogo e pela thread que aplica: compartilhamento falso a centenas de milhares por segundo.
- Todo aviso faz 3 cargas `seq_cst` do lote (`protocol.h:101-106`) e, se registrado, CAS, `exchange`, `store`
  `seq_cst`, `fetch_or` `seq_cst` no índice de vivos (`ledger.h:341-343`) e mais leituras de relógio.

**Cobertura e magnitude (medido):**

| Medida | b (FE) | d (FE) | Bananza |
| --- | --- | --- | --- |
| Registrados ÷ (registrados + overflow) | 19,7% | 19,5% | 16,6% |
| A: pops sobre aviso / registros / bytes | 32 / 582 / 2 588, todos `sample_equal` | 12 / 533 / 2 300, todos `sample_equal` | 10 / 361 / 2 144, 1 `sample_different` |
| B: aplicações sobre bytes da GPU | 201 272 de 347 917 (58%) | 205 370 de 355 514 (58%) | 67 277 de 74 497 (90%) |
| B: **ambíguas** entre as que cobrem bytes da GPU | 139 975 (70%) | 144 768 (70%) | 49 847 (74%) |
| B: `at_risk` (só não ambíguas) / `not_seen_cpu_read` | 6,70 MB / 96% | 5,97 MB / 96% | 1,38 MB / 99% |
| Aviso → aplicação, média / máximo | 6,0 ms / 630 ms | 6,0 ms / 616 ms | 2,2 ms / 77 ms |
| `InvalidateGPUCache`: chamadas / vazias / trocas de thread | 54 509 / 48% / 1 | 55 655 / 48% / 2 | 146 754 / 90% / 24 299 |

Leitura:
- **O `at_risk` não é confiável, nem como limite (correção da revisão 4, verificado).** `NoteApply`
  (`protocol.h:265-300`) só marca ambíguo um trecho com registro suspeito, de outro lote ou parcial. Um aviso
  perdido em overflow, ou reciclado por expiração antes da aplicação, **não deixa rastro**. Com um registro
  encontrado e outro perdido no mesmo bloco e lote, a lista `exact` fica incompleta e `at_risk` é afirmado.
  (Sem nenhum registro, o trecho já sai ambíguo, `protocol.h:695`: a afirmação contrária que estava aqui era um
  erro meu, corrigido pelo codador na 3.7.3.) Os 70% ambíguos vêm de
  sobreposição com outros lotes ou com lotes ambíguos (`apply_overlap_other_lot` 74 948,
  `apply_overlap_ambiguous_lot` 129 621 no b), não de overflow. Os 30% "não ambíguos" incluem trechos com avisos
  perdidos. O único limite superior válido é `blk_gpu_bytes_covered` (110 MB no b).
- **A** apareceu poucas vezes, sempre consistente com sobrescrita no FE; com 80% dos avisos recusados, isso **não
  mostra que ele é raro** (revisão 4). O `sample_different` do Bananza (4 B em
  `0x86154b8c`, núcleo 4, pop +260 µs, aplicação +738 µs) só diz que a amostra mudou entre o pop e a aplicação
  (seção 4). Não prova nem descarta o A.
- **Bananza:** a rodada não tem par sem diagnóstico, nem lugar estável. Foi só a carga do save e uns 5 s de chão
  preto, com a releitura de macro desligada (padrão desde `8ee3728`). Serve para cobertura e trocas de thread,
  não para custo. As 24 299 trocas de thread no `InvalidateGPUCache` (contra 1 ou 2 no FE) mostram que a
  convenção da P0 é exercitada de verdade nesse jogo; ela não foi violada.
- O ledger tem 1 024 slots por núcleo (`protocol.h:83`). Com ~555 mil avisos/s e 6 ms de vida média, um núcleo
  que concentre os avisos precisa de ~3 300 slots vivos, e `Register` só examina 8 a partir do cursor: o overflow
  é estrutural, não acaso (hipótese: a distribuição por núcleo não é medida).

**Consequência para o plano:** a próxima mudança do diagnóstico precisa baixar o custo, subir a cobertura e
**declarar a cobertura incompleta** quando ela ocorrer, tudo junto. Aumentar o ledger sem mexer no caminho quente
aumentaria o custo. Escopo do T3a.1: seção 11, revisão 4.

### 8.5 Medições do T3a.1 (rodada 3, 2026-11-06)

**Rodadas (medido pelo usuário; configuração conferida na linha `ligado` de cada log).** O build é de `c700e86` ou
posterior: a linha `ligado` traz a amostra, e a linha `Dirty 2 KiB` não tem mais a chave. FE no lugar de sempre
(25 s depois de carregar o save, parado), `EDEN_BACK_THREAD_STATS=1` em todas: 3a e 3c desligados; 3b e 3d com
`pop,blk` e `N=8`; 3e com `pop` e `N=1`. Bananza: uma rodada `pop,blk` com `N=8`. Nenhuma violação de P0. Zero
cruzamentos de 2 KiB. **Todas as identidades de conservação fecham com resíduo 0** nos quatro resumos.

**Custo no FE (amostras com a trás ≥ 85%):**

| Rodada | Diag | draws/s | `other busy` | Lotes de escritas seguradas |
| --- | --- | --- | --- | --- |
| 3a | desligado | 79 610 (5) | 15,0% | ~397/s, 27 trechos cada |
| 3c | desligado | 78 846 (4) | 15,0% | ~405/s, 27 |
| 3b | `pop,blk`, N=8 | 77 691 (4) | 16,2% | ~524/s, 21 |
| 3d | `pop,blk`, N=8 | 78 735 (5) | 16,3% | ~520/s, 21 |
| 3e | `pop`, N=1 | 71 394 (5) | 20,9% | ~857/s, 13 |

- **`pop,blk` com N=8: −1,3%** (79 228 → 78 213). O ruído entre rodadas iguais foi de 1,0% e 1,3%, então o custo está
  na borda do ruído e bem dentro do orçamento de 5%. No T3a era −20,0%. Medido com as estatísticas ligadas nos dois
  braços: vale para essa configuração (7.4.1).
- **A perturbação dos lotes diminuiu, mas não sumiu:** 1,3 vez mais lotes com N=8 (contra 2,6 vezes no T3a). Com
  `pop` e N=1, −9,9% e 2,1 vezes mais lotes, com o `other busy` em 20,9%. A perturbação acompanha o custo por aviso:
  é compatível com a hipótese 2 da 3.7.8, mas ainda não a prova.
- **`InvalidateGPUCache` (contadores do D1, mesmo trecho):** desligado ~1 800/s com ~400/s com dados; N=8 ~1 780/s
  com ~520/s com dados; N=1 ~1 630/s com ~860/s com dados. O número de chamadas quase não muda; muda quantas
  encontram dados.

**Cobertura e magnitude (resumos finais):**

| Medida | 3b (N=8) | 3d (N=8) | 3e (`pop`, N=1) | Bananza (N=8) |
| --- | --- | --- | --- | --- |
| Avisos vistos / amostrados (fração de avisos) | 28,5 mi / 3,43 mi (0,120) | 29,1 mi / 3,45 mi (0,119) | 26,7 mi / todos | 21,2 mi / 2,45 mi (0,116) |
| Amostrados que estouraram o ledger | **45%** | **45%** | **85%** | **54%** |
| Faixas amostradas sobre bytes da GPU | 22 636 | 19 412 | — | 6 569 |
| … ambíguas / incompletas / **afirmadas** | 47% / 10% / **43%** | 50% / 12% / **38%** | — | 74% / 9% / **16%** |
| B: `at_risk` nas afirmadas / `not_seen_cpu_read` | 387 KB / 92% | 283 KB / 89% | — | 44 KB / 92% |
| `at_risk` que o T3a teria afirmado nas incompletas | 404 KB | 408 KB | — | 147 KB |
| A: pops sobre aviso / registros / bytes | 6 / 62 / 268, todos `equal` | 3 / 29 / 124, todos `equal` | **24 / 1 144 / 5 252, todos `equal`** | 4 / 103 / 544, 1 `different` |
| Trocas de thread no `InvalidateGPUCache` | 1 | 1 | 1 | 24 249 |

Leitura:
- **As afirmadas não são amostra aleatória** (revisão 5): rajadas, lotes sobrepostos e estouro decidem quem chega lá.
  Uma diferença encontrada nelas confirma uma ocorrência; nenhuma diferença não descarta o B fora delas; a proporção
  nelas não vale para todas as aplicações.
- **O B existe nas faixas afirmadas.** São faixas com cobertura completa demonstrada: 43% e 38% das faixas amostradas
  do FE que cobrem bytes da GPU. Nelas a aplicação sobe por cima de bytes da GPU que a CPU não escreveu, ~40 B por
  faixa afirmada em média, e ~90% desses bytes estão fora de `cpu_read_ranges`. **Continua sendo limite superior**:
  falta saber se os bytes do guest diferem dos da GPU, que é o que o T3a.2 (`blkcmp`) mede.
- **O T3a superestimava o B.** Nas faixas que o T3a.1 declara incompletas, o T3a teria afirmado mais `at_risk` (404 KB) do
  que existe nas afirmadas (387 KB). Era o buraco do overflow parcial que o revisor apontou (revisão 4).
- **O estouro continua alto.** Com N=8 são ~78 mil avisos amostrados/s e vida média de 7,5 ms: pela lei de Little,
  ~570 registros vivos em média, abaixo dos 1 024 slots por núcleo. Mesmo assim, 45% estouram. **Causa provável
  (revisão 5, verificado no código):** `Register` examina no máximo 8 slots a partir de `cursor_` e só avança o cursor
  quando registra (`ledger.h:178`, `:232`). Depois de um estouro, o aviso seguinte examina os **mesmos** 8 slots
  ocupados, mesmo com o anel quase vazio. Então o estouro não prova anel cheio. Rajadas são a outra hipótese. Como `floor_raises` é pequeno (1 860), o
  estouro se concentra em poucos lotes, e por isso só 10% das faixas saem incompletas.
- **~60 avisos por trecho final** (~650 mil avisos/s contra ~11 mil trechos/s) **não** prova repetição no mesmo bloco de
  64 B, porque um trecho tem vários blocos (revisão 5). Juntar registros por `(núcleo, lote, bloco)` (T3a.3) fica
  **condicional**: só se o estouro continuar depois do avanço do cursor e o resultado do `blkcmp` pedir mais cobertura.
- **A, com todas as páginas (3e):** 24 pops sobre 1 144 registros, todos `sample_equal`, com 85% de estouro. Continua
  sendo um piso com cobertura de ~15%.
- **Bananza:** ambíguo domina (74%), por sobreposição com outros lotes (`apply_overlap_ambiguous_lot` 9 265). As trocas
  de thread (24 mil) não violam a P0. Sem rodada desligada, não há custo.

### 8.6 Medições do T3a.1b e do T3a.2 (rodada 4, 2026-11-06)

**Rodadas (medido pelo usuário; uma de cada configuração, por escolha dele: repetição só para confirmar algo
inesperado).** O build é de `cb3c982`: a linha `ligado` traz o `blkcmp`. FE no lugar de sempre, com
`EDEN_BACK_THREAD_STATS=1`: 4a desligado, 4b `pop,blk`, 4c `pop,blk,blkcmp`, 4d `pop,blk,blkcmp` com
`EDEN_LIST_DIAG_BLKCMP_SEED=2`. Bananza: `pop,blk,blkcmp`. Sem violação de P0. Todas as identidades de conservação,
inclusive as do `blkcmp`, fecham com resíduo 0. Os `Unmapped Device ReadBlock` (213 por rodada no FE) e os 4
`assert false` de `memory_manager.cpp:296` no encerramento do 4d são preexistentes: os mesmos números aparecem nas rodadas
3 e no log `d` da rodada 1.

**Custo (amostras com a trás ≥ 85%):** 4a 78 759; 4b 76 709 (**−2,6%**, um par só; na rodada 3, dois pares davam −1,3%);
4c 77 058; 4d 77 186. O `blkcmp` não mostra custo próprio em draws/s nesta medida. O `Finish` dele soma 173 ms e 157 ms na
sessão (~0,4% do tempo), **com picos de 20 e 30 ms**: isso perturba o frame, mas some na média.

**T3a.1b (cursor):** os amostrados que estouram o ledger foram de 45% (rodada 3) para **43,8%** (4b). **A hipótese do cursor
parado não explica o estouro.** Sobra a rajada, ou mais registros vivos do que a média sugere (**hipótese**). Ambíguas,
incompletas e afirmadas ficam como antes: 47%, 14% e 40% em 4b.

**T3a.2 (`blkcmp`):**

| | 4c (FE) | 4d (FE, semente 2) | Bananza |
| --- | --- | --- | --- |
| Elegíveis (afirmadas com `at_risk > 0`) / sorteadas | 10 455 / 2 589 | 9 891 / 2 381 | 796 / 189 |
| Comparadas / descartadas pelo orçamento | 193 / 2 396 | 188 / 2 193 | 65 / 122 (mais 2 por número de partes) |
| **Faixas com bytes diferentes** | **6 de 193 (3,1%)** | **4 de 188 (2,1%)** | **4 de 65 (6,2%)** |
| **Bytes diferentes / comparados** | **89 / 7 820 (1,1%)** | **65 / 7 724 (0,8%)** | **56 / 3 060 (1,8%)** |
| Thread | trás 193 | trás 188 | trás 59, frente 6 |

**Bytes antigos da GPU diferentes do payload que os substituiu: há ocorrências nos dois jogos.** Dois padrões nas
linhas de log:
- **FE, valores próximos.** Todas as faixas diferentes caem em poucas páginas (`0x810bb000` a `0x810ec000`). As palavras
  parecem floats próximos: a GPU tinha 0,42512 e o upload trouxe 0,41862; −1,20754 e −1,20370; 14,59291 e 14,58794. É o
  formato de um dado que a GPU atualiza a cada frame, sobrescrito por uma cópia mais velha que está no guest
  (**hipótese**).
- **Zeros por cima de dados da GPU.** Duas faixas no FE e as quatro do Bananza: o payload é zero onde a GPU tinha valor
  (por exemplo, `0xb727c5ad` em duas faixas do Bananza, a 1 s de distância). É o formato de um guest que nunca recebeu o
  dado da GPU (**hipótese**; ~90% dos bytes em risco estão fora de `cpu_read_ranges`).

**Interpretação (revisão 7):**
- **O que isto demonstra:** substituições divergentes **na execução instrumentada**. As faixas são afirmadas, então
  todos os avisos daquele lote estão em `exact`, e os bytes comparados são os que a CPU não escreveu nele.
- **O que isto não demonstra:** que a mesma ocorrência, frequência ou trajetória aconteceria sem o `blkcmp`, porque o
  `Finish` dele zera queries de oclusão. Nem demonstra corrupção visível.
- **As taxas** (2 a 6% das faixas comparadas) valem só para as afirmadas sorteadas, e as afirmadas não são amostra
  aleatória.
- **Sobra uma limitação do T3a inteiro (3.5):** o aviso registrado não é escrita concluída.

## 11. Revisões

| # | O que a crítica disse | Procede no código? | O que mudou |
| --- | --- | --- | --- |
| 1 | O aviso registrado não é escrita concluída: o hook fica depois do `Collect` e antes do `memcpy`; nomes e logs não podem dizer "escrita concluída"; a limitação afeta o T3a inteiro, não só a terceira intercalação | Sim: `HandleRasterizerWrite` roda em `GetPointerImpl` (`core/memory.cpp:587-590`) e o `memcpy` é do chamador (`:649-653`). Eu só tinha tratado a janela do registro como caso benigno do pop, e não como limite da interpretação | Seção 0 e 3.5; nomes `notice_*` e "aviso registrado" em todo o texto; contadores do pop são limite superior; amostras confundidas pela mesma limitação; sem hook novo, com caso de harness proposto |
| 2 | Endereço e sobreposição não identificam o lote (contraexemplo: o `Gather` retira A, a CPU registra B no mesmo bloco, a aplicação de A encontra B). Propôs `lot_started`/`lot_done` por gerenciador, leituras antes e depois do `Collect`, `(núcleo, lote)` até o `NoteApply`, conjunto para faixas juntadas, `blk` só do mesmo lote | Sim. Contraexemplo confirmado (`:56-82` retira sem aplicar; a aplicação é depois, `gpu.cpp:134-162`). O `gather_epoch` (`:57`) é `relaxed` e não serve. **Duas correções à proposta:** o número do lote tem de ser a ordem das **retiradas** sob o `guard`, não dos incrementos (dois `Gather` concorrentes podem inverter); e a demonstração pede `seq_cst` em `current` e nos contadores (a ordem `acquire`/`release`/`relaxed` do `Collect` e do `Gather` de hoje não prova o "lote `d+1`" no caminho "já coberto") | 3.3: protocolo, ordem de memória, demonstração P1 a P4, passagem do `(núcleo, lote)` com a junção, regra de aposentadoria, ambíguo; `Diag` como parâmetro de modelo (desligado = código de hoje); `blk` só do mesmo lote |
| 3 | O seqlock não basta (expiração de 5 s, leitores marcando): estado atômico com geração e fase, CAS do escritor, payload todo `std::atomic`, `t_pop`/`t_apply` numa palavra com a geração e CAS esperando a geração lida, tentativas limitadas, testes determinísticos com pontos de parada | Sim: eu tinha dito "seqlock" e "slot pendente nunca reaproveitado, exceto por expiração", o que deixa o leitor marcar um slot reciclado. Ajuste: o payload do pop também leva a geração, para a escrita atrasada de um leitor não corromper a geração nova | 3.4 inteira (inclusive a ABA declarada) e os quatro testes de reciclagem em 8.1 |
| 4 | Resultados `sample_equal`, `sample_different`, `unverified` com tamanho da amostra e cobertura, sem "benigno" nem "perda"; `host_only` vira `not_seen_cpu_read` | Sim | Seções 4 e 5, contadores e logs |
| Adendo | Gravações de `lot_*` condicionadas ao diagnóstico; declarar (a) a flag, (b) os contadores (atômicos, ordem, leitores), (c) a frequência real **contada**, (d) a sincronização; o lote tem de acompanhar o `Gather` até a aplicação, inclusive com a junção entre núcleos, sem mudar o caminho desligado | Sim. Verifiquei `core.cpp:644-646` (os 6 gerenciadores, vazios inclusive) e `NUM_CPU_CORES = 6` (eu havia escrito 4 no tamanho do anel). `OnCachedWrites` só tem um chamador (`gpu.cpp:162`); `InvalidateGPUCache` tem outros chamadores que não abri | Seção 7 (tabela a a d) e 3.3 (como o lote chega); anel de 384 KiB; contadores reais das chamadas |
| 5 (revisão 2) | **Exclusão entre `Gather` no mesmo gerenciador:** o `guard` protege só a troca; a iteração e o `clear()` do `front_buffer` ficam fora (`:56-82`); inventário de chamadores e threads, com e sem split; a exclusão vale? escrevê-la como precondição ou registrar a falha preexistente | Sim para o fato do código. O inventário **confirma** a leitura do planejador e a **amplia**: a frente também chama, depois de `Drain`, em `puller.cpp:225,252,259,264,291` (`ReleaseFences` direto), além de `dma_pusher.cpp:176-183`; e o `TickWork` do `Defer` é `gpu_thread.cpp:82`, não `:81`. A thread de fences não chama. A exclusão vale nos caminhos lidos **por convenção do `Drain`, não por trava**; não abri `MaybeStart`/`Stop`, `query_cache.h:586` nem o dispatch de `maxwell_3d.cpp:435` | `docs/gpu-contract-inventory.md`, 7.3 (tabela de chamadores); 3.3: P0 como precondição, `gather_active`, `gather_overlapped`, `apply_out_of_order`, `violation_floor`; o harness respeita P0 e tem um teste que a viola de propósito |
| 6 (revisão 2) | **Publicação atrasada:** o escritor publica o aviso de L depois da aplicação de L, e um pop o acha (janela falsa). Propôs `apply_started_lot` (`seq_cst`) gravado antes da varredura e lido pelo escritor depois de publicar | Sim: o contraexemplo é real (a regra de aposentadoria da 3.3 só vê o que já está publicado quando a aplicação varre). A Dekker com `seq_cst` fecha: ou a varredura vê o registro, ou o escritor vê o lote. **Acréscimo:** entre a publicação e a leitura o registro existe e não está conferido; sem um estado `checked` o pop o contaria. Um valor monotônico basta só por P0 | 3.3.1; `late`/`checked` em `marks`; `pop_over_unchecked`; `notice_late`; testes determinísticos e a variante sem a verificação, que mostra a janela falsa |
| 7 (revisão 2) | A referência do teste de lote ("o endereço aparece no callback") não basta quando vários avisos usam o mesmo bloco | Sim, e o harness mostra o tamanho do buraco: com o mutante "lote seguinte", a conferência por identidade falha em 5 de 5 e a por endereço é enganada 3 vezes | 8.1: roteiros escritos à mão, com a coalescência conhecida e o lote esperado vindo do roteiro; o mutante é parte do teste |
| 8 (revisão 2) | Custo desligado: retirar "nenhuma linha de cache nova em uso" e "mesmas instruções em x86" | Sim: 16 bytes (agora 40) podem deslocar campos ativos; um `store` `seq_cst` pode custar mais que um comum | Seção 7 e 3.3: as duas frases viram "a verificar por inspeção do código gerado ou medição" |
| 9 (achado do harness) | (não veio da revisão) A conservação de fim de vida dos registros falhou por 8 no estresse | Sim, **falha do meu protocolo**: reciclar um slot `publicado` e expirado contava `notice_expired` mesmo quando o registro velho já estava `applied` e ainda não liberado (contado duas vezes: retirado e reciclado) | 3.4, passo 3: o escritor sela o `marks` velho por `exchange` e conta `expired` só se o selo não traz `applied` nem `late` |
| 10 (revisão 3, A) | **Geração truncada:** o `Handle` guarda só `gen16` e o `Free` compara com a geração completa; a partir da 65536 a liberação falha, o registro `late` fica publicado e a conservação quebra. Procurar outros pontos que misturem `gen16` e geração completa | Sim, e achei um segundo: `ReadPop` tratava a etiqueta 0 como "sem payload", então toda geração de 16 bits baixos nulos perdia a amostra. Teste determinístico **antes da correção: 6 falhas** (65536: amostra `unverified`, slot preso `publicado`, conservação; 65537: o `Free` também falha). Outro ponto: o `+7` do teste que montava a etiqueta com 16 bits | 3.4: geração completa no `Handle`, `Tag(g) = g % 65535 + 1` (nunca zero), `Free` pela geração completa. Teste de fronteira (65534, 65535, 65536, 65537, 131071, 131072) nos caminhos normal, tardio (Late + Free), aplicação, pop e expiração, com a conservação dos dois lados. **Depois: 0 falhas**, e a mutação que reintroduz o bug é pega na 65536 |
| 11 (revisão 3, B) | O mesmo código no teste e no emulador: protocolo único em `src/video_core/list_diag/*.h`, `Diag=true` no próprio `gpu_dirty_memory_manager.h`, o harness testa a variante real; `manager.h` só para a equivalência ou sai | Sim: o harness anterior testava uma cópia, e uma divergência entre a cópia e o emulador passaria despercebida | Seção 2 e 8.1.1: headers autocontidos incluídos pelos dois; a equivalência usa o `Collect`/`Gather` antigo (`list_diag_legacy_manager.h`); o modelo e o `manager.h` saíram |
| 12 (revisão 3, C) | P0 violada invalida o diagnóstico da sessão, não só alguns lotes: na primeira ocorrência o relatório diz, em destaque e uma vez no log, que os resultados a partir dali não são confiáveis, e o resumo repete | Sim. O `violation_floor` só tornava ambíguos alguns lotes | 3.3: `CheckViolation` (primeira ocorrência de `gather_overlapped` ou `apply_out_of_order`): uma linha no log, o prefixo `[P0 VIOLATED]` no relatório, o aviso no resumo e um **instantâneo dos contadores** no instante da violação; os contadores continuam. Sem trava corretiva |
| 13 (achado ao implementar) | (não veio da revisão) a varredura do livro-razão por faixa lia 6 × 1024 slots, sob o `buffer_cache.mutex` | Sim, e é custo que perturba justamente o que o diagnóstico mede: a praça tem centenas de faixas por lote | 3.4: índice de slots vivos (bitmap) com a ordem publicar-depois-ligar e a releitura em `Free`; o teste confere o índice contra os slots publicados |
| 14 (revisão 4, sobre `dc4d0a9`) | (1) Com o diagnóstico ligado, um aviso de página não amostrada deve continuar em `CollectT<true>`: misturar com `CollectT<false>` no mesmo gerenciador quebra as premissas da prova, porque os avisos não amostrados também mexem no mesmo `current` e empurram dados para `back_buffer`. (2) Overflow parcial no mesmo bloco e lote deixa `exact` incompleta sem marcar ambíguo; pede teste e mecanismo conservador. (3) Amostra por página, sim; predicado pelo mesmo endereço em todos os hooks, independente do núcleo, com `N` e semente fixos e registrados; resultados observados em primeiro lugar, sem multiplicar tudo por `N`. (4) Recorte do pop por página só no diagnóstico, com o deslocamento do ponteiro, o vínculo `(núcleo, lote)` intacto e contagens separadas (pops originais, fragmentos, fragmentos selecionados). (5) A ociosidade da trás não localiza o custo: o `other busy` sobe de 15,2% para 20,2%. (6) Contadores por núcleo continuam atômicos; conservação só com a execução parada | (1) Sim: `CollectT<true>` só troca as ordens de memória de `current` para `seq_cst` (`gpu_dirty_memory_manager.h:56-85`), e a prova da 3.3 assume essa ordem em todo acesso a `current`. No x86-64, CAS e `exchange` já são instruções com trava nas duas variantes, e a carga `seq_cst` é um `mov`: a economia perdida deve ser pequena (mapeamento padrão, não conferido no binário). (2) Sim, no caso parcial (`protocol.h:265-300`). O caso "sem nenhum registro" que eu acrescentei não procede: `protocol.h:695` já o torna ambíguo (corrigido na 3.7.3). Achado meu: a reciclagem por expiração (`ledger.h:166-201`) também perde um registro antes da aplicação dele, e cai no mesmo caso. (3) e (4) Sim. (5) Sim, conferido nos logs; achado meu: o diagnóstico reparte a aplicação em 2,6 vezes mais lotes (8.4). (6) Sim | 8.4 corrigido (custo distribuído, `at_risk` não confiável, A não mostrado como raro). Escopo do T3a.1 abaixo |
| 15 (revisão 5, sobre `d348ace`) | (1) T3a.1 sem bloqueador. (2) T3a.2 antes de T3a.3; T3a.3 condicional; o cursor de `Register` só avança no sucesso, e o estouro pode vir daí; "60 avisos por trecho" não prova o mesmo bloco. (3) O `blkcmp` compara com o payload **efetivamente enviado** no upload: não usar `DownloadBufferMemory` (ele mexe no rastreio e escreve no guest), não reler o guest depois, só declarar substituição se o caminho chegar ao upload; o upload pode passar à frente da cópia diagnóstica pela reordenação. (4) A versão síncrona, amostrada e limitada, serve para achar uma ocorrência; a perturbação deve ser declarada. A frente usa o rasterizador depois de `DrainBack`. (5) Seleção pseudoaleatória com semente, com denominadores; o resultado diz "bytes antigos da GPU diferentes do payload que os substituiu" | Sim, tudo conferido: o hook antes de `:148-150` e `:154-156`; o payload é o `tmp_buffer` (`buffer_cache.h:159-162`); `DownloadBufferMemory` em `:2145-2191`; a reordenação depende de `IsRegionUsed` (`vk_buffer_cache.cpp:455`), então um `MarkUsage` da cópia diagnóstica a impede; `puller.cpp:179-180`; `ledger.h:178`/`:232` | 8.5 corrigido (amostra não aleatória, causa provável do estouro, T3a.3 condicional). Escopo do T3a.1b e do T3a.2 abaixo |

**T3a.1b (decidido pelo planejador; pequeno, sem mudar o protocolo dos slots):** quando `Register` estoura, o cursor do
núcleo avança `kScan` posições, para o aviso seguinte examinar outros slots. O cursor é privado do escritor do
núcleo (π4) e não entra na prova. Um teste: 8 slots seguidos ocupados e não expirados, o resto livre; o primeiro aviso
estoura e o segundo registra fora deles.

**T3a.2 (`blkcmp`; escopo aprovado pelo revisor, revisão 5; desenho na seção 3.8, sem código):**
- **Parte nova `blkcmp`** de `EDEN_LIST_DIAG` (exige `blk`). Só considera faixas **afirmadas com `at_risk > 0`**, e
  sorteia entre elas com semente própria, de forma reproduzível (não "1 de cada M"). Tem também um orçamento por
  segundo e um teto de tamanho, ambos declarados.
- **Onde:** em `InlineMemoryImplementation`, depois de `SynchronizeBuffer` e **antes** da cópia de upload. Nenhum outro
  caminho: se `CachedWriteMemory` retorna antes (`:148-150`) ou vai para `WriteMemory` (`:154-156`), a faixa sorteada
  conta como descartada, "sem upload".
- **Primeira versão síncrona:** staging **próprio** de download; `MarkUsage` da região, para a reordenação não passar o
  upload à frente; cópia buffer → staging com barreira; `Finish`; cópia dos bytes antigos. **Nada** de
  `DownloadBufferMemory`, escrita no guest, `ClearDownload` ou mudança em `gpu_modified_ranges`. A referência é o
  `inlined_buffer` que o upload vai enviar, nos bytes `at_risk`. A perturbação (um `Finish` sob o `buffer_cache.mutex`
  por comparação) é declarada no relatório. A versão assíncrona, por fence, fica para depois, se a síncrona
  perturbar demais.
- **Thread:** a mesma que hoje grava o upload (a de trás, ou a da frente depois de um `DrainBack` completo,
  `puller.cpp:179-180`). Conta as duas separadamente.
- **Saída:** elegíveis, sorteadas, comparadas, descartadas por motivo (orçamento, sem upload, sem mapas de memória,
  tamanho); faixas iguais e diferentes; bytes comparados e diferentes. As primeiras diferenças vão ao log com
  endereço, lote, deslocamentos e amostra dos bytes. O texto do resultado: "bytes antigos da GPU diferentes do
  payload que os substituiu". Isso **não** prova corrupção visível, nem exclui uma escrita legítima concorrente.
- **Fora:** T3a.3 e a versão assíncrona.

| # | O que a crítica disse | Procede no código? | O que mudou |
| --- | --- | --- | --- |
| 16 (revisão 6, sobre `54e2381`) | (1) T3a.1b aprovado e encerrado. (2) **Bloqueador:** a captura depois de `SynchronizeBuffer` chega tarde. `InlineMemoryImplementation` faz `ClearDownload`, subtrai a faixa de `gpu_modified_ranges`, `FindBuffer` e `SynchronizeBuffer` (`:2116-2121`), e este último sobe as faixas da CPU fora de `gpu_modified_ranges` (`:2002-2014`), então pode sobrescrever os bytes `at_risk` antes da cópia diagnóstica. A frase "a posição não importa" da 3.8.1 está errada: guardar endereços não guarda valores. (3) `MarkUsage` e `reorder_unprotected` saem da versão síncrona e ficam como requisito da assíncrona. (4) Marca de thread própria, com `other/unknown`, sem supor "frente". (5) M=4, 5/s e 4096 B estão bem; declarar taxa sustentada e rajada do balde; o staging precisa caber o alinhamento das até 16 partes. Tirar o teste de sanidade que rejeita 100% de diferenças com `gpu_old` zerado | Sim: conferido em `buffer_cache.h:2002-2009` e `:2116-2121`. E o `FindBuffer` também não serve para a captura: ele pode chamar `SynchronizeBufferWrites` (`:1759-1761`) e criar buffer. O começo dele, `page_table[page]` + `IsInBounds` (`:1754-1758`), é consulta pura | Decisão do planejador, abaixo |

**T3a.2, revisão 6 (decidido pelo planejador):**
- **Ponto da captura:** a **primeira** coisa de `InlineMemoryImplementation`, antes de `ClearDownload`. A faixa sorteada
  é procurada só por consulta: `page_table[device_addr >> CACHING_PAGEBITS]` e `IsInBounds(device_addr, size)`. Nenhum
  `FindBuffer`. Sem buffer único que contenha a faixa, ela é descartada como `no_single_buffer`. Daí vêm o staging
  próprio, a cópia com barreira, o `Finish` e a cópia dos bytes antigos. Depois, o código de hoje segue **sem mudança**.
  O payload de referência continua sendo o `inlined_buffer`, que o chamador já preencheu.
- **Por que isso basta:** tudo o que o upload desta aplicação pode sobrescrever (`SynchronizeBuffer`, o próprio upload) é
  gravado **depois** do `Finish`. O que veio antes já está na fila e é produtor anterior.
- Fora da versão síncrona: `MarkUsage` e `reorder_unprotected`, que ficam escritos como requisito da assíncrona.
- **Thread:** marca `thread_local` própria do diagnóstico, posta onde a thread de trás e a da frente usam o
  rasterizador. Sem marca, a comparação conta como `other/unknown`.
- **Balde:** taxa sustentada de 5/s e rajada de até 5, as duas declaradas. Staging dimensionado pela soma das partes
  com o alinhamento delas.
- **Testes:** sai o teste de sanidade dos zeros; ficam os do harness.

**T3a.1 (escopo aprovado pelo revisor, revisão 4; desenho na seção 3.7, sem código):**
- **Três caminhos no escritor:** desligado = `CollectT<false>` (como hoje); ligado e página fora da amostra =
  `CollectT<true>`, sem ledger, sem carga do lote, sem contador compartilhado; ligado e página na amostra =
  `CollectObserved` completo.
- **Predicado:** `hash(seed, endereço >> 12) % N == 0`, sobre o mesmo endereço em todos os hooks (o `Gather`
  entrega `PAddr`, que o `InvalidateGPUCache` já usa como `DAddr`, `gpu.cpp:133`), sem depender do núcleo. `N` e a
  semente ficam fixos na sessão: `EDEN_LIST_DIAG_SAMPLE` (padrão 8, `1` = todas as páginas) e
  `EDEN_LIST_DIAG_SEED` (padrão fixo), ambos impressos na linha `ligado` e no resumo.
- **Cobertura incompleta declarada:** todo aviso de página amostrada que **não** chega a um registro aplicável
  (overflow; reciclagem por expiração de registro não encerrado) marca, de forma conservadora, a cobertura do seu
  `(núcleo, lote)` como incompleta. Se o lote do aviso for ambíguo, marca todos os lotes a partir dele, como o
  `violation_floor`. A aplicação de um trecho cujo conjunto `(núcleo, lote)` tenha cobertura incompleta conta
  `blk_incomplete` e **não** afirma `at_risk`. Sem registro nenhum num trecho amostrado com bytes da GPU, a
  cobertura também é incompleta, como a seção 5 já previa. Nunca falso "completo"; falso "incompleto" é aceito
  e contado. A granularidade (por `(núcleo, lote)` ou por `(núcleo, lote, página)`) é decisão do desenho.
- **Pop:** recorte por página só no diagnóstico, com o ponteiro deslocado. Contadores separados:
  `pop_ranges` (originais, como hoje), `pop_fragments`, `pop_fragments_selected`. Os eventos de um pop são
  agrupados pelo pop original.
- **Caminho quente:** uma leitura de relógio por `Register`; contadores do lado do escritor por núcleo (atômicos
  relaxados com um escritor só, alinhados a 64 B), somados no relatório. Protocolo dos lotes, P0 e 3.3 sem
  mudança.
- **Relatório:** valores observados; nenhuma multiplicação por `N`. Os totais a cada 30 s são aproximados; a
  conservação só vale no resumo final, com a execução parada.
- **Testes novos:** mistura de páginas selecionadas e não selecionadas nos três caminhos do `Collect`; overflow
  parcial e total no mesmo bloco e lote; reciclagem por expiração antes da aplicação; recorte de pop atravessando
  páginas selecionadas e excluídas; `N=1` equivalente ao T3a, a não ser pelos contadores novos de cobertura
  incompleta; aviso fora da amostra nunca toca o ledger nem os contadores do lote; conservação na amostra com a
  execução parada.
- **Aceite em casa:** custo ≤5% de draws/s como alvo medido; `other busy` e a linha `Invalidation batches`
  comparados com e sem diagnóstico (a perturbação de 2,6 vezes precisa sumir ou ser explicada); `blk_incomplete`
  baixo nas páginas amostradas. Depois, uma rodada só com `pop` e `N=1` para o A, e sementes diferentes.
- **Fora:** T3a.2 (`blkcmp`, só desenho depois do T3a.1 medido), T3b, taxas separadas por parte.

### 12.4 Ordem, riscos e o que o desenho não faz

**Ordem de implementação proposta:** (1) o resolvedor de configuração (leitor de ambiente injetável) e seus testes (puro, não muda comportamento além do erro), com a função única do `merge`
e o sink com severidade; (2) o objeto de sessão, o vínculo (`EnterOp`, `Op`, dono do lote e do pedido) e os testes S1 a S8; (3) a extração do fluxo do `blkcmp` e seus testes; (4) os testes do T4.0 e a
independência de ordem (`--order rand`). Cada passo um commit, com a mutação de sensibilidade registrada.

**Riscos.** O `EndSession` no fim do `ShutdownMainProcess` e o `BeginSession` no `SetupForApplicationProcess` tocam `core.cpp`, que
a nuvem não compila (só a leitura e o harness); a verificação do ciclo é na compilação do usuário e numa sequência de dois jogos.
O caminho `Load` com falha (`ShutdownMainProcess` chamado em `core.cpp:343` e `:359`, antes de o diagnóstico começar) deve deixar o
`EndSession` inofensivo sem `BeginSession` (idempotente).

**Decisões a aprovar.** (a) Variável vazia como **erro**; (b) erro em qualquer variável do diagnóstico **desliga o diagnóstico todo**
(muda o 3.7.1); (c) `blkcmp` sem `blk` é erro; (d) estado aposentado até o fim do processo, em vez de liberado; (e) o resumo passa
a sair no `EndSession`; (f) `EDEN_HELD_WRITE_MERGE`: função única ou duas leituras declaradas; (g) a linha de aviso para
`EDEN_LIST_DIAG_*` ignorada; **(h) o vínculo de sessão desde a origem como garantia de isolamento (12.1b), a aposentadoria só como proteção de memória**; (i) um só ponto de anúncio em `GPU::Start`, a linha
pendente emitida pelo `EndSession` se o carregamento falhar antes, e a severidade até o `LOG_ERROR` (12.2); (j) a configuração como instantâneo por sessão, com o leitor de ambiente injetável (12.2);
(k) `video_core/held_write_merge.h`, uma função para o `merge` (12.2); (l) o custo declarado do desligado: duas leituras `relaxed` em vez de uma enquanto nenhuma sessão ligou o diagnóstico (V5).

**Não faz:** código; o gerenciador e o O1; a L4 (o resumo de configuração e a revisão de código na linha); nada ligado pelo ID do jogo;
os custos com tudo desligado e a consolidação dos docs (7.3, achados 4 a 6).

