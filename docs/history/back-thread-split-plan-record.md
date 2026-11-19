# Registro de `back-thread-split-plan.md`

Seções movidas de `docs/back-thread-split-plan.md`, com o texto e os rótulos como estavam. Só consulta: o que vale hoje está no doc.

<!-- moved from docs/back-thread-split-plan.md on 2026-11-14 by the bulk rule of tools/docs-check (reports, reviews, requests and readings that were not the last two of their item) -->

### 3.16 Revisão do PokeDinner (2026-11-04)

`git.eden-emu.dev` é bloqueado pela rede da sessão; lido o espelho `github.com/969981/PokeDinner-a-Eglantine-Fork`
(snapshot do master do Forgejo `216b5034c60a`, 3 de novembro), comparado com o espelho `pokedinner` deste
repositório (2 de novembro): ~13,5 mil linhas em 211 arquivos (boa parte de mesh shaders, upscale temporal,
memória esparsa do Switch 2, áudio). O que toca nosso gargalo:

| Mudança | O que faz | Situação aqui |
| --- | --- | --- |
| Upload inline adiado (`EDEN_NX2_INLINE_DEFER`, ligado lá) | Upload inline sem dados da GPU na região só escreve a memória e acumula a invalidação para o próximo `FlushCaching` ("milhares de escritas inline entre draws, ~10% da thread da GPU" no título deles) | Portado atrás de `EDEN_INLINE_DEFER=1` (desligado). Mesmo contrato das escritas de constant buffer: todos os consumidores chamam `FlushCaching` antes (draw, clear, compute, condicional, DMA, 2D, iguais nas duas bases); o acumulado é por canal |
| `ShaderCache::InvalidateRegions` | `InnerInvalidation` invalida o shader cache com um lock e uma passada de remoção para todas as regiões | Portado (mesma semântica, com o `DropRejections` que a nossa versão tem) |
| `RemovePendingShaders` com busca binária acima de 16 | Menos custo quando muitos shaders são removidos | Não portado (raro em regime) |
| `EDEN_NX2_FRAMES_AHEAD` (pacing) | Na apresentação do vi2 deles o jogo espera a fence do frame atual; com o modo ligado espera a do anterior (o jogo prepara N+1 enquanto a GPU emulada faz N), voltando a esperar o atual se a GPU estiver atrás | Não se transporta: nossa apresentação é o `BufferQueue` do nvnflinger (até 2 pendentes, sem espera direta). A pista vale: descobrir **o que o jogo espera** nos ~5-6 ms por frame em que a GPU emulada fica parada |
| `GpuSplit::WaitForWriters` | Espera parcial do split: só até o último compute/cópia enviado, para ler command lists escritas pela GPU | Não se aplica aos acquires (a leitura do semáforo usa o rasterizador, que precisa da thread de trás parada) |
| Upscale temporal (`AccelerateTemporalUpscale`) | Substituto do DLSS do Switch 2 via Fermi2D | Fora do escopo; pode importar quando a GPU real virar o limite perto de 30 FPS |

### 3.18 Revisão de correção do branch (2026-11-04)

Revisão do diff `origin/main...perf/back-thread-split`, apontamentos conferidos no código:

| Apontamento | Correção |
| --- | --- |
| `EDEN_INLINE_DEFER` adiava também a invalidação do cache de texturas; uma leitura da CPU que baixa uma imagem escrita pela GPU (`FlushRegion`), o `DrawTexture` (sem `FlushCaching`) ou o present podiam ver/devolver a imagem velha | Modo `1` agora adia só buffer e shader (seguro: a faixa não tem dados da GPU para baixar, e todo bind e busca de pipeline vem depois de um `FlushCaching`); o comportamento do PokeDinner ficou no modo `2`, com o risco documentado. `DrawTexture` passou a chamar `FlushCaching` como os outros draws |
| `EDEN_CPU_WRITE_PAGES`: uma página lembrada nunca saía da lista | As páginas lembradas valem só até as escritas seguradas do núcleo serem aplicadas (`GPUDirtyMemoryManager::Gather`, a cada command list ou fence: uma época por núcleo); depois são consultadas de novo |
| (achado ao conferir) A leitura da CPU que baixa dados da GPU sobre a memória do guest (`gpu.cpp`, `GetFlushArea` → `FlushRegion`) não aplicava antes as escritas seguradas: o download podia sobrescrevê-las. Já existia antes deste branch | `InvalidateGPUCache()` antes do `FlushRegion`, como o PokeDinner faz; o lambda copia a área em vez de referenciá-la |
| `EDEN_FLUSH_DRAWS` dava período de N+32 (160 para 128) | Arredonda N para múltiplo de 32 e submete a cada N−1 draws; sem a variável, o comportamento é o de antes |
| `is_draw_thread` ficava ligado na frente se ela preparou draws antes do split começar (estatística errada e corrida ao ler o `chunk` do scheduler) | Zerado na frente quando o split começa |
| Carimbos de "acordar" deixados por uma espera que não dormiu eram usados pela próxima | Zerados antes de cada tentativa de dormir |
| "front slept per drain" contava também as esperas por espaço no ring | Conta só as do `Drain` |
| `acquire_changed` comparava a leitura crua com uma que pode vir de um readback de buffer da GPU; operações desconhecidas contavam como máscara | Compara com outra leitura crua; só as três operações conhecidas são contadas |
| Saídas antes de pegar o lock caíam em `unlock` | Caem em `tail` |
| Tabela de downloads repetida por especialização do `ConfigureImpl` | Uma só, numa função fora do template |
| `Begin()` sem uso | Removido |

