# Handoff do codador

Formato: `docs/handoff-template.md`. Leia primeiro o `AGENTS.md`. O handoff antigo do codador, com o histórico do T1 ao
T3, é o `docs/handoff-contracts-prototype.md`; consulte-o só quando um prompt pedir.

## 0. Cabeçalho

- **Papel:** codador.
- **Escrito em:** 2026-11-06, sobre o branch `dev` de `xDarkWindx/Vibeden`.
- **Para quem:** a próxima sessão do codador.

## 1. Estado em três linhas

- **Última entrega:** `e58b9ff` (contador do `guard`) e `ad7cee4` (identidade `held_write_grain`), com o revisor.
- **Última entrega:** build do Windows como `vibeden.exe`/`vibeden-cli.exe` com `dist/vibeden.ico` (seção 6), **implementado, sem compilar** (o build do usuário é o teste). Aguarda revisão.
- **Última entrega:** renome do texto visível (seção 7, "Feito"), sem compilar. Aguarda revisão e o build do usuário.
- **Em curso:** desenho revisado (revisão 2) da cadência de conclusão do `Composite` (seção 8), só desenho, aguarda nova revisão.
- **Próximo passo provável:** o desenho da confiabilidade do diagnóstico (`docs/handoff-planner.md` 4 e 5).

## 2. Leia antes de agir

1. `AGENTS.md`, inteiro.
2. Este arquivo.
3. O prompt do planejador, e só as seções que ele cita.

## 3. Como trabalhar

- Comece com `git fetch origin dev` e traga o commit que o prompt indicar. Trabalhe no `dev` e faça push nele.
- **Uma tarefa por vez.** Faça só o que o prompt pede, sem ajustes "de passagem", e **pare** no fim, avisando com os hashes.
- Quando o prompt pedir "só o desenho", não escreva código.
- Antes de editar um arquivo, confira se ele usa CRLF e preserve.
- Instrumentação sempre atrás de `BackStats::Enabled()` ou equivalente. Diagnóstico desligado por padrão.
- Commits em inglês, explicando o porquê, com as linhas de atribuição da sessão e sem identificador de modelo.

## 4. O que toda resposta ao planejador traz

1. Os hashes, na ordem.
2. O que mudou, por item, e qualquer escolha que o prompt deixou em aberto, com o porquê.
3. Os resultados de `tools/list-diag-harness/run.sh` (os três builds e os dois grãos) e dos dois mutantes.
4. As mutações feitas para provar que os testes novos falham sem a correção, e quantos casos cada uma derrubou.
5. Os arquivos que não compilaram na nuvem (`core/memory.cpp`, `video_core/gpu.cpp`, templates do `buffer_cache.h`,
   `vk_*`, `back_thread_stats.cpp` real e o MSVC).
6. O que só o build do usuário confirma.

## 5. Armadilhas

- O harness precisa de `catch2`, `libboost-dev` e `libfmt-dev` no container.
- O `fmt` do container conflita com o `logging.h`: a checagem de sintaxe de `back_thread_stats.cpp` dá erros de versão
  antigos, que não são seus.
- Os casos `[!shouldfail]` documentam defeitos conhecidos: não os apague para deixar a suíte limpa.
- `pkill -f <padrão>` mata o próprio shell se o padrão estiver na linha de comando.

## 6. Build do Windows gera `vibeden.exe` e `vibeden-cli.exe`, com `dist/vibeden.ico` (implementado; desenho abaixo)

Escrita sobre `6c735c5`. Graus: **verificado** = lido no código; **hipótese** = só o build do usuário confirma. Sem código até o OK.

**Escolha que preciso que você confirme: renomear só no Windows.** O prompt diz `OUTPUT_NAME "eden"` → `"vibeden"`, mas
`OUTPUT_NAME` vale em todas as plataformas. No Linux isso quebraria o que o prompt manda **não** mexer: o
`dist/dev.eden_emu.eden.desktop:14-15` tem `TryExec=eden` e `Exec=eden %f` (verificado), e o passo do AppImage de
`.github/workflows/build.yml:97` empacota `build/bin/eden` e `build/bin/eden-cli` (verificado). Proposta:
`if (WIN32) vibeden else eden` (e `vibeden-cli` / `eden-cli`) nos dois `set_target_properties`. Linux e macOS ficam como estão.

**O que muda (todos os arquivos são LF; nada a preservar de CRLF):**

| Arquivo | Mudança |
| --- | --- |
| `src/yuzu/CMakeLists.txt:242` | `OUTPUT_NAME` `vibeden` no Windows, `eden` nos outros |
| `src/yuzu/CMakeLists.txt:436` | `windeployqt` aponta para `${YUZU_EXE_DIR}/vibeden.exe` (o passo só existe com `WIN32 AND NOT YUZU_USE_BUNDLED_QT`; não mexo nessa condição, e com Qt embutido ele não roda, como hoje) |
| `src/CMakeLists.txt:281` | `OUTPUT_NAME` `vibeden-cli` no Windows, `eden-cli` nos outros |
| `CMakeLists.txt:267` | descrição de `YUZU_CMD`: "Compile the CLI executable (vibeden-cli on Windows, eden-cli elsewhere)" |
| `src/yuzu/yuzu.rc:14`, `src/yuzu_cmd/yuzu.rc:12`, `src/dedicated_room/yuzu_room.rc:12` | `../../dist/vibeden.ico` (o `eden-room` mantém o nome; só o ícone muda) |
| `src/yuzu/yuzu.qrc:8` | **mantenho o alias `eden.ico`** e só troco o arquivo para `../../dist/vibeden.ico`: o único uso do alias é `src/yuzu/main.ui:18` (`:/img/eden.ico`, verificado por grep), que fica igual. A alternativa (renomear o alias) obrigaria a editar o `main.ui` sem ganho |
| `.github/workflows/build.yml:166,167,172` | `Copy-Item` do pacote, `windeployqt` e `symbols` usam `vibeden.exe`, `vibeden-cli.exe`, `vibeden.pdb`, `vibeden-cli.pdb`. O passo do Linux (`:97`) e os nomes dos artefatos (`eden-ns2-fe-*`) não mudam |
| `dist/installer.nsi:55,127,129,138,143,155,156` | `eden.exe` → `vibeden.exe`. No desinstalador (`:164-165`) apago **os dois** nomes (`vibeden*.exe` e `eden*.exe`), para instalações antigas não deixarem lixo. `Name`, chaves de registro e nome do instalador não mudam (mudar as chaves órfãs a instalação antiga) |
| `dist/installer.nsi:43` | `MUI_ICON "vibeden.ico"` — **não estava na lista**, é o ícone do instalador; incluo por coerência, diga se prefere deixar |
| `dist/portable/README.txt:4`, `dist/testers/README-windows.txt:31,32,49` | `eden.exe` → `vibeden.exe` |

