# Registro de `perf-ledger.md`

Seções movidas de `docs/perf-ledger.md`, com o texto e os rótulos como estavam. Só consulta: o que vale hoje está no doc.

<!-- moved from docs/perf-ledger.md on 2026-11-14 by the bulk rule of tools/docs-check (reports, reviews, requests and readings that were not the last two of their item) -->

### 9.3 Parecer dos desenhos CQ3/CQ4/CQ5 sobre `e40bd75a` (revisor, 2026-11-13)

**Veredito:** CQ4 e CQ5 aprovados; CQ3 bloqueado por **Perf-B2**. Peça: 9.2. As peças são independentes;
o CQ4 não espera o delta de CQ3. Sem regressão medida que bloqueie os dois aprovados.

- **[B] Perf-B2 (CQ3): o teste proposto passa sem a otimização.** Evidência por leitura:
  `vk_graphics_pipeline.cpp`, lambda `buffer_handles`: no código atual, trocar o registro muda
  `cached->bytes == buffer_texture_bytes` para falso, decodifica de novo e já devolve o handle novo. Logo, guardar e
  comparar de novo (a mutação proposta em 9.2) mantém o resultado do único teste proposto. Viola `AGENTS.md` 5.3.
  **Fecha quando:** o desenho exige observação do trabalho eliminado para uma tabela de um elemento (por exemplo,
  contagem de cópias/comparações/guardas no caminho real extraído ou adaptado), além da correção do handle entre draws;
  a mutação que restaura esse trabalho derruba a asserção. Preservar também o caminho de tabelas maiores. Não basta
  afirmar ganho com `decoded`/`reused`: esses contadores medem decodificação, não as cópias/comparações evitadas.
- **[D] Perf-D4 (CQ4): a interface usada inclui `ForEachInRange`.** Os consumidores de `gpu_modified_ranges` em
  `DMACopy`, downloads e `ObtainBuffer` também a chamam; não são só os quatro métodos enumerados em 9.2.
  Alternativa: encaminhar as consultas/iterações da interface existente ao conjunto exato, mantendo o filtro encapsulado;
  testar a iteração após subtração/divisão e o espelhamento da cópia, além do diferencial de `Intersects`. A decisão de
  embrulhar o conjunto evita deixar os onze escritores para trás e cabe no contrato atual.
- **[D] Perf-D5 (CQ4): custo de `Subtract` depende da extensão, não dos intervalos presentes.** Sobre os 34 bits do
  dispositivo, pode fazer até 4.194.304 consultas à árvore para uma faixa do espaço inteiro, mesmo quase vazio.
  Alternativa: medir casos esparsos com faixas grandes, além do perfil do jogo, e considerar recalcular por palavras ou
  só páginas ligadas; o requisito é a mesma invariante, sem prescrever a implementação. O mapa denso ocupa 512 KiB,
  dentro do teto. CQ1 compartilha o mapa/invariante, preservando sua publicação e palavras atômicas próprias.
- **[D] Perf-D6 (CQ3): decodificação direta conserva sincronização e validação.** A cópia atual ocorre depois de obter a
  faixa e fazer download; eliminá-la não autoriza ler memória ainda suja na GPU nem pular `DecodeTableElements` (limites,
  exclusões e views nulas). Alternativa: separar o custo de guardar/comparar do custo da leitura coerente do registro.
- **CQ5:** conferidos `FrontWrite`, `FrontHandledOutsideDrawManager` e a classificação de instância. A guarda
  `method >= Regs::NUM_REGS` vem antes do acesso; a tabela substitui a classificação, mantendo shadow/replay e o
  tratamento executável. O teste exaustivo contra os switches congelados cobre a classificação proposta. Ganho continua
  estimativa até o perfil sem estatísticas, não promessa de duas chamadas eliminadas em todo método.
- **Fora do diff:** nada.

**Rodou:** só leitura dos desenhos e dos consumidores reais (`buffer_cache.h`, `range_sets.h/.inc`,
`vk_graphics_pipeline.cpp`, `maxwell_3d.cpp`). **Não rodou:** harness, mutação, build ou jogo: são desenhos sem código;
Perf-B2 foi demonstrado pelo fluxo já existente, sem repetir suíte. Próximos ids: Perf-B3/D7.


<!-- moved from docs/perf-ledger.md -->

## 3. As métricas são confiáveis? (auditoria de 2026-11-10; sete partidas do FE e duas do Ocarina)

**O que se confirmou (medido):**

- **Contadores independentes batem.** No FE, o tempo em que a thread de trás não está ocupada, por quadro, é igual ao tempo
  em que a frente espera o jogo mandar trabalho (9,5 e 9,5 ms no `dev`; 8,6 e 8,7 ms na âncora; 35,9 e 35,9 ms com as
  janelas em `0`). No Ocarina, o span `query prepare` e o cronômetro `PrepareCounter` dão o mesmo número (41,8% e 41,7%).
- **O FPS do CSV bate com as linhas `[FrameStats]`** nas janelas estacionárias (diferença abaixo de 1%).
- **A cena do FE é reproduzível:** 3.764 a 3.776 draws por quadro em seis partidas de dois builds (±0,2%).
- **Ruído entre partidas (duas por braço):** FPS ±0,5%; tempo da trás por draw ±0,5%.

**O que estava errado no método, não nos contadores:**

1. **A métrica principal é cega fora da thread de trás.** `AGENTS.md` 7 punha "tempo da trás por draw" em primeiro. Com as
   janelas em `0` o FE cai de 19,3 para 12,6 FPS e essa métrica **não se mexe** (11,43 contra 11,38 µs): a perda inteira
   está na espera pelo jogo (35,9 contra 9,5 ms por quadro), que o log já imprimia e o método não lia. Na comparação com a
   âncora ela mostrou +2,8% quando o quadro piorou 4,1%: 1,2 ms na trás e 0,9 ms fora dela.
   **Correção em `gpu-contract-inventory.md` 7.9.34:** o `dev` está a −4,0% da âncora, não a −2,8%.
2. **"Ruído de 0,3% a 0,5%" não vale por relatório.** Dentro de uma partida os cinco relatórios variam 3 a 4%, sempre com
   a mesma forma (a cena tem um ciclo de ~20 s). Vale a média dos cinco, ou a comparação relatório a relatório na mesma
   posição; nunca um relatório solto.
3. **Janela que não é estacionária passava sem aviso.** Na partida com as janelas em `0` o custo por draw sobe 26% do
   primeiro ao quinto relatório. A ferramenta agora marca isso.
4. **`1% low` e `p99` das janelas de 5 s (hoje do tamanho da opção de Debug, padrão 4 s) não servem para decidir:** com ~100 quadros por janela, são um quadro só. Na
   janela inteira de 20 s (~390 quadros) a mediana e o p95 servem.
5. **A meta do usuário é medida com as estatísticas ligadas.** Elas custam até ~0,5 FPS no FE saudável e mais num build
   doente (`gpu-contract-inventory.md` 7.9.8, F8). Perto do limite da meta, vale uma partida no perfil `play`.

**O que os números de hoje dizem sobre os gargalos (medido; a interpretação é hipótese onde indicado):**

- **FE na praça:** de um quadro de 51,5 ms, a thread de trás é o limite em 42 ms (82%) e o jogo em 9,5 ms. As threads do
  jogo somam ~44 ms por quadro **esperando os locks dos caches** em `OnCPUWrite` (~135 mil aquisições por segundo, ~6,5 µs
  cada), na âncora e no `dev`. Hipótese: parte dos 9,5 ms "do jogo" é o jogo parado nesse lock. Só a repartição por
  thread (P2) ou um perfil (P6) dizem.
- **Ocarina andando:** a thread de trás é o limite em 95% do quadro. Os dois maiores custos são os segmentos de oclusão
  (61 ms por quadro) e o `other busy` (50 ms por quadro), que **não tem repartição nenhuma**. Atacar só o primeiro deixa
  o segundo como novo teto.
