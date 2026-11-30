# Servidor de depuração (agente dirige o jogo)

Servidor dentro do emulador, desligado por padrão, que deixa um agente rodando no PC do usuário perguntar ao jogo em
execução: estado, FPS, tempos de quadro, print do quadro, log ao vivo, memória do convidado e **entrada de controle por
quadro**. Serve para o agente chegar sozinho à cena de medida e repetir o mesmo caminho em cada braço de um A/B.

| Item | Estado | Onde |
| --- | --- | --- |
| DS-1: porte do servidor do Lichii (transporte, ferramentas, injetor de entrada, anel do log, contador de quadros, adaptador MCP) | `bloqueado` (DS-1-B1 a B3) | seções 2 e 5 |
| DS-2: o que faltou numa rodada sem o usuário (overlay, fechar, espera da cena, roteiro, nome do log) | `entregue`; `overlay` e print da janela não feitos (precisam de `src/yuzu/`, 4.5) | seções 3 e 4 |

## 1. Como usar

1. Rodar o emulador com `EDEN_NX2_DEBUG_SERVER=127.0.0.1:6545` (só loopback: `127.0.0.1`, `::1` ou `localhost`;
   `0` escolhe uma porta livre). Opcional: `EDEN_NX2_DEBUG_DIR=<pasta>` para os prints salvos; o padrão é
   `<log>/debug-server`. O log diz `Debug server listening on 127.0.0.1:6545` quando o jogo termina de carregar.
   No PC do usuário: `vibeden.ps1 run -Profile <perfil> -Game <jogo> -DebugServer` (seção 4.3).
2. Uma chamada pelo shell, com o Python do Windows (no Git Bash, `C:/Python311/python.exe`, não o atalho da loja):

   ```
   python -I tools/debug-server/debug_mcp.py --call '{"method":"status"}'
   python -I tools/debug-server/debug_mcp.py --call '{"method":"screenshot","params":{"height":720}}' --out shot.png
   python -I tools/debug-server/debug_mcp.py --call '{"method":"input_sequence","params":{"steps":[{"buttons":["A"],"frames":5},{"frames":60}]}}'
   ```

   Sem `--call`, o script é um servidor MCP por stdio (registrável no cliente do agente). Ele reconecta quando o jogo
   reinicia.

| Ferramenta | Faz |
| --- | --- |
| `status` | título, ID, build, renderer, pausado, quadros apresentados, FPS numa janela, `EDEN_POLICY` e `EDEN_BACK_THREAD_STATS` da partida |
| `frame_times` | intervalos entre quadros do convidado numa janela de até 60 s: média, p50/p90/p99, máximo, faixas de VSync, engasgos |
| `screenshot` | PNG do próximo quadro apresentado (16:9); `save` grava na pasta de dumps |
| `log_tail`, `log_filter` | linhas do log desde o boot do jogo (anel de 20.000), paginadas por `next`; troca o filtro ao vivo |
| `input`, `input_sequence` | segura botões e analógicos no jogador 1 (ou portátil) por N quadros apresentados, passos seguidos; solta em qualquer saída |
| `speed_limit` | tira ou devolve o limite de velocidade (para passar logos e menus; devolva antes de medir) |
| `read_memory`, `search_memory` | lê até 64 KiB da memória virtual do convidado; procura um padrão de bytes no heap ou no espaço todo |
| `wait_stable` | só no adaptador: espera a mediana do tempo de quadro de janelas seguidas (`window_s`) ficar em `[min_ms, max_ms]` por `hold_s`; erro em `timeout_s` com as últimas medianas (seção 4.2) |
| `quit` | para a emulação como um jogo que sai (sem o diálogo) e espera o servidor sumir (`timeout_s`, padrão 30); a janela principal fica aberta (seção 4.1) |

A entrada é contada em **quadros apresentados**, não em tempo: um quadro lento estica o passo no relógio, não em
quadros, e o mesmo roteiro move a câmera igual em cada partida. Os botões injetados somam com os do usuário; um
analógico injetado substitui o do usuário. Não há save state.

## 2. DS-1: o porte (codador, 2026-11-24)