**Hipóteses (confirmadas só no build do usuário):** (1) o CMake deriva o nome do `.pdb` do `OUTPUT_NAME`, então
`build.yml:172` precisa de `vibeden.pdb`; (2) `windeployqt` acha `vibeden.exe` no POST_BUILD; (3) o ícone novo aparece no
executável, na janela (via `main.ui`) e no atalho.

**Outros usos de `eden.exe` / `eden-cli` / `eden.ico` fora de `externals/` e `android/` (grep em `dev`), e o que faço:**
- `docs/*.md` (`Build.md:193`, `Debug.md:41,85`, `Caveats.md`, `Options.md:67`, `perf-handoff.md`, `back-thread-split-preplan.md`,
  `handoff-aggressive.md`, `handoff-threads.md`, `list-diag-design.md:1414-1415`, `build/Linux-NS2.md`, `user/*.md`): **não mudo**;
  são histórico ou documentação herdada do Eden. Única exceção a considerar: `docs/Build.md:193` ("`build/bin/eden.exe` for Windows")
  fica errada depois da mudança; mudo só essa linha se você quiser.
- `tools/windows/vibeden.ps1:154-162` já procura `vibeden.exe` antes de `eden.exe`, e as linhas `:18` e `:157` falam dos alvos do
  CMake (que continuam `yuzu`/`yuzu-cmd`): **não mudo**.
- `shell.nix:22` (comentário `# eden-cli`, Linux) e `tools/update-icons.sh:25` / `.ci/actool.sh:10` / `src/yuzu/CMakeLists.txt:364`
  (geram/usam `eden.ico`/`eden.icon` do tema, macOS): **não mudo**.
- `.reuse/dep5:18` lista `dist/eden.ico` mas **não** `dist/vibeden.ico` nem `dist/vibeden.png` (verificado): um `reuse lint`
  reclamaria. É licença de arquivo que o planejador adicionou; **não mexo**, aviso.

**Não muda (conforme o prompt):** `EDEN_DIR` (`fs_paths.h:11`), `setOrganizationName`/`setApplicationName` (`main.cpp:111-112`),
`setDesktopFileName`, os `dev.eden_emu.*`, `eden-room`, o nome do log e os textos da interface. Config e dados continuam onde estão.

**Não compila na nuvem:** o build do Windows inteiro (MSVC, `windeployqt`, os `.rc`/`.qrc`, o NSIS e o passo do CI). Só dá para
conferir por leitura; o build do usuário é o teste. Peço, depois do build: `build\bin\vibeden.exe` e `vibeden-cli.exe` existem, o
ícone é o novo, `vibeden.ps1 build` funciona, e a pasta `user` (config e dados) continua a mesma.

**Implementado** (o usuário pediu para mudar tudo o que desse sem quebrar, inclusive referências nos arquivos nossos; a nota acima
valeu como desenho). Além da tabela acima: (1) as instruções **só do Windows** dos docs herdados que ficariam erradas
(`Build.md:193`, `Debug.md:85`, `user/Graphics.md:66,109` (o script do registro usa o nome do exe), `user/Basics.md:50`,
`Caveats.md:223-234`) e a descrição de `YUZU_CMD` em `Options.md:67`; (2) os comandos de cópia/execução dos nossos docs
(`perf-handoff.md`, `handoff-aggressive.md`, `handoff-threads.md`, `back-thread-split-preplan.md`, `list-diag-design.md` 1414-1415);
(3) os dois READMEs do pacote (nome do produto e do exe; **o caminho `%APPDATA%\eden` fica**, porque `EDEN_DIR` não mudou);
(4) os nomes dos artefatos do CI e do AppImage `eden-ns2-fe-*` → `vibeden-ns2-fe-*` (`build.yml`, `README-linux.txt`,
`docs/build/Linux-NS2.md`); (5) o comentário de `tools/windows/vibeden.ps1:18`. O `installer.nsi` ficou com `MUI_ICON`
`vibeden.ico` e o desinstalador apaga os nomes novos e os antigos.

**Ficou como está, de propósito:** os executáveis do Linux/macOS (`eden`, `eden-cli`: o `.desktop`, o AppImage e o bundle os
usam), `EDEN_DIR` e os nomes de organização/aplicação (mudariam onde ficam config e dados), as variáveis `EDEN_*`
(interfaces), o nome do repositório antigo `eden-fefw` onde ele é histórico, o log de exemplo de `user/Troubleshoot.md`, e a prosa
"Eden" dos docs que descrevem a base herdada. **Não verificado:** a lista de arquivos "nossos" é a que está no `AGENTS.md`
mais os handoffs e os READMEs de `dist/`; o histórico raso (50 commits) não mostra a autoria de todos os docs.

## 7. Desenho da camada R2 do renome: identidade visível (para revisão; sem código)

Plano: `handoff-planner.md` 5.1. Antes, o conserto pendente do passo 1 foi feito em `df863f6` (os comandos históricos voltaram a
`eden.exe`). Contagem sobre `dev` em `df863f6` (**verificado**, grep em `src/yuzu`, `src/qt_common`, `src/yuzu_cmd`,
`src/dedicated_room`).

**O que existe em `src/yuzu`:** 145 arquivos citam "Eden"; tirando os cabeçalhos de copyright são **33 arquivos e 112 linhas**.
Dessas 112: **~69 são identificadores internos** (`EdenPath`, `GetEdenPath`/`SetEdenPath`, `CreateEdenPaths`, `OnEdenDependencies`,
`fromEden`, `action_Eden_Dependencies`, `menuOpen_Eden_Folders`, `labelEden`, `ui->eden`): **não renomeio** (plano 5.1); **17 são
`tr()`/`QT_TR_NOOP`**; **26 são textos de `.ui`**; o resto são literais soltos (abaixo). Fora de `src/yuzu` há mais: `src/qt_common`
(~14 linhas de texto: `qt_string_lookup.h`, `content.cpp`, `game.cpp`, `qt_common.cpp`, `discord_impl.cpp`, `uisettings.cpp`),
`src/yuzu_cmd` (título da janela SDL e logs) e `src/dedicated_room` (logs).