- **GPU:** nada no log mede o tempo da GPU. O worker do Vulkan fica 20% ocupado nos dois jogos. **Relato do usuário
  (2026-11-10): o uso da GPU fica em ~70%, em todos os builds que ele olhou.** Não está saturada, mas não está ociosa: um
  ganho grande na CPU pode esbarrar nela. Grau: observação do usuário, sem número por cena; falta medir por jogo (P6).

**6. O CSV estava desalinhado do log (achado do codador no relato 27 de `ocarina-walk-design.md`; corrigido pelo
planejador em 2026-11-12).** O `perf_report` punha o `t_ms = 0` do CSV no horário da linha `[FrameStats] ligado` (o
`Begin` da sessão), mas o zero do CSV é o **primeiro present**. Entre os dois ficam o menu e as telas de carga (de 0 a 8 s
nas partidas guardadas), então a ferramenta contava os quadros de outro trecho. Hoje a âncora é o horário de cada linha de
janela fechada menos a soma das durações (mediana das janelas), e a conferência foi trocada. Antes ela comparava a média de
FPS das janelas com a do trecho e só acusava trecho que não fosse estável. Agora são duas conferências exatas: (a) janela
por janela, em tempo do CSV, a contagem de intervalos e o maior intervalo batem com a linha (o CSV é desta partida);
(b) cada linha cai a até 0,25 s de âncora + durações (a âncora está certa). Mutações, nas 13 partidas guardadas com janela:
âncora deslocada ±0,3 s ou +2 s derrubam 13 de 13; âncora no `Begin` derruba 12 de 13 (na que sobra os dois horários
ficam a menos de 0,25 s); o CSV de outra partida é acusado; sem mutação, 0 falhas (eram 3). **Efeito nos números já
publicados (grau: medido, ferramenta antiga contra nova, mesmas partidas):**

| Partida | Antes | Agora |
| --- | --- | --- |
| FE `091337` (âncora `c95aa82`) | 20,15 FPS, 3.765 draws/quadro | 20,49 FPS, 3.703 |
| FE `091218` (`8dc7044`) | 19,32 FPS, 3.773 | 19,60 FPS, 3.719 |
| FE `053719` (`f2c2daf`) | 19,64 FPS, `SELF-CHECK` falhava | 21,12 FPS |
| FE `215807` (`2258780`, `nativetime`) | 18,97 FPS, 162 quadros | 19,89 FPS, 238 quadros |
| Ocarina `063707` (`d89f3c5`) | 29,71 FPS, 483 quadros | 30,24 FPS, 604 quadros |
| Ocarina `064330` (`d89f3c5`) | 26,17 FPS, `SELF-CHECK` falhava | 28,17 FPS |

Comparações entre dois braços com a mesma demora até o primeiro present continuam valendo. A âncora contra o `dev` de
2026-11-10, por exemplo, sai −4,3% em FPS em vez de −4,0%, dentro do ruído de ±0,5% por braço. **Número absoluto citado
antes de 2026-11-12 e tirado de partida com menu ou carga longa:** refaça a conta com `perf_report.py` antes de usá-lo
como âncora ou como meta. A tabela da seção 2 não foi reescrita: os números dela ficam como registro do método antigo, e a
próxima rodada do saldo já usa o novo.


**7. Parecer do diff do perf_report sobre `8208a0d` (revisor, 2026-11-12).**

**Veredito: bloqueado. [B] aberto: Perf-B1.** Peça `1036299`, contra item 6 e pedido da caixa.
A correção do Begin para o primeiro present é coerente com `frame_stats.h`, WindowAccumulator/CsvText, e com
`Recorder::OnPresent`: a primeira amostra abre a janela, e o intervalo que a fecha pertence a ela (verificado por leitura).
Excluir o parcial de End é correto. O bloqueante está na conferência nova, não nessa escolha de origem.

- **[B] Perf-B1 — snap sem limite pode certificar o CSV de outra sequência (verificado por sonda).**
  `perf_report.py`, analyse/snap ajusta cada limite ao timestamp mais próximo, sem limitar o deslocamento nem exigir
  a duração que a linha declara. A checagem (b) usa o hi **não ajustado**, derivado da soma das próprias linhas do log;
  ela não verifica a distância do timestamp escolhido no CSV. Assim, o desvio que (a) apagou não chega a (b).
  **Contraexemplo novo, sem alterar a ferramenta nem dados reais:** log com primeiro present em 1 s, oito linhas
  fechadas a cada 4 s, cada qual declarando 80 intervalos e max 600 ms; oito reports de trás a 5,9,…,33 s.
  CSV com linha inicial `0,` e timestamps calculados pela soma dos frametimes: em cada par de lotes de 80 intervalos,
  o primeiro soma 3.750 ms, o segundo 4.250 ms. Cada lote tem um intervalo de 600 ms no começo e 79 intervalos iguais
  de `(total-600)/79` ms. É um CSV internamente consistente. Sua primeira janela real de pelo menos 4 s termina
  em **4,350 s, com 81 intervalos**, não em 4,000 s com 80. snap(4) escolhe **3,750 s** e a contagem artificial volta
  a 80. O mesmo acontece nas fronteiras ímpares seguintes; max continua 600 ms. analyse(--from 4 --to 33) retorna
  **True**, sem SELF-CHECK FAILED, e imprime números por quadro, embora o CSV contradiga as janelas do log.
  **Fecha quando:** conferir também as fronteiras/durações reais no CSV com erro limitado ao arredondamento acumulado
  justificável, sem absorver um desvio de 250 ms como se fosse arredondamento de 1 ms. O contraexemplo deve falhar,
  um par log/CSV compatível deve passar, e retirar a proteção deve derrubar o teste por asserção. As 13 partidas
  relatadas devem continuar passando ou ter divergência explicada; não se exige outro jogo/rodada Windows.
- **[D] Perf-D3 — “âncora certa” é mais forte que a evidência.** A origem é estimada pelas próprias linhas;
  a mediana/tolerância de 0,25 s mede consistência temporal entre elas, não uma referência independente ao present.
  A tolerância é explícita e não é sozinha [B]; não deve servir de tolerância ao snap dos timestamps do CSV.
  Alternativa: chamar a checagem de consistência e declarar erro/precisão esperados; os textos “exatas” e “proves
  the CSV belongs to the log” não são garantias de identidade. A compatibilidade dos números não substitui os metadados.
- **Fora do diff:** não reabri Perf-D1/D2 do lote mecânico nem o método de escolher a janela de reports.

**Rodou:** sonda sintética acima sobre analyse real, com assert de que o CSV errado foi aceito; leitura da emissão
FrameStats/CSV e diff check. **Não rodou:** nenhuma repetição das 13 partidas e mutações relatadas no item 6 e
validation-log; sem refazer o saldo ou as medidas publicadas, sem jogo/MSVC/GPU. O contraexemplo mostra uma falha
na conferência, não prova que as novas medidas das partidas reais estejam erradas.

