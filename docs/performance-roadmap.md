# Roteiro de desempenho: passagem para o próximo planejador

Escrito em 2026-11-16 pelo planejador de desempenho, a pedido do usuário, para quem continuar o trabalho sem o
contexto da conversa. **Leia inteiro antes de agir.** Tudo aqui tem fonte num doc ou num log guardado; o que for
hipótese está marcado. O desenho de cada item mora em `draw-path-plan.md` (seções 23 e 24, e o registro
`history/draw-path-plan-record.md` para rótulos antigos); as medidas, em `findings.md`; as partidas, em `logs/`.

| Item | Estado | Onde |
| --- | --- | --- |
| alvo | provisório (2026-11-18): ~60 FPS, ~16,7 ms, 20% sobre o Fritchii `v6.0` a 50 FPS na sacada (Max Resolution desligado lá); antes ~52 sobre o Lichii | 1 |
| `draw_sides=split` | padrão no `dev` desde 2026-11-16 (imagem confirmada) | 5, passo 0 |
| PD-1b, a thread auxiliar do draw | `parado`: ~1 ms no Ocarina, abaixo do portão; `parallel` fica opcional (`draw-path-plan.md` 26.2) | 5, passo 1 |
| perfil de CPU sem estatísticas | `encerrado`: o guardado de 12/11 responde (6) | 6 |
| escritas de registrador (ST-1) | `parado`: o corte feito não rendeu; espera o perfil | 5, passo 3 |
| esperas da placa e custo do `cut` | LW-1 e `auto` no `dev`; o `auto` mede errado (15.62, pendência); **o próximo é C-3**, o acquire sem dreno (`ocarina-walk-design.md` 40) | 5, passo 4 |
| revisão em lote | MD-B1 virou deixa MD-D2; PD-2 E1–E3 `aprovado`; E4 `aprovado` para validação | `draw-path-plan.md` 29.15 |
| PD-2 (thread de render) | E1 a E4 no `dev`, padrão `off`; a rodada com `render_thread=on` pode seguir; B6 a B8 no sexto delta (E segue a thread dos métodos), à espera do revisor; D4 mantida | `draw-path-plan.md` 29.16, 29.17 |

## 0. Estado e decisão de 2026-11-17 (revisão pedida pelo usuário, feita nos logs e no código)

- **No `dev`, conferido em log:** `cut` padrão (imagem do DK e do Zelda); `split` padrão (imagem igual, sem ganho);
  PD-1b opcional (~1 ms); LW-1, a foto por corte, padrão (`verify` 0 diferenças; DK ≥ +4 FPS; Zelda ~2 ms a mais na
  frente, medida estável em 15.64: Zelda −4,4 ms, DK +9); **`auto` padrão de novo, por aluguel com previsão
  (LW-1c, 15.65, `44510157`..`11ad964d`), sem build ainda**. Causa do erro do decisor antigo (relato do implementador,
  lido no código): a amostra incluía o primeiro dreno de cada corte, que é custo comum aos dois caminhos.
- **Onde o Zelda perde para o Fritchii (medido):** a trás dele fica ociosa ~3,7 ms por quadro, a nossa ~14; o draw dele
  custa ~13 ms por quadro, o nosso ~15 a 17 (`draw-path-plan.md` 26.3). Quem para a nossa trás: acquire de semáforo
  1.506 drenos/s, memória de macro 1.395/s, o resto é pouco (passo 4).
- **Rodada de `c2502df6` (`draw-path-plan.md` 27.1):** a escolha automática das listas acertou (Zelda 46,1 ms, DK
  36,7 ms). **C-3 encerrado:** só 24 de 2.460 acquires/s seriam respondidos sem dreno. **O próximo passo são as leituras
  de memória de macro que ainda drenam** (1.395/s, 292 ms/s de frente esperando em `173845`; MD, `draw-path-plan.md` 14):
  primeiro saber por que a foto falha nelas (os contadores de MD no nível completo dizem o motivo). Depois, o que
  sobrar do draw (DP, ST-1), com um perfil nosso na sacada. LW-2 e a pré-compilação ficam atrás.
- **Memória de vídeo que enche ao andar: o próximo passo de código** (`gpu-contract-inventory.md` 7.10.37, desenho
  fechado). Causa verificada: o coletor não apaga alvo escrito pela GPU abaixo de `expected_memory` (~11,8 GiB em
  `Aggressive`), e acima apaga baixando e esperando a GPU. Correção: varredura que apaga cedo e sem baixar o alvo
  substituído (porte próprio do `EXP58` do Fritchii). A linha de memória de vídeo no relatório básico mede o efeito.
  As leituras de macro (MD) ficam logo atrás: a medida por causa está no `dev` (`b8ff5af5`), a ler numa partida `full`.
- **O Fritchii mede o Zelda com remendos de título ligados (lido em `xFritchx` `patch_manager.cpp`, `BUILTIN_PATCHES`):**
  "Max Resolution (built-in)", padrão, força o caminho de resolução dinâmica desligada (um desvio em `main`+0x805BD0,
  build `E0F3CCFA…`), então lá os alvos não mudam de tamanho; e "Dynamic FPS by Dark". **A comparação de 26.3 não é no
  mesmo terreno.** Aqui isso só entra como mod visível em Add-Ons (`AGENTS.md` 4, perfil por título como dado), nunca
  em código. Teste sem código passado ao usuário (2026-11-17): o `pchtxt` de Max Resolution; se a `vram` parar de
  encher andando, a resolução dinâmica é o gatilho confirmado. A varredura de 7.10.37 continua sendo a correção geral.