**Escopo proposto da R2, em dois commits:**

*R2a, texto visível, igual nas três plataformas (o que o usuário lê):*
- Título da janela: `bootmanager.cpp:121` (`"Eden %1 | %2-%3"`), `emu_window_sdl3_vk.cpp:25` e `emu_window_sdl3_null.cpp:29`;
  nome do build em `qt_common.cpp:237` ("Eden Development Build").
- Os 17 `tr()` e os 26 textos de `.ui` que falam do produto: Sobre (`aboutdialog.ui`), `main.ui` ("About Eden", "Open Eden Folders",
  "Eden Dependencies"), `configure.ui` ("Eden Configuration"), `deps_dialog.ui`, `configure_web.ui`, `ryujinx_dialog.ui`, as
  caixas de mensagem `tr("Eden")` e as frases com "Eden" de `main_window.cpp`, `bootmanager.cpp`, `multiplayer/message.cpp`,
  `qt_common/qt_string_lookup.h` e `content.cpp`. **Efeito conhecido:** mudar a frase-fonte de um `tr()` invalida a tradução
  dela (cai no inglês até a tradução ser refeita); o plano aceita, e eu **não toco nos `.ts`**.
- Logs de partida (`"Eden starting..."`, `"Eden Version: ..."`, `"Eden dedicated room"`): **verificado por grep que nenhuma
  ferramenta nossa lê essas linhas** (`vibeden.ps1` lê só o `eden_log.txt`), então podem mudar. O nome do arquivo de log fica.
- Linux/macOS, só os **nomes de exibição**: `Name=` do `.desktop` e `<name>` do `metainfo` (hoje "Eden" / "eden").

*R2b, identificadores de plataforma, Linux e macOS juntos (precisa de build lá, que ninguém aqui tem):* o executável
(`eden`→`vibeden`, hoje preso por `Exec=eden`/`TryExec=eden` e pelo AppImage), os arquivos `dev.eden_emu.*`,
`setDesktopFileName`, o `.icns` e os ícones do tema. **Proponho adiar a R2b** até haver como compilar e instalar em Linux ou
macOS; renomear o id do desktop sem testar quebra a associação do ícone e o AppImage, e eu não consigo verificar. Se preferir
fazer, é um commit só e coerente, porque o `.desktop`, o `metainfo`, o `setDesktopFileName` e o nome do exe têm de mudar juntos.

**Armadilhas: literais "Eden" que parecem texto mas são dado persistido ou comparado (NÃO mudar sem migração):**
1. **O atalho de teclado `"Exit Eden"`** (`main_window.cpp:1283` e `qt_common/config/uisettings.cpp:45`): o nome é a **chave** do atalho
   no arquivo de configuração. Trocar a frase perderia o atalho que o usuário personalizou e deixaria a entrada antiga órfã.
   Fica como está (o texto exibido da ação vem de outro lugar).
2. **O apelido padrão `"Eden"`** do multiplayer (`multiplayer/lobby.cpp:68,75`): o código compara o apelido salvo com `"Eden"` para
   decidir se troca pelo nome de usuário. Se o padrão virasse "Vibeden", quem já tem "Eden" salvo deixaria de ser reconhecido.
   Só mudo se a comparação aceitar os **dois** valores; do contrário fica.
3. **O nome padrão do usuário novo `"Eden"`** (`new_user_dialog.cpp:61`, `new_user_dialog.ui:60`): é o nome criado no perfil
   (dado do usuário, não rótulo). Não mudo: mudaria o que é gravado.
4. **`setOrganizationName`/`setApplicationName`** (`main.cpp:111-112`) e `EDEN_DIR`: R3, só com migração (plano 5.1).
5. **O nome do Discord** (`discord_impl.cpp:72`): o nome que o Discord mostra vem do **ID do aplicativo** cadastrado no Discord,
   não do texto; o texto padrão ("Eden is an emulator...") pode mudar, mas o nome não, e eu não mudo o ID.
6. **Links e menções ao Eden como projeto de terceiros** (`yuzu_cmd/yuzu.cpp:315` "Eden wiki / Eden discord", `host_room.cpp:188`
   "Eden account", "Eden Web Service"): apontam para serviços do Eden que existem de fato; deixo.

**Como garanto que nada quebra (a nuvem não compila Qt):**
- Mudo **somente literais de texto**, nunca identificador, nunca chave de configuração, nunca arquivo `.ts`/`.qrc`/CMake.
- Um script de guarda `tools/check-rename.sh` (novo, curto, roda na nuvem): (a) falha se alguma das **chaves persistidas** acima
  mudou (lista fixa: `"Exit Eden"`, `QStringLiteral("Eden")` em `lobby.cpp`, `"Eden"` em `new_user_dialog.cpp`, os dois
  `setOrganizationName`/`setApplicationName`); (b) falha se um **identificador** com "Eden" desapareceu (`GetEdenPath`,
  `EdenPath::`, `OnEdenDependencies`, `fromEden`, `action_Eden_Dependencies`...); (c) lista as linhas "Eden" que sobraram, por
  classe, para o revisor conferir. Roda antes e depois, e a saída vai na entrega.
- Cada literal trocado é um `tr()`/`<string>` ou uma `QStringLiteral` de título; diff de poucas linhas por arquivo, fácil de
  revisar. Nenhum arquivo muda de formato (confiro CRLF antes de editar).
- **Não compila na nuvem:** tudo de `src/yuzu`, `src/qt_common`, `src/yuzu_cmd` e `src/dedicated_room` (Qt/SDL/MSVC). O build do usuário
  é a primeira compilação; o que ele confere: o título da janela, o Sobre, as caixas de mensagem, que o atalho Ctrl+Q continua
  valendo e que o apelido do multiplayer e o perfil criado continuam como eram.

