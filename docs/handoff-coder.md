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
- **Em curso:** desenho das estatísticas de ritmo de quadros (seção 8), só desenho, aguarda revisão.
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

## 8. Estatísticas de ritmo de quadros no log, para o A/B (desenho; sem código)

Escrito sobre `62dd9fe` (`dev`). Graus: **verificado** = lido no código (`arquivo:linha` em `62dd9fe`); **hipótese** = só o build
do usuário ou uma leitura a fazer antes de implementar confirma. **Nenhum código até o OK.**

### 8.1 O que se mede, e o que o número não é

- **Ponto de medida:** uma chamada nova imediatamente antes de `gpu.RendererFrameEndNotify()` em `RendererVulkan::Composite`
  (`renderer_vulkan.cpp:263`), depois de `present_manager.Present(frame)` (`:259`) e do `DispatchWork` do LSFG. Os quadros gerados
  (`HAS_LSFG`, laço de `:243-250`) não passam por ali: só o quadro real. **Verificado.**
- **Grandeza:** intervalo de relógio de parede (`std::chrono::steady_clock`) entre duas chamadas seguidas. É o ritmo com que o host
  **entregou** quadros ao `PresentManager`; **não** é o instante em que o quadro apareceu na tela. Com `async_presentation`
  (`vk_present_manager.cpp:132,165,189`) o `Present` só enfileira para a thread de apresentação, então o número reflete a
  contrapressão da fila, não o scanout. **Verificado** que a fila existe; que ela bloqueia quando cheia é **hipótese** (ler
  `Present` antes de escrever o texto do log).
- **Quadros que não entram** (o notify também não é chamado): `Composite` sai antes quando o swapchain não tem formato
  (`:215-221`) ou a janela não está visível (`:228-230`). **Verificado.** O CSV não tem linha para eles e a sessão não os conta;
  o resumo da sessão (8.4) diz quantas vezes `Composite` foi chamado e não apresentou **só se** isso for medido sem custo extra, senão
  fica registrado como limite. Decisão a aprovar: contar essas saídas (um contador, só com a chave, nas duas saídas) ou deixar como limite.
- **Não é o FPS do jogo:** é a taxa de apresentações do host. Se o jogo apresenta mais rápido do que o host compõe, ou o contrário,
  o número é o do host (é o pedido). O planejador hoje conta "Native image queued for display"; os dois devem coincidir em regime
  e divergir em travada: comparar os dois na primeira rodada é a verificação cruzada (8.7).
- **Em que thread roda:** `Composite` roda dentro de uma operação de sincronização executada pela thread da GPU
  (`gpu.cpp:343-374`, via `TickWork`, `gpu.cpp:231-236`). **Verificado** para `num_fences == 0`; com fences, o `executer` é
  registrado com `RegisterGuestAction` (`gpu.cpp:369`) e roda na thread que incrementa o ponto de sincronização: **hipótese** que
  seja a mesma. Por isso o desenho **não** assume um escritor só: o estado da sessão fica atrás de um `std::mutex`, não contendido
  em regime (custo em 8.3).

### 8.2 Estrutura: lógica pura, cola fina

| Arquivo (novo) | Conteúdo | Compila na nuvem |
| --- | --- | --- |
| `src/video_core/frame_stats.h` (só header, sem Vulkan, sem relógio, sem log, sem E/S) | `Summarize(span<const u32> us)` (média, p99, máx, mediana, k piores, lows, contagem acima de 2x a mediana); `WindowAccumulator::Push(t_us) -> optional<WindowResult>` com o relógio **injetado** (o tempo entra como argumento); `FrameLog` (blocos, teto, descartados); `FormatWindowLine`, `FormatCsv`, `CsvFileName(data, título, id)`; `Session` (estado de uma sessão, 8.4) | **sim** (g++ + Catch2) |
| `src/video_core/frame_stats_session.h/.cpp` (cola) | `BeginSession()`, `EndSession(título, id)`, `inline void OnHostPresent()` = `if (BackStats::Enabled()) OnHostPresentSlow();`; lê `steady_clock`, toma o mutex, chama a lógica, escreve `LOG_INFO(Render_Vulkan, ...)`, grava o CSV com `Common::FS::IOFile` na `EdenPath::LogDir` | só checagem de sintaxe (usa `logging.h`, que o `fmt` do container quebra, ver seção 5) |
| `src/tests/video_core/frame_stats.cpp` + linha em `src/tests/CMakeLists.txt` | testes Catch2 da lógica pura | **sim** |
| `tools/frame-stats-harness/run.sh` | compila o teste contra o header **real** em `-O2` e ASan+UBSan (mesmo molde do `list-diag-harness`; sem stub de log, porque o header não loga) | **sim** |