Origem: `zortos293/lichii`, branch `nx2`, `aa891540` (2026-11-24), `src/core/debugger/nx2_debug_server.*`,
`nx2_debug_tools.*`, `tools/nx2/debug_mcp.py` e os testes. O Lichii venceu o Fritchii (`xFritchx` `main`, `dbd3d09`)
por ter `frame_times` e o transporte mais novo (`AGENTS.md` 4).

**Ficou de fora**, por depender de partes que só o Lichii tem: `capture_frame` e `capture_bundle` (o frame dump e o
pacote de bug), `reject_shaders` (rejeição de shader em tempo de execução), `read_gpu_memory`, `sample`, `trace_*`,
`host_timing` e `render_follower`. O adaptador recusa esses nomes.

**O que difere da referência e por quê:**
- **Quem conta os quadros, sem saber o jogo:** o Lichii conta no `PresentClientBuffer` do vi2 e, se o programa não é
  de Switch 2 (`CurrentProgramIsSwitch2`, que não temos), no compositor. Aqui decide o comportamento: o compositor
  (`hardware_composer.cpp`, buffer novo, visível, fora de overlay) conta até o primeiro present do vi2 do boot
  (`graphics_supervisor.cpp`); daí em diante só o vi2 conta, porque a imagem dele também chega a uma camada e seria
  contada duas vezes. Medido no Ocarina: contando na composição, os intervalos saem presos ao VSync (93% em 33,3 ms,
  6% em 50 ms); por isso o `frame_times` precisa do vi2.
- `status` diz `EDEN_POLICY` e `EDEN_BACK_THREAD_STATS` no lugar dos hashes rejeitados: é o braço que se mede.
- `speed_limit` ganhou entrada no adaptador (no Lichii só o servidor a tinha).
- `HID_JOYSTICK_MAX` passou de `emulated_controller.cpp` para o header, como no Lichii: as ferramentas e o teste a usam.

**Custo** (`AGENTS.md` 5.10): desligado, um `getenv` por boot; sem thread, socket nem anel. Sempre ligado: o contador
de quadros (um incremento e um carimbo de relógio relaxados por quadro apresentado) e uma leitura relaxada por linha
de log (anel com capacidade 0) e uma por leitura de botões e analógicos (sem injetor). Não medido; abaixo do ruído de
uma partida (hipótese). **Interferência quando ligado:** `status` e `frame_times` só esperam; `screenshot` faz o
renderer copiar o próximo quadro, como a tecla de print; `input` toma uma trava por leitura do controle enquanto roda.

**Verificação** (no Windows, build `Release` do MSVC desta árvore, 2026-11-24):
- `tests.exe "[nx2_debug_server]"`: 15 casos, 122 asserções (14 do Lichii, menos os 4 das ferramentas que não vieram,
  mais o da contagem pelo vi2). Mutantes mortos: botões injetados não somados, passo de entrada um quadro longo,
  host fora de loopback aceito, compositor contando depois do vi2. Adaptador: `test_debug_mcp.py`, 16 casos.
- A suíte `tests.exe` não compila inteira no MSVC hoje, sem relação com o porte: `guest_counter_inline.cpp` (API
  antiga), `batch_decoder.cpp` e `hardware_audio_codec.cpp` (`opus.h`), `native_interpolation.cpp`, `native_shader.cpp`,
  `render_view.cpp` e `ring_shortcuts.cpp` (avisos de sinal tratados como erro). Para rodar, esses sete saíram da lista
  só na build local; o resto (`~[.]`): 1.434 casos, 1.430 passam, 3 falham como esperado, 1 falha
  (`CoreTiming[BasicOrder]`, `core_timing.cpp:79`, que falha sozinho em 6 de 10 rodadas: corrida de 100 ns; sem
  comparação com uma build sem o porte, hipótese de que já falhava).
- **Ao vivo no Ocarina, sem o usuário:** boot com `-g`, `status`, `screenshot` (título, menu Load, sacada), `input_sequence`
  com A levou do título ao save e à sacada; `frame_times` de 20 s na sacada, contado no vi2: 33,1 ms de média, p50
  32,8, p99 37,7, máximo 38,4 (perfil `play`; verificação da ferramenta, não medida). Uma rota de quadros fixos
  sozinha não basta: o carregamento também apresenta quadros e o título aceita o A em momentos diferentes; quem
  dirige confere pelo `screenshot` entre os passos.