- **Rodada de `c41dc510`, Zelda andando (`logs/2026-11-17-varredura-c41dc51/`, uma partida por braço, nível 1):**
  sem mods (`083651`) a varredura apaga 70 a 240 imagens/s (100 a 390 MiB/s) sem alarme e a memória ainda sobe de 5,2
  para 11,9 GB em ~110 s; com Max Resolution e Dynamic FPS carregados (`084913`; `Applying IPSwitch patch` no log) sobe
  de 6,1 para 12,5 GB em 40 s. **Nos dois, ao bater no teto (11,8 GB) o coletor a derruba para ~7 GB e ela fica** entre
  6,2 e 7,9 GB (50 s observados com mods, 20 s sem), com o coletor apagando 60 a 140/s abaixo do teto; antes da primeira
  batida ele apagava 0 a 75/s. O FPS oscila de 15 a 28 com 6 ou com 11 GB: quem custa é a criação, não a memória cheia
  (**retirada** da hipótese de que o FPS caía pela memória). Média andando 20,9 FPS sem mods e 18,2 com (rota e
  velocidade do jogo diferentes: não é A/B).
  - **O Max Resolution não baixou a criação: 260 a 410 imagens/s com ele, 140 a 470 sem. Retirada:** "a resolução
    dinâmica é o gatilho" como causa única. Com o mod a varredura cai a ~0/s depois dos 93 s (coerente com tamanho
    fixo; **inferido**, o nível 1 não mostra tamanhos) e ~250 apagadas/s não são do coletor nem da varredura. No log
    completo sem mods (`084040`) esse resto é todo o descarte de contidas (linha P8: o item 11 fecha o item 7).
  - **Partida `keep` (`181057`, build `225fa73`, mesmo código; mods, nível 1): o descarte não custa quadro.** No trecho
    estável andando, `keep` contra `discard` (`084913`): 19,83 e 19,87 FPS; trás ocupada 33,8 ms nos dois; criadas
    209 e 333 por segundo; memória média 8,8 e 7,0 GB (com `keep` oscila de 7,5 a 11,1). O resto das apagadas vai a
    zero com `keep`: **era o descarte (verificado)**. **Retiradas:** "o descarte fabrica o custo" (de novo, como em
    7.10.30) e "quem custa andando é a criação de imagens" (37% a menos de criações, mesmo quadro). `discard` fica.
    Com `keep` a varredura volta a apagar 20 a 180/s: há alvos de forma diferente sobre a mesma memória mesmo com o
    Max Resolution (**retirada** de "tamanho fixo"). Andando estável são ~50 ms, parado ~46: o que falta está no
    quadro parado (2), não na memória. **Esta linha está encerrada como alavanca de FPS.**
  - **Piso do coletor (lido em `texture_cache.h`, construtor e `TickFrame`):** nesta placa em `Aggressive` ele não roda
    abaixo de `minimum_memory` (5,1 GB) e só leva alvo escrito pela GPU acima de 11,8 GB. Ficar em 6 a 8 GB é o
    desenho herdado, não vazamento; o Fritchii fica em 5,2 a 5,7 GB (7.10.29).
  - **Decisão do usuário (2026-11-17): parar de pedir partidas e de empilhar mudanças.**
- **Leituras de macro que drenam, por causa (`084040`, Zelda andando, nível completo, 20 relatórios; MD, 14.3):**
  14.225 leituras/s, 1.593 drenam (239 ms/s de frente esperando, a maior parcela dos drenos por tempo; acquire de
  semáforo 198). Das que drenam, 1.409/s são "escritor sem faixa ou espera desde a foto": a última causa é o
  `wait_for_idle` do 3D em 1.011/s e o do puller em 301/s; 1.140/s têm **também** uma nota sem faixa, que é o upload
  inline da engine de compute (`DeferUnranged`, ~26 mil/s). Manter a foto só através da espera responderia 192/s,
  todas com as mesmas palavras (0 diferentes).
  - **Levantamento no código (subagente; conferido por amostragem em `macro_read_sim.h` `Classify`, `gpu_split.h`
    `NoteOtherEngineEntry` e `kepler_compute.cpp` `FrontRunMacro`): são três regras, não duas.** Toda entrada da
    engine de compute é anotada como dispatch, e `Classify` testa "sem faixa" antes de "dispatch": dar faixa ao
    upload de compute só troca o motivo da recusa. O jogo roda ~13 mil macros de compute por segundo. Os contadores
    de hoje não dizem quanto cada regra rende. **Decisão: não construir às cegas.**
  - **O que os perfis guardados dizem (`draw-path-plan.md` 26.3):** a frente do Fritchii passa ~6 ms por quadro em
    `Drain`; a nossa, ~22. Leituras de macro e acquire de semáforo somam 88% da nossa espera. O Fritchii mediu o
    bloco do acquire sozinho em 618 → 434 ms/s de espera e +6 a 10% de FPS (`ocarina-walk-design.md` 40): cada peça
    vale pouco, o conjunto vale ~10 ms (leitura dos perfis, não medida).
  - **Como o Fritchii responde a leitura de macro (subagente, lido em `xFritchx` `85c513f`, não rodado; relato em
    `.git/md-ref-survey.md`, não versionado):** foto por página só na leitura `0x158`; ela **ignora** as esperas do jogo
    (`wait_for_idle`, bit de sync) e os draws; um dispatch custa uma espera parcial, até a trás passar por ele, e a
    página é conferida contra as faixas que a trás gravou; antes de acertar, a frente consulta o cache de queries
    (`HasCachedReports`). Classifica os métodos de compute (só lançamento de QMD é dispatch; upload inline com faixa,
    por espelho dos registradores) e espera muito menos no corte de lista. Medida deles: "0 diferenças em 235 mil
    leituras"; Lake Hylia 46,5 → 52,3 FPS.
  - **O que não se porta:** ignorar a espera é regra relaxada sobre parâmetro de macro (`AGENTS.md` 4, comandos
    exatos) e `HasCachedReports` é a frente consultando cache (invariante). **A forma exata não rende** na leitura que
    vem logo depois do `wait_for_idle`: a frente teria de aguardar a trás passar pela espera, que é o dreno de hoje.
    Ganho só respondendo antes de a trás confirmar, em página sem escrita da GPU (`GpuWrittenPages`) e sem report,
    com alarme contado: é relaxar a regra, decisão do usuário. E nenhum contador guardado diz quantas das 1.409/s
    caem nessas páginas, nem separa lançamento de QMD das outras entradas de compute.
- **Levantamento no Lichii `build-341` (`9c9a1dfa`; subagente, lido, não rodado; relato em `.git/lichii-sync-survey.md`,
  não versionado). É outro desenho, não o do Fritchii:** não há foto de leitura de macro nem os interruptores de lá.
  - **`Maxwell3D::FrontRunOnBack` (só no Lichii): exato por construção.** `TuringMacroInterpreter::AnalyzeEffects`
    interpreta o código da macro por todos os caminhos e diz que métodos ela pode escrever. A macro que lê memória
    pelo `0x158`, não usa a RAM de dados, não calcula método e só escreve registradores de estado é enfileirada
    inteira para a trás, que lê em ordem; a frente marca esses registradores como "da trás" e só espera
    (`WaitUntil(posição)`, mais estreito que o dreno) se for ler um deles. Macro que desenha fica na frente. **Para as
    elegíveis, contorna o MD-B1: não há foto.** A parcela elegível das nossas ~1.600 leituras/s que drenam é
    desconhecida: contar antes de portar.
  - **Para a macro não elegível o Lichii espera o último draw na fila** e só drena se a faixa estiver suja, consultando
    o cache pela frente (não se porta). Imagens: nem ele nem o caminho de uma thread só as descarregam nessa leitura.
  - **O resto é relaxado ou é peça nova:** acquire `gequal` respondido pela última liberação anotada (assume que as
    palavras só avançam) e sondagens sem dreno com válvula de 1 ms; corte de lista que só espera compute e cópia
    antes do último sync; `wait_for_idle` sem espera; lista escrita pela GPU copiada no produtor, suspendendo só o
    canal; `Nx2ListIndirect` (a macro de compute roda em marcadores e a trás despacha indireto). "Native compute write
    mark" é regra do cache na trás (extensão de escrita tirada do shader), a frente não a vê.
  - **Ordem (planejador):** (1) portar `AnalyzeEffects` como cabeçalho puro e contar, só estatística, quantas leituras
    que drenam são de macro elegível e por que as outras não; (2) `GpuSplit::WaitUntil`; (3) `FrontRunOnBack` com
    política e `verify`. As peças relaxadas não entram sem decisão do usuário.