Em `renderer_vulkan.cpp` entra **uma linha** (`VideoCommon::FrameStats::OnHostPresent();`) e o `#include`. Em `gpu.cpp` entram duas
chamadas (8.4). Não mudo `PerfStats`, a barra de status, o pacing, nem ligo nada por jogo. A chave é a mesma
`EDEN_BACK_THREAD_STATS` (`BackStats::mode`, definida em `back_thread_stats.cpp:19-24`), o que também mantém o A/B com um interruptor só.

**Destino da chave (AGENTS 5.7, 9):** não é chave nova; ela herda a vida da `EDEN_BACK_THREAD_STATS`. Se a estatística de ritmo
virar permanente, ela ganha política própria (L4) em vez de pegar carona; anotar isso no handoff do planejador.

### 8.3 Janela, números e custo

**Janela.** A primeira apresentação abre a janela 1 (não há intervalo antes dela). Cada apresentação seguinte *i* gera o intervalo
`d_i = t_i - t_{i-1}`, que pertence à janela em que **termina**. Quando `t_i - t_abertura >= 5 s`, o intervalo `d_i` entra na janela,
ela fecha, e a próxima abre em `t_i`. Consequência por construção: `soma(d) == duração real da janela` (a abertura é o `t` do
fechamento anterior), portanto `FPS médio = n / duração` é exatamente `1 / média(d)`; o desenho imprime os dois porque o pedido os
lista, e o teste confere a identidade. A janela fecha no quadro que atravessa a fronteira: um buraco sem apresentações (tela de
carga, pausa) vira **uma janela longa e honesta** (por exemplo, "12.4 s"), com `max` grande, nunca uma janela de 5 s falsa e nunca uma
linha por 5 s sem dados. Não há timer: sem apresentação não há linha (limite declarado, e o fechamento da sessão emite a janela
parcial).

**Definições exatas (o teste as fixa):**
- `p99`: posto mais próximo por cima, `ordenado[ceil(0.99 * n) - 1]` (com n=300, o 297º).
- `mediana`: `ordenado[n / 2]` (a superior, para n par).
- `1% low`: `k = max(1, ceil(0.01 * n))` piores intervalos; FPS = `1000 / média desses k (ms)`. A linha imprime o `k`. Com n < 100, `k = 1` e
  o 1% low é o pior quadro; a linha diz isso por causa do `k`.
- `travadas`: número de intervalos **estritamente maiores** que `2 * mediana` da janela (exatamente 2x não conta).
- `0.1% low`: precisa de pelo menos 1000 quadros na janela (`k = ceil(0.001 n) >= 1` só dá "média dos piores" com sentido a partir
  daí). A linha traz sempre o texto `0.1% low n/d (precisa >=1000 quadros; janela tem N; ver o CSV)`; o CSV é a fonte para calculá-lo
  na sessão inteira. Se a janela tiver >= 1000 quadros (taxa >= 200 FPS), o desenho imprime o valor em vez do `n/d`.
- Os intervalos ficam em **microssegundos inteiros** (`u32`), a unidade comum do cálculo e do CSV; a linha converte para ms com 1 casa.

**Linha de log** (uma por janela, `LOG_INFO(Render_Vulkan, ...)`, prefixo fixo para o planejador filtrar):
`[FrameStats] #3 5.003 s: 301 quadros, 60.2 FPS, frametime medio 16.6 ms (mediana 16.6), p99 18.9 ms, max 31.2 ms, 1% low 52.1 FPS (media dos 4 piores), 0.1% low n/d (precisa >=1000 quadros; janela tem 301; ver o CSV), 4 quadros > 2x mediana (33.2 ms)`.
Janela parcial no fim da sessão: o mesmo texto com `parcial` depois do número.

**Custo ligado, por quadro apresentado (hipótese de ordem de grandeza; a medir):** um `steady_clock::now()` (QPC no MSVC, dezenas de
ns), um `lock/unlock` de mutex sem contenção, um acréscimo de 8 bytes no `FrameLog` e algumas somas. Contra ~16 ms de quadro é
ruído; o desenho **não** afirma "sem custo" (AGENTS 5.5) e a primeira rodada compara o FPS do A/B com e sem a estatística.
**Uma vez por janela (5 s):** copiar ~300 valores, `nth_element`/ordenação, formatar e enfileirar uma linha de log, tudo na thread do
`Composite`, depois do carimbo do quadro; isso alonga o **intervalo seguinte** em alguns dezenas de µs (hipótese), e é interferência
declarada. **Memória:** 8 B por quadro (o carimbo `u64` em µs desde o início da sessão; o frametime é a diferença de carimbos vizinhos,
então o CSV não precisa de um segundo vetor), em **blocos de 65536 quadros (512 KiB)**: sem `vector` que realoque e copie dezenas de
MiB dentro de um quadro; uma alocação a cada ~18 min a 60 FPS, na thread do `Composite` (declarada).

