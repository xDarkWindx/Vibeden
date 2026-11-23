# Rodada de velocidade (branch `refactor-lowering`)

Doc do item desta linha: o que entra, na ordem, com o desenho, o relato e a medida de cada um. A ordem geral do
desempenho está em `plan.md` 1; aqui mora o que esta linha fez. A branch foi integrada ao `dev` em 2026-11-14.
**No registro `history/speed-round-record.md` desde 2026-11-23:** V1 inteiro (retirado), a integração (I), a primeira
rodada do Windows (W.1), as leituras substituídas pelo parecer R.1 (V2.1.2, V3.3, V7.5, V8.5, V10.8, V10.9) e as
medidas já resumidas em `findings.md` (V4.1, V4.2, V10.1, V10.6); também o roteiro e a segunda rodada do Windows (W, W.2) e
os relatos V2.1.1, V3.2, V4.4, V7.4 e V8.4. Os aceites de produto que a W.2 pedia (quiet, memo, cache de shaders) não têm
linha em `windows-pending.md`: o `dev` roda com eles desde 2026-11-14.

| # | Item | Estado | Onde |
| --- | --- | --- | --- |
| V1 | **acquire nativo sem a espera forçada de fence** (política `native_acquire_fences=force|idle`) | `retirado` como ganho: `idle` quebra a imagem do Ocarina (o brilho varia); o padrão voltou a `force` (V1.5) | registro, V1 |
| V2 | caminho de apagar imagem | V2.1 `aprovado`; V2.2 `aberto` | R.1; V2.1 |
| V3 | submit vazio, TickWork, staging e cache Vulkan | `aprovado`; EXP56 fora | R.1; V3.1 |
| V4 | medida de shaders e engasgo | `aprovado`; não é ganho de desempenho por si só | R.1; V4.3 |
| V5 | fixar a frente e a trás cada uma num núcleo físico inteiro (`bcb57076`, `e9a04cc5`; só Windows) | `aberto`; ler o diff antes | V2 |
| V6 | acquire conferido sem dreno (C-3 do mapa; pré-desenho em `ocarina-walk-design.md` 40) | `aberto` (V8.2, terceiro da ordem) | V8.2 |
| V8 | memo do tamanho contíguo, V8.3 | `aprovado` | R.1; V8.3 |
| V9 | acquire com quiet | `aprovado`; o padrão passou a `quiet` no `dev` (`plan.md` 4) | R.1; V9.2 |
| V10 | medidas do draw e gates das sondas | V10.3 (6 itens) e V10.7 `aprovado`; item 7 e draw persistente ainda sem código/desenho aprovado | R.1; V10.10 |
| V7 | duas revisões e compactação do cache | passo 1 `aprovado`; gates de produto em W.2; passo 2 `aberto` | R.1; V7.4 |
| — | grandes, com ganho medido lá, para depois do primeiro pacote: leitura de DMA de macro sem dreno (`526b9f24`, 46,5 → 52,3 FPS), read-back assíncrono (`f00e2692`), dispatches dimensionados pela GPU (`3606d26f`), alvo substituído que morre cedo e pool de imagens (`8921f9ba`, `4f68b8a0`), leituras do jogo sem os mutexes dos caches (`a34e72fe`) | `aberto` | V2 |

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


## V3. Pequenos e locais

### V3.1 Desenho curto do lote (planejador, 2026-11-14; portes próprios, cada um em commits próprios; fatos de `history/speed-survey-2026-11-14.md` 1, 5, 9 e 16.7, que é relato: o codador confere no diff da referência e no nosso código antes de escrever)

Quatro itens independentes. Um que se mostrar errado ou maior que o dito sai do lote sem prender os outros (o codador
para nele, reporta e segue nos demais).

1. **Sem submit vazio** (`c338269b`, padrão lá desde `0d9dc6e3`). Hoje um fence com draws pendentes dá dois submits:
   `InnerFence::Queue` faz `scheduler.Flush()` e em seguida `SignalFence` chama `rasterizer.FlushCommands()`, que só
   retorna cedo com `draw_counter == 0`. O scheduler passa a contar o que foi gravado desde o último submit
   (`Record` e as outras formas de gravar; `Flush` e `Finish` igualam os contadores) e `RasterizerVulkan::FlushCommands`
   retorna quando nada foi gravado. **Sem política:** um command buffer vazio submetido não tem efeito que se observe;
   se o codador achar quem dependa do tick ou do fence desse submit vazio, para e reporta. Estatística: flushes pulados
   por segundo, na linha `Vulkan worker`. Os 601 submits/s de hoje dizem que o ganho é menor que o citado lá.
2. **`GPU::TickWork` sem tomar o mutex quando não há pedido** (`bc83af56`, bit 2): um atômico posto em
   `RequestSyncOperation` e limpo sob o lock quando a fila esvazia; `TickWork`, chamado por draw, clear e dispatch,
   retorna antes do mutex. O registro do dono do `Composite` (`composite_owner.RecordOwner()`) continua antes do
   retorno. **Contrato entre threads** (quem pede e a trás): a ordem tem de ser a que o mutex já permitia (um pedido
   que chega durante o teste é visto no `TickWork` seguinte, como hoje quando chega logo depois do unlock); o codador
   escreve o argumento no comentário e no relato, e para se achar um pedido que possa ficar sem ser atendido.
3. **Buffers de staging de upload ociosos mantidos** (`7d75f913`, bit 1): `StagingBufferPool::ReleaseLevel` mantém dois
   buffers ociosos por nível, até 32 MiB cada, em vez de liberar tudo a cada varredura de 64 quadros. Custo dito: até
   128 MiB de staging parado. O `upload-staging-harness` extrai a lógica real desse pool: os casos entram lá.
4. **Sem `VkPipelineCache` próprio nos drivers que já guardam o deles** (`70b39fe1`; lá: memória privada −373 MiB,
   quadros acima de 100 ms 30 → 21, pior quadro 141 → 94 ms, pipelines construídos tão rápido quanto). Muda o que é
   lido e gravado em disco, então vai atrás de política L4: `vk_pipeline_cache=driver|app`, padrão `driver` nos drivers
   proprietários da NVIDIA e da AMD (o critério exato é o do commit da referência, lido no diff) e `app` nos outros;
   `app` reproduz o código de hoje em todo driver. O log diz o valor efetivo e o motivo. O cache de shaders em disco
   do emulador (os programas e as chaves) **não** muda: só o blob do driver.

**Para todos:** `msvc-check` sobre a entrega com 0 achados e todo arquivo conferido; testes do que for puro, com mutação
dita; estatísticas só com `BackStats::Enabled()`, acrescentadas sem mudar texto existente; `code_index`. Nada de
`getenv`. **Windows:** os contadores novos; para o item 4, tempo de carga e quadros acima de 100 ms com `driver` e com
`EDEN_POLICY=vk_pipeline_cache=app`, na segunda partida de cada (a primeira repovoa o cache do driver).

**Fora deste lote, com desenho próprio depois:** o alvo de profundidade do próprio clear maior que os alvos de cor
(`f93124a6`, EXP56; é o passo 3b de `gpu-contract-inventory.md` 7.10.19, contrato de 7.10); a vida da imagem apagada
(`75385e99`, `446c34aa`, V2.2).


## V4. Engasgo: o que para a thread de trás (medida antes de mexer)

### V4.3 Desenho curto da medida (planejador, 2026-11-14; classe localizada: só estatística, log e ferramenta; nenhum comportamento muda)