**Decisões a aprovar:** (a) R2a agora e R2b adiada; (b) deixar as chaves persistidas 1 a 3 como estão; (c) o script de guarda;
(d) o texto novo do produto: "Vibeden" onde hoje é "Eden" (e "Vibeden Development Build" no nome do build).

### 7.1 Feito (o usuário pediu para simplificar: mudar tudo o que não é histórico nem quebra código, build ou arquivo antigo com créditos)

Em vez de R2a/R2b separadas e do script de guarda, uma passada única sobre os **literais de texto** (strings, `tr()`, `.ui`,
logs, títulos), nunca sobre identificadores nem comentários: `\bEden\b` → `Vibeden` em ~30 arquivos de `src/yuzu`, `src/qt_common`,
`src/yuzu_cmd`, `src/dedicated_room`, `src/core` (relatório de crash, linha de versão), `src/common` (log de configuração),
`src/video_core` (cabeçalho do log de GPU, Nsight), o nome do aplicativo para SDL e para o cubeb (o que o mixer do sistema mostra),
`Name=` do `.desktop` e o `PRODUCT_NAME` do instalador. O texto do Sobre mantém a cadeia de créditos: "derived from Eden, which is
based on the yuzu emulator". Nenhum `.ts` foi tocado (as traduções dessas frases voltam ao inglês).

**Ficou como está, de propósito (quebraria ou é crédito/dado):** identificadores (`EdenPath`, `GetEdenPath`, `OnEdenDependencies`...),
comentários (incluindo as referências a outros forks, como "Eden-NS2"), cabeçalhos de copyright, `metainfo.xml` (créditos e
`developer_name`), a chave do atalho `"Exit Eden"`, o apelido padrão do multiplayer, o nome do usuário padrão e `device_name`/
`eden_username` (dados gravados), o autor das notícias do BCAT e o texto padrão do teclado (conteúdo visto pelo jogo),
`EDEN_DIR` e `setOrganizationName`/`setApplicationName` (R3, migração), as variáveis `EDEN_*`, `eden_log.txt`, os nomes dos
arquivos `dev.eden_emu.*`, o executável do Linux/macOS, e as menções a serviços reais do Eden (wiki, discord, Web Service, conta).
**Não compila na nuvem:** tudo isso (Qt, SDL, cubeb, MSVC); mudanças só em strings, 61 linhas. O build do usuário confirma: título da
janela, Sobre, menus, caixas de mensagem; o atalho Ctrl+Q, o apelido do multiplayer e o perfil criado continuam como eram.

## 8. Cadência de conclusão do Composite no log, para o A/B (desenho, revisão 2; sem código)

Primeira versão: `a2783b2`. Esta é a revisão 2, sobre `55b5046`, com os dez pedidos do revisor (`handoff-planner.md` 4.2). Graus:
**verificado** = lido no código (`arquivo:linha` em `55b5046`); **hipótese** = não medido nem conferido. **Todo custo e todo tempo
citados abaixo são hipótese até a primeira medição.** Nenhum código até o OK. Fora do escopo, por pedido: resumo da sessão inteira, thread
de gravação, cobertura de crash (o processo morto perde o CSV e a janela parcial; a falta da linha `sessao N` no log é o sinal).

### 8.1 O que a grandeza é (e o que não é)

**Nome:** *cadência de conclusão do `Composite` na CPU*. Ponto de medida definido **pelo estágio**, não pela thread: o carimbo é tirado
no fim do corpo de `RendererVulkan::Composite`, imediatamente antes de `gpu.RendererFrameEndNotify()` (`renderer_vulkan.cpp:263`),
na thread que estiver executando o `Composite` naquele quadro. Um intervalo é a diferença, em relógio de parede (`steady_clock`),
entre dois carimbos consecutivos desse estágio.

**O que entra no intervalo** (tudo que a CPU faz ou espera entre o carimbo de um quadro e o do seguinte):
- o resto do `Composite` anterior depois do carimbo (`rasterizer.TickFrame()`, `:264`, e o `OnFrameDisplayed` do `SCOPE_EXIT`, `:208-210`);
- o tempo até o `Composite` seguinte ser chamado (ritmo do jogo, fences, a fila de operações de sincronização da GPU);
- o começo do `Composite` seguinte: `RenderAppletCaptureLayer` (`:225`), `RenderScreenshot`, e o **`GetRenderFrame`** (`:232`), que espera um
  quadro livre e o `present_done` (`vk_present_manager.cpp:172-187`): é aí que a contrapressão da apresentação aparece (**verificado**);
- gravação do desenho do quadro (`DrawToFrame`) e `scheduler.Flush`;
- com `HAS_LSFG`: o CPU do `frame_gen.Process` e, para cada quadro gerado, o `GetRenderFrame`, a gravação, o `Flush` e o `Present`
  (`:241-251`). Os quadros gerados **não têm amostra própria**; o custo e as esperas deles caem dentro do intervalo do quadro real
  (**verificado**: o laço está antes do ponto de medida);
- **sem thread de apresentação** (`async_presentation` desligado), o `Present` é síncrono: `scheduler.WaitWorker()` e `CopyToSwapchain`
  (`vk_present_manager.cpp:196-199`) rodam antes do carimbo e entram no intervalo. O que o `WaitWorker` espera da GPU é **hipótese**.

**O que não entra:** o tempo de GPU do quadro; a **entrega à fila de apresentação** (com a thread de apresentação, `Present` só grava um
comando em `scheduler.Record`, `:190-195`, que roda depois no worker: o carimbo vem antes dela, **verificado**); a exibição na tela.
Também não é o ritmo do jogo: é o do host.

**Comparações, não requisitos.** Não prometo coincidir com a contagem de "Native image queued for display" (`graphics_supervisor.cpp:981`,
ritmo de entrada do jogo) nem com o CSV do `record_frame_times` (`perf_stats.cpp:36`, intervalo de `EndSystemFrame`, limitador incluído). As três
medidas são de pontos diferentes; a primeira rodada as põe lado a lado e a **diferença** é informação, não defeito (8.8).

### 8.2 Saídas antecipadas do `Composite`: dois contadores

