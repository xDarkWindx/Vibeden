# Plano: dados que a GPU produz (Bananza) sem custo para o Fortune's Weave

**Estado (2026-11-23).** O que vale é a seção 14 (a bissecção do High que achou a parte que desenha o chão do Bananza) e
a seção 15 (o consumidor de command lists escritas pela GPU, `gpu_written_lists=cut` padrão, e a LW-1). **No registro
`history/gpu-produced-data-plan-record.md`:** o plano inicial de 2026-11-05 e as três revisões (0 a 12), as perguntas
abertas (7), a fatia A3/A4 em diagnóstico (13, menos 13.14, que o `backlog.md` cita) e as rodadas da seção 15 já
absorvidas (15.32, 15.48, 15.52, 15.54, 15.56). A releitura de macro continua opt-in (`EDEN_NX2_MACRO_REFRESH`).

| Item atual | Estado | Quem age | Parecer |
| --- | --- | --- | --- |
| Consumidor de command lists GPU, seção 15 | `bloqueado`; CL-B5 (produto); diffs 48 e contadores aprovados, padrão `off`; recusas de shaders com S17-B1 | planejador; codador (S17); usuário (Windows) | 15.46, 15.55; `native-shader-gaps.md` S17.7 |
| LW-1 / LW-1c | delta `aprovado` no mirror padrão; LW-D2 e medição de custo pendentes | planejador | 15.69, 15.70 |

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

## 13. Rascunho A3 + A4: command list em diagnóstico no dono atual

**2026-11-08, base `38bc4f2`; classe contrato, passo 1 de AGENTS.md 2. Não é desenho fechado nem
permissão para implementar.** Referências de fonte abaixo relativas a `src/`, conferidas nessa base.
Fatos do código são **verificados por leitura**; estruturas, limites e integração abaixo são **propostas**.
Não executei harness, mutação, compilação MSVC ou jogo nesta entrega documental.
Durante a redação o dev avançou por fast-forward até `cf79fcb`; foram preservados os commits recebidos.
As referências numéricas continuam fixadas em `38bc4f2` (o delta de fonte recebido é limite de taxa
de logs do puller, não mudança do acquire); 7.5.1 recebido continua rascunho, não correção existente.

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
`history/gpu-produced-data-plan-record.md`. O que vale da etapa 1: 15.1, 15.5, 15.9, 15.12, 15.13, 15.15 e 15.17; depois,
15.25 e 15.58 (o padrão `cut`), 15.27 a 15.47 (as decisões e o ajuste) e 15.64 a 15.70 (LW-1c).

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

### 15.58 Decisão do usuário: o `cut` é o padrão, e o mecanismo se otimiza (2026-11-16)

"Não tem como jogar Bananza nem Ocarina sem; o mecanismo vai ter que ter; o que tem que fazer é otimizar até o talo"
(capturas do usuário: sem `cut` o Bananza perde as paredes da caverna). Substitui o critério de padrão de 15.48: o
`cut` vira padrão já (`off` continua selecionável), e o custo do mecanismo (15.57) passa a ser o item de desempenho
mais alto do roteiro (`performance-roadmap.md` 5, passo 4). Derrubaria: imagem errada com `cut` num jogo que com `off`
estava certo.

### 15.64 Medida estável da foto: custa ~4,4 ms no Zelda e rende ~9 ms no DK (planejador, 2026-11-17; `logs/2026-11-17-estavel-f38d135/`; 60 s parado; uma partida de cada; janela nova do `perf_report`)

- **Zelda:** foto (`220950`) 50,9 ms, 19,6 FPS, trás ocupada 32,4 e ociosa 18,6 ms por quadro; `entry` (`221213`) 46,5 ms,
  21,5 FPS, trás 32,6 e ociosa 13,9. O custo da trás por draw é igual (11,37 e 11,39 µs): a foto custa **~4,4 ms por
  quadro de trás parada**, não trabalho. **Retirada** da suspeita de 15.63 de que era só aquecimento, e da de uma
  regressão na trás.
- **DK:** foto (`221413`) 36,5 ms, 27,4 FPS; antes, por entrada (`195421`, outro build e partida curta), 45,1 ms.
- **Consequência:** nenhum dos dois modos fixos serve aos dois jogos (a foto dá ~+5 FPS ao DK e tira ~2 do Zelda). A
  escolha tem de ser a automática de 15.61, e corrigir a medida dela (15.62) deixa de ser detalhe.

### 15.65 LW-1c: a escolha entre foto e leitura por entrada, por aluguel com previsão (planejador, 2026-11-17; desenho fechado; classe contrato; substitui o decisor de 15.61)

**Problema (medido, 15.64 e 15.62):** a foto rende ~9 ms por quadro no DK (~340 entradas por corte) e custa ~4,4 no Zelda
(~3,5 por corte); o decisor de 15.61 media errado, começava no modo caro e só trocava depois de dezenas de cortes.