Também conferido: a invalidação do shader cache em lote equivale à por região (uma entrada marcada sai do
`invalidation_cache` na hora e `RemovePendingShaders` remove duplicatas); `StatsQueued` pega só o
`queue_mutex`, sem ordem nova de locks; as anotações de release lidas pela frente só depois de um `Drain` (thread de
trás parada, `consumed` com release/acquire).

### 3.24 Parecer do reinício das estatísticas por partida (revisor, 2026-11-14; `9fb206d`)

**Veredito:** o reparo de Smell-D19 fica `bloqueado` por **Stats-B1 (tardio)**. Achado da revisão estrutural
`history/reviewer-structure-2026-11-14.md`, G11. Não é bloqueante novo do `[Health]`, FrameStats ou da execução do jogo.

- **[B] Stats-B1: contadores da partida anterior entram nas taxas da próxima.** (Verificado)
  `back_thread_stats.cpp:59-72`, `Shared shared` é global; `BeginSession` reinicia `window_time`, `window_stamp` e
  `draw_thread`, mas não os contadores de intervalo de `shared`. O primeiro `Report` (78–82) também não os limpa;
  o próximo faz `Take`/`exchange(0)` e divide pelo tempo **da partida nova** (`Report`, por exemplo 165–172 para fences).
  Entre o último report da partida A e seu shutdown podem ficar 400 fences e 800 reports de amostras. Após
  `BeginSession` de B os dois ainda estão lá; sem fence nova, uma janela de quatro segundos pode dizer 100 fences/s.
  O pedido de Smell-D19 era que a segunda partida fosse a mesma medida da primeira, não só reiniciar o denominador
  (`history/code-smells-2026-11-12.md`, decisões do planejador). Origem da mudança: `2171939`; por isso o achado é tardio.
- **Fecha quando:** cada contador usado como delta/taxa de um intervalo pertence só à sessão e janela que o denominador
  descreve. Totais explicitamente do processo devem conservar essa semântica separada; não basta zerar tudo sem
  distinguir contadores que outro consumidor usa por diferença. Cobrir duas partidas no mesmo processo, resíduo no
  fim da primeira, zero atividade na segunda e atividade nova conhecida; conferir que o primeiro report da segunda
  não herda nada e que a fronteira da primeira janela não mistura intervalos. Uma mutação que retire o reinício ou a
  base de delta deve falhar. Não exige partida nova no Windows para demonstrar a aritmética do reparo.
- **Prioridade/alcance:** bloqueia o aceite do reparo de estatísticas e o uso desses primeiros intervalos como evidência
  entre partidas; não afirma que medidas feitas em processos separados estejam contaminadas. Não altera os gates de
  custo/jogo existentes nem pede refazer todos os logs. Para log com múltiplas partidas, não usar o primeiro intervalo
  da seguinte como evidência até o reparo ou até excluir sua contaminação.

**Rodou:** corpo real de `BeginSession` extraído sem alteração, tipos reais e globais mínimos em C++20/O2: draws zera,
fences 400 e samples 800 persistem; controle limpo dá zero. **Não rodou:** `Report` completo, suítes já relatadas,
emulador, MSVC ou jogo. Sonda e limites em `history/reviewer-structure-2026-11-14.md` 4.2. Próximos ids: Stats-B2/D1.

### 3.28 Parecer do delta de Stats-B1 sobre `d1930fc` (revisor, 2026-11-14)

**Veredito:** `aprovado`. **Stats-B1 fechado; [B] abertos nesta peça: nenhum.** Caixa 27, diff
`8d3ebc1..55f3c98`, fechamento 3.25, relato 3.26 e decisão do desvio em 3.27.