**Custo desligado (AGENTS 5.10):** por apresentação, **um carregamento de `BackStats::mode` e um desvio** no `Composite`; nada
mais roda: sem relógio, sem mutex, sem alocação. Por sessão, um desvio em `Start` e outro em `NotifyShutdown`. O código novo
existe no binário (o `.cpp` da cola compila sempre), mas não é alcançado.

### 8.4 Sessão: início, fim, estado

Lição do `list-diag-design.md` 12: estado `static` que nunca volta a zero vaza entre jogos (o `Impl` do ListDiag sobrevive ao
processo). Aqui o estado de uma sessão é **um objeto novo por jogo**, nunca zerado "à mão":

- **Início:** `GPU::Impl::Start()` (`gpu.cpp:256-261`) chama `FrameStats::BeginSession()` **só se** `BackStats::Enabled()`. Ele constrói um
  `Session` novo (janela vazia, `FrameLog` vazio, contadores em zero, hora de início = a da primeira apresentação, não a do `Start`, para
  o carregamento do jogo não entrar como "tempo da sessão") e emite a linha `[FrameStats] ligado: janela 5 s, teto N quadros, CSV em
  <pasta>` (AGENTS 5.6). Hipótese a conferir no código: `Start()` roda uma vez por jogo, depois da carga e antes de qualquer
  `Composite` (a frente o chama, `gpu.cpp:256-261`; `list-diag-design.md` 12.1 diz o mesmo).
- **Fim:** `GPU::Impl::NotifyShutdown()` (`gpu.cpp:264-269`), **depois** de `gpu_thread.NotifyShutdown()`, que faz `join` da thread da GPU
  (`gpu_thread.cpp:185-190`, **verificado**): a produtora normal já não existe. Nesse ponto o `System` ainda tem o processo e o
  `app_loader` (`ShutdownMainProcess` chama `NotifyShutdown` em `core.cpp:443`, antes de `kernel.Shutdown()` `:463` e de
  `app_loader.reset()` `:455`, **verificado**), então `system.GetGameName` (`core.cpp:486-488`) e `GetApplicationProcessProgramID`
  (`core.cpp:787`) valem para o nome do arquivo. Se o título não vier (`!= Success` ou id 0), o nome usa `semtitulo` e a linha de
  fechamento diz por quê (nada de nome padrão silencioso).
- **`EndSession`:** (1) fecha a janela parcial e a imprime; (2) escreve o CSV; (3) imprime `[FrameStats] sessao N: quadros=…, janelas=…,
  csv=<caminho> linhas=…, descartados=…, apresentacoes_fora_de_sessao=…` ou o erro de E/S com o caminho; (4) **aposenta** o `Session`
  (`std::unique_ptr` solto; a próxima `BeginSession` constrói outro). Sem sessão ativa, `OnHostPresentSlow` não toca em nada e incrementa
  um contador de **processo** `apresentacoes_fora_de_sessao`, impresso no próximo `ligado` e no fechamento: uma produtora que sobrevive
  à sessão não some em silêncio.
- **`BeginSession` com sessão ativa:** erro em log, **não** reinicia, devolve falha (mesma regra de `list-diag-design.md` 12.1).
  `EndSession` sem sessão: no-op com uma linha só se a chave estiver ligada.
- **Escrita do CSV:** na thread que chama `NotifyShutdown` (a de emulação), em blocos de ~1 MiB por `IOFile`. Uma hora a 60 FPS são
  ~216 mil linhas (centenas de ms no máximo, hipótese); o atraso fica no fechamento, fora de qualquer quadro. Falha de E/S ou de
  criação da pasta: `LOG_ERROR` com o caminho e o motivo, e o resumo diz `csv=ERRO`.