**8. Delta de Perf-B1 e decisão sobre Perf-D3 (planejador, 2026-11-12; sobre `e629322`).** **Perf-B1:** a conferência
não aproxima mais nada. `check_csv` reproduz, a partir do CSV, as janelas pela regra do próprio gravador
(`frame_stats.h`, `WindowAccumulator`: a janela fecha no primeiro present com `t - abertura >= janela`). Cada janela
reproduzida tem de ser a linha do log, uma a uma: mesma contagem, mesma duração até o arredondamento de 1 ms da impressão
(0,6 ms de tolerância, sem acúmulo, porque cada duração vem do `t_ms` do CSV, que tem 1 µs) e mesmo maior intervalo
(0,05 ms). Isso vale para **todas** as janelas fechadas da sessão, não só as do trecho. A origem também passa a ser exata:
horário da linha menos o fim reproduzido da janela (mediana). O ajuste ao quadro mais próximo saiu. Teste novo,
`tools/perf-report/test_perf_report.py` (6 casos): um par compatível passa e acha o primeiro present; o contraexemplo do
item 7 falha (a primeira janela do CSV fecha em 4,350 s com 81 intervalos); uma janela que termina 5 ms depois, com
contagem e máximo iguais, falha; um máximo diferente, com contagem e fim iguais, falha; uma linha 0,5 s fora do relógio
falha; e o `analyse` inteiro recusa o contraexemplo com `--from 4 --to 33`. Mutações (cópia do script, sem cache de
bytecode): sem a conferência de identidade, só a contagem, tolerância de duração de 0,3 s, sem o máximo, sem a
consistência, origem no `Begin`: cada uma derruba casos por asserção; o controle sem mutação passa. Nas 13 partidas
guardadas com janela, todas as janelas de cada sessão batem com o CSV e nenhuma falha; os números por quadro ficam os do
item 6, a menos de 1 quadro (o `063707` dá 605 quadros e 30,23 FPS). **Perf-D3: incorporada.** A conferência de 0,25 s
agora se chama consistência entre o relógio do log e os presents, e não aparece mais como prova da âncora. A prova de que
o CSV é da partida é a identidade janela a janela, que é mais forte que antes, mas continua sendo comparação de
números, não metadados (o commit no cabeçalho do CSV não é conferido contra o log; fica como está).


**9. Parecer do delta de Perf-B1 sobre `a64d908` (revisor, 2026-11-12).**

**Veredito: aprovado. Perf-B1 fechado; [B] abertos no delta: nenhum.** Peça `66be623`, contra item 7, relato no item 8.

**Verificado por leitura:** read_csv_text mantém a primeira amostra sem intervalo e converte os timestamps para us;
replay_windows abre no primeiro present e fecha no primeiro `t-open >= window_us`, como WindowAccumulator. Não há snap.
check_csv compara cada janela fechada do log com a janela reproduzida, inclusive fora do trecho de análise: contagem,
duração até 0,6 ms e máximo até 0,051 ms. A duração vem dos extremos reais, sem somar arredondamentos das linhas.
O contraexemplo antigo fecha em outro timestamp/contagem e agora é recusado. A origem usa o fechamento reproduzido;
a tolerância de 0,25 s ficou separada como consistência dos relógios (Perf-D3 incorporada), sem absorver erro de fronteira.
Um erro devolve csv_ok falso, e analyse não usa os timestamps para publicar métricas por quadro. Os testes incluem o
contraexemplo fim a fim, deslocamento só da duração, máximo diferente, consistência e origem correta no par compatível.

A comparação continua sendo compatibilidade numérica, não prova de identidade por metadados, como o item 8 declara.
Não reabri o fallback explícito para sessão sem janela fechada, a escolha da janela de reports nem Perf-D1/D2.
**[D] novo:** nenhum. **Fora do delta:** nada.

**Rodou:** só leitura do delta, testes e fonte do gravador; diff check limpo. **Não rodou:** não repetidos seis casos,
seis mutações por asserção com controle verde e as 13 partidas relatados no item 8/validation-log; sem novo jogo,
MSVC, GPU ou recálculo do saldo. O encerrado é o conserto da ferramenta; números históricos seguem a ressalva do item 6.

## 5. Rodada de otimização (decisão do usuário, 2026-11-10)

"Vamos fazer o Zelda rodar mais ou menos antes, e aí fazemos uma rodada de otimização." Até lá:

- **Entra agora só o que faz o Ocarina rodar:** as recusas da cena 3D (S13, barreira `0x942`, ISBERD;
  `ocarina-plan.md` O0.20) e o custo dos segmentos de oclusão (`gpu-contract-inventory.md` 7.5.26), porque a ~7 FPS o jogo
  não está rodando. **Confirmado pelo usuário (2026-11-10): "rodar mais ou menos é ser jogável, mesmo que tenha algum
  probleminha aqui ou ali".** O critério de saída desta fase é o Ocarina jogável na cena 3D; defeito pequeno de imagem
  não segura a rodada de otimização.
- **Fica para a rodada:** P1 a P5, o `other busy`, a espera de lock do FE, os dois `vkQueueSubmit` por fence, e qualquer
  ganho no FE. O saldo do FE (seção 2) continua valendo como teto enquanto isso.
- **Prioridade dita pelo usuário (2026-11-10): shaders.** "É a maior reclamação da comunidade: imagina ficar 5 minutos pra
  carregar 15 mil e ainda ficar travando enquanto constrói mais." Na rodada, a carga e o engasgo de shader vêm antes de
  ganho de FPS médio. **Não temos nenhum número nosso disso:** quantos pipelines o Ocarina e o FE criam, quanto leva cada
  um (tradução, SPIR-V, driver), quanto do cache em disco é reaproveitado entre partidas e entre builds, e quantos são
  refeitos quando a tradução muda (o S13, o S13b e o S13c mudam). Medir isso é o primeiro item (P7), antes de escolher
  entre o que os forks fazem (seção 6, itens 19 e 20) e outra saída.
- **A rodada começa pelas medidas** (as partidas de comparação acima e P6), não por mudança de código.

### Insumos externos para a rodada: notas de versão do Fritchii v5.7 (usuário, 2026-11-10)

Grau de tudo abaixo: **nota de versão colada pelo usuário, não lida no código**. Serve de lista do que procurar nos forks
(`AGENTS.md` 4) quando a rodada começar ou quando um sintoma nosso bater com a descrição. Tag `fritchii-v5.7`, `52317bf`.

| O que a nota diz | Onde olhar | O que tem a ver conosco |
| --- | --- | --- |
| a thread de GPU do emulador deixa de parar à espera da placa quando o jogo lê de volta algo que a GPU produziu (~5 FPS em luta) | `zortos293/Lichii` #1028 | as nossas esperas na thread de trás: drenos de oclusão (7.5-D2), `Finish`, `semaphore readbacks` |
| geometria esticada e **áreas brancas** depois de mudar de área: o jogo libera memória de GPU e reusa o endereço, e o emulador continuava mostrando a memória antiga | #1199 e seguintes | defeito de mapeamento que podemos ter igual; candidato se aparecer branco ou geometria errada só depois de trocar de área |
| cache de texturas limitado também pelo que o Windows pode entregar, não só pela VRAM; limpeza a partir de ~7,5 GB | #1210 | memória do processo (hoje 15 GB no Ocarina, por outra causa: `native-shader-gaps.md` S13.23); conferir o nosso limite depois do S13c |
| o Ocarina roda em 6 núcleos emulados e cada um recompilava o mesmo código depois de uma carga; núcleos ociosos passam a compilar antes | (sem PR citado) | engasgo depois de carga; JIT, fora da GPU |
| leitura de arquivos do jogo deixava de ser limitada a 40 MB/s; limpeza de memória em segundo plano espera a carga | (sem PR citado) | tempo de carga; conferir se temos o mesmo limite |
| dois objetos pulados no cemitério de Kakariko | #279, #1186, #1181 | recusas de programa; comparar com as nossas quando chegarmos lá |
| "Preparing shaders" uma vez depois de mudar a tradução | — | a compilação em segundo plano com progresso que não temos |

**Fritchii v5.8 (`6e11fee`, nota colada pelo usuário em 2026-11-11; mesmo grau: não lido no código):**

