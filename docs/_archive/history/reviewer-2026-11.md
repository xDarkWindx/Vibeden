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

## 3. Diff do T4.2 (2026-11-07, árvore `9249c16`)

Revisados `ca91193`, `1d3f439`, `752eb30` (produção), `8d8fa7e` (harness), `b50131e` (relato), o desenho
10.5.13 e os resultados de `coder-t42-mutants.md`. Decisões e ajustes normativos em
`t4-coherence-fix-plan.md` **10.7**. **Entrega recusada até R1–R3; extração de produção aceita por leitura.**
Os três bloqueios abertos são do detector e da montagem do teste. A revisão inicial da sequência em execução
não detectou um bloqueio de compilação da extração, posteriormente corrigido em `19a3237`; ver o adendo abaixo.
H1 como inversão e H2b restrito a submissões adjacentes foram aceitos pelas razões registradas no plano.

### Validação independente executada

GCC **14.2.0**, Catch2 **3.8.1** compilado em diretório temporário, compatível com o mínimo 3.0.1 do
`cpmfile.json:25`. O pacote bundled do projeto é 3.13.0: esta execução não é o build desse pacote nem do
alvo integrado. O teste e os headers são os da árvore revista, sem alteração. Dependências, cópias de sondagem
e logs ficaram fora da árvore versionada. Nenhum arquivo de produção ou de testes foi editado pelo revisor.

| Execução | Resultado |
| --- | --- |
| `sh tools/upload-reorder-harness/run.sh` (300 iterações) | `-O2` e ASan+UBSan; ordem declarada/semente 1 e aleatória/sementes 11/12: seis execuções, cada uma `53 | 48 passed | 5 failed as expected`, saída 0 |
| Cada `[!shouldfail]` sozinho, pelo mesmo script | Cinco casos, cada um exatamente uma asserção falha esperada |
| `mutants.sh remove-barrier-A remove-upload-end-barrier swap-submit-order` | Controle sem mutação: 0/53 casos falham isoladamente. Três mutações compilaram; 11, 8 e 11 casos falham, respectivamente |
| Três contraexemplos normativos em cópia do teste | Compilaram com `-O2 -Wall -Wextra -Werror`; os três falharam como falhas **normais**, confirmando R1 e R2 |
| `WordManager` real, com sink de contagem de páginas e constantes de página substituídas pelas mesmas da produção | Retornou uma página inteira para marca/consulta parciais, confirmando R3; não foi executado `SynchronizeBuffer` nem `MemoryTrackerBase` completo |
| Reprodução mínima de instanciação explícita, antes/depois de `19a3237` | Membro ordinário falha por ausência de `ImmediateUpload` no buffer Vulkan; membro template compila e executa uma chamada no buffer OpenGL |
| `git diff --check ca91193^ 9249c16` | Passou |

Asserções nas seis execuções: **4793/4860/4751**, respectivamente, em cada um dos dois builds, sempre cinco
falhas esperadas. Não repetido o `list-diag-harness`; os **135 casos** da entrega são resultado relatado pelo
codador, conferido por leitura, não execução desta revisão. Não repetidas as outras 14 mutações; seus resultados
permanecem os do registro do codador. Não houve build Windows, driver, jogo, A/B ou teste NSIS.

Os testes normativos de sondagem foram acrescentados **somente a uma cópia** do arquivo para acessar os helpers
`Hand::S`, `Write`, `Read`, `Bar`, `Go`. Não houve implementação de correção, nem um teste novo versionado que
faça a bateria falhar de propósito. Receitas para reproduzi-los na próxima entrega:

| Sondagem | Conteúdo de `Hand::S(q).cb[kMain]`, na ordem indicada | Esperado normativo / observado |
| --- | --- | --- |
| R1, origem | `Write(0, VertexShader, 0, 64)`; `Bar({FragmentShader, MemoryWrite, Transfer, TransferWrite})`; `Write(1, Transfer, 0, 64)` | Um par `{0,0,1,0}`, execução **sim**, memória **não** / detector retorna zero pares |
| R1, destino | `Write(0, Transfer, 0, 64)`; `Bar({Transfer, TransferWrite, VertexShader, ShaderRead})`; `Read(1, FragmentShader, 0, 64)` | Mesmo par, execução **sim**, memória **não** / detector retorna zero pares |
| R2, composição de faixa | `Write(0, Transfer, 0, 64)`; duas `Bar({Transfer, TransferWrite, Transfer, TransferRead})`, ambas `ranged=true`, `bbuffer=0`, faixas `[0,32)` e `[32,64)`; `Read(1, Transfer, 0, 64)` | Nenhum conflito, cada byte tem dependência / detector retorna um par sem memória |

Todos os acessos acima usam buffer 0; cada identidade tem `part=0`. Os nomes de máscaras representam os valores
de `UF::Stage`, `UF::Access` e `Vk::AccessShaderRead` do teste. `Hand::S` marca a submissão como enviada.
As asserções normativas falharam em `p.size()==1` (R1, duas vezes: observado 0) e `Hand::Go(q).empty()`
(R2: observado `false`). Se a composição parcial for declarada não suportada, R2 deve virar teste de rejeição
explícita; isso é uma redução honesta do subconjunto, admitida pelo desenho.