- **Partida da contagem (`logs/2026-11-18-macros-4d3910d/` `061819`, sacada, nível completo; primeira compilação
  real do lote de 18/11, compilou):** **uma única macro lê memória, a `0x142`, e é elegível** (escreve `0x154`, `0x155`,
  `0x158` e `0x556`, o modo de `render_enable`: é a renderização condicional lendo o resultado de query). Dela são
  todas as ~18 mil leituras/s e todos os 1.360 a 1.425 drenos/s de leitura de macro (152 a 166 ms/s de frente
  esperando; acquire de semáforo 156 a 160). Todas as leituras que drenam caem em **página de report**; em ~1.080/s
  há escrita de report na fila sobre as palavras (o dreno espera um resultado que ainda não saiu); palavras
  diferentes da leitura drenada em 6 a 10/s, só nesse grupo. A guarda de MD-B1 não custou nada aqui (0 leituras em
  página escrita pela GPU; 0 páginas viraram escritas durante o dreno). **Decisão: portar o `FrontRunOnBack`**; a
  foto ampliada (what-if) responderia só 69 a 104/s e fica encerrada. Não é medida de velocidade (14,3 FPS no
  nível completo, memória em `Conservative`).
- **`macro_on_back` entregue, delta `aprovado` (7.6) (`e27f9380`..`ab563d3c`; porte próprio do `FrontRunOnBack` do xLichx `9c9a1dfa`; classe
  contrato; padrão `off`):** a chamada de macro elegível vai inteira para a trás (`GpuSplit::DeferWords`), que a roda
  num motor próprio e lê a memória pelo caminho da leitura drenada; a frente marca os registradores do conjunto de
  escrita como "da trás" por posição do anel (`macro_on_back.h`, puro) e só espera (`GpuSplit::WaitUntil`) ao ler um
  deles por `MME_READ`, ao escrever sob shadow em replay, ou na troca de código. A frente não tem consumidor de
  `0x556` por draw. `verify` confere uma chamada em quatro contra uma execução a seco na frente (palavras lidas,
  escritas, valores, visão da frente), com dois drenos por conferência. **Hipóteses declaradas:** os métodos que a
  trás pode ter não escrevem memória do jogo (por isso a chamada não anota nada no rastreador de MD); na janela entre
  um escape na trás e a sua descoberta a frente pode usar cópia velha (como na referência; contado, deve ser 0). O
  código do motor (`FrontRunOnBack`, `RunOnBack`, `WaitUntil`) só passou no msvc-check: o modelo aleatório cobre o
  cabeçalho puro. Pedido em 6.
  - **Primeira rodada (`307383d`, `073925` `verify` e `074230` `on`): correto e lento.** `verify`: 0 diferenças em 693
    conferências/s, 0 escapes, 0 esperas da frente pelos registradores. Mas 4 FPS nos dois modos: cada chamada na trás
    custava 147 µs, porque a leitura descarregava as **páginas inteiras** e um report pendente em qualquer outro ponto
    da página fazia esperar a GPU. Corrigido: a trás descarrega só as palavras lidas, como a leitura de uma thread
    (`ReadMacroMemory`). São ~1.250 chamadas por quadro: o custo por chamada na trás é o número a vigiar.
  - **Medida depois da correção (`logs/2026-11-18-macro-on-back-c11d0ec/`, sacada, nível 1, uma partida por braço no
    mesmo build):** `on` 48,9 ms (20,5 FPS), `off` 52,1 ms (19,2 FPS): **−3,2 ms**. Trás ociosa 17,4 → 10,9 ms por
    quadro; trás ocupada 34,7 → 37,9 (a macro passou a rodar nela). **A frente continua esperando a trás o mesmo
    tanto (22,6 → 24,1 ms):** a espera que saiu das leituras de macro foi absorvida pelos outros drenos (acquire).
    Ressalvas: draws por quadro 2.855 e 3.045 (não iguais); a janela do `on` ainda assentava (−5%). **O "antes" deste
    build é 52 ms, não os 46 de `c2502df6`:** a memória está em `Conservative` e o coletor trabalha no teto (4,9 GB
    usados contra 4,7 esperados; 150 a 230 imagens criadas/s parado, 61 a 101 apagadas/s pelo coletor). As rodadas
    de velocidade voltam a `Aggressive`. Padrão continua `off` até a rodada padrão com FE e DK.
  - **Mais duas partidas com `on` (`080005`, `080340`) e duas capturas do FE:** Zelda em `Aggressive` 45,3 ms (22,1 FPS;
    trás ociosa 10,3 ms; sem braço `off` em `Aggressive` neste build, então não é A/B). **FE na praça: nenhuma macro
    elegível roda** (0 linhas `[MacroOnBack]`), 37,6 ms no nível 1 e 28 FPS sem estatísticas, iguais ao de antes: sem
    efeito, sem piora. Falta o DK. O padrão passa a `on` no `dev` quando a E1 entrar (mexem no mesmo registro).
- **Decisão do usuário (2026-11-18): avançar tudo o que der e bisseccionar depois.** "É mais rápido avançar tudo
  possível e depois ter que fazer bisect do que ficar a cada micro passo testando pra ver se não perdemos 1 FPS." As
  etapas de PD-2 (`draw-path-plan.md` 29) seguem em sequência sem rodada por etapa; commits pequenos e compiláveis
  para o `git bisect`; a medida se pede quando houver ganho a explicar (E4), e a pergunta passa a ser por que o
  ganho foi menor que o previsto, não se perdemos 1 FPS. Os ~3 ms sem causa de 29.2 ficam anotados, sem partida.