Objetivo: depois de **uma** partida fria do Ocarina com `EDEN_BACK_THREAD_STATS=1`, a ferramenta diz, para cada quadro
acima de 100 ms do trecho jogado, o que a trás e o Vulkan worker estavam fazendo, e diz quanto durou a carga.

1. **Carga** (`LoadDiskResources`; uma linha `[Shaders] load:` sempre, é uma por partida): registros lidos, pipelines
   gráficos e de compute construídos, pulados por tradução antiga (`IsStale`), pulados por recurso do dispositivo,
   com falha, segundos, threads. Em `VideoCommon::LoadPipelines`, a linha de cache apagado passa a dizer a versão
   lida e a esperada (texto novo, a linha antiga continua). Corrigir o `{}` que falta em `Loaded Vulkan driver
   pipeline cache`.
2. **Em jogo, por construção** (com `BackStats::Enabled()`): relógio por etapa em `CreateGraphicsPipeline` e
   `CreateComputePipeline` (ambiente e lowering nativo, tradução, SPIR-V, módulo) e nos lambdas do driver
   (`vkCreateGraphicsPipelines`, `vkCreateComputePipelines`); somas e máximo em atômicos de `BackStats::shared`
   (os workers escrevem só atômicos). **Espera no Vulkan worker:** ao redor do `build_condvar.wait` gráfico e da
   espera por `is_built` de compute, só quando a espera acontece: contagem, soma e máximo.
3. **Linha por construção lenta** (com as estatísticas ligadas): toda construção ou espera acima de 50 ms sai numa
   linha `[Shaders] slow:` com o tipo (gráfico síncrono, gráfico em worker, compute, espera do worker), os hashes dos
   programas, o total e as etapas, e a thread; no máximo 200 por partida, e a contagem das que passaram do limite na
   linha periódica. É a linha que a ferramenta cruza com o CSV.
4. **Linha periódica** no `Report` de `back_thread_stats.cpp` (acrescentada, sem mudar texto existente): `Shader
   builds:` com contagens e ms por etapa de gráfico síncrono, gráfico em worker e compute, tempo de driver, esperas do
   Vulkan worker (contagem, ms, máximo), construções lentas.
5. **D2 do FrameStats:** `WorkKind` ganha "pipeline de compute construído" (tempo na trás), com os casos do
   `frame-stats-harness` e as mutações de `work-mutants.sh`.
6. **Orçamento de memória de vídeo:** `Device` devolve, na mesma consulta de `GetDeviceMemoryUsage`, a soma de
   `heapBudget`; o item (7) da linha `View resolution (P8)` ganha, no fim, o orçamento do último quadro (texto
   acrescentado). Só com as estatísticas.
7. **Ferramenta** (`tools/perf-report/perf_report.py`, com casos em `test_perf_report.py`): no `--summary`, um bloco
   `shaders`: partida fria ou quente (cache apagado; registros lidos), a linha de carga, somas do trecho, e **a
   atribuição**: dos quadros acima de 100 ms do trecho, quantos contêm uma linha `[Shaders] slow:` (pelo tempo do log
   contra o CSV, com o deslocamento que a linha `[FrameStats] ligado` dá), separados por tipo, e quantos ficam sem
   explicação. Log sem as linhas novas: "not in this log", nunca zero.

**O que não muda:** quando e onde cada pipeline é construído, o que é pulado, o formato e a versão do cache. Sem
`getenv`, sem política (não há escolha de comportamento). **Custo com tudo desligado:** as leituras de
`BackStats::Enabled()` nos caminhos de construção (não são caminho por draw) e a linha de carga.

**Testes:** o que for puro vai para cabeçalho próprio com casos (formatação das linhas, o acumulador de etapas e
máximos; o `WorkKind` novo no harness do FrameStats); a ferramenta com casos que caem sem o código (linhas sintéticas:
fria, quente, quadro explicado, quadro sem explicação, log antigo). `msvc-check` com todo arquivo conferido.
**Windows:** uma partida fria (pasta do cache de shaders renomeada) e uma quente do Ocarina; o que precisa aparecer
está em W.

**Fila que esta medida decide (não entra agora):** (a) **o cache em disco sobreviver a uma mudança de tradução**
(guardar o programa antes do lowering, ou refazer o lowering na carga em vez de apagar o arquivo; a referência faz:
"programs of another build lowered again"); (b) compute fora da trás ou pré-construído na carga; (c) o teto do coletor
como sugestão por comportamento.

### V4.5 Leitura do planejador sobre a entrega e correção das contas de V4.1 e V4.2 (2026-11-14)

**Correção, erro meu.** As contas de V4.1 e do primeiro parágrafo de V4.2 cruzaram o CSV de quadros com o log somando
o tempo da linha `[FrameStats] ligado`. O `t_ms` do CSV conta a partir do **primeiro present** da sessão
(`frame_stats.h`, `origin_`; verificado pelo codador e pela ferramenta, que alinha o CSV pelas janelas: 12,036 s na
`212152`, 30,222 s na `073647`). O deslocamento era de 7,7 s numa e de 25,8 s na outra. Caíram, e estão marcados como
retirados nos lugares: o jogo entregando várias imagens dentro de um quadro longo (é sempre uma); as paradas "sem
nenhuma imagem criada" entre 185 e 193 s; "nenhum quadro acima de 100 ms" na partida quente (é 1 em 48 s depois da
entrada na cena, e 11 na entrada). **O que se mantém:** a cauda acima de 100 ms é mais de dez vezes maior na partida
fria; os quadros acima de 40 ms são o nível médio; o log de hoje não diz o que ocupa a maior parte dos quadros longos.
**Regra que fica para esta linha:** cruzamento de CSV com log se faz com a origem que o `perf_report.py` imprime
(`CSV t=0 (first present) at … s`), nunca à mão.

**Entrega do V4.3 (`b1456cd2..3ee5b043`), conferido por mim (diff dos arquivos que a nuvem não compila lido):**
- **As duas esperas do Vulkan worker** (`vk_graphics_pipeline.cpp`, `vk_compute_pipeline.cpp`): mesmo mutex, mesmo
  predicado, mesma `wait`; o relógio só é lido quando `is_built` ainda é falso sob o lock, e a nota sai depois de
  soltar o lock. Nada muda na ordem.
- **`CreateGraphicsPipeline` e `CreateComputePipeline`:** o retorno cedo virou um `if` em volta da serialização, com o
  mesmo efeito (serializa só com pipeline e com arquivo); os relógios de etapa são escopos em volta do código que já
  existia. O contexto da medida é uma variável `thread_local` com pilha (construtor guarda o anterior, destrutor
  restaura), então uma exceção no meio não deixa ponteiro pendurado.
- **Carga:** os contadores novos são lidos sob o `state.mutex` que os workers já usavam; a linha sai uma vez.
- **Orçamento:** a mesma consulta de `GetDeviceMemoryUsage`, com um ponteiro opcional; o valor devolvido é o mesmo.
- **Rodado por mim:** `msvc-check` sobre `62c87fb2` (14 arquivos, 14 conferidos, 0 achados); `code_index --check`
  (0 problemas); `test_perf_report.py` (34 casos); a ferramenta nas duas partidas guardadas (`212152`: `cold`, e
  "not in this log" nas três linhas novas; `073647`: `warm: 1458 records read`). Os harnesses e as mutações do codador
  não foram repetidos.
- **Decisões locais aceitas:** o evento `new-program` (o lowering nativo roda no primeiro encontro do programa, fora da
  construção do pipeline); o driver do gráfico síncrono e do compute como eventos próprios; relógio em `steady_clock`.
