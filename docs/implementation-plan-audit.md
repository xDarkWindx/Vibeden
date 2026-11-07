# Consistência entre implementação e plano: Ocarina e desempenho

Revisor, 2026-11-07, árvore `4e7a436`. Escopo: kernel de arbitragem, fluxo GPU/split, queries, políticas e contratos
necessários às otimizações de `future-optimizations-plan.md`. Referências de código relativas a `src/`, salvo dito.
**Verificado** = leitura nesta revisão; **hipótese** = sequência/efeito ainda sem reprodução. Não houve port,
alteração de código, build Windows, execução de jogo ou medição. T4.2 segue aguardando sua entrega; não foi revisto
um diff de implementação dele. A revisão do renome continua válida para instalação nova e modo portátil.

**Conclusão:** o trabalho implementado melhora mecanismos existentes; ainda não entrega as interfaces gerais dos
três contratos. Isso é compatível com a evolução incremental de `architecture-plan.md` 5.1, desde que não se usem
os modelos/testes locais como garantia de integração. Há lacunas concretas que precisam virar critérios de entrega
antes de certos próximos passos, sem bloquear todas as otimizações por todos os problemas abertos.

## Achados prioritários

### A1 — Ocarina: `WaitIfEqual64` precisa de uma cadeia de ABI, não só enum (alta)

**Verificado:** `core/hle/kernel/svc_types.h:74-78` só define tipos 0, 1 e 2; o validador de
`svc/svc_address_arbiter.cpp:30-39` rejeita 3 com `ResultInvalidEnumValue`. Além disso, o wrapper AArch64 já converte
X2 para `int32_t` (`svc.cpp:1640-1645`); a assinatura SVC, `KProcess::WaitAddressArbiter` (`k_process.h:493-494`) e
`KAddressArbiter::WaitForAddress` (`k_address_arbiter.h:44-52`) continuam `s32`. A leitura/igualdade atual também é
de 32 bits (`k_address_arbiter.cpp:306-331`), e a validação alinha só a quatro bytes (`svc_address_arbiter.cpp:51`).