- **Decisão do usuário (2026-11-18): relaxar é permitido sob política, pensando no perfil por jogo** (`plan.md` 4); o
  padrão fica o mais compatível e rápido possível, e seguir com o que falta dos planos e encaixa sem problema maior.
  **O perfil de políticas por título é ajuste fino para quem quiser e fica no `backlog.md`, fora da fila.** Rigor
  continua (teste que falha sem o código, política por peça, contador, commit pequeno), mas não trava a fila
  (`AGENTS.md` 1 e 4). **O relaxado é o padrão quando não tem colateral grave** (imagem errada, travamento,
  jogo de referência que piora); com colateral num jogo, sai do padrão e fica selecionável. Fila, uma política por peça: (1) acquire respondido pela última liberação anotada e sondagens sem dreno com válvula de 1 ms
  (Lichii; é quem absorveu a espera que o `macro_on_back` tirou); (2) corte de lista que só espera compute e cópia
  antes do último sync; (3) `wait_for_idle` sem derrubar a foto de MD; (4) E5 de PD-2. Exatos pequenos do v6 entre
  elas: download da corrida inteira, relógio inline, leituras de volta em fila própria.
- **Método:** partidas com 60 s parado na cena; rodada padrão (6); nada de A/B sem mudança de padrão.
- **Overlay de desempenho com o contexto da captura (usuário, 2026-11-17; a fazer junto do LW-1c, classe localizada):**
  no overlay que já existe (`yuzu/render/performance_overlay.cpp`, Ctrl+V), embaixo do gráfico, três linhas: as políticas
  fora do padrão (`nome=valor`, ou "padrão"), o nível de `EDEN_BACK_THREAD_STATS` e o tempo desde o início do jogo. Mais
  quatro, todas de valor que já existe e só é lido na atualização do overlay: quadros acima de 40 ms por minuto e `1% low`
  dos últimos 60 s (das amostras que o gráfico já guarda); shaders compilando agora (`ShadersBuilding`); "estável" ou
  "assentando" (metades dos últimos 60 s); memória de vídeo usada e orçamento (`GetDeviceMemoryUsage`). **O overlay não
  coleta nada enquanto está escondido** (hoje abre já com histórico: corrigir). Nada na barra de baixo nem contador novo
  no caminho do draw. Motivo: capturas do mesmo build deram 24 e 27 FPS e não dizem
  o que estava ligado; a variação de 24 a 27 entre sessões, sem estatísticas, segue sem explicação (item de
  investigação).

## 1. O objetivo, em uma frase

**Ocarina na sacada 20% acima do fork mais rápido na mesma máquina, sem nenhum caminho por jogo** (`plan.md` 4).
**Referência trocada em 2026-11-17 (usuário, capturas dos quatro emuladores):** sacada: Lichii `build-341` 43 FPS
(23,3 ms), Fritchii `v5.8.4` ~35 a 37, Eglantine `nx2 rc4` 31, nós 22 a 24; praça do FE: nós ~27 (37,0 ms, com
estatísticas), Lichii 22, Fritchii 13, Eglantine 13 (portátil e compilando shaders: vale pouco). O alvo passa a
**~52 FPS, ~19,4 ms**. Hoje ~42 ms sem estatísticas: faltam ~23 ms. **O piso medido sem draw nem compute é 19,5 ms**
(`draw-path-plan.md` registro 22): o alvo pede baixar também esse piso, o que nenhum passo de 5 faz hoje. O Lichii
é rápido no Zelda sem afundar o FE: os levantamentos de sincronização, feitos no Fritchii, têm de ser refeitos nele
(leitura de macro, acquire, corte de lista, custo por draw). Ressalvas: uma captura de cada, câmera do Lichii um
pouco diferente, mods de cada um não conferidos.

**Fritchii `v6.0` (`c36d853`, 2026-11-18; captura do usuário na sacada, com o overlay dele):** 50 FPS, 20,8 ms, `low` 46,
"Limited by render", ainda preparando shaders (2%) e com **"up to 1080p", isto é, Max Resolution desligado** (o v6 o
desliga por padrão; nós medimos com ele ligado: não é o mesmo terreno). Tempo por thread, por quadro: frente 18,8 ms,
trás 19,3, **render 19,3 (a terceira thread, que grava os draws)**, jogo 12,8. **Leitura:** as três threads da GPU dele
somam ~57 ms de trabalho por quadro, o mesmo tamanho dos nossos ~56 (frente ~24, trás ~32); a diferença é que lá
correm sobrepostas e o quadro é o da mais lenta. Não fazemos o dobro do trabalho: fazemos em série. Com sobreposição
perfeita das nossas duas threads o quadro seria ~32 ms; passar disso pede dividir a trás (PD-2), como eles fizeram.
O alvo passa a ~60 FPS (o estado do Max Resolution não explica a distância: o nosso limite é a CPU, e a GPU dele está 41% ocupada). **Praça do FE no v6:** 24 FPS, 40,4 ms (frente 39,2, trás 23,6, render 40,1); nós ~27 (37,0 ms com estatísticas). Ainda à frente, por ~10%, não mais pelo dobro (o v5.8.4 fazia 13). As notas do v6 trazem
ainda: build otimizado por perfil (+6,5 FPS sozinho, lá), relógio lido sem sair do código compilado, cache de código
único para os núcleos, sombras arredondadas em degraus, threads da GPU com núcleos próprios.

O usuário joga no Fritchii se não formos generalistas **e** rápidos. Generalista quer dizer: FE, Bananza, Pokopia e
Ocarina com o mesmo código (`AGENTS.md` 4).

## 2. Onde o tempo está (Ocarina, sacada, nível 1 de estatísticas, por quadro de ~46 ms)

| Parcela | ms | Fonte |
| --- | --- | --- |
| preparo de draw na trás (~2.900 draws) | ~17 | registro 22; `logs/2026-11-16-quietas-6d70cdc/` |
| entradas do anel fora de draw (escritas de registrador e o que disparam) | ~10 | idem |
| compute, upload inline, clear | ~3,4 | idem |
| a frente parada esperando a placa, com a trás ociosa | ~7 a 8,5 | `draw-path-plan.md` 23 |
| a frente trabalhando sozinha, com a trás ociosa | ~5 a 7 | 23 |

- A trás fica ocupada ~32 ms e ociosa ~14 ms. A frente nunca espera o jogo.
- **A thread principal do jogo não é a parede:** ela gira em espera (8 milhões de leituras de relógio por segundo).
- Por draw, com o draw já reordenado (`draw_sides=split`): lado das texturas 2,55 µs, lado dos buffers 3,67 µs,
  resto 1,40 µs (partida `173140` de `logs/2026-11-16-lados-12bc77a/`, nível completo, que infla os valores).

## 3. O que está no `dev` e o que cada coisa rendeu

Todas são políticas L4 (`env-switches.md`), desligáveis com `EDEN_POLICY=nome=valor`.