`Composite` sai sem apresentar em dois lugares (**verificado**): swapchain sem formato (`:217-223`, a linha de aviso é única por processo) e janela
não visível (`:227-229`). O notify também não é chamado nelas. Cada saída ganha um gancho `FrameStats::OnCompositeSkipped(motivo)`, inline,
`if (BackStats::Enabled())`. A sessão guarda **dois contadores separados**, `sem_formato` e `janela_oculta`, sob a mesma exclusão das amostras (8.4); fora de
sessão sobe um contador de processo por motivo. Os dois aparecem na linha `sessao N` e no comentário final do CSV. O período em que a janela ficou oculta
aparece como **um intervalo longo** nos dados (não some), e os contadores dizem quantas chamadas foram puladas.

### 8.3 Estrutura: lógica pura, cola fina

| Arquivo (novo) | Conteúdo | Compila na nuvem |
| --- | --- | --- |
| `src/video_core/frame_stats.h` (só header; sem Vulkan, sem log, sem E/S real) | `Summarize` (postos em inteiro), `WindowAccumulator`, `FrameLog` (blocos e teto), `Session`, `Hub<Clock>` (a exclusão, 8.4), `FormatWindowLine`, `FormatCsv`, `CsvBaseName`, `WriteCsvExclusive<Fs>` (o sistema de arquivos é um parâmetro) | **sim** (g++ + Catch2) |
| `src/video_core/frame_stats_session.h/.cpp` (cola) | `inline OnHostPresent()` e `OnCompositeSkipped()` com o desvio de `BackStats::Enabled()`; `steady_clock` como o `Clock` do `Hub`; log; `Fs` real | só checagem de sintaxe (conflito do `fmt`, seção 5) |
| `src/tests/video_core/frame_stats.cpp` + linha em `src/tests/CMakeLists.txt` | 8.7 | **sim** |
| `tools/frame-stats-harness/run.sh` | `-O2`, ASan+UBSan e TSan contra o header **real** | **sim** |

Em `renderer_vulkan.cpp`: três linhas de chamada (a do fim e as duas saídas antecipadas) e o `#include`. Em `gpu.cpp`: duas chamadas (8.5).
Não mudo `PerfStats`, a barra de status nem o pacing; nada é ligado por jogo. A chave é a `EDEN_BACK_THREAD_STATS` (`BackStats::mode`,
`back_thread_stats.cpp:19-24`); não é chave nova e herda o destino dela (AGENTS 5.7). Se a estatística virar permanente, ganha política própria na L4.

**Arquivo exclusivo:** `Common::FS::IOFile` em modo `Write` **apaga** o conteúdo de um arquivo existente (`fs_types.h:22-27`, **verificado**) e não
tem modo exclusivo. A cola abre o CSV com `fopen`/`_wfopen` em `"wbx"` (criação exclusiva, falha se existir), atrás da interface `Fs` da lógica pura; a
`IOFile` não é usada para isso. Que o MSVC aceite `"x"` em `_wfopen` é **hipótese** (conferir na hora de codar).

### 8.4 Concorrência: contratos explícitos

Quem chama `Composite` é a thread da GPU com `num_fences == 0` (`gpu.cpp:343-345`, **verificado**); com fences o `executer` roda onde o ponto de
sincronização é incrementado (`gpu.cpp:369`, **hipótese** que seja a mesma). Por isso o desenho não depende de um escritor só.

O `Hub<Clock>` é o único dono do estado. **Um `std::mutex` `m` protege: o ponteiro da sessão ativa, a sessão, o contador de série e os contadores de processo.**

- **C1, relógio e inserção na mesma exclusão.** `Push()` faz: `lock(m)`; `t = clock()`; se não há sessão ativa → conta `chamada_tardia` (processo) e rejeita;
  se `t < último` → conta `carimbo_regressivo` (sessão) e rejeita; senão acrescenta `t`. O relógio **é lido dentro** da seção crítica. Consequência: a ordem dos
  carimbos na sessão é a ordem de inserção e é não decrescente; dois `Push` nunca se cruzam (carimbo tirado antes, inserido depois).
- **C2, mesma proteção para `Push`, `Skip`, `BeginSession` e `EndSession`.** Todos tomam `m`. Nenhum ponteiro da sessão sai da seção crítica: o `EndSession` **move** a
  sessão para fora (`unique_ptr`) ainda sob `m`, e só então o CSV é escrito, fora da exclusão. (Não há "sessão aposentada" viva, ao contrário do ListDiag
  `list-diag-design.md` 12.1: aqui nenhuma produtora guarda ponteiro, então não há o que proteger com vida longa.)
- **C3, linearização.** A ordem de aquisição de `m` decide: uma chamada que adquire `m` **antes** do `EndSession` de A entra em A; uma que adquire **depois** é
  rejeitada e contada (`chamada_tardia`) até o `BeginSession` de B; uma que adquire depois do `BeginSession` de B entra em B, com carimbo lido **depois** dele.
  Uma chamada da sessão A nunca é inserida em B com carimbo antigo (C1 impede o carimbo adiantado).
- **C4, `EndSession` lê o relógio sob `m`** (para o fim da sessão, 8.5), com o mesmo argumento de C1.
- **C5, a formatação e o log ficam fora de `m`:** `Push` devolve o `WindowResult` por valor quando uma janela fecha, e a cola formata e loga depois de soltar `m`.
  A ordenação dos ~300 valores da janela é feita dentro de `m` (hipótese: dezenas de µs; só a thread do `Composite` e o `EndSession` disputam).

### 8.5 Janela, números e sessão

**Intervalos e carimbos em `u64` µs**, de ponta a ponta: `t` (carimbo, µs desde a 1ª amostra), `d_i = t_i − t_{i−1}`, soma, máximo, posto. O estouro de 32 bits
(4 294 967 296 µs ≈ 71,6 min) não existe no desenho. **Janelas e CSV usam exatamente os mesmos intervalos:** o `FrameLog` guarda só os carimbos; a janela e o CSV
derivam `d_i` da mesma função; o teste 8.7/T10 recalcula as janelas **a partir das linhas do CSV** e exige igualdade bit a bit com as janelas do log. Só a
**exibição** converte µs em ms (inteiros: `d/1000` e `d%1000` com 3 casas; o FPS e o 1% low são divisões feitas no fim, uma vez).