| O que a nota diz | Onde olhar | O que tem a ver conosco |
| --- | --- | --- |
| "Preparing shaders" só roda de novo quando uma versão **muda a tradução**, não a cada atualização | (sem PR citado) | P7: a chave do cache tem de depender da tradução, não do build; nós mudamos a tradução três vezes num dia |
| uploads e downloads de textura mais rápidos, menos engasgo ao carregar áreas | `zortos293/Lichii` #784 | candidato do tipo "função pura" (descompressão e cópia); o nosso perfil mostra ~6% em `ASTC::DecompressBlock` |
| o código do jogo compila mais rápido depois de cargas: uma checagem de depuração do emulador de CPU, feita a cada bloco, é pulada | (sem PR citado) | JIT; conferir se herdamos a mesma checagem |
| a pasta de dados passa a ser própria e os caches não são copiados, então a preparação roda uma vez | — | nada a portar; lembra que cache de shader perdido é custo de usuário |

## 7. Ideias do `Goldoire/fefw-recomp` (levantamento de 2026-11-11, pedido do usuário)

Recompilação estática do FE para Windows, com runtime próprio em Vulkan; não é emulador. Lido em `38fbde1` por um agente de
pesquisa, só leitura. **Grau: relato do agente sobre código e comentários; o planejador conferiu por busca só quatro pontos**
(o alvo de 30 FPS em `runtime/games/fefw/fefw_play.cpp`, o comentário "GPU addresses ARE host addresses" em
`runtime/src/gfx/nvn/nvn_core.h`, o comando `EvaluateDlss` em `nvn_cmd.h`, o tamanho de sombra em `fefw_res.cpp`). Licença
GPLv3, como a nossa base: porte de trecho cita origem e SHA (`AGENTS.md` 4). Antes de portar, ler o código.

**O que eles são e por que não se compara direto.** O runtime assume no nível da **API NVN**: o jogo chama `nvnCommandBuffer*`,
o runtime grava registros tipados e uma thread os reproduz em Vulkan. Não existe pushbuffer, método nem macro, que é onde está
~75% do tempo da nossa thread de trás no FE (`macro writes`, seção 2). O caminho deles até 60 FPS não é o nosso.

**Fatos sobre o FE que valem para nós, qualquer que seja a técnica:**
- **O jogo mira 30 FPS no console** (o alvo é gravado em `main` 0x7bf1c0; o passo da lógica é `60/alvo`). Os nossos ~19,5 FPS
  na praça são contra um teto de 30, não de 60. Os modos de 60 e 120 deles são um patch desse valor mais correções de relógio.
- **O jogo renderiza na metade da saída por lado** (saída 2560x1440 no dock) e chama o DLSS do console
  (`nvnCommandBufferEvaluateDlss`) com jitter, vetores de movimento e profundidade próprios. Há seis configurações de render,
  com o tamanho do mapa de sombras; cinco mapas de sombra.
- Estrutura do quadro, dos comentários: SSAO que desintercala a profundidade e escreve arrays 2D a partir de draws sem
  attachment; 118 shaders de compute; compute de iluminação que **indexa além do tamanho do UBO** (eles ligam robustez por
  isso); composição de bloom que amostra o próprio attachment; UI por cima de um alvo RGBA8 sRGB. O jogo **religa programa,
  buffers, texturas e objetos de estado antes de quase todo draw** (comentário de `same_binds`).

**Ideias, na ordem em que eu as olharia (planejador):**

| # | Ideia (onde está lá) | O que atacaria aqui | O que falta saber |
| --- | --- | --- | --- |
| 1 | **Traduzir todos os shaders do jogo antes de jogar**: os shaders estão no `romfs` em BNSH (`tools/shaders/ampere/extract_corpus.py`; formato da seção de controle em `tools/shaders/docs/AMPERE.md`); o setup extrai e traduz tudo, e em execução só carrega por hash | P7 (carga e engasgo de shader, a maior reclamação): hoje só traduzimos o que o jogo liga | o nosso tradutor depende de estado do draw (especialização); quanto do corpus dá para traduzir sem ele |
| 2 | **Arquivo de chaves de pipeline em ordem de primeiro uso + partes de GPL compiladas quando o programa é ligado** (`nvn_prewarm.cpp`, `nvn_gpl.cpp`): pipeline desconhecido é ligado das partes na hora e trocado pelo completo depois | P7: engasgo ao encontrar pipeline novo; os minutos de carga | o que o nosso cache em disco já faz; se usamos `VK_EXT_graphics_pipeline_library` |
| 3 | **Ligar a memória do jogo direto como buffer** (`VK_EXT_external_memory_host`, `nvn_gpu_pool.cpp`), com espelho na placa para páginas lidas e páginas "quentes" (reescritas todo quadro) deixadas na memória do host; armar proteção de página com orçamento de tempo | uploads de UBO por draw e o rastreio de escrita: `buffers` e `stage buffers` (~12% da trás no FE) e a espera das threads do jogo pelos locks dos caches (~44 ms por quadro) | é mudança de contrato do cache de buffers; coerência entre o que o draw gravou e o que a GPU lê depois; o 7.9 já faz algo parecido para storage |
| 4 | **Não refazer binding igual ao anterior e cache de descritores por conteúdo** (`same_binds`, `SetCache`, memos conferidos por `rt_check`) | `handles`, `push images`, `desc compare`, `resolve` (~23% da trás no FE) | quanto do nosso custo é religar o mesmo; os nossos bancos reaproveitados já cobrem parte |
| 5 | **Um `vkQueueSubmit` por quadro** (`submit_batch=frame`) | fazemos 700 a 850 submits/s no FE (~36 por quadro) e 849/s no Ocarina | por que submetemos tanto (fences, acquires); o custo de cada submit no Windows |
| 6 | **Transcodificar ASTC para BC7 com cache em disco por hash do conteúdo**, em thread, com substituto provisório (`tools/textures`, `nvn_texprep.h`) | custo de recriar textura (7.10) e carga; hoje recomprimimos para BC3 a cada criação | tamanho do cache em disco; qualidade |
| 7 | **Orçamento de memória por detalhe**: abaixo de 9 GiB de VRAM, descartar o mip de topo das ASTC grandes (`texture_detail=half`) | o requisito de 8 GB (`gpu-contract-inventory.md` 7.10.4) | é opção do jogador (4.1, encruzilhada 3) |
| 8 | **`EvaluateDlss` como gancho do upscaler**: entradas, saída, jitter e vetores de movimento exatos | qualidade e escala de resolução no FE | como o nosso código trata essa chamada hoje |
| 9 | **Ferramentas**: tempo por fase do draw em µs (`replay_stats`), PNG dos alvos depois de um draw escolhido (`trace_snap`), esconder draws por hash de shader ao vivo (`skip_fs_file`), partidas roteirizadas (`prof_run.py --press A@34 --shots`) | investigação de defeito visual (`AGENTS.md` 8) e o comando `bench` que ficou combinado | — |
| 10 | Passe sem barreira no fim quando só escreveu os attachments; resultados de compute mantidos na placa com a página protegida para leitura da CPU | custo de barreiras; downloads de storage | medir se pesa aqui |

Fora do alcance de um emulador de comandos: a tradução do código do jogo, a thread que só grava registros NVN, o patch de 60 e
120 FPS como recurso do runtime (para nós seria um cheat do jogo, depois de a praça chegar a 30).


## 8. API Vulkan, estruturas de dados e número de chamadas (planejador, 2026-11-12; pedido do usuário; sobre `4899646`)

Três perguntas do usuário, em sequência: (a) há chamadas Vulkan 1.1 ou 1.2 no caminho quente que valha trocar por versões
ou novidades do 1.3? (b) há ineficiência de algoritmo ou de estrutura de dados, ou lugar para um "hack" (assembly,
constante mágica)? (c) dá para melhorar a arquitetura geral cortando chamadas? Fontes: leitura do código em `4899646` e a
partida `084755` com o perfil de CPU dela (`docs/logs/2026-11-12-saida-cabana-23e3908/`; uma partida, uma captura, com as
estatísticas ligadas; a captura caiu provavelmente no trecho lento de 86,5 a 101,2 s, seção 2). Nada rodou no Windows.
Percentuais "da trás" são da thread `GPUBack` no perfil.

