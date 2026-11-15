# Registro de `speed-round.md`

Seções movidas de `docs/speed-round.md`, com o texto e os rótulos como estavam. Só consulta: o que vale hoje está no doc.

<!-- moved from docs/speed-round.md on 2026-11-14 by the bulk rule of tools/docs-check (reports, reviews, requests and readings that were not the last two of their item) -->

### V8.1 Leitura do perfil e do log da mesma partida (planejador, 2026-11-14; partida `112545`, `dev` `3e19b3fb`, Ocarina parado na sacada; `docs/logs/2026-11-14-speed-cf460d1/`, o perfil e o log; uma captura de 32,6 s, PDB casado)

Grau: **medido, uma captura**. O perfil só vê CPU em uso; espera bloqueada não aparece. Com o perfilador ligado a
partida deu 18,4 FPS, 2.315 draws por quadro.

- **Quem ocupa núcleo:** `CPUCore_0` 94% de um núcleo; `GPUBack` (a trás) 83%; `CPUCore_4` e `CPUCore_5` 78% e 74%;
  `GPU` (a frente) 49%; `VulkanWorker` 20%.
- **A frente e a trás quase não andam juntas.** 59% do tempo de CPU da frente é `GpuSplit::Drain` (ela gira esperando a
  trás). No log: a frente espera a trás 70% de cada segundo, em **16.720 drenos por segundo de `macro memory`
  (354 ms/s)** e **2.190 de `semaphore acquire` (321 ms/s)**; a trás fica ociosa 18,6% do tempo em 50.800 intervalos
  de 3,7 µs por segundo, que são as trocas de mão. O teto de ganho de tirar as esperas é a ociosidade da trás: de
  ~51 ms para ~42 ms por quadro (**hipótese de teto, ~20%**).
- **Dos acquires que drenam, metade não precisava:** `before the drain: ready 1136/s, word changed by the drain
  980/s`. Em 1.136 de 2.190 por segundo a palavra do semáforo já estava satisfeita antes do dreno.
- **A trás, por dentro (percentual do tempo de CPU da thread):** `RasterizerVulkan::Draw` 41,7% (espalhado:
  `ConfigureImpl` ~33% entre buffers, storage, views; nenhum item acima de 4%); compute 16,0% (o binding de storage de
  compute passou de 2,4% para 5,6% desde o perfil `084755`); clear 7,5%, quase todo em recriar alvo
  (`FindRenderTargetView` → `JoinImages` → apagar, criar e enviar imagem; era 1,6% na saída da cabana); upload inline
  5,6%. `GpuSplit::BackLoopImpl` tem 13,6% de tempo próprio: **é o giro de espera da trás, não custo por entrada do
  anel** (`perf-ledger.md` 8.3, verificado lá no log e no código; a primeira versão deste parágrafo dizia o contrário,
  **retirado**).
- **Um ponto quente localizado:** `MemoryManager::DeviceContiguousSize` 5,8% de tempo próprio da trás, mais a parte de
  `GpuToCpuAddress` que ele chama (58% de 4,1%): **~8% da thread de trás**, 99,65% chamado de
  `BufferCache::ComputeNativeStorageBinding` (o binding de storage nativo, 7.9).
- **Escritas de registrador repetidas** (linha D3 do log): das 1,72 milhão por segundo vindas de macros, 579 mil
  repetem o valor que o registrador já tem (34%); das 609 mil diretas, 160 mil (26%). Um só método, `0x586`, soma 292
  mil por segundo.
- **A thread principal do jogo:** em `CPUCore_0`, 64% é código do jogo (JIT), ~15% é leitura de relógio
  (`WallClock::GetCNTPCT`) e ~10% é leitura pelo caminho lento de página em cache da GPU. `perf-ledger.md` (seção 2,
  "Parado na saída da cabana", item 1, e 9.1) já olhou os dois: o relógio é um `rdtsc` com multiplicação e o custo é o
  jogo consultando; a frente nunca espera o jogo, então isso não limita o quadro hoje. **Retirado** o "parte disso é
  nossa" da primeira versão. O que mudou em quatro dias, nos cinco perfis guardados: o relógio foi de 4,3% para 10,7%
  desse núcleo (sem explicação; o jogo consulta mais com o quadro mais longo é hipótese).