| Política (padrão) | O que faz | Rendeu | Conferência |
| --- | --- | --- | --- |
| `held_write_answer=mirror` | resposta de escrita segurada sem a trava dos caches | FE 25 → 28 FPS junto com a de baixo | `verify` com 9 divergências em 30 s, da corrida prevista |
| `macro_memory_reads=snapshot` | leitura de memória de macro sem drenar a trás | ~1 FPS no Ocarina | `verify` com 0 palavras diferentes |
| `draw_shortcuts=on` | chave do pipeline, bind de índice e reescala só quando mudam | nada mensurável | 0 diferenças |
| `guest_counter_read=plain` | relógio do jogo sem as barreiras do `rdtsc` | não isolado | sem A/B |
| `quiet_invalidations=on` | invalidação que não muda nada não pega as travas | trás −2,7 ms entre builds | 0 divergências |
| `ring_shortcuts=on` | caminho curto para escrita de macro sem efeito, uniforme sem tradução, report menor | **nada**: 45,9 ms com e sem (`173530`, `173707`) | 0 divergências |
| `draw_sides=legacy` | `split` é o draw reordenado em dois lados, numa thread | nada por si (é pré-requisito) | 100% divisível, 0 erro de faixa, 0 conflito de flag |
| `diag_skip=off` | diagnóstico de teto: pula chamadas de draw, draws ou draws e dispatches | não é para jogar | ver armadilha 4.2 |
| `gpu_written_lists=off` | `cut` é o que desenha grama e folhas no Ocarina | o FE com `cut` fez 28 FPS em `12bc77a` | ver 5, passo 0 |

**Lição dos cinco lotes de corte pequeno:** somados deram uns 3 ms de 46. Corte de menos de 3 ms por quadro não
aparece acima do ruído e não deve mais ser iniciado.

## 4. Armadilhas em que já caímos (cada uma custou pelo menos um dia)

1. **Captura de tela não é medida.** No mesmo ponto, sem mudar nada, as capturas foram de 22 a 27 FPS entre sessões.
   Compare só pelo CSV (`perf_report.py`), com o **mesmo nível de estatísticas** nos dois braços, na mesma sessão,
   alternando. A primeira partida de um build novo não vale (compila shaders).
2. **Diagnóstico tem efeito colateral.** O `diag_skip` de draws fazia a apresentação cair num caminho de CPU de
   10 ms e o jogo mandar um terço a menos de draws; li o empate como "o draw não é crítico" e estava errado. Antes de
   concluir de um diagnóstico, leia a linha `Back thread:` da própria partida e os draws por quadro.
3. **O nível de estatísticas muda o quadro:** ~42 ms sem, ~46 no nível 1, ~59 no completo. Custo por entrada ou por
   draw medido no nível completo está inflado. Nunca compare níveis diferentes.
4. **"Trás ocupada + esperas = quadro" fecha por coincidência.** Dos 13,4 ms de "outras threads esperando a placa",
   ~10,6 são a thread de fences, que não segura ninguém. Só duas esperas param a frente (23).
5. **Palpite não é resultado.** Previ ganho ao desligar `use_reactive_flushing`: caiu de 27 para 20 FPS e estourou a
   imagem. Escreva o número esperado antes de medir e marque como hipótese.
6. **As opções do menu já estão no melhor valor testado** (`settings-audit.md` 2). `gpu_accuracy=High` desliga a
   divisão da GPU: não é teste válido. Não gaste rodada do usuário com opção de menu.
7. **Memória unificada por leitura direta provavelmente não rende:** os dois recomps do mesmo jogo voltaram a
   espelhos na placa (`draw-path-plan.md` 24.1). Não retome UM-2 sem uma medida nossa.
8. **A nuvem não compila nem roda o que importa.** `vk_*`, `buffer_cache.h`, `texture_cache.h`, `gpu_split.cpp`,
   `maxwell_3d.cpp` só passam pelo `msvc-check` (sintaxe). O build do usuário é a primeira compilação. Não empilhe
   mais de dois lotes sem um build dele no meio.
9. **Toda mudança de comportamento precisa de uma conferência embutida** (modo `verify`, ou autoconferência com
   estatísticas completas) e de uma política que a desligue. Foi o que evitou regressão silenciosa até aqui.
10. **Docs no teto de tamanho:** `draw-path-plan.md`, `code-index.md`, `windows-pending.md` e `backlog.md` estão a
    poucos KB do limite. Antes de acrescentar, mova o que foi substituído
    (`docs_check.py archive docs/<doc>.md <rótulo>`). Rode `docs_check.py --check` **e leia a saída** antes do push:
    já subi commit com `PROBLEM` por encadear o push no mesmo comando.
11. **Subagente:** até três Sonnet ao mesmo tempo, Opus um por vez; quem roda no Sonnet não abre subagentes (`AGENTS.md` 2). Um subagente que reenvia o
    mesmo relato em laço deve ser parado. O relato dele é relato: confira no código o que for usar.
12. **Um planejador só desde 2026-11-16** (`draw-path-plan.md` 25.2): as listas escritas pela GPU (`cut`,
    `gpu-produced-data-plan.md`) e os shaders também são deste roteiro; não há com quem combinar.
13. **Dois harnesses não compilam desde antes** (`command-list`, `gpu-contract`): não conte com eles.

## 5. O caminho, em ordem, com portão em cada passo

Regra geral: **um passo por vez, número esperado escrito antes, medida por CSV, e uma decisão escrita no doc.** Se o
passo não entregar o mínimo, pare e siga para o próximo; não tente salvar com ajustes.

**Passo 0. Fechar o que a rodada de `12bc77a` deixou pronto. Feito em 2026-11-16 (`draw-path-plan.md` 25.1).**
- Imagem de `oot-split` igual à de `oot-play`: sim; `draw_sides=split` é o padrão.
- FE com `cut`: imagem certa. Os `Unmapped Device ReadBlock` de `172739` não são do `cut`: 3,2 por segundo com e sem
  (`gpu-produced-data-plan.md` 15.56).
- Fritchii: 37 FPS na captura; alvo ~44 em `plan.md` 4.
- **O que a comparação ensinou (hipótese de 25.1):** a distância para o Fritchii parece estar nos ~14 ms em que a
  trás fica ociosa (as esperas que param a frente), mais do que no preparo do draw. PD-1b continua o primeiro passo
  de código (ordem do usuário), mas o passo 4 sobe de peso, e o perfil do Fritchii decide quanto.

**Passo 1. PD-1b: o lado das texturas numa thread auxiliar** (`draw-path-plan.md` 24, contrato de PD-1).
- Pronto: o corpo `split` (24.3) e as sondas que provam a independência (linha `Draw sides`).
- **Desenho fechado em `draw-path-plan.md` 26:** contexto por draw no lugar dos rascunhos `thread_local`; portão
  "só da trás" (scheduler, staging, blit, passadas de compute, `FlushRegion`) que, na auxiliar, pede à trás e espera;
  cursor de descritores por lado; exceção relançada na junta; a trás segue com as duas travas. Política
  `draw_sides=parallel`, padrão `split`.
