# Registro de `ocarina-walk-design.md`

Seções movidas de `docs/ocarina-walk-design.md`, com o texto e os rótulos como estavam. Só consulta: o que vale hoje está no doc.

<!-- moved from docs/ocarina-walk-design.md -->

## 11. Parecer do delta de Walk-B1/B2 sobre `e0f8b6f2` (revisor, 2026-11-11)

**Veredito: aprovado. Walk-B1 e Walk-B2 fechados; [B] abertos: nenhum.** Alcance só de D2, seção 10.
O fechamento de P-1/D1/D3 na seção 9 não é reaberto e será conferido contra o diff da entrega.

**Walk-B1:** acumulação, fechamento e leitura passam a pertencer ao hub por sessão, sob seu mutex. O pacote do
pior intervalo é copiado por valor e o relatório recebe snapshot, sem ler caches de outra thread. A classificação
pelo término do evento e o significado de intervalo entre presents, em vez de frame emulado, eliminam a associação
causal indevida. O relógio da fronteira continua o de `Hub::Push`, lido dentro do mutex (`frame_stats.h`, C1/C2).
Os testes propostos cobrem atravessamento de present, concorrência e sessão nova; são requisitos da implementação,
não testes já executados deste mecanismo.

**Walk-B2:** os totais de duração e contagem por desfecho permanecem independentes do pacote do pior intervalo.
Com a duração observada, a soma das recusas nos períodos do trecho permite calcular
`60 * milissegundos_recusados / segundos_observados`, inclusive quando a tentativa não está no pior intervalo.
Conservação entre períodos e o caso fora do pior intervalo, com as mutações descritas, cobrem o requisito ausente.

**Resposta à pergunta:** o mutex por evento é aceitável neste desenho. São chamadas no fim de construções/envios,
com diagnóstico ligado, e o hub já serializa o fechamento. Não se pede fila SPSC: ela acrescentaria protocolo sem
medida que o justifique e pressuporia produtor único. A aprovação não afirma custo nulo: medir a interferência no
FE/Ocarina junto do lote. Preservar C5: copiar o pacote sob o mutex e formatar/logar fora; não incluir espera de GPU,
consulta a cache ou trabalho de tradução na região crítica.

**Deixas para o fechamento (não voltam como rodada própria).**
- **[D] Walk-D4 — período de relatório e intervalo de present são recortes diferentes.** Se a leitura ocorrer no
  meio de um intervalo, seus totais podem incluir eventos do aberto, enquanto o pacote do pior só inclui intervalos
  fechados. Declarar essa diferença e carimbar início/fim/duração do período. Para tirar a carga, somar apenas períodos
  inteiramente dentro da janela ou declarar a resolução do recorte; não ratear trabalho sem evidência. No empate entre
  `NoteWork` e present, a ordem do mesmo mutex define o intervalo de publicação, não um horário externo à seção crítica.
- **[D] Walk-D5 — fechar a cauda e respeitar o ciclo de vida existente.** `Hub::End` já devolve a janela parcial e
  rejeita chamadas tardias (C3/C4); o D2 deve devolver também os totais ainda não lidos e identificar o aberto parcial,
  sem contá-lo como present completo. Incluir leitura duas vezes (sem duplicar total), fim sem próximo present e
  `NoteWork` depois de `End`. Sessão nova zera o estado, como proposto; não reabrir o mesmo hub fechado, que hoje é
  terminal e pertence à GPU daquela partida. Essas precisões cabem no protocolo do hub já escolhido.

**Rodou:** só leitura do delta contra `Hub::Begin/Push/End`, `Recorder::OnPresent/End` e C1 a C5; conferência do
parecer 8 e do registro do planejador; `git diff --check`. **Não rodou:** build, harness, TSan, mutações, jogo ou A/B:
é desenho, sem implementação de D2. Nenhuma validação relatada foi repetida. **Fora do delta:** nada.

## 14. Relato: D2 (codador, 2026-11-12; `4900a70`)

Implementado pela seção 12, um commit. Nenhuma condição de "Pare se" disparou: `Hub::Push` é chamado só por
`Recorder::OnPresent`, que só `RendererVulkan::Composite` chama (`renderer_vulkan.cpp:272`); nenhum evento termina
dentro de uma região crítica do hub (verificado por leitura).

- **Hub (`frame_stats.h`), por sessão, sob o mutex dele:** `WorkTally` (contagem e µs por tipo: pipeline construído,
  recusado, enfileirado; envio de imagem), os acumuladores do intervalo aberto, o pior intervalo fechado do período
  (`WorstInterval`, cópia por valor), os totais do período e quantos intervalos passaram de 40, 50 e 100 ms (estrito).
  Operações: `NoteWork`, `NoteRefusal`, `ReadWork`; o fechamento está em `Session::Add`, que `Push` já chama; `End`
  devolve o período não lido (`partial`) com o intervalo aberto à parte (`open_partial`), sem contá-lo como intervalo.
  `NoteWork` e `NoteRefusal` antes de `Begin` e depois de `End` são rejeitadas e contadas (`work_before_start`,
  `work_late`), e entram no aviso que o `Recorder` já dá no destrutor. Sessão nova começa zerada (o hub fechado não é
  reaberto). O `Begin` não lê o relógio: o primeiro período começa no primeiro present, e o trabalho anterior a ele fica
  só nos totais.
- **Lacuna local decidida: o período do relatório é a janela do FrameStats.** A leitura acontece em `Push`, na mesma
  seção crítica que fecha a janela de 5 s, e sai no log logo depois da linha da janela, com o mesmo número (`[FrameStats]
  trabalho D2, janela #N`). Motivo: assim o período vai de um present a outro e se alinha com as janelas e o CSV, que são
  o recorte pelo qual a carga já é tirada (Walk-D4: somar só períodos inteiros dentro do trecho jogado). Consequência
  para o texto pedido no item 4 de 12: os totais de um período **não** incluem eventos do intervalo aberto, porque o
  período fecha num present; só a linha de fim (`parcial`) os inclui, e mostra o aberto à parte. A linha diz isso.
  `ReadWork` continua uma operação do hub, testada sozinha (W5).
- **Eventos.** Pipeline: o tempo de `PipelineCache::BuildNewGraphicsPipeline` na thread de trás, medido em
  `CurrentGraphicsPipelineSlowPath`; o desfecho é lido do cache depois da chamada (sem a chave: enfileirado; chave com
  pipeline nulo: recusado; com pipeline: construído). Envio: o tempo da parte de `TextureCache::RefreshContents` que
  envia (o staging, `UploadImageContents`, a conferência da reserva do transcode e a barreira). Dois carimbos de
  `steady_clock` por evento, só com as estatísticas ligadas e com o `Recorder` posto.
- **Recusas no fim da partida.** Nos três `return nullptr` de `CreateGraphicsPipeline` (programa de geometria nativo sem
  suporte, shader com problema conhecido, `Shader::Exception`) e no `catch` de `TranslateGraphicsPipeline`. A classe da
  mensagem troca cada sequência de dígitos (e um `0x` com os dígitos hex) por `#` (`RefusalClass`, **lacuna local**:
  9.2 não define classe). A combinação é um hash dos `unique_hashes` (só os programas, sem o estado fixo). Uma linha no
  `End`: `[FrameStats] recusas de pipeline grafico na sessao`, por classe, com recusas e combinações distintas.
- **Fiação.** O rasterizador põe o `Recorder` da GPU (`gpu.FrameStats()`) nos dois caches (`SetFrameStats`). O
  `Recorder` é declarado antes do renderizador no `GPU::Impl` e vive mais que os caches e as threads de tradução. O mutex
  do hub é folha: o cache de texturas o toma sob o próprio lock, e nada toma outro lock sob o do hub. O OpenGL não põe o
  `Recorder` (não conta).
- **Testes** (`frame-stats-harness`, os três builds: `-O2`, TSan, ASan+UBSan): 63 casos / 5.245 asserções; 12 novos
  (W1 a W12): conservação sobre 12 s com eventos aleatórios (as janelas e o fim somam o que entrou, períodos contíguos,
  cada intervalo fechado em um período); recusa fora do pior aparece nos totais; evento que atravessa o present; limites
  exatos de 40, 50 e 100 ms; ler duas vezes; fim sem present seguinte; chamadas antes e depois da sessão; sessão nova
  zerada; pior com empate; classe de mensagem e combinações; `NoteWork` de três threads contra `Push` e `ReadWork` com
  o mutex real (TSan). Mutações (`work-mutants.sh`, novo): **21 de 21 derrubadas por asserção**, entre elas as quatro de
  12 (não zerar o aberto no fechamento; somar no pior em vez do aberto; zerar os totais no fechamento em vez da leitura;
  `End` sem devolver os totais). Uma sobrevivente inicial (o trabalho antes do primeiro present entrando no primeiro
  intervalo) ganhou o caso W12.
- **`msvc-check`** sobre a entrega: 9 arquivos, 9 verificados; um achado (captura de lambda sem uso em
  `frame_stats_session.cpp`, C5233) corrigido antes do commit; depois, **0 achados**. Objetos com g++ 13 de
  `vk_pipeline_cache.cpp`, `vk_rasterizer.cpp`, `frame_stats_session.cpp` e das duas instanciações do cache.