- **Fidelidade (verificado por leitura):** o primeiro `Report()` executa o mesmo corpo com emissão desligada e
  divisores válidos, depois abre a janela e limpa o registro da thread de draw. `LOG_INFO` local avalia os argumentos
  também no descarte; os `Take`, MeshStats e bases de diferença não ficaram numa segunda lista que possa divergir.
  No relatório normal os trechos de cálculo, linhas e ordem foram preservados pelo diff. O macro é restaurado ao fim
  da função e o caminho com stats desligadas conserva o gate de `MaybeReport`.
- **Desvio do desenho aceito:** avançar `image_upload_interval` é necessário para invalidar os registros do intervalo
  anterior. É uma geração, não um total de eventos a preservar; manter o id deixaria a imagem mais reenviada da
  partida anterior válida. A escrita ocorre no dono que já a fazia; o caso/mutação `drain-keeps-interval` conferem o
  efeito. O reset da tabela de repetições e o avanço de DirtyGuardReader/ListDiag também pertencem ao corte do
  intervalo; totais usados pelo puller por diferença e `shared.frame` não são zerados.
- **Evidência conferida, não repetida:** o harness inclui o `.cpp` real e captura `FmtLogMessageImpl`, envelhece só a
  janela na TU de teste e verifica silêncio, resíduo zero, atividade nova exata, próxima janela, totais preservados e
  prefixo/ordem. Relatos: 5 casos/151 asserções em 6 execuções, 5 mutações, 18 execuções de storage-cache e
  `msvc-check` 1/1, 0 achados. Correspondem ao código e ao log de validação.
- **Limites preservados:** o harness não simula os escritores concorrentes nem a ordem dos chamadores de sessão. O
  evento entre o esvaziamento e a abertura tem a mesma tolerância de corte das leituras atômicas do relatório. A
  compilação MSVC real do macro e as duas partidas no mesmo processo continuam em `windows-pending.md`, sem rodada
  exclusiva nova. Não se declara a validação de produto encerrada.
- **Fora do diff:** R1-B3/S16-B2 são falhas das ferramentas de prova, não do contador de BackStats; Cache-B1 continua
  no backlog. Nenhum crítico novo nesta peça.

**Rodou:** só leitura do delta, de todos os efeitos do corpo e dos testes/relatos; nenhum teste repetido.
**Não rodou:** harnesses/mutações/sanitizers já relatados, MSVC ou jogo. Próximos ids: Stats-B2/D1.

### 3.34 Parecer do desenho e diff dos níveis sobre `49b4dc1` (revisor, 2026-11-14)

**Veredito:** aprovado. [B] abertos nesta peça: nenhum. Caixas 29/30, faixa `3e19b3f..4be408d`.

- **Desenho e prioridade (verificado):** reduz o volume de diagnóstico sem mudar contadores ou decisões por draw;
  seleção pura ao lado do relatório, sem dono/thread novo. A troca explícita de `2` para nível médio está nos perfis,
  documentação e harnesses; `verify` preserva o modo interno 2 e a serialização dos carimbos. Desconhecidos geram erro
  em `BeginSession`, com o log vivo. Os oito alarmes definidos em 3.30 preservam as recusas e guardas listadas.
- **Diff (verificado):** cada ramo de `STATS_LINE` avalia os argumentos; o esvaziamento e a filtragem continuam tomando
  os contadores. Os dois totais de processo usados como alarme avançam também no esvaziamento. A tabela independente
  do teste confere 6/16/32 linhas e a ordem; casos cobrem os oito alarmes, os não alarmes, o resíduo e o cabeçalho.
  `MeshStats::Report` entrega as recusas dos mesmos valores tomados; `LinePrints` é consultado ao criar pipeline.
- **Serviço AM (verificado por leitura):** `IVi2Session::HandleSyncRequest` usa o `LockService` da base no caminho
  registrado de `QueueNativeImage`; o contador simples é serializado. `kernel.CloseServices` destrói os servidores,
  cujo destrutor espera os processadores e solta as sessões, antes de `ReportHealth` em `ShutdownMainProcess`.
  O total é da sessão VI2, como o texto novo declara. Frequência e total exato em jogo continuam sem observação;
  o FE não passa pelo caminho. O limitador reutiliza `Common::LogBudget`.
- **Ferramenta e perfis (verificado):** leitura por cabeçalhos conserva o fallback para logs antigos; a lista nova do
  PowerShell reutiliza a junção existente, permitindo `1,2`. A mudança do trecho de memos acompanha `verify`.
