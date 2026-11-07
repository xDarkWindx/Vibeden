# Revisões — novembro de 2026

## 1. Renome visível e ajustes de build (2026-11-07)

Revisão independente de `8e2d6f7`, `adb469e`, `94a4773` e `c484ddd`, com a árvore em `1fb1dc3`.
Foram lidos os quatro diffs, seus consumidores e o desenho histórico (`coder-2026-11.md` 6 e 7).
**Verificado** abaixo significa leitura com referência; **executado** significa as verificações locais descritas
na seção de validação, não build do emulador. Nenhum arquivo de produção foi alterado nesta revisão.

### Veredito por commit

| Commit | Decisão sobre o diff | Limite/pendência |
| --- | --- | --- |
| `8e2d6f7` | **Aprovado no escopo esclarecido pelo usuário:** instalação nova e modo portátil; compatibilidade com instalações antigas dispensada | Validar instalação nova/portátil no Windows; R1 deixou de bloquear por decisão explícita do usuário |
| `adb469e` | **Aprovado** | Geração stable/nightly conferida; apresentação Qt/SDL depende do Windows |
| `94a4773` | **Aprovado como ajuste localizado de build**, não como renome mecânico | Herança CMake reproduzida; build Windows/dependências reais pendente; corrigir a explicação C1 |
| `c484ddd` | **Aprovado como ajuste localizado de build**, não como renome mecânico | Expressões geradas para quatro configurações; link e abertura pelo Explorer dependem do Windows |

### R1 — identidade do instalador (bloqueio retirado após esclarecimento do usuário)

**Decisão vigente (usuário, 2026-11-07):** "nao me importo com instalação antiga. Funcionando uma nova e o modo
portátil é o que importa". Compatibilidade, migração e coexistência com instalações antigas estão fora do aceite.
O diff de `8e2d6f7` fica aprovado nesse escopo, com validação Windows pendente. Os fatos abaixo continuam válidos;
a exigência de compatibilidade e sua consequência bloqueante foram retiradas.

**Verificado:** `8e2d6f7` altera `dist/installer.nsi:23` de `Eden` para `Vibeden`. Essa macro alimenta:

- App Paths e chave de desinstalação (`:26-27`, escritas em `:138-146`);
- `Name`, nome do instalador e diretório padrão (`:31-34`);
- atalhos (`:127-129`) e ProgID/associações de `.nsp`, `.xci`, `.nro` e `.kip` (`:151-156`);
- remoção dos atalhos, ProgID e chaves no desinstalador (`:160-184`).

O novo diretório padrão é `$LOCALAPPDATA\Vibeden`, em vez de `$LOCALAPPDATA\Eden`; o novo instalador só tenta executar
o desinstalador de `$INSTDIR` (`:117`), sem procurar a instalação anterior. Portanto, uma atualização usando o
diretório padrão pode deixar as duas instalações e a entrada antiga de desinstalação. Se o usuário desinstalar a
antiga depois de instalar a nova, o desinstalador antigo apaga as chaves das extensões sem conferir o dono
(`:175-178` já existia antes do renome), removendo também associações recém-apontadas para Vibeden.

**Consequência:** não aceitar a descrição "só texto, sem mexer em valores persistidos" para essa linha. Não há
evidência de perda dos saves por esse diff: `EDEN_DIR`, `PORTABLE_DIR` e organização/aplicação Qt continuam iguais
(`src/common/fs/fs_paths.h:11-12`, `src/yuzu/main.cpp:111-112`). O defeito é de instalação/upgrade e associações.

**Parecer inicial retirado:** exigir identidade estável/migração ou reverter a linha de `PRODUCT_NAME`. O motivo
da retirada é o escopo explícito do usuário, não uma mudança de comportamento ou um teste novo. Manter
`PRODUCT_NAME "Vibeden"`; não há correção de código exigida por R1 neste lote.