- **CSV:** pasta `EdenPath::LogDir` (`perf_stats.cpp:45` usa a mesma), nome `frametimes_<AAAA-MM-DD-HH-MM>_<título saneado>_<id 16 hex>.csv`
  (hora local, como o `PerfStats`; título com `\ / : * ? " < > |` e controle trocados por `_`, limitado a 48 bytes; o `id` garante unicidade
  e identifica o jogo mesmo com o título cortado). Primeira linha de comentário `# ...` com commit, chave ativa, janela e teto, para o CSV
  dizer o que rodou; depois `t_ms,frametime_ms`, uma linha por quadro: `t_ms` = tempo desde o **início da sessão** (1ª apresentação = 0.000) e
  `frametime_ms` = intervalo até o quadro anterior (a 1ª linha tem `frametime_ms` vazio: não há intervalo). Três casas decimais (µs).
- **Teto:** `FrameLog` guarda no máximo **2^22 = 4 194 304 quadros** (32 MiB; ~19 h a 60 FPS). Passando disso, os quadros seguintes
  **não** entram no CSV mas continuam nas janelas e no resumo; cada um conta em `descartados`, e o CSV ganha a última linha
  `# descartados=N a partir de t_ms=…` e o resumo repete (AGENTS 5.1: nada corta em silêncio). Alternativa descartada: gravar em disco durante
  o jogo (E/S na thread do `Composite`, risco de travada que a própria medida mostraria).

**Se o jogo fecha pela janela em vez do menu:** o `closeEvent` chama `ShutdownGame` quando há `emu_thread` (`main_window.cpp:4541-4543`,
**verificado**), e o fim do laço da `EmuThread` chama `ShutdownMainProcess` (`emu_thread.cpp:78`, **verificado**): o mesmo caminho do menu,
então `EndSession` roda e o CSV sai. O `yuzu_cmd` também chama `ShutdownMainProcess` (`yuzu.cpp:392`). Se o `closeEvent` espera a thread
terminar antes de o processo sair é **hipótese** (conferir; sem isso o processo pode morrer no meio do CSV). **O que fica se o processo
for morto** (kill, crash, fechar o console, corte de energia): as linhas de janela de 5 s já estão no log (saem durante o jogo); o CSV e a
janela parcial **se perdem**, e o log não terá a linha `sessao N`: a ausência dessa linha é o sinal de sessão não encerrada. Não gravo o
CSV por partes para cobrir isso (ver "Alternativa descartada"); se o usuário quiser, é um segundo passo à parte.

### 8.5 Interferência declarada (AGENTS 5.9)

- Não altera comandos, sincronização, fences, pacing nem o `PerfStats`. Roda na thread do `Composite`, **depois** de todo o trabalho de
  Vulkan do quadro; o que acrescenta é o custo de 8.3 (relógio, mutex, uma gravação de 8 bytes; a cada 5 s a formatação) e uma alocação de
  512 KiB a cada ~18 min.
- Ligar a chave liga também as outras sondas da `BackStats`; o A/B já as tem nos dois braços, então a diferença entre braços não muda,
  mas o **nível absoluto** de FPS com a chave é o do A/B, não o do uso normal.
- O carimbo é tirado depois do `Present` e do `DispatchWork`: o custo variável do `Composite` de cada quadro entra no intervalo. É
  intencional (é o ritmo de apresentação do host), mas significa que travadas dentro do `Composite` aparecem no frametime.
- Janelas e CSV usam o mesmo relógio e os mesmos intervalos; o CSV não é recalculado do log.

### 8.6 Testes (`src/tests/video_core/frame_stats.cpp`; todos falham sem a lógica)

1. **Constante:** 301 carimbos a 16 667 µs: n=300, FPS 60,0, média = mediana = p99 = máx, 1% low = 60, travadas 0, `soma(d) == duração`.
2. **Distribuição conhecida:** 295 × 10 ms + 5 × 100 ms (n=300): p99 = 100 ms (o 297º), `k=3`, 1% low = 10 FPS, média 11,5 ms, mediana
   10 ms, travadas 5; reordenar os mesmos intervalos não muda nada (a ordem não vaza).
3. **Borda das definições:** intervalo exatamente 2x a mediana **não** conta; 2x+1 µs conta; `n=50` dá `k=1` e 1% low = máx; `n=1`, `n=2` e
   `n` par (mediana superior) sem divisão por zero nem índice fora.
4. **Fronteira da janela:** o quadro que atravessa 5 s fecha a janela e abre a seguinte; nenhum intervalo some nem conta duas vezes
   (`soma(n) das janelas + parcial == quadros - 1`; `soma(d) == t_último - t_primeiro`).