O plano cita o item, mas ainda não define esse contrato de ponta a ponta. Acrescentar só enum/case faria o tipo
ser aceito com valor truncado ou leitura estreita. O sufixo `WaitForAddress64` já existente indica o wrapper de
ABI; não comprova uma comparação de memória de 64 bits. Na
[referência Frizti `c9ebb5c3`](https://github.com/Frizti/Lichii/commit/c9ebb5c3af672a0472ca0811392f04fab10203ab),
foram lidos os hunks de arbitragem: eles também ampliam X2/signaturas, diferenciam leitura e alinhamento. A mensagem
atribui o bloqueio de boot ao tipo 3; não foi reproduzido com Ocarina aqui. Os demais ports de shader desse commit
não foram revisados/aprovados por esta leitura e não devem entrar junto em bloco.

**Antes de implementar:** desenho próprio do ABI, alinhamento de oito bytes, leitura guest validada, largura e
sinal por tipo, atomicidade do teste/enfileiramento sob a trava do scheduler, timeout, cancelamento e sinalização.
Testes: mesmos 32 bits baixos com altos diferentes; bits altos não nulos; desalinhamento; faixa inválida/cruzando
página; timeout zero/positivo/infinito; wake/terminação; regressão dos tipos 0/1/2 e definição explícita do ABI de
32 bits. Não estreitar `SignalToAddress` nem ampliar seus efeitos por associação de nome. Esse item de kernel não
precisa esperar L4, heap de descritores ou solução completa de coerência GPU.

### A2 — Falha de produtor é apagada; métricas podem contar trabalho que não foi enviado (alta)

**Verificado:** `DmaPusher::HasFailedNativeWork` retorna `false` com split, e sem split registra que continuará,
zera as duas flags e também retorna `false` (`video_core/dma_pusher.cpp:60-79`). A trás limpa flags depois de métodos
e multi-métodos (`gpu_split.cpp:61-66,336-352`). A operação de acquire não suportada só registra erro e marca uma
dessas flags (`engines/puller.cpp:241-249`). Isso não é o estado persistente de canal suspenso proposto pelo plano.

Há uma contradição observável por leitura: `vk_rasterizer.cpp:354-365` diz "refusing submission completion", mas a
flag assim criada é apagada pelos caminhos acima. Não há aqui prova de que um consumidor posterior de um compute
rejeitado será impedido de usar seus resultados ausentes. O dano concreto num jogo ainda depende do programa.
É a situação que `architecture-plan.md` 2.1.12/12.2 b pretende tratar, não uma garantia já implementada.

Também `PrepareDraw` incrementa `draws` antes de procurar/configurar o pipeline (`vk_rasterizer.cpp:335-343`,
`:372-394`): há retornos de draw rejeitado ou adiado depois da contagem. Portanto draws/s e tempo por draw medem
tentativas nesse caminho, não provam que o mesmo trabalho útil foi renderizado. Não é erro aritmético da métrica;
é um limite que fica crítico em novos lowerings/shaders e otimizações que pulam trabalho.

**Critério antes de aceitar esses ganhos:** manter identificáveis tentativas, envios, adiamentos e rejeições,
com saúde da sessão e configuração efetiva no A/B. Teste dirigido: produtor rejeitado → consumidor dependente →
sinal de conclusão, nos dois modos de split. Uma decisão nova entre suspender e continuar precisa de desenho;
a compatibilidade atual deve ser identificada, não silenciosamente anunciada como execução estrita. A revisão
não autoriza mudar esse padrão por passagem nem requer rastrear todo buffer para iniciar o item de kernel.

#### A2.1 Pedido ao codador: observar o desfecho do trabalho (planejador, 2026-11-07; localizada, lote 3)

Só a primeira das duas entregas de A2 (`architecture-plan.md` 5.2.1, item 4): **tornar visível**, sem mudar a execução.
A suspensão persistente de canal é contrato e fica para um desenho próprio.

**Desfechos que o código já distingue (conferido pelo planejador):**

| Desfecho | Onde | Hoje |
| --- | --- | --- |
| draw gravado | `vk_rasterizer.cpp:400-402` (`submitted = true` depois de `draw_func`) | contado em `draws` junto com os outros |
| pulado: pipeline em compilação assíncrona | `:373-377`, `TakeDeferredDraw()`; causas em `vk_pipeline_cache.cpp:822-833` (tradução em curso, `BuildNewGraphicsPipeline` falso) e `:847-860` (`CanSkipDraw`) | invisível |
| substituído pelo handler do reset indireto | `:378-381` (`TryNx2IndirectReset`) | invisível |
| rejeitado: sem pipeline | `:373-377`, sem `draw_deferred` | só o `LOG_ERROR` limitado em canal nativo (`:355-365`) |
| rejeitado: `Configure` falso ou exceção de shader | `:388-393` | idem, ou o `LOG_ERROR` da exceção |
| compute: despachado, sem pipeline, `Configure` falso, grade acima do limite | `DispatchCompute`, `:737-790` | invisível no Switch 1; exceção no nativo |

**O que fazer:**
- Contadores por desfecho (draws e dispatches), atrás de `BackStats::Enabled()`, numa linha nova do relatório
  (`Work outcomes: draws recorded N/s, skipped (async build: translating/not built) N/s, replaced N/s, rejected (no
  pipeline/configure/exception) N/s; dispatches ...`). A linha `Back thread:` continua igual, para não quebrar as
  comparações antigas; a nova diz quantos dos `draws/s` foram de fato gravados.
- Sem estatística, nada novo no caminho do draw. Os `LOG_ERROR` atuais ficam como estão.
- Separar adiamento de rejeição e não contar duas vezes: um draw pulado por compilação **não** é refeito depois (o
  comentário em `vk_pipeline_cache.cpp:857-858` diz que é descartado de propósito); conferir isso e escrever no doc.
- `HasFailedNativeWork` e o apagamento das flags (`dma_pusher.cpp:60-79`, `gpu_split.cpp:336-352`) **não mudam**:
  só contar quantas vezes a flag foi apagada sem consumidor, se der para fazer sem tocar na execução.

**Teste (falha sem a correção):** a classificação dos desfechos numa função pura (entrada: o que aconteceu; saída: o
balde), testada na nuvem, com mutação que troca dois baldes; o relatório testado como os outros do `back_thread_stats`
(`frame-stats-harness` ou o harness que já cobre o relatório). `vk_rasterizer.cpp` e `back_thread_stats.cpp` não
compilam aqui: listar.

**Validação:** um log `base` do FE e um do Pokopia com a linha nova; a soma dos baldes bate com `draws/s` da linha
`Back thread:`. Com a chave desligada, tempo por draw igual dentro do ruído (triagem). O número que interessa: quantos
draws do FE são pulados ou rejeitados em regime; se for relevante, entra na leitura do tempo por draw dos A/B.

**Não fazer:** suspender canal, mudar o que é gravado, mudar `HasFailedNativeWork`, mudar a linha `Back thread:`.

#### A2.2 Implementação da observação (codador, 2026-11-07; lote 3)

- Classificação pura e formatação real da linha em `video_core/work_outcomes.h`; contadores da
  thread de preparação no `DrawThread`. `Report` copia e zera esses contadores na mesma janela
  de `draws`; a linha **`Back thread:` não foi alterada**.
- Draws: gravado após `draw_func`; pulado por tradução em curso (inclui `BuildNewGraphicsPipeline`
  falso após `WaitForGraphicsTranslation`); pulado pelo pipeline ainda não construído em
  `BuiltPipeline`; substituído por `TryNx2IndirectReset`; rejeitado sem pipeline, por Configure
  falso ou por exceção. Um guard de saída observa exceções que escapam sem alterar sua propagação.
  O motivo extra no pipeline cache só é escrito/lido com `BackStats::Enabled()`.
- Dispatches: gravado após enfileirar os comandos diretos/indiretos no scheduler, ou rejeitado por
  ausência de pipeline, Configure falso, grade acima do limite ou exceção. Se ausência de pipeline
  ou Configure falso também lançam a exceção nativa existente, conta só a causa original, uma vez.
  **Gravado não comprova execução na GPU**: os callbacks mantêm inclusive o teste `IsBound()`
  existente. Esta entrega observa as saídas do rasterizador, não o sucesso posterior do worker/driver.
- **Não há reenvio de um draw pulado**: `TakeDeferredDraw()` só consome o marcador; os retornos
  `nullptr` de `CurrentGraphicsPipelineSlowPath`/`BuiltPipeline` descartam o draw atual de propósito.
  O balde de skipped é separado de rejected e de recorded, nunca contado duas vezes.
- Todos os incrementos ficam atrás de `BackStats::Enabled()`. Desligado, ficam os testes da chave
  nos pontos observados/guard de saída; não há incrementos, timestamps novos ou formatação no draw.
  O estado local do guard não muda execução. Não foi medido custo por draw no jogo na nuvem.
- Soma **dos contadores inteiros** dos 7 baldes de draws = tentativas de PrepareDraw no intervalo.
  A soma das taxas impressas pode diferir alguns draws/s por arredondamento independente a zero
  casas. Dispatches têm 5 baldes próprios. A primeira janela de aquecimento continua descartada
  pelo `Report` existente. Não há nova política nem nova chave.
- `HasFailedNativeWork`, limpeza das flags, logs de erro e comportamento de falha permanecem
  intactos. Não foi adicionado o contador opcional de flags apagadas: cobrir os dois modos exigiria
  tocar também no método que o prompt proíbe alterar. Suspensão/saúde persistente continuam pendentes.
- **Verificado:** FrameStats `-O2`, TSan e ASan+UBSan: **33 casos / 327 asserções em cada execução**
  (inclui os dois casos de download e os dois novos de outcomes). Mutação temporária trocando
  `DrawTranslating` ↔ `DrawNoPipeline` no classificador: **1/2 casos falhou, 2 CHECKs**.
  Outra mutação trocando as taxas de no-pipeline/configure no relatório: **1/2 casos falhou, 1 CHECK**.
  Controles antes/depois: **2 casos / 26 asserções**, saída 0. Ambas compilaram, saíram 42 por
  asserção normal do Catch2 e foram desfeitas; nenhum crash foi aceito como prova.
- **Pendente no Windows:** primeira compilação de `vk_rasterizer.cpp`, `vk_pipeline_cache.cpp` e
  `back_thread_stats.cpp`; log FE e Pokopia com `Work outcomes` e a soma acima; triagem com a
  estatística desligada para custo por draw. A nuvem valida a função pura e o formatador usados
  em produção, não a ligação com a gravação Vulkan nem o log real do emulador.

#### A2.3 Revisão independente de `6394ceb` (2026-11-07, árvore `d64760d`)

**Aceito por leitura, condicionado ao build e medição Windows.** Sem bloqueio de código encontrado
nesta entrega; ela pode ser validada separadamente de 7.7 bloqueado (inventário 7.7.3).

Conferidos PrepareDraw, DispatchCompute, os três pontos que marcam skip, `TakeDeferredDraw`,
Report/cópia/reset e o formato real. Os retornos, flags de falha e caminhos de execução existentes
foram preservados; recorded significa comandos gravados/enfileirados, não sucesso posterior da
GPU. O guard observa saída não classificada; causa já anotada não é contada de novo quando o
compute nativo lança. Um draw descartado por compilação não é reexecutado por esse mecanismo.
A janela é iniciada por MaybeReport antes de contar a tentativa; os contadores de desfecho são
copiados/zerados junto com draws. A linha antiga Back thread permanece idêntica. Testes puros
exercitam classificação/formatador reais, mas não a ligação de cada saída do rasterizador.

**Chave desligada não é custo zero.** `vk_rasterizer.cpp:345-358,762-775` acrescenta estado local,
guard e testes de Enabled; há verificação no anotador, no helper NoteWorkOutcome e na saída.
`Enabled()` consulta `extern const int mode` (`back_thread_stats.h:38-42`), fixo por processo:
sem getenv/mapa/alocação, timestamps ou incrementos novos no draw com mode=0. Otimizador pode fundir
checks e eliminar parte do estado; não foi inspecionado assembly MSVC nem medido custo no jogo.
A formulação literal de A2.1 “nada novo” não foi atingida; o limite observável é ausência de
contagem/formatação/stamps desligados e custo residual declarado, a medir. Isso não é bloqueio de
correção por si só; regressão medida acima do orçamento impede ativar/promover sem decisão.

**O build Windows precisa mostrar:** compilar `vk_rasterizer.cpp`, `vk_pipeline_cache.cpp` e
`back_thread_stats.cpp`; testes `[work-outcomes]` (2 casos/26 asserções). FE/Pokopia com stats ligados:
linha Work outcomes em mesma janela da Back thread; sete baldes de draws cobrem tentativas uma vez,
sem confundir skip/handler/rejeição com recorded, e cinco baldes de dispatch próprios. As taxas são
arredondadas individualmente: diferença de até ~4 draws/s na soma impressa é compatível com isso;
não exigir igualdade textual de taxas. Validar aquecimento/compilação e regime; todos os zeros num
jogo não provam os caminhos de rejeição. Emitir log real, configuração e commit.

A/B isolado pai `6394ceb^` versus A2.1 (mesmo 7.7 nos dois, só depois de corrigido, ou portar A2.1
isolado à base aprovada). Com stats ligados, medir µs/draw e workload/saúde equivalentes. Com stats
**desligados nos dois braços**, usar CSV de frames/pacing numa cena fixa e/ou profiler externo:
µs/draw derivado de BackStats não existe nessa execução. Ligar stats só no novo não mede o custo
desligado. O Pokopia limitado a 60 FPS pode esconder custo; usar FE e repetir alternando se a
triagem decidir o aceite. Não é necessário repetir jogo por um mero ajuste documental.

**Verificação nesta revisão:** FrameStats O2 **33 casos/327 asserções**, incluindo os dois casos
outcomes e os dois download, passa. Relato de TSan/ASan/mutações conferido no histórico do lote,
sem repetir as suítes gerais: não houve alteração posterior dos helpers nem suspeita nas contagens.
Sem compilação dos adaptadores Vulkan, MSVC, logs reais ou A/B. O build do usuário é a primeira
compilação desses arquivos nesta entrega. Aceite estático não conclui o marco de desempenho.

### A3 — Canais estacionados precisam de uma garantia de progresso/publicação (alta, hipótese de travamento)

**Verificado:** com canal nativo pendente e fila externa vazia, a frente chama `ResumePending`, publica o split,
dorme 1 ms e repete (`gpu_thread.cpp:47-55`). O ramo que chama `OnGpuThreadIdle` é o alternativo (`:56-61`). A
checagem de retomada drena e relê a palavra (`engines/puller.cpp:152-160`), mas não força uma nova fence. A tentativa
inicial do acquire havia chamado `ReleaseFences(true)` (`:229-233`); isso não cobre um produtor que só chega depois.

Um release `Payload` sem `IsAFence`, com `QueryOrdering` ligado, é guardado em `SyncOperation`
(`query_cache/query_cache.h:295-311`). `FenceManager::SyncOperation` só o põe em `uncommitted_operations`
(`fence_manager.h:73-75`); `SignalFence` move essa lista para publicação (`:118-133`). O fim de lista chama
`ReleaseFences(false)` (`gpu.cpp:203-206`), que não cria fence se não há sinal coalescido (`fence_manager.h:148-161`).
`QueryOrdering` pode ser ligado isoladamente em Fast (`accuracy_parts.h:20,23-33`).

**Sequência a reproduzir:** A estaciona; B chega depois e grava um payload ordenado que satisfaria A; B termina
sem uma fence posterior; não chegam mais comandos; o payload continua apenas na lista não commitada e A só
relê seu valor velho. Os callbacks/readbacks/fences efetivos do jogo podem impedir essa sequência; não foi
reproduzida aqui, nem foi determinado se Ocarina usa essa combinação. Isso é lacuna de prova de progresso para
uma combinação existente, não afirmação de deadlock no Fast padrão (payload sem ordenação pode ser imediato).

**Antes de mexer em batching, tirar drains ou liberar presets L4:** teste integrado do producer/publicador real,
sem mais entradas do guest, com split on/off, payload imediato/ordenado e fence antecipada/adiada. O requisito é
permitir progresso do produtor e publicação na espera, preservando a ordem; polling, timeout ou mais threads por
si só não criam a fence ausente. Não "consertar" seguindo com dependência falsa. Os testes de predicado e
`ResumeReadyNativeChannels` (`tests/video_core/native_semaphore.cpp`) não exercitam essa cadeia de publicação.
O acquire de syncpoint ainda só chama `ReleaseFences`, sem esperar a condição (`engines/puller.cpp:133-139`);
continua pendência distinta já documentada, não resolvida pelo scheduler de semáforos.

### A4 — Fronteiras de submissão e tempo do jogo ainda afetam semântica (alta para batching/Ocarina)

**Verificado, pendência conhecida ainda presente:** toda submissão chama `CounterReset` de oclusão
(`vk_scheduler.cpp:447-449`), e `ResetCounter` abandona a query e agenda zerar a acumulação
(`vk_query_cache.cpp:197-208`). Assim, variar `Flush`/`Finish` não está demonstrado como neutro para o resultado
que o guest observa. O T4.2 investiga uploads; não corrige esse contrato de query. O próprio `CloseCounter` já
existe (`:212-214`), mas trocar uma chamada sem revisar retomada/acumulação/limites não constitui correção completa.

Há ainda duas fontes reais de tempo: `GPU::GetTicks` usa `CoreTiming::GetGPUTicks` e o multiplicador de clock
(`gpu.cpp:248-250`; `core_timing.cpp:240-244`), enquanto `GetGpuTime` retorna tempo global em nanossegundos
(`nvhost_ctrl_gpu.cpp:421-424`). Queries podem amostrar `GetTicks` no callback de publicação
(`query_cache.h:283-301`). `FrameStats` mede conclusão do `Composite` na CPU; não altera essas respostas ao guest.
O consumidor de tempo que governa a resolução dinâmica de Ocarina continua não localizado por execução.

**Critério:** testar reset guest → draws → submissão intermediária → draws → report, com resultado independente
da partição e com query longa. Antes de atribuir ganho a batching ou de corrigir resolução dinâmica, identificar
qual fonte o jogo lê, unidade e momento da amostra; conferir workload/resolução efetivos no A/B. Não trocar ticks
do guest por FPS/FrameStats nem forçar resolução/tempo por nome de jogo. Esse requisito é localizado: não impede
uma otimização que preserve exatamente as fronteiras e os valores observados.

### A5 — Granularidade corrigida e diagnóstico não equivalem a coerência geral (alta para reduzir esperas)

**Verificado, pendências conhecidas:** a aplicação/pop continua escrevendo downloads no guest
(`buffer_cache.h:724-737`), e a leitura síncrona faz `Finish` seguido de leitura do staging sem `InvalidateStaging`
(`:2259-2275`). O pop também lê o mapeamento sem invalidar (`:720-728`). A invalidação nova em `BlkcmpEnv`
(`:2207`) só cobre o diagnóstico. Logo, 7.7 não foi resolvido para o caminho de produção. O inventário antigo que
diz que o `blkcmp` também não invalida precisa ser lido como histórico, não estado atual.

O1 é mitigação de grão; A (download antigo sobre escrita nova), M (aviso antes da conclusão da escrita), G
residual e H1/H2/H3 continuam itens separados. Não atribuir sua resolução ao T4.1/T4.2 nem a "0 elegíveis" no
diagnóstico. As estruturas `Transfer`/`Dependency`/`valid_until` do protótipo continuam em
`tools/gpu-contract-harness/contracts.h:68-131`; não são uma API integrada dos caches de produção.

**Antes de reduzir sincronização:** demonstrar a versão dos bytes no consumidor real, conclusão, invalidação
necessária e publicação, incluindo CPU write pendente e remapeamento. Um bitmap lock-free "nunca escrito pela
GPU" precisa cobrir todos os produtores relevantes e identidade de mapeamento, não só `MarkWrittenBuffer`.
Isso é gate para #413/leituras exatas; não é motivo para bloquear o kernel, L4 descritiva ou otimização local de
busca do pipeline. O item de integração de um consumidor real de `architecture-plan.md` 5.1 permanece necessário.

### A6 — Reuso de views/descritivos ainda não autoriza pular preparação nem persistir recursos (alta para heap/sets)

**Verificado:** o reuso de views valida canal, endereço/limite da tabela, geração e snapshot, ainda toca o LRU e
prepara aliases (`texture_cache.h:2653-2699`). `PrepareImage` atualiza conteúdo/aliases e marca modificação
(`:2580-2596`); até render targets sem mudança de binding são preparados (`:482-491`). O pipeline continua
fazendo bindings, barreira pós-upload, preparação de RT e feedback loop (`vk_graphics_pipeline.cpp:988-1035`).
Portanto "mesmo banco/TIC" não prova conteúdo pronto, nem que essas operações possam ser omitidas.

O descriptor buffer atual já tem geração e `TouchFrame` para o uso da GPU: a alocação espera o tick do frame
antes de reciclar (`vk_descriptor_buffer.cpp:82-108`), e o pipeline consulta a geração/toca o frame mesmo em
reuso (`vk_graphics_pipeline.cpp:1058-1071`). Esse mecanismo não deve ser substituído por `frame_tick`, pelo
snapshot de bytes ou pelo `LastUsageTick` de um buffer como se fossem o mesmo fato. A lacuna H2 do T4.2 já mostra
por que "último uso" local não é automaticamente uma versão completa de todas as escritas.

**Gate para sets persistentes/heap:** separar geração do objeto, versão/conteúdo, época de mapeamento e fence do
último consumidor; manter recursos antigos vivos e fazer copy-on-write quando necessário. Casos: draw A em voo,
slot/view/buffer substituído para B, alias escrito entre reusos, rescale, remap e layout/pipeline incompatível.
Medir qual backend a máquina efetivamente usa (descriptor buffer, push ou set): otimizar só sets pode não atingir
o gargalo da RTX. O plano já exige esses conceitos; falta o critério no consumidor real, não falta autorização
para implementar um heap global antes de medi-lo.

### A7 — L4 precisa respeitar fronteiras reais e o roteiro precisa de gates locais (média)

**Verificado:** `SessionHeldWriteGrain` guarda um `static const` na primeira chamada
(`core/gpu_dirty_memory_manager.h:114-116`); `SessionHeldWriteMerge` também é fixo por processo. `HighAccuracyPartsMask`
é estático, enquanto o nível High é consultado dinamicamente (`accuracy_parts.h:23-33`). `GpuSplit::MaybeStart`
checa o nível e pode parar/reiniciar (`gpu_split.cpp:69-104`); a devolução das macros já está implementada em
`Stop(false)` e nos dois `LeaveFront` (`:114-151`; `maxwell_3d.cpp:820-832`; `kepler_compute.cpp:379-391`).

Ler tudo "uma vez por partida" não preserva automaticamente essas duas fronteiras diferentes. Na L4, cada campo
precisa declarar quando pode mudar, quais donos o recebem e se exige reiniciar processo, partida ou fronteira
quiescente. Testar duas partidas no mesmo processo com configurações diferentes e a parada/retomada do split;
não atualizar só a linha de log. Usar o estado atual `grain-4` padrão, não o antigo `experimental-4` opt-in, ao
montar a identidade efetiva (o histórico de T4 descreve ambos os estados). A lista de referências a estudar
inclui a devolução de macros (#438); comparar com a implementação já presente antes de portar de novo.

**Furo de roteiro:** `future-optimizations-plan.md` 7 manda concluir "a correção dos contratos de coerência atuais"
antes dos protótipos, sem limite explícito. A/M, 7.7, syncpoint, remap e apresentação abertos tornam isso uma
dependência indefinida, enquanto `architecture-plan.md` 5.1 permite extensão e correções localizadas sem resolver
tudo. Substituir essa leitura global pelos gates da tabela abaixo. Não afirmar que uma dependência foi satisfeita
apenas porque os testes do modelo passaram; eles não instanciam o `DmaPusher`, os caches e o driver reais.

## Ordem recomendada e critérios locais

| Trabalho | Pode progredir com o estado atual? | Gate antes de aceitar/ativar |
| --- | --- | --- |
| Desenho/implementação isolada do kernel `WaitIfEqual64` | Sim, item de contrato próprio | A1, testes de ABI/espera e validação de boot; sem ports de shader em bloco |
| Busca de pipeline uma vez, evitar operações sobre intervalos vazios | Sim, se o diff não mudar ordem/efeitos | Equivalência dos caminhos, saúde/workload do A/B (A2); medir o ganho local |
| L4 mínima, preservando comportamento | Sim, sem anunciar garantias inexistentes | A3/A7: combinações suportadas e fronteiras reais; valor efetivo consumido pelo código |
| Batching, menos submits/Finish, buffer de índices sem espera | Desenho e ensaio isolado | Progresso/publicação e queries (A3/A4), lifetime e H1/H2/H3 relevantes; A/B saudável |
| Consulta de sujeira sem lock, fetch exato, reduzir drains | Desenho condicionado | Dono/resultado publicado, produtores/remap e versão real (A3/A5); não ler cache da frente após espera parcial |
| Sets persistentes, heap bindless | Medição e protótipo limitado | A6 por backend, geração/lifetime/aliases e workload estável; não precisa resolver todo kernel |
| Mais uma thread entre engine/rasterizador | Primeiro pacote na mesma thread, como já prevê o plano | Snapshot de registradores **e** memória por draw/dispatch; A2/A3/A5/A6 e ownership do `Composite` |

Os problemas conhecidos mantêm seus itens próprios: o T4.2 não deve absorver este levantamento. Não ampliar o
marco atual do `main` para toda a tabela. Esta auditoria documental não libera o `main` nem altera padrões.
(Na data da auditoria o `main` esperava o T4.2; os marcos do T4.2 e do T4.3 venceram depois, no mesmo dia.)

## Validação e limites

Leitura de código e comparação com `architecture-plan.md` 2/3/5.1/9/12, `gpu-contract-inventory.md` 2/7,
`future-optimizations-plan.md` 1/5/7/9 e a revisão do T4.2. Foi consultada só a parte de arbitragem do diff externo
referenciado em A1. Nenhum teste de runtime novo: não há correção implementada para verificar nesta entrega.
A1/A2 e os mecanismos citados são verificáveis por leitura; os travamentos/efeitos em Ocarina permanecem hipóteses
até os casos integrados e a execução do jogo. `git diff --check` é a checagem documental, não prova dos contratos.