**Ideia:** é o problema de alugar ou comprar. Ler uma entrada pelo caminho antigo é o aluguel (custo `E`, o tempo da
frente no dreno mais a leitura). Tirar a foto é a compra (custo `S`, dreno mais a foto), e depois cada entrada do corte
custa `C` (compor da foto, quase zero). O ponto de equilíbrio é `b = S / (E − C)` entradas.

**Regra, por corte (época):**
1. `n̂` é a média móvel das entradas positivas por corte (só cortes com entrada; alfa 1/4). `S`, `E` e `C` são médias
   móveis (alfa 1/8) do tempo da frente em cada caminho, medidas no próprio caminho: `E` em toda leitura por entrada,
   `S` em toda foto tirada, `C` em toda composição.
2. **Se `n̂ ≥ b`:** compra na primeira entrada do corte (o caso do DK).
3. **Senão:** aluga; se o corte passar de `b` entradas, compra ali (a foto tirada no meio do corte serve o resto).
   Com isso um corte nunca custa mais que duas vezes o melhor possível, mesmo com a previsão errada, e uma mudança de
   cena é absorvida dentro do próprio corte, sem esperar média.
4. **Arranque:** sem `S`, `b = 8`; o primeiro corte aluga até 8 e compra, e já mede os dois.
5. **Renovar a medida parada, sem tranco:** a cada 256 cortes com entrada, um corte que compraria na primeira entrada
   aluga antes até `b` (renova `E`; custa no máximo um `S` a mais); a cada 512, um corte que só alugaria compra na
   primeira (renova `S`).
6. Trocar de aluguel para foto no meio do corte é permitido (um sentido só); a foto continua sendo tirada logo depois de
   um dreno. Retomadas, `held_write_answer=lock`, `cut`, `entry` e `verify` ficam como estão.

**Política:** `gpu_list_reads=auto` passa a ser esta regra e volta a ser o padrão. **Linha de 15.13:** `n̂`, `S`, `E`, `C`
(µs), `b`, cortes comprados na primeira entrada, comprados no meio, só alugados, renovações. **Testes puros** (tiques
injetados): cena tipo DK e tipo Zelda com os números de 15.61 a 15.64, troca de cena no meio, arranque, medida inicial
absurda que se corrige, e a propriedade "custo do corte ≤ 2 × o melhor + renovação"; mutações.
**Esperado:** DK ~36,5 ms e Zelda ~46,5 ms no mesmo build. **Derrubaria:** qualquer um dos dois mais de 1 ms acima do
seu melhor modo fixo.

### 15.69 Segundo delta de LW-B1: o caminho do espelho (planejador, 2026-11-18; `48a8c434`)

- **Reconferência depois do store.** A resposta "segurada" do espelho guarda a faixa na thread; depois do store,
  `CompleteGuestCpuWrite` faz um RMW (`fetch_or(0)`, acq_rel) na palavra do bitmap `listed` e, se a página é de lista,
  sobe a geração. O registro da página pela frente é um RMW na **mesma** palavra, antes da foto: os dois ficam em
  ordem total. Frente primeiro: a CPU vê o bit e invalida a foto depois do store. CPU primeiro: o store acontece
  antes da leitura da foto. O caso do parecer é teste no espelho real.
- **Custo (não medido):** um `lock or` por escrita que o espelho respondeu como segurada; uma leitura de variável de
  thread nas demais.
- **Declarado aberto (LW-D2):** `lock` com página lembrada, NCE, `DeviceMemoryManager::Write<T>`.
- **Rodou:** gpu-written-lists 61 + 16 casos ×6; memory-tracker 39; mutantes 98/98, 33/33 e 10/10; msvc-check 0
  achados. **Não rodou:** jogo; o efeito no FE, que é quem mais usa o espelho.

### 15.70 Parecer do segundo delta de LW-B1 sobre `4a2ba7a7` (revisor, 2026-11-17)

**Veredito:** aprovado no caminho do espelho padrão. [B] abertos neste delta: nenhum.

- **LW-B1 fechado no `mirror`.** `RegisterGpuWrittenListPages` marca `listed` antes da foto. Se o
  registro antecede o RMW da CPU, `CompleteGuestCpuWrite` invalida a geração depois do store. Se o
  RMW da CPU antecede a primeira marca da página, o registro adquire a publicação do store antes
  de copiar. Conferi os ganchos de conclusão em `Memory::Impl` e a sequência dirigida em
  `cache_hooks.cpp`, que exige `CpuGeneration` antes de reunir o aviso e compara a nova foto com `entry`.
- **[D] LW-D2 mantida:** `lock` com página lembrada, NCE e escrita direta do gerenciador seguem fora da
  cobertura. O limite de CL-D20 para escritas em curso continua. O RMW por resposta do espelho ainda
  deve medição no FE antes de promoção.

**Rodou:** leitura do diff, dos chamadores e do teste registrado.
**Não rodou:** suítes já registradas, Windows e jogo.