- **Ponto para o revisor:** a linha `[Shaders] slow:` sai de workers e do Vulkan worker; o logger não tem mutex
  próprio (cada linha é um `fwrite`), como já era para as outras linhas de worker.

## V7. O cache de shaders em disco sobrevive a uma mudança de tradução

### V7.1 Problema e fatos (planejador, 2026-11-14; levantamento de subagente de leitura da mesma data, conferido por mim nos pontos citados)

- **Problema medido:** V4.2. A partida fria tem mais de dez vezes a cauda acima de 100 ms da quente, e toda subida de
  `TRANSLATION_REVISION` apaga o `vulkan.bin` inteiro (`VideoCommon::LoadPipelines`, por `CACHE_VERSION = base +
  TRANSLATION_REVISION`).
- **O que um registro guarda (verificado, `GenericEnvironment::Serialize`):** o `code` **depois do lowering nativo**, as
  respostas às leituras que a tradução fez (`cbuf_values`, `texture_types`, `texture_pixel_formats`,
  `storage_pointer_types`, `cbuf_replacements`), o `sph`, tamanhos, e a chave do pipeline. **Não guarda IR nem
  SPIR-V:** a carga (`PipelineCache::LoadDiskResources`) traduz, emite e constrói cada pipeline de novo com o código do
  build que lê.
- **Consequência (verificado):** uma mudança que só altera o que se calcula **a partir** do registro (passes de IR,
  backend SPIR-V) já chega a todo pipeline na carga, sem apagar nada. Das sete revisões do histórico de
  `translation_revision.h`, três são do lowering (1, 2, 4) e quatro são de passes de IR (3, 5, 6, 7), além da base 39
  do Vulkan: mais da metade das partidas frias dos últimos dias não precisava ser fria.
- **O que realmente invalida um registro:** (1) o lowering mudar a saída: o `code` guardado e o hash do programa, que
  é calculado sobre ele (`GenericEnvironment::Analyze`), deixam de ser os do build; (2) o formato do registro mudar;
  (3) o **ambiente vivo** passar a responder diferente a uma pergunta gravada (a resposta velha fica no registro).
- **O que acontece quando a tradução nova faz uma pergunta que o registro não tem (verificado):** o
  `FileEnvironment` lança `Shader::LogicError("Uncached read …")`, `CreateGraphicsPipeline` loga e devolve nulo, e a
  carga conta o registro como falha (`[Shaders] load:`, V4). O pipeline é construído quando o jogo o usa e gravado de
  novo, no fim do arquivo.
- **Defeito que isso expõe (verificado, `load_graphics`):** chave gráfica repetida fica com o **primeiro** registro
  (`state.graphics_keys.insert`). O registro velho que falha continua na frente do novo que funciona: o pipeline seria
  construído em jogo e regravado **a cada partida**, e o arquivo cresceria sem fim. Em compute não há esse conjunto: os
  dois são construídos e fica o primeiro que deu certo.
- **A referência** (Lichii, `shader_cache_v2/`): guarda o programa **original** por registro, com um carimbo do
  lowering; na carga, registro de outro lowering é baixado de novo em paralelo e os registros de pipeline são movidos
  para o hash novo. É o passo seguinte (V7.3), não este: pede função de lowering pura (o nosso lê políticas de sessão e
  memória do jogo no mesmo trecho), formato novo e regravação de chaves.

### V7.2 Desenho curto do passo 1: duas revisões e compactação (planejador, 2026-11-14; classe **contrato**: muda a regra de invalidação de R1, `architecture-plan.md` 12.6.1; fica nesta branch até o revisor ver)

1. **Duas revisões em `shader_recompiler/translation_revision.h`:**
   - `RECORD_REVISION`: o que um registro **significa**. Sobe quando muda a saída do lowering nativo, o formato do
     registro, ou a forma como um ambiente vivo responde a uma leitura gravada. **É a única que entra no
     `CACHE_VERSION`** (`base + RECORD_REVISION`), nos dois backends.
   - `TRANSLATION_REVISION`: o que se calcula a partir do registro. Continua a subir a cada mudança de saída da
     tradução (a disciplina da impressão digital não muda), **mas deixa de apagar o cache**.
   - Valores de partida escolhidos para o `CACHE_VERSION` de hoje não mudar (Vulkan 46, OpenGL 24): os caches
     existentes continuam válidos. **Na dúvida sobre qual subir, sobe `RECORD_REVISION`** (o comentário diz).
2. **A impressão digital acusa a revisão certa** (`tools/native-shader-harness/fingerprint.*`): uma coluna nova por
   programa com o hash do código depois do lowering (o `unique_hash` do ambiente, se o caso capturado o tiver; senão
   o que o codador achar equivalente e disser). `check`: hash do lowering mudou sem `RECORD_REVISION` subir é falha;
   módulo ou relatório mudou sem `TRANSLATION_REVISION` subir continua falha. Formato do arquivo sobe para 2; o
   arquivo é regenerado no mesmo commit, e o digest dos módulos tem de continuar `1c938d85` (nada da tradução muda).
   Casos em `test_fingerprint.py` para as duas falhas e para as duas subidas aceitas.
3. **Compactação na carga** (`VideoCommon::LoadPipelines` e `LoadDiskResources`): a leitura passa a dizer a faixa de
   bytes de cada registro; a carga guarda o desfecho por registro. Ao fim, se a carga **não foi interrompida** e há
   registro que **falhou**, que está **velho pelo salt** ou que é **chave repetida**, o arquivo é reescrito sem eles
   (cabeçalho mais as faixas mantidas, num arquivo temporário trocado pelo original), antes de o jogo começar a
   gravar. De uma chave gráfica repetida fica o **último** registro que não falhou; o que foi pulado por recurso do
   dispositivo **fica** (vale em outra configuração). A linha `[Shaders] load:` ganha, no fim, quantos registros
   saíram e o tamanho antes e depois; falha na troca do arquivo é linha de erro e o arquivo antigo fica.
   **Thread:** tudo na thread da carga, depois de `workers.WaitForRequests`, onde nada grava no arquivo. Se o codador
   achar quem possa gravar nesse intervalo, para e reporta.
4. **Chave gráfica repetida na mesma carga:** para o registro novo não esperar a partida seguinte, quando um registro
   gráfico falha a chave sai do conjunto de vistas **se** a falha acontecer antes de a leitura passar pelo repetido;
   o caso geral fica com a compactação (o codador escolhe a forma mais simples que não crie corrida: o conjunto é da
   thread de leitura, os workers só marcam o desfecho sob o `state.mutex`).
5. **Regras e docs no mesmo lote:** o comentário de `translation_revision.h`; `AGENTS.md` 6 (linha da impressão
   digital) e 11 (a armadilha do cache: qual revisão sobe quando); `docs/dumps/README.md` se citar a regra;
   `tools/dumps/pipeline_cache.py` só se o formato do registro mudar (não muda).

**O que não muda:** o formato do registro, o que é gravado, a chave, a tradução (digest igual), o momento em que os
pipelines são construídos na carga. **O que muda de comportamento:** uma subida de `TRANSLATION_REVISION` não apaga
mais o cache; o arquivo é reescrito quando tem lixo.

**Risco declarado, e o que o segura:** classificar errado uma mudança (subir `TRANSLATION_REVISION` quando o registro
mudou de sentido) faz uma rodada usar registros velhos, que é o defeito de S15.73. Seguram: a coluna do lowering na
impressão digital (pega toda mudança de saída do lowering no corpus); a regra "na dúvida, `RECORD_REVISION`"; a linha
`[Shaders] load:`, que diz quantos pipelines vieram do arquivo; e, para uma rodada que valida correção de tradução, o
roteiro continua podendo pedir a pasta do cache renomeada. O que **não** tem trava automática: a mudança de resposta
do ambiente vivo (item 3 de V7.1).