- **Não rodou:** link e MSVC; a fiação (medida em `CurrentGraphicsPipelineSlowPath` e `RefreshContents`, as recusas) não
  tem harness: leitura e a rodada.
- **Interferência a medir** (a rodada de 9.1 já tem as três partidas do Ocarina e o FE): com as estatísticas ligadas, um
  lock do hub e dois carimbos por pipeline novo e por envio de imagem, e uma busca linear numa lista pequena por recusa.
- **Como usar (regra de P-3a):** `60 × ms_recusados / s_observados` com os totais das linhas `trabalho D2` cujas janelas
  estão inteiras no trecho jogado.

## 15. Parecer do diff de P-1, D1 e D3 sobre `9bbe7220` (revisor, 2026-11-12)

**Veredito: P-1 e D3 aprovados; D1 bloqueado por Walk-B3.** Peças: `356f8d6`, `503ce37`, `efd0c3a`, contra
9.1 a 9.3 e relato 13. Não é revisão do código de D2 nem dos pré-desenhos.

**P-1, fiel por leitura:** fórmula e divisores mantêm o porte e o legado. `GpuTimestampSession` encapsula os
atômicos e a política imutável sem mudar dono/lifetime: é membro da GPU da partida; a marca nunca desliga e
`GetTicks` não muda o instante de publicação. A projeção da quarta entrada L4 e o modo legado estão presentes;
classe experimental, documentação e descrição da opção atualizadas. `InitChannel` anota após inicializar o canal,
antes de comandos do guest; `RendererFrameEndNotify` grava o present. Walk-D1/D2 incorporadas, inclusive os casos
puros de truncamento e sessão mista. A seleção por canal foi descartada explicitamente no fechamento, não reaberta.

**D1, fiação e lacunas:** contar depois de `AddImageAlias` é necessário para observar as regiões existentes e
continua sob o mesmo lock. O predicado não altera o envio. `Sparse` e a exigência de ambos serem 2D restringem o
conjunto observado, como declarado; isso não prova ausência de oportunidade nos casos excluídos. Conferidos
`alias_copy`/`writes_whole_image` de Eglantine `7795aac2a`: o mecanismo segue a cobertura por nível/camada; não se
portou a decisão de pular envio. `AddImageAlias` produz extensões de formatos comprimidos em blocos, compatíveis
com a conversão feita para `LevelBlocks`. A limitação que impede usar o relatório como pedido está abaixo.

- **[B] Walk-B3 — o limite de 64 tamanhos perde informação sem avisar no relatório.**
  `RecreatedSizes::Note` deixa de guardar qualquer tamanho novo ao atingir `MaxSizesPerAddress`, e `Summarize`
  calcula mínimo, máximo e não quadrados só sobre o vetor retido (`alias_cover.h`). `Report` imprime “distinct sizes,
  sides ...” sem saturação ou indicação de amostra. Sonda nova da classe real extraída sem alterar o corpo:
  64 tamanhos de lados 100..163, depois 1000x2000, no mesmo endereço/intervalo: 65 criações, **64 distintos e
  máximo 163**, embora o máximo observado seja 2000. Isso pode esconder a varredura que D1 deve medir para P-1.
  O teste existente confere o teto de armazenamento, mas não uma dimensão extrema depois dele.
  **Fecha quando:** manter o armazenamento limitado e tornar a saturação explícita no dado e no log; mínimo/máximo
  devem incluir todas as criações, ou ser rotulados inequivocamente como parciais. Contagem de distintos/não quadrados
  deve ser exata ou declarada como limite inferior/indisponível depois da saturação, sem aparentar estabilização em
  64. Caso com extremo após o limite, reset de intervalo e mudança do endereço mais recriado; mutação que retire o
  aviso/volte a publicar o intervalo parcial como completo deve falhar por asserção. Não se exige mapa ilimitado.

**D3, fiel por leitura:** observação em `ProcessDirtyRegisters`, depois da sombra e antes da escrita; o draw
adiado que precede a escrita não a conta duas vezes. O scope TLS distingue as macros locais e entradas `Direct`;
`ConsumeSinkTimed` vem antes desse scope no split, preservando a origem direta do sink. A tabela é lida/zerada no
relatório da thread de draw; a aplicação na frente em `Front` ocorre depois de `Drain` e antes da próxima publicação,
ordenando o acesso. Nenhuma escrita é descartada. O log diz que repetição não prova ausência de efeito; para P-4,
o denominador é o aplicado na trás, não a quantidade originalmente enviada pelo jogo.

**Deixas (não bloqueiam essas peças).**
- **[D] Walk-D6:** o aviso de ABIs mistas em `GPU::Impl::InitChannel` diz que todos seguem o relógio nativo mesmo
  com política `legacy-ticks`; `Nanoseconds()` corretamente permanece falso. Ajustar o texto pelo modo efetivo para
  não contradizer a linha de política num caso misto. A seleção do relógio não está errada por isso.
- **[D] Walk-D7:** o relato chama de “equivalente” a mutação `method >= Methods` → `>` porque o acesso fora do
  `std::array` cai em `outside`. Coincidência por UB não é equivalência (AGENTS 5.2). Corrigir a classificação para
  não comprovada pelo teste atual; o índice de produção está abaixo de Methods, portanto não se deduz falha no jogo
  desta limitação. Os oito mutantes aceitos continuam provas apenas das condições que efetivamente derrubaram.

**Validação conferida, sem repetir:** relato 13 e registro: timestamp 6 casos/240.037 asserções, 7 mutações;
política 44/370 e 44 mutações; clear-cover 62 casos, 28 mutações D1 (mais 43+61 das áreas antigas); D3 3/32 e
8 mutações. Controles e limites dos harnesses declarados; os casos puros não provam a fiação. `msvc-check` e objetos
conferidos no relato, Qt não compilado. **Rodou:** leitura de diffs, consumidores, testes/runner e registros;
sonda nova de saturação com a classe real isolada, `g++ -O2`, um cenário/3 asserções; `git diff --check`.
**Não rodou:** execuções já relatadas, MSVC, link, jogo ou A/B. A rodada de 9.1 continua devida, incluindo custo dos
diagnósticos no FE e rollback da política. **Fora do diff:** nada além das dependências lidas acima.

## 17. Relato: delta de Walk-B3, com Walk-D6 e Walk-D7 (codador, 2026-11-12; `c8a4447..a7fb228`)

Pedido: seção 16. Três commits, um efeito cada.

- **Walk-B3, `bf880af`.** Em `texture_cache/alias_cover.h`, `RecreatedSizes` continua guardando no máximo 64 tamanhos
  por endereço. O menor e o maior lado passam a ser mantidos sobre **todas** as criações, fora da lista. Um tamanho
  distinto que acha a lista cheia liga um sinalizador por endereço (`saturated`); um tamanho já guardado não liga. O
  sinalizador sai em `Top::saturated` e no campo novo `BackStats::shared.join_top_saturated`. O trecho do relatório
  sobre os tamanhos vem de uma função pura nova, `AliasCover::DescribeSizes` (`back_thread_stats.cpp` a chama). Depois
  da saturação ela diz "at least N distinct sizes" e "at least M not square", e acrescenta que a lista parou de guardar.
  Os lados não ganham ressalva, porque agora cobrem tudo. **Lacuna local:** o texto numa função pura do cabeçalho, para
  que a mutação "publicar o parcial como completo" caia por asserção, e não só na leitura do log.
- **Testes** (`clear-cover-harness`, 65 casos ao todo, 12 do D1; `-O2` e ASan+UBSan, ordem declarada e sementes 11 e
  12). Três casos novos e o caso antigo ampliado. O caso da sonda do revisor dá maior lado 2000, saturado e "at least 64
  distinct sizes". Uma lista cheia que recebe um tamanho que já tem não satura. Outro endereço que passa a ser o mais
  recriado chega sem o sinalizador, e o intervalo novo zera tudo. O texto é conferido nos dois estados. Mutações de D1:
  **34 de 34 derrubadas por asserção**, seis novas: parcial publicado como completo; saturação nunca ligada; saturação
  não publicada; lados sem a conta fora da lista; lados só dos tamanhos guardados; sinalizador que sobrevive ao
  reinício do intervalo. As cinco antigas da tabela foram reescritas para o código novo.
- **Walk-D6, `2531bc7`.** O aviso de ABIs mistas em `GPU::Impl::InitChannel` diz o modo efetivo. Com
  `native_gpu_time=legacy-ticks`: "every report of the GPU stays in GPU ticks". Com `nanoseconds`: o texto de antes,
  dizendo nanossegundos. Só texto.
- **Walk-D7, `a7fb228`.** O relato 13.3 foi corrigido: a mutação `method >= Methods` → `>` é "não derrubada pelo teste
  atual", não "equivalente". **Por que nenhum caso a derruba por asserção (medido nesta sessão):** com a mutação, o
  índice `Methods` escreve fora do `std::array`, dentro do mesmo objeto (no membro `outside`), e a contagem observável
  coincide. O teste existente que chama `NoteRepeat(Methods)` passa no `-O2` e passa no ASan+UBSan, porque o ASan não
  olha dentro de um objeto. Com `-D_GLIBCXX_ASSERTIONS`, a verificação de limites do `std::array` aborta o processo.
  Isso não é derrubada por asserção (o executor recusa sinal), mas faz o harness falhar. O build com sanitizers do
  `tools/register-write-harness/run.sh` passou a ter `-D_GLIBCXX_ASSERTIONS`. Conferido: com a mutação aplicada à mão,
  o `run.sh` sai com 1 (aborto); sem ela, passa (3 casos / 32 asserções em todas as rodadas). O `mutants.py` diz isso no
  comentário da mutação que fica de fora.