- **[D] Stats-D1:** `perf_report.py`, `health_lines` e `analyse`, atribui qualquer campo ausente a “outside the level”
  quando o nível é abaixo de `full`, mesmo que o grupo daquele campo tenha sido solicitado ou que o build ainda não
  possua o campo. (Verificado por leitura das condições, que não consultam grupos.) A ausência continua explícita,
  sem número inventado, portanto não bloqueia. Alternativa: dizer “not in this log; level basic, groups ...” sem
  atribuir a causa quando ela não é conhecida; não requer copiar a tabela de níveis para o Python.
- **Fora do diff:** nenhum crítico novo. A hipótese de compilação lenta do driver em 7.9.57/58 está corretamente
  limitada; uma partida com cache quente não prova frequência universal da primeira compilação.

**Rodou:** só leitura de desenho, diff, testes, mutações e relatos; contagem direta no gzip do FE `120613`:
1 anúncio, 10 cabeçalhos e 6 linhas de desempenho em cada bloco, coerentes com 3.33; `git diff --check` limpo.
**Não rodou:** suítes/mutações já relatadas (13/368, 13 mutações, storage 28 casos/29 mutações dirigidas, Python 33,
FrameStats 75/5380, mesh 11/98), `msvc-check`, PowerShell ou jogo. MSVC e básico no FE são evidência do usuário em
3.33; médio/verify, alarmes em jogo e serviço AM seguem como limites do lote, sem rodada exclusiva nova.


<!-- moved from docs/back-thread-split-plan.md -->

### 3.26 Relato: o primeiro relatório da partida esvazia os contadores de intervalo (codador, 2026-11-14; `8d3ebc1..26a2e68` e o commit deste relato)

**Mudou (`back_thread_stats.cpp`):** o corpo de `Report` virou `static void Report(bool drain, now_time, now_stamp)` (mesmo nome, para
que o prefixo do log continue `Report`); o `Report()` público decide: `window_stamp == 0` chama `Report(true, ...)` (o esvaziamento) e só
depois abre a janela e zera `draw_thread`; a regra dos 4 s e o relatório normal são os de antes. No esvaziamento `emit` é falso, os
divisores valem 1,0 (`seconds`, `wall_ticks`, `ticks_per_us`), `d` é um `DrawThread{}` local e a janela e o `draw_thread` global não são
tocados. **Não há segunda lista de contadores:** dentro da função `LOG_INFO` é redefinido localmente (`push_macro`/`pop_macro`) para
`if (emit) FmtLogMessage(...) else DiscardLogLine(args...)`; os argumentos, e com eles todo `Take`, são avaliados nos dois casos, e as
linhas do relatório não mudaram de texto nem de ordem (o `storage-cache-harness` extrai trechos dele por âncora e continua passando).
`BeginSession` não mudou. Sem estatísticas o custo é o mesmo: `Report` só roda com elas ligadas (`MaybeReport` testa `Enabled()`).

**Efeitos de `Report` que não são `Take` nem log, e o que o esvaziamento faz:**
1. `window_time`, `window_stamp`, `draw_thread` (zerado, com `last`, `report_check`, `draw_serial`, `last_compute_serial` preservados): no
   esvaziamento **não são tocados** pelo corpo; o ramo do primeiro relatório já abre a janela e zera o `draw_thread`, como antes.
2. `shared.image_upload_interval.fetch_add(1)`: **o esvaziamento avança**. É o fim do intervalo para quem o lê (a cache de texturas conta os
   reenvios de uma imagem do zero no seguinte) e a validade dos registros `image_upload_top_*`, `upload_cost_*` e `join_top_*` é por esse
   id. Sem avançar, o registro da imagem mais reenviada da partida anterior continuaria válido na primeira janela da próxima (a mutação
   `drain-keeps-interval` mostra o caso). É escrita da thread do relatório, a mesma de sempre. Este ponto estende o texto de 3.25 (4), que
   só dizia "não é tocado" para o id: fica como decisão local e o revisor pode contestar.
3. `register_write_repeats.Reset()` (tabela da thread de draw, onde o relatório roda): **o esvaziamento zera**; é resíduo de intervalo e
   `MostRepeated()`/`Outside()` são lidos antes, no mesmo trecho.
4. `static Core::DirtyGuardReader guard_reader` (base de diferença das tomadas do guarda): **o esvaziamento a avança**; a base é por
   (serial, índice) do gerenciador, então a partida nova começa sem somar tomadas antigas.