**Testes:** o plano de compactação num cabeçalho puro (desfechos → faixas mantidas; último que não falhou; pulado por
dispositivo fica; interrompida não compacta), com mutações; ida e volta em disco (gravar registros com
`SerializePipeline`, ler com `LoadPipelines`, compactar, reler) no harness que já compila `shader_environment.cpp`
(o caso de ida e volta de compute de `src/tests/video_core/native_shader.cpp` roda em algum: achar e ampliar);
`test_fingerprint.py`; `fingerprint.sh check` OK com o arquivo novo; `msvc-check`. **Windows:** depois do build, a
primeira partida do Ocarina **não** apaga o cache (`[Shaders] load:` com os registros construídos); o arquivo não
cresce entre duas partidas iguais.

### V7.3 Passo 2, na fila (não entra agora)

Sobreviver também à mudança do **lowering**: guardar no registro o programa original e o que o lowering usa
(instruções capturadas com a cauda do BRX, guardas de trap verificadas, endereço, cabeçalho, as políticas que ele lê),
extrair o lowering como função pura, e refazê-lo na carga com a regravação das chaves, como a referência. Decide-se
depois de a medida do V4 dizer quanto da cauda fria sobra com o passo 1.

## V8. Onde o tempo está na sacada: perfil de CPU do `dev` e o que ele ordena

### V8.2 O que a leitura dos planos antigos muda (planejador, 2026-11-14, a pedido do usuário; `perf-ledger.md` Mapa M.1 a M.2.1, 8.3 a 8.5 e 9.1, `ocarina-walk-design.md` 37 e 40, `gpu-contract-inventory.md` 7.9.37, lidos no `dev` `9fb5ec86`)

**A fila que eu tinha escrito aqui repetia, pior, o que o mapa do `perf-ledger.md` já tem. Retirada; o que vale:**

| O que eu tinha posto | O que os docs já diziam | Fica |
| --- | --- | --- |
| "macro lendo memória sem dreno: o maior ganho provável" | `perf-ledger.md` seção 2, item 2 (medido): dos ~21 ms de frente esperando a trás, só ~2,5 ms são paralelismo perdido; o resto é a trás trabalhando. "Tirar todos os drenos renderia no máximo esses 2,5 ms." A referência reverteu o próprio estreitamento (`274ce2d1`, sem ganho) | **retirado** |
| "filtrar escrita de registrador repetida" | 9.1: o `FrontWrite` já descarta a escrita que repete o valor; o volume que sobra é o do laço de instância (C-2, entregue no `dev`, `front_instance_loop`) e as escritas de macro em bloco (P-4) | **retirado**; é C-2 e P-4 do mapa |
| "o laço do anel custa 13,6%" | 8.3: é giro de espera | **retirado** |
| "relógio do jogo mais barato" | 9.1: olhado, não é candidato | **retirado** |
| "acquire já satisfeito não drena" (V6) | é o C-3 do mapa, com pré-desenho em `ocarina-walk-design.md` 40; teto dentro dos ~2,5 ms | fica, pelo pré-desenho de lá |
| "memo do tamanho contíguo" (V8.3) | é o E1 de 8.4 e o P5 de 7.9.37 ("fica para depois da rodada"; a referência usa cache por thread de 1.024 entradas, também invalidado por qualquer mapeamento) | fica; a medida de hoje é a rodada que P5 esperava: 0,04 caminhada por draw e ~8% da trás |

**O V1 já estava respondido antes de eu desenhá-lo.** `ocarina-walk-design.md` 37 (D5 no Windows, 2026-11-12): as
esperas forçadas pendentes entregam ~41 MB/s de download de buffer; "só as quietas (~28%) são o caso seguro de C-1".
O V1 pulou todas. **Retirado também** o que escrevi em V1.5, que a variante só das quietas "não vale" (dito sem
medida). Ela é o C-1 do mapa: na sacada as quietas são 43 a 45 de ~155 esperas por segundo, e a espera de fence soma
~7 ms por quadro; se uma quieta custa o que custa uma pendente, o teto é ~2 ms por quadro (**hipótese**; o D5 não
separa o tempo por tipo).

**O que eu faço nesta branch, em ordem (cada um pequeno, cada um ligável por variável ou só estatística):**
1. **`native_acquire_fences=quiet`:** a espera forçada é pulada só quando não há nada pendente para entregar (a
   classificação do D5, `fence_wait_stats.h`), mais o tempo por tipo de espera na linha D5. Padrão continua `force`.
2. **V8.3** (o memo do tamanho contíguo), com a estatística que separa as causas; antes do codador, somar ao desenho
   a ideia barata de 8.4 (saltar pela continuidade de página grande) como primeiro commit.
3. **C-3**, pelo pré-desenho de `ocarina-walk-design.md` 40.

**O que não é desta branch:** a ordem geral (mora no mapa, que é de quem cuida do `dev`); a medida de C-2, CQ2, CQ4 e
CQ5, que entraram no `dev` e têm nas partidas de hoje (`105948`, `112545`) os primeiros números de Windows; P-4; o
alvo recriado no clear (D1/P-2 do mapa). As partidas e o perfil estão em `docs/logs/2026-11-14-speed-cf460d1/` desta
branch, para quem cuida do `dev` ler.

**Regra que fica para esta linha:** antes de desenhar um item de desempenho, ler a linha dele no mapa do
`perf-ledger.md` e a seção que ela aponta. Dois erros de hoje (V1 e a fila acima) eram evitáveis assim.

### V8.3 Item 1: o memo do tamanho contíguo sobrevive a um mapeamento que não o toca (planejador, 2026-11-14; desenho curto, classe **contrato**: threads de serviço escrevem a tabela, a trás lê)

**Problema (verificado no código, `memory_manager.cpp` e `.h`; medido na partida `112545`).**
- O memo existe: `MemoryManager::DeviceContiguousSize` guarda 32 trechos (`contiguous_runs`) e só anda a tabela
  (`WalkContiguousRun`) quando nenhum serve. Um trecho só vale enquanto `mapping_generation` não muda, e ela muda em
  **todo** `Map`, `MapSparse` e `Unmap` do espaço de endereços (`map_generation.h`), toque ou não o trecho.
- O log dá 0,04 caminhada por draw (~1.700 por segundo, ~92 por quadro); cada uma anda até o dobro do pedido (até
  16 MiB, 4.096 passos em páginas de 4 KiB, cada passo com duas ou três consultas à tabela). O perfil dá ~8% da thread
  de trás nisso. **Hipótese da causa:** o jogo mapeia ou desmapeia algumas vezes por quadro e cada mudança invalida os
  32 trechos; a alternativa é despejo (32 entradas em rodízio). O log de hoje não separa as duas.

**Mecanismo.** A validade do trecho deixa de ser a geração global e passa a ser por faixa, com protocolo próprio sob o
`contiguous_mutex` que já existe. Num cabeçalho puro novo (`video_core/contiguous_run_cache.h`), usado por
`MemoryManager`:
1. **Quem muda a tabela** (`Map`, `MapSparse`, `Unmap`, dentro do `ChangeScope` que já abrem): antes da primeira
   escrita, sob o mutex, invalida os trechos que **tocam** a faixa mudada e marca "mudança em curso" (contador e uma
   época que só cresce); depois da última escrita, sob o mutex, invalida de novo os que tocam e desmarca. **Tocar** é
   sobrepor ou encostar: a faixa mudada é alargada para fora até os limites de página grande (uma mudança dentro de uma
   página grande muda a entrada dela) e comparada como intervalo fechado com o trecho (um mapeamento que começa onde um
   trecho `complete` terminou pode alongá-lo).