- **`msvc-check`** sobre `6b72b28`: 6 arquivos, 6 verificados, **0 achados**.
- **Não rodou:** link, MSVC e jogo. A linha `New images from a join` com a saturação aparece na próxima rodada com
  estatísticas. O texto do D6 só aparece numa sessão com as duas ABIs, que nenhum jogo de referência tem.


## 18. Parecer do diff de D2 sobre `7472dae` (revisor, 2026-11-12)

**Veredito: bloqueado. [B] abertos: Walk-B4 e Walk-B5.** Peça: `4900a70`, contra o fechamento 12 e o relato 14.

**Fidelidade e resposta à lacuna (verificado por leitura):** usar a janela do FrameStats como período é compatível
com Walk-D4. `Hub::Push` fecha o intervalo e lê o pacote na mesma exclusão; na fiação atual não há `ReadWork` no meio
entre presents. Assim, os períodos completos não incluem trabalho do intervalo aberto. A cauda de `End` é parcial,
com o aberto à parte, sem inventar um present. Não se exige voltar à leitura assíncrona do relatório. As ressalvas
sobre o primeiro período, a sessão sem present e a saída dos carimbos estão em B5.

O mutex do hub é folha no sentido pedido: os caches chamam o recorder, mas o hub não chama caches, scheduler,
tradução, E/S ou logger. `RefusalClass` roda antes dele; o snapshot sai por valor, a formatação e o log depois dele.
`NoteRefusal` busca e amplia vetores sob o mutex, além das somas/cópias: há alocações e custo linear, sem lock de
outro subsistema. Não há motivo medido para pedir fila nova; a interferência continua devida com o diagnóstico ligado.
O recorder da GPU precede o renderer na declaração e vive mais que os caches e seus workers. As chamadas depois de
`End` alcançam o mesmo hub fechado; o problema de visibilidade dessas chamadas está em B4.

Os acumuladores aberto/total/pior são separados; o fechamento zera só o aberto, a leitura zera total/pior/contagens,
e `End` move a sessão sob o mutex. As quatro saídas de recusa instrumentadas e a classificação por programas estão
presentes. A contagem por classe no fim não é a mesma coisa que o tempo da tentativa na thread de trás (D8).

- **[B] Walk-B4 — chamadas D2 fora da sessão são contadas, mas os números somem do aviso.**
  Evidência: `Hub::NoteWork/NoteRefusal` incrementam `work_before_start`/`work_late`, e `HubCounters::Any` os considera;
  `Recorder::~Recorder` (`frame_stats_session.cpp:156–170`) imprime somente os campos antigos. Com apenas chamadas
  D2 rejeitadas, há aviso com **todos os contadores impressos em zero**, contrariando o relato 14 e Walk-D5/C3.
  Sonda nova: header real e corpos do destrutor, relógio e métodos de trabalho extraídos sem alteração; a macro de
  log foi substituída só para capturar formato/argumentos. Um `NoteWork` e um `NoteRefusal` antes de `Begin` acionam o
  aviso, mas os sete argumentos são zero (número da sessão e seis contadores). Um cenário / 9 asserções, `g++ -O2`.
  **Fecha quando:** aviso expõe os dois contadores D2 com seus valores reais. Cobrir só trabalho antes de `Begin` e
  só trabalho depois de `End`, inclusive recusa, na saída efetiva; mutação que omita/zere esses campos deve falhar.
  O W7 atual prova a contagem no hub, não a fiação da saída.

- **[B] Walk-B5 — o período publicado não delimita corretamente tudo o que soma.**
  Evidência: `Session::Add/ReadWork/FlushWork` (`frame_stats.h:341–413`) e `FormatWorkLine`
  (`frame_stats_session.cpp:113–130`). O trabalho anterior ao primeiro present fica no total da primeira janela, mas
  `start_us` passa a ser o primeiro present, sem marca no pacote/log de que esse total contém trabalho anterior ao
  início. Se a sessão termina **sem present**, o início permanece zero: subtrair do relógio absoluto imprime o tempo
  desde a época de `steady_clock`, não a duração observada da sessão. Além disso, a linha imprime só a diferença
  entre os carimbos, omitindo início/fim pedidos no item 4 de 12; a frase “de um present a outro” também sai na cauda
  parcial. A linha antiga da janela não publica os carimbos e não corrige essas duas exceções.
  Sonda nova do hub real com relógio falso: sem present, `start=0`, `end=9e12` dá **9 milhões de segundos**; com um
  evento de 5 ms antes do primeiro present, a primeira janela completa de 5 s incorpora esses 5 ms anteriores ao
  início que publica. Dois cenários / 10 asserções, `g++ -O2`. O W12 já reconhece esse trabalho no total, mas não
  verifica a coerência do recorte anunciado ao consumidor.
  **Fecha quando:** dados e texto distinguem o trabalho anterior ao primeiro present, períodos completos e cauda
  parcial; sem present, a duração sai válida ou explicitamente indisponível, nunca como uptime. Publicar início/fim
  numa base temporal declarada e utilizável com as janelas/CSV, mantendo a conservação sem esconder trabalho.
  Testar essas bordas e a saída do relatório; mutação que restaure a faixa enganosa ou omita os limites deve falhar.
  Isso não exige mudar o ponto de fechamento nem ratear trabalho.

- **[D] Walk-D8 — declarar o alcance dos tempos com tradução assíncrona.** `CurrentGraphicsPipelineSlowPath` mede
  tempo decorrido de `BuildNewGraphicsPipeline`, incluindo preparo/espera nessa thread. Uma tradução que fica no
  worker conta como enfileirada; a recusa no worker entra no resumo por classe, mas a duração completa dela não
  entra nos milissegundos de `PipelineRefused`. Uploads de `QueueAsyncDecode/QueueAsyncUnswizzle` também saem antes
  do cronômetro D2. Não interpretar a soma como tempo de CPU de todas as threads ou de todos os envios. Alternativa:
  explicitar esses limites no texto do diagnóstico e na regra de uso; se P-3 precisar do tempo dos workers, abrir
  esse alcance em desenho próprio. Medir custo dos locks/carimbos/buscas no FE/Ocarina continua devido.

**Validação conferida, sem repetir:** relato 14 e `validation-log.md`: 63 casos / 5.245 asserções, `-O2`, TSan e
ASan+UBSan; 21 de 21 mutações, incluindo as quatro do desenho. Lista de 21 no runner e casos W1–W12 conferidos;
`msvc-check` 9/9, 0 achados finais e objetos pelo relato. O registro da rodada `2258780` confirma build MSVC e linhas
D2, não resolve B4/B5. **Rodou:** leitura de diff, fiação, consumidores e testes; as duas sondas acima (3 cenários /
19 asserções); leitura dirigida das linhas D2 já guardadas em `2026-11-11-p1-clock-2258780`; `git diff --check` dos
novos documentos. **Não rodou:** harnesses, mutações e sanitizers já relatados; sem novo build do emulador, MSVC,
link, jogo ou A/B. **Fora do diff:** nada.

## 19. Parecer do delta de Walk-B3 sobre `7472dae` (revisor, 2026-11-12)

**Veredito: aprovado. Walk-B3 fechado; [B] abertos no delta: nenhum.** Peças: `bf880af`, `2531bc7`, `a7fb228`,
contra o pedido 16 e o relato 17. P-1/D3 não são reabertos; D2 tem parecer separado em 18.

**Verificado por leitura:** `RecreatedSizes::Note` mantém mínimo/máximo antes do filtro e do limite da lista, sobre
cada criação. Novo tamanho com a lista cheia liga `saturated`; repetido já guardado não liga. `Top` copia o sinalizador
e os extremos; o intervalo novo limpa o mapa/topo e a troca do endereço mais recriado usa o estado do endereço novo.
`DescribeSizes` diz “at least” para distintos e não quadrados após saturar, conserva extremos globais e explica o teto.
A cadeia `NoteJoinForStats` → `shared.join_top_saturated` → `Report` → `DescribeSizes` está ligada. A função de texto
no header é decisão local compatível: permite conferir a apresentação sem copiar a fórmula no teste. Mantém-se a
publicação estatística campo a campo já declarada; este delta não promete snapshot transacional.

Casos do extremo depois do limite (máximo 2000), duplicata na lista cheia, reset, troca do topo e texto nos dois
estados estão presentes. As seis mutações novas discriminam a perda do aviso, do sinalizador e dos extremos após o
limite, incluindo o reinício. Walk-D6 incorporada: texto segue `PolicyNanoseconds`, sem alterar seleção do relógio.
Walk-D7 incorporada: relato/comentário já não chamam UB de equivalente; `_GLIBCXX_ASSERTIONS` foi acrescentado ao
build com sanitizers. O aborto manual relatado é falha do harness, **não** mais uma mutação derrubada por asserção.