## 3. DS-2: o que faltou numa rodada dirigida sem o usuário (agente no PC, 2026-11-25)

Rodada de `draw-path-plan.md` 32.186 em `cbbd8617`, quatro partidas do Ocarina com o usuário fora de casa. O que precisou
de remendo do lado do agente, proposto ao planejador (nenhum código mudou):

1. **Overlay de desempenho:** a cauda (`>40 ms`, `1% low`) conta desde que ele aparece (`PerformanceOverlay::showEvent`
   limpa as amostras), então o roteiro o esconde antes do Load e o mostra 5 s depois da cena. Ctrl+V por `SendKeys`
   funcionou uma vez e depois deixou de chegar à janela; só o clique no menu View resolveu (verificado). Proposta: ferramenta
   `overlay` (mostrar, esconder, zerar).
2. **Fechar:** `CloseMainWindow` abre o diálogo de confirmação; foi confirmado por `SendKeys`. Proposta: ferramenta
   `quit`, que fecha pelo caminho do menu (o `run` salva o log e o relatório).
3. **Espera da cena:** a tela de carga do Ocarina roda a 60 FPS, e um limiar simples de FPS a confunde com a cena
   (verificado). Proposta: espera no `debug_mcp.py` por FPS estável numa faixa durante N s.
4. **Print com os overlays:** o `screenshot` só pega o quadro do jogo; a janela inteira saiu por captura da tela
   (`CopyFromScreen`, a janela precisa estar visível). Proposta: opção de print da janela.
5. **Nome do log:** acrescentar `EDEN_NX2_DEBUG_SERVER` ao perfil faz o log sair como `custom`. Proposta:
   `vibeden.ps1 run -DebugServer`.
6. **Roteiro por jogo de referência:** Ocarina embaixo da sacada é A na cutscene (~28 s depois do boot), Continue, o save
   do topo e Load, sem mexer a câmera. Proposta: o roteiro como dado, em `tools/debug-server`.

**Decisão do planejador (2026-11-25):** entram, como um pedido ao codador depois da entrega em curso (`inbox/coder.md`),
nesta ordem: (2) `quit`, (3) espera por FPS estável, (5) `run -DebugServer`, (6) o roteiro como dado; são o que faz a
rodada sair sem remendo. (1) `overlay` e (4) print da janela ficam por último e só se não tocarem a frente de UI
(`src/yuzu/`, ramo de temas): a cauda da janela medida já sai do CSV (`perf_report --from/--to`) e o brilho se vê no
`screenshot` do quadro do jogo, sem o overlay.

## 4. DS-2: a entrega (codador, 2026-11-25)

### 4.1 `quit`

- **Caminho:** `System::Exit`, o mesmo de um jogo que sai (`svc_process.cpp`, `window_system.cpp`). No Qt, o callback de
  `main_window.cpp` (`RegisterExitCallback`) para a thread de emulação e chama `MainWindow::OnExit` → `ShutdownGame`,
  sem `ConfirmShutdownGame` (verificado). `System::Exit` passou a dizer se havia callback; sem ele, `quit` é erro.
- **A janela principal fica aberta** (verificado: nenhum caminho do núcleo fecha o `MainWindow` sem tocar `src/yuzu/`).
  Sem jogo, `ConfirmClose` não pergunta (`emu_thread` nulo), então `CloseMainWindow()` fecha sem diálogo e o `run` salva
  log e relatório (hipótese até a primeira rodada). Para o `quit` fechar o app sozinho, o frontend precisaria, no
  callback de saída, de um pedido que vire `close()` do `MainWindow` (por exemplo, um sinal novo do `GRenderWindow`
  ligado a `MainWindow::close`, só quando o pedido vem do servidor).
- **Confirmação:** o desligamento destrói o servidor e pode engolir a resposta; o adaptador confirma pelo servidor
  sumir (sonda de conexão a cada 0,25 s) e falha se nada escutava antes, se o emulador respondeu erro ou se ainda
  responde ao fim de `timeout_s`.

### 4.2 `wait_stable`