- **Esperado (hipótese):** −4 a −6 ms por quadro no nível 1. **Portão:** se der menos de 2 ms, ou travar, desligar,
  registrar e ir ao passo 2. A máquina tem 6,1 de 8 núcleos ocupados; a auxiliar ocupa mais um.

**Passo 2. O perfil de CPU que falta** (ver 6; respondido pelo guardado de 12/11, ver 6). Sem ele não se sabe onde estão os ~10 ms das escritas de
registrador nem quanto do preparo de draw é de fato nosso sem estatísticas.

**Passo 3. Escritas de registrador (ST-1).** O corte por escrita (`ring_shortcuts`) não rendeu, então a hipótese
"o custo é o caminho por entrada" caiu. Só volte aqui com o perfil na mão. Candidatos, por ordem de tamanho medido
no nível completo (23): report por draw, palavras de uniforme, `render_enable.mode`, `draw.begin` repetido.

**Passo 4. Esperas da placa e o custo do `cut` (o passo em curso desde 2026-11-16; `cut` é padrão, 15.58).**
- **Quem para a trás no Zelda (partida `173845`, nível completo, 2026-11-16):** drenos da frente por origem: acquire de
  semáforo 1.506/s (205 ms/s de frente esperando), memória de macro 1.395/s (292 ms/s), acquire nativo 572/s, lista 740/s,
  corte 126/s; a trás fica ociosa ~12 mil vezes/s, ~22 µs cada (~14 ms por quadro). **O próximo item é C-3** (acquire
  respondido pela palavra, porte do Fritchii `547ce11` com a guarda de `f33124b`; pré-desenho em `ocarina-walk-design.md`
  40; lá: drenos do acquire 4.165 → ~50/s). Depois, as leituras de macro que ainda drenam (MD, `draw-path-plan.md` 14).
- **LW-1, uma leitura por corte** (15.59): a frente drena e baixa uma vez por corte e compõe as outras entradas de uma
  foto. Bananza: de ~15 mil drenos/s para ≤ ~150. Ocarina: ~1 ms. `verify` embutido.
- **LW-2, a cópia no produtor** (15.48 item 2, como o Fritchii): tira a espera da GPU no download, o que sobra no
  Ocarina (~3 ms por quadro).
Medida de antes (23): ~7 a 8,5 ms com a trás parada:
- leitura de lista escrita pela GPU (8 por quadro, 2,8 ms): os recomps deixam o argumento na GPU e usam draw indireto
  com contagem (24.1). É o maior ganho único conhecido; o mesmo trabalho tira o custo do `cut` no Bananza (25.2);
- acquire forçado (4 a 5 ms): sem desenho. Primeiro saber o que são os 13 MB/s de downloads que ele entrega.

**Passo 5. PD-2: segmentos de draws gravados em paralelo** a partir de fotos de estado (24.1). Só depois de PD-1b
medido. É o que os recomps fazem e é a única via conhecida para passar muito de 35 FPS.

**Expectativa honesta (hipótese):** passos 1 e 4 juntos levam o quadro de ~46 para ~33 a 36 ms no nível 1. O alvo de
~49 FPS pede também o passo 5.

## 6. O que pedir ao usuário (ele não gosta de rodada extra: peça pouco e de uma vez)

**Acquire com a tabela publicada (2026-11-19; `draw-path-plan.md` 30.6), Zelda na sacada, 60 s parado, sem `render_thread`:** primeiro `EDEN_POLICY=acquire_answer=verify` (`wrong`, `unlanded` e `decreased` têm de dar 0; "met by a published release" por produtor é o que seria ganho; não mede velocidade); depois `EDEN_POLICY=acquire_answer=noted` (mede: `Split drains by caller` contra os 441 ms/s e o tempo de quadro). **`front_publish` (2026-11-19):** Zelda na sacada com `EDEN_POLICY=front_publish=back-idle`: na linha `Split handoffs`, "back idle N/s" diz quantas vezes o gatilho agiu; compara-se o tempo de dreno da frente e o quadro com a partida sem política. **Sem código novo (2026-11-19):** Zelda na sacada, sem `render_thread`, com `EDEN_POLICY=native_acquire_fences=quiet`: mede os ~60 ms/s de `releasing fences` com 0 acertos (log `205341`). **PGO (experimental, nunca compilado):** os três passos de `tools/windows/README.md`, "PGO build"; antes, conferir que o `vibeden.ps1` novo abre.

**C-3 (`draw-path-plan.md` 30.3), com `EDEN_BACK_THREAD_STATS=1`.** Zelda na sacada, 60 s parado, e FE na praça
com `EDEN_POLICY=acquire_answer=verify`. `unlanded` tem de dar 0, e "met by a queued release" contra
"no queued release" diz quanto a regra responderia. A medição de velocidade do Zelda com `acquire_answer=noted`
aguarda C3-B2.

**Rodada da E4 aprovada pelo revisor (`draw-path-plan.md` 29.15)**, com `EDEN_BACK_THREAD_STATS=1`. Os alarmes "E waited for R holding a cache lock" e "waits that could not move the cap" têm de dar 0.
(1) Zelda na sacada com `EDEN_POLICY=render_thread=on`: mede o ganho e mostra se a imagem sai certa; (2) Zelda na
sacada com `EDEN_POLICY=render_thread=verify`: conferência da visão (não mede velocidade); (3) FE na praça com
`render_thread=on`: imagem e quanto fica emprestado; (4) se der, um perfil de CPU do Zelda com `on`. O "antes" é o
guardado (`logs/2026-11-18-e1-9ebcd7b/`). Se não compilar, basta o erro do MSVC.

**Rodada padrão (usuário, 2026-11-17: "cansado de fazer log de A e B, aí muda de B pra C, aí tem que fazer A e C"):**
sempre as mesmas três partidas, FE na praça, DK na caverna e Zelda na sacada, só com `EDEN_BACK_THREAD_STATS=1` e
nenhuma política escrita. O usuário **nunca refaz o "antes"**: o planejador compara com a rodada padrão anterior
guardada e só pede repetição com motivo dito. **Exceção (usuário, 2026-11-17):** quando um padrão muda, o braço
com o padrão antigo vem junto no mesmo build, salvo se o padrão novo já foi medido antes, quando ainda era opcional. Partida de conferência (`verify`) só quando entra mecanismo novo, uma vez,
dita como "não mede velocidade". Todo pedido diz para que serve cada partida, em português, não só o nome da política.

**Respondido por logs guardados, sem rodada (usuário, 2026-11-16: "cuidado pra não ficar pedindo log só por costume"):**
- os `Unmapped Device ReadBlock` do FE não são do `cut` (`gpu-produced-data-plan.md` 15.56);
- o perfil de CPU sem estatísticas (`logs/2026-11-12-noite-23e3908/perfil-cpu-…171936…`): na trás o maior custo próprio é
  o laço de despacho do anel (`BackLoopImpl` 15,8%, `Execute` 5,5%), sem função quente por trás; a frente passa 55,8% em
  `Drain`, esperando a trás. Build mais antigo, mas responde o passo 2: o custo das escritas de registrador está
  espalhado no laço (hipótese de 23 confirmada na forma);