- **Os cinco perfis guardados (2026-11-11 a 2026-11-14) dão a mesma forma:** giro da trás 14 a 17,5%, `Drain` 54 a 59%
  do tempo da frente, draw 37 a 42%, compute 12 a 17%. O que cresceu: `DeviceContiguousSize` (3,1 a 4,4% → 7,9%) e o
  clear nesta vista.


<!-- moved from docs/speed-round.md -->

### V10.5 Como motores e emuladores velozes tratam o mesmo problema (planejador, 2026-11-14, a pedido do usuário; pesquisa na web, seis buscas; grau: leitura de documentação e de relatos de quem fez, nada medido aqui)

- **Comando de draw guardado, invalidado por dependência (Unreal, desde a 4.22).** O comando de draw de malha estática
  é montado quando o objeto entra na cena e reaproveitado todo quadro; "todo dado lido ao montar é dependência do
  comando guardado; quando muda, o comando é invalidado". O que muda por quadro vai por buffers uniformes da cena,
  atualizados antes do draw, e não por comando refeito. O quadro vira uma travessia de comandos visíveis.
  (https://dev.epicgames.com/documentation/unreal-engine/mesh-drawing-pipeline-in-unreal-engine)
- **Renderizador sem estado, pacotes de draw e chave de ordenação (Molecular Matters, Stingray/Bitsquid, bgfx).** O
  draw é um pacote com tudo o que precisa (estado, recursos, geometria) mais uma chave; nada depende de estado
  global deixado pelo draw anterior. Dá reprodutibilidade e deixa trocar o backend ou a ordem sem tocar em quem emite.
  (https://bitsquid.blogspot.com/2017/02/stingray-renderer-walkthrough-3-render.html)
- **Dado por draw sem descritor novo (Granite, Wicked Engine, proposta do `VK_EXT_descriptor_buffer`).** Para o que
  muda a cada draw, a recomendação é push constants ou endereço de buffer em push constant; texturas por índice num
  conjunto bindless ligado uma vez. Push descriptors saem tão rápidos quanto descriptor buffer na NVIDIA, com código
  mais simples. (https://docs.vulkan.org/features/latest/features/proposals/VK_EXT_descriptor_buffer.html;
  https://themaister.net/blog/2019/04/20/a-tour-of-granites-vulkan-backend-part-3/;
  https://wickedengine.net/2021/04/bindless-descriptors)
- **Emuladores: rastreio de escrita por região com alça por consumidor (Ryujinx) e espelho de memória por proteção de
  página (shadPS4).** No Ryujinx cada buffer ou textura segura uma alça de região com a sua própria marca de sujo e um
  número de sequência que evita reconferir no mesmo draw; uma mudança posterior fez a conferência de sujo da textura
  **não consumir** a marca. No shadPS4: a consulta de sujo tem de ser barata porque acontece várias vezes por draw, e
  há caminho especial para uniform pequeno em página que a GPU não escreveu. São o "sinal que falta" de V10.2, feito
  de duas formas. (https://git.dawidpotocki.com/mirror/ryujinx/plain/Ryujinx.Memory/Tracking/RegionHandle.cs?h=1.1.352;
  https://shadps4.net/?p=180)

**O que isso sugere para o nosso desenho (hipótese de direção, não decisão):** (1) o draw persistente com lista de
dependências explícita é o padrão dos motores, e casa com "idempotente" e com "maleável": uma regra nova é uma
dependência nova; (2) o sinal de escrita deve ser **por consumidor e não consumível** (uma alça ou carimbo que cada
memo compara, em vez de um bit global que o primeiro leitor apaga); (3) uniform pequeno por push constant ou por
endereço de buffer evitaria a cópia por draw, mas muda o shader gerado: é a parte mais cara de adotar; (4) nada disso
dispensa a medida de V10.3: num emulador quem decide o draw é o jogo, e a taxa de repetição é do jogo, não nossa.


<!-- moved from docs/speed-round.md -->

### V10.4 Relato: a medida antes do desenho, seis dos sete itens (codador, 2026-11-14; `d21af9cd..f0a53f8d`)

```text
Item: V10.3. Commits: `d21af9cd` (cabeçalho puro e testes), `84c56d50` (item 5), `a493d769` (item 6), `923a8113` (item 1), `92fb43f3` (item 3), `bad9c134` (item 2), `f0a53f8d` (item 4) e o commit deste relato, branch `speed`, base `8a3b3bb2`. Relato: `speed-round.md` V10.4.
Harnesses: frame-stats-harness run.sh: 114 casos / 6.306 asserções em -O2, TSan e ASan+UBSan (15 casos novos `[draw-path-stats]`, 215 asserções; eram 99 casos); storage-cache-harness run.sh: 30 casos, 18 execuções verdes (1.444 / 1.490 / 1.497 asserções por modo, as mesmas de V8.4); test_perf_report.py 34 verdes.
Mutações: draw-path-mutants.sh 35 de 35 derrubadas por asserção, controle 0 de 15.
msvc-check: msvc-check: 17 file(s): 17 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s); 1 non-C++ file(s) out of scope (base `8a3b3bb2`).
Não compilou na nuvem: `vk_graphics_pipeline.cpp`, `vk_rasterizer.cpp`, os templates de `buffer_cache.h`, `memory_manager.cpp`, `maxwell_3d.cpp`, `gpu_split.cpp`, `dma_pusher.cpp`, `back_thread_stats.cpp` (todos com a sintaxe conferida pelo msvc-check; `BindGraphicsUniformBuffer` compila extraído no storage-cache-harness).
Só o Windows confirma: build MSVC; as seis linhas novas numa partida da sacada do Ocarina com EDEN_BACK_THREAD_STATS=1 e EDEN_TEXTURE_TABLE_STATS=1.
Custo esperado: com as estatísticas desligadas, uma leitura de Enabled() a mais por draw (ConfigureImpl), por cópia rápida de uniform, por upload de cbuf, por lote do FlushCaching e por InnerInvalidation; na frente, um desvio num bool do estado da frente por escrita de macro e por escrita direta do 3D. Com elas ligadas, hashes por draw (abaixo): os tempos dessa partida não valem como medida de velocidade.
Lacunas locais decididas: abaixo.
Parei por: item 7, lacuna de contrato (abaixo); o resto, fim da entrega.
```

**O que mudou (verificado no diff), por item.** Tudo atrás de `VideoCommon::BackStats::Enabled()`; nenhuma linha de log
existente mudou de texto; cada linha nova sai no `Report` de `back_thread_stats.cpp` logo depois da linha do mesmo assunto.
O cabeçalho puro é `video_core/draw_path_stats.h` (acumuladores e formatação de todas as linhas; testes em
`src/tests/video_core/draw_path_stats.cpp`, hospedados no `frame-stats-harness`, com `draw-path-mutants.sh`). O hash é o
`Common::CityHash64` (e `CityHash64WithSeeds` para encadear), que já estava na árvore e no próprio
`vk_graphics_pipeline.cpp` (`NoteHandleTableBytes`); não há XXH3 na árvore.

- **Item 5** (`84c56d50`), frente: `Maxwell3D::FrontWrite` passa a devolver o que fez com a escrita
  (`DrawPathStats::WriteOutcome`: fora da máscara enviada, fora da máscara descartada por repetição, executável enviada,
  executável deixada de fora pelo C-2, além dos registradores); o `emit` de `FrontRunMacro` conta as escritas de macro
  e as corridas (`MacroRuns`), `FrontCallMethod` conta as escritas diretas descartadas por repetição; tudo é publicado
  em atômicos relaxados (`shared.macro_writes`) no fim de cada macro e em `LeaveFront`. Trás: `GpuSplit::BackLoop` conta
  as entradas de método, escrita de macro e multi-palavra por motor (`ring_by_engine`), com a classe do motor achada num
  registro que a frente preenche em `DmaPusher::BindSubchannel` (`engine_registry`, 64 posições, atômicos relaxados).
- **Item 6** (`a493d769`): no mesmo laço, cada entrada de uma palavra do 3D (método e escrita de macro) recebe o seu
  tempo de parede menos o que disparou nesse tempo (`BackStats::TriggeredWork`: draws preparados, clears, compute, DMA,
  uploads inline e o sink de métodos consumido), por método (`method_costs`, 0x1000 métodos). **Sem amostragem (N = 1)
  e sem `Stamp()` a mais:** o laço já carimba toda entrada; o item lê dois contadores da trás e quatro atômicos depois
  de cada entrada. Viés: o que a entrada dispara e não tem contador próprio (por exemplo um `Finish`, um upload de
  imagem fora de draw) fica no tempo dela; uma entrada em que o `Report` zerou os contadores conta como não medida.
- **Item 1** (`923a8113`): no fim de `GraphicsPipeline::ConfigureImpl`, antes do `Mark(PostConfigure)`, o draw é
  comparado com o último draw **do mesmo pipeline** (`coherence_last`, membro do pipeline, 88 bytes, escrito só com as
  estatísticas ligadas). Campos: hash das palavras de handle (`HashDrawTextures`: fora dos blocos compactos, o índice
  TIC e o `blacklist` de cada view e o id resolvido de cada sampler; em cada bloco, os TICs, TSCs e pares distintos da
  tabela e o par de cada elemento), hash dos ids resolvidos (views fora dos blocos, samplers fora dos blocos, ids de view
  e de sampler dos blocos), hashes dos bindings de uniform, storage, vértice e índice (`BufferCache::HashDrawBindings`,
  novo, público: endereço de dispositivo e tamanho por estágio e posição dos uniform e storage habilitados, todos os 32
  de vértice, o de índice) e hash dos bytes que o uniform rápido copiou (encadeado em `BindHostGraphicsUniformBuffer`,
  tabelas raiz nativas incluídas; zerado no começo de `ConfigureImpl`). Épocas: `CommandMapGeneration`, `binding_epoch`,
  `BankGeneration`. "Pipeline igual ao do draw anterior" compara com o draw imediatamente anterior (ponteiro do
  pipeline), o resto com o uso anterior do mesmo pipeline.
- **Item 3** (`92fb43f3`): `ConfigureImpl` lê os spans `handles`, `resolve` e `push images` no começo (junto com o item
  1, a mesma leitura de `Enabled()`) e no fim, e soma a diferença em draws com tabela compacta ou sem (`table_split`).
- **Item 2** (`bad9c134`): `BindHostGraphicsUniformBuffer` conta as cópias da memória do jogo para o stream e as de
  tabela raiz nativa, com bytes; `BindGraphicsUniformBuffer`, em cada falta do memo, classifica pela primeira parte da
  chave que difere da guardada (`BindingMemo::StoredKey`, novo, só leitura) ou pelo binding mudado sob a mesma chave.
- **Item 4** (`f0a53f8d`): `MemoryManager::WriteBlockCached` (upload de cbuf) e `AccumulateInvalidation` (upload inline
  adiado; agora definida no `.cpp`) anotam a origem num `u8` do gerenciador; `FlushCaching` passa a origem do lote a
  `InnerInvalidation` por um `thread_local` (mesma thread, chamada síncrona); `InnerInvalidation` conta o lote por
  origem, por ter marcado uma imagem (`BankGeneration` subiu sob a trava da textura, que só `WriteMemory` mexe ali) e por
  ter faixa num buffer registrado (`IsRegionRegistered`, só leitura, sob a trava do buffer que já toma). O DMA não passa
  pelo acumulador; o cache de shaders não é perguntado.

**Item 7: parado (lacuna de contrato).** `OnCPUWrite` roda na thread do jogo sob `buffer_cache.mutex`
(`vk_rasterizer.cpp:1384-1393`, `buffer_cache.h:190`). O que diria "a escrita cai num uniform ligado" são os bindings
`channel_state->uniform_buffers`, e eles são escritos pela trás **sem** essa trava: `Maxwell3D::ProcessCBBind`
(`maxwell_3d.cpp:720`) chama `RasterizerVulkan::BindGraphicsUniformBuffer` (`vk_rasterizer.cpp:1200-1203`, sem trava),
que escreve `current` em `buffer_cache.h:393`, `:449` e `:453`. Ler isso de `OnCPUWrite` seria corrida de dados; o
`channel_state` também troca em `BindChannel`. Não há nada sob a trava que `OnCPUWrite` já tem que diga se a faixa é um
uniform ligado. Saída possível, que é decisão do planejador (dono e thread novos): o draw, que já segura as duas travas
o `PrepareDraw` inteiro, publicaria com as estatísticas ligadas uma cópia das faixas de uniform ligadas num membro do
cache de buffers guardado por `buffer_cache.mutex`, e `OnCPUWrite` a consultaria sob a mesma trava.

**Texto exato das linhas novas** (`<n>` é número; a ordem dos campos é a do código; os casos de
`draw_path_stats.cpp` conferem cada linha inteira):

1. Depois de `Back thread descriptors:` (item 1):
   `Draw coherence with the last use of the same pipeline (V10.3 item 1): draws <n>/s, of which a pipeline's first use <n>/s; the pipeline of the draw just before <n.n>% of the draws. Of the compared draws, equal: handle words <n.n>%, view and sampler ids <n.n>%, uniform bindings <n.n>%, storage bindings <n.n>%, vertex bindings <n.n>%, index binding <n.n>%, fast uniform bytes <n.n>%; every field <n.n>% (and the pipeline of the draw just before <n.n>%). Moved since that use: mapping generation <n.n>%, buffer cache epoch <n.n>%, texture bank generation <n.n>%; every field equal and no epoch moved <n.n>%`
   (as porcentagens depois de "Of the compared draws" são sobre os draws comparados, isto é, menos os primeiros usos).
2. Depois de `Native storage bindings (7.9.2):` (item 2), fora do bloco que o storage-cache-harness extrai:
   `Fast uniform copies (V10.3 item 2), per draw: from guest memory <n.nn> copies of <n> B; native root tables <n.nn> copies of <n> B. Uniform bind memo misses per draw by the first difference: nothing kept <n.nnn>, channel or address space <n.nnn>, mapping generation <n.nnn>, buffer cache epoch <n.nnn>, GPU address <n.nnn>, size <n.nnn>, binding changed since <n.nnn>`
   (a soma dos motivos é o `misses` de "uniform binds" da linha de storage; "B" é por cópia, a média).
3. Depois de `Back thread draw spans` (item 3):
   `Texture spans by compact table (V10.3 item 3, gate G1): draws with a compact table <n>/s, us per draw handles <n.nn>, resolve <n.nn>, push images <n.nn>; draws without <n>/s, us per draw handles <n.nn>, resolve <n.nn>, push images <n.nn>; share of the three spans in draws with a table <n.n>%; draws not measured <n>`
4. Depois de `Invalidation batches:` (item 4):
   `Flush caching batches by origin (V10.3 item 4): <n>/s; only constant buffer uploads of one word <n>/s, only of several words <n>/s, of both <n>/s, only deferred inline uploads <n>/s, constant buffer and inline <n>/s, no origin noted <n>/s; additions: constant buffer uploads of one word <n>/s, of several words <n>/s, deferred inline uploads <n>/s; batches that marked an image <n>/s, with a range on a registered buffer <n>/s, neither <n>/s (the shader cache is not asked)`
   ("uma palavra" é um `WriteBlockCached` de até 4 bytes, não o método; os lotes contam também os vazios, que a linha
   `Invalidation batches` deixa de fora).
5. Depois da linha D3 `Register writes applied to the 3D engine` (item 5, frente):
   `Front macro writes, 3D engine (V10.3 item 5): macros <n>/s, <n.n> writes each; not executable sent <n>/s, not executable left out as repeats <n>/s, executable sent <n>/s, executable left out by the instance loop <n>/s, past the registers <n>/s; runs of not-executable writes sent <n>/s, <n.nn> writes each, longest <n>; by length 1: <n>/s (<n.n>% of the writes), 2-3: …, 4-7: …, 8-15: …, 16-31: …, 32+: <n>/s (<n.n>% of the writes); command stream writes left out as repeats <n>/s`
6. Depois de `Back thread ring (% of wall time, entries/s)` (itens 5 e 6, trás):
   `Back thread ring by engine (V10.3 items 5 and 6), method / macro write / multi-word entries and % of wall time: 3D <n>/s / <n>/s / <n>/s <n.n>%; compute …; DMA …; 2D …; other engines …; engine not known …. 3D single-word entries without what they trigger (draws, clears, compute, DMA, inline uploads, the method sink): <n>/s, <n> ns each, <n.n>% triggered work, not measured <n>; most time, method: entries, ns each, % triggering: 0x<hex>: <n>/s, <n>, <n.n>%, …` (até oito métodos; `none` sem nenhum; ` (and <n> past the table)` quando houver; ` (engine registry full: later engines are not known)` no fim se o registro encher).

Nenhuma delas casa com os padrões do `perf_report.py` (conferido: as seis linhas dos testes contra os 66 padrões da
ferramenta, `HEALTH` e os de relatório, sem casamento).

**`EDEN_TEXTURE_TABLE_STATS=1` (não mexido; para o roteiro da rodada).** `CompactTextureStats::Report`
(`texture_cache/compact_texture_table.h`), a cada 4 s, três linhas: `Texture tables:` (draws/s, draws com tabela/s,
arrays de buffer e de cbuf reaproveitados em % e por segundo, elementos, pares e views únicas por draw com tabela);
`Texture banks:` (views reaproveitadas em % e as faltas por motivo: nova, tabela, geração, entradas, não guardada,
retentativas; samplers e descritores reaproveitados, patches; samplers únicos, prepares de alias e bytes de snapshot por
reuso); `Draw path:` (faixas virtuais reaproveitadas, draws sob renderização condicional do host, pulados por condição
avaliada na CPU, escritas seguradas do jogo em regiões e lotes por segundo).

**Lacunas locais decididas.**

1. Um cabeçalho puro só para os seis itens (`draw_path_stats.h`), num commit próprio antes da fiação; a formatação usa
   o `ShaderBuildStats::Fixed` (reaproveitado). O `RegisterWrites::Table` (D3) foi achado e não serviu para o custo por
   método: conta uma grandeza só e é do D3; a ordenação dos mais caros de `MethodCosts` repete a dele.
2. Item 1: o TSC dos elementos soltos entra pelo id do sampler resolvido (o draw não guarda o índice TSC deles); o
   sampler é então também parte do hash de bancos. Ponteiro de pipeline reaproveitado depois de destruído seria lido
   como o mesmo pipeline (raro; declarado).
3. Item 5: uma corrida é a sequência de escritas fora da máscara **enviadas** por uma macro; uma escrita executável
   enviada e o fim da macro a fecham; as não enviadas (repetição, C-2, além dos registradores) não a fecham nem a
   aumentam (não entram no anel). Só as macros do 3D na frente; as de compute aparecem só por motor na linha do anel.
   As repetições de escritas diretas são publicadas com a macro seguinte (ou no `LeaveFront`).
4. Item 5, motores: sem RTTI no build (`/GR-`, `-fno-rtti`), a classe do motor vem de um registro preenchido em
   `BindSubchannel` (atômicos relaxados, só com as estatísticas); um motor que a trás vê antes do registro, ou depois de
   o registro encher, conta como "engine not known". `BeginSession` limpa o registro, o anel por motor, os custos e a
   coerência.
5. Item 4: "upload de cbuf por método" virou uma palavra contra várias (pelo tamanho do `WriteBlockCached`), não o
   método do 3D, que o gerenciador de memória não vê.
6. Item 2: a linha nova fica fora do bloco da linha de storage porque o `storage-cache-harness` extrai aquele bloco como
   está (a primeira versão, dentro dele, quebrou o harness; movida).

**Custo da medida com as estatísticas ligadas (declarado, não medido).** Por draw: o `CityHash64` das palavras de handle
(cresce com os elementos das tabelas compactas: quatro vetores por bloco), dos ids resolvidos e dos quatro grupos de
bindings, e o dos bytes de cada cópia rápida de uniform; uma comparação de 7 campos e 3 épocas. Por entrada do anel:
seis leituras e uma linha da tabela de métodos. Por escrita de macro na frente: um contador; por macro, ~30 adições
atômicas. O custo dos hashes cai no span `post configure` (e o dos bytes de uniform em `stage buffers`): os tempos e
os spans dessa partida não valem como medida de velocidade nem como comparação com `105948`.

**O que não rodou e por quê.** A fiação nos oito arquivos acima não tem caso (só o msvc-check e, para
`BindGraphicsUniformBuffer`, o storage-cache-harness): compilam só no Windows. O `command-list-harness`, que extrai
`dma_pusher.h` e `gpu_split.h`, não compila desde `84c9e69c` (preexistente, V1.3) e não foi rodado. Nenhuma partida.