- No adaptador, sobre `frame_times`: janelas seguidas de `window_s` (padrão 1 s); a janela conta se tem 2 intervalos ou
  mais e a **mediana** fica em `[min_ms, max_ms]`; `hold_s` (padrão 5) delas em fila encerram; qualquer outra zera a
  fila. `min_ms` é obrigatório: é o piso que a carga a 16,7 ms constante não passa. Erro em `timeout_s` (padrão 120)
  com as medianas das últimas janelas; argumento desconhecido ou faixa incoerente também é erro.
- **Ocarina, embaixo da sacada:** `{"min_ms":25,"max_ms":50,"hold_s":5}` (a cena roda a ~33 ms, seção 2; a carga, a
  16,7). Se um braço levar a cena a 60 FPS, a espera vence por tempo e diz as medianas: é sinal para o `screenshot`,
  não para baixar o piso. Uma transição escura a 30 FPS também passaria: confira com o `screenshot` depois.

### 4.3 `vibeden.ps1 run -DebugServer`

- Põe `EDEN_NX2_DEBUG_SERVER=127.0.0.1:6545` numa cópia das variáveis do perfil, sem mudar o rótulo: o log sai com o nome
  do perfil (`Resolve-ProfileSpec` só chama de `custom` o que foi digitado como `NOME=valor`). A variável vai ao `.info`.
  Perfil que já a define fica com o valor dele (aviso). Só com `run`. Não executado: a nuvem não tem PowerShell.

### 4.4 Roteiro como dado

- `tools/debug-server/routes/<jogo>-<cena>.json`, tocado por `run_route.py`: `program_id` (o jogo que roda tem de ser
  esse, conferido no `status` antes do primeiro passo), `title`, `scene` e `steps`. Passo: `call` de uma ferramenta do
  adaptador com `params` (nomes conferidos contra o esquema dela ao carregar; os valores, pelo emulador ao rodar),
  `sleep_s`, ou `until_uptime_s` (dorme até o servidor ter rodado tanto, o tempo desde o load; nada se já passou);
  `note` e `expect` (o que o print deve mostrar) opcionais. Uma linha JSON por passo; os prints vão a `--out-dir`;
  para no primeiro erro e diz `--from <n>` para retomar; `--check` só lê o arquivo.
- **Ocarina, embaixo da sacada** (`routes/ocarina-under-balcony.json`): espera até 28 s de servidor, A na cutscene,
  print, A (Continue), print, A (save do topo), print, A (Load), `wait_stable` 25 a 50 ms por 5 s, print salvo, 60 s
  parado, `quit`. Sem analógico em passo nenhum. **Os quadros de cada passo não foram provados no PC (hipótese):** a
  primeira rodada confere cada print contra o `expect` e acerta os números no arquivo.

### 4.5 Não feitos: `overlay` e print da janela

Os dois só existem no Qt (verificado): o `PerformanceOverlay` e o `action_Show_Performance_Overlay` vivem no
`MainWindow`, e `UISettings::values.show_perf_overlay` só é lido na partida. O que precisariam, em `src/yuzu/`: um pedido
do núcleo que o `MainWindow` atenda na thread da UI (um callback registrado como o de saída), que marque ou desmarque
a ação e chame `PerformanceOverlay::clearSamples`; e, para o print, `QScreen::grabWindow` da janela principal (o
`QWidget::grab` pode não pegar a superfície Vulkan; hipótese), devolvido ao servidor como PNG.

### 4.6 DS-2 Relato: `quit`, `wait_stable`, `run -DebugServer` e o roteiro do Ocarina (codador, 2026-11-25; 5 commits desde `b157a12a`)

```text
Item: DS-2. Commits: 5 desde `b157a12a`. Relato: `debug-server.md` 4.6.
Harnesses: test_debug_mcp.py: 26 casos (16 antes), OK; o caso C++ novo de `[nx2_debug_server]` não roda na nuvem.
Mutações: 15 de 15 derrubadas (quit 3, wait_stable 4, run_route 8), controle OK; o caso C++ não foi mutado.
msvc-check: 5 arquivos, 5 verificados, 0 achados (com nlohmann-json3-dev e libstb-dev do apt).
Não compilou na nuvem: core.cpp, nx2_debug_tools.cpp, tests/core/nx2_debug_server.cpp (só a análise do msvc-check).
Só o Windows confirma: `tests.exe "[nx2_debug_server]"` (16 casos); vibeden.ps1 -DebugServer; o roteiro no jogo.
Custo esperado: nenhum caminho por draw, report ou dispatch tocado.
Lacunas locais decididas: `wait_stable` e o roteiro no adaptador, não no C++; `System::Exit` devolve bool.
Parei por: fim da entrega.
```