**Janela:** a 1ª amostra da sessão abre a janela 1 (não há intervalo antes dela). O intervalo `d_i` pertence à janela em que **termina**. Quando `t_i − t_abertura ≥ 5 000 000` µs
(exatamente 5 s fecha), `d_i` entra na janela, ela fecha e a seguinte abre em `t_i`. Por construção `soma(d) == duração` da janela. Sem timer: sem amostra, sem linha. Um
buraco vira uma janela longa (duração real), nunca uma de 5 s inventada.

**Postos em inteiros (nenhum `ceil` em ponto flutuante; `0.99 * n` em `double` não é exato):** ordenado crescente, `n` intervalos;
- `rank_p99 = (99·n + 99) / 100` (divisão inteira) → o valor é `ordenado[rank_p99 − 1]`;
- `k = max(1, (n + 99) / 100)` piores; `1% low = 1e6 · k / soma_dos_k_piores` (FPS);
- `mediana = ordenado[n / 2]` (a superior, para `n` par);
- `intervalos > 2x mediana`: contagem de `d > 2·mediana` (u64, **estritamente maior**; exatamente 2x não conta).
Conferência: `n = 101` → rank 100, k = 2; `n = 300` → rank 297, k = 3; `n = 301` → rank 298, k = 4; `n = 100` → rank 99, k = 1.

**Linha de log** (uma por janela, `LOG_INFO(Render_Vulkan, ...)`; sem 0.1% low, que o planejador tira do CSV):
`[FrameStats] #3 5.000 s: 300 intervalos, 59.9 FPS, medio 16.7 ms, mediana 16.7 ms, p99 18.9 ms, max 31.2 ms, 1% low 52.1 FPS (media dos 3 piores), 4 intervalos > 2x mediana (33.4 ms)`.
Duração zero (todos os carimbos iguais): `FPS n/d (duracao 0)`, sem `inf`/`NaN`. Janela parcial no fim: o mesmo texto com `parcial` depois do número.

**Sessão: início e fim.**
- `GPU::Impl::Start()` (`gpu.cpp:256`) chama `BeginSession` se `BackStats::Enabled()`. `gpu.Start()` vem antes da liberação da CPU do jogo (`emu_thread.cpp:40`, confirmado pelo
  planejador). Constrói um `Session` novo (nunca zerado; construtor é a única forma de não esquecer um campo), número de série do processo +1, e loga `ligado` com a
  configuração efetiva (janela, teto, pasta). `BeginSession` com sessão ativa: **erro**, não reinicia, a sessão ativa continua intacta.
- `GPU::Impl::NotifyShutdown()` (`gpu.cpp:262`) chama `EndSession` **depois** de `gpu_thread.NotifyShutdown()` (`join` da thread da GPU, `gpu_thread.cpp:185-190`) e antes de o
  `app_loader` morrer (`core.cpp:443` vs `:455`), para ler o título (`GetGameName`, `core.cpp:486-488`; id em `:787`). Sem título: nome `semtitulo`, com o motivo na linha.
- **Fim sem inventar intervalo:** o `EndSession` **não** cria um intervalo até o seu próprio instante. Fecha a janela parcial com os intervalos **já existentes** (duração = último
  carimbo − abertura; se tem 0 intervalos, sem linha) e lê o relógio uma vez (C4): `cauda_sem_amostra = t_fim − t_último_carimbo`, impresso **separado** na linha `sessao N` e no
  comentário final do CSV. Sessão com 0 ou 1 amostra: sem janela, cauda calculada só se houver ≥ 1 amostra.
- **Janela fechando o jogo pelo `closeEvent`:** `ShutdownGame` espera a thread (`emu_thread->wait()`, `main_window.cpp:2132`, confirmado pelo planejador), então o fim da
  sessão roda e o CSV sai. Processo morto: ver o topo.

### 8.6 CSV

- **Nome:** `frametimes_<AAAA-MM-DD-HH-MM>_<título saneado>_<id 16 hex>_s<série>.csv` em `EdenPath::LogDir`. Título: `\ / : * ? " < > |` e controles viram `_`; no máximo 48 bytes, sem cortar no meio
  de uma sequência UTF-8. **Colisão:** a abertura é exclusiva (`"wbx"`, 8.3); se o nome existe, tenta `-2`, `-3`, … até `-99` e então **falha com erro e o caminho base**. Nunca
  trunca nem sobrescreve.
- **Conteúdo:** comentário inicial `# ...` (commit, chave, janela, teto, série), cabeçalho `t_ms,frametime_ms`, uma linha por amostra (`t_ms` desde a 1ª amostra; a 1ª linha tem
  `frametime_ms` vazio), 3 casas decimais exatas (µs). Última linha `# fim linhas=N descartados=M cauda_sem_amostra_ms=… sem_formato=… janela_oculta=…`; **a ausência do `# fim` é o sinal de arquivo incompleto.**
- **Erros com caminho:** falha ao abrir (nenhum nome livre, permissão, pasta inexistente), escrita curta (menos bytes que o pedido) e falha no `fclose`/descarga viram `LOG_ERROR`
  com o caminho, o motivo e os bytes escritos/esperados, e `csv=ERRO` na linha `sessao N`. O arquivo parcial **não** é apagado (fica sem `# fim`).
- **Teto:** 2^22 amostras (32 MiB). Passando, o `FrameLog` conta `descartados` e registra o primeiro `t` descartado; as janelas **continuam** calculando sobre todas as amostras; o CSV
  ganha `# descartados=N a_partir_de_t_ms=…`. Blocos de 65 536 amostras (512 KiB): sem realocação de vetor grande.

### 8.7 Custos e interferência (tudo hipótese até medir)

- **Ligado, por quadro:** um `steady_clock::now()`, um `lock/unlock` sem contenção, uma gravação de 8 bytes, algumas somas; todos dentro da exclusão (C1). Não afirmo
  magnitude. **Uma vez por janela:** ordenação de ~300 valores e, fora da exclusão, formatação e uma linha de log, na thread do `Composite`, depois do carimbo: alonga o
  intervalo **seguinte**. **Alocação:** o primeiro bloco de 512 KiB é alocado **na coleta** (na primeira amostra, na thread do `Composite`, sob a exclusão) e um novo a cada 65 536 amostras.