### 8.1 API Vulkan: trocar 1.1/1.2 por 1.3 não rende (verificado no código)

- **Já em uso:** timeline semaphore (1.2) nas fences e no submit (`vk_master_semaphore.cpp`, `MasterSemaphore::Wait` e
  `SubmitQueueTimeline`); estado dinâmico estendido 1 e 2, núcleo do 1.3, ligados por padrão (`dyna_state = EDS2` em
  `common/settings.h`; `RasterizerVulkan::UpdateDynamicStates`); `vkCmdBindVertexBuffers2`
  (`BufferCacheRuntime::BindVertexBuffers`); sincronização 2 pelo wrapper (`vulkan_wrapper.h`,
  `CommandBuffer::PipelineBarrier`, tradução 1:1 das máscaras); descritores além do 1.3 (`VK_EXT_descriptor_buffer`, push
  descriptors e update templates em `GraphicsPipeline::ConfigureImpl`).
- **Não usados, e por que não rendem agora:** *dynamic rendering* no lugar de render pass e framebuffer: a CPU por draw não
  muda (`Scheduler::RequestRenderpass` já sai cedo comparando três campos); ganharia só na primeira vez de cada combinação
  de alvos; muda a chave dos pipelines e invalida o cache em disco (contrato). *Máscaras finas do sync2* (as barreiras de
  `BufferCacheRuntime::PreCopyBarrier`/`PostCopyBarrier` são "tudo → transfer → tudo"): aliviam a GPU, que não é o limite
  (~70% de uso, usuário), e existem também no sync1. *`pipeline_creation_cache_control`* (`FAIL_ON_PIPELINE_COMPILE_REQUIRED`):
  mexe nas travadas (P7), não na média; com shaders síncronos (padrão, `use_asynchronous_shaders = false`) o ganho é pequeno.
- **Candidato fora do 1.3, sem código:** o EDS3 está **desligado por padrão** (`dyna_state = EDS2`). Na NVIDIA ele torna
  dinâmicos blend, color write, logic op e outros, o que reduz as variantes de pipeline: menos compilação ao andar, efeito
  nas travadas, não na média. Medida que decide, numa rodada que já for acontecer: Ocarina andando na cabana, EDS3 contra
  EDS2 (opção do emulador), pipelines criados e quadros acima de 40 ms por minuto. Risco conhecido: os desvios para AMD em
  `UpdateDynamicStates`. `VK_EXT_graphics_pipeline_library` é a ferramenta de verdade contra o engasgo de shader: item
  grande, fora desta seção.
- Coerente com o alvo do caminho de mesh pedido pelo usuário (1.3 mais `VK_EXT_mesh_shader`, `native-shader-gaps.md` S15.37).

### 8.2 Assembly e constante mágica: não pagam aqui

O MSVC x64 não aceita assembly inline, e os intrínsecos que importam já são usados (`__rdtsc`, `Pause`). O custo da cadeia
é acesso à memória (árvores, tabelas de página, mutex) e volume (8.5), não aritmética. As constantes que existem são ajuste
de comportamento, não truque: o spin de 8.192 `Pause` em `GpuSplit::BackLoopImpl`, a devolução do anel a cada 4.096
palavras, os 32 trechos de `MemoryManager::contiguous_runs`, `DRAWS_TO_DISPATCH`. No `CPUCore_0`, `GetCNTPCT` com
`GetClockTicks` (~11%) e as leituras pelo caminho lento (`Read32` → `HandleRasterizerDownload`, `IsCommittedPage`, ~8%) têm
cara de espera ativa do jogo (hipótese, item 1 da seção 2): acelerá-las só faz o jogo girar mais vezes, e a frente nunca
espera o jogo.

### 8.3 Correção: o "laço do anel" do perfil é quase todo espera da trás (verificado no log e no código)

Os itens 5 e 7 de "Parado na saída da cabana" (seção 2) contaram o tempo próprio de `BackLoopImpl` e `Execute` (21,6% da
trás; `BackLoopImpl` sozinho tem 17,5%) como custo do volume do anel. **Não é.** (a) No log da partida, a linha
`Split handoffs` diz `back idle 76576 times/s (2.9 us each), slept 0% of them` aos 83,8 s, e o mesmo "0%" aos 87,8, 91,8 e
95,8 s: a trás **nunca dorme**; toda a ociosidade dela (20,6% a 22,5% do tempo) é o spin de até 8.192 `Pause`, que mora
no corpo de `BackLoopImpl` (episódios de ~3 µs, bem abaixo do fim do spin). (b) Com as estatísticas ligadas, o mesmo corpo
lê `__rdtsc` a cada entrada (R1). O trabalho próprio do laço é o `Execute` (4,4%) e pouco mais. **Continua valendo:** o
`other busy` é volume (60 a 80 ns por entrada, conta das estatísticas, não do perfil) e os pares vazios (item 6). **Muda:**
o que um "anel mais barato por entrada" pode render é bem menor que os 21,6% sugeriam; "menos entradas" (8.5) continua.
Observação, sem medida: nos ~21% ociosos a trás ocupa um núcleo lógico inteiro girando, ao lado das seis threads do jogo e
da frente (16 lógicos, 8 físicos).

### 8.4 Estruturas no caminho quente da trás (perfil `084755`; código verificado em `4899646`)

| # | Ponto | Perfil (% da trás) | O que é | Ideia | Classe; destino |
| --- | --- | --- | --- | --- | --- |
| E1 | `MemoryManager::DeviceContiguousSize` | 2,5 próprio, mais `GpuToCpuAddress`; inclusive via `NativeStorageBinding` 2,2 e `ComputeStorageBufferBinding` 2,3 | trava um `std::mutex` a cada binding de storage nativo, varre 32 trechos em linha e, na falta, anda a tabela página por página até 2× o pedido (`WalkContiguousRun`); qualquer mudança de mapeamento invalida todos os trechos; o único chamador é `BufferCache::NativeStorageBinding` | saltar pelo `big_page_continuous`, que o `MemoryManager` já mantém; cache do último acerto; o mutex só se outra thread chamar (conferir a thread dona) | localizada no contrato 7.9 (`gpu-contract-inventory.md`; no FE já tinha 2,3%, 7.9.34); P-5 |
| E2 | `MemoryManager::FlushCaching` por draw | 4,0 no draw, 2,0 na renderização condicional | o acumulador vira `RasterizerVulkan::InnerInvalidation` nos quatro caches, com dois locks, a cada draw que acha algo pendente | primeiro um contador: sequências e bytes por flush; depois decidir se agrupar compensa | contrato (coerência); P-5 |
| E3 | `BufferCache::IsRegionGpuModified` | 2,5 próprio (inline upload, invalidação) | `RangeSet::Intersects`, busca em árvore a cada consulta | bitmap por página como filtro negativo; a árvore só com o bit ligado | localizada; P-5 |
| E4 | chave do pipeline | `CurrentGraphicsPipeline` 2,6 inclusive (`RefreshStages` 1,0) | `FixedPipelineState::Refresh` relê o estado fixo e `Next` compara a chave **em todo draw**, sem dirty (`PipelineCache::CurrentGraphicsPipeline`); os shaders já são protegidos por `Dirty::Shaders` | recalcular só quando um registrador da chave muda | localizada, com risco de imagem (flag de dirty faltando dá pipeline errado): teste que compare as duas chaves; P-5 |
| E5 | `BufferCache::FindBuffer` | parte de `UpdateGraphicsBuffers` (1,4 a 1,6) | lê `Settings::IsGPUFenceBehaviorAccurate()` a cada chamada; storage e texture buffers são resolvidos em todo draw (uniform e vertex pulam quando nada mudou) | a configuração lida uma vez por draw (mecânica); dirty para storage com cuidado (o binding nativo muda por outros caminhos) | mecânica e localizada; P-5 |
| E6 | `GraphicsPipeline::ConfigureImpl` | pequeno | `any_of` nos estágios procurando a saída VPRS a cada draw; o resultado é fixo por pipeline | calcular na criação do pipeline | mecânica; P-5 |
| E7 | `TextureCache::VisitImageView` | ~0,5 | `LeastRecentlyUsedCache::Touch` e `SynchronizeAliases` em todo acesso | já listado em P-5 (zortos `c7e807d`); mover na LRU uma vez por quadro | localizada; P-5 |