5. **Buraco:** 12 s sem apresentações → **uma** janela com duração ~12 s, FPS calculado sobre a duração real (não sobre 5 s).
6. **Janela parcial:** `EndSession` com 2 s de dados emite uma janela marcada `parcial`; sessão com 0 ou 1 quadro: sem janela e sem divisão por zero.
7. **Linha de log:** contém `0.1% low n/d` e o `k` abaixo de 1000 quadros; com 1200 quadros na janela imprime o valor; formato estável (comparação de texto).
8. **CSV:** cabeçalho, número de linhas == quadros, `t_ms` monotônico a partir de 0, `frametime_ms` == diferença dos `t_ms` vizinhos, primeira linha
   sem frametime; a soma dos `frametime_ms` bate com a duração das janelas.
9. **Teto:** teto de teste (ex.: 100) com 250 quadros → 100 linhas, `descartados == 150`, a última linha `# descartados=150 …`, e as **janelas
   continuam corretas** para os 250.
10. **Blocos:** atravessar a fronteira do bloco de 65536 mantém ordem e contagem.
11. **Sessões em sequência:** A (quadros, uma janela parcial, teto estourado) → `EndSession` → B: o `Session` de B é **igual** a um recém-construído
    após o mesmo roteiro (instantâneo comparável: janelas, `FrameLog`, descartados, número da sessão +1); `BeginSession` com A ativa → erro e A intacto;
    apresentação sem sessão → só `apresentacoes_fora_de_sessao` sobe.
12. **Nome de arquivo:** título com `/ : * ? " < > |` e acentos, vazio e longo (> 48 bytes) → nome válido, determinístico, com o `id` de 16 hex.
13. **Concorrência (TSan):** duas threads chamando `Push` por um wrapper com mutex mais um `EndSession` concorrente: sem corrida e sem quadro perdido ou
    duplicado (o wrapper com mutex mora na lógica pura como `LockedSession`, não na cola, para ser testável).

**Mutações temporárias** (cada uma desfeita; o resultado vai na entrega, medido, não previsto): (a) `p99` com `floor` em vez de `ceil` → deve derrubar 2 e 3;
(b) `>=` no lugar de `>` nas travadas → 2 e 3; (c) fronteira `>` em vez de `>=` ou o intervalo de fechamento contado na janela seguinte → 4, 5 e 8;
(d) o teto cortar em silêncio (sem `descartados`) → 9; (e) `BeginSession` reaproveitando o `Session` anterior → 11; (f) mediana inferior em vez de superior → 3;
(g) `k` com `floor` → 2 e 3; (h) retirar o mutex do wrapper → 13 sob TSan. Hoje isto é **o plano**: nenhuma mutação foi rodada.

### 8.7 O que o desenho não cobre, e a verificação cruzada

- Não conta nem mede o quadro **do jogo** (só a apresentação do host) nem o instante na tela (8.1).
- Primeira rodada de medição do usuário: comparar `[FrameStats]` com a contagem de "Native image queued for display" do planejador no mesmo log;
  a diferença entre eles é a primeira coisa a explicar. O custo da própria estatística (FPS do A/B com e sem ela) é medido ali, por um braço extra de uma rodada.
- **Não compila na nuvem:** `renderer_vulkan.cpp` (a linha nova), `gpu.cpp` (as duas chamadas), `frame_stats_session.cpp` (só checagem de sintaxe,
  sujeita ao conflito do `fmt` da seção 5) e o MSVC. **Compila e roda na nuvem:** `frame_stats.h` e `tests/video_core/frame_stats.cpp` pelo harness novo
  (`-O2`, ASan+UBSan e TSan).
- **Só o build do usuário confirma:** que `Start`/`NotifyShutdown` rodam uma vez por jogo nos dois modos de fechar; o `GetGameName` no fim da sessão; o custo real
  de `steady_clock::now()` e do mutex; que o CSV sai ao fechar pela janela.

### 8.8 Decisões a aprovar

(a) o ponto de medida e a leitura "entrega ao PresentManager, não scanout" (8.1); (b) contar ou não as saídas antecipadas do `Composite` (8.1); (c) a janela
fecha no quadro que cruza 5 s, sem timer (8.3); (d) 0.1% low só como `n/d` na linha, com o valor se a janela tiver >= 1000 quadros (8.3); (e) sessão amarrada a
`GPU::Start`/`NotifyShutdown`, não a `core.cpp` (8.4); (f) CSV só no fim da sessão, teto de 2^22 quadros com contagem de descartados, sem gravação durante o jogo
(8.4); (g) resumo de sessão inteira (p99, 1% e 0.1% low sobre todos os quadros, calculados do `FrameLog` em `EndSession`) **fora** deste desenho; diga se quer como
extensão.