**Referência normativa consultada:** [Vulkan, stage masks](https://github.com/KhronosGroup/Vulkan-Docs/blob/fa30d4e312e843193601be7cb926c7e25d9ec885/chapters/synchronization.adoc#synchronization-pipeline-stages-masks),
e seções `synchronization-dependencies-chains`, `synchronization-dependencies-access-scopes` e
`synchronization-buffer-memory-barriers` no mesmo arquivo. Revisão externa fixada em
`fa30d4e312e843193601be7cb926c7e25d9ec885`. A regra é explícita: "access scopes do not interact with the
logically earlier or later stages [...] only the stages the application specifies". Não atribuir a expansão
lógica da execução à disponibilidade/visibilidade. As barreiras das duas metades em R2 cobrem todos os bytes;
não há acesso conflitante entre elas que anule o resultado. Esses achados não dependem de medir reordenação
numa GPU NVIDIA.

**Receita da sondagem de R3:** instanciar
`VideoCommon::WordManager<Tracker,1,0x4000> wm(0x100000, tracker)` do header real. Limpar `Type::CPU` em
`[0x100000,0x104000)`, marcar `Type::CPU` em `[0x100100,0x100180)` por `ChangeRegionState`, chamar
`ForEachModifiedRange(Type::CPU,true,0x100100,0x100,callback)`. O callback observado imprime:

```text
upload range: [0x100000, 0x101000), size=0x1000
```

O sink fornece `UpdatePagesCachedCount` e `UpdatePagesCachedBatch` vazios; o stub do include de device memory
fornece `DEVICE_PAGEBITS=12`, `DEVICE_PAGESIZE=4096` e a declaração de `DeviceMemoryManager`. O algoritmo de
seleção/emissão de faixas é o `word_manager.h` real. A ligação desse resultado ao upload foi conferida em
`memory_tracker_base.h:141` e `buffer_cache.h:2006`. O teste integrado já existente
`src/tests/video_core/memory_tracker.cpp:177` também espera páginas inteiras para uma consulta de um ou dois
bytes; foi apenas lido, não executado nesta revisão.

### Limites e correções de relato

**C1 — cobertura aleatória menor que a sugerida pelos comentários (P3, não é motivo adicional de recusa).**
A independência dos esperados em relação ao detector está aceita. Porém:

- O snapshot do valor esperado em `Use` (`upload_reorder.cpp:555`) não é conferido pelo caso aleatório
  (`:1987`); somente os casos dirigidos conferem leituras. Na próxima edição, comparar `RunResult::reads`
  por identidade com os snapshots e incluir um consumidor que deva ler payload não zero, ou manter explícito
  que a verificação aleatória cobre bytes finais/pares/inversões. Um resultado intermediário errado pode
  terminar com bytes finais certos.
- `Noise` ignora o retorno de `InlineMemory` (`:1919`). Sua única chamada começa em offset `0x100`, página 0,
  mas o buffer extra só tem GPU-modificado em `0x1900`, página 1 (`:1939`). Logo o suposto upload de ruído
  retorna `false` no filtro e **nenhum upload é emitido**. Não contar isso como variação exercitada. Ajustar a
  montagem e conferir o retorno/quantidade de operações, ou corrigir o comentário para ruído apenas de usos.
  O trecho não introduz barreira intermediária hoje; corrigir o ruído exige conservar essa pré-condição.

**C2 — imprecisões em 10.6 (texto, não bloqueiam separadamente).** A variante de ocupação de H1 é
**ocupado → livre**, como `BuildH1Occupancy` (`:1481`), não "livre → ocupada" como o item 3 escreveu.
A linha da tabela "remover B da receita" também exagera: o log de `coder-t42-mutants.md` lista **cinco casos**,
incluindo o irmão de **H2a**, mas nenhum irmão/tag de H2b e nenhum XPASS nessa mutação. O XPASS de H2a/H2b é
da outra mutação, **do modelo**, que inclui `TRANSFER` no destino de B. Preservar essa distinção ao atualizar
o relato; os números não provam que remover B conserta os defeitos.

**MSVC/CMake:** inclusão no alvo e definições herdadas conferidas; não encontrado bloqueio concreto por leitura.
Compilar/rodar o alvo **`tests` com `YUZU_TESTS=ON`** precisa constar no build Windows. O script do usuário
seleciona por padrão `yuzu` e `yuzu-cmd` (`tools/windows/vibeden.ps1:144`), portanto um build normal desses
dois alvos não comprova a compilação de `upload_reorder.cpp`. Rodar o filtro `[upload-reorder]` no executável
integrado e conferir a nova contagem após as correções. Os cinco arquivos de produção listados em 10.6 e seus
`static_assert` continuam sem compilação nesta nuvem.

**Estado ao entregar:** só documentação mudou. O próximo passo é corrigir o harness, revisar o delta e então
concluir build/A-B/validação Windows. O `main` não foi movido. A aceitação da produção por leitura não é
aprovação do marco enquanto o teste aceita uma dependência de memória inexistente.

### Adendo: correção de compilação recebida enquanto esta revisão estava em curso

O novo `dev` em `19a3237` contém, após o acréscimo documental `1fd6d30`, a correção de
`UploadEnv::ImmediateUpload` (`buffer_cache.h:2140`). A mensagem do commit relata falha real no MSVC do usuário;
não foi fornecido/executado um build Windows nesta revisão. A compilação original deixou de ser só uma
pendência genérica: a extração moveu a chamada do ramo descartado para um membro ordinário de uma classe
aninhada, alcançado pela instanciação explícita da classe externa. `Vulkan::Buffer` não oferece esse método.

**Aceito o diff corretivo por leitura e caso mínimo:** classe externa `Cache<Buffer,mapped>` com `Env` aninhado,
`void Env::ImmediateUpload(Buffer&)` chamando o mesmo nome em `Buffer`, e `Run` chamando o membro somente em
`if constexpr (!mapped)`. Instanciar explicitamente `Cache<VkBuffer,true>` e `Cache<GlBuffer,false>`, com o
método apenas em `GlBuffer`. O GCC 14.2.0 falha na versão original, mesmo para o ramo descartado. Trocar somente
o membro para `template<class B> void ImmediateUpload(B&)`, como `19a3237`, compila com
`-std=c++20 -Wall -Wextra -Werror`; `Run` não chama o método para Vulkan e o contador de OpenGL termina em 1.
Não é um build da árvore real nem uma medição de custo. A correção permanece necessária no braço novo do
build/A-B; o aceite por leitura da sequência não aprova `9249c16` isolado para compilar.

## 4. Correções do harness T4.2, R1–R3 (2026-11-07, árvore `e6379f9`)

Revisados `514437a`, `1a5d957`, `8630d3e`, plano **10.8**, log das 21 mutações e comparação com a revisão
anterior. **Aprovado o delta; R1–R3 resolvidos no escopo declarado.** Decisões vigentes e respostas sobre os
dois limites em `t4-coherence-fix-plan.md` **10.9**, que supera a recusa de 10.7. Não houve mudança de produção,
receitas, barreiras ou CMake entre as árvores revistas. Nenhum código foi alterado pelo revisor.

### Verificação independente

Mesmo ambiente da revisão 3: GCC 14.2.0, Catch2 3.8.1, headers e teste da árvore revista. Sem build do emulador,
MSVC, jogo, driver ou A/B. Sondagens e logs ficaram fora da árvore versionada.

| Execução | Resultado |
| --- | --- |
| `sh tools/upload-reorder-harness/run.sh` | `-O2` e ASan+UBSan; ordem declarada/semente 1 e aleatória/sementes 11/12; seis execuções, cada uma **65 casos / 60 passam / 5 falhas esperadas**, saída 0 |
| Asserções por semente em cada build | **5594/5740/5607**, sempre cinco falhas esperadas; coincide com 10.8 |
| Tags isoladas pelo script | Cinco casos, cada um com exatamente uma asserção falha esperada |
| Três sondagens originais da revisão 3, anexadas ao fonte novo somente em cópia temporária | **3 casos / 7 asserções passam**, com os esperados originais; antes falhavam 3/3 |
| Duas sondagens de cadeia intermediária, na mesma cópia | **2 casos / 13 asserções passam**; junto das originais, 5 casos / 20 asserções |
| `mutants.sh detector-memory-scope-widened detector-single-barrier-range model-sync-clipped-to-request model-gpu-not-subtracted` | Controle sem mutação: **0/65**; quatro compilaram, derrubando **3/3/4/8** casos isolados |
| `git diff --check 94b95f4 e6379f9` | Passou |

O `list-diag-harness` não foi repetido: não houve mudança em seus headers, chamadores de produção ou testes.
As outras 17 mutações do upload são o resultado do codador conferido por leitura, não execução desta rodada.
O sucesso das sondagens sobre cópia do teste não acrescenta casos ao alvo versionado, que continua com 65.

**R1:** a sondagem origem fragment/escrita vertex e a sondagem destino vertex/leitura fragment agora retornam
o par esperado com execução `true`, memória `false`. `AccessScopeStages` em `upload_reorder.cpp:115` separa
as regras; os casos normativos em `:1522` e `:1535` e controles de aliases/WAR conferem as duas pontas.
O mutante que volta a usar `ExpandSrc`/`ExpandDst` na memória derruba ambos e o caso das extremidades da cadeia.

**R2:** as duas barreiras com faixas `[0,32)` e `[32,64)` agora sincronizam o conflito inteiro de `[0,64)`.
O algoritmo recorta as faixas por recurso, intersecta as extremidades de cada cadeia e une os intervalos
(`upload_reorder.cpp:127`, `:288`, `:352`, `:359`). Casos de vão, sobreposição, somente bytes comuns e recurso
errado conferem a fronteira. O mutante de cobertura por uma única faixa derruba três casos; um deles tem
controle positivo de sobreposição dentro do caso cujo nome menciona vão, por isso também falha nessa mutação.

**R3:** conferidos o bitmap de páginas CPU-sujas, limpeza por página, reunião de páginas contíguas e subtração
GPU posterior (`upload_reorder.cpp:565`, `:810`). Casos em `:1190` e `:1215` afirmam limites/faixas literais;
`BigSync` afirma três partes e total 0x1F00, H3 duas partes e sua sobreposição com o payload. Isso corresponde
às regras lidas/sondadas na revisão 3. Os mutantes de recorte ao pedido e de ausência de subtração derrubam
casos específicos de preparação e as famílias relevantes. Permanece modelo para buffers alinhados, não
execução dos caches completos nem teste de concorrência/staging real.

### Decisão sobre os limites

**Aleatório sem leitura de payload não zero: aceitável, sem cobertura implícita adicional.** O teste agora
compara snapshots de cada `Use` (`:2333`), e exige que o ruído emita uploads (`:2249`, `:2354`); esses uploads
não são lidos por um consumidor posterior no aleatório. O dirigido da receita (`:1029`, `:1040`) lê 0xA1,
enquanto o controle anterior ao upload (`:1046`) lê o valor velho. Assim a lacuna é da combinação aleatória,
não ausência total de verificação de valores. Mantida a decisão não bloqueante C1 da revisão 3; não é preciso
mais uma rodada de implementação para ampliar as famílias. Não usar esse aleatório como prova de leituras
de valores recém-publicados, nem sua execução serial como prova de ausência de corrida da GPU.

**Faixas apenas nas pontas: regra aceita, não uma perda de precisão para cadeias deste subconjunto.** A seção
[Vulkan, access scopes](https://github.com/KhronosGroup/Vulkan-Docs/blob/fa30d4e312e843193601be7cb926c7e25d9ec885/chapters/synchronization.adoc#synchronization-dependencies-access-scopes)
define o primeiro escopo de acesso da cadeia pelo primeiro comando de sincronização e o segundo pelo último.
Os elos internos precisam estabelecer execução; suas faixas/acessos não precisam coincidir com os do recurso
protegido nas pontas. A restrição de recursos continua aplicada onde disponibiliza e visibiliza os bytes.

**Sondagem adicional, para reproduzir:** todos os comandos numa submissão enviada, cmdbuf principal; acessos
do conflito no buffer 0, faixa `[0,64)`. Usar os helpers `Hand` da revisão 3:

1. Escrita transfer (op 0) no buffer 0; barreira de buffer 0 `[0,64)`, `TRANSFER/TRANSFER_WRITE → VERTEX/0`.
2. Leitura vertex (op 9), buffer 1 `[0,8)`; barreira **intermediária** de buffer 2 `[128,192)`,
   `VERTEX/0 → COMPUTE/0`.
3. Leitura compute (op 10), buffer 3 `[0,8)`; barreira de buffer 0 `[0,64)`,
   `COMPUTE/0 → TRANSFER/TRANSFER_READ`; leitura transfer (op 1) no buffer 0 `[0,64)`.

Resultado normativo e observado: nenhum conflito. As pontas não têm ligação direta: vertex e compute são
estágios distintos, exigindo passar pela intermediária. Remover a leitura vertex **ou** a compute deixa um
par sem execução/memória; mudar o recurso da primeira barreira **ou** a faixa da última para `[64,128)` deixa
um par com execução e sem memória. Esses quatro controles também passaram. O teste mostra que aceitar uma
faixa intermediária diferente não dispensa os elos de execução nem a cobertura de memória das extremidades.

**Pendências preservadas:** alvo integrado MSVC `tests`, com `YUZU_TESTS=ON` e filtro `[upload-reorder]`, build
dos adaptadores e A/B com `19a3237` no braço novo. Instalação nova/portátil seguem o escopo do renome; H1/H2/H3
e ownership de `Composite` continuam abertos. `main` permanece parado até concluir o marco no Windows.

## 5. Desenho do T4.3 (2026-11-07, árvore `512a9a2`)

Revisados `ce7277d`, `dc8e693`, desenho **11.5** e a conferência do planejador **11.5.10**.
**Aprovado com ajustes obrigatórios em `t4-coherence-fix-plan.md` 11.5.11.** Quatro decisões do planejador,
três respostas ao codador, prova por caso, escopo e requisitos de validação estão nessa seção. Não houve
implementação, execução do harness, mutação, build ou medição; só documentação mudou.

**Evidência lida e implicações para o desenho:**

- As duas sequências em `upload_reorder_flow.h:167`/`:189` escolhem permissão antes do registro, sem marca
  hoje. Uma marca posterior por cópia protege os uploads seguintes (M1), mantendo a decisão da própria
  chamada. `Buffer::MarkUsage` usa o tick aberto (`vk_buffer_cache.cpp:125`); `TickFrame` depende dele. Isso
  fecha a condição do reset com escrita pendente sob o contrato serial, não prova segurança de concorrência.
- O gate desenhado tem rearme no produtor; a alternativa por tick também não associa atomicamente tick e
  comando. `NextTick` acontece antes de enfileirar o envio (`vk_scheduler.cpp:388-390`). O worker, por sua vez,
  executa o chunk e inicia novos cmdbufs depois do chunk de submissão (`:344`, `:352-354`); a inicialização
  ocorre antes de lançar essa thread (`:55`). **Escolhido gate só do worker**, ligado a esse ciclo real, com
  barreira preguiçosa. Isso evita novo estado dividido entre produtores; a corrida antiga não foi resolvida.
- H2c exige proteção depois de um reset legítimo. A barreira de começo especificada tem estágio/acesso de
  origem e destino explícitos para a dupla de transferências; está entre o principal velho e o upload novo
  na fila. `IsFree` observa um atômico (`vk_master_semaphore.h:37-43`); não adiciona wait da timeline à próxima
  submissão. Mantida a necessidade de dependência explícita do modelo e do mecanismo; nenhum efeito errado
  de hardware foi reproduzido. M1 pode mascarar o H2b original ao impedir reordenação; H2c deve isolar M2.
- B já existe depois de cada cópia em ordem (`vk_buffer_cache.cpp:543`). Ampliar seu destino não cria outra
  chamada por cópia. M2 permanece aceito como agrupamento da dependência na entrada do lote reordenado,
  sem prova de que é mais barato que ampliar B. As hipóteses de custo precisam do A/B, incluindo métricas
  de GPU/apresentação: uma origem só transfer pode herdar dependências anteriores de shaders.
- A transferência imagem→buffer em `vk_rasterizer.cpp:1392-1410` e a cópia dos valores de query em
  `vk_query_cache.cpp:1686-1693` não passam pelo novo gancho de marca de uploads. Os clientes também incluem
  leituras HCR e indirect, não apenas escritas. **H1-b fica em T4.3b**, sem garantia geral neste item.
- `EndRenderPass` pode não ter passada ativa (`vk_scheduler.cpp:471-475`). Contagens de caminhos de cópia
  mostram deslocamento, não o número efetivo de quebras. Não foi exigido contador de quebras adicional.
  A nova contagem de barreiras, se implementada, conta emissões reais no worker sob `Enabled()`.

**Correções de promessas de teste:** a mutação de B que inclui `TRANSFER` não deve derrubar H2c já coberto por
M2. Remover a emissão de begin não altera um teste que só lê sua descrição. O gate deve ser exercitado com
worker atrasado, múltiplos chunks sem envio, novo cmdbuf e submissão vazia, além dos traces literais e das
mutações de mecanismo. A lista vazia de tags precisa ser aceita sem mascarar falha da ferramenta. Recontar
os casos; aproximadamente 75 não é contagem de aceite. As tags residuais do list-diag permanecem.

**Medição decidida:** uma rodada por braço/jogo é triagem. Para o aceite de custo desta mudança de padrão,
completar repetição alternada no FE e Bananza, com hashes/configuração efetivos, pai imediatamente anterior
ao T4.3 e commits M1/M2 separados para atribuição. Não reutilizar `351b775` como pai de T4.3. No mínimo a
resolução deve permitir decidir sobre 5%; nenhuma previsão de frequência/custo do desenho foi medida aqui.

**Estado do marco anterior, recebido por documentação:** o planejador registrou o T4.2 vencido em `cdbe9e5`,
com `tests.exe [upload-reorder]` do usuário (65 casos, 60+5, 5594 asserções em `29259db`), produção MSVC e A/B
FE válido (`351b775` contra `1a71222`, −0,26% por draw, resolução declarada ~2%). Esses logs não foram
reanalisados nesta revisão de desenho. O avanço já registrado de `main` pertence ao marco T4.2; esta sessão
não moveu esse branch nem aprovou o marco de implementação/custo do T4.3.

## 6. Sugestão de codador depois da revisão (2026-11-07)

O usuário pediu guardar a pesquisa de benchmarks e sugerir modelo/esforço de implementação conforme a
dificuldade que resta no desenho revisado. Configuração informada: Sonnet 5.5 medium para codar, Opus 5.5
high para planejar, Sol 6.1 high para revisar; usa assinaturas. É relato operacional, não atribuição de autoria
nem evidência medida por commit. O usuário autorizou a exceção documental à regra de nomes de modelos.

Registro datado, fontes, limites e critérios em `docs/model-selection.md`; `AGENTS.md` 2/9 e o template de
handoff encaminham para ele. O revisor inclui a indicação ao aprovar o desenho; o planejador a leva ao prompt.
Sem troca automática, nova aprovação, mudança dos critérios de qualidade ou delegação entre modelos.

Para T4.3, acrescentada a sugestão em 11.5.11: Sonnet 5.5 high temporariamente, preservando o fluxo existente,
por integração do gate no worker, lifetime e sensibilidade dos testes; Sol high/Standard como alternativa
de cota. A recomendação anterior de Sol foi contextualizada, não apresentada como medição local. Não foi
demonstrado que medium causou as correções anteriores, nem que high as evitaria. Medium continua o padrão
informado para trabalhos mais diretos; nenhuma configuração foi alterada.

Só documentação; `git diff --check` passou. Pesquisa externa guardada como snapshot de 2026-11-07, sem executar
benchmark próprio, harness, build ou código do projeto nesta entrega. `main` não foi movido.

**Esclarecimento subsequente do usuário:** indicar o codador mais barato capaz para tarefas simples, sem
decisões, incluindo Haiku/Terra; indicar maior capacidade para tarefas críticas e complexas. Sonnet medium
é configuração informada, não piso. Critérios em `model-selection.md` e regra em `AGENTS.md` ajustados nos
dois sentidos, sem criar etapa nova para tarefas mecânicas. A sugestão específica de high para o T4.3 permanece
pelos riscos de integração/teste já identificados. Só documentação, checada com `git diff --check`.

## 7. Diff do T4.3 (2026-11-07, árvore `179cc38`)

**Aprovado no escopo de 11.5.11; sem correção de implementação exigida.** Parecer vigente e referências
de código em `t4-coherence-fix-plan.md` **11.7**. Revisados `57dc3b1` e `482f6f6` (produção), `9a78d27` e
`dd06272` (testes/mutações), `7dcc7d0` (docs). Nenhum código da árvore foi alterado; só documentação.
Não houve build Windows, jogo ou A/B; o marco do T4.3 segue pendente e `main` não foi movido.

### Código e contrato

M1 marca todos os destinos depois da permissão, estatística e registro, em ambos os caminhos mapeados,
sem mudar `UsageTracker`, preparação por páginas menos faixas GPU nem o gancho `blkcmp` primeiro. Adaptador
ordinário chama `Buffer::MarkUsage`, que existe também no OpenGL; `ImmediateUpload` permanece template.
O tick é o aberto, sob a premissa serial vigente, sem nova garantia de concorrência.

M2 usa a classe/receita compartilhadas. `ClaimUploadBegin` é chamado dentro da lambda do worker; só
`AllocateWorkerCommandBuffer` rearma o gate, depois do `Begin` real do upload cmdbuf. Inicialização antes da
thread; demais alocações no worker depois do chunk de envio. Capturas por valor de handles/cópias e ponteiro
do scheduler; nenhum `Recorder::this` nem tick adiantado na lambda. Barreira global com origem
`TRANSFER/TRANSFER_WRITE` e destino `TRANSFER/TRANSFER_READ|TRANSFER_WRITE`; `static_assert` confere o
adaptador. Contador sob `Enabled()`, no worker, consumido com `Take` no relatório existente.

Busca de todos os usos do gate e leitura dos chamadores confirmam o contrato; os testes de rearme usam
modelo do ciclo, não compilam/executam `vk_scheduler.cpp`. H1-b, storage de shader e ownership de
`Composite` continuam abertos. Mais marcas e a barreira global existem com diagnóstico desligado; custo
indireto e frequência não foram medidos. Mantida a exigência de A/B antes do marco.

### Execução independente

GCC 14.2.0 e Catch2 3.8.1 já disponíveis na área de trabalho (não é o Catch2/MSVC integrado do emulador).
Na árvore `179cc38`, executados sem argumentos de seleção:

```sh
sh tools/upload-reorder-harness/run.sh
sh tools/upload-reorder-harness/mutants.sh
```

`CPATH`/`LIBRARY_PATH` apontaram para os includes/libs locais do Catch2; `UPLOAD_REORDER_OUT` separou as
saídas desta revisão. `run.sh` compila com `-Wall -Wextra -Werror`; `mutants.sh`, com `-Wall -Wextra`.

| Build | Ordem / semente das montagens | Casos | Asserções | Resultado |
| --- | --- | --- | --- | --- |
| `-O2` | declarada / 1 | 87 | 6131 | todos passam |
| `-O2` | aleatória / 11 | 87 | 6231 | todos passam |
| `-O2` | aleatória / 12 | 87 | 6188 | todos passam |
| ASan+UBSan | declarada / 1 | 87 | 6131 | todos passam |
| ASan+UBSan | aleatória / 11 | 87 | 6231 | todos passam |
| ASan+UBSan | aleatória / 12 | 87 | 6188 | todos passam |

300 montagens sorteadas entre dez famílias por execução, exigindo presença de todas. Zero tags
`[!shouldfail]` no upload; lista vazia aceita, saída 0. A verificação de erro de listagem foi por leitura de
`run.sh` nesta revisão (captura sob `set -e`, apenas o filtro pode não encontrar correspondência); a
simulação de saída 3 descrita em 11.6 é do codador, não reexecutada aqui.

**Mutações: 39 compilaram, 39 derrubaram casos; controle sem mutação 0/87.** Cada caso isolado, 60 montagens
do aleatório por execução. Um parser comparou cada lista ordenada de nomes com o bloco de saída salvo em
`coder-t43-mutants.md`, removendo só o prefixo `upload reorder: ` que esse documento declara ter retirado.
Igualdade exata em todas as 39, inclusive os controles que não falham; nenhuma falha de compilação contada
como sensibilidade. Contagens verificadas:

| Mutações, na ordem indicada | Casos que falham, respectivamente |
| --- | --- |
| `permission-always-true`, `permission-always-false`, `permission-ignores-disable` | 27 / 27 / 2 |
| `track-no-effect`, `tick-not-refreshed`, `reset-without-isfree` | 31 / 13 / 7 |
| `reorder-outside-stream`, `remove-barrier-A`, `remove-barrier-B-call`, `remove-upload-end-barrier` | 15 / 15 / 10 / 13 |
| `swap-submit-order`, `outside-render-pass-on-reordered`, `barrier-ignored-in-order`, `model-B-dst-includes-transfer` | 7 / 4 / 1 / 2 |
| `mapped-offset-not-applied`, `inline-diagnostic-last` | 1 / 1 |
| `mark-nothing`, `mark-before-permission`, `mark-first-copy-only`, `mark-src-offset`, `mark-only-in-order`, `mark-only-reordered` | 22 / 26 / 1 / 9 / 17 / 7 |
| `remove-upload-begin-barrier`, `begin-barrier-on-every-reordered-copy`, `begin-barrier-after-copy`, `gate-not-rearmed-in-gate` | 13 / 7 / 13 / 5 |
| `begin-barrier-weak-source-access`, `begin-barrier-destination-read-only`, `begin-barrier-source-stage-compute`, `begin-barrier-destination-stage-compute` | 6 / 6 / 6 / 6 |
| `model-gate-rearmed-by-the-producer`, `model-gate-rearmed-every-chunk`, `model-gate-not-rearmed-on-allocation`, `model-begin-barrier-eager-on-allocation` | 1 / 1 / 4 / 31 |
| `model-barrier-between-reordered-copies`, `detector-memory-scope-widened`, `detector-single-barrier-range`, `model-sync-clipped-to-request`, `model-gpu-not-subtracted` | 7 / 3 / 3 / 7 / 12 |

`mark-only-*` usa a permissão, não o caminho efetivo; o fallback de H1 explica a diferença e o relatório
é explícito. As mutações do modelo só provam sua sensibilidade aos pontos de rearme. A remoção de begin
não muda os autotestes que instanciam só o descritor; B com destino `TRANSFER` não derruba H2c já protegido.
O mutador não torna saída não zero obrigatória para sobrevivência/erro de compilação; não inferir aceite
do exit code sozinho. Nesta rodada todas as listas foram examinadas, e não há sobrevivente.

### Separação funcional além das guardas de montagem

As cinco antigas falhas esperadas agora são asserções normais de resultado e de mecanismo. Não são cinco
provas isoladas de M2: com marcas vivas, U2 vai em ordem, protegida por A. H2c é a prova necessária de M2,
mantendo M1 e permitindo reordenação após reset legítimo; o próprio relatório distingue falha de pré-condição
de H2c sob `mark-nothing` de falha normativa sob remoção de begin.

Para eliminar dúvida sobre uma falha causada só por guarda, foi copiado `upload_reorder.cpp` para a área
temporária e acrescentados **três casos** ao mesmo TU, sem mudar os casos existentes. Montagem para reproduzir:
cada caso começa com `World w = MakeWorld(); const Params p; RequirePrecondUnmarked(w, p);`.

1. **H1:** `BigSync(w,p)`, `InlineMemory(kBase+p.off,p.size,p.p2)`, `Flush`. Verificar zero inversões,
   `BytesEqualOracle(Execute(),...)` e byte final `p.p2`. Não chamar `BuildH1Size`, que exige a nova marca.
2. **H3, duas chamadas:** `InlineMemory(...,p.p1)`, `InlineMemory(...,p.p2)`, `Flush`. Verificar zero pares
   e bytes iguais ao oráculo, sem exigir novo caminho/permissão antes do resultado.
3. **H2c:** `stream_busy=true`, `InlineMemory(...,p.p1)`, `stream_busy=false`, `Flush`, `Complete(1)`,
   `TickFrame`; exigir um reset e R desmarcada. `InlineMemory(...,p.p2)`, exigir permissão verdadeira e
   caminho reordenado; `Flush`; verificar zero pares e bytes do oráculo. Não exigir a marca de W1 neste
   caso extra: ela foi concluída antes do reset, mesmo na variante sem M1.

`InlineMemory` deve retornar verdadeiro em cada chamada; esses requisitos e os do layout são mantidos em
todas as variantes. Compilação `-std=c++20 -Wall -Wextra -pthread -O1`, mesmo Catch2. Para a cópia sem M1,
priorizar no include path o header temporário produzido por `mark-nothing`; para a sem M2, o produzido por
`remove-upload-begin-barrier`; controle usa o header original. Selecionar só os três casos extras.

- Controle: **3 casos / 30 asserções passam**.
- Sem M1, M2 mantida: **2 casos / 4 asserções falham**. H1 tem uma inversão, bytes finais incorretos
  (vence `p.g`, não `p.p2`); H3 tem um par sem dependência. H2c passa.
- M1 mantida, sem emissão de begin: **1 caso / 1 asserção falha**. Só H2c tem um par sem dependência;
  H1/H3 passam. Os bytes de H3/H2c podem estar corretos no executor serial mesmo sem dependência válida.

Isso confirma a separação dos mecanismos e corrige a frase de 11.6.5: **um par por cenário, em dois casos
normativos**, não dois pares em cada cenário. As sondagens ficaram fora da árvore; não constituem novo
teste mantido nem implementação. O conjunto entregue já satisfaz o contrato de teste de 11.5.11.

### Pendências e documentação ajustada

Mapeamento pós-rebase registrado em 11.7.1. Pai imediato atual **`6cbaad3`**, M1 só **`9a78d27`**, novo
**`179cc38`** (produção de `482f6f6`). `55647e4` é pai equivalente em produção: o diff até `6cbaad3` contém
só docs/`AGENTS.md`; uma rodada existente nele pode contar, identificando o hash efetivo. Corrigida também
a expectativa não medida de "dezenas por segundo" para o contador: observar a frequência, sem impor faixa;
produtor/worker podem ser contados em janelas diferentes. Nenhuma correção muda a decisão de mecanismo.

Primeira compilação real pendente nesta revisão: `vk_scheduler.h/.cpp`, `vk_buffer_cache.cpp`,
`buffer_cache.h` e `back_thread_stats.cpp/.h`; `buffer_cache_base.h` intocado. Fazer build MSVC de produção
e alvo `tests` com `YUZU_TESTS=ON`, filtro `[upload-reorder]`, depois A/B FE+Bananza nos termos de 11.5.11.
Não reexecutado list-diag: não inclui o header mudado, sua rodada recebida não prova M1/M2; três tags
residuais preservadas. Leitores não zero do aleatório e faixas intermediárias mantêm a decisão de 10.9.
`git diff --check` passou. Nenhum ganho de jogo, ausência de corrida ou custo aceitável foi medido aqui.

## 8. Aviso de falha do CI: Linux sem Git no bootstrap (2026-11-07)

O usuário enviou uma captura do aviso "Build: Some jobs were not successful", Linux AppImage falhando
em 28 s e Windows passando em 1 h 20 min 59 s. Conferidos diretamente pela API os jobs, log Linux e
artefatos da [execução 42391891651](https://github.com/xDarkWindx/Vibeden/actions/runs/42391891651).
Commit efetivo **`cdbe9e553f3a6d195dbb9938680535a45cf84a45`**, branch `main`, push do marco **T4.2**.
Não é execução de `179cc38`/T4.3. Consulta feita com o `dev` em `f556a9f`; apenas documentação alterada.

**Verificado no log do job Linux `128461003139`:**

- A imagem `ghcr.io/pkgforge-dev/archlinux:latest` iniciou; checkout terminou com sucesso, mas por
  **download de arquivo pela API**, pois não encontrou Git. O próprio checkout recomenda Git 2.18+ no PATH
  para criar um repositório local.
- Às 16:33:56 UTC, a etapa **Trust the checkout** executou `git config --global --add safe.directory '*'`.
  Erro literal: `line 1: git: command not found`; saída **127**.
- Instalação das dependências, configuração, compilação e empacotamento foram **pulados**. Não há erro de
  C++/Vulkan nem falha de compilação demonstrada nessa execução Linux.

**Causa no workflow** (`.github/workflows/build.yml:30-47`): o primeiro comando que exige Git (`:34`) vem
antes da etapa que instala o pacote `git` (`:43`). Além de impedir esse comando, instalar Git apenas depois
do checkout manteria o fallback por arquivo sem `.git`, indesejado para revisão/versão gerada pelo build.

**Correção delimitada para o responsável pelo CI, ainda não implementada:** instalar Git com sucesso no
contêiner **antes de `actions/checkout`** (por bootstrap pequeno ou instalação antecipada); manter trust e
configuração de cache depois do checkout real. A instalação deve falhar de forma visível se não conseguir
fornecer Git. Verificar no novo log que checkout usa Git, há repositório local e o job chega a Configure/Build;
só uma execução completa pode validar o AppImage. Não basta repetir o mesmo job sem corrigir a ordem.
Os nomes Linux `eden`/`eden-cli` do empacotamento não são, por si, um resíduo errado do renome Windows:
o nome da GUI continua `eden` fora de Windows (`src/yuzu/CMakeLists.txt:242-247`).

**Windows confirmado no job `128461003322`:** Configure, Build, Package e os dois uploads terminaram com
sucesso. Artefatos disponíveis e não expirados na consulta: `vibeden-ns2-fe-windows-x64`
(`13584412848`, 49.880.941 B) e `vibeden-ns2-fe-windows-x64-symbols` (`13584482778`, 197.606.223 B).
É evidência do build/ZIP do commit T4.2, não de execução dos jogos, instalador ou modo portátil. O workflow
usa `YUZU_TESTS=OFF` (`.github/workflows/build.yml:155`); portanto esse job não rodou o filtro do harness.
**T4.3 continua precisando de MSVC/testes e A/B próprios**, conforme 11.7; não avançar `main` por esse aviso.

Só diagnóstico por leitura de fontes/logs e documentação nesta entrega; nenhum workflow foi alterado ou
disparado, nenhum job repetido, nenhum build/jogo executado. `git diff --check` passou. A correção proposta
é localizada no CI, com critério de verificação direto; não exige redesenhar os contratos de upload.

## 9. Desenho da L4 mínima (2026-11-07, árvore `3431e35`)

Revisados `82ef726` (`l4-policy-design.md` 5), conferência do planejador 5.13, requisitos de
`architecture-plan.md` 3.5/5.1, A7 da auditoria e os caminhos existentes. **Aprovado com ajustes obrigatórios
em `l4-policy-design.md` 5.14**, que decide os quatro pontos e as seis perguntas e passa a ser o contrato
para implementação. Não precisa de outra rodada de desenho para esses ajustes. Nenhum código implementado;
nenhum harness novo, build, jogo ou A/B executado nesta revisão de desenho.

**Decisões:** onda 1 só grão/junção, snapshot por processo; máquina genérica em common, entradas/snapshot
em core, tipos/analisadores numa folha sem o gerenciador. Aceitos todo-ou-nada por entrada, D1 estrito,
`grain-4` experimental com mitigação explícita, split/High fora e manutenção transitória dos textos antigos.
`observed` deve dizer raw/não interpretado; Settings são observação no início. Aceito um par FE com conclusão
limitada à janela e resolução suficiente; repetir quando houver surpresa/ambiguidade/ruído relevante.
`.info` auxilia e não condiciona a prova no log; informar cópia do script para `vibeden-tools`.

**Furos de desenho encontrados e fechados documentalmente (não são defeitos novos já implementados):**

- Os tipos/resolvedor estão no gerenciador (`gpu_dirty_memory_manager.h:29-110`). Um common que o inclua
  inverte a camada, e o enum `HeldWriteGrain` proposto duplica o grão e conflita conceitualmente com o
  **struct** de mesmo nome existente. Só mover entradas para `core/policy_registry.h` ainda permitiria
  ciclo com os wrappers. Escolhida extração pura para `core/held_write_policy.h`; registro não inclui seus
  consumidores nem mantém outro cache por política. Preservar `Core::DirtyGrain` e os acessores existentes.
- Erro de alias e origem efetiva precisam coexistir: alias grão `8` + Policy `legacy-64` produz 64/Policy
  com erro do alias, não "default kept: grain-4". O anúncio atual deriva erro/origem do mesmo objeto
  (`gpu.cpp:266-271`), e o relatório periódico usa `HeldWriteGrainOriginName` (`back_thread_stats.cpp:390`);
  conferir ambos, não só a linha nova. Matriz de conflitos/fallbacks obrigatória em 5.14.3.
- D1 não é uma exceção para apenas `00`/`0abc`: é toda string iniciada em `0` diferente de `0`. O teste
  atual (`list_diag.cpp:4993-5000`) exige a regra antiga; precisa atualização explícita de valor/erro,
  mantendo fonte única e o oráculo antigo só no teste. As três falhas residuais permanecem.
- Há também **D2, captura comum**: o grão já é capturado nos gerenciadores construídos em `System::Impl`
  (`core.cpp:114-123`, `:537`, `:575`); a junção hoje tem primeiro uso próprio. Snapshot comum congela ambos
  no primeiro acesso a qualquer um. Aceito com ambiente definido antes do processo e sem reconfiguração
  via alteração posterior do ambiente. Testar explicitamente. `core.cpp:308` é setup da aplicação, não
  construtor nem prova de ausência de log; a ordem real do SDL aparece em `yuzu_cmd/yuzu.cpp:178-208`.
- Testar só `Session()` novo deixaria os wrappers antigos e o gerenciador fora da prova. Exigir e2e com
  seus headers reais e manager default, esperados externos literais e mutações que devolvam cada wrapper
  à fonte antiga. Mesmo processo precisa de duas TUs alcançando a mesma instância; alteração de ambiente
  só em subprocesso dedicado. Controlar/herdar explicitamente aliases/Policy/expectativas nas ferramentas.
- Duas partidas podem mudar Settings/raw sem mudar a L4: comparar o bloco efetivo, não o resumo inteiro.
  Formatador puro recebe observações, não as relê escondido. `.info` deve buscar `[Policy]` literalmente
  ou escapado, conservar todas as partidas e usar o log copiado, sem inferir modo efetivo do perfil.
- `requires` avalia candidato completo sem depender da ordem textual e desfaz toda Policy inválida.
  Produção sem restrições nesta onda; caso sintético não prova combinações futuras de aliases/presets.
  Validar metadados; fronteira declarada não equivale a prova de consumo. O recorte de quatro Settings
  não é inventário completo: `settings.h:480`, `:525`, `:596` já mostram outras escolhas fora da migração.

**Recomendação operacional:** Terra medium/Standard como primeira implementação, com contrato fechado,
dois campos fixos e testes determinísticos possíveis fora do emulador; alternativa Sonnet 5.5 medium.
Não recomendar Haiku/low para o pacote inteiro; só edições isoladas mecânicas cabem nele. Escalar para
Sol high/Standard ou Sonnet high se persistir divergência sem causa após isolamento; nova arquitetura
volta ao desenho. Motivos/condições em 5.14.5 e critérios em `model-selection.md`; sem benchmark novo,
comparação local de modelos, delegação ou troca automática de configuração.

**Limites de validação:** código do registro ainda não existe. As provas de parser/projeção/wrappers e os
processos e duas unidades de tradução são requisitos da implementação, não execuções feitas aqui. Os adaptadores de
`core/core.cpp`, `video_core/gpu.cpp` e `video_core/back_thread_stats.cpp` dependem do build integrado.
Depois: harness próprio, list-diag nos dois grãos, mutações identificadas, MSVC/`tests`, perfis funcionais
e A/B FE. Novas contagens só na entrega; nenhuma estimativa vira critério. `git diff --check` passou.
Só documentação; `main` não foi alterado.

## 10. Diff do bootstrap Git do CI Linux (2026-11-07, `ce2bac0`)

**Diff aprovado**, por resolver exatamente a causa observada na seção 8. A instalação
`pacman -Syu --noconfirm --needed git` agora precede checkout e Trust
(`.github/workflows/build.yml:32-39`); não precisa do conteúdo do repositório. Usa atualização completa
`-Syu`, sem introduzir sincronização parcial `-Sy`. No `shell: bash` configurado, falha do comando interrompe
o passo/job; não há fallback que finja bootstrap bem-sucedido. A instalação completa posterior mantém Git.

**Conferência executada:** parse dos workflows do pai e de `ce2bac0` com PyYAML; asserções de que o primeiro
passo novo é Install Git, seguido de checkout/Trust, todos os passos Linux anteriores ficam idênticos depois
do novo, o job Windows e os campos globais são iguais. `bash -n` aceita o comando acrescentado.
Leitura do diff confirma só cinco linhas novas, nenhuma mudança no código de produção. Sem novos testes
mantidos ou alterações do workflow nesta revisão.

Isso valida estrutura/ordem e sintaxe, **não executa pacman, checkout no contêiner ou o AppImage**. Continua
pendente uma execução de CI contendo `ce2bac0`: conferir Git real/`.git`, versão gerada e pipeline até
Build/Package. A execução antiga `42391891651` não contém essa correção. Nenhum workflow/job foi disparado,
repetido ou publicado nesta revisão, e não se avançou `main` para testar. `git diff --check` passou.

## 11. Diff da L4 onda 1 (2026-11-07, árvore `3166661`)

Revisados `16e9b16`, `906fdcd`, `fe42285`, `2a3d17b` e docs `5a457cc` contra 5.14. Decisão vigente em
`l4-policy-design.md` **5.16**: **produção aceita por leitura no escopo, entrega completa pendente de
R1/R2 do harness**. Nenhum código de produção/teste/ferramenta alterado na árvore; só documentação.

### Produção e metadados

Camadas sem ciclo; tipo de grão único na folha. Os wrappers e gerenciador default consomem o snapshot
único; o teste de duas TUs executa essa ligação. Matriz 5.14.3, D1/D2, erros independentes de origem,
rollback e defaults conferidos por leitura e execução. Anúncio em `gpu.cpp:68-89` e `:287-302` encaminha
Settings/raw e níveis no ponto previsto. `.info` usa o log copiado e busca literal, com todas as partidas;
PowerShell não executado. `core.cpp` e `back_thread_stats.cpp` não têm diff e continuam consumindo os
wrappers; primeira compilação desses três .cpp com os headers novos ainda depende do Windows.

O oráculo congelado foi comparado ao pai real `12c3db1`: tokens idênticos em seis funções do grão
(`HeldWriteGrainName`, `HeldWriteGrainOriginName`, `HeldWriteGrainMitigationNote`, `ResolveHeldWriteGrain`,
`DescribeHeldWriteGrain`, `IsHeldWriteGrainError`) e no parser antigo de merge. Comentários/whitespace
externos ignorados, **literais de string preservados** nessa comparação. A bateria compara textos antigos
byte a byte nos cenários compatíveis; não se alegou enumeração de todas as strings. O formato periódico
permanece no mesmo fonte, com origem Policy acrescentada no helper; emissão real não rodada na nuvem.

**`logic_error` aceito, sem gate novo de compilação.** Metadados inválidos não fornecem índices;
`Core::Policy::Resolve` verifica `registry_errors` antes da projeção e lança (`policy_registry.h:69-74`).
Os parsers fixos só retornam índices 0/1 ou rejeição; entradas inválidas comuns vão para `problems`, sem
invocar o erro de metadados. Checagem estrutural constexpr na tabela fixa seria melhoria, sem duplicar
validador nem eliminar os controles de execução necessários; não é correção exigida nesta entrega.

Sondagem executada, TU mínimo incluindo o registro real: default retorna snapshot 4 B/0 problemas;
alias `8` e Policy `unknown=x` retornam snapshot 4 B/2 problemas, sem exceção. Uma cópia do registro com
default do grão **9** compila, mas `Session()` lança `logic_error` com
`held_write_grain: invalid default index or absent modes`; o `catch` da sondagem imprime o motivo e sai
com código escolhido 23, sem receber snapshot. Isso distingue erro do programa de erro do usuário, não
comprova a apresentação de uma exceção não capturada no frontend.

### Reprodução independente

GCC 14.2.0, Catch2 3.8.1, Debian 13; mesmo fonte de teste em duas TUs. `run.sh`: seis execuções puras
(`-O2`/ASan+UBSan, declarada e aleatória 11/12), cada uma **38 casos/304 asserções**; quinze processos
de ambiente literal com **15 asserções cada** e captura D2 com **16**. Todos passam. São 40 casos
distintos/244 execuções de casos na rodada, não 244 casos distintos.

Mutador completo: um controle independente **0/40**, **35 compilam**, **40 alvos isolados cada**,
**1400** execuções mutadas. Comparação automatizada do `results.json` com todos os títulos/listas de
`coder-l4-mutants.md`: igualdade exata, inclusive ordem dos nomes. Soma **182 combinações marcadas**.
Inspeção dos logs detectou dois SIGSEGV; as outras 180 terminações falhas são normais. Cada uma das 35
possui ao menos uma falha normal; o problema não apaga todas as provas de sensibilidade.

List-diag: executado novamente com overrides Policy/merge herdados de propósito; o script os limpa.
Dez execuções, ambos os grãos: `-O2`, TSan, ASan+UBSan e `-O2` aleatória 11/12. Em todas,
**135 casos/132 aprovados/3 falhas esperadas**, sem relatório de sanitizer. Primeira tentativa não
compilou por Boost ausente; foi descartada. Boost 1.83 e dependências foram extraídos de pacotes oficiais
Debian numa área local, sem instalação de sistema; rodada completa posterior passou. Catch2 local via
`CPATH`/`LIBRARY_PATH`, saídas separadas em área de trabalho. Nenhum teste novo mantido nesta revisão.

### R1 — teste D1 indexa vetor vazio depois de CHECK

Em `src/tests/common/policy.cpp:269`, cardinalidade é `CHECK`, que deixa o caso prosseguir; em `:271`
acessa `problems[0]` se a entrada era inválida, mesmo que o mutante não tenha produzido problema algum.
Reprodução com os binários mutados reais e somente
`policy legacy: merge D1 class and strict diagnostics`, reporter compact, ambiente L4 limpo:

| Mutação | Primeiro resultado | Encerramento |
| --- | --- | --- |
| `ignore-alias` | Falha de efeito e depois `0 == 1` na cardinalidade | SIGSEGV, retorno −11 |
| `permissive-merge` | Falha de efeito, flag invalid e depois `0 == 1` na cardinalidade | SIGSEGV, retorno −11 |

Exigir `REQUIRE`/guarda que interrompa antes do acesso; preservar o caso e os valores D1. Uma falha de
produção deve derrubar a asserção, sem tornar o próprio teste indefinido. O fato de haver CHECKs falhos
antes do aborto não torna seguro o acesso nem valida a classificação do executor.

### R2 — executor aceita fatal sem asserção normativa

`tools/policy-harness/mutants.py:98-104` classifica retorno não zero + resumo de um caso falho como
sensibilidade. O resumo também é emitido pelo handler fatal do Catch2. Controle real, fora da árvore:

```cpp
#include <csignal>
#include <catch2/catch_test_macros.hpp>
TEST_CASE("policy probe: fatal without an assertion", "[policy-pure]") {
    std::raise(SIGSEGV);
}
```

Compilado só com Catch2Main/Catch2, sem headers de produção. Importado o `mutants.py` original por
`importlib`, substituída **apenas** sua função de seleção `targets` para enumerar esse único caso real;
`exercise()` ficou intacto, sem fabricar stdout/status. Resultado: **`(1, ['fatal without assertion'])`**.
O log contém `failed: fatal error condition`, `SIGSEGV`, `test cases: 1 | 1 failed`; não havia CHECK/REQUIRE
no TU. O Catch2 contabiliza internamente o fatal como uma asserção falha, o que não é a prova normativa
que o contrato da ferramenta exige.

O executor precisa recusar fatal/sinal/exceção inesperada, além de falha de ferramenta/seleção vazia,
e aceitar a asserção falsa normal como sensibilidade. Levar em conta Windows; status negativo isolado
não é critério portátil. Controles prescritos em 5.16.4. Não remover mutações ou o caso D1 para esconder
os abortos. Corrigir teste/executor, repetir harness/35 mutações, atualizar relatório e revisar o delta.
Produção pode ser compilada/medida em paralelo; os bloqueios não alteram o código dela.

**Escopo restante:** revisão do delta R1/R2 e validação Windows/`tests`, perfis/log real, PowerShell e
A/B FE permanecem. Não rodados os .cpp do emulador, jogo ou A/B nesta revisão. `main` não foi movido.
Só documentação; `git diff --check` passou. Sugestão de codador para o retorno localizado em 5.16.4:
Terra low/Standard, medium se a classificação portátil exigir investigação, sem trocar automaticamente.

## 12. Handoff do revisor até 2026-11-07, preservado como estava

Movido do `docs/handoff-reviewer.md` na revisão dos docs de 2026-11-07 (planejador), que reduziu o handoff ao estado
atual. Pareceres vigentes continuam nos planos dos itens.

### 12.1 Estado

- **Diff L4: produção aceita por leitura; entrega completa pendente de R1/R2 (`497b0d0`):** revisados
  `16e9b16`, `906fdcd`, `fe42285`, `2a3d17b`, `5a457cc` sobre `3166661`. Parecer em
  `l4-policy-design.md` **5.16**, evidência em `history/reviewer-2026-11.md` **11**.
  Camadas, tabela 5.14.3, D1/D2, wrappers e textos compatíveis conferidos. `logic_error` de metadados
  aceito; static_assert estrutural é melhoria opcional, não gate desta onda. Configuração inválida do
  usuário não toma o caminho de erro de metadados da tabela atual. Nenhum defeito de produção encontrado.
  **R1:** teste D1 usa CHECK antes de indexar vetor que o mutante deixa vazio. **R2:** executor aceita
  SIGSEGV como sensibilidade normativa. Reproduzidos dois abortos reais e um controle sem CHECK/REQUIRE
  que `exercise()` também aceita. Exigir guarda fatal no teste e classificação que recuse fatal/sinal/
  exceção inesperada, seleção vazia e falha de ferramenta. Não remover o caso/mutações nem mudar produção.
  **Retorno delimitado sugerido:** Terra low/Standard; medium se classificação portátil exigir investigação.
  Depois repetir harness/35 mutações e revisar o delta. Produção pode ser compilada/medida em paralelo.
  Pai atual `12c3db1`; `e4b5fd4` é equivalente em produção (diff só CI). Só documentação nesta revisão.
- **Desenho L4 aprovado com ajustes obrigatórios (`fb3182f`):** `82ef726` e conferência `3431e35`;
  contrato vigente em `l4-policy-design.md` **5.14**, evidência em `history/reviewer-2026-11.md` **9**.
  Incorporado pela implementação; R1/R2 de 5.16 não exigem nova rodada de desenho.
  Máquina genérica em common; tipos/analisadores na folha `core/held_write_policy.h`; entradas/snapshot
  em `core/policy_registry.h`, sem incluir seus consumidores. Um enum de grão, um snapshot por processo.
  Aceitos transação por entrada, D1 estrito, grain-4 experimental, split/High fora e textos antigos mantidos
  nos cenários compatíveis. Erro de alias separado da origem efetiva; D2 declara captura de ambas no primeiro
  acesso a qualquer política. Exigir testes de wrappers/manager reais, duas TUs, subprocessos controlados
  e mutações de migração; somente parser/formatador não provam integração. Só documentação nesta revisão.
  **Codador sugerido para a implementação original:** Terra medium/Standard; alternativa Sonnet 5.5 medium. Escalar para Sol high/Standard
  ou Sonnet high se persistir falha isolada sem causa; mudança de mecanismo volta ao desenho. Critérios em
  `model-selection.md`; não houve troca/delegação automática ou benchmark novo.
- **CI Linux: diff `ce2bac0` aprovado (`fb3182f`):** instala Git antes de checkout/Trust com `pacman -Syu`;
  parse YAML, comparação estrutural com o pai e `bash -n` passaram. Bootstrap falha visivelmente se pacman
  falhar. Demais passos e Windows intactos; uma execução real contendo a correção segue pendente. Evidência
  em `history/reviewer-2026-11.md` **10**; não se alterou/disparou workflow nesta revisão.
  Diagnóstico original (`f708534`): execução `42391891651`, commit **`cdbe9e5` do T4.2**, não T4.3.
  Linux falhou antes da compilação: `git: command not found` (127), etapa Trust anterior à instalação de Git.
  Checkout caiu para arquivo pela API; conferir Git/`.git`, versão gerada e Build/Package no novo CI.
  Windows compilou/empacotou com sucesso; ZIP e símbolos publicados. `YUZU_TESTS=OFF`; não é validação
  do alvo `tests` nem do T4.3. Evidência e links da execução antiga em **8**.
- **Diff T4.3 aprovado (`cbaefbc`), sem correção de implementação exigida:** `57dc3b1`/`482f6f6` (produção),
  `9a78d27`/`dd06272` (testes/mutações), `7dcc7d0` (docs). Parecer vigente em `t4-coherence-fix-plan.md`
  **11.7**, evidência em `history/reviewer-2026-11.md` **7**. Só documentação alterada nesta revisão.
  Gate só do worker, único rearme em `AllocateWorkerCommandBuffer`; marcas de todos os destinos depois
  da permissão/registro. Capturas, máscaras e contador aceitos por leitura; integração MSVC pendente.
  Harness independente: 87/87 passam, sem tags, seis execuções; todas as 39 mutações compilam e seus
  conjuntos de falhas coincidem com o relatório. Três sondagens extras separam M1 de M2 sem guardas da nova
  marca. Corrigido texto de H2c: um par sem dependência por cenário em dois casos, não dois pares por cenário.
  **Estado posterior recebido (`ace0516`): marco T4.3 vencido**, conforme o planejador. MSVC/tests em
  `61c20f6`: 87 casos/6131 asserções passam; ajuste de captura no teste, produção igual. A/B FE+Bananza
  alternado recebido como válido/sem regressão demonstrada. Logs Windows/A-B não reanalisados nesta revisão;
  registro em `history/planner-2026-11.md`. `main` já avançou naquele marco, não foi movido nesta sessão.
- **Orientação de modelos incorporada (`0599690`):** `model-selection.md` guarda configuração do usuário,
  benchmarks datados/fontes e critérios. Após revisar o desenho, sugerir modelo/esforço com motivo e condição
  de escalada; o planejador inclui no prompt. Sem troca automática nem novo gate. Exceção documental de nomes
  autorizada pelo usuário, mantida a regra de atribuição fora de seleção operacional.
  Padrão informado: Sonnet 5.5 medium codando, Opus 5.5 high planejando e Sol 6.1 high revisando. Para T4.3,
  11.5.11 sugere Sonnet high temporariamente; Sol high/Standard é alternativa de cota. Não atribuir os erros
  anteriores a medium; nenhuma comparação local provou isso e nenhuma configuração foi alterada.
  **Esclarecimento incorporado (`a979594`):** escolher o mais barato capaz, inclusive Haiku/Terra em tarefa
  simples sem decisões e com verificação direta; maior capacidade para tarefa crítica e complexa. Sonnet
  medium não é piso. Recomendar redução de modelo/esforço quando couber, sem etapa nova nem troca automática.
- **Desenho T4.3 aprovado com ajustes obrigatórios:** `ce7277d`, `dc8e693` e conferência do planejador 11.5.10.
  Decisão vigente em `t4-coherence-fix-plan.md` **11.5.11**; registro em `history/reviewer-2026-11.md` **5**.
  M1 marca todos os destinos depois da permissão/registro. M2 é preguiçosa, com gate **só no worker**, reclamado
  ao executar a cópia e rearmado no novo cmdbuf real; não usar rearme no produtor nem tick como reserva de posição.
  H1-b fica em T4.3b; storage e corrida de `Composite` continuam fora. Sem implementação nesta revisão.
- **Marco T4.2 vencido conforme o planejador (`cdbe9e5`):** produção MSVC, filtro do usuário em `29259db`
  (65 casos, 60+5, 5594 asserções) e A/B FE válido registrados no handoff/histórico do planejador. Logs não
  reanalisados aqui. O `main` já avançou naquele marco; não foi movido nesta sessão. T4.3 tem marco próprio.
- Revisados o desenho T4.2 (`a217bc8`, `dc6b607`) e a conferência do planejador (`f2d6e11`).
- Desenho aprovado com ajustes obrigatórios em `docs/t4-coherence-fix-plan.md` **10.5.13**; essa seção prevalece
  sobre as propostas de 10.5. A revisão original do desenho não executou implementação, compilação ou medição.
- **Diff T4.2 revisto:** `ca91193`, `1d3f439`, `752eb30`, `8d8fa7e`, `b50131e`. Parecer em
  `t4-coherence-fix-plan.md` **10.7**, evidência em `history/reviewer-2026-11.md` **3**.
  Sequência de produção aceita por leitura **com `19a3237`**, receitas compartilhadas aceitas. Aceitas H1 como
  inversão e H2b restrito à adjacência neste scheduler. A recusa inicial por R1–R3 foi superada pela revisão abaixo.
- **R1–R3 resolvidos; delta aprovado:** `514437a` (harness), `1a5d957` (mutações), `8630d3e` (docs, 10.8).
  Decisão vigente em `t4-coherence-fix-plan.md` **10.9**, evidência em `history/reviewer-2026-11.md` **4**.
  Sem novo bloqueio de harness; produção/receitas/barreiras não mudaram. Só documentação mudou nesta revisão.
  Aceitos os limites: aleatório não tem leitor de payload não zero (há dirigido que lê 0xA1); as faixas/acessos
  de memória nas pontas da cadeia bastam pela regra Vulkan, mantendo válidos todos os elos de execução.
- `19a3237`, recebido durante a revisão, corrige falha de compilação relatada no MSVC: membro ordinário
  `UploadEnv::ImmediateUpload` era instanciado também para Vulkan, que não o tem. A leitura inicial não detectou
  esse bloqueio; membro template aceito por leitura e reprodução mínima antes/depois. Não aceitar `9249c16`
  isolado para compilar; incluir a correção no braço novo. MSVC do emulador não foi repetido nesta revisão.
- Revisados e aprovados no diff os quatro commits de renome: registro em `docs/history/reviewer-2026-11.md` 1.
  **R1 deixou de bloquear:** o usuário dispensou compatibilidade com instalações antigas; o aceite é instalação
  nova e modo portátil funcionando. Não reverter `PRODUCT_NAME` nem exigir migração. Validação Windows pendente.
  C1 é comentário impreciso sobre herança CMake, não bloqueante. Nenhum código de produção foi alterado.
- Próximo passo: corrigir **L4 R1/R2 de 5.16.4**, repetir harness/mutações e revisar o delta. Windows/`tests`,
  perfis/log real e A/B FE seguem pendentes, podendo correr em paralelo com produção igual. `.info` é
  auxiliar; copiar script para `vibeden-tools` ao atualizá-lo. Não liberar marco L4/main nesta revisão.
  CI precisa de execução própria, não de redesenho. Instalação nova/portátil continua o escopo do renome.
- Auditoria código/plano para Ocarina e desempenho concluída em `docs/implementation-plan-audit.md` (A1–A7).
  Confirmadas lacunas de ABI, estado de falha, contagem de tentativas, integração dos contratos, queries e
  fronteiras de política; A3 é hipótese de falta de progresso/publicação, ainda sem reprodução. Os critérios
  por tipo de mudança permitem itens locais sem esperar a correção de todos os problemas. Só documentação mudou.
- Pesquisa no repositório solicitado `zortos293/Lichii`, cabeça `nx2` fixada em `91d1aada`, comparada com `eb6327a`:
  `docs/ocarina-lichii-adaptation-study.md`. Sem port; leitura de diffs/hunks selecionados. Lacunas relevantes:
  task/mesh ausente, MME precisa ampliar também código decodificado/JIT, ABI64 com validação de overflow,
  gathers/ponteiros/bounds e publicação de queries. Partes já presentes não devem ser importadas de novo.
  A lista histórica de fontes não comprova ganho nem integração; PRs #175/#176 estavam fechados sem merge.
- Orientação do usuário incorporada em `48675b4`: `architecture-plan.md` **2.3**, estudo Lichii e plano de
  otimizações partem do comportamento exigido e de sua evidência, antes de escolher o mecanismo local.
  A implementação pode ser inteiramente diferente; uma solução semelhante é válida quando simples ou imposta
  pela plataforma, sem diferenças artificiais. Task/mesh exige semântica equivalente, não uma API host específica.

- **Segunda revisão (sobre `12bc06d`):** os documentos acima foram aprovados como registro e proposta
  (`history/reviewer-2026-11.md` 2). Ficam três correções de texto (A6 "já mostra"; comentário C1 no código; ressalva
  de A2 no `AGENTS.md` 7) e duas pendências do planejador (rotas no `AGENTS.md` 9; ratificar a tabela de gates).

### 12.2 Leitura para continuar

`AGENTS.md`; este handoff; `l4-policy-design.md` **5.16** para o parecer do diff e correções do harness,
**5.14** para o contrato. `t4-coherence-fix-plan.md` **11.7** é o aceite do diff T4.3.
`model-selection.md` para a sugestão de codador/esforço, a levar ao prompt; avaliar redução para o mais barato
capaz em tarefas simples e elevação para as críticas/complexas, sem transformar benchmark em garantia local.
`history/reviewer-2026-11.md` **11** registra o diff L4 e as sondagens, **9** seu desenho,
**10** o aceite do diff CI, **8** o diagnóstico;
**7** a reprodução do T4.3, **5** seu desenho; 1 para o renome, 4 e plano 10.9 para o aceite do T4.2.
Para kernel/Ocarina ou otimização nova, ler `implementation-plan-audit.md`, especialmente a tabela de critérios.
Para inspiração no Lichii, ler `ocarina-lichii-adaptation-study.md` (K1/K2, G1–G3, matriz de desempenho e sequência).
Aplicar `architecture-plan.md` 2.3 a cada adaptação: consumidor, requisito observável, evidência, solução local e
validação independente. Um patch externo não prova por si só necessidade do jogo, suficiência ou ganho local.

### 12.3 Decisões e pendências

- **L4 R1/R2 são bloqueios de validação, não de desenho ou mecanismo de produção.** As 35 mutações têm
  falhas normais, mas duas combinações abortam; o executor não pode considerar fatal como prova normativa.
  Corrigir e atualizar o relato. `logic_error` em erro do programa é aceito; não mascarar metadados inválidos
  com fallback. Windows de `gpu.cpp`, `core.cpp`, `back_thread_stats.cpp`, alvo tests e A/B não rodados aqui.
- L4: padrões preservados sob ambiente definido antes do processo; D1 altera o efeito dos aliases inválidos iniciados
  em `0`, D2 antecipa captura da junção ao primeiro acesso comum. Raw não é efetivo. Erro de entrada não
  substitui origem do modo selecionado. Sem presets/Settings/High/split/remoção do experimento nesta onda.
  Um par FE pode bastar para conclusão limitada, com equivalência e resolução; repetir por surpresa/ambiguidade.
  Mecanismo/consumidores exigem provas próprias, não apenas nomes/índices resolvidos. Detalhes em 5.14.
- Os quatro pontos e as três perguntas do T4.3 estão decididos em **11.5.11**: gate no worker, resíduo storage
  aberto, sem contador obrigatório de quebras de passada e uma rodada por braço só como triagem. Repetição
  alternada FE+Bananza recebida como concluída pelo planejador. H1-b fora; cópias reordenadas também marcadas.
- Exigir receitas de emissão usadas na produção, não só tabelas do detector; oráculos independentes e autotestes
  de dependências de execução/memória. A gravação Vulkan real continua com limite de leitura/build declarado.
- `Composite`/scheduler: ownership ainda aberto; H2a na mesma submissão permanece hipótese. Retirada a promessa
  do desenho de proteger qualquer intercalação. M1/M2 implementados e aprovados no diff, sob gravação serial
  válida; H1-b/T4.3b e storage de shader continuam fora do conserto. Nenhum efeito na GPU foi reproduzido aqui.
- H2c deve isolar M2 com conclusão/reset legítimos, upload novo elegível e nenhuma barreira intermediária
  que esconda a falta de begin. Alterar B para incluir TRANSFER não deve derrubar H2c já protegido por M2.
- B já existe: ampliar seu destino não adiciona chamada por cópia. A hipótese de M2 ser mais barata ainda
  precisa de medição. Caminho em ordem não equivale a passada efetivamente quebrada; transferências podem
  herdar espera de shaders e afetar trabalho posterior. Conferir também FPS/p99/1% low e workload.
- T4.3: pai = imediatamente anterior ao primeiro código do item, não `351b775`. M1/M2 em commits separados,
  nenhum intermediário como marco. Exigir MSVC com `YUZU_TESTS=ON`, alvo **`tests`**, filtro `[upload-reorder]`.
- Contagem vigente: **87 casos / nenhuma falha esperada**, confirmada independentemente; antes eram 65/5,
  a previsão 75/0 não era critério de aceite. `run.sh` aceita zero tags e preserva falha de listagem. Não
  remover as três do list-diag. Os cinco casos antigos não provam presença de M2: H2c o isola após reset
  legítimo. As mutações do ciclo do gate executam o modelo, não o scheduler Vulkan; ligação real lida.
  O aleatório tem esperados independentes do detector,
  confere os snapshots de leitura e exige uploads reais no ruído, mas seus leitores ainda só esperam zeros.
  Não anunciar cobertura aleatória de consumo de payload recém-publicado; o dirigido cobre leitura de 0xA1.
  A composição de faixas foi implementada por união, não reduzida a entrada não suportada.

### 12.4 Verificação desta entrega

**Diff L4 (`3166661`, `497b0d0`):** GCC 14.2.0/Catch2 3.8.1; seis execuções puras de 38 casos/304
asserções, quinze processos de 15 asserções e captura D2 de 16 passam. Mutador completo: controle 0/40,
35 compiladas, 1400 execuções; listas/182 combinações coincidem com o relato, mas 180 terminam normalmente
e duas em SIGSEGV após asserções (ignore-alias/permissive-merge, caso D1). Controle real sem CHECK/REQUIRE
também aceito pelo executor: prova de R2. Dez execuções list-diag: 135/132/3 em todas, sem sanitizer reports;
tentativa inicial sem Boost descartada, dependências locais preparadas e rodada completa posterior aprovada.
Oráculo congelado comparado por tokens com o pai; textos byte a byte na bateria. Sondagem de metadados:
inputs ruins retornam snapshot com problemas; default 9 em cópia lança antes de retornar. Sem alteração
de código na árvore, PowerShell, MSVC, jogo ou A/B; só docs, `git diff --check` passou. Histórico **11**.

**L4 e CI (`3431e35`, `fb3182f`):** leitura do desenho/conferência, tipos e resolvedores existentes,
consumidores, fronteiras, log/estatísticas e ferramentas. Decisões e requisitos de prova em 5.14; nenhum
registro/parser L4 implementado ou executado. CI: PyYAML confirma bootstrap antes de checkout/Trust, passos
restantes e Windows inalterados; `bash -n` passou. Sem execução de contêiner/pacman/CI, MSVC, jogo ou A/B.
Só documentação; `git diff --check` passou. Histórico **9/10** contém evidências e limites; registros abaixo
são de entregas anteriores.

**Aviso do CI (`f708534`):** API do GitHub consultada para execução, jobs, log Linux e artefatos. Causa
conferida contra `.github/workflows/build.yml`; sucesso Windows pertence a `cdbe9e5`. Sem workflow/código
alterado, disparo, repetição de job ou build local. Só documentação; `git diff --check` passou.

**Revisão do diff T4.3 (`179cc38`, `cbaefbc`):** seis execuções de `run.sh`, GCC 14.2.0/Catch2 3.8.1,
`-O2` e ASan+UBSan, sementes 1/11/12: 87 casos passam em cada, 6131/6231/6188 asserções por build; zero tags.
39 mutações executadas, todas compilam e derrubam casos; controle 0/87. Comparação automatizada dos nomes
de todas as falhas coincide exatamente com `history/coder-t43-mutants.md`. Três sondagens em cópia, sem
guardas da nova marca: controle 3 casos/30 asserções passam; sem M1, H1/H3 falham (2 casos/4 asserções);
sem begin, só H2c falha (1 caso/1 asserção). Não confundir bytes do executor serial com dependência válida.
Somente documentação commitada; `git diff --check` passou. Não compilados aqui `vk_scheduler.h/.cpp`,
`vk_buffer_cache.cpp`, `buffer_cache.h`, `back_thread_stats.cpp/.h`; `buffer_cache_base.h` intocado.
List-diag não repetido (seu harness não inclui o header mudado); rodada do codador é evidência recebida,
não cobertura nova de M1/M2. Sem jogo, MSVC ou A/B nesta revisão; marco pendente. Registros abaixo são
históricos, de entregas anteriores.

Seleção de modelos: registro da pesquisa já consultada em 2026-11-07 e da configuração informada pelo usuário,
checagem de consistência entre regra, template e sugestão do item. `git diff --check` passou. Só documentação;
sem novo benchmark, harness, build, chamada de implementação a outro modelo ou mudança de configuração.

T4.3: leitura do desenho, da conferência e dos caminhos reais de upload, gate/submissão, tick, clientes externos
e estatísticas; norma Vulkan consultada pelo snapshot fixado no plano. `git diff --check` passou. Nenhum código,
build, harness, mutante, jogo ou A/B executado nesta revisão de desenho. Só documentação mudou.

Revisão anterior do T4.2 corrigido: seis execuções do harness (GCC 14.2.0/Catch2 3.8.1), `-O2` e ASan+UBSan, sementes 1/11/12:
65 casos, 60 passam e 5 falham como esperado em cada execução. Tags isoladas: uma falha esperada cada.
Três contraexemplos originais repetidos em cópia do teste: **3 casos / 7 asserções passam**. Duas sondagens
extras de cadeia intermediária: **2 casos / 13 asserções passam**, incluindo retirada dos elos e ponta incorreta.
Quatro mutações novas compilam e derrubam 3/3/4/8 casos isolados; controle 0/65. As outras 17 mutações são
resultados do codador conferidos por leitura nesta rodada; list-diag não repetido (produção não mudou).
Resultados anteriores e reprodução mínima de `19a3237` no histórico 3. Não compilados os cinco arquivos de
produção nem o alvo integrado MSVC nesta nuvem. Execuções Windows e conclusão do marco recebidas depois por
documentação do planejador; não interpretar a verificação histórica como nova execução nesta sessão.

Renome: leitura independente, guarda lexical de 21 C++/headers e estrutural de oito `.ui`; dois projetos mínimos
de herança CMake, oito combinações de geração de opção GUI, dois modos do gerador SCM e expansão textual NSIS.
Resultados e limites em `history/reviewer-2026-11.md` 1. `git diff --check` passou. Sem build Windows ou execução
NSIS. Nenhum harness de coerência rodado; as exigências para implementar o T4.2 continuam em 10.5.13.

Auditoria de arquitetura: leitura dos caminhos citados em A1–A7 e comparação com os planos; consulta dos hunks de
arbitragem da referência externa identificada em A1. `git diff --check` passou. Nenhum jogo, build Windows ou
reprodução de travamento executado; não interpretar as hipóteses como defeitos medidos no Ocarina. Não houve port.

Pesquisa Lichii: histórico e patches selecionados por mecanismos, comparação estática e checagem documental.
Nenhum teste do fork ou jogo executado; números de desempenho/sintomas são relatos externos. A capacidade de
adaptação indicada não é aprovação dos diffs externos nem garantia de boot/renderização no Vibeden.

## 13. Delta R1/R2 da L4 — R1 aceito, R2 ainda bloqueado (2026-11-07)

Revisados `f52a8fa`, `6a8d405` e relato `5277de0`, na árvore `f997268`. Parecer, referências e
reprodução em `../l4-policy-design.md` **5.18**. Só testes/executor/docs mudam; produção segue aceita.

- R1: cardinalidade fatal antes de indexar; D1 nas cópias `ignore-alias`/`permissive-merge` termina
  por REQUIRE, sem fatal/exceção; status 42, duas/três expressões falhas respectivamente.
- R2: Catch2 oficial **v3.8.1** retorna 42 para falha normal, não a contagem. O classificador exige
  contagem em `mutants.py:124-125`; seus controles CHECK/REQUIRE são recusados. `mutants.sh` sai 2
  no segundo controle, antes de baseline/mutações; não há rodada válida das 35 nesta revisão.
- Controles sondados separadamente: 7/9 classificações corretas; as duas falsas asserções normais
  são recusadas. SIGSEGV sozinho/depois de CHECK, exceção, vazio, sem asserção e ferramenta ausente
  continuam recusados. Essa falha fecha a execução, mas bloqueia a ferramenta numa versão suportada.
- Harness normal: seis vezes 38 casos/304 asserções, 15 processos de 15 asserções e D2 com 16,
  tudo passou em GCC 14.2.0/Catch2 3.8.1; ASan+UBSan incluídos. Dependência ausente no primeiro
  comando e cmake ausente na preparação não contaram como rodada; ambos preparados localmente.

Sem alteração de produção, Windows, PowerShell, jogo ou A/B. Não repetir list-diag neste delta.
O marco mantém o teste MSVC e o par alternado de 5.17 pendentes. Corrigir protocolo/status, repetir
controles e 35 listas, registrar versão real e trazer para revisão do delta.

## 14. Retorno R2, C4388 e ação `tests` — revisão sobre `108a060` (2026-11-07)

Parecer completo em `../l4-policy-design.md` **5.19**. `7fc2d7f`/`9eba57a` e `dfa08ed` aceitos;
produção segue aceita. Perfis 5.10, A/B FE/Pokopia e MSVC 38/304 concluídos pelo usuário (5.17),
sem nova pendência de jogo para a correção de ferramenta.

`812bbe5` tem R3: ramo `Invoke-Tests` de falha só imprime mensagem (`vibeden.ps1:241-245`).
Reprodução com script completo em PowerShell 7.5.4 Linux e comandos controlados externos: teste
0 → wrapper 0; teste 42/2 → wrapper **0**; teste 0 e cenário 3 → wrapper **0**. Console/log
identificam a falha, mas o processo chamador recebe sucesso. Não é execução MSVC nem GPU.
Corrigir propagação após salvar log/restaurar ambiente, mantendo o menu. Não promover o pacote
atual até revisar esse retorno; não reabrir a produção da L4.

Execução independente: GCC 14.2.0/Catch2 oficial 3.8.1, protocolo fixed42, controles reais
10/10 e sintéticos passam; baseline 0/40; 35/35 mutações, 1400 casos, 182 derrubadas, todas
as listas ordenadas iguais ao histórico. Harness: 6 × 38/304, 15 processos de 15 e D2 de 16,
tudo passa, incluindo ASan+UBSan. PowerShell 5.1 só lido; novo jogo/MSVC/A/B não executados.

## 15. R3 aprovado; marco L4 onda 1 vencido (2026-11-07)

Revisado `2bd7419` sobre `dfbaec8`; parecer em `../l4-policy-design.md` 5.20. Em PowerShell 7.5.4
Linux, CLI original com comandos de controle: sucesso 0; teste falho (42), seleção vazia (2) e
cenário falho (3) saem 1, logs salvos. Funções originais em escopo vivo: ambiente limpo no filho e
restaurado no retorno/erro. Menu volta à segunda iteração depois do erro. Controle com script
anterior retorna 0 em teste falho, distinguindo a correção. Critério da sondagem de log corrigido
para aceitar logs de execuções anteriores; bateria repetida, sem alterar o script revisto.

5.1 só lido; sem novo MSVC/jogo/A/B ou harness da L4. Os critérios anteriores permanecem satisfeitos
(5.17–5.19). Marco vencido; usuário fará avanço do main e enxugará perfis, conforme instrução atual.

## 16. Lote 3, entregas separadas (2026-11-07, `d64760d`)

`a625ee8` (7.7): bloqueado por acesso ao vetor do pool no fencing em paralelo com Request/erase.
Detalhes/donos/caminhos em `gpu-contract-inventory.md` 7.7.3. A flag atômica só protege o log;
ref deferred não fixa elementos de vector. Destino de NotFound precisa ser explícito: o novo throw
sem catch termina o processo; não voltar a ler bytes inválidos nem fingir conclusão. Sem crash
real reproduzido; a ausência de sincronização foi conferida por leitura. Modelo da receita não
instancia o pool. Corrigir/testar propriedade antes de usar o build Windows como prova de aceite.

`6394ceb` (A2.1): aceito por leitura, pendente build/log/custo Windows, independente de 7.7.
`implementation-plan-audit.md` A2.3: checks/guard permanecem desligados, embora não conte/não
formate/não adicione stamps. A/B desligado precisa de CSV/profiler externo; BackStats desligado
não fornece µs/draw. Logs ligados devem conservar baldes/janelas, tolerando arredondamento.

Reexecução independente só FrameStats O2 (GCC 14.2.0/Catch2 oficial 3.8.1): 33 casos/327 asserções,
passa. Registro das suítes e mutações do codador conferido, sem repetir; helpers não compilam
os adaptadores Vulkan nem detectam a corrida do pool. Sem MSVC/jogo/medição; diff check limpo.
Nenhuma alteração de produção nesta revisão. Os dois itens têm critérios Windows próprios nos docs.

## 17. Desenho 7.7.4 aprovado com ajustes (2026-11-07, `dcbb939`)

Parecer em `gpu-contract-inventory.md` 7.7.5. Conferidos VMA v3.3.0 do CPM e especificação Vulkan:
EXTERNALLY_SYNCHRONIZED exige sincronização das chamadas VMA; descritor imutável + invalidação
Vulkan direta evita a dependência nova na thread de fencing e a busca no vector.

Ajustes: faixa com offset absoluto/alinhamento/limite de bloco e mapeamento (VmaAllocationInfo2),
caso dedicado e último átomo; lifetime de refs deferred/síncronas/blkcmp e shutdown; VkResult de
erro também falha fechado com diagnóstico preservado; teste do helper real, não ref reconstruída
num modelo independente, com sensibilidade que não dependa só de corrida probabilística TSan.
Sem padrão novo/dedicated por default; garantia de isolamento de átomos confirmada na VMA do CPM.

Sugestão de implementação e condição de escalar em 7.7.5. Nenhum código de produção, harness,
MSVC/jogo/A/B novo; revisão de desenho com leitura da fonte oficial e diff check. 7.7 permanece
bloqueado até implementação/revisão do retorno; A2.1 independente mantém seu aceite estático.

## 18. Diff do descritor 7.7 — rodada única sobre `7bd20a0` (2026-11-07)

Desenho fechado: 7.7.4 + ajustes 1–5 da 7.7.5. Parecer completo, com todos os bloqueantes,
em `gpu-contract-inventory.md` **7.7.7**; sem nova proposta de mecanismo, A2.1 ou modelo/esforço.

- **[B1] `37ef65a`:** hipótese geral de mesma thread dos síncronos/TickFrame derrubada pelo
  callback de Composite em `RegisterGuestAction`/IncrementGuest; callback roda no chamador do
  incremento, inclusive serviço/Host1x. FlushRegion enfileirado não prova isso para Composite.
  Lifetime exigido no ajuste 4 permanece sem garantia: pool coleta fora das travas dos caches,
  não deferred pode estar IsFree depois de Finish. Risco preexistente do mapped_span, não crash
  novo reproduzido; a cópia por valor não retém a memória. Gatilho já previsto em 7.7.4.
- **[B2] `33528b6`:** executor aceita resumo de caso falho com rc 42 por exceção inesperada.
  Fixture independente com baseline 2 passes e mutantes 1 pass + 1 throw fez o script original
  concluir sete kills e sair 0. Exigir falha normal e controles de causa/seleção/status.
- **[D1] `3d11fe6`:** relato/contagens conferidos, hipótese honestamente aberta. Atualizar a
  conclusão de lifetime com B1 quando resolvido; não aprovar a entrega só com a janela inalterada.
- **[D2]/[D3]:** demais pontos do descritor fiéis por leitura; Windows/build/log/A-B ficam em 7.7.7.

FrameStats independente: O2, TSan e ASan+UBSan, cada um **45 casos/4390 asserções**, saída 0.
Sete mutações reais: 1,5,2,3,5,2,2 casos derrubados por asserção; controle 0/12, saída 0. Sensibilidade
real confirmada nos logs, apesar da permissividade B2. GCC 14.2.0/Catch2 oficial 3.8.1 local.
Windows exclui três testes de morte POSIX: [invalidate] = 9 contra 12 Linux. Sem jogo/MSVC/A/B.
Diff check limpo. Voltar só os bloqueantes e o que o delta tocar, conforme AGENTS 2.

## 19. Delta B2 aprovado (2026-11-07, árvore `3165974`)

**[B2] Encerrado**, revisão exclusiva de `03a8162` e `d61c333`; inventário 7.7.10.
Classify extraído é idêntico por AST ao da L4. Reexecução independente GCC 14.2.0/Catch2 3.8.1,
protocolo fixed42: controles 10/10 em ambos os executores; L4 baseline 0/40, 35 mutações/1400
execuções/182 combinações, listas ordenadas idênticas ao histórico. Staging controle 0/12,
sete mutações com 1,5,2,3,5,2,2 casos falhos normais; XMLs conferidos sem exceção/fatal.

Cópia do runner apontando para fixture com um único caso que só lança runtime_error: filho sai
42 com XML Exception; runner sai **2**, sem conclusão válida. Nenhuma produção/caso/script sob
revisão alterado na sondagem. O relato do codador usa Catch2 3.4.0/count, diferença registrada.
Sem FrameStats/MSVC/jogo/A/B nesta rodada. B1 e o resto de 7.7 não revistos; restrições anteriores
permanecem, sem novos gates. Diff check limpo.

## 20. S10.1 e storage nativo 7.9.3 (2026-11-09, árvore `25a5642`)

Revisão única dos commits IPA `6b10273`, SGXT `2984bc2` e cache `4eb1959`, incluindo relato e
fechamento 7.9.2. Pareceres completos: `native-shader-gaps.md` **S10.1.1** e
`gpu-contract-inventory.md` **7.9.4**. Três [B] juntos: S10-B1 (escala XY perde centroid, inclusive
no marcador de shuffle), 7.9-C1 (descriptor perto de 4 GiB vira wanted_size=0 no cache), 7.9-C2
(bytes baixados exigidos pelo fechamento não são observados). SGXT aprovado por leitura.

GCC 14.2.0/C++20/O2: dez formas IPA sem sample_mode com instruções idênticas ao pai de `6b10273`;
dez centroid aceitas, incluindo XY. Sonda com helper/alinhamento reais: read `0xfffff000` e write
`0xffffffff` arredondam a `0x100000000` e estreitam a zero; controle 15,8 MiB não trunca.
Reprodução Python estrutural/aritmética de flags e fold; nenhum passe IR ou GPU executado.
Suspeita inicial de cancelamento de W rebaixada a [D] pela guarda no_contraction do FMUL e pela
recusa atual de IPA.MUL nativa. Equivalência do pedido limitado de continuidade aceita para bytes,
com [D] de falso positivo de recorte; leitura do limite por chamada aceita; métrica por dispatch
pode usar WorkOutcomes existente, mas não substitui downloads. Relatos de módulos/mutações/suítes
conferidos, não reexecutados. Sem pacotes, harness completo, mutantes/sanitizers, MSVC/Vulkan/GL,
jogo/A-B. Só docs alterados; gates Windows anteriores mantidos. Retorno apenas dos três [B] e
dos caminhos que os deltas tocarem.


## 21. S10.2/S10.3 e deltas S10-B1/7.9-C1/C2 (2026-11-09, árvore `114be4a`)

Parecer completo em `native-shader-gaps.md` **S10.4**, 16 commits de código até `0c3b65f`, relato
`6363d85`; cache `398ccca` em `gpu-contract-inventory.md` **7.9.7**. Três [B] juntos: S10-B2,
TEX não escalar usa a divisão de fontes 4+1 onde NAK dispõe coordenadas e metadados em 3+2;
S10-B3, H_AND aplica acumulador antes do horizontal e nega depois, com oráculo que repete a ordem;
S10-B1 continua por recusa indevida de Default na segunda SHFL da mesma leitura marcada.
**7.9-C1/C2 encerrados no delta**, sem [B] novo. Parada por escopo de ISBERD task/mesh e barreiras
aceita, sem liberar o no-op das referências nem provar impossibilidade de ampliar a prova no lowering.

Conferência independente contra Mesa NAK `06751eb48c6e9cd361721663f79886b4a5825a00`, Eglantine
`78743f3` e consumidores reais. GCC 14.2/C++20/O2 com lowering real: TEX capturado lê LOD R19 e offsets
R20, em lugar de R20/R21 da disposição não escalar; H_AND/AND/P1 aceita. Python booleana: 10/24
combinações H_AND divergem; trace estrutural: 0 -> 0xDEADBEEF -> exceção na segunda SHFL Default.
Helpers reais do cache: oito fits perto de 4 GiB e duas recusas antigas. Nenhum passe IR/GPU executado.
[D]: domínio de offsets gather (slots s8 contra extração s6), três anchors de compare HSETP2 ausentes
no runner final, escopo da contagem/limites Windows e do critério 2. O0.14 é pré-S10.2, não prova causa
da queda nem orçamento de 7.9. Sem repetir corpus/harnesses completos/mutantes/sanitizers, sem instalar
pacotes, sem MSVC/Vulkan/GL/jogo/A-B; relatos não são medições próprias. Só docs, diff check limpo.

## 22. Handoff do revisor até `dfd0c53`

Arquivado sem mudança em 2026-11-09 (enxugamento do handoff pelo planejador, `AGENTS.md` 10), sobre `dfd0c53`. Os títulos ganharam um nível.

## Handoff do revisor

Estado atual e ponteiros. O registro de cada revisão (evidências, sondagens, contagens) está em
`docs/history/reviewer-2026-11.md`; o handoff anterior, completo, na seção 12 dele.

### 0. Cabeçalho

- Papel: revisor. Última rodada sobre `4b927a0`: deltas S10-B1/B2/B3, S11 contra desenho e G1.1.
  Parecer `59de435`; código de produção não alterado.

### 1. Estado

- **Pedido atual concluído sobre 4b927a0, parecer 59de435: nenhum [B] novo.** S10-B1/B2/B3
  encerrados nos deltas 91e8ebc/1f9c7fe/c626385, parecer S10.6. S11 0456721 aprovado por leitura
  contra hmma-design.md, parecer S11.2: helper único com K por argumento aceito; medição integral
  c2f00/dda00 e custo/runtime Windows continuam pendentes, sem aceite medido do padrão.
  G1.1 bc26ca3 aprovado por leitura em game-notes.md G1.3; pool mapper/Update reais não executados.
- **Verificação atual:** só leitura independente de produção/adjacente/desenho/testes/receitas/relatos,
  diff check. Nenhum teste redundante repetido, nenhuma execução nova de IR/SPIR-V/GPU ou sanitizers.
  Seis SIGSEGV e seis hidden sem fixture não são verdes. [D]: anchor gather-half-order-swapped
  ausente no runner completo; Workgroup na interface SPIR-V 1.3 é defeito preexistente para pedido
  próprio do planejador. Gates de imagens/cache/custo S11.1 preservados. O1h e S6 reconferido
  permanecem fila separada, sem parecer novo nesta rodada.
- **Estado anterior S10.4 substituído por S10.6:** os três bloqueantes daquela rodada estão encerrados;
  as evidências/parecer original continuam no plano e no histórico, sem reabrir o lote inteiro.
- **7.9-C1/C2 encerrados no delta `398ccca`**, sem [B] novo; inventário **7.9.7**. Validação larga de
  criação/união antes de estreitar, rollback de Picked e padding conferidos; queued após filtro, copied
  após interseção viva e dispatches nativos registrados no mesmo relatório. Inferência NVN preservada.
  A/B, memória, imagem e riscos dos pools/T4 continuam; não reabrir todo o 7.9 por rotina.
- **Verificação da rodada anterior:** leitura dos 16 commits de código, relato S10.3 e adjacente; fontes Mesa NAK
  fixadas em `06751eb48c6e9cd361721663f79886b4a5825a00` e Eglantine `78743f3`. O2 do lowering real
  confirma TEX LOD R19/offset R20 em vez de R20/R21 e aceite H_AND/AND/P1. Python booleana: 10/24
  divergências H_AND; trace da condição mostra a recusa da segunda SHFL Default. Cache helpers O2:
  oito fits perto de 4 GiB e duas recusas antigas. Não executou passe IR/GPU; sem corpus/harness
  completo/mutantes/sanitizers/pacotes/MSVC/Vulkan/GL/jogo/A-B. Contagens recebidas são relatos.
- **[D] da rodada anterior:** gather passa slots de offsets de 8 bits ao extrator comum de 6, domínio efetivo
  ainda sem prova; três anchors antigos de compare HSETP2 não existem no runner final, que falha
  fechado, não conta kill. Parada por escopo de task/mesh e reconvergência aceita sem portar no-op;
  não prova que toda correção futura de barreira precise sair do lowering. 79/85 não prova valor.
  O0.14 rodou 3151150, pré-S10.2: não atribuir a queda ao lote sem evidência. Gates Windows mantidos.

- **Rodada anterior sobre `25a5642`. Três [B] juntos**, parecer `f6130ee`:
  `native-shader-gaps.md` **S10.1.1**: S10-B1, escala de resolução recria PositionX/Y sem centroid e
  o marcador de shuffle sobrescreve a localização. `gpu-contract-inventory.md` **7.9.4**: 7.9-C1,
  descriptor perto de 4 GiB arredonda para 4 GiB no cache e wanted_size u32 vira zero; 7.9-C2,
  bytes baixados exigidos em 7.9.2 não são observados pelos contadores de tamanho de binding.
  **SGXT `2984bc2` aprovado por leitura**, sem [B]. IPA e cache voltam apenas nesses deltas e no que tocarem.
- **Verificação daquela rodada:** GCC 14.2/O2: dez formas IPA Default com lowering idêntico ao pai de `6b10273`,
  dez centroid aceitas, incluindo XY; helper/alinhamento reais reproduzem wanted_size=0 em leitura e
  escrita perto de 4 GiB, controle de 15,8 MiB íntegro. Python estrutural/aritmético, sem executar passe
  IR. Diffs/relatos/consumidores conferidos; sem repetir corpus/harness completo/mutantes/sanitizers,
  módulos/glslang, sem pacotes/MSVC/Vulkan/GL/jogo/A-B. Execuções recebidas não viram execuções próprias.
- **[D] anteriores:** fold de W compara só atributo, mas FMUL no_contraction e recusa de IPA.MUL nativa
  impedem o contraexemplo comum atual (suspeita retirada como bloqueante); resguardar ampliação futura.
  Consulta limitada de continuidade preserva bytes, mas pode contar recorte falso na fronteira exata;
  leitura do limite do dispositivo por chamada aceita. Dispatches podem usar WorkOutcomes existente,
  não o contador de chunks do worker; downloads continuam faltando. Driver centroid, build dos templates,
  A/B/memória e riscos dos pools/T4 continuam nos gates anteriores. A falta de revisão S10.2 e de
  downloads era o estado daquela rodada, superado pelo parecer atual acima.

- **Rodada anterior sobre `f313866` (7.9 fechado depois em 7.9.2). Três [B] juntos:**
  `gpu-contract-inventory.md` **7.9.1** (7.9-B1: limite sobre tamanho final alinhado, sem overflow;
  7.9-B2: recuo escrito com teto arbitrário viola alcance R1) e
  `history/review-queue-2026-11-08.md` **7** (S7-B1: matcher ignora endereço, cardinalidade e reutiliza matches).
  A espera por fechamento de 7.9 foi superada por 7.9.2; o diff tem o parecer atual 7.9.4 acima.
  Retorno só dos deltas nos gatilhos de AGENTS 2. Causa da faixa confirmada pelo experimento do usuário em O0.13.10 permanece;
  isso não valida globalmente o tradutor. Nenhuma alteração de produção.
- **S9-B1 e O1g-B1 encerrados por leitura** (`b1a32f1`, `8a46981`, relato `8ff7d15` S9.2).
  Substitui o estado pendente desses dois bloqueantes abaixo. Parecer na fila 7; gates Windows O1g mantidos.
  S7.1/`615b5cc` exige ajuste da evidência da sonda, sem reabrir a causa independente do binding.
- Verificação: leitura de desenho/diffs/relatos e adjacente; reprodução superficial Python do matcher
  aceita permutação e store extra. Sem dumps/execução IR/harnesses/mutantes/sanitizers/pacotes/MSVC/Vulkan/
  jogo/A-B nesta rodada. Contagens anteriores são relatos; diff check limpo. Linha append-only no validation-log.


- **Revisão dos três lotes sobre `9d03166`: dois [B] juntos na fila 6.**
  **Lote 1 aprovado:** `ce076b7`/`d951724` (S5 B2), `f9c8d98`/`337eca9` (S3 B1),
  `120cd5f`/`0f074c7` (O1c B1) e `6f6c25b`/`e7d3710` (O1c B2). Esses quatro bloqueantes
  estão encerrados por leitura; integração Windows anterior permanece. Sem nova bateria desses itens.
- **S9 famílias 1/2 aprovadas por leitura; família 3 ajustar [B] S9-B1.** ALD multicomponente pode
  atravessar quartets remapeados separadamente: reserva R200, ALD R207:R208 com vértice R196 vira
  ALD R195:R196, perde R208 e corrompe R196. Sonda dirigida GCC 14.2/O2 confirmou aceitação/emissão
  e efeito das cópias, com controle R244:R245 correto; pai de `7c0f97d` recusa ambos. Não é execução
  IR/GPU. Teste entregue não cobre essa borda. Exigir valor/preservação ou recusa explícita das faixas
  sem suporte, incluindo 3/4 componentes e sensibilidade ao erro. Formas antes aceitas não tiveram
  mudança identificada; combine=3 está nos negativos, outras recusas/limites descritos na fila.
- **O1g pacote/backend aprovados por leitura, testes ajustar [B] O1g-B1.** Padrão gav1/threads=4,
  fallback só na abertura, frames/stamps próprios e reset após quiesce/join conferidos. Testes globais
  exigem dav1d e hardware mesmo nos builds preservados sem essas capacidades; configure externo só
  habilita h264/vp8/vp9. Vincular garantias do teste ao pacote/configuração prometida, sem mascarar
  ausência indevida no Takoroka por skip. Pacote AV1/GPU não demonstrado; fallback não mede GPU.
  Pendem MSVC/link, testes, IPC/timer/sink, vídeos e A/B definido em O1g.1; padrão não muda.
- **Verificação desta rodada:** leitura de diffs/relatos e adjacente; única sonda por suspeita declarada
  de perda de continuidade ALD, dois builds O2 (atual/pai), sem alterações de produção. Sem repetir
  harnesses completos/mutantes/sanitizers/diferencial/pacotes, sem MSVC/Vulkan/jogo/A-B. Evidências
  recebidas não são reexecuções. Fila 6 e linha append-only no validation-log; diff check limpo.
  Retorno somente S9-B1/O1g-B1 e o que os deltas tocarem. 7.5.11 continua fila própria.

- **K1/O1: diff aprovado por leitura, sem [B].** Parecer `ocarina-plan.md` **O1.4**, fechamento **O1.2**,
  relato **O1.3**; commits `a140e7d`/`029ca23`/`e99ae16`. Conferidos transporte s64 nos dois ABIs, low s32
  legado, leitura validada, espera/fila e faixa sem volta. **[D]** kernel fixture ainda não compilado/executado;
  timeout positivo sozinho não prova enfileiramento. Pendem build/tests.exe e gates de boot de O1.3.
  K1 continua hipótese forte da causa do boot, não confirmação da SVC nem de renderização correta.
- **A3/A4: B1/B2 de 13.18 encerrados; delta aprovado por leitura, sem [B] novo.** Parecer
  `gpu-produced-data-plan.md` **13.20**, relato **13.19**, commits `b1b304d`/`83b4aad`.
  Corpos reais Maxwell/Kepler agora exercitam macro/continuação/span mutável; terminal recusa Ready vencido
  sob o mutex sem mudar retenção GPU. **[D]** limites de hardware/JIT/native_context/LSan, época do ledger,
  alcance das métricas e custo desligado continuam. Pendem build MSVC/Vulkan, tests.exe, A/B FE cmd desligado
  contra `489357f` e Bananza opt-in para cobertura/interferência. Não libera o conserto geral da 4.2.
- **7.5.9: ajustar antes de implementar; dois [B] juntos em `gpu-contract-inventory.md` 7.5.10.**
  **B1:** amostra adiada pode sobrescrever Payload final posterior no mesmo endereço, que publica cedo e
  retorna antes de marcar reescrita no mapa. **B2:** SyncOperation apenas enfileira; sem outra fence/coalescência,
  fim de lista/idle não garantem Commit/Pop/publicação/retirada. Fechar ordem entre os caminhos e gatilho de
  progresso independente de comando futuro. 7.5.7 + 7.5.9 ainda não liberado; nenhum código 7.5 entregue.
  Redução serial, 256/8 e caminho CPU especial não reabertos. Identidade das amostras retidas é atendida
  condicionalmente a B1/B2; flag final CPU não prova aposentadoria global dos streamers.
- **Verificação desta entrega:** somente leitura dos diffs, relatos e arquitetura/código adjacente. No 7.5,
  suspeitas de mistura cedo/adiado e de enfileiramento sem gatilho motivaram seguir callbacks, invalidação,
  fim de lista/idle e fencing; contraexemplos deduzidos, não reproduzidos. Contagens relatadas conferidas,
  sem executar. Nenhum build/harness/sonda executável/mutante/sanitizer/MSVC/Vulkan/jogo/A/B/consulta externa.
  Diff check limpo; linha append-only no validation-log. Só docs mudados. Pareceres anteriores preservados
  nos planos; estado de fechamento anterior de K1/A3/A4/7.5 acima substituído pelos pareceres novos.

- **Deltas T1-B1/G3 aprovados, sem [B] novo:** `cae1b51`, `99cfb8e`, `b194d47`, relato `18849a3`.
  Parecer `test-suite-health.md` **T1.6**, `e574c9e`; fechamento **T1.4** (`21c1f7b`).
  **T1-B1 encerrado:** make/-MMD, remoção de restos e falha de compile propagada, runner constrói antes.
  **G3-B1/B2 encerrados:** descriptor local, mesmas transições, sem poda, teto de entradas com erro antes
  de criar/ler/liberar a requisição recusada; posse existente mantida. Os bloqueantes anteriores e o
  rascunho substituído permanecem em T1.3/T1.2, não são pendências atuais de código.
- **[D] de T1.6:** wrapper preliminar saía 1 em erro; correção posterior registrada como `02abcbc`
  no validation-log (não reavaliada nesta rodada, restrita a 7.5).
  Recusa de QMD encadeado não desfaz efeitos dos anteriores; teste/relato explicitam o escopo.
  32 MiB MSVC é estimativa, não limite de bytes comprovado; a sonda diferencial é só relatada.
  Ligação IR continua parcial; SIGSEGV/UDP seguem com os limites já registrados em T1.3.
- **Verificação:** O2 superficial do arquivo puro native_semaphore: **12 casos/8865 asserções**, sem
  avisos; quatro padrões únicos. Sonda isolada confirmou status 1 do wrapper quando o build retorna 2.
  Sem repetir IR completo, mutantes/sanitizers/diferencial; kepler_compute.cpp só lido.
  Na revisão T1.6 pendiam Windows/A/B; registros posteriores no validation-log apontam T1.8/T1.9:
  A/B FE alternado contra **21c1f7b**, 0 history limit; suíte 772 casos/769 passam/3 shouldfail,
  marco avançado pelo planejador. Esses logs/resultados não foram reanalisados nesta tarefa. UDP
  continua pendência separada. Parecer T1.6 preservado; não reabrir T1/G3 na investigação 7.5.

- **S1 [B1] encerrado:** `29f34a6` aprovado no delta, S1.4 conferido; parecer S1.5 (`dc97953`).
  Só S32 INC/DEC volta a ser rejeitado; U32 e F32 inalterados. Padrões accept-any-type/f32-any-operation
  mantêm o efeito; mutante novo cobre a restrição S32. O2 superficial [red-type]: 3 casos/61 asserções,
  passa. Mutantes/sanitizers não repetidos sem suspeita; relato 0/3 e seis kills conferido por leitura.
  Sem MSVC/jogo/A/B naquela revisão. Windows posterior registrado pelo planejador na subseção
  “S1.5 Validação no Windows” (9ca9341: MSVC 3/61, FE 200 s sem rejeição, limites visuais/shader
  declarados); zip não reanalisado nesta rodada. Suíte completa agora é T1; S2 legado permanece separado.
  Registro append-only em history/validation-log.md.

- **7.8 diagnóstico aprovado por leitura, sem [B]** (`16681b8`, `54dc270`, `ebbc726`): inventário 7.8.4,
  registro append-only em `history/validation-log.md`. Captura das fences por valor/span e log no ~Impl
  conferidos; encerramento normal une GPU e fecha serviços antes do reset. Windows 7.8.3 já registra build
  e zeros nas cenas, mas não exercitou warning/resumo de divergência; zip não reanalisado nesta revisão.
  **[D]** tokens/caminho não provam corrida: troca do split/handoff podem dar falso positivo.
  **[D]** RecordOwner também ocorre por draw: corrigir “fora do caminho de draw” e observar custo na próxima
  medição conjunta, sem rodada exclusiva nova. **[D]** runner staging preservado na extração para header_mutants:
  tabela/exercise conferidos por AST, classificador intacto. Não repetidos harnesses por ausência de suspeita
  concreta, conforme Quando testar; relato 51/4429 e mutações conferido por leitura. Sem sondagem executável.
  Docs posteriores aa9b2ad/501be05 preservados naquela revisão; S1 tem parecer posterior acima.

- **Diff 544c4fd..3d11fe6 revisto em rodada única:** inventário **7.7.7**, histórico 18.
  **B1 retirado como bloqueante** na contestação (7.7.9, `5fcd9bc`): `37ef65a` aceito quanto a B1,
  com lifetime síncrono condicionado ao ownership serial quando Composite roda na thread da GPU.
  Não achei janela TickFrame entre Finish e última leitura nessa condição. Os callbacks fora dela
  continuam [D] no item “Dono do Composite”, diagnóstico primeiro, conforme 7.7.8; risco preexistente,
  sem ampliação pelo descritor. Não é garantia global nem conserto do dono; B1 original preservado como retirado.
  **[B2] Encerrado** no delta `03a8162`/`d61c333` (7.7.10, `197f981`): classificador comum idêntico
  por AST ao da L4; throw puro recusado com saída 2. Controles 10/10; L4 baseline 0/40, 35/35 mutações,
  182 combinações e listas ordenadas idênticas ao histórico; staging controle 0/12, sete mutações por
  asserção (1,5,2,3,5,2,2 casos). GCC 14.2.0/Catch2 3.8.1 fixed42. Sem revisão do resto de 7.7 ou B1.
  **[D1] `3d11fe6`:** relato/contagens conferidos; restrição de lifetime resolvida documentalmente em 7.7.9. Demais pontos do descritor fiéis por leitura; sem reabrir mecanismo fora de AGENTS 2.
- **Execução independente:** FrameStats O2/TSan/ASan+UBSan, **45/4390** em cada; mutantes reais
  sete derrubados por asserção (1,5,2,3,5,2,2 casos), controle 0/12. Windows gates em 7.7.7 [D3]:
  build, linhas FE/Pokopia e A/B contra a625ee8^; [invalidate] Windows 9 casos (12 Linux, 3 mortes POSIX).
  Sem MSVC/jogo/A/B na nuvem. A2.1 mantém o aceite estático separado e não foi reaberta.
- **Rumo após L4 e ideias de CPU:** revisão de `architecture-plan.md` 5.2 concluída em `637f0d8`. Direção aceita
  com ajustes, sem liberar implementação da reescrita: A3/A4 juntos num consumidor real; pacote de draw na mesma
  thread antes de concorrência; A5 e servidor completo A6 opcionais. Evidências, critérios e ordem em 5.2.1–5.2.2.
  Só docs, código conferido por leitura, `git diff --check` limpo; sem harness, jogo, MSVC ou medição nova.
- **L4 onda 1:** produção, R1/R2 e C4388 aceitos (5.16/5.19). `7fc2d7f` calibra o protocolo corretamente;
  reproduzidos 10/10 controles, baseline 0/40, 35/35 mutações/182 derrubadas com listas idênticas, e harness
  6 × 38/304 + 15 processos + D2. Windows: perfis, A/B e MSVC concluídos pelo usuário (5.17).
- **R3 aprovado; marco L4 onda 1 vencido** (`l4-policy-design.md` 5.20; histórico 15). `2bd7419`:
  sucesso CLI 0; teste falho (42), seleção vazia (2) e cenário falho (3) saem 1. Log salvo,
  ambiente restaurado e menu chega à segunda iteração após falha, verificados em PowerShell 7.5.4 Linux
  com comandos de controle. 5.1 só lido; nenhum jogo/A/B repetido. Controle com script anterior falha
  na exigência de status 1. Usuário fará avanço do `main` e redução dos perfis; esta revisão só publica docs.
- **Desenho da L4** aprovado com ajustes (`fb3182f`, contrato em 5.14).
- **CI Linux:** `ce2bac0` aprovado no diff (histórico 10); falta ler a execução real (`12c3db1` acrescentou o xvfb).
- **Pareceres vigentes de itens fechados:** T4.3 `t4-coherence-fix-plan.md` 11.7 (desenho 11.5.11); T4.2 10.7 e 10.9
  (desenho 10.5.13); renome no histórico 1 (aceite: instalação nova e modo portátil; C1 não bloqueia).
- **Documentos do revisor em vigor:** `implementation-plan-audit.md` (A1–A7 e a tabela de critérios),
  `ocarina-lichii-adaptation-study.md`, `model-selection.md`.

### 2. Leitura para continuar

Pedido atual encerrado: native-shader-gaps.md **S10.5/S10.6 e S11.1/S11.2**, hmma-design.md,
history/coder-s11-deltas-validation.md e game-notes.md **G1.2/G1.3**.
Para o delta, ler esses pareceres e apenas os caminhos tocados pela correção. S7-B1 é fila anterior,
`history/review-queue-2026-11-08.md` **7**, não foi reavaliado nesta rodada.


`AGENTS.md`; este handoff; `ocarina-plan.md` **O1.4/O1.3/O1.2** para os gates do K1;
`gpu-produced-data-plan.md` **13.20/13.19**, deixas de **13.18** e fechamento **13.13/13.15** para A3/A4;
`gpu-contract-inventory.md` **7.5.10**, proposta **7.5.9**, lacuna **7.5.8** e fechamento **7.5.7** para o delta.
O mecanismo 7.5.3 itens 1–6/7.5.5 só precisa ser relido se a correção tocar nele.
`history/validation-log.md` registra execuções e omissões. Demais itens: usar só os ponteiros do estado acima
quando voltarem a ser tarefa; não reler/reabrir os marcos encerrados por hábito.

### 3. Próximo passo

Pedido atual encerrado: consolidar os gates Windows já definidos, sem repetir a revisão dos três
[B] encerrados. Planejador decidir pedido próprio para a interface Workgroup em SPIR-V 1.3 e
reparo do anchor gather; registrar como pendentes as medidas integrais de shaders e o A/B S11.
O1h e S6 reconferido aguardam revisão própria, não receberam aceite automático por este lote.

Fila anterior S7-B1: ajustar o grau da evidência e comparar endereço/valor/cardinalidade, com sensibilidade a
destino permutado/store omitido ou duplicado. S9/O1g têm bloqueantes anteriores encerrados; não repetir
essas revisões completas. Gates O1g/S9 mantidos, inclusive gav1 até o A/B.


Fila anterior, independente desses lotes:

Planejador: conferir os dois [B] de 7.5.10 e fechar o delta de ordem/publicação e progresso; devolver só esse
delta e o que tocar ao revisor antes de implementar. Não executar 7.5 pelo fechamento incompleto nem declarar
o contador corrigido. Código K1 e delta B1/B2 A3/A4 já têm aceite estático.
Windows: consolidar build/testes e gates descritos em O1.3/O1.4 e 13.18/13.20; A/B FE cmd desligado contra
489357f e Bananza opt-in medem coisas distintas. Não reexecutar teste profundo por rotina. Não liberar a 4.2
nem tratar boot do Ocarina como já demonstrado. Retorno A3/A4 só por delta novo ou evidência dos gates.

### 4. Decisões que valem para as próximas revisões

- Desde 2026-11-08 (`AGENTS.md` 2): desenho de contrato em rodada única, achados rotulados [B]/[D], todos os
  bloqueantes juntos; volta só o delta nos gatilhos; sem recomendação de modelo/esforço (`model-selection.md` retirado).

- R1/R2/R3 encerrados; marco L4 onda 1 vencido (5.20). Validações Windows concluídas em 5.17 e
  mantidas; limites de coerência e orçamento medido continuam declarados.
- `Composite`/scheduler: ownership aberto; H2a na mesma submissão continua hipótese. Qualquer mudança no dono do
  scheduler passa por esse item antes.
- Exigir receitas de emissão usadas na produção, oráculos independentes e autotestes das dependências; a gravação
  Vulkan real continua com limite de leitura e build declarado.
- Uma rodada por braço é triagem; aceite pede repetição alternada quando o resultado decide algo.
- O legado é referência diferencial, não prova de correção; capturas que mudam sincronização têm classe de contrato.
- `OnCPUWrite` também muda rastreio; bitmap não retira sozinho seu lock. Os 80% antigos de macro no ring incluem
  draws; não estimar ganho de HLE por esse total. Premissas retiradas registradas em `architecture-plan.md` 5.2.2.

## Parecer do lote mecânico sobre `8afad4f` (revisor, 2026-11-09; movido de `env-switches.md` em 2026-11-09)

**b7453ec, eb1ebc0 e 964c661 aprovados por leitura, sem [B].** Os casts do gather
estreitam valores de máscara/contagem limitados a quatro, sem mudar a seleção.
Em memory.cpp, substituir pages=1 no pai elimina exatamente o ramo pages>1 removido:
last_address, chamada OnCPUWrite, retorno sem coleta e marcação mantêm a ordem.
Com BackStats ligado, ForgetBefore/Remembers/Remember conservam o anel de 16 e o
contador would_hit; desligado, o anel não roda. A chave continua observada como sem
efeito; só o contador exclusivo do experimento saiu. Remoção de skip-hash acompanha
call site, parser, include, CMake e caso exclusivamente seu; o caminho sem a chave
continua. Parecer de O1h.2 é da remoção, não aprovação retroativa do diagnóstico antigo.

Relatos de policy-harness e aproximação MSVC conferidos no validation-log, não
repetidos. **[D]** memory.cpp não compilado nesta revisão nem pelo relato na nuvem;
Windows e a linha de estatísticas permanecem como validação. Só leitura/diff check,
sem harness/mutantes/sanitizers/jogo/A-B novos.