5. `ListDiag::ReportLines` (`last_report_` da sessão do diagnóstico, base de diferença): **o esvaziamento a avança** (devolve `{}` com o
   diagnóstico desligado).
6. `MeshStats::Report`: faz o próprio `exchange(0)`, não é `Take` deste arquivo; **o esvaziamento o executa**, então o `[Mesh]` esvazia
   também.
7. Leituras de totais do processo, sem escrita: `DiscardWatch::counters`, `binding_memo_mismatches`, `native_storage_*`,
   `uniform_binding_unmapped`, `allocator_*`, `image_memory_*`, `astc_transcode_allocation_failures`, `shared.drain_ticks`/`space_ticks`/
   `drains` (lidos antes do `Take`): **sem mudança**. Totais lidos por diferença em outros lugares (`delivered_*_total` do `puller.cpp`,
   `shared.frame`): `Report` não os lê com `Take`, **não são tocados** (o teste confere).
8. Arquivos e CSV: nenhum é escrito por `Report`; o CSV de quadros é do FrameStats.

**Testes:** procurei antes o que compilava o `back_thread_stats.cpp` real na nuvem: nada o fazia (o `storage-cache-harness` extrai trechos
do texto, o `msvc-check` só confere a sintaxe). Verifiquei que o arquivo inteiro compila com g++ e fmt 10 e deixa indefinido só
`Common::Log::FmtLogMessageImpl`; **não era caso de "Pare se"**. Harness novo `tools/back-stats-harness` (`cases.cpp`, `run.sh`,
`mutants.py`): o teste inclui o `.cpp` real, define aquele símbolo para capturar as linhas e, por estar na mesma unidade, envelhece
`window_time`/`window_stamp` em 10 s em vez de dormir 4 s (sem semente no código de produção). Reaproveitei do que existia: a busca do
fmt 10 de `frame-stats-harness/setting.sh` e o executor `tools/common/catch2_executor.py` nas mutações. Cinco casos: (1) o primeiro
relatório não imprime e abre a janela; (2) a primeira janela da segunda partida, com resíduo 7 do fim da primeira, diz zero em fences,
amostras, esperas, `images_deleted_by`, pico de ASTC, razão de `IsRegionGpuModified`, `[Mesh]`, draws, escritas repetidas de registrador
e reenvios; (3) com atividade nova conhecida (3) diz exatamente ela, e a janela seguinte (1) também; (4) totais por diferença e
`shared.frame` atravessam as sessões; (5) linhas, ordem e nome da função iguais entre duas janelas normais.

**Limites:** o teste não cobre os chamadores (`System`, renderizadores), escritas concorrentes de outras threads em `shared`, nem a ordem
real entre `BeginSession` e os produtores da partida nova (`core.cpp`, que a comenta); `back_thread_stats.cpp` na MSVC é conferido só pelo
`msvc-check`. Entre o último `Take` do esvaziamento e a abertura da janela, outra thread pode somar um evento: ele cai na
primeira janela com o instante de abertura poucos microssegundos depois do evento (erro de um evento, a mesma tolerância das leituras
sem corte consistente dos outros relatórios).

### 3.27 Stats-B1: leitura do planejador e integração no `dev` (planejador, 2026-11-14; `8d3ebc1..55f3c98`)

- **Leitura (verificado no diff de `back_thread_stats.cpp`):** o corpo virou `Report(bool drain, ...)`; o `Report()`
  público chama o esvaziamento no ramo `window_stamp == 0` e depois abre a janela como antes. O `LOG_INFO` local tem a
  mesma chamada do de `common/logging.h` (`FmtLogMessage` com classe, nível, arquivo, linha e função) e avalia os
  argumentos nos dois ramos, então todo `Take` roda no esvaziamento; não há outro nível de log dentro do corpo.
  `BeginSession` não mudou. Rodado pelo planejador: `back-stats-harness/run.sh`, 5 casos / 151 asserções, todas as
  execuções passam. Mutações (5 de 5) e `msvc-check` (1 de 1, 0 achados): do relato.
- **Desvio do fechamento, aceito:** 3.25 dizia que os identificadores de intervalo de upload não seriam tocados; o
  esvaziamento **avança `shared.image_upload_interval`**. Motivo do codador, com a mutação `drain-keeps-interval` que o
  mostra: sem o avanço, o registro "imagem mais reenviada" da partida anterior continua válido na primeira janela da
  seguinte. É escrita da própria thread do relatório, como sempre foi. 3.25 estava errado nesse ponto.
