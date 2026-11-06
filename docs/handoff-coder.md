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