2. **Quem lê** (`DeviceContiguousSize`): sob o mutex, um trecho guardado e não invalidado serve, sem olhar a geração.
   Na falta, lê a época, solta o mutex, anda a tabela, retoma o mutex e **só guarda** se não há mudança em curso e a
   época é a mesma; o valor da caminhada é devolvido de qualquer forma, como hoje.
3. **Por que não há acerto velho:** um trecho que a mudança toca é invalidado sob o mutex antes de qualquer escrita
   dela; um acerto anterior a isso vê a tabela de antes. Um trecho calculado durante uma mudança não é guardado. A
   geração global continua existindo para os outros memos (binding, uniformes), sem mudança.
4. **Tabela:** 32 → 128 trechos, com despejo em rodízio como hoje (a busca é linear sob o mutex: ~16 mil chamadas por
   segundo).
5. **Estatística** (com as estatísticas ligadas, acrescentada no fim do trecho `binding memos (7.9.37)` da linha
   `Native storage bindings`): caminhadas por draw (já existe), trechos invalidados por mudança de mapeamento por
   segundo, mudanças por segundo, despejos de trecho válido por segundo, caminhadas não guardadas por mudança em curso.

**O que não muda:** o valor devolvido para uma tabela parada; `WalkContiguousRun`; a geração e os memos que a usam;
`Map`/`Unmap` fora das duas chamadas novas. **Thread e dono:** o cache é do `MemoryManager`; escritores são as threads
de serviço que já seguram o `command_map_mutex` (quando existe) e o `ChangeScope`; a ordem dos locks é
`command_map_mutex` → `contiguous_mutex`, e o leitor nunca pega o primeiro com o segundo na mão (o codador confere e
para se achar o contrário). A corrida herdada de 7.9-D22 (entradas da tabela escritas sem atômico) fica como está.

**Aproveitar a obra (`AGENTS.md` 4):** passo maior da caminhada quando a página grande é contínua
(`SetBigPageContinuous`): **fica para depois**, decide-se com a estatística nova (se as caminhadas caírem para perto de
zero, não vale). Caminhar só o pedido em vez do dobro: **não entra**, sem medida do que o dobro economiza.

**Testes:** o cabeçalho puro num harness com TSan (o `frame-stats-harness` já roda TSan; o codador diz qual
reaproveitou): acerto, falta, invalidação por sobreposição, por encosto nas duas pontas, alargamento à página grande,
trecho distante sobrevive, caminhada durante mudança não é guardada, duas mudanças sobrepostas no tempo, despejo; um
caso com threads (um escritor de faixas, leitores) contra um oráculo simples; mutações (não invalidar o encosto, não
alargar, guardar durante a mudança, invalidar tudo). A fiação em `memory_manager.cpp` não compila na nuvem: leitura e
`msvc-check`. **Windows:** a mesma sacada; caminhadas por draw e a estatística nova no log; µs por draw da trás contra
os 16,9 de hoje. **O que derrubaria:** caminhadas iguais depois da mudança (a causa seria outra: a estatística diz
qual).

## V9. A espera forçada do acquire só quando há o que entregar (C-1 do mapa, a parte segura)

### V9.1 Desenho curto (planejador, 2026-11-14; classe **contrato**: semântica do acquire e leitura do estado dos fences pela frente; modo novo de política, padrão inalterado)

**Problema (medido).** No acquire nativo ainda não satisfeito depois do dreno, a frente chama `ReleaseFences(true)`
(`FenceManager::WaitPendingFences`): cria um fence, submete e espera a GPU do host terminar tudo o que recebeu. Na
sacada isso soma ~7 ms por quadro (`releasing fences` 128 ms/s a 18,4 FPS, partida `112545`). O D5 separa as esperas:
**pendentes** (há fence em voo, operação ou flush por entregar) entregam 0,4 a 21 MB/s de download de buffer ao jogo e
não podem ser puladas (V1.5: pular quebra a imagem); **quietas** (nada em voo, nada por entregar) são 43 a 45 de ~155
por segundo e entregam zero em todos os relatórios de todas as partidas guardadas (`by quiet waits 0 buffer bytes/s, 0
image bytes/s and 0 batches/s`; `ocarina-walk-design.md` 37 já dizia que são o caso seguro). A espera quieta ainda
custa: submete e espera a GPU. Quanto, o log não diz (o tempo não é separado por tipo).

**Referência:** Fritchii `fritchii-v5.8.4`, `FenceManager::FencesQuiet` (a condição estrita que `fence_wait_stats.h`,
`IsQuiet`, já reproduz), usada pelo EXP3 de lá para pular o dreno. Aqui a condição é a mesma; o uso é outro (pular a
espera forçada, não o dreno) e é desenho nosso.

**Mecanismo.**
1. Política `native_acquire_fences` ganha o modo **`quiet`** (o padrão continua `force`; `idle` continua como está):
   no acquire não satisfeito depois do dreno, a frente lê o estado dos fences; **quieto** (`IsQuiet`): não força
   (`ReleaseFences(false)`, que só trata a marca de coalescência como hoje) e suspende o canal; **pendente ou estado
   não disponível**: força, como `force`. Enquanto suspenso, igual a `force` (nada). A decisão mora no cabeçalho puro
   `engines/native_acquire_fences.h` (`AtAcquire(mode, quiet)`), com casos.
2. **O estado tem de valer sem as estatísticas.** Hoje `fences_in_flight` só é contado com `EDEN_BACK_THREAD_STATS`
   (`FenceManager::DiagnosticFenceWork`). O contador de fences em voo passa a ser mantido sempre (um atômico por fence
   criado e por fence concluído), e a leitura usada na decisão deixa de se chamar diagnóstico. Backend sem a leitura
   (`RasterizerInterface` devolve vazio): trata como pendente.
3. **Quem lê e quando:** a frente, depois do `DrainBack` completo do acquire e antes de mandar qualquer coisa à trás,
   que é a exceção que `AGENTS.md` 4 permite e o ponto onde o D5 já lê hoje.
4. **Estatística** (acrescentada no fim da linha `Acquire fence waits (D5)`): tempo em esperas pendentes e em esperas
   quietas, em µs por segundo, e esperas quietas puladas por segundo.

**O que fica relaxado e para quem (`AGENTS.md` 4.1), só com `quiet` ligado:** o jogo deixa de esperar a GPU do host
num acquire em que não há nada nosso por entregar; nada que ele lê muda de valor. **Como voltar:** o padrão é o
comportamento exato; `quiet` é escolha por variável. **Log:** a linha `[Policy] effective` e os contadores do item 4.
**O que derrubaria:** brilho variando ou imagem diferente com `quiet`; `quiet waits` entregando algo diferente de zero
em qualquer jogo (a linha D5 diz); nenhum ganho de tempo de quadro (aí as quietas não custam e o modo sai).

**Testes:** casos do cabeçalho puro (os três modos, quieto e pendente, estado ausente); a política no
`policy-harness` com mutações (quieto força; pendente não força; estado ausente tratado como quieto; `quiet`
classificado como padrão); a linha D5 nos casos que já a conferem por texto exato (o texto existente não muda, só
ganha o fim); o contador de fences em voo no harness que já compila `fence_manager.h`
(`query-publication-harness`, `fence.sh`). `msvc-check`. `puller.cpp` e `vk_rasterizer.cpp` não compilam na nuvem.
**Windows:** a sacada com `EDEN_POLICY=native_acquire_fences=quiet` contra o padrão, no mesmo dia: brilho estável,
tempo de quadro, e a linha D5 com os tempos por tipo.

