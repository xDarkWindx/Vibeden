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
- **Em curso:** nada.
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