**Aceite vigente:** no Windows, compilar/empacotar o instalador e conferir instalação nova, abertura do exe,
atalhos, associações e desinstalação dessa instalação nova. Para o portátil, conferir abertura e leitura/gravação
de config/saves na pasta `user`, sem exigir migração de instalação anterior. Esses testes ainda não foram
executados; build do exe e A/B do FE não substituem a verificação do pacote NSIS. Não executar registro ou
desinstaladores na máquina do usuário como parte desta revisão documental.

O `main` continua parado conforme combinado: faltam a revisão do diff do T4.2 e a validação Windows/build/A-B do
marco. R1 não acrescenta mais uma correção/migração a esse caminho. Esta revisão isolada não é um marco vencido.

### C1 — explicação da herança CMake está imprecisa (P3, não bloqueante)

`CMakeLists.txt:410-412` e a mensagem de `94a4773` dizem que `add_compile_definitions` só atinge targets criados
depois. **Executado:** no CMake 3.31.6, targets do mesmo diretório, criados antes e depois da chamada, recebem as
definições. O que importa aqui é a herança dos subdiretórios já processados, não a ordem de criação de todo target.

A mudança de posição continua justificada: `AddJsonPackage` chega a `CPMAddPackage` (`CMakeModules/CPMUtil.cmake:913`)
e a `FetchContent_MakeAvailable` (`CMakeModules/CPM.cmake:262`), processando o diretório da dependência antes do antigo
bloco Windows. A posição nova precede isso. Corrigir o comentário para falar dessa herança; não desfazer a mudança
funcional por causa da explicação errada.

**Escopo real:** também passam a herdar as definições os outros pacotes compilados entre as duas posições, como
fmt, lz4, zstd, zlib e Opus, se usados no modo bundled (`CMakeLists.txt:442-483`). Não é só Boost. Dependências
importadas/precompiladas não são recompiladas por esse comando; `CPMUtil.cmake:844-862` pode selecionar pacote do
sistema. O valor Windows 10 (`0x0A00`) já era o dos targets do aplicativo; a revisão não encontrou nova exigência
de versão para o aplicativo. Falta conferir os comandos de compilação reais de Boost e aplicativo no Windows,
quando bundled, com `_WIN32_WINNT=0x0A00` e `WINVER=0x0A00`. Não prometer que mudou uma biblioteca importada.

### Demais caminhos conferidos

- **`8e2d6f7`:** a guarda lexical local confirmou mudanças restritas a literais nos 21 arquivos C++/headers
  afetados; a análise XML confirmou que nos oito `.ui` só mudaram conteúdos de `<string>`, preservando nomes dos
  widgets, sinais e estrutura. Foi lido o uso dos literais: logs e títulos não viraram chaves; a chave `Exit Eden`
  continua em `main_window.cpp:1283` e `qt_common/config/uisettings.cpp:45`, os defaults/comparações de nickname
  continuam em `multiplayer/lobby.cpp:68-75` e os defaults de perfil não foram alterados. A mudança da frase-fonte
  de tradução tem o fallback ao inglês já aceito no desenho histórico. `Name=` do `.desktop` é rótulo; `Exec`,
  `TryExec`, ícone e desktop ID permanecem. Nomes cubeb/SDL são de apresentação ao sistema, sem troca de dispositivo
  escolhido nem novo algoritmo de áudio. Mixer e UI não foram exercitados nesta revisão.
- **`adb469e`:** `REPO_NAME` alimenta `BUILD_NAME`/`BUILD_FULLNAME` (`GenerateSCMRev.cmake:47,52,56` e
  `src/common/scm_rev.cpp.in:12-14`). Os títulos usam `g_build_name` (`main_window.cpp:4093`, `bootmanager.cpp:122`,
  `about_dialog.cpp:17` e os dois SDL), de modo que retirar o prefixo literal evita nome duplicado. Esse nome
  também aparece nos relatórios (`core/reporter.cpp:65-67`), não só na janela. Não muda identidade de dados Qt.
  URLs e repositórios de atualização são variáveis diferentes e permaneceram upstream (`GenerateSCMRev.cmake:38-51`);
  atualizar o fork por um serviço próprio não faz parte destes quatro commits. Não interpretar o nome novo como
  mudança do destino do atualizador.