- **Limite declarado (do relato):** um evento que caia entre o último `Take` do esvaziamento e a abertura da janela
  entra na primeira janela; erro de um evento. O harness não cobre os chamadores nem os escritores concorrentes.
- **Devido:** primeira compilação MSVC de `back_thread_stats.cpp` com o macro local (`#pragma push_macro`); a rodada
  com duas partidas no mesmo processo (`windows-pending.md`). **Sem parecer do papel revisor:** `inbox/reviewer.md`,
  item 27.

### 3.31 Relato: níveis e grupos do relatório de estatísticas (codador, 2026-11-14; `4c519a1..218ceec` e o commit deste relato)

**Commits:** `4c519a1` analisador puro (`video_core/back_stats_selection.h`); `ce5b04a` cada linha de `Report` declara grupo,
nível e alarme; `71c064e` cabeçalho do relatório e anúncio em `BeginSession`; `c1a1a49` linha `[Mesh] <estágio> program` no grupo
`mesh`; `9a78718` `perf_report.py`; `28a897a` harnesses; `2a923ae` `tools/windows`; `7cd4716` docs; `218ceec` (separado, pode cair)
linha `Native image queued for display` com `LogBudget` e total exato no fechamento.

**Mudou (verificado no diff):**
- `back_stats_selection.h`: `Parse` (partes separadas por vírgula, aparadas, vazias puladas, nomes em minúsculas comparados exatos;
  vários níveis, o maior; sem nível, básico; parte não reconhecida vai para `unknown`), `FromVariable(value, on)` (o `on` é o
  `Core::StatsEnvEnabled` do chamador, a definição única de sempre), `Mode` (0/1/2), `Prints` (`on` e (alarme, ou nível da linha <=
  pedido, ou grupo pedido)), `GroupList`, `LevelName`, `ValidParts`. Sem estado nem log.
- `back_thread_stats.cpp`: a seleção é lida uma vez com o processo, antes de `mode`, que passa a ser `Mode(seleção)`: `Enabled()`,
  `VerifyBindingMemos()`, `Stamp()` e os chamadores não mudam. O `LOG_INFO` local de Stats-B1 virou `STATS_LINE(grupo, nível, alarme,
  ...)`: no esvaziamento e fora do nível chama `DiscardLogLine` com os argumentos (todo `Take` roda em todo nível); o alarme só é avaliado
  quando o relatório escreve e não tem efeito. Grupos e níveis das 32 linhas: os da tabela de 3.29 ponto 3; `[ListDiag]` e o cabeçalho
  ficam no grupo `Ungrouped` (nível básico, saem sempre). Texto e ordem no nível completo iguais, fora o trecho da linha 16
  (`hits not checked, EDEN_BACK_THREAD_STATS=...,verify checks them`).
- Os oito alarmes, todos pela contagem da janela: `WorkOutcomes::Alarm` (os sete baldes de rejeição), `DrawEndOutcomes::Alarm`
  (`execution failed`), `FenceWaitStats::Alarm` (`unknown`, `quiet_bytes` ou `quiet_batches`, os dois "expected 0" do cabeçalho),
  `MeshStats::Report(..., &refusals)` (parâmetro opcional que soma as recusas de pipeline e de draw tomadas; texto igual), e no `.cpp`
  `Composite off-owner` (os dois contadores), `Native storage windows` (`multi_range`), `Native storage bindings` e `Upload path`
  (totais do processo: alarme quando subiram desde o último relatório). Os testes de texto exato dos ajudantes não mudaram e passam.
- Cabeçalho `Statistics report #<n>: window <s> s; level <nome>; groups <lista|none>` (o `n` recomeça em `BeginSession`); `BeginSession`
  com as estatísticas ligadas escreve `Statistics on: EDEN_BACK_THREAD_STATS=<valor>; level ...; groups ...; verify on|off` e, com parte
  recusada, um `LOG_ERROR` com as partes entre aspas e a lista das válidas.
- `vk_pipeline_cache.cpp`, `CreateGraphicsPipeline`: a linha `[Mesh] ... program` sai só se `BackStats::LinePrints(Mesh, Medium)`;
  lida na criação do pipeline, nunca por draw; os contadores do `[Mesh]` periódico continuam contados.
- `perf_report.py`: com cabeçalho, o bloco de um relatório vai do cabeçalho anterior à linha `Back thread:` até o próximo cabeçalho (ou
  o fim do log); sem cabeçalho, as 32 linhas de antes. Valor ausente com nível abaixo de `full` sai `outside the level (<nível>)`; a nota
  das linhas `health` vira `not in this log, outside the level (<nível>): ...`; `--summary` ganha a linha `statistics level:` (do
  cabeçalho, ou do anúncio, ou "not in the log" para build antigo, ou "statistics off"). Sem tabela de linha por nível.