Juntos: **~4% a 8% da trás, 1 a 2 ms por quadro, como teto (hipótese).** Ajudam a chegar aos 30 FPS da vista, mas não
substituem C-1 (5,6 ms) nem C-2 (3,5 a 4,4 ms).

### 8.5 A cadeia é quase serial: o que isso diz sobre cortar chamadas (medido na seção 2; consequências deduzidas)

Pela conta da seção 2, o quadro de 35,4 ms é frente própria 8,8 + trás ocupada 27,3 + espera de fence 5,6 − sobreposição
6,3: as duas threads trabalham juntas só 6,3 ms por quadro, e ~1.000 drenos por quadro (900 de `macro memory`, 108 de
`semaphore acquire`) mais a espera de fence serializam o resto. Consequências:
- **Mover trabalho de uma thread para a outra não rende** enquanto for assim: cada microssegundo, em qualquer uma das duas,
  entra no quadro.
- **A opção B (terceira thread) piora no Ocarina hoje:** cada dreno teria de esvaziar mais um estágio
  (`future-optimizations-plan.md` 10.8).
- **Rende:** menos trabalho (menos entradas no anel, menos `draw.end` vazios, menos custo fixo por draw) e menos pontos de
  serialização (C-1, C-3).

Volume por quadro na vista (medido, seção 2): ~160 mil entradas no anel (4,5 milhões por segundo); ~128 mil escritas de
macro aplicadas na trás (~64 por draw); ~13,9 mil `draw.end`, dos quais 1.980 viram draw; 5,65 µs fixos por draw.

| Corte | O que some | Tamanho (hipótese) | Destino |
| --- | --- | --- | --- |
| Pares `draw.begin`/`draw.end` vazios resolvidos na frente | ~12 mil pares por quadro, cada um com pelo menos três entradas, uma macro na frente e um `ProcessDraw` que retorna cedo | 3,5 a 4,4 ms na trás e parte da frente | C-2, com o D4 |
| Escritas de macro em bloco (novo) | hoje cada escrita de macro é uma entrada `Direct` que a trás passa por `CallMethod` virtual, sombra, dirty e o `switch` de `ProcessMethodCall`, mesmo para registrador sem efeito; a escrita comum a registrador sem efeito já vai em lote pelo `method_sink` | parte dos 10,6 ms do `other busy`: talvez 1,5 a 3 ms depois do corte de cima, mais `Reserve`/`Commit` na frente | P-4, no mesmo desenho dos pares (`ocarina-walk-design.md` 5) |
| Chave do pipeline só com dirty; VPRS por pipeline | E4 e E6 | ~0,4 ms | P-5 |
| Menos drenos e esperas | espera de fence e acquires já satisfeitos que drenam (51%) | até 5,6 ms, mais parte dos 2,5 ms de paralelismo perdido | C-1, C-3 |

**Não fazer agora:** segurar os locks dos caches por vários draws (corta 2 a 4 lock/unlock por draw, que sem disputa custam
pouco, e alonga a espera das threads do jogo em `OnCPUWrite`, 8,6 ms por quadro andando, `ocarina-walk-design.md` 6);
juntar a gravação dos comandos Vulkan (o worker está em ~21% de um núcleo, fora do caminho crítico); B, C0 e C.

**Teto (conta, não previsão):** com os pares, as escritas em bloco e as esperas perto do estimado, a vista sai de 35 para
25 a 28 ms (36 a 40 FPS), perto do teto de 36,6 FPS da terceira leitura. Os cortes baixam o custo por unidade de trabalho e
valem nos dois desfechos de C-R; **a ordem não muda**: C-R e as rodadas sem código primeiro (`ocarina-walk-design.md` 30).

### 8.6 O que derrubaria estas leituras

O D4 mostrar que os pares são instâncias acumuladas e não retornos cedo (muda a forma do corte, não o tamanho); C-00 com a
vista sem estatísticas bem acima de 28 FPS (muda os números absolutos); um perfil novo, sem a captura no trecho lento, com
outra repartição; uma linha `Split handoffs` com `slept` acima de zero na ociosidade (muda 8.3).

## 9. Código desde 2026-11-10 revisto pelo desempenho (planejador, 2026-11-12; pedido do usuário; sobre `b3acd9f`)

**Método.** Os 117 commits de código com data de autoria desde 10/11, separados pelo que roda por draw, por leitura de
comando ou por escrita de registrador, e cruzados com o perfil de CPU da partida `084755` (Ocarina parado na saída da
cabana, build `23e3908`, `docs/logs/2026-11-12-saida-cabana-23e3908/`). Os percentuais são do tempo de **uma** thread no
perfil. Esse perfil tem interferência de ~20% no FPS (seção 2, "Parado na saída da cabana"), então os ms por quadro abaixo
são estimativa: percentual da thread × tempo de CPU dela no perfil ÷ quadros. Grau: leitura do código nesta sessão,
mais o perfil (uma partida).

| # | O quê (commit) | Onde pesa | Medido no perfil | O que muda |
| --- | --- | --- | --- | --- |
| **CQ1** | Alarme de faixa descartada em leitura de comando (`42b19bec`, `fecf89ae`; 7.10.18) | thread `GPU` (frente) em cada lista de comandos; thread do jogo em cada `SubmitGPFIFO`; trás em cada draw indireto | `ObserveGpuRead`: 0,83% da `GPU` e 0,69% de uma `CPUCore`, ~0,2 ms por quadro em cada | `std::atomic<std::shared_ptr>` **não é lock-free no MSVC**: cada leitura trava, copia o ponteiro (incremento atômico) e destrava, ao contrário do comentário ("uma carga atômica e um desvio"). E o conjunto de faixas só encolhe quando a memória é desmapeada, então no Ocarina ele fica não vazio o tempo todo, e toda leitura traduz página a página com busca binária. Proposta: um bit de páginas com bytes descartados (um bit por página do dispositivo, escrito sob o lock do cache), consultado sem trava. Só a página marcada faz a busca exata. A emissão do alarme e o contador ficam iguais (obrigação de 4.1 da mitigação `contained_images`) |
| **CQ2** | Alcance contíguo do binding nativo de storage (`8b57186a`, `31c1a792`; 7.9) | thread de trás, cada binding nativo de cada draw | `NativeStorageBinding` 4,28% da `GPUBack`; `DeviceContiguousSize` 2,0%, sendo 1,18% de tempo próprio; `GetMemoryLayoutSize` 0,64%; ~1 ms por quadro | O cache `contiguous_runs` tem **32** entradas com substituição circular e busca linear sob mutex. O Ocarina liga até 37 storage buffers num draw (o culling de folhagem, `shader_info.h`), então o cache provavelmente se descarta sozinho a cada draw (hipótese: o perfil mostra o percurso de páginas a cada chamada, não a taxa de acerto). Proposta: memória do resultado no próprio binding (endereço, pedido e `mapping_generation`), consultada antes de `GetMemoryLayoutSize` e de `DeviceContiguousSize`, com o cache de 32 como segundo nível; mais o contador de acertos e faltas na linha `Native storage bindings` |
| **CQ3** | Tabela de texturas em buffer por draw (`2e5549cc`, `8574c452`; S13c, S13.43) | thread de trás, cada draw com tabela em buffer de mais de um elemento | **não aparece** neste perfil: nesse build a cabana não traduzia as formas com tabela (S13d veio depois) | A cada draw: `GetSubmappedRange`, `DownloadMemory` em cada faixa, cópia de toda a extensão da tabela para `buffer_texture_bytes` e comparação byte a byte com a do draw anterior, só para saber se a decodificação pode ser reaproveitada. Proposta: reaproveitar pela geração de escrita da faixa (o rastreador de memória sabe se a CPU ou a GPU escreveram ali desde a última decodificação), sem ler nem comparar. **Primeiro a medida:** na rodada com as sombras (B2b, B3), os contadores `decoded`/`reused` que já existem e os bytes copiados por segundo |