- **`c484ddd`:** opção é `PRIVATE` e está dentro de `elseif(WIN32)`, com ramos MSVC e MinGW
  (`src/yuzu/CMakeLists.txt:398-408`). `Qt6::EntryPointPrivate` já era ligado (`:400`) e `main.cpp:80` mantém `main`.
  Release continua GUI como antes; RelWithDebInfo/MinSizeRel passam a GUI; Debug não recebe essa opção explícita.
  A expressão gerada não altera otimização nem símbolos. `src/yuzu_cmd/CMakeLists.txt` não mudou; cuidado com a
  descrição: o CLI **já tinha** subsistema GUI no Release (`:59`), então "CLI intocado" não quer dizer "CLI console
  em todas as configurações". Não exigir conserto disso como parte desta revisão.

### Validação executada e limites

Em scratch, fora dos arquivos versionados, com CMake **3.31.6** em ambiente Python local:

1. Guarda lexical dos **21** C++/headers e análise estrutural XML dos **8** `.ui` de `8e2d6f7`: passaram. Essa guarda
   não é um compilador C++/Qt; complementa a leitura dos diffs, não substitui build.
2. **Dois** projetos mínimos de herança, com a linha de definições extraída da árvore: quando a chamada precede o
   subdiretório, a biblioteca filha recebe as duas macros; quando vem depois, não recebe. Em ambos, targets do
   diretório pai criados antes e depois recebem as macros. Confirma o mecanismo de C1, sem baixar/compilar Boost.
3. Geração das **oito** combinações MSVC/MinGW × Debug/Release/RelWithDebInfo/MinSizeRel, usando as expressões
   extraídas do CMake real: opção GUI ausente só em Debug; presente nas outras três. Target de controle não
   recebe a opção. Isso é geração em Linux, não link MSVC/MinGW nem execução de um `.exe`.
4. Execução do **gerador SCM real** nos modos stable e nightly com entradas Git determinísticas: nomes
   `Vibeden`/`Vibeden Nightly`, repositórios upstream de atualização preservados.
5. Expansão textual dos valores NSIS antes/depois: confirmou a mudança das identidades listadas em R1. Nenhum
   instalador foi compilado/executado; nenhuma chave de registro foi criada/apagada.

Build completo Windows/Qt/SDL/Boost, link de entrada GUI, abertura pelo Explorer, áudio/mixer e instalação NSIS
não executados. No próximo build, conferir Release com título/Sobre/log, config e Ctrl+Q existentes; para a mudança
nova de subsistema, conferir também um build RelWithDebInfo aberto pelo Explorer e a preservação do Debug. Não
trocar a configuração Release do A/B do T4.2 para fazer esse smoke de configuração. Nenhum harness de coerência
foi rodado: esta revisão não alterou nem testa o contrato de memória da GPU.

## 2. Segunda revisão dos documentos do revisor (2026-11-07, sobre `12bc06d`)

Revisão independente dos nove commits `7dae6fd..12bc06d` (só documentação): revisão do renome,
`implementation-plan-audit.md`, `ocarina-lichii-adaptation-study.md`, `architecture-plan.md` 2.3 e 3.1,
`future-optimizations-plan.md` 5, 6, 7 e 9, e os handoffs. `git diff --check 1fb1dc3 12bc06d` passou.

**Veredito:** aprovado como registro e como proposta. As referências de código conferidas batem. Três correções de
texto e duas pendências de processo, nenhuma bloqueante para o T4.2 em curso.