- `tools/windows`: `EDEN_BACK_THREAD_STATS` entrou em `$ListVariables` do `vibeden.ps1`; perfis `medio` (`2`), `full` e `verify` no
  exemplo e no README; `base` continua `1`.
- Docs e comentários: linha da variável em `env-switches.md`; `settings.h` e `shared_translation.cpp` dizem "com as estatísticas
  ligadas"; os comentários `=2` da conferência em `buffer_cache.h` (três) e `binding_memo.h` passaram a `...,verify` (efeito direto da
  mudança de significado do `2`); linhas do `back-stats-harness` em `AGENTS.md` 6, `tools/README.md` e `code-index.md`.
- Serviço AM (`graphics_supervisor.cpp`, `IVi2Session`): membro `m_images_queued` e `Common::LogBudget m_queued_budget`; a linha sai nas
  8 primeiras e nas potências de dois com `(#N of this session)`; `~IVi2Session` escreve o total exato quando não é zero. **Ponto de
  encerramento:** `~IVi2Session` roda em `System::ShutdownMainProcess` por `kernel.CloseServices()` (limpa os `ServerManager`),
  antes de `VideoCommon::ReportHealth()`, que ainda loga (verificado por leitura de `core.cpp` e `kernel.cpp`); no log `101549` os avisos
  `UnpinHandle` de `nvmap.cpp:250` em 61,23 s vêm do `~NativeImageRegistry`, que o `IVi2Session` co-possui por `m_images`, antes do
  `[Health]` em 62,32 s (medido em um log; que o destrutor da sessão rode ali é dedução desse encadeamento). Por isso o commit foi entregue.

**Efeitos de `Report` que não são `Take` nem log (complementa 3.26):** duas bases novas, `static` locais, avançadas também no
esvaziamento: `astc_failures_reported` (total de falhas de alocação temporária do ASTC) e `mismatches_reported` (soma dos três
`binding_memo_mismatches`). Servem só ao alarme; a partida nova começa com a base no total do processo, então o resto da partida
anterior não dispara alarme. `report_number` é zerado em `BeginSession` e sobe só no relatório com janela.

**Procurado antes de construir:** `code-index.md` (nada que lesse a variável além de `ReadMode`; o analisador do `EDEN_LIST_DIAG` em
`list_diag/protocol.h` está preso ao protocolo dele e não serve), `log_budget.h` reaproveitado no commit 9, o harness de Stats-B1
ampliado (não criei outro), o executor `tools/common/catch2_executor.py` nas mutações, a busca do fmt 10 do próprio `run.sh`.

**Rodou (nuvem):**
- `back-stats-harness/run.sh`: 13 casos / 368 asserções em cada uma das 6 execuções (`-O2` e ASan+UBSan; ordem declarada e sementes 11 e
  12). `mutants.py`: controle 0 de 13; 13 de 13 mutações derrubadas por asserção (as 5 de Stats-B1 e 8 novas: `outside-skips-takes`,
  `alarm-ignored`, `perf-line-to-medium`, `no-header`, `no-error-line`, `mesh-line-always`, `parser-accepts-unknown` e `two-is-verify`
  no cabeçalho puro).
- `storage-cache-harness/run.sh` (com `1,verify`): 18 execuções, 28 casos cada, 1370 asserções desligado, 1377 ligado, 1324 com
  `verify` (as mesmas contagens de antes com `2`). `mutants.py` nas 6 mutações que dependem da conferência e nas 23 `report-*` (as que
  mexem no trecho extraído do relatório): 29 de 29 derrubadas, controle 0 de 28 nos modos `on` e `verify`. As outras mutações do
  harness não rodaram (não tocam código mudado).
- `test_perf_report.py`: 33 testes, OK (5 novos na classe `Levels`); mutações à mão, cada uma derruba teste: bloco sem cabeçalho,
  nota `outside` tirada, nota da saúde sem nível, `--summary` sem a linha, janela antiga de 33 linhas.
- `frame-stats-harness/run.sh` (inclui `work_outcomes.cpp`, `draw_end_outcomes.cpp`, `fence_wait_stats.cpp`): 75 casos / 5380
  asserções nos 3 builds. `mesh-state-harness/run.sh` (inclui `mesh_stats.cpp`): 11 casos / 98 asserções nos 3 builds.