**O que foi olhado e não é candidato:** D2 (`4900a706`: a busca extra no mapa de pipelines está no caminho lento, só
quando um pipeline novo é construído); D3 e D4 (`efd0c3a0`, `3c7a9d3b`: tudo atrás de `BackStats::Enabled()`, e o custo
das estatísticas já está declarado na seção 0). O resto do caminho quente da trás no mesmo perfil
(`BindHostGraphicsUniformBuffer` 2,4%, `SynchronizeAndMarkStorageBinding` 1,5%, `FillImageViews` 1,3%,
`PushImageDescriptors` 1,4%) vem de antes de 10/11 ou do desenho do 7.9 já medido em A/B (7.9.30, 7.9.34). Fica para P-5.

**Princípio dos redesenhos (usuário, 2026-11-12): passar o valor entre as camadas, não recalcular.** Quem já tem a
resposta a entrega com o dado: o binding guarda a chave e o resultado (CQ2), a submissão leva o "já conferido" com as
palavras e o cache de texturas publica um mapa de páginas (CQ1), e o rastreador de escrita diria se a tabela mudou (CQ3).
**Desenhos:** CQ2 em `gpu-contract-inventory.md` 7.9.35, CQ1 em 7.10.34 (classe contrato por causa das threads), os dois no
revisor. **Medida pura:** o usuário vai gravar um perfil com as estatísticas desligadas (perfil `play`) na saída da
cabana; ele dá o custo de CQ1 e CQ2 sem a interferência delas.

**Ordem sugerida:** CQ2 (maior, localizado no cache de trechos, com contador que confirma ou derruba a hipótese do
tamanho), CQ1 (pequeno, em duas threads que estão na cadeia do quadro), CQ3 depois da medida. Os três são **localizados**
(`AGENTS.md` 2): mudam como se chega a um resultado, não o resultado. Cada um tem teste de resultado igual e A/B contra a
âncora na mesma rodada.

### 9.1 O caminho quente inteiro: laços e buscas (planejador, 2026-11-12; pedido do usuário; mesmo perfil `084755` e o log da partida)

Tempo próprio por função nas threads que fazem o quadro (trás, frente, worker do Vulkan, jogo). Os números de chamadas vêm
da linha `Back thread tables and ranges` da mesma partida (relatórios de 103,8 a 111,8 s). Grau: medido numa partida, com a
interferência do perfil dita na seção 9.

| # | Onde | Medido | O que se faz hoje | Proposta (passar o valor, não recalcular) |
| --- | --- | --- | --- | --- |
| **CQ4** | `BufferCache::IsRegionGpuModified` (trás; chamado por `AccelerateInlineToMemory`, `InnerInvalidation` e `WriteMemory`) | 2,48% de tempo próprio da trás; **~830 mil consultas/s (~30 mil por quadro), 98,6% negativas, 100% dentro de uma página** | `lower_bound` num `boost::icl::interval_set` (árvore com saltos de ponteiro) a cada consulta | Um bit por página "pode ter faixa modificada pela GPU", mantido por quem escreve no conjunto, nos mesmos pontos, e consultado antes da árvore. Os 98,6% negativos viram um teste de bit, e só o positivo vai à árvore. **Mesma estrutura do CQ1b** (mapa de páginas na frente de um conjunto exato): uma classe só, dois consumidores |
| **CQ2b** | Ligação de uniform, de vértice e de índice (`BindGraphicsUniformBuffer`, `UpdateVertexBuffer`, `UpdateIndexBuffer`) | 27% das chamadas de `GpuToCpuAddress` da trás, que leva 2,97% de tempo próprio; o CQ2 cobre outros 42% | Traduz o endereço de cada buffer a cada draw | A mesma chave do CQ2 (endereço, tamanho, `mapping_generation`) guardada na posição de cada binding; CQ2 e CQ2b viram uma regra só do cache de buffers |
| **CQ3 (com a medida)** | Tabela de texturas em buffer (S13c) | 25,5 mil downloads de tabela/s; **0% de bytes iguais ao download anterior**; 7,4 mil reconstruções/s, todas de 1 elemento e 100% mudadas | Copia e compara os bytes para tentar reaproveitar a decodificação | Na cena medida o reaproveitamento por bytes **nunca acerta**: a comparação e a cópia guardada são custo puro. Proposta: para tabela de 1 elemento, decodificar direto, sem guardar nem comparar; o resto como no desenho de 9 (geração de escrita), quando houver tabela grande medida |
| **CQ5** | `Maxwell3D::FrontWrite` (frente), a cada escrita de método (~127 mil por quadro) | `IsInstanceLoopMethod` é 6,9% do `FrontWrite`, que tem 8,76% de tempo próprio da frente | Duas classificações por método, cada uma num `switch` fora de linha (`IsInstanceLoopMethod`, `FrontHandledOutsideDrawManager`) | Uma tabela de um byte de classe por método, montada uma vez, consultada com uma leitura. Ganho pequeno; mudança mecânica com teste de tabela igual ao `switch` |

**Olhado e não é candidato:** `ProcessDirtyRegisters` (o laço sobre as duas tabelas de dirty por escrita, enxuto, padrão do
yuzu); o corpo do `FrontWrite` (acesso direto a vetores; a escrita que repete o valor já é descartada ali);
`GpuSplit::Execute` (o despacho do anel); `GetCNTPCT` na thread do jogo (7,86%: é um `rdtsc` com multiplicação, e o custo é o
jogo consultando o relógio; hoje a frente nunca espera o jogo, então isso não limita o quadro); `GpuSplit::Drain` na frente
(56% de tempo próprio, mas já gira com `Pause()` e depois dorme). **Medida, não conserto:** o giro do `Drain` antes de
dormir (16.384 pausas, ~0,25 ms) é longo perto dos drenos medidos (10 a 106 µs), então a frente quase nunca dorme. Se ela
girar no mesmo núcleo físico da trás, rouba ciclos dela. O perfil sem estatísticas e uma partida com o giro menor dizem se
isso importa.

**Ordem sugerida, pelo ganho medido por esforço:** CQ4 (o mais claro: 30 mil consultas por quadro, quase todas negativas),
CQ2 com CQ2b, CQ1 (que reaproveita a estrutura do CQ4), CQ3 para tabela de 1 elemento, CQ5. Todos localizados, menos o CQ1 (threads).

### 9.2 Desenhos curtos de CQ3, CQ4 e CQ5 (planejador, 2026-11-13; para uma rodada de revisão antes do codador)

**CQ4, `IsRegionGpuModified` com mapa de páginas (localizada; dono: o cache de buffers, na thread dele).** Medido em 9.1:
~830 mil consultas/s, 98,6% negativas, todas numa página; 2,48% da thread de trás.
- **Arquitetura:** uma classe pura, `PageFilteredRangeSet` (cabeçalho em `common/` ou `video_core/`), que embrulha o
  `Common::RangeSet` com **a mesma interface** (`Add`, `Subtract`, `Clear`, `Intersects`) e mantém por dentro um bit por
  página de 4 KiB "alguma faixa toca esta página". O membro `gpu_modified_ranges` muda de tipo e os onze pontos que o
  alteram em `buffer_cache.h` ficam como estão. É a estrutura comum que CQ1 vai usar (7.10-D10): o mapa nasce aqui, e o
  CQ1 acrescenta a leitura sem trava quando o delta dele for aprovado.