**Conferido no código (amostra dos achados de prioridade alta):**
- A1:
  - o enum só tem os tipos 0 a 2 (`core/hle/kernel/svc_types.h:74-78`);
  - o validador rejeita o tipo 3 (`svc/svc_address_arbiter.cpp:30-39`) e alinha a 4 B (`:51`);
  - o wrapper estreita X2 para `int32_t` (`svc.cpp:1643`).
- A2:
  - `HasFailedNativeWork` devolve `false` nos dois modos e zera as flags (`video_core/dma_pusher.cpp:60-79`);
  - `draws` é contado no início de `PrepareDraw` (`vk_rasterizer.cpp:337-342`).
- A4: o `CounterReset` de oclusão roda em toda submissão, por `EndPendingOperations` (`vk_scheduler.cpp:447-449`).
- A5: a leitura síncrona faz `Finish` e lê o staging sem invalidar (`buffer_cache.h:2259-2275`).
- A7: `SessionHeldWriteGrain` é um `static const` (`core/gpu_dirty_memory_manager.h:114-116`); `HighAccuracyPartsMask`
  é estático (`accuracy_parts.h:23-29`).
- K1: `IsValidVirtualAddressRange` soma sem conferir overflow (`core/memory.cpp:919-929`).
- K2: RAM bruta de `0x3000` palavras e decodificada de `0x1000` instruções (`video_core/macro.h:261-262`).
- G2: o `subgroup_size_ci` é construído e não entra no `pNext` (`vk_graphics_pipeline.cpp:1576-1595`).
- Atômicos: o `EmitGlobalAtomicAddF32` lança exceção (`emit_spirv_atomic.cpp:560-561`).
- O limite de 8 MiB está em `buffer_cache/storage_buffer_size.h:18`.
- C1: o comentário em `CMakeLists.txt:410-412` ainda diz "only reaches targets created after it".

**Correções de texto pedidas (P3):**
1. `implementation-plan-audit.md` A6, linha 139: "A lacuna H2 do T4.2 já mostra" trata uma hipótese como
   demonstrada (`AGENTS.md` 5.4). Trocar por "a hipótese H2 do T4.2 ilustra", ou citar só o fato verificado
   (`last_usage_tick` só anda no `MarkUsage`, `vk_buffer_cache.cpp:125-128`).
2. C1: o comentário de `CMakeLists.txt:410-412` continua errado no código. É mudança mecânica (texto de comentário);
   cabe ao planejador, num lote, com a mensagem de commit corrigida para "herança dos subdiretórios".
3. A2 limita a métrica 1 do `AGENTS.md` 7: o tempo por draw conta **tentativas**. Ela continua válida para A/B com
   o mesmo workload, como o do T4.2. Para otimizações que pulam ou rejeitam trabalho, a ressalva precisa estar no
   `AGENTS.md` 7, não só na auditoria.

**Pendências de processo (planejador):**
4. O `AGENTS.md` 9 não encaminha para os dois documentos novos. A rota hoje está só nos handoffs. Acrescentar linhas
   para "kernel/Ocarina" e "adaptar mecanismo de outro fork" (`implementation-plan-audit.md`, `ocarina-lichii-
   adaptation-study.md`, `architecture-plan.md` 2.3).
5. A tabela "Ordem recomendada e critérios locais" da auditoria e o passo 2 novo de `future-optimizations-plan.md` 7
   são decisões de ordem e de escopo, que pelo `AGENTS.md` 2 são do planejador. Elas valem como **proposta do revisor**
   até o planejador ratificá-las no handoff, aceitando ou recusando cada linha. Isso evita que o mesmo papel escreva o
   gate e depois revise a entrega contra ele.

**Não muda:** o `main` continua parado até o marco do T4.2 (entrega, revisão do diff, build e A/B). O aceite do renome
vale para instalação nova e modo portátil, com validação no Windows pendente. Os estudos não autorizam port nem mudam
padrões.