- `perf_report.py` antes e depois sobre os **55 logs** de `docs/logs` (inclusive os três de `2026-11-14-carga-d1930fc`): saída sem
  `--summary` idêntica nos 55; com `--summary` a única diferença é a linha nova, `statistics level: not in the log (a build before the
  levels: every report line)` em 48 e `statistics level: statistics off (no report in the log)` em 7.
- `msvc-check db51249`: `13 file(s): 12 checked, 0 partial, 1 not checked, 0 failed; 0 finding(s)`; não conferido:
  `shared_translation.cpp` (falta `QObject`).
- `code_index.py --check`: 0 problemas.

**Não rodou / só o Windows confirma:** compilação MSVC real de `back_thread_stats.cpp`, `vk_pipeline_cache.cpp`, `buffer_cache.h`
(comentários) e `graphics_supervisor.cpp`; o `vibeden.ps1` (sem PowerShell na nuvem: mudança só por leitura; a junção `1,2` de
`base medio` é a mesma função das outras listas); numa rodada com `base`, a linha `Statistics on`, o cabeçalho e as 6 linhas; com
`base medio`, as 16; o `.info` com `statistics level`; a linha `Native image queued` rala e o total no fechamento. O harness não roda a
fiação em `vk_pipeline_cache.cpp` nem os chamadores.

**Lacunas locais decididas:** grupo sem grupo chamado `Ungrouped` (o X11 define `None` como macro); nomes das partes só em minúsculas,
com espaço aparado e parte vazia ignorada; o alarme de `Acquire fence waits` usa `quiet_bytes` e `quiet_batches` (os dois
"expected 0" de `fence_wait_stats.h`), não `quiet_image_bytes`; alarmes dos totais de processo por "subiu desde o último relatório";
`[Mesh] ... program` sem alarme (recusa já vai ao log por `NoteRefusal`); total do serviço AM só quando não é zero; `perf_report` pega o
bloco até o próximo cabeçalho ou o fim do log. Nenhuma condição de "Pare se" apareceu: os alarmes dos ajudantes não mudaram texto, a
seleção não é lida por draw, nenhum consumidor novo do texto apareceu.

### 3.32 Níveis e grupos: leitura do planejador e integração no `dev` (planejador, 2026-11-14)

- **SHAs no `dev`** (a entrega foi rebaseada sobre `3e19b3f`; os de 3.31 são os de antes): `58087a0` analisador puro,
  `aa03755` grupo, nível e alarme por linha, `0afcaea` cabeçalho e anúncio, `2ec480a` linha de mesh, `850c30f`
  `perf_report`, `a535f50` harnesses, `e356475` perfis e `vibeden.ps1`, `5de2afd` docs, `22a7234` linha do serviço AM,
  `4be408d` relato.
- **Leitura (verificado no diff):** `back_stats_selection.h` é puro e faz o que 3.29 fecha (níveis pelos dois nomes,
  vale o maior, parte desconhecida guardada para a linha de erro); `mode` sai da seleção com o mesmo significado, e
  `Enabled()`, `VerifyBindingMemos()` e `Stamp()` não mudaram; o `STATS_LINE` avalia os argumentos nos três ramos
  (esvaziamento, fora do nível, escrito), então todo `Take` roda em todo nível; `BeginSession` anuncia e dá erro para
  parte não reconhecida; a linha `[Mesh] ... program` decide uma vez por pipeline. **Rodado pelo planejador:**
  `back-stats-harness/run.sh` (13 casos, todas as execuções passam), `test_perf_report.py` (33 testes), `code_index
  --check` (0 problemas), e o `perf_report.py --summary` novo sobre a partida `101549`: 19,18 FPS e 16,83 µs por draw,
  os mesmos números do `.info` que a ferramenta antiga gravou, mais a linha `statistics level: not in the log`.
  Mutações, `storage-cache-harness`, `frame-stats`, `mesh-state` e `msvc-check`: do relato.
- **Fora do pedido, aceito:** os comentários de `buffer_cache.h` e `binding_memo.h` que diziam `=2` (ficariam errados).
- **Pontos para a revisão do diff:** `selection` é global não constante só para o harness; duas bases novas dentro do
  relatório (falhas de alocação do ASTC e divergências de memo), que o esvaziamento também avança; o contador da linha
  do serviço AM é um membro simples de `IVi2Session` (conferir que `QueueNativeImage` roda sob a trava do serviço); que o
  destrutor da sessão rode com o log vivo é dedução de um log.
- **Não rodou:** MSVC, jogo, PowerShell (a junção `1,2` no `vibeden.ps1` é só por leitura). **Sem parecer do papel
  revisor**, nem do desenho nem do diff: `inbox/reviewer.md`, item 30.