- `quit` não fecha o app: falta o passo do frontend (4.1); o roteiro diz ao agente fechar a janela depois.


### 4.7 Primeira rodada com o DS-2 (testador, 2026-11-25; 32.189)

- **O roteiro do Ocarina rodou sem ajuste nos três braços:** os quadros de cada passo chegaram às telas do `expect`, e o
  `wait_stable` fechou em ~27 s com medianas de 37 a 46 ms (verificado nos prints e nas linhas JSON).
- **`quit` para a emulação, mas o passo sai com erro no Windows** (verificado nos três braços): `cannot probe
  127.0.0.1:6545: timed out`. A emulação parou (o log tem `Debug server quit` e `CloseMainWindow()` fechou sem
  diálogo), mas a sonda de `listening()` em `debug_mcp.py` usa `timeout=2` e só trata `ConnectionRefusedError` como
  "não escuta". No Windows, a conexão a uma porta fechada em localhost reenvia o SYN e passa de 2 s, então vira
  `socket.timeout` (hipótese; uma conexão com `timeout=6` depois recebeu a recusa, `WinError 10061`). Sugestão: tratar
  o timeout como "não escuta" no laço de confirmação do `quit`, ou subir o timeout da sonda. O agente contornou com uma
  checagem própria da porta antes de fechar a janela.
- **Corrigido (planejador, 2026-11-25):** em `Emulator.listening`, o timeout da sonda conta como "não escuta";
  teste `test_probe_timeout_counts_as_not_listening`.

### 4.8 Rodada de 32.194: três rotas novas e o que faltou (testador, 2026-11-25)

- **Rotas novas, provadas no PC** (`routes/fe-plaza.json`, `bananza-cave.json`, `pokopia-start.json`): cada uma rodou do
  boot ao `quit` no braço `nrte`. O `quit` confirmou sem erro nas 10 partidas (a correção do 4.7 vale).
- **O FE começa a apresentação ~10 s depois do título sem entrada** (só o Plus sai dela): o primeiro A tem de ir assim
  que o título firma. O `.nsp` base do Bananza cai no boot (`Userspace PANIC` aos 2,2 s); a rota usa o `.nsp` do update.
- **Falta: esperar uma tela, não um FPS.** No Bananza e no Pokopia as telas antes do título rodam a 60 FPS como ele, e
  o `wait_stable` não as separa (no Bananza, os A foram cedo e se perderam; contornado com `until_uptime_s`). Uma
  ferramenta que espere o print mudar pouco por N s, ou casar com uma imagem de referência guardada com a rota,
  tiraria a dependência do tempo de boot (hipótese).
- **Captura de CPU sem o usuário:** `VSDiagnostics.exe start <id> /attach:<pid> /loadConfig:...\CpuUsageHigh.json` e
  `stop <id> /output:<arquivo>.diagsession` rodaram sem elevação no PC (verificado: 3,9 s, 111.901 amostras).
  Um passo de rota ou uma opção do `arm` que faça isso durante a cena evitaria a quinta partida.

### 4.9 Rodada de 32.195: travamento ao fechar e rotas mais curtas (testador, 2026-11-25)

- **Travamento depois do `quit`** (verificado num log, `b926b3c6`, `nrte`): o processo parou de responder depois do
  `CloseMainWindow()`, e o agente seguiu para a partida seguinte com ele aberto. Duas instâncias disputaram a porta
  6545 e as duas rotas falharam. O agente agora espera a saída por até 120 s e para se ela não vier. Um `quit` que
  também feche o app (4.1) e uma recusa do servidor a subir com a porta ocupada evitariam isso (hipótese).