- **Escrita do CSV** no fechamento, na thread que chama `NotifyShutdown`: formatação e E/S de uma sessão inteira. Não afirmo o tempo; o tamanho cresce com as amostras.
- **Desligado (AGENTS 5.10):** na apresentação, um carregamento de `BackStats::mode` e um desvio; em cada uma das **duas saídas antecipadas**, quando tomada, um carregamento e um
  desvio a mais; um desvio em `Start` e outro em `NotifyShutdown`. Sem relógio, mutex nem alocação. O código novo está no binário, mas não é alcançado.
- **Interferência declarada (AGENTS 5.9):** não muda comandos, fences, pacing nem o `PerfStats`; roda depois do trabalho de Vulkan do quadro. O custo acima entra no intervalo seguinte
  e na cadência. Ligar a chave liga as outras sondas da `BackStats`; o A/B já as tem nos dois braços.
- **Como se mede o custo do próprio FrameStats:** a **mesma configuração com `EDEN_BACK_THREAD_STATS=1`**, em dois builds: o pai (antes do FrameStats) e o commit com FrameStats, pelo
  método fixo (AGENTS 7: draws/s alinhado pelo início da cena, um PowerShell novo por rodada, ruído ~1%). Uma rodada por braço é triagem.

### 8.8 Verificação cruzada na primeira rodada

Lado a lado no mesmo log: a cadência do `[FrameStats]`, a contagem de "Native image queued for display" e (se `record_frame_times` ligado) o CSV do `PerfStats`. As
diferenças entre os três são resultado, não requisito (8.1).

### 8.9 Testes (`src/tests/video_core/frame_stats.cpp`), cada um com a conta

Relógio injetado (`Clock` é um funtor que devolve valores programados), `Fs` falso em memória. Postos pelas fórmulas inteiras de 8.5.

| Caso | Roteiro | Esperado (conta) |
| --- | --- | --- |
| T1 constante | 301 carimbos, passo 16 667 µs | fecha no 300º intervalo (299×16 667 = 4 983 433 < 5e6 ≤ 5 000 100); n=300, duração 5 000 100, mediana = p99 = máx = 16 667, k=3, 0 intervalos > 2x |
| T2 posto n=101 | intervalos `i·1000` µs, i=1..101, em ordem embaralhada fixa | rank = (99·101+99)/100 = 100 → p99 = 100 000; k = (101+99)/100 = 2 → média dos piores (101 000+100 000)/2 = 100 500 → 1% low = 1e6·2/201 000 |
| T3 posto n=301 | `i·1000` µs, i=1..301, embaralhado | rank = (99·301+99)/100 = 298 → p99 = 298 000; k = 4 → piores 301, 300, 299, 298 (ms) → soma 1 198 000 → 1% low = 1e6·4/1 198 000 |
| T4 controle n=300 | `i·1000`, i=1..300 | rank 297, k=3 (p99 = 297 000). Este caso **não** distingue `floor` de `ceil`; fica para fixar o caso exato (o motivo de existirem T2 e T3) |
| T5 bordas de n | n=1, 2, 50, 99, 100, 101 | k = 1,1,1,1,1,2; rank = 1,2,50,99,99,100; mediana idx = 0,1,25,49,50,50; n=0 → `Summarize` devolve vazio (sem divisão por zero) |
| T6 exatamente 2x | `{10 000 ×4, 20 000}` µs | mediana `ordenado[2]` = 10 000; limite 20 000; `20 000 > 20 000` é falso → 0 |
| T7 2x + 1 µs | `{10 000 ×4, 20 001}` | `20 001 > 20 000` → 1 |
| T8 mediana superior | `{10 000, 10 000, 30 000, 30 000}` | n/2 = 2 → mediana 30 000, limite 60 000 → 0; (a mediana inferior daria 10 000, limite 20 000, 2 acima) |
| T9 fronteira em 5 s | carimbos 0, 1e6, …, 6e6; fim a 6 500 000 | J1 fecha no carimbo 5e6: n=5, duração 5 000 000; J2 parcial n=1 duração 1e6; cauda 500 000; outro roteiro 0, 4 999 999, 5 000 000: n=2, duração 5e6 (o 2º intervalo vale 1 µs) |
| T10 conservação e igualdade | 1000 carimbos de uma LCG fixa | Σ n(janelas)+parcial = 999; Σ duração = t_último − t_primeiro; as janelas recalculadas **das linhas do CSV** são idênticas às do log |
| T11 buraco | 0, 16 667, 12 016 667 | uma janela n=2, duração 12 016 667, FPS = 2e6/12 016 667 (não sobre 5 s) |
| T12 acima de 32 bits | 0, 16 667, 5 000 016 667 | intervalo 5 000 000 000 > 4 294 967 296; máx e CSV mostram 5000000.000 ms; `t_ms` = 5000016.667 |
| T13 carimbos iguais | 100, 100, 100; fim em 100 | intervalos 0, 0; janela parcial n=2 duração 0 → `FPS n/d`; mediana 0; 0 intervalos > 2x (0 > 0 falso); cauda 0 |
| T14 relógio regride | 100, depois 50 | 2ª chamada rejeitada, `carimbo_regressivo`=1, sem amostra, último carimbo continua 100 |
| T15 fim sem inventar | 0, 1e6, 2e6; `EndSession` com relógio 2 700 000 | parcial n=2 duração 2e6; cauda 700 000 em separado; total de intervalos 2 |
| T16 exclusão (determinístico) | o relógio falso chama `m.try_lock()` numa **outra** thread e guarda o resultado | durante o relógio de `Push` e o de `EndSession` o `try_lock` de outra thread **falha** (o mutex está preso) → a leitura é sob `m` (C1, C4) |
| T17 chamada tardia | Begin A; 3 `Push`; End A; `Push`; Begin B; `Push` | o `Push` entre A e B: rejeitado, `chamada_tardia`=1, A final com 3 amostras; o depois de B: B com 1 amostra, carimbo = valor do relógio dessa chamada |
| T18 sessões em sequência | roteiro S em A (teto estourado, parcial, saídas antecipadas), End, o mesmo S em B | o instantâneo de B é igual ao do mesmo roteiro num `Session` recém-construído; série +1 |
| T19 Begin com sessão ativa | Begin A; Begin B | erro; A continua ativa e aceitando `Push`, com o conteúdo de antes |
| T20 estresse (TSan, invariantes) | 4 threads × 10 000 `Push`, relógio = contador atômico lido sob `m`; End e Begin no meio | aceitas(A)+aceitas(B)+tardias = chamadas; carimbos de A estritamente crescentes; máx(A) < mín(B); sem corrida. As invariantes não dependem do agendamento |
| T21 teto | teto de teste 100, 250 amostras | 100 linhas, `descartados` 150, linha `# descartados=150 a_partir_de_t_ms=…`; as janelas são **idênticas** às de uma execução sem teto |
| T22 blocos | bloco de teste 4; e o real (65 536) com 70 000 amostras | ordem e contagem preservadas no limite do bloco |
| T23 nome | títulos com `/ : * ? " < > |`, controles, UTF-8 cortável no byte 48, vazio, longo | nome válido, determinístico, ≤ 48 bytes de título sem partir uma sequência, `semtitulo` e motivo quando vazio |
| T24 colisão | `Fs` falso já tem o nome base com bytes sentinela; depois também `-2`; depois `-2` a `-99` | usa `-2`, depois `-3`; sentinelas intactos; com todos ocupados: erro com o caminho base |
| T25 falha de abertura | `Fs` recusa tudo (`permissão negada`) | erro contém o caminho e o motivo; `csv=ERRO` |
| T26 escrita incompleta | o `Fs` aceita só 1000 bytes e devolve contagem curta; outro caso: o `close` falha | erro com caminho e bytes escritos/esperados; sem `# fim` no arquivo falso |
| T27 saídas antecipadas | 3 × sem_formato, 5 × janela_oculta dentro da sessão; 2 de cada fora | sessão: 3 e 5, separados; processo: 2 e 2 |