- o Fritchii (`anexo-fritchii-v5.8.4-gpu-profile`, mesma máquina): ~53 leituras da CPU em memória escrita pela GPU por
  segundo, ~1,2 por quadro, contra as nossas ~8 por quadro com `Finish` (23). Basta para o passo 4 subir; o perfil de
  CPU dele só volta se a ordem entre o passo 4 e PD-2 ficar em dúvida.
- **Regra:** antes de pedir uma partida, procure em `logs/INDEX.md` e nos anexos; peça só o que nenhum log guardado
  responde, e diga no pedido por que os antigos não servem.

Perfis (`vibeden.local.psd1`, um por partida; o Ocarina sempre com `gpu_written_lists=cut`):
`oot-play` = só `cut` (com o `split`, padrão desde 25.1); `oot-split` = igual ao `oot-play` agora;
`oot-s1` = `EDEN_BACK_THREAD_STATS=1` com `cut`; `oot-full` = `EDEN_BACK_THREAD_STATS=full` com `cut`; `fe-play` = nada; `fe-cut` = `cut`. Para isolar um padrão novo:
`ring_shortcuts=off`, `quiet_invalidations=off`, `macro_memory_reads=drain`, `held_write_answer=lock`,
`draw_shortcuts=off`, `guest_counter_read=fenced`.

## 7. Dívidas que não podem ser esquecidas

- **Pareceres:** `draw-path-plan.md` 28, `gpu-produced-data-plan.md` 15.66, 7.10.38 no registro de
  `gpu-contract-inventory.md`, 7.1 abaixo e `unified-memory-plan.md` 4.4.
- **A/B antes do `main`:** todo padrão novo de 3 deve um A/B por CSV; `verify` nos outros três jogos para
  `macro_memory_reads`; Bananza e Pokopia nunca rodaram com os padrões novos.
- **AMD:** o driver cai na primeira carga do Ocarina porque o worker do Vulkan espera um pipeline por 2,3 s
  (`backlog.md`; `logs/2026-11-15-amd-perda-dbbc07c/`). Prioridade alta quando o usuário quiser jogar na AMD.