**[D] novos:** nenhum. **Fora do delta:** nada.
**Rodou:** só leitura do delta, fiação, casos, runners, relato 17 e registro; lista de 34 mutações D1 conferida;
`git diff --check` dos novos documentos. **Conferido sem repetir:** clear-cover 65 casos (12 D1), `-O2`/ASan+UBSan e
sementes 11/12; 34/34 mutações D1; D3 3 casos / 32 asserções e a sonda manual de bounds; `msvc-check` 6/6, 0 achados.
**Não rodou:** testes/mutações já relatados, novo build, link, MSVC, jogo ou A/B. Falta a linha nova de saturação e o
custo com estatísticas no Windows, na rodada já prevista em `handoff-planner.md` 3.

## 21. Pedido: janela do FrameStats configurável na aba Debug, padrão de 4 s (planejador, 2026-11-12; pedido do usuário; classe localizada)

O usuário pediu a janela de média de 4 segundos e, em seguida, que ela fique **na configuração de Debug**: a de 5 s não
refletia bem o que ele via ao comparar partidas curtas, e ele quer poder mudá-la sem recompilar.

- **Mecanismo:**
  1. Opção nova em `common/settings.h`, categoria `Debugging`: a janela do FrameStats em segundos, inteiro, **padrão
     4**, faixa de 1 a 30. Aparece na aba Debug da configuração (`qt_common/config/shared_translation.cpp`: nome e uma
     frase: "tamanho da janela das linhas `[FrameStats]` e do período do diagnóstico D2; só age com
     `EDEN_BACK_THREAD_STATS=1`").
  2. `kWindowUs` de `video_core/frame_stats.h` deixa de ser constante global e passa a valor da sessão: lido da opção
     **uma vez, no início da sessão** (onde o `Recorder` faz o `Begin`), e guardado na configuração da sessão
     (`SessionConfig`). Mudar a opção com o jogo aberto vale para a partida seguinte. Valor fora da faixa: erro no log e
     o padrão (nada falha em silêncio).
  3. O cabeçalho do CSV (`window_us=`), a linha `[FrameStats]` e o período de D2 usam o valor da sessão.
- **Junto, no mesmo commit:** os casos de `src/tests/video_core/frame_stats.cpp` passam a dar a janela ao hub (os que
  fixam 5 s continuam válidos com 5 s explícito; acrescentar fronteira em 3.999.999 e 4.000.000 µs e um caso com outra
  janela); `tools/perf-report/perf_report.py` lê o tamanho da janela do cabeçalho do CSV ou da linha, em vez de fixar
  "5 s"; o resumo do `vibeden.ps1`, se o fixar; as menções a "janelas de 5 s" em `AGENTS.md` 7, `docs/perf-ledger.md`
  e `docs/frame-stats-design.md` passam a dizer que o tamanho é o da opção (padrão 4 s).
- **Não muda:** `kMaxSamples`, o formato do CSV, o que D2 soma, o período de 4 s dos relatórios de
  `back_thread_stats.cpp`.
- **Dono, thread e lifetime:** o valor é da sessão, lido no `Begin`; nenhuma leitura da opção fora dele.
- **Testes:** o `frame-stats-harness` nos três builds e `work-mutants.sh`, com as contagens no relato; mutação: ignorar
  a janela da sessão e usar um valor fixo.
- **Ordem:** commit próprio, **depois** do delta de Walk-B4 e Walk-B5 (mexe nos mesmos arquivos).
- **Pare se:** a opção precisar ser lida em outra thread que não a do `Begin`, ou o `policy-harness`/os testes de
  configuração exigirem mudança de formato.

## 22. Relato: delta de Walk-B4 e Walk-B5, com Walk-D8 (codador, 2026-11-12; `953d04d..b74334e`)

Um commit, `b74334e`, pela seção 20; o ponto de fechamento do período e o que D2 soma não mudaram, e nada se rateia.

- **B5, limites do período (`frame_stats.h`).** `WorkPeriod` troca os carimbos absolutos por `start_t_us` e `end_t_us` em
  **microssegundos desde o primeiro present da sessão**, que é a base do `t_ms` do CSV e das janelas (`Session::Add`:
  `origin_`), e ganha `timed`: falso enquanto a sessão não teve present, e aí não há início, fim nem duração. O fim de
  uma leitura nunca fica antes do início (`max(now, início)`).
- **B5, trabalho antes do primeiro present.** `Session::NoteWork` antes do primeiro present soma num acumulador próprio
  (`before_first_`), fora do intervalo aberto e dos totais; a primeira leitura depois dele o publica em
  `before_first_present` (só quando não é zero) e o zera. Numa sessão sem present, todo o trabalho sai ali. A conservação
  continua: totais mais `before_first_present` de todas as leituras somam o que entrou (W1).
- **B5, a linha (`FormatWorkLine`, agora em `frame_stats.h`).** Período completo: `periodo de t=A ms a t=B ms, C s (t: desde
  o primeiro present da sessao, a base do t_ms do CSV e das janelas)`. Cauda: `janela #N parcial: de t=A ms (o ultimo
  present) ao fim da sessao em t=B ms, C s` e o fecho `Cauda da sessao: do ultimo present ao fim, sem present que a feche`,
  sem "de um present a outro". Sem present: `nenhum present na sessao: inicio, fim e duracao do periodo indisponiveis`.
  O trabalho anterior sai como `antes do primeiro present (em nenhum intervalo e fora do periodo): …`.
- **Walk-D8 (incorporada).** A linha termina com o alcance dos tempos: decorridos na thread de trás, em
  `BuildNewGraphicsPipeline` (preparo e espera incluídos) e no envio de `RefreshContents`; tradução que fica no worker conta
  como enfileirada e sua duração não entra; `QueueAsyncDecode` e `QueueAsyncUnswizzle` não são cronometrados. **Regra de uso
  (a de 12 e do relato 14, com a ressalva):** `60 × ms_recusados / s_observados` com os totais das linhas `trabalho D2`
  cujas janelas estão inteiras no trecho jogado, lido como tempo da thread de trás nessas tentativas, não como CPU de todas
  as threads nem de todos os envios. O texto da seção 12 não foi editado (é o desenho fechado do planejador).
- **B4 (`FormatOutsideSessionLine`, em `frame_stats.h`).** O aviso do destrutor do `Recorder` passa a ser essa função e
  imprime, além dos campos antigos, `trabalho_d2_antes_do_inicio` e `trabalho_d2_tardio`.
- **Lacuna local:** as duas linhas saíram de `frame_stats_session.cpp` (que não compila na nuvem) para funções puras no
  header, com `FormatTally`, para que os testes vejam o texto que o log recebe; `frame_stats_session.cpp` só as chama.

**Testes (`src/tests/video_core/frame_stats.cpp`):** W1, W5, W6 e W12 passam ao contrato novo (W12: o trabalho anterior sai
em `before_first_present` e só na primeira leitura). Novos: W13 (limites na base do CSV com o primeiro present a 1 s do
relógio, o trabalho anterior à parte, o texto da janela completa e da cauda, inclusive o alcance de D8), W14 (sessão sem
present com relógio em 9e12 µs: `timed` falso, linha "indisponiveis", nenhum número de uptime) e W15 (aviso com só trabalho
antes de `Begin`, inclusive recusa, e com só trabalho depois de `End`, com os valores reais).

**Verificação:** `frame-stats-harness`, três builds (`-O2`, TSan, ASan+UBSan): 66 casos / 5.289 asserções cada.
`work-mutants.sh`: 32 de 32 por asserção, controle 0 de 15; das novas, as que a seção 20 nomeia (devolver o trabalho
anterior ao total da primeira janela; duração contra zero; omitir início; omitir fim) e mais oito (nunca publicar o anterior;
publicá-lo duas vezes; carimbos absolutos; linha sem o anterior; cauda com o texto do período completo; linha sem present
com duração; aviso que zera e que troca os dois campos). Saiu a mutação `first-present-keeps-earlier-work`: o trabalho
anterior não entra mais no intervalo aberto, então ela ficou sem efeito. `msvc-check 953d04d`: 3 arquivos, 3 verificados, 0
achados. `perf_report.py` não lê essas linhas (conferido).

**Não rodou:** o destrutor do `Recorder` e as chamadas de `FormatWorkLine` em `frame_stats_session.cpp` só por leitura (o
arquivo não compila na nuvem; o `msvc-check` o analisou); jogo.

```text
Item: delta de Walk-B4 e Walk-B5, com Walk-D8. Commits: `953d04d..b74334e` (1 commit). Relato: `ocarina-walk-design.md` 22.
Harnesses: frame-stats-harness, 3 builds: 66 casos / 5.289 asserções cada.
Mutações: work-mutants 32/32 (controle 0/15), por asserção.
msvc-check: 3 file(s): 3 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: frame_stats_session.cpp (analisado pelo msvc-check).
Só o Windows confirma: as linhas trabalho D2 com t=A a t=B e o aviso de fora da sessão num log real.
Custo esperado: nenhum novo no caminho por evento (uma comparação a mais em NoteWork, com as estatísticas ligadas).
Lacunas locais decididas: FormatWorkLine e FormatOutsideSessionLine como funções puras no header.
Parei por: fim da entrega.
```

## 23. Relato: janela do FrameStats como opção de Debug, padrão 4 s (codador, 2026-11-12; `b74334e..dcf8ee1`)

Um commit, `dcf8ee1`, pela seção 21.

- **Opção:** `Settings::values.frame_stats_window_s` (`common/settings.h`, `Setting<u32, true>`, categoria `Debugging`,
  padrão 4, de 1 a 30). Texto em `shared_translation.cpp`. **Lacuna local:** a aba Debug é montada à mão
  (`configure_debug.ui`), então a linha da tradução sozinha não põe o campo na tela; entrou um `QSpinBox`
  (`frame_stats_window_spinbox`, sufixo " s", 1 a 30) ao lado do `debug_knobs`, lido e gravado em `configure_debug.cpp` como
  os vizinhos. O `Setting` com faixa já prende o valor ao carregar (`settings_setting.h`).
- **Sessão (`frame_stats.h`):** `kWindowUs` virou `kDefaultWindowUs` (4 s) com a faixa em segundos; `SessionConfig` ganhou
  `window_us`; `WindowAccumulator` e `Session` guardam o valor; `Session::WindowUs()` o expõe. `ChooseWindow(segundos)` é a
  regra pura: dentro da faixa, o valor; fora, o padrão e `in_range` falso.
- **Leitura:** só em `Recorder::Begin` (`frame_stats_session.cpp`), uma vez; fora da faixa, `LOG_ERROR` e o padrão. A linha
  `ligado` e o `window_us=` do cabeçalho do CSV usam o valor da sessão. Nenhuma outra leitura da opção (verificado por
  `grep`).
- **Junto:** os testes que fixavam 5 s passam 5 s explícitos (`FiveSecondWindows()`); `perf_report.py` lê o tamanho da linha
  `ligado` ("FPS by window (4 s; …)", ou "size not in the log"); `vibeden.ps1` não fixava 5 s (conferido); `AGENTS.md` 7,
  `perf-ledger.md` e `frame-stats-design.md` dizem que o tamanho é o da opção.

**Testes:** T9b (`[frame_stats][frame_stats_work]`): janela padrão de 4 s com fronteira em 3.999.999 e 4.000.000 µs, uma
janela de 2 s, e `ChooseWindow` em 0, 1, 4, 30 e 31.

**Verificação:** `frame-stats-harness`, três builds: 67 casos / 5.315 asserções cada. `work-mutants.sh`: 36 de 36, controle 0
de 16, com as quatro novas (janela fixa de 5 s no acumulador, sessão que ignora a janela da configuração, faixa aceita, padrão
5). `composite-owner-mutants` 5/5 e `staging-invalidate-mutants` 7/7 (mesmo arquivo de teste), controles 0. `perf_report.py`
com um log sintético com e sem a linha `ligado`. `msvc-check b74334e`: 6 arquivos, 4 verificados, 2 não verificados
(`shared_translation.cpp` e `configure_debug.cpp`: sem Qt na nuvem), 0 achados.

**Pare se, conferido:** a opção só é lida em `Begin`; nenhum teste de configuração nem o `policy-harness` enumera as opções de
Debugging (`grep`), então nada pediu mudança de formato.

```text
Item: janela do FrameStats (seção 21). Commits: `b74334e..dcf8ee1` (1 commit). Relato: `ocarina-walk-design.md` 23.
Harnesses: frame-stats-harness, 3 builds: 67 casos / 5.315 asserções cada.
Mutações: work-mutants 36/36 (controle 0/16); composite-owner 5/5; staging-invalidate 7/7; por asserção.
msvc-check: 6 file(s): 4 checked, 0 partial, 2 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: shared_translation.cpp, configure_debug.cpp (Qt), frame_stats_session.cpp, configure_debug.ui.
Só o Windows confirma: o campo na aba Debug, a linha "ligado ... janela 4 s" e janelas de 4 s no log e no CSV.
Custo esperado: nenhum (uma leitura de opção por sessão).
Lacunas locais decididas: QSpinBox na aba Debug montada à mão; ChooseWindow puro.
Parei por: fim da entrega.
```

## 24. Parecer do delta de Walk-B4/B5 sobre `d89f3c5` (revisor, 2026-11-12)

**Veredito: bloqueado. Walk-B4 fechado; Walk-B5 permanece aberto, correção incompleta.** Peça: `b74334e`,
contra pedido 20 e relato 22. Alcance só do delta; Walk-D8 incorporada na linha.

**Verificado por leitura:** a formatação pura é chamada efetivamente pelo destrutor e imprime os dois contadores D2.
O trabalho anterior ao primeiro present fica separado e é publicado/zerado na leitura; os totais conservam o que
entrou. Os limites passam à base do CSV, sem duração contra zero quando não houve present. O texto identifica os
tempos da thread de trás, o worker e os uploads assíncronos fora do cronômetro. A extração para o header permite
que os testes confiram a mesma saída usada pelo logger. Nada disso precisa ser refeito.

- **[B] Walk-B5 (delta incompleto) — o período parcial ainda é chamado de cauda desde o último present.**
  `FlushWork` devolve todo o período não lido desde a última janela, incluindo intervalos fechados; só `open_partial`
  é o trabalho desde o último present. `FormatWorkLine` rotula `start_t_us` como “o ultimo present” e o período
  inteiro como “Cauda da sessao: do ultimo present ao fim”. Sonda nova no hub/formatador reais: presents em t=0 e
  t=1000 ms, fim em t=1007 ms; a linha diz **t=0 (o ultimo present)** e 1,007 s de cauda. O último present foi
  t=1000 e a cauda tem 7 ms. Os números representam o período, mas a classificação e a frase são falsas. O próprio
  W13 fixa a frase errada: t=5008 rotulado último present, embora o último seja t=5120.
  **Fecha quando:** distinguir no texto período final não lido (com intervalos fechados) da cauda sem present que
  o fecha; não chamar o início do período de último present. Conservar totais e limites corretos; ajustar W13 e
  cobrir mais de um present depois da última janela, com mutação que restaure a classificação falsa derrubada
  por asserção. Não se pede mudar o fechamento nem ratear eventos. Sem divergência com o pedido, é correção
  incompleta do mesmo B5, não novo bloqueante nem reabertura de D2.

**Rodou:** leitura de diff/fiação/testes/mutações/registro; sonda nova `g++ -O2` do hub e formatadores reais, por
suspeita do rótulo da cauda; `git diff --check`. **Conferido sem repetir:** 66 casos / 5.289 asserções nos três builds,
32/32 mutações, controle 0/15; msvc-check 3/3, 0 achados. **Não rodou:** harnesses/mutações/sanitizers relatados,
novo build do emulador, MSVC ou jogo. **[D] novos:** nenhum. **Fora do delta:** nada.

## 25. Parecer do diff da janela de Debug sobre `d89f3c5` (revisor, 2026-11-12)

**Veredito: bloqueado. [B] aberto: Walk-B6.** Peça: `dcf8ee1`, contra pedido 21 e relato 23. Independente de B5.

**Verificado por leitura:** campo Qt, leitura/aplicação e persistência pela categoria Debugging estão ligados;
faixa 1–30 e padrão 4 na UI. `Begin` lê uma vez e copia a janela para a sessão; acumulador, linha ligado e cabeçalho
CSV usam a configuração da sessão. A alteração com o jogo aberto vale para a seguinte. A janela de BackStats
não foi alterada. O `perf-report` reconhece o tamanho da linha ligado: sonda dirigida com linha gerada pelo
`FormatWindowLine` real confirmou `FPS by window (4 s; ...)`. O XML foi lido; a UI não foi executada nesta revisão.

- **[B] Walk-B6 — o Setting elimina o valor inválido antes do erro e do fallback exigidos.**
  `settings.h` declara `Setting<u32,true>` com faixa 1–30. `Setting::LoadString` chama `SetValue`, que usa
  `std::clamp` em `settings_setting.h`; `GetValue` já retorna o extremo da faixa. Assim, `ChooseWindow` no Begin
  não vê o valor inválido: **0 vira 1 s; 31 vira 30 s**, ambos `in_range=true`, em vez de erro e padrão de 4 s
  do item 2 de 21. Não é erro da regra pura, mas da fiação da validação. Sonda com corpo real de `SetValue`
  extraído sem alteração, instanciado com a faixa da opção, e `ChooseWindow` real confirmou as duas conversões
  (2 entradas / 4 asserções). Não substitui teste completo do carregamento de configuração.
  **Fecha quando:** a entrada inválida real produz o erro exigido e seleciona 4 s; a UI pode continuar limitada
  a 1–30. Cobrir o caminho de carga/Setting até a seleção da sessão, além do teste puro, com 0 e 31; mutação
  que restaure o clamp silencioso deve falhar. Não se exige alterar o comportamento das demais opções.

**Rodou:** leitura de diff, Setting/carga, Qt/XML, testes/runner/registro; sondas dirigidas do Setting/ChooseWindow
acima e do parser com linha real; `git diff --check`. **Conferido sem repetir:** 67 casos / 5.315 asserções nos três
builds, work 36/36 (0/16), composite-owner 5/5 e staging-invalidate 7/7; msvc-check 4/6, 0 achados nos verificados.
**Não rodou:** harnesses/mutações/sanitizers relatados; build, Qt/UI, MSVC, jogo. **[D] novos:** nenhum.
**Fora do diff:** o clamp compartilhado foi lido para conferir a fiação nova; não se pede mudá-lo globalmente.

## 27. Relato: deltas de Walk-B5 e Walk-B6 (codador, 2026-11-12; `606e8af..56da84c`)

Dois commits, um por bloqueante, pela seção 26.

**Walk-B6, `3012c31` (janela; localizada).** `settings.h` declara `frame_stats_window_s` como `Setting<u32>` **sem faixa**,
com o comentário do porquê: o `Setting` com faixa prende o valor na carga (`settings_setting.h`, `SetValue` com
`std::clamp`), e 0 ou 31 chegavam a `Begin` como 1 ou 30. Agora o valor cru chega a `ChooseWindow`, que dá a linha de erro
de 21 e 4 s. A faixa 1 a 30 continua no `QSpinBox` da aba Debug. Nada muda no `Setting` comum nem em outra opção. **Pare se,
conferido:** a UI e a serialização não pediram nada além do campo (`Setting<u32>` sem faixa é o tipo de `serial_unit`;
`configure_debug.cpp` e `shared_translation.cpp` não mudaram). Efeito de UI, por leitura: um valor fora da faixa no
arquivo aparece no campo preso à faixa do `QSpinBox`, e só volta ao arquivo assim se o jogador aplicar a configuração.

- **Teste do caminho de carga:** `src/tests/video_core/frame_stats_setting.cpp` (também no `tests.exe`, `CMakeLists.txt`):
  o membro real de `Settings::Values` recebe `LoadString("0")`, `"31"`, `"7"` e `"30"`, como o carregador da
  configuração, e o valor vai a `ChooseWindow`, como em `Begin`: 0 e 31 chegam crus, saem fora da faixa e com 4 s.
- **Como roda na nuvem (lacuna local):** `tools/frame-stats-harness/setting.sh` compila o caso com o `settings.cpp` e o
  `settings_common.cpp` reais (o `settings.cpp` pede fmt 10, baixado uma vez como no `ir_suite.sh`; o logger e o sistema de
  arquivos que ele alcança ficam sem resolver, e o caso não os chama). `setting-mutants.py`, no executor comum, muta o
  `settings.h`. O build do harness principal (`-Werror`, fmt 9) não serve para esse caso. Linha em `tools/README.md`.
- **Verificação:** `setting.sh`: 1 caso / 11 asserções. `setting-mutants.py`: 2 de 2 por asserção (a faixa de volta ao
  `Setting`; padrão diferente de 4), controle 0 de 1. `msvc-check 8128e17` (antes do rebase sobre `606e8af`, que só trouxe docs): 2 arquivos, 2 verificados, 0 achados.

**Walk-B5, `56da84c` (D2; contrato).** `FlushWork` passa a dar também `last_present_t_us` (o último present da sessão, na
base do CSV). A linha do fim (`FormatWorkLine`) separa:
- **o período final não lido:** `periodo final nao lido de t=A ms (o fim da ultima janela) ao fim da sessao em t=B ms, C s`,
  com os intervalos fechados nele e os totais;
- **a cauda:** `cauda sem present que a feche, de t=L ms (o ultimo present) a t=B ms (D ms), nao e quadro: …`, com o
  trabalho de `open_partial`;
- o fecho: `Periodo final: o que nenhuma janela leu, com os intervalos fechados nele; a cauda e o intervalo depois do ultimo
  present; …`. Sem present, a cauda sai sem limites (já não havia início nem fim).

Totais, limites, fechamento e onde cada evento conta não mudaram.

- **Testes:** o W13 foi corrigido (o último present é t=5120 ms, não 5008; o período final tem 7 intervalos fechados e a
  cauda 7 ms). W16 é a sonda do parecer 24: presents em 0 e 1000 ms, fim em 1007 ms, nenhuma janela fechada; período final de
  0 a 1007 ms com 1 intervalo fechado, cauda de 1000 a 1007 ms (7 ms), e a frase antiga ausente.
- **Verificação:** `frame-stats-harness`, três builds: 68 casos / 5.331 asserções cada. `work-mutants.sh`: 40 de 40 por
  asserção, controle 0 de 17; novas: o início do período chamado de último present, a cauda a partir do início do período,
  `last_present_t_us` não preenchido, a duração da cauda igual à do período; `tail-says-present-to-present` passou a apontar
  para o fecho novo. `msvc-check` sobre o commit do B6: 2 arquivos, 2 verificados, 0 achados.

**`SELF-CHECK FAILED` do `perf_report` (pedido de passagem na caixa; reportado, não corrigido, porque a causa é outra).**
Não é a janela de 4 s contra os relatórios de 4 s da thread de trás: a conferência (`analyse`) só pega linhas `[FrameStats]`
com `begin + 5 <= t <= end`, o que com janelas de 4 s fica apenas mais conservador. **A causa (verificado na partida do
Ocarina `063707`, `docs/logs/2026-11-12-s13d-shaders-d89f3c5`; as do Bananza e do FE não estão no repositório e o branch
`logs` não existe mais no remoto):** `analyse` soma ao `t_ms` do CSV o horário da linha `[FrameStats] ligado` (o `Begin`,
7,544 s nessa partida), mas o `t_ms = 0` do CSV é o **primeiro present**, que nessa partida está em 15,48 s (as cinco
primeiras janelas dão 15,480 a 15,482 s: horário da linha menos a soma das durações). O CSV fica ~7,9 s adiantado em relação
aos relatórios, e a ferramenta mede outro trecho: na janela de 90 a 110 s, 469 quadros e 29,59 FPS com a âncora da
ferramenta, contra 603 quadros e 30,18 FPS com o primeiro present. No Ocarina estável a diferença fica abaixo dos 3% da
conferência; numa partida com transição (carga, troca de cena) passa, que é o que o `SELF-CHECK` acusou. **Afeta todos os
números por quadro da ferramenta** (FPS, draws por quadro, tempos por quadro) desde que ela existe, não só depois da janela
de 4 s. **Correção sugerida (não aplicada):** ancorar o CSV pela primeira linha de janela (horário da linha `#1` menos a
duração dela), ou fazer o `ligado`/a linha `#1` publicar o horário do primeiro present. Fica com o planejador.
**Decidido e aplicado pelo planejador (2026-11-12):** a primeira opção, com a mediana de todas as janelas fechadas e
a conferência trocada por duas exatas (`perf-ledger.md` 3, item 6).

**Não rodou:** jogo; a UI (o `.ui` e `configure_debug.cpp` não mudaram neste delta); `frame_stats_session.cpp` não mudou.

```text
Item: deltas de Walk-B5 e Walk-B6. Commits: `606e8af..56da84c` (2 commits). Relato: `ocarina-walk-design.md` 27.
Harnesses: frame-stats-harness 3 builds, 68 casos / 5.331 asserções; setting.sh 1 caso / 11 asserções.
Mutações: work-mutants 40/40 (controle 0/17); setting-mutants 2/2 (controle 0/1); por asserção.
msvc-check: 2 file(s): 2 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s) (cada commit).
Não compilou na nuvem: nenhum arquivo novo dessa lista; o settings.cpp compila no setting.sh.
Só o Windows confirma: a linha do fim com período final e cauda separados; 0 no arquivo dá erro e 4 s.
Custo esperado: nenhum.
Lacunas locais decididas: setting.sh e setting-mutants.py para o caminho de carga; o membro real de Settings::Values.
Parei por: fim da entrega.
```

## 28. Parecer do delta de Walk-B5 sobre `1cb859b` (revisor, 2026-11-12)

**Veredito: aprovado. Walk-B5 fechado; [B] abertos no delta: nenhum.** Peça: `56da84c`, contra pedido 26 e relato 27.
**Verificado por leitura:** `FlushWork` copia o último present real, relativo à origem do CSV, separado do início do
período. A linha identifica o período final não lido, seus intervalos/totais e, à parte, a cauda desde esse último
present, com duração própria e o trabalho de `open_partial`. O início do período já não é chamado de último present.
Sem present os limites continuam indisponíveis. Acumulação, conservação e fechamento não foram alterados.
W13 agora distingue t=5008 do último present t=5120; W16 cobre período de 1007 ms com intervalo fechado de 1000 ms
e cauda de 7 ms, incluindo o texto e ausência da frase anterior. As quatro mutações novas discriminam os erros
corrigidos. Quando nenhuma janela fechou, t=0 é o início da sessão de presents; “fim da última janela” é uma descrição
genérica desse limite, sem confundi-lo com o último present nem alterar o recorte publicado.
**Rodou:** só leitura de diff, formatação, testes/mutações e registro; `git diff --check`. **Conferido sem repetir:**
68 casos / 5.331 asserções em três builds; work 40/40, controle 0/17; msvc-check 2/2, 0 achados.
**Não rodou:** execuções relatadas, build, MSVC ou jogo. **[D] novos:** nenhum. **Fora do delta:** o problema de âncora
do `perf_report` já reportado em 27 não é resolvido por este delta e permanece com o planejador; não se atribui a
correção dele à aprovação de D2. A linha real do fim fica para a rodada Windows.

## 29. Parecer do delta de Walk-B6 sobre `1cb859b` (revisor, 2026-11-12)

**Veredito: aprovado. Walk-B6 fechado; [B] abertos no delta: nenhum.** Peça: `3012c31`, contra pedido 26 e relato 27.
**Verificado por leitura:** só esta opção deixa de ter faixa no `Setting`; `LoadString`/`SetValue` passam 0 e 31 crus
até `ChooseWindow`, que seleciona 4 s com `in_range=false`. `Recorder::Begin` já usa esse resultado para o erro e
para configurar a sessão. O campo Qt continua em 1–30; outras opções e o `Setting` comum não mudaram. Não houve
mudança de formato nem de outra thread leitora.
O caso novo usa o membro real de `Settings::Values`, carrega texto e chama a seleção da sessão, em vez de apenas
simular o clamp. Cobre padrão, 0/31 e 7/30; a mutação restaura a declaração com faixa no header real. O harness liga
os settings reais; os símbolos não resolvidos de log/FS ficam fora do caminho exercitado, limitação declarada,
sem contar crash como mutação derrubada. O teste também foi incluído no `tests.exe` e a ferramenta registrada.
**Rodou:** só leitura de diff, carga/seleção, UI preservada, CMake, runners/mutações e registro; `git diff --check`.
**Conferido sem repetir:** setting 1 caso / 11 asserções; 2/2 mutações, controle 0/1; msvc-check 2/2, 0 achados.
**Não rodou:** execuções relatadas, UI/Qt, build MSVC ou jogo. **[D] novos:** nenhum. **Fora do delta:** nada.
A linha de erro e o fallback no log real continuam para a rodada Windows.

## 33. Parecer do diff de D5 sobre `a34ce4a` (revisor, 2026-11-12)

**Veredito: bloqueado. [B] abertos: Walk-B7, Walk-B8.** Peça: `9e34611`, contra o pedido 30 e o relato 31.
Todos os bloqueantes desta revisão estão abaixo. D4 independe deles e está aprovado em 32.

**O que confere (verificado por leitura):** `puller.cpp` mantém o dreno completo antes de acessar o rasterizador e
mantém `ReleaseFences(true)`, releitura da palavra e duração anterior de `acquire_fence_ticks`; o diagnóstico fica fora
desse timer. `FenceManager` mantém as operações, espera e ordem de execução anteriores. O contador em voo sobe com o
`guard` preso antes de acordar a thread e desce depois das operações; inclui o fence já retirado da fila. `mode` é
constante durante o processo, portanto ligar/desligar em tempo de execução não desequilibra esse contador.
`DiagnosticFenceWork` acessa o estado do dono após o dreno; cache mutexes e `flush_guard` das queries protegem os estados
compartilhados. `IsQuiet` ignora apenas a marca de coalescência isolada, cujo callback já executou; operações diferidas
continuam tornando o estado pendente. Backend sem implementação é unknown. Nenhuma espera é pulada.
Os contratos envolvidos são memória (caches/publicação) e sincronização (acquire/fences), `architecture-plan.md` 2.2;
o diff acrescenta observação nos contratos existentes, sem política nova.

- **[B] Walk-B7 — lote iniciado é contado como lote entregue (verificado).**
  Em `query_cache/query_cache.h:574–587`, `PopAsyncFlushes` incrementa `delivered_query_batches_total` **antes** de
  executar os `PopUnsyncedQueries`. A thread de fences pode parar entre esse incremento e a conclusão do lote;
  `puller.cpp:256` lê então o total já incrementado, e `ReleaseFences(true)` espera esse trabalho terminar
  (`fence_manager.h`, `ReleaseThreadFunc`: Pop antes de executar as operações). A subtração de `puller.cpp:267`
  dá zero apesar de o lote terminar durante a espera. No caminho de samples, `vk_query_cache.cpp`,
  `SamplesStreamer::PopUnsyncedQueries`/`Complete`, ainda há locks, sincronização e resultados por completar depois
  do incremento. A contagem não é uma marca de conclusão/publicação.
  **Sonda nova:** corpo real de `QueryCacheBase::PopAsyncFlushes` extraído sem alteração, C++20 `-O2`, stats ligado,
  um streamer substituto retido por condition_variable dentro de `PopUnsyncedQueries`. Captura do baseline após entrar
  no streamer, liberação e join: contador antes da conclusão **1**, lote concluído no intervalo **1**, delta **0**.
  É sonda da fronteira do contador com dependências substitutas, não execução Vulkan nem prova de ocorrência no jogo.
  **Fecha quando:** o total representa a conclusão da entrega que o relatório declara, com teste do lote já iniciado
  antes do baseline e concluído durante a espera; a mutação que antecipa o incremento deve falhar. Explicitar se a
  fronteira é resultado pronto no host ou publicação na memória do jogo. Contar lotes em vez de reports pode continuar
  sendo uma unidade declarada; antecipar a conclusão não pode. Rever também o ponto de publicação das operações que
  seguem o Pop, sem mudar a ordem funcional para satisfazer a estatística.
- **[B] Walk-B8 — tamanho reservado da textura é apresentado como bytes escritos (verificado).**
  `texture_cache.h:1088–1090` soma `image.guest_size_bytes` após `SwizzleImage`. Esse tamanho vem de
  `image_base.cpp`, construtor, e `util.cpp`, `CalculateGuestSizeInBytes`; para `ImageType::Linear` é pitch × altura
  em blocos. Já `SwizzlePitchLinearImage` escreve apenas width × bytes por pixel em cada linha, deixando o padding.
  Exemplo alcançável pelo ramo linear: RGBA8, largura 4, altura 2, pitch 32: **32 B escritos**, **64 B contados**.
  **Sonda nova:** corpos reais de `SwizzlePitchLinearImage` e `CalculateGuestSizeInBytes` extraídos sem alteração,
  C++20 `-O2`; descritor linear acima, MemoryManager substituto somando os WriteBlockUnsafe e helpers de RGBA8
  substitutos: confirmou **32 contra 64**. Sem GPU, sem medir frequência desse formato no Ocarina.
  O ramo block-linear também pode incluir stride entre camadas; conferir a unidade em todos os layouts, não só neste
  exemplo. **Fecha quando:** os bytes publicados no relatório correspondem às escritas reais dos caminhos suportados,
  com caso de pitch maior que a linha e mutação que volta a usar o tamanho reservado; ou o planejador redefine
  explicitamente essa métrica como tamanho/estimativa de imagens entregues, com nome e limites coerentes no log e
  no pedido. O contador atual não cumpre os “bytes entregues à memória do jogo” da seção 30.
- **[D] Walk-D10 — “quieto” é observação de trabalho pendente, não prova de que eliminar a espera seja seguro.**
  (Verificado) a leitura é sequencial, enquanto a thread de fences pode concluir trabalho; sem nova produção pela trás,
  isso pode superestimar pending. O fence de controle da espera anterior só sai de in-flight após callback e manutenção
  do ring, podendo ainda ser visto depois de a frente acordar. Não inferir trabalho útil só de pending.
  A amostra de estado precede o baseline dos totais, então trabalho pode terminar entre as duas; zero no intervalo não
  prova ausência de trabalho na amostra. Alternativa: declarar esse limite ao analisar C-1 e investigar separadamente
  os efeitos da submissão/invalidação antes de propor pular espera. O comentário `IsQuiet` (“only invalidate”) não
  descreve toda a chamada atual: `WaitPendingFences(true)` ainda cria fence de controle no Vulkan.
- **Fora do diff:** nada crítico independente encontrado; os caminhos de swizzle e de conclusão de queries foram
  seguidos para conferir os novos pontos de contagem, e os defeitos acima são introduzidos pelos novos contadores.

**Rodou:** duas sondas novas acima, cada uma com asserções e saída esperada, compiladas em `-O2`; leitura dos testes,
chamadores, snapshot, relatórios e contadores; diff check com CRLF permitido, limpo. Nenhuma mudança de produção mantida.
**Não rodou:** não repetidos os resultados conferíveis de 31/validation-log: FrameStats 74 casos / 5.376 asserções em
três builds, D5 7/7 mutações com controle 0/1; fence harness 9/9 execuções de 6 casos / 21 asserções,
query-publication run.sh saída 0; msvc-check 12/12, zero achados. Esses testes não cobrem os dois pontos de contagem
reais acima. Sem build/link Vulkan, MSVC, jogo ou A/B: Windows devido; custo D5 ainda não medido. O retorno ao revisor
é só o delta de Walk-B7/B8 e o que a correção tocar, sem repetir D4.

## 35. Relato: delta de Walk-B7 e Walk-B8 do D5 (codador, 2026-11-12; `ddd714c..4a18c53`)

Dois commits, um por bloqueante, como pede a seção 34. Nenhum muda a espera nem a ordem da publicação de queries.

**Walk-B7, `74c25a1`: o lote de queries conta depois de terminar.**
- `QueryCacheBase::PopAsyncFlushes` roda o laço dos streamers dentro de `FenceWaitStats::RunQueryBatch(run, delivered)`
  (cabeçalho puro). A função roda o lote e **só depois** soma 1 em `delivered_query_batches_total`; com as
  estatísticas desligadas o ponteiro é nulo e nada é contado.
- O laço é o mesmo de antes, movido para dentro da lambda: mesma ordem de dependências e mesmos `PopUnsyncedQueries`.
- **Fronteira:** "todos os `PopUnsyncedQueries` do lote retornaram", isto é, o resultado concluído no host. Não é a
  escrita na memória do jogo, que depende do streamer e das operações do fence que vêm depois. A linha passa a dizer
  `query batches completed on the host/s`.
- **Teste** `A query batch started before the baseline counts once it completes during the wait` (`fence_wait_stats.cpp`):
  - uma thread entra no lote e fica presa numa variável de condição;
  - a principal lê a base com o lote já iniciado, solta o lote e espera a thread terminar;
  - a diferença tem de ser 1. Também confere que, com o ponteiro nulo, o lote roda sem contar.
- Mutações, 2 de 2 por asserção, controle 0: contar antes de rodar (a do parecer); nunca contar.

**Walk-B8, `4a18c53`: os bytes de imagem viram "tamanho no jogo", teto, à parte dos de buffer.** A conta não mudou.
- Os totais que nunca são zerados ficam três:
  - `delivered_buffer_bytes_total`: exato; as cópias do `buffer_cache.h` e os downloads de buffer do `texture_cache.h`;
  - `delivered_image_guest_bytes_total`: o `guest_size_bytes` das imagens escritas de volta;
  - `delivered_query_batches_total`.
- A espera soma cada um no seu contador; `FenceWaitStats::Totals` ganhou `quiet_image_bytes` e `pending_image_bytes`.
- **Linha nova:** `… delivered by pending waits N buffer download bytes/s, M guest-size bytes of images written back/s (a
  ceiling: it includes linear padding) and K query batches completed on the host/s; by quiet waits … buffer bytes/s, …
  image bytes/s and … batches/s`.
- Mutações do texto, 2 de 2 por asserção, controle 0: imagem somada como buffer; imagem das esperas quietas perdida.
- **Leitura de 30 com a decisão 34:** "bytes de download que a espera entregou" passa a ser "bytes de buffer, exatos, e
  tamanho no jogo das imagens entregues, teto". O texto da seção 30 não foi editado: é do planejador.

**Verificação:**
- `frame-stats-harness`, 3 builds (`-O2`, TSan, ASan+UBSan): 75 casos / 5.380 asserções cada. O caso novo roda sob TSan
  sem aviso.
- `msvc-check` (base `a4db79c`): 8 de 8 verificados, 0 achados.
- O `fence_manager.h` não mudou neste delta, então o `query-publication-harness` não foi repetido.

**Não compilou na nuvem:** `back_thread_stats.cpp` e os templates de `query_cache.h`, `buffer_cache.h` e
`texture_cache.h` (todos no `msvc-check`).

**Windows:** a linha `Acquire fence waits (D5)` com os três campos novos, no Ocarina parado na saída da cabana (o roteiro
da seção 30).

```text
Item: delta de Walk-B7 e Walk-B8 (D5). Commits: `ddd714c..4a18c53` (2 commits). Relato: `ocarina-walk-design.md` 35.
Harnesses: frame-stats-harness: 75 casos / 5.380 asserções, 3 builds.
Mutações: Walk-B7 2/2, Walk-B8 2/2, por asserção; controle 0 de 1 em cada.
msvc-check: 8 file(s): 8 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: back_thread_stats.cpp; templates de query_cache.h, buffer_cache.h, texture_cache.h.
Só o Windows confirma: a linha "Acquire fence waits (D5)" com os campos novos.
Custo esperado: nenhum caminho por draw tocado; com as estatísticas ligadas, um contador a mais por imagem entregue.
Lacunas locais decididas: RunQueryBatch como função pura (o QueryCacheBase real não compila em nenhum harness); downloads de buffer do texture_cache contados como buffer.
Parei por: fim da entrega.
```


## 36. Parecer do delta de Walk-B7 e Walk-B8 sobre `8580e7` (revisor, 2026-11-12)

**Veredito: aprovado. Walk-B7/B8 fechados; [B] abertos no delta: nenhum.** Peças `74c25a1`, `4a18c53`, contra
pedido 34 e relato 35. Só os bloqueantes e o que o delta toca; D4 e o resto do D5 não foram reabertos.

**Walk-B7 (verificado por leitura):** `QueryCacheBase::PopAsyncFlushes` conserva a retirada da máscara, retorno de
máscara zero e o laço de dependências/PopUnsyncedQueries, agora na lambda de `RunQueryBatch`. O incremento vem depois
de a lambda retornar. Desligado, o ponteiro nulo só retira a contagem. O teste retém a thread já dentro do lote antes
do baseline, libera e exige delta 1 após join, cobrindo a janela do parecer; inclui ponteiro nulo. O log declara a
fronteira “completed on the host”, sem alegar escrita na memória do jogo, como o pedido 34 permitiu.

**Walk-B8 (verificado por leitura):** buffer_cache e os downloads de buffer do texture_cache somam bytes exatos em
`delivered_buffer_bytes_total`; imagens somam guest_size_bytes em total próprio. Puller lê/subtrai os três totais e
NoteAcquireFenceWait/Report mantêm a separação de buffer, imagens e lotes, nos ramos quiet/pending. O relatório diz
tamanho no jogo e teto incluindo padding linear; essa é a segunda saída autorizada em 33/34, sem alterar a conta
nem o swizzle. A soma de imagem não é mais apresentada como bytes exatos escritos. A espera e a ordem funcional
permanecem as anteriores.

- **[D] Walk-D11 — comentário antigo de Totals:** quiet_batches ainda diz “published”; a fronteira agora é lote
  concluído no host. Alternativa: alinhar esse comentário ao RunQueryBatch e ao texto do relatório. O log já é correto.
- **Fora do delta:** nada. Walk-D9/D10 continuam devidos como antes (custo e limites da amostra quiet/pending).

**Rodou:** leitura completa do delta, teste e fiação; diff check com cr-at-eol, limpo, formato CRLF preservado.
**Não rodou:** sem repetir FrameStats 75 casos / 5.380 asserções em três builds, mutações B7 2/2 e B8 2/2 por
asserção com controle 0/1 em cada, msvc-check 8/8 sem achados (35/validation-log). Sem build dos templates/cache,
back_thread_stats.cpp, MSVC, GPU, jogo ou A/B; os arquivos citados só passaram pelo msvc-check relatado. O harness de
fences não foi repetido pelo codador nem por mim: fence_manager.h não mudou. A linha nova ainda pede Windows.


## 42. Relato: C-2 implementado (subagente codador, conferido pelo planejador; 2026-11-13; `76302258`, `84c9e69c`)

**Sem revisão do revisor: pendente antes do `main`.** Desenho: 38 com 41.1.

- **`76302258`:** `engines/front_instance_loop.h` (`FrontInstanceLoop::Tracker`, puro), o teste e o `cq-harness`. Sem
  efeito no emulador.
- **`84c9e69c` (código do emulador):** `FrontWrite` deixa de mandar `draw.end` dentro do laço e `vertex_buffer.first/count`
  repetidos; contador `draw_end_not_sent` na linha D4 ("on the back … not sent by the front …").
- **Desvio do desenho, aceito (achado do subagente, verificado por ele em `gpu_split.cpp` `Execute`):** toda escrita
  executável que a trás roda consome antes o *sink* de métodos do motor, e isso pode emitir um draw diferido. Pular um
  `draw.end` com uma escrita não executável esperando no sink mudaria o momento desse draw. Entra uma segunda guarda,
  `sink_pending`: nada é pulado enquanto ela está ligada. **Consequência para o ganho:** se o jogo intercala escritas de
  estado dentro do laço, o `draw.end` seguinte é mandado; o contador novo diz quanto sobra.
- **Pontos que zeram o estado da frente:** entrada multi-método a partir de `NUM_REGS`; todo bind do motor
  (`SetNativeTuringMacroMode`); recriação do estado da frente. Troca de canal não precisa (cada canal tem o seu `Maxwell3D`).
- **Conferido para o requisito 4 de 41.1 (relato):** os três registradores não estão em nenhuma tabela de flags sujas;
  `is_last_call` só é lido para `inline_data`; CmdDiag e list diag não dependem deles; D3 conta menos repetições (só
  estatística); as flags de falha nativa mudam só no caso da flag posta pela frente para semáforo não suportado (limpa um
  método depois).
- **Rodou (subagente):** `cq-harness`, caso `[front-instance-loop]`: 6 casos dirigidos e 400 sementes de 300 passos contra
  uma réplica da trás (1.684.059 asserções, `-O2` e ASan+UBSan); 8 mutações de C-2 derrubadas; `frame-stats-harness` 75
  casos (linha D4); `msvc-check` 0 achados. **Conferência do planejador:** leitura do cabeçalho inteiro e da fiação em
  `FrontWrite` (o pulo vem antes de qualquer mudança do estado da frente).
- **Não compila na nuvem:** `maxwell_3d.cpp`, `back_thread_stats.cpp`.
- **Fora do escopo, deduzido (não visto em jogo):** se um canal nativo religar o motor 3D como `MAXWELL_B` com o split
  ligado, os métodos passam sem a frente ver e a cópia de registradores da frente (`fs.regs`) fica velha; isso já afeta o
  descarte de mesmo valor que existia. Item para o revisor olhar (crítico só se ocorrer).
- **Rodada:** `windows-pending.md`, linha "C-2".