- **Diálogos do Qt fora de alcance, por um tempo:** numa hora da rodada o `CopyFromScreen` falhou ("identificador
  inválido") e as teclas enviadas não chegaram aos diálogos de confirmação; ~20 min depois, na mesma sessão 1, o
  print funcionou, e o usuário via a área de trabalho pelo acesso remoto, sem bloqueio. Causa não achada (hipótese:
  nenhuma tela ligada à sessão naquele momento). Fechar por `CloseMainWindow()` com o jogo rodando abre a
  confirmação; o `quit` antes do fechamento evita o diálogo.
- **Rotas encurtadas** (`7fa73bf5`): 40 s parado em vez de 60 (o relatório lê de 5 a 35 s). No Ocarina, o A da
  cutscene vai aos 22 s e cada menu espera 1,5 s. Aos 14 s a tela ainda está preta e o A se perde (verificado). O
  trecho até a confirmação do Load foi provado aos 22 s; do Load em diante, os passos são os de antes.
- **Fechar pelo menu sem o usuário (32.214):** a automação de interface do Windows acha e aciona o item `Emulation >
  Stop`, mas não alcança os botões da confirmação que ele abre, e as teclas enviadas não chegam nela; o `Invoke` fica
  preso até o diálogo fechar. Uma ferramenta do servidor que siga o mesmo caminho do menu (`OnStopGame` sem
  `ConfirmShutdownGame`) daria a metade "pelo menu" das contagens de fechamento sem a mão do usuário (hipótese).
- **FE: a tela de dica do carregamento passa no `wait_stable` (testador, 2026-11-27, `critical-path-study.md`
  10.39):** em duas partidas do mesmo braço o título demorou ~17 s (contra ~10 s), a carga da praça durou ~25 s, e o
  `wait_stable` (25 a 60 ms) segurou na tela preta da dica, com 0 draws/s (verificado no `step-08` e na linha
  `Back thread`). Sobraram ~28 s de praça antes do `quit`. Rodou-se a cópia `tester\routes\fe-plaza-lateload.json`,
  com 35 s depois do Yes. A dica roda a 33,3 ms cravados e a praça a ~37 a 40 ms, então a faixa de tempo de quadro
  não separa as duas com folga. O brilho do print também falhou: um carregamento rápido terminou antes do primeiro
  print, e a espera pelo escuro gastou 30 s na praça. Desde então o `fe_arm.py` do testador lê o log ao vivo
  (`user\log\eden_log.txt`) até um relatório `Back thread` com 100 draws/s ou mais (título, menus e carga dão 0 a
  1, a praça 138 a 184 no primeiro). Depois espera 5 s para os NPCs e só então chama o `wait_stable`; a hora do
  relatório vai a `markers.txt`. Isso foi provado em quatro partidas, e a janela caiu de 12 a 15 s depois da
  chegada. Um piso de draws/s no `wait_stable` resolveria isso no servidor (hipótese).
  Com `e2_samples_budget=e2-2` a linha `Back thread` só conta os draws emprestados (~70/s na praça do FE), e o
  portão esperou 180 s em vão (2026-11-27, `critical-path-study.md` 10.52). Ele aceita agora também `draws posted` ≥
  50.000/s na linha `Render thread` (praça ~83.000/s; título, menus e carga até 24.000/s), provado em 9 partidas.
- **Teto do `wait_stable` no Ocarina:** com `native_read_back=trap-early-check` a cena roda a ~53 ms, acima do
  `max_ms` 50 de `ocarina-under-balcony.json`, e a rota parou em 180 s (2026-11-28, `critical-path-study.md` 10.72).
  O testador usa uma cópia com `max_ms` 70 (`testeroutes\oot-slow.json`) nesses braços; um teto por braço na rota
  (parâmetro da linha de comando) evitaria a cópia (hipótese).

## 5. Parecer do diff DS-1 sobre `52a8d3af` no `dev` `e267b99d` (revisor, 2026-11-26)

**Veredito:** bloqueado. [B] abertos: DS-1-B1 a DS-1-B3.

- **[B] DS-1-B1 — O primeiro buffer do vi2 pode ser contado duas vezes.** `QueueBuffer` torna o item
  visível ao compositor antes de retornar (`buffer_queue_producer.cpp:533–574`). O vi2 só registra o
  present depois desse retorno e de `ReportedAvailability` (`graphics_supervisor.cpp:976–979,1001–1016`).
  Nesse intervalo, o compositor pode adquirir o mesmo buffer visível, compô-lo e contar o quadro
  (`hardware_composer.cpp:114–121,167–176`), ainda com `g_vi2_presents_seen=false`.
  O vi2 então também incrementa o contador (`core.cpp:87–102`). Uma sonda com o corpo real do contador
  deu dois incrementos para essa ordem, modelando os dois registros do mesmo buffer. Isso avança
  `input_sequence` um quadro extra e cria um intervalo espúrio em `frame_times` na transição.
  O teste atual chama o compositor depois de o vi2 já registrar. **Fecha quando** o compositor
  sabe, antes de poder adquirir o buffer, que ele será contado pelo vi2. Preservar o fallback do
  compositor se o envio ao vi2 falhar. Testar compositor entre a publicação do primeiro buffer
  e o retorno do vi2, envio recusado e novo boot.

- **[B] DS-1-B2 — O servidor e o atalho do frontend podem aceitar capturas ao mesmo tempo.** Os dois
  passam pelo teste de `screenshot_requested` e preenchem separadamente ponteiro, callback e layout
  antes de publicar a flag (`nx2_debug_tools.cpp:302–316`, `bootmanager.cpp:794–818`,
  `renderer_base.cpp:34–53`). Se ambos passam antes da primeira publicação, o segundo pode substituir
  a solicitação aceita pelo primeiro. O renderer então chama apenas o callback que ficou no slot
  (`renderer_vulkan.cpp:334–349`). A primeira captura fica sem resposta e o servidor pode acusar falta de
  quadro mesmo com a composição rodando. **Fecha quando** a admissão do slot é indivisível para os dois
  produtores, o renderer recebe ponteiro, callback e layout da mesma solicitação, e quem perdeu recebe
  erro de ocupado imediatamente. Testar duas solicitações concorrendo pelo slot, em alturas diferentes.

- **[B] DS-1-B3 — O anel de log atravessa as sessões.** `Service` liga a capacidade antes de tentar
  abrir a porta e seu destrutor só para o servidor (`nx2_debug_tools.cpp:804–840`). `SetRingCapacity`
  com o mesmo limite preserva as entradas (`logging.cpp:460–482`).
  Depois de sair do jogo A e iniciar B no mesmo processo, `log_tail` de B com cursor inicial pode devolver
  linhas de A. A tentativa de abrir uma porta ocupada também pode deixar o anel coletando com o servidor
  indisponível, contrariando o custo declarado. **Fecha quando** abertura bem-sucedida, falha de abertura
  e encerramento têm dono para limpar e desligar o anel, com uma fronteira de sessão no cursor. Testar
  A → B no mesmo processo e a falha de abertura, conferindo os dados devolvidos e a capacidade.

- **[D] DS-1-D1 — O filtro ao vivo altera o estado global.** `LogFilter` instala um `Filter` enquanto
  as threads de emulação consultam a tabela simples (`nx2_debug_tools.cpp:393–400`,
  `logging.cpp:450–453,485–486`, `logging.h:100–131`). O porte adiciona um escritor em execução.
  Publicar a configuração de forma sincronizada e definir se a alteração dura só a sessão.
  Sem falha observada no log da rodada.

- **[D] DS-1-D2 — O custo desligado ficou descrito, sem medida.** As duas fontes continuam chamando
  `RecordGuestPresent` mesmo com o servidor desligado: há relógio e atômicos por quadro. Na cena estável
  do Ocarina, contar pelo vi2 resolve a quantização observada no compositor. Medir o custo em modo
  normal se aparecer diferença repetível no tempo de quadro ou na cauda.

**Rodou:** leitura do diff e de seus consumidores no topo do `dev`, mais sonda C++ da transição do contador.
**Não rodou:** a suíte do porte nem nova sessão Windows. Os casos e a sessão já relatados estão na seção 2.
- **A rota do FE e a tela preta do boot (`critical-path-study.md` 9.4):** em `580cb899` o boot do FE passa uma tela preta
  a ~30 FPS antes do título; o primeiro `wait_stable` da rota a aceita e os A se perdem. O agente contornou esperando o
  título pelo print (brilho médio acima de 40) e rodando a rota do passo 1. Uma ferramenta `wait_screen` (esperar o
  print mudar ou passar de um brilho) resolveria isso dentro da rota.