### V9.2 Relato: modo `quiet` de `native_acquire_fences`, contador de fences em voo sem as estatísticas, tempo por tipo na linha D5 (codador, 2026-11-14; `5b15eb23..81b31c49`)

```text
Item: V9. Commits: `5b15eb23`, `ff17df74`, `81b31c49` (3 commits de código) e o commit deste relato, branch `speed`. Relato: `speed-round.md` V9.2.
Harnesses: policy-harness run.sh: 68 casos / 945 asserções, -O2 e ASan+UBSan, ordem declarada e sementes 11 e 12, processos isolados verdes; query-publication-harness fence.sh: 9 casos / 42 asserções, -O2, ASan+UBSan e TSan, ordem declarada e sementes 11 e 12; frame-stats-harness run.sh: 94 casos / 5.977 asserções, três builds.
Mutações: policy-harness 27 de 27 derrubadas por asserção (as do registro e do cabeçalho puro desta política, antigas reescritas e novas), controle 0 de 70; query-publication-harness (fence_manager.h) 6 de 6 novas derrubadas, controle 0 de 8; ordem relaxed na leitura e no decremento da thread de fences: data race acusado pelo TSan no caso novo (mutação à mão, desfeita).
msvc-check: msvc-check: 13 file(s): 13 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s) (base `af650276`; abaixo, o 14º arquivo).
Não compilou na nuvem: `puller.cpp`, `vk_rasterizer.cpp`, `back_thread_stats.cpp` (só msvc-check).
Só o Windows confirma: build MSVC; Ocarina na sacada com `EDEN_POLICY=native_acquire_fences=quiet` contra o padrão no mesmo dia: brilho estável, tempo de quadro, linha D5 com os tempos por tipo e as quietas puladas; `native_acquire_fences = quiet` no `[Policy] effective`.
Custo esperado: com o padrão, um add relaxed e um sub release atômicos por fence; com `quiet`, por acquire nativo não satisfeito, a leitura do estado dos fences (dois locks dos caches, já pagos hoje pela D5 com as estatísticas) no lugar de uma espera forçada quando o estado é quieto.
Lacunas locais decididas: abaixo.
Parei por: fim da entrega.
```

**O que mudou (verificado no diff):**

- `5b15eb23`, `fence_manager.h`: `fences_in_flight_stats` vira `fences_in_flight`, mantido sempre. Entra em
  `SignalFence`, logo depois do `fences.push` (com a thread de fences, sob o `guard`, antes de ela poder tirar o
  fence). Sai nos dois únicos pontos que tiram um fence da fila, depois dos downloads e das operações dele:
  `TryReleasePendingFences` (sem thread de fences; é por onde passam o `SignalOrdering`, o `SignalFence` e o
  `WaitPendingFences` do OpenGL) e `ReleaseThreadFunc` (com a thread de fences, `can_async_check`; o fence stubbed
  passa pelo mesmo decremento, só pula o `WaitFence`). Nenhum outro código mexe em `fences` (membro privado; conferido
  por grep). O decremento é `release` e a leitura `acquire`: contagem zero quer dizer que o que as operações escreveram
  na memória do jogo é visível para quem leu. Quem sai sem decrementar: só a parada da thread de fences
  (`stop_requested`), no fim da sessão. `DiagnosticFenceWork` vira `PendingFenceWork`;
  `RasterizerInterface::FenceWorkForStats` vira `PendingFenceWork` (o Vulkan sobrescreve; os outros backends dão vazio).