- **Pré-compilação de shaders em segundo plano, como o Fritchii** (threads `VkPrecompile`, compila sem travar; usuário,
  2026-11-16: "vamos copiar depois"): porte depois do passo 4; o que já se sabe está em `findings.md` ("A referência
  pré-compila e liga pipelines por bibliotecas?").
- **Backlog:** perfil de políticas por jogo e níveis de precisão; `perf_report.py` vigiando a configuração de
  referência (`settings-audit.md` 5, que o usuário ainda não aceitou).

## 8. Como não andar em círculo

- Antes de pesquisar ou propor, procure em `findings.md`: quase tudo o que parece ideia nova já foi medido.
- Uma hipótese, uma medida, uma decisão escrita. Conclusão que cai vira linha de **retirada** no doc, com o motivo.
- Não comece item com teto abaixo de 3 ms por quadro. Dois itens seguidos abaixo de 1 ms: pare e peça o perfil.
- Não reabra: opções do menu, leitura direta de memória importada, `use_reactive_flushing`, cortes por escrita de
  registrador, cortes no preparo do draw que não sejam paralelismo.
- O que decide é o quadro do CSV no jogo. Tempo da trás por draw e contadores explicam, não decidem.
- Diga ao usuário o que é hipótese e o que foi medido, e admita o erro na mesma mensagem em que o encontrar.

### 7.1 Parecer do diff do overlay sobre `3c226016` (revisor, 2026-11-17)

**Veredito:** bloqueado. [B] aberto: Overlay-B1.

- **[B] Overlay-B1:** `updateStats` passa a média do intervalo, e `ComputeTail` a trata como tempo de todo
  quadro. 99 quadros de 19 ms e um de 119 ms aparecem como zero quadros acima de 40 ms e 1% low de 50 FPS
  (reais: 30/min nessa janela e 8,4 FPS). A afirmação de que a estimativa é sempre um piso também falha:
  a média acima de 40 ms pode classificar todos os quadros do intervalo como longos. Fecha com amostras por
  quadro ou retirando/renomeando as duas métricas para descrever o que se mede.
- **Fora do diff:** nada.

**Rodou:** 1 sonda de `ComputeTail` com média de 20 ms. **Não rodou:** Qt/Windows.

### 7.2 Delta de Overlay-B1 (planejador, 2026-11-18; `3ffc67c1`, mutantes `cefd55dd`)

- A cauda passa a usar o tempo de **cada quadro apresentado** (`Common::OverlayFigures::FrameCapture`, alimentado em
  `PerfStats::EndGameFrame` só com o overlay visível; fora disso, uma carga relaxada por quadro). O caso do parecer
  (99 quadros de 19 ms e um de 119 ms) é teste: 30/min e 8,4 FPS.
- **Rodou:** overlay-figures 10 casos, 10 mutantes mortos; msvc-check 0 achados. **Não rodou:** os três arquivos Qt
  não compilam na nuvem (`main_window.cpp`, `performance_overlay.{h,cpp}`).

### 7.3 Parecer do delta de Overlay-B1 sobre `32264541` (revisor, 2026-11-17)

**Veredito:** aprovado. [B] abertos: nenhum.

- **Overlay-B1 fechado.** `EndGameFrame` passa o timestamp de cada frame ao capturador. `FrameSample`
  entrega um intervalo por quadro à cauda; a média do timer da interface ficou fora desse cálculo.
- **[D] Overlay-D1:** a captura liga/desliga no timer de `UpdateStatusBar`. Ocultar e reabrir entre dois
  ticks limpa o gráfico em `showEvent`, mas permite que a fila devolva amostras do intervalo oculto.
  `Take` também expõe a contagem de amostras perdidas e a interface não a usa. A janela deveria receber
  só dados do ciclo visível e sinalizar uma lacuna quando perder amostras.
- **Fora do diff:** nada.

**Rodou:** leitura do caminho de apresentação até a interface e do caso de 119 ms relatado.
**Não rodou:** suíte já registrada, build Qt e jogo.

### 7.4 Parecer dos commits novos sobre `aead65d0` (revisor, 2026-11-17)

**Veredito:** what-if de MD e `macro_on_back` bloqueados nos recortes abaixo. [B] abertos: MDStat-B1, MOB-B1.

Recorte: 53 commits de 17/11 no horário de Brasília e 17 da manhã de 18/11 até a ponta examinada.
Os deltas de varredura, overlay, C-3 e LW mantêm os pareceres publicados. MD-B1 mantém a decisão de
`plan.md` 4. O piloto de blocos de comandos encerrou a família de estado puro com estimativa, sem alterar
o executor. As notas de referência e os mods mantêm o escopo de dados. O desenho do passo Qt do msvc-check
ainda não tem implementação.

- **[B] MDStat-B1** (`b8ff5af5`, `456720fa`): `StaleCandidate` e `RelaxedBefore` fazem
  `ReadUnsafe` antes de `env.Drain`, em falhas que o caminho real considera inseguras. No what-if,
  `LaunchQueued`, `UnrangedOther` e `GpuWritten` apenas classificam o resultado, sem impedir a
  cópia. Depois de formar a foto, basta enfileirar um escritor sem faixa que faz memcpy na mesma
  página e repetir a leitura enquanto ele roda. A sonda pode concorrer com a escrita da trás no host
  mesmo quando o caminho normal drena. O dreno posterior não ordena a cópia já feita. Fecha quando
  as sondas não tocarem os bytes sem exclusão de escritores, ou quando mantiverem só os contadores
  que não precisam ler o candidato. Um caso dirigido deve verificar que não houve a leitura.
- **[B] MOB-B1** (`cf8d1cc1`, elegibilidade em `2e2d6e56`): `MacroEffects::Analyze` coleta
  os registradores lidos, mas `Classify` seleciona por DMA, RAM de dados e métodos escritos.
  `RunOnBack` lê `regs` da trás e o caminho que substitui lê `fs.regs`. O ajuste AMD em
  `RasterizerVulkan::UpdateDynamicStates` pode limpar `logic_op.enable` (método `0x671`) num draw
  sem atualizar a cópia da frente. Uma macro elegível que combina DMA e `MME_READ(0x671)` consegue
  emitir valores diferentes, mesmo escrevendo só `render_enable.mode` (`0x556`). O bloqueio desse
  registrador como destino não protege a leitura. Fecha com prova de igualdade dos valores usados
  ou recusa conservadora das leituras divergentes e das que não se podem resolver, com caso dirigido.
- **[D] MOB-D1:** o modo `verify` compara palavras e writes, mas a execução seca não executa o
  handler de `render_enable.mode`. Logo o placar de zero diferenças ainda depende de confirmar o
  resultado da renderização condicional na execução real. `macro_on_back` já nasce desligado.
- **[D] Métricas:** a linha de memória e o parser concordam, inclusive quando o dispositivo não
  responde. A média do relatório é por amostra; a classificação do piloto de blocos é uma estimativa
  por dois métodos frequentes, sem medir a economia líquida de agrupar.
- **Fora do diff:** nada.

**Rodou:** uma sonda C++ com o analisador e o interpretador (DMA, leitura de 0x671 e emissão de 0x556),
54 testes de perf-report, checagens de docs e índice. **Não rodou:** jogo, Vulkan/Qt/MSVC e suites já relatadas.

### 7.5 Fechamento de MDStat-B1 e MOB-B1 (planejador, 2026-11-18)

Conferido no código: `macro_read_md.h` `StaleCandidate` e `RelaxedBefore` chamam `env.ReadUnsafe` antes de `env.Drain`
em `AnswerRead`, só quando publicam; `macro_effects.h` `Classify` não olha `register_reads`/`register_reads_known`.

- **MDStat-B1, decisão: as sondas não leem memória antes do dreno.** O what-if já respondeu e está encerrado (6, 69 a
  104/s); manter a comparação pede exclusão de escritores, que custa mais que vale. `StaleCandidate` com `Hit` e
  `RelaxedBefore` fora de `Forwardable` passam a contar o caso como "não comparado" (contador próprio na linha, nunca
  descarte calado); a comparação fica só onde o candidato vem das cargas encaminhadas (`read_forward`/`relaxed_forward`),
  que não tocam a memória. Caso dirigido: num miss publicado cujo candidato seria lido da memória, `read_unsafe == 0`
  antes do dreno. O que derrubaria: precisar de novo do placar igual/diferente das leituras de memória.
- **MOB-B1, decisão: recusa conservadora de toda leitura de registrador.** Nova razão `RegisterRead` ("reads a
  register") em `Classify`, depois de `DataRam` e antes de `NotBackWritable`, quando `register_reads` não é vazio ou
  `register_reads_known` é falso; `Verdict.method` leva o primeiro registrador lido (0 se desconhecido) e o log de
  inelegível o mostra. Motivo: a cópia da trás pode divergir da da frente por escrita que só a trás faz (o ajuste AMD de
  `logic_op.enable` em `RasterizerVulkan::UpdateDynamicStates`), e o conjunto dessas escritas não está enumerado. Casos
  dirigidos: `MME_READ` de um registrador torna a macro inelegível; leitura de endereço calculado também; a sonda do
  parecer (DMA, leitura de `0x671`, emissão de `0x556`) fica inelegível. O que derrubaria: a próxima rodada com
  `macro_on_back` mostrar que a recusa leva a maior parte das chamadas elegíveis; então vem uma lista de registradores
  provados iguais nas duas cópias (ou a trás deixa de mudar `regs`), com desenho próprio. MOB-D1 segue como deixa: a
  validação de `verify` em jogo continua pedida.

**Entregue (2026-11-18):** `13bed10` (MDStat-B1) e `93aaebd` (MOB-B1), fiéis ao fechamento acima; contagens em
`history/validation-log.md`. Parecer em 7.6.

### 7.6 Parecer dos deltas de MDStat-B1 e MOB-B1 sobre `c2957861` (revisor, 2026-11-18)

**Veredito:** aprovado. [B] abertos neste recorte: nenhum.

- **MDStat-B1 fechado (`13bed10`).** `StaleCandidate` já não recebe o leitor da memória.
  `RelaxedBefore` só copia valores encaminhados pelo rastreador da frente. Os demais casos
  entram nos contadores de não comparados. Os testes dirigidos exigem `read_unsafe == 0`
  mesmo com dispatch na fila. O caminho de produção de MD e seu bloqueio MD-B1 são outro recorte.
- **MOB-B1 fechado (`93aaebd`).** `FrontRunOnBack` chama o `Classify` que agora recusa
  leitura de registrador conhecida ou de endereço calculado. Os casos dirigidos incluem o
  DMA com leitura de `0x671` e emissão de `0x556` do parecer. MOB-D1 permanece: o teste de
  aceitação em jogo deve cobrir a renderização condicional e a elegibilidade após a recusa.
- **Fora do diff:** E1 de PD-2 tem medição em 29.2 de `draw-path-plan.md` e fica fora deste parecer.

**Rodou:** leitura dos diffs, dos pontos de chamada e dos casos dirigidos registrados.
**Não rodou:** suites já registradas, Windows e jogo.