### 8.10 Mutações temporárias: o caso que derruba cada uma, e por quê

(Conta do desenho; **nenhuma foi executada ainda**. O resultado medido vai na entrega do código.)

| Mutação | Derrubada por | Por quê |
| --- | --- | --- |
| p99 com `floor`: `rank = 99·n/100` | T2, T3 | n=101: rank 99 → 99 000 em vez de 100 000; n=301: 297 → 297 000 em vez de 298 000. **T4 não vê** (n=300: 297 nos dois) |
| p99 sem o `−1` do índice | T2, T3 | rank 100 lido em `ordenado[100]` = 101 000 em vez de 100 000 |
| `k = n/100` (floor, sem piso de 1) | T2, T3, T5 | n=101: k=1 → 101 000 vs 100 500; n=301: k=3 → 900 000/3 = 300 000 vs 299 500; n=50: k=0 (sem piores para somar) |
| `>=` nas intervalos > 2x | T6 | 20 000 ≥ 20 000 conta 1 em vez de 0 |
| limite `2·mediana + 1` | T7 | 20 001 > 20 001 falso → 0 em vez de 1 |
| mediana inferior | T8 | idx (n−1)/2 = 1 → 10 000, limite 20 000, os dois de 30 000 contam → 2 em vez de 0 |
| fronteira `>` no lugar de `≥` | T9 | o carimbo 5e6 não fecha; fecha em 6e6: n=6 duração 6 000 000 em vez de n=5 duração 5 000 000 |
| intervalo de fechamento na janela seguinte | T9, T10 | J1 com n=4 duração 4e6; Σ n ainda fecha, mas as durações e o recálculo pelo CSV deixam de bater com as janelas |
| intervalo em `u32` | T12 | 5 000 000 000 mod 2^32 = 705 032 704 µs → máx e CSV errados |
| `EndSession` inventa o último intervalo | T15 | n=3 em vez de 2 e a cauda some |
| sem guarda de duração 0 | T13 | FPS `inf`/`NaN` no texto em vez de `n/d` |
| relógio fora da exclusão | T16 | o `try_lock` de outra thread passa a **ter sucesso** durante o relógio |
| `EndSession` não solta a sessão | T17 | o `Push` tardio entra em A (A com 4 amostras, `chamada_tardia`=0) |
| `BeginSession` reaproveita o `Session` | T17, T18, T19 | B começa com as 3 amostras de A; o instantâneo difere do recém-construído |
| tirar o mutex | T20 (TSan) | corrida nos acessos à sessão; as invariantes de contagem deixam de valer. Resultado: só ao executar |
| teto corta em silêncio | T21 | `descartados` = 0 e sem a linha `# descartados`; ou as janelas passam a ver só 100 amostras |
| CSV abre com truncamento | T24 | os bytes sentinela do arquivo existente somem |
| erro de abertura engolido | T25 | `csv=ERRO` ausente e sem caminho no texto |
| escrita curta ignorada | T26 | nenhum erro e arquivo falso curto sem `# fim` |
| as duas saídas antecipadas num contador só | T27 | 8 e 4 em vez de 3 e 5 / 2 e 2 |

### 8.11 Compilação, e o que só o build do usuário confirma

**Compila e roda na nuvem:** `frame_stats.h` e `tests/video_core/frame_stats.cpp`, pelo harness novo (`-O2`, ASan+UBSan, TSan). **Não compila na nuvem:** `renderer_vulkan.cpp`
(as três chamadas), `gpu.cpp` (as duas), `frame_stats_session.cpp` (só sintaxe) e o MSVC. **Só o build do usuário confirma:** `Start`/`NotifyShutdown` uma vez por jogo nos dois
modos de fechar; `GetGameName` no fim; o `"wbx"` no MSVC; o custo real do relógio, do mutex e do FrameStats em si (8.7); o que a diferença entre as três cadências (8.8) significa.

### 8.12 Decisões a aprovar

(a) o nome e a definição de 8.1; (b) dois contadores de saída antecipada, por sessão, sob `m` (8.2); (c) `Hub<Clock>` com o relógio sob a exclusão e a sessão movida para fora no fim (8.4);
(d) postos em inteiro e `n/d` para duração 0 (8.5); (e) cauda sem amostra separada, sem último intervalo inventado (8.5); (f) CSV exclusivo `"wbx"` com sufixo `-2…-99` e `# fim` como marca de arquivo
completo (8.6); (g) primeiro bloco alocado na coleta, sem pré-alocar no `BeginSession` (8.7). Se preferir pré-alocar no `Begin`, é uma linha a mais e tira a alocação do primeiro quadro.