- `ff17df74`: `policy_registry.h`, terceiro modo `quiet` (`experimental`, nota "mitigation: no forced fence wait at an
  unmet acquire when no fence work is pending (nothing to deliver); A/B against force owed"), índices `idle` 0,
  `force` 1 (padrão), `quiet` 2; a projeção vira o enum `Core::Policy::NativeAcquireFences` (`Idle`, `Force`,
  `Quiet`) no lugar do `bool native_acquire_fences_idle`. `engines/native_acquire_fences.h`: `Mode::Quiet`,
  `ReadsFenceWork(mode)` (só `quiet`) e `AtAcquire(mode, work)`: `idle` solta, `force` força, `quiet` solta só com
  estado presente e quieto (`FenceWaitStats::IsQuiet`) e força com estado pendente ou ausente; `Suspension::OnCheck`
  só age em `idle` (em `quiet`, como `force`, nada). `puller.cpp`: `AcquireFencesMode` mapeia o enum; no acquire não
  satisfeito, com `quiet`, `PendingFenceWork()` é lido depois do `DrainBack(DrainSemaphoreAcquire)` completo e antes de
  qualquer `OnBack` (entre os dois só há leituras da palavra, cujo `FlushRegion` roda na própria frente);
  `ForceFencesForAcquire` recebe o estado já lido para a D5 não ler duas vezes. Linha efetiva com `quiet`:
  `, native_acquire_fences=quiet (origin: EDEN_POLICY; experimental: mitigation: no forced fence wait at an unmet
  acquire when no fence work is pending (nothing to deliver); A/B against force owed; boundary: process)`.
  `env-switches.md` com o modo.
- `81b31c49`, só com as estatísticas: cada espera forçada é cronometrada (espera e releitura da palavra) e somada ao
  total pendente ou quieto pela classificação D5 (a de tipo desconhecido não é separada); com `quiet`, as esperas
  puladas são contadas. A linha `Acquire fence waits (D5)` mantém o texto e ganha no fim, exatamente:
  `; forced wait time: pending {:.0f} us/s, quiet {:.0f} us/s; quiet waits skipped (native_acquire_fences=quiet) {:.0f}/s`.

**Leitura pela frente (verificado em `puller.cpp`, `ProcessSemaphoreTriggerMethod`, `ff17df74`):** o caminho nativo do
acquire é `DrainBack` → leitura da palavra → (sem satisfazer) leitura do estado → espera ou soltura → releitura →
suspensão ou retomada, tudo no mesmo `do`, que sempre termina em `break` no caminho nativo; nenhum `OnBack` antes da
decisão. Não achei caminho em que a leitura venha antes do dreno ou depois de mandar trabalho à trás.

**Lacunas locais decididas:** (1) a projeção é um enum de três valores na ordem dos modos, como `VkPipelineCacheOwner`,
e o `Puller` o mapeia uma vez para o `Mode` do cabeçalho puro; (2) `AtAcquire` recebe o `std::optional<FenceWork>` (o
cabeçalho puro inclui `fence_wait_stats.h`, também puro) para o caso "estado ausente conta como pendente" ser testado
e mutado ali, e `ReadsFenceWork` diz quando ler, para `force` e `idle` não pagarem a leitura; (3) as esperas puladas
ficam fora de `quiet` da D5 (que conta esperas feitas) e têm contador próprio; (4) os tempos por tipo vão em
`FenceWaitStats::Totals` como microssegundos (`double`), convertidos em `back_thread_stats.cpp` pelo `ticks_per_us`
da janela; (5) ordem `acquire`/`release` no contador (o desenho dizia "um atômico"; com `relaxed` o zero não garantia a
visibilidade do que a operação escreveu, e o TSan acusa isso no caso novo); (6) o 14º arquivo do `msvc-check`,
`src/tests/video_core/fence_manager_deferred.cpp`, só existe no harness (fora de `src/tests/CMakeLists.txt`, compila com
os stubs de `tools/query-publication-harness/stub`): contra os cabeçalhos reais ele dá 28 erros de montagem que não
são do MSVC; com os stubs e as flags do `msvc-check` (`clang++ -fsyntax-only`), só o aviso `-Wshadow-field` da linha 53,
preexistente.

**Não rodou e por quê:** `command-list-harness` (não compila desde `84c9e69c`, preexistente, V1.3; o `integration.cpp`
acompanha a projeção nova); o sítio do acquire continua sem harness (stub no `command-list-harness`): a decisão é o
`AtAcquire` puro e a leitura do estado é a mesma chamada que a D5 já fazia; o `mutants.py` inteiro do policy-harness e
os quatro mutantes antigos do `fence_manager.h` (não tocam o que mudou, salvo as 27 reescritas e novas que rodaram);
OpenGL e nulo (sem `PendingFenceWork`: `quiet` força sempre ali, comportamento de `force`); Windows, jogo, A/B.

### V9.3 Leitura do planejador sobre a entrega do modo `quiet` (2026-11-14; `5b15eb23..81b31c49`, relato V9.2)

Lido por mim o diff de `puller.cpp`, `fence_manager.h` e do cabeçalho da decisão:
- **Decisão:** `AtAcquire(mode, work)` só devolve "não forçar" em `quiet` com estado presente **e** quieto; estado
  ausente força. `force` e `idle` não leem o estado (não pagam a leitura). Enquanto suspenso, `quiet` faz o que
  `force` faz (nada).
- **Onde a frente lê o estado:** em `ProcessSemaphoreTriggerMethod`, depois do `DrainBack(DrainSemaphoreAcquire)` e
  antes de qualquer envio à trás; é o mesmo ponto em que o D5 já lia.
- **Fences em voo:** somado em `SignalFence` e tirado nos dois lugares que retiram um fence da fila, **depois** dos
  downloads e das operações dele, com `release` no decremento e `acquire` na leitura (o TSan acusou a versão
  `relaxed` no caso novo; decisão do codador, aceita). O caminho em que a contagem não fecha é a parada da thread de
  fences no fim da sessão: sem leitor depois.
- **Projeção da política:** virou enum (`Core::Policy::NativeAcquireFences`); os índices de `idle` e `force` não
  mudaram, o padrão continua `force`.
- **Rodado por mim:** o mesmo `msvc-check` de V8.5. Harnesses e mutações não repetidos (contagens em V9.2).
- **Ganho:** hipótese. A linha D5 passa a dizer o tempo das esperas pendentes e das quietas; com o padrão, o tempo das
  quietas **é** o teto do modo.

## V10. O caminho do draw e as escritas de registrador: os dois blocos grandes (usuário, 2026-11-14: "pode ser agressivo"; "não precisa usar a referência, podemos ser melhores que ela")

### V10.2 O que já existe no caminho do draw e nas escritas (planejador, 2026-11-14; consolidação de um levantamento de leitura de subagente sobre `53d0a78a`; quatro fatos conferidos por mim no código, o resto é relato)

**O draw já tem memos em quase todo trecho; o que eles não evitam é ler e comparar.**
- `Handles` (1,50 µs): as palavras de handle são relidas da memória do jogo e comparadas por bytes em todo draw
  (`cbuf_words`, `BufferTextureHandles::bytes`); o acerto só pula a decodificação. As tabelas em buffer são baixadas
  0,66 vez por draw e **100% vêm com os mesmos bytes do último download** (medido, `105948`). Os registros únicos
  reavaliam o programa de índice; 61% repetem o resultado.
- `Resolve` (1,13 µs): o banco de views é reaproveitado por `TryReuseViewBank` (geração do cache de texturas mais
  `memcmp` do trecho da tabela), mas todo draw ainda refaz o `memcmp`, o `PrepareImage` dos aliases e a resolução dos
  registros únicos e dos elementos soltos (~5,6 views por draw).
- `StageBuffers` (1,12 µs): todo uniform pequeno é **copiado da memória do jogo para o stream a cada draw**
  (`use_fast_buffer`, `BindHostGraphicsUniformBuffer`; conferido). Não há contador dos bytes copiados.
- `Buffers` (0,89 µs): vértice e índice pulam por flag suja; storage e texture buffers são localizados em todo draw; o
  memo de uniform acerta só 13% (0,52 contra 3,48 por draw), sem contador do motivo.
- `StorageBind` (0,80 µs): a palavra do ponteiro é relida a cada binding de propósito ("a entrada que muda sem
  aviso"); o memo acerta 84 a 92%.
- `PushImages` (0,56 µs): nesta máquina o caminho é push (45 mil/s; `buffer 0/s`): **a identidade do payload da fase
  1a não age aqui** (`back-thread-split-plan.md` 4 já dizia: "na RTX é push ou set"). Corrige V10.1, que dizia que
  gravar descritores "já foi refeito": o custo de comparar é ~zero, mas a cópia do payload por draw está neste trecho.
- `FlushCaching` (0,55 µs): 58 mil lotes por segundo, mais de um por draw, cada um com dois locks; a origem provável é
  o upload de cbuf (`ProcessCBMultiData` → `WriteBlockCached`; hipótese, o log não separa).

**O sinal que falta.** Existem a geração de mapeamento (global), a época do cache de buffers (`binding_epoch`), a
geração do cache de texturas (`bank_generation`), as flags sujas do `Maxwell3D` e o rastreador de páginas. **Nenhum
diz "esta memória não foi escrita desde a última leitura"**: os bits de página são consumidos ao sincronizar e não há
carimbo que só cresce. É por isso que todo memo relê e compara. Escrita de handle feita pela GPU passa pelo fluxo de
métodos, que a trás vê; escrita feita pelo jogo na CPU só é vista se a página está registrada no cache de buffers
(14,2 mil escritas por segundo, todas em página registrada, nesta partida).

**As escritas de registrador.** A macro roda na frente e publica **uma entrada por escrita** (2,20 milhões por
segundo, ~45 por draw); a trás aplica cada uma com chamada virtual, sombra, flags sujas e o `switch` de efeitos. O que
já existe: a frente descarta a escrita não executável que repete o valor; as escritas comuns sem efeito vão em lote
(`method_sink`, conferido); C-2 tira 164 mil por segundo. O lote para escritas de macro (P-4 de
`ocarina-walk-design.md` 5) está desenhado em esboço, com cinco provas pedidas, e **a medida que o decide nunca foi
feita** (quantas escritas de macro fora da máscara de execução por quadro, e em corridas de que tamanho).

**Planos antigos (`future-optimizations-plan.md` 3, 4 e 10):** C0 (descriptor set por banco) e C (heap bindless)
estão parados atrás de portões de medida que não foram medidos (G1: que fração do custo vem de draws com banco).

**Restrições que o desenho herda:** a trás é dona dos registradores e das flags; os dois locks dos caches ficam
tomados o `PrepareDraw` inteiro e a thread do jogo espera por eles (não alongar); comandos exatos (`AGENTS.md` 4): um
bloco aplica cada escrita na ordem, com o draw diferido emitido onde seria; a escrita `Direct` não limpa as falhas
nativas; `CheckFeedbackLoop` precisa de todos os ids do draw.

### V10.3 Medida antes do desenho (planejador, 2026-11-14; classe localizada: só estatística, nenhum comportamento muda)

Uma partida na sacada com estes contadores decide o tamanho de cada ideia. Tudo atrás de `BackStats::Enabled()`,
acrescentado no fim de linhas existentes ou em linha nova, sem mudar texto.

1. **Coerência do draw:** por draw, comparado com o uso anterior do **mesmo pipeline**: pipeline igual ao do draw
   anterior; palavras de handle iguais (hash); bancos de view e sampler iguais; bindings de uniform, storage, vértice
   e índice iguais (endereço e tamanho); bytes dos uniforms pequenos iguais (hash); e "tudo igual". Mais as épocas que
   mudaram entre os dois usos (mapeamento, buffers, texturas). É a taxa de acerto possível de um draw persistente.
2. **Uniform rápido:** chamadas e bytes copiados por draw; e, no memo de uniform, o motivo de cada falta (endereço,
   tamanho, geração ou época).
3. **Fração de banco (o portão G1):** tempo de `Handles`, `Resolve` e `PushImages` separado entre draws com tabela
   compacta e sem.
4. **`FlushCaching`:** lotes por origem (upload de cbuf por método, DMA, inline) e quantos mudam algo nos caches.
5. **Escritas de macro:** invocações de macro por segundo, escritas por invocação, escritas fora da máscara de
   execução e o tamanho das corridas seguidas delas; escritas que a frente descarta por repetição; o anel separado por
   motor (fecha a diferença entre 2,20 milhões no anel e 1,74 milhão no D3).
6. **Custo da escrita sem o draw:** tempo dos métodos de maior volume dentro do `Execute`, sem o que eles disparam.
7. **Páginas com handle escritas pelo jogo:** das escritas do jogo em página registrada, quantas caem num uniform
   ligado. Diz se um carimbo de escrita por página serviria de sinal de validade.

Na mesma partida, `EDEN_TEXTURE_TABLE_STATS=1` (contadores de banco que já existem). **Custo da medida:** hashes por
draw com as estatísticas ligadas; declarado, e por isso os números de tempo dessa partida não valem como medida de
velocidade. **Testes:** o que for puro (acumuladores, formatação) em cabeçalho com casos e mutações; `msvc-check`.

### V10.7 As sondas da medida rodam no nível 1 e custam ~4 FPS no FE (planejador, 2026-11-15; classe localizada: só estatística)

**Medido pelo usuário (relato e captura, 2026-11-15, uma partida por braço):** FE na praça em `73a8ed95`, sem
estatísticas, 22 FPS; com `EDEN_BACK_THREAD_STATS=1`, ~18 (a mesma queda em `ef6f5b9` e `49fb2da`). Antes da V10.3 o
nível 1 custava ~1 FPS (o `547225b` deu 20,1 em `base`).
**Causa (verificado no código):** as sondas da V10.3 e do DP0 rodam com `BackStats::Enabled()`, que só sabe ligado ou
desligado; o nível e os grupos decidem só quais linhas imprimem (`back_thread_stats.h`, comentário de `mode`). Assim o
nível 1 paga, em todo draw, os hashes de handles e de bancos de textura e dos bytes de uniforme e a simulação de guardar
1 a 8 draws por pipeline (`vk_graphics_pipeline.cpp`, `measure = Enabled()`; `buffer_cache.h`, 1be0831 e 3d37ebe com
003ab3e), e, por método do 3D ou por lote, os tempos e contagens de 4830ed5, e32891d e e1cd918. Antes, o nível 1 eram
carimbos de tempo e contadores; agora há hash de KiB por draw.
**Correção:** uma sonda só roda quando a linha que ela alimenta imprime. `BackStats` ganha uma consulta lida uma vez por
processo (como `mode`), por grupo e nível, a partir da mesma seleção de `LinePrints`, e as sondas da V10.3, do DP0 e da
correção do hash usam a da sua linha (`STATS_LINE` de cada uma diz grupo e nível) no lugar de `Enabled()`. O nível 1
volta a ter só o que as 6 linhas de desempenho usam. Teste no `back-stats-harness`: com a seleção `1`, as consultas
dessas linhas são falsas; com `3` ou com o grupo, verdadeiras (mutação: usar `Enabled()` derruba). **Medida:** FE na
praça, mesmo build, `play` contra `base`: a diferença volta a ~1 FPS.
### V10.10 Parecer do diff V10.7 sobre `be7643c` (revisor, 2026-11-15; caixa 43)

**Veredito:** aprovado. [B] abertos: nenhum. Faixa `600b798..be7643c`, conferida na ponta `668ad30`.

- **[D] V10-D1:** o caso puro protege `Probes`, não todas as posições de sondas nos consumidores (verificado).
  Alternativa: manter o gate correspondente à linha ao acrescentar uma sonda e conferir a partida de nível completo;
  não usar os números absolutos do intervalo anterior à correção como medida do emulador sem instrumentação.
- **Fora do diff:** nenhum defeito crítico novo. Seleção congelada, gates e contagens por grupo conferem; nada altera
  o estado emulado (verificado na leitura dos consumidores).

**Rodou:** só leitura do diff, seleção e consumidores; contagens de V10.8 conferidas (back-stats 14/15, falha da base;
32 casos storage-cache em 18 execuções; mutação Probes=Enabled derrubada; MSVC-check 0). **Não rodou:** testes
repetidos nem nova partida; medida e dispensa de play do usuário preservadas em V10.9.

## R. Parecer da rodada integrada

### R.1 Parecer dos diffs sobre `41b21e2` (revisor, 2026-11-15; ponta `668ad30`)

**Veredito:** aprovado no recorte V2.1, V3, V4, V7 passo 1, V8.3, V9 e V10.3 que a caixa pede.
[B] abertos neste lote: nenhum. V1 `idle` permanece retirado como ganho, padrão `force`; não aprova V2.2,
V5/V6, V7 passo 2 nem o desenho de draw persistente. SHAs integrados: tabela I.1; V10.7 em V10.10.

- **[D] Speed-D1:** ganho de V2/V3 não foi demonstrado no quadro da sacada, e `quiet`/V8.3 ainda devem o aceite de
  produto de W.2 (medidas e limites em W.1/W.2). Alternativa: conservar padrão e gates; aprovação de código não é
  promoção ao `main` nem justificativa para empilhar outro custo por draw.
- **[D] Speed-D2:** V7 só preserva registros que continuam contendo as leituras necessárias. Tradução nova que pede
  outra palavra de cbuf falha no FileEnvironment e precisa do rebuild vivo (verificado: `ReadCbufValue`, S18-D1).
  Alternativa: manter a distinção RECORD/TRANSLATION e os contadores de falha/compactação; não prometer carga sempre
  quente após toda correção. Não há mudança de formato ou lowering escondida autorizada por esta aprovação.
- **Fora do diff:** nenhum defeito crítico novo. A suspeita de lifetime em cancelamento de carga foi conferida:
  `ThreadWorker::WaitForRequests(stop_token)` espera os workers pararem/terminarem, não abandona imediatamente
  as referências a `state` (verificado); não foi aberto bloqueante.

**Rodou:** leitura dos contratos e pontos de integração: invalidação preguiçosa/índice reverso, serial de gravação e
submissão, fila de sync, staging, decisão do cache Vulkan, revisão/compactação e troca de arquivo, memo contíguo e
fronteiras de mapeamento, fences/quiet, scopes de shaders e gates das sondas. Conferidos I.3 e relatos por item:
frame-stats 114/6.306 nos 3 builds, mutações 19/14/35/43, policy 68/945, storage 31, upload 6/31, fence 9/42;
perf-report 42, fingerprint 41 e check OK. Os controles parcialmente não rodados e a falha E2E continuam como I.3,
sem serem promovidos a verdes. **Não rodou:** repetições desses testes, MSVC e A/B na máquina do usuário.