- **Invariante:** bit ligado contém toda página tocada por alguma faixa. `Add` liga as páginas da faixa; `Subtract`
  recalcula cada página da faixa removida pelo conjunto (fica ligada se outra faixa ainda a toca); `Clear` zera.
  `Intersects` testa os bits das páginas da consulta e só vai à árvore se algum estiver ligado.
- **Memória e tamanho:** o mapa cobre o espaço de endereços de dispositivo, alocado na primeira faixa; o codador diz o
  tamanho na entrega, com teto de 1 MiB (acima, para e reporta).
- **Custo:** `Intersects` negativo vira um teste de bit; `Subtract` paga uma consulta à árvore por página da faixa
  removida (medir: as faixas removidas por download podem ser grandes). **Medida:** a linha que já conta as consultas
  ganha "respondidas pelo mapa"; perfil sem estatísticas antes e depois.
- **Testes:** resultado de `Intersects` igual ao do `RangeSet` puro numa sequência aleatória de `Add`/`Subtract`/`Clear`
  (oráculo diferencial); duas faixas na mesma página, tira uma, a outra continua achada. Mutações: não recalcular no
  `Subtract`; testar só a primeira página da consulta.

**CQ3, tabela de texturas em buffer de 1 elemento decodificada direto (localizada).** Medido: o reaproveitamento por
bytes nunca acerta na cabana (0%), e todas as reconstruções são de 1 elemento. Para tabela de 1 elemento, `buffer_handles`
não copia para `buffer_texture_bytes`, não compara com a cópia guardada e não guarda; decodifica o único registro. O
resto não muda. **Teste:** registro trocado entre dois draws dá o handle novo; mutação: guardar e comparar de novo.
**Medida:** contadores `decoded`/`reused` existentes e o perfil.

**CQ5, classe do método numa tabela (mecânica).** Uma tabela `constexpr` de um byte por método da frente (laço de
instância, tratado fora do gerenciador de draws, executável), montada a partir dos dois `switch` de hoje, que passam a
ser o oráculo do teste: para todo método, a tabela dá o mesmo que os `switch`. `FrontWrite` lê uma vez por escrita.
**Custo:** menos duas chamadas por escrita de método (~127 mil por quadro na cabana).

### 9.3.1 CQ3, delta para Perf-B2 (planejador, 2026-11-13; para o revisor, só o ponto bloqueado)

**Perf-B2 aceito:** o teste de 9.2 passava sem a otimização. **Desenho revisto:** a decisão de guardar e comparar os bytes de
uma tabela em buffer (`vk_graphics_pipeline.cpp`, lambda `buffer_handles`: a comparação `cached->bytes ==
buffer_texture_bytes`, a cópia `decoded.bytes = buffer_texture_bytes` e o `compact.Build`) sai para um cabeçalho puro
pequeno, `BufferTableCache`, com a política "tabela de um elemento não guarda nem compara bytes". O cabeçalho conta, por
chamada, os bytes comparados e os guardados. **Teste:** sequência de draws com tabela de um elemento e de vários: para um
elemento, bytes comparados e guardados em zero e o handle novo quando o registro muda; para vários, o comportamento de hoje
(reaproveita com bytes iguais, decodifica com bytes diferentes). **Mutação que fecha Perf-B2:** a política volta a guardar e
comparar para um elemento; o contador de bytes guardados sai de zero e a asserção cai.
**Perf-D6 aceita:** a leitura coerente do registro (`prepare_buffer_table`: faixa, download do que a GPU escreveu) e o
`DecodeTableElements` (limites, exclusões, views nulas) continuam em todo draw; só o guardar/comparar sai.
**Ganho:** pequeno e não medido (a comparação e a cópia de um registro por draw); entra na fila atrás de C-2 e P-2a.

### 9.4 Relato: CQ4 e CQ5 implementados (subagente codador, conferido só pelo planejador; 2026-11-13; `21a2b44a`, `33f190af`)

**Sem revisão do revisor (autorização do usuário, `native-shader-gaps.md` S15.69): pendente antes do `main`.** Fechamento
das deixas: Perf-D4 aceita (a classe encaminha a interface inteira usada, inclusive `ForEachInRange`); Perf-D5 aceita (o
`Subtract` não consulta a árvore por página).

- **CQ4 (`21a2b44a`):** `common/page_filtered_range_set.h` embrulha o `RangeSet` com um bit por página de 4 KiB (512 KiB,
  alocado no primeiro `Add`); `gpu_modified_ranges` só muda de tipo. **Desvio aceito:** no `Subtract`, as páginas cobertas
  inteiras têm o bit zerado sem consulta e só as duas pontas voltam à árvore; o mapa fica exato por página. Consulta além
  dos 34 bits vai direto à árvore. O gancho do `list_diag` recebe o conjunto exato. A linha de estatísticas ganha
  "answered by the page map".
- **CQ5 (`33f190af`):** `engines/front_method_class.h`, tabela `constexpr` de um byte por método; os `switch` antigos ficam
  congelados no teste como oráculo.
- **Harness novo `tools/cq-harness`** (nenhum existente servia; tabela da seção 6 do `AGENTS.md` atualizada): CQ4 7 casos,
  48.055 asserções (oráculo diferencial, `Subtract` do espaço inteiro com teto de consultas); CQ5 1 caso sobre os 3.584
  métodos; 11 mutações derrubadas; `-O2` e ASan+UBSan. `msvc-check` 0 achados; gabaritos de `buffer_cache.h` instanciados
  num `clang -fsyntax-only`.
- **Conferência do planejador:** leitura de `page_filtered_range_set.h` inteiro (invariante no `Add`, no `Subtract` e na
  consulta).
- **Rodada:** `windows-pending.md`, linha "CQ4 e CQ5".

### 9.5 Parecer do delta CQ3 e dos diffs CQ4/CQ5 sobre `84d19a3` (revisor, 2026-11-14)

**Veredito:** delta do desenho CQ3 `aprovado` (**Perf-B2 fechado no desenho**); diffs CQ4/CQ5 `aprovado`.
[B] novos abertos: nenhum. CQ3 ainda precisa do fechamento do planejador e de implementação; este parecer não
aprova código que ainda não existe. Caixa 13/15; 9.3.1 e relato 9.4.

(Verificado por leitura) CQ3 agora mede o que a otimização elimina: bytes guardados/comparados, em vez de só o
handle final; restaurar o cache de um elemento faz a asserção de zero cair. Mantém leitura coerente e decodificação.
CQ4 mantém o RangeSet como autoridade, bits exatos por página, Subtract apaga páginas completas e só recalcula as
pontas, consultas além do mapa vão à árvore. Gancho de ListDiag recebe o conjunto exato, sob o lock que já havia.
CQ5 conserva a classificação dos dois switches em tabela constexpr; a guarda NUM_REGS permanece antes da leitura.

- **[D] Perf-D7:** ganho de CQ4/CQ5 e custo de manter o mapa não foram medidos por esta revisão. Os 48.055 asserts
  e 11 mutações de 9.4 são evidência relatada de correção, não ganho de tempo. Medida no lote Windows existente.
- **[D] Perf-D8:** cauda automática do perf-report precisa de conferência do trecho para decidir a meta; compilação
  pode entrar e travada longa pode sair pelo corte de duas taxas baixas. Triagem útil, não janela escolhida pelo jogo.
  Leitura da ferramenta e restante das mecânicas em `history/reviewer-2026-11-14.md` 3.
- **Fora do diff:** nenhum crítico novo nos memos/RangeSet desta peça; CQ2 tem parecer próprio em 7.9.53.

**Rodou:** só leitura, contagens e mutações dos relatos conferidas. **Não rodou:** harness, mutações, perfil,
MSVC ou jogo já relatados. Nenhuma medida de desempenho nova. Próximos ids: Perf-B3/D9.
