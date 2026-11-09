# Handoff do planejador (contratos de memória e sincronização da GPU)

Formato: `docs/handoff-template.md`. Leia primeiro o `AGENTS.md`. O texto antigo, completo, está no **Anexo A**; as
seções abaixo são o estado atual e apontam para ele.

## 0. Cabeçalho

- **Papel:** planejador.
- **Escrito em:** 2026-11-06, sobre o branch `dev` de `xDarkWindx/Vibeden`; o commit deste handoff é o último do `dev`.
- **Para quem:** a próxima conversa do planejador.

## 1. Estado em três linhas

- **Agora (2026-11-06, fim da conversa):** o usuário vai rodar o A/B do O1 contra o pai. Ele viu, por alto, uma
  **regressão grande** numa build local das ~8:40 da manhã, que não sabe identificar (a versão no log era velha). Ver 4.1.
- **Renome (5.1):** o usuário mandou **parar** o assunto ("esquece esse negócio de nomes"). O codador já tinha posto no
  `dev`, **sem revisão**: `c8d8870` (exe/ícone, conferido pelo planejador), `df863f6` (reverte docs históricos),
  `bd493ca`, `8e2d6f7` (textos "Eden"→"Vibeden" em 32 arquivos, inclusive linhas de log como `Vibeden Version:`),
  `94a4773` (`_WIN32_WINNT` antes do Boost: **muda a compilação do Boost**), `adb469e` (`REPO_NAME`), `c484ddd`
  (subsistema GUI). Nenhum foi ao revisor. Não usar o `dev` atual como braço de medição.
- **Próximo passo:** identificar a build das 8:40 (4.1), rodar o A/B nos braços fixos de 4.1 e analisar os logs.

## 2. Leia antes de agir

1. `AGENTS.md`, inteiro.
2. Este arquivo, seções 1 a 10.
3. Anexo A, seções 7.2 (regras contra erros), 7.3 (revisão geral e ordem) e 7.4 (releitura de macro).
4. `docs/architecture-plan.md`, seções 4.1 (roteiro do agente) e 5.1 (rumo e L4).
5. Só o que o próximo passo pedir: `docs/t4-coherence-fix-plan.md` 8 (revisões do T4) e `docs/list-diag-design.md` 8.x
   (medições).

## 3. Feito recentemente

| Commit | O quê | Verificado como |
| --- | --- | --- |
| `9cd24b6` | O1: grão de 4 B por duas instanciações, laço do `Gather` pela largura da máscara | 97 casos (94 passam, 3 `[!shouldfail]`) nos 3 builds e 2 grãos; mutantes 6 e 2; a condição antiga derruba 2 casos |
| `e58b9ff` | contador do `guard` do gerenciador, cumulativo, só com as estatísticas | 101 casos (98 passam, 3 `[!shouldfail]`); mutantes 7 e 2; **aprovado pelo revisor**. Ressalvas: sem as estatísticas ainda há o teste de `count_guard` e o layout maior ("sem atualização do contador", não "sem custo"); o leitor do relatório depende de o `Report()` ser serializado |
| `ad7cee4` | identidade `held_write_grain` e erro para `EDEN_DIRTY_GRAIN` inválido | idem; **aprovado**. O valor inválido dá `LOG_ERROR` e mantém `legacy-64`, sem parar a partida; uma rodada com esse erro não vale como braço experimental. A L4 decide a rejeição de forma uniforme |
| `8ff08f3` | desenho da confiabilidade do diagnóstico (`list-diag-design.md` 12): sessão com número de série e `Impl` aposentado, resolvedor de configuração de três estados (erro desliga tudo), fluxo do `blkcmp` extraído para teste, testes do trabalho eliminado do T4.0, `--order rand` | o planejador conferiu o ciclo (`core.cpp:308-310`, `:317`, `:381`, `:388`, `:432-463`; `gpu_thread.cpp:185-190`); detalhe: `cpu_manager.Initialize()` está em `:388`, não em `:352`. **Com o revisor** |
| `a24af76` | `tools/windows/vibeden.ps1`: build, deploy (como `vibeden.exe`, sem tocar no `user`), execução por perfil e logs com `.info` | só lido; sem PowerShell na nuvem, a primeira execução no Windows é o teste |
| `52fcd03` | merge do `main` no `dev`: o README que o usuário escreveu | README do `dev` igual ao do `main` |
| `17cf9d2` | docs de desempenho recuperados dos branches `perf/*` | conteúdo comparado com os branches de origem |
| `2b988f9` | trabalho passa ao Vibeden `dev`; revisão geral registrada | — |
| `91ec0c4` | limpeza: arquivos do Eden que o Vibeden não usa; README do Vibeden | nenhuma referência no build ou nas ferramentas |
| `7c60cbf`, `43be44f` | `AGENTS.md`, `CLAUDE.md`, modelo de handoff; políticas do Eden removidas | — |

## 4. Em curso

- **Revisor:** o prompt "Revisão do diff (repositório xDarkWindx/Vibeden, branch dev...)" sobre `e58b9ff` e `ad7cee4`.
  Se aprovar, vem o A/B de três braços: o pai `da4273c` (numa pasta à parte, `git worktree`), `legacy-64` e
  `experimental-4`. No mesmo build, uma rodada com `blkcmp` a 4 B, para ver se as diferenças da carga somem.
- **Codador:** o prompt da "confiabilidade do diagnóstico", só desenho, numa seção nova de `docs/list-diag-design.md`:
  - estado por sessão;
  - configuração inválida visível, com `ERANGE`;
  - testes independentes da ordem;
  - o caminho real do staging no `blkcmp`;
  - um teste do trabalho que o T4.0 eliminou.
  Os dois prompts foram escritos na conversa de 2026-11-06. Se não estiverem à mão, reescreva-os a partir do Anexo A
  7.3.

- **Usuário:** primeira execução do `vibeden.ps1` em casa (relatar erros); mandar a imagem do logo do Vibeden no chat
  (o download do anexo do GitHub dá 403 na sessão).
- **Nome do exe e ícone:** o `vibeden.ps1` já renomeia no deploy. A mudança no build (prompt do codador escrito em
  2026-11-06): `OUTPUT_NAME` `eden`→`vibeden` e `eden-cli`→`vibeden-cli` (`src/yuzu/CMakeLists.txt:242`,
  `src/CMakeLists.txt:281`), o `windeployqt` do POST_BUILD (`src/yuzu/CMakeLists.txt:436`), o pacote do CI e os textos
  de `dist/`; ícone novo `dist/vibeden.ico` nos `.rc`, no `.qrc` e no `main.ui`. **Não** mudar `EDEN_DIR`
  (`fs_paths.h:11`) nem `setOrganizationName`/`setApplicationName` (`main.cpp:111-112`): mudam onde ficam config e dados.

## 4.1 A/B do O1 e a build das 8:40 (2026-11-06)

**Braços (verificado por `git diff --stat`):**
- **Pai:** `da4273c`, em `E:\GitRepos\Vibeden-pai` (`vibeden.ps1 build -Tree Pai`, depois `deploy -Tree Pai`; o pai tem
  `tools/windows/load-msvc-env.ps1`).
- **Novo:** `fc982db`, cujo código é o de `ad7cee4` mais só o nome do exe e o ícone (`ad7cee4..fc982db` em `src/` e no
  CMake: 7 arquivos, só `OUTPUT_NAME`, `.rc`, `.qrc`, `windeployqt`). **Não** o `dev` atual (4 commits sem revisão, um
  muda a compilação do Boost). Em `E:\GitRepos\Vibeden`: `git checkout fc982db`, depois `vibeden.ps1 build` e
  `deploy`. **Não usar `all`**: ele faz o fast-forward para o `dev`.
- **Tipo de build: `Release` nos dois braços.** O exemplo do script vinha com `RelWithDebInfo` (copiado do CI do
  fefw, `build.yml:146`), que fica fora das opções do projeto (`src/CMakeLists.txt:139-148`, só para Release) e usa os
  padrões do CMake (`/Ob1`, link incremental): o usuário viu um exe ~30 MB maior. Corrigido em `vibeden.local.example.psd1`.
  O usuário tem de mudar também o seu `vibeden.local.psd1` e rodar `build -Fresh`. Em aberto: o tipo de build das
  medições antigas e do CI do Vibeden (`build.yml:146`, que ainda gera `RelWithDebInfo`).
- Perfis: `base` no pai; `base`, `grain4` e `blkcmp4` no novo. Reiniciar o emulador entre rodadas.

**Rodada 1 do A/B (2026-11-06, usuário, uma rodada por braço, FE no ponto de sempre, `Release` + `Embedded` nos dois
braços, conferido pelo `.info` e pelo log):**
- O braço novo foi o `771cec6` (o `dev` de então), **não** o `fc982db`: inclui os commits de nome sem revisão,
  `94a4773` (Boost) entre eles.
- Draws/s, alinhando pelo início da cena (primeiro relatório acima de 40 mil; média dos 5 seguintes):

  | Braço | draws/s | contra o pai |
  | --- | --- | --- |
  | pai `da4273c`, `base` | 76.675 | — |
  | novo, `base` (`legacy-64`) | 77.361 | +0,9% |
  | novo, `grain4` (`experimental-4`) | 72.051 | −6,0% (−6,9% contra o novo `base`) |

- No `grain4`, o `guard` sobe de ~12,2% para ~15,6% das peças seguradas, e o "list start (held guest writes)" do anel
  sobe de 1,56% para 2,08% do tempo. Isso só explica ~0,5 pp. A thread de trás está ~82% ocupada nos três braços, com a
  mesma divisão entre os spans; com menos draws, o custo por draw sobe por igual em todos os spans. **Hipótese:** o
  custo está fora dos spans (no lado da escrita, ou é ruído da máquina). Não verificado.
- O ruído conhecido de rodadas iguais é ~1%; −6,9% passa do orçamento de 5% por item. **É preciso confirmar** com
  rodadas repetidas e alternadas antes de decidir o destino do O1. `blkcmp4` ainda não rodou.
- **Limite do método (o usuário notou):** a média de draws/s alinhada pela cena não vê o carregamento nem o FPS mínimo.
  Na primeira rodada (`Main base`), o usuário sentiu os NPCs aparecerem mais tarde e um FPS mínimo de ~17. Medido no
  log, contando os `queued for display` por segundo:
  - entre o save carregado e a entrada no mapa, o `Main base` levou ~30 s, contra ~10 s nos outros dois. No log, a segunda
    rajada de `LowerNativeCode`/`HW.Memory` vem em ~60 s, contra ~30 s, e o `OpenSaveDataFileSystem` aparece 12 vezes,
    contra 7;
  - na cena, os três ficam entre 18 e 22 imagens/s, com mínimo de 18 (`Main base`), 17 (`grain4`) e 18 (pai).
  Causa do atraso **não verificada**. Hipóteses: a primeira execução depois do build, com os arquivos do jogo fora do
  cache de disco do Windows, ou um caminho diferente no menu. As rodadas alternadas dizem se o atraso acompanha a
  configuração ou a primeira execução. A partir daqui, a análise também reporta o tempo até a cena e as imagens/s
  (mínimo e média) da janela.
- Nenhum braço novo mostrou a regressão grande das 8:40: as builds `Release` de hoje empatam com o pai.

**Rodada 2 do A/B (2026-11-07, usuário; build `90e7a60` = código `534c146`, `Release` + `Embedded`; alternadas
base, grain4, base, grain4, e um pai; conferido pelo `.info` e pelo log). Draws/s alinhados como na rodada 1. FPS e
lows tirados do CSV, na mesma janela de tempo (~20 s, ~410 quadros: o 0.1% low é o pior quadro, k=1):**

| Rodada | draws/s | FPS | frametime médio | p99 | 1% low (k=5) |
| --- | --- | --- | --- | --- | --- |
| novo `base` 1 | 76.500 | 20,54 | 48,7 ms | 57,4 ms | 12,3 |
| novo `grain4` 1 | 75.878 | 20,25 | 49,4 ms | 65,4 ms | 13,4 |
| novo `base` 2 | 76.427 | 20,38 | 49,1 ms | 56,2 ms | 13,9 |
| novo `grain4` 2 | 76.629 | 20,75 | 48,2 ms | 57,3 ms | 13,8 |
| pai `base` | 76.165 | ~20,63 (contagem do log) | — | — | — |

- `grain4` contra `base`: 76.254 contra 76.464, **−0,3%**, dentro do ruído. **Retirado:** o −6,9% da rodada 1 não se
  repetiu; foi variação daquela rodada. O destino do O1 volta ao revisor. Falta o `blkcmp4`.
- Novo contra o pai: +0,4%. Não foi demonstrada regressão líquida, inclusive com o FrameStats ligado no novo.
- **FrameStats validado no Windows:** `csv=OK` nas quatro rodadas, `"wbx"` funcionou, 0 descartados e 0 carimbos
  regressivos. O FPS do CSV bate com a contagem de `queued for display` do log com diferença de até 0,01 FPS
  (20,54/20,53; 20,25/20,25; 20,38/20,38; 20,75/20,74).
- **Defeito menor:** o título sai `semtitulo`, porque o `GetGameName` falha no `NotifyShutdown`. A causa é hipótese:
  o loader do FE pode não implementar o `ReadTitle`, ou a ordem de encerramento. O id `04007EF01F8AE000` identifica o
  jogo. O caminho no log mistura `\` e `/`.
- Tempo até a cena (primeiro relatório acima de 40 mil): 34 a 38 s em todas as rodadas; o atraso de 30 s da rodada 1
  não se repetiu.

**Rodada `blkcmp4` (2026-11-07, usuário; build `90e7a60`; `EDEN_DIRTY_GRAIN=4`, `pop,blk,blkcmp`; FE; fechada pelo
menu, com o resumo no log):**
- `blkcmp`: **0 elegíveis**. Nenhuma faixa afirmada tinha `at_risk>0` (`blk_affirmed=11514`), então nada foi sorteado
  nem comparado.
- Referência a 64 B (`list-diag-design.md` 8.7, rodada 5c): 203 comparadas, 6 diferentes.
- Leitura: a 4 B, o upload segurado cobre só as palavras que a CPU escreveu e não leva bytes da GPU junto, que é o que o
  O1 promete.
- **Limites (medido):** o resultado vale só para as páginas amostradas (1/8) e cobertas.
  - `notice_overflow=1172579`, `blk_incomplete=4160` (`open=560`, `floor=3600`), `notice_ambiguous=857`;
  - o G residual (menor que 4 B ou desalinhado) não aparece como elegível, mas a cobertura não prova a ausência dele.
- As identidades de conservação fecharam (resíduo 0).
- O FPS da rodada não conta: é instrumentada, e o `Finish` do `blkcmp` perturba.
- **Decisão do O1:** volta ao revisor com o custo de −0,3% (rodada 2) e este resultado. A regra "não mudar padrão sem
  A/B" pede também o A/B do Bananza (`base`, `grain4`, `blkcmp4`) antes de qualquer mudança de padrão.

**Bananza (2026-11-07, usuário; build `90e7a60`; caverna; uma rodada por braço):**
- As janelas depois do início da cena foram curtas (2 a 3 relatórios, 8 a 12 s): o método de 5 relatórios não cabe.

  | Rodada | draws/s depois do início | FPS (CSV, mesma janela) | p99 | 1% low |
  | --- | --- | --- | --- | --- |
  | `base` | 186.223, 162.471 (média 174.347) | 33,8 | 33,8 ms | 28,7 |
  | `grain4` | 158.640, 185.175, 178.257 (média 174.024) | 30,8 | 50,2 ms | 17,7 |
  | `blkcmp4` (instrumentada) | 173.872, 166.219 | 31,1 | 50,1 ms | 19,9 |

- Draws/s empatam (−0,2%). O FPS e o p99 ficaram piores nos dois braços a 4 B, mas com uma rodada só, janelas curtas e
  de durações diferentes, numa cena que varia. Isso é **hipótese a confirmar**, não regressão medida. Pedido:
  rodadas alternadas mais longas, ~40 s parado na caverna depois de entrar.
- **Rodadas longas alternadas (mesmo dia; `base`, `grain4`, `base`, `grain4`).** Depois do início da cena couberam 3 a 4
  relatórios, 12 a 16 s.

  | Rodada | draws/s | FPS | p99 | 1% low | > 2x mediana |
  | --- | --- | --- | --- | --- | --- |
  | `base` 1 | 212.175 | 36,8 | 33,7 ms | 29,6 | 0 |
  | `grain4` 1 | 221.772 | 37,5 | 33,6 ms | 29,7 | 0 |
  | `base` 2 | 202.513 | 35,1 | 33,6 ms | 29,6 | 0 |
  | `grain4` 2 | 189.523 | 32,3 | 33,8 ms | 29,5 | 0 |

  - Médias: draws/s 207.344 (`base`) contra 205.648 (`grain4`), **−0,8%**; FPS 35,9 contra 34,9.
  - A variação entre rodadas do mesmo braço vai de 4,7% (`base`) a 15,7% (`grain4`), maior que a diferença entre os
    braços. Nesta cena, o método não resolve 5%.
  - **Retirado:** o p99 de 50 ms e o 1% low de 17,7 das rodadas curtas não se repetiram. Agora p99 e 1% low são iguais
    nos dois braços, sem nenhum intervalo acima de 2x a mediana.
  - Conclusão: não foi demonstrada regressão do O1 no Bananza, na resolução que esta cena permite.
- `blkcmp4`: **0 elegíveis** de 2198 faixas afirmadas. A 64 B, na rodada 4, eram 65 comparadas e 4 diferentes. Limites:
  `notice_overflow=1670922`, `blk_incomplete=944`.
- O título sai certo no Bananza (`update 3.0.0`, o nome do NACP da atualização) e `semtitulo` no FE.
- **Observação do usuário (sem investigação):** com `gpu_accuracy: High`, o split desliga (`busy n/a (split off)`),
  dá 146 mil draws/s e 23,4 FPS. Segundo o usuário, o chão sai certo, mas o jogo às vezes congela e aparecem
  triângulos pretos flutuando. O CSV mostra travadas de 1294, 427, 383 e 367 ms. Fica registrado como entrada para o
  roteiro de defeito visual (`architecture-plan.md` 4.1). Não é item em curso.

**Critérios do escritor e da invalidação (dos mesmos logs, janela alinhada; previstos em `t4-coherence-fix-plan.md` 3,
`:105` e `:172`):**

| Jogo, braço | trocas de transformação (`guard`) | por draw | faixas por lote (antes / depois da junção) | páginas por lote |
| --- | --- | --- | --- | --- |
| FE `legacy-64` (2 rodadas) | 122 mil/s, 12,3% das peças | 1,60 | 10,4 / 9,5 | 4,6 |
| FE `experimental-4` (2) | 154 mil/s, 15,5% | 2,02 | 16,7 / 15,9 | 4,6 |
| Bananza `legacy-64` (2) | 10 mil/s, 0,5% | 0,05 | 8,6 / 3,5 | 7,2 |
| Bananza `experimental-4` (2) | 113 a 125 mil/s, 6,4% | 0,57 | 13,0 a 17,8 / 8,2 a 11,2 | 6,8 a 8,9 |

- A 4 B o escritor troca mais de transformação: +26% no FE e ~11x no Bananza, que a 64 B quase não trocava.
- Os lotes ficam com mais faixas (+60% no FE; 2 a 3x depois da junção no Bananza), nas mesmas páginas.
- É o que o desenho previa. No total, esse custo não apareceu nos draws/s nem no FPS, na resolução de cada jogo.

**Decisão do revisor (2026-11-07): promover o 4 B a padrão no `dev`**, num commit próprio e antes da L4, com
`legacy-64` como opção explícita (`EDEN_DIRTY_GRAIN=64`).
- **Alcance da decisão:**
  - FE dentro do orçamento (−0,3%);
  - no Bananza não foi demonstrada regressão, mas uma perda de até 5% não está excluída;
  - o `blkcmp4` com zero elegíveis é compatível com a melhora, mas não prova ausência de perda (amostragem,
    `notice_overflow`, `blk_incomplete`, G residual);
  - o 4 B é uma mitigação, não coerência exata.
- **Validação no Windows depois do commit:** três partidas, conferindo no log a política efetiva:
  - sem variável (4 B);
  - `EDEN_DIRTY_GRAIN=4` (igual);
  - `EDEN_DIRTY_GRAIN=64` (legado).
- **Para levar o padrão além do `dev`** com afirmação de custo no Bananza, falta uma cena ou um método repetível que
  distinga 5%. Repetir a caverna não resolve.

**Método novo para o Bananza (planejador, dos logs existentes): tempo da thread de trás por draw.** É o `busy` dividido
pelos draws/s, nos mesmos relatórios alinhados.
- Ele é muito mais estável que os draws/s quando a cena varia:
  - Bananza `legacy-64`: 3,558 e 3,558 µs/draw (variação entre relatórios de ~0,3%);
  - Bananza `experimental-4`: 3,620 e 3,610;
  - diferença **+1,6%**, bem acima da variação.
  - FE: 10,833 e 10,858 contra 10,954 e 10,774, diferença **+0,2%**, dentro da variação de ~0,5% entre rodadas.
- **Limites (o que o número não é):**
  - mede só a thread de trás. O custo de quem escreve (trocas de transformação nas threads da CPU emulada) fica de fora;
  - no Bananza a thread de trás não está saturada (busy ~60 a 70%), então +1,6% nela não vira perda de FPS;
  - o FE está perto da saturação (~82%).
- Pode servir como a "cena ou método repetível" que o revisor pediu, para a parte da thread de trás. Para o escritor
  ainda falta uma medida: hoje só se contam as trocas (`guard`), não o tempo delas.

**Pokopia (`0400A3A01EE4C000`; 2026-11-07, usuário; build `90e7a60`; uma rodada por braço):**
- Os dois braços ficam em ~58,6 FPS (limite de 60) e iguais em p99 (28,6 ms) e 1% low (33,8).
- Tempo da thread de trás por draw:
  - `legacy-64`: 2,927 µs (2,90 a 2,99);
  - `experimental-4`: 2,959 µs (2,93 a 3,01);
  - diferença **+1,1%** (+1,3% sem o primeiro relatório). Uma rodada só.
- `guard`: 0,04 → 0,60 por draw, o mesmo padrão do Bananza. Faixas por lote iguais (14,7 contra 14,8).
- O usuário notou um carregamento longo: a cena começa em ~66 s, com centenas a poucos milhares de draws/s de 17 a
  63 s. Não investigado, a pedido dele.
- O título sai `semtitulo` também no Pokopia; no Bananza, que tem atualização instalada, sai certo.

**Segundo PC (2026-11-07, usuário; RX 9070 XT e Ryzen 7 5800X3D; build `1c1c572`; FE, `base`, mesmo ponto):**

| PC | draws/s | busy da trás | tempo por draw | FPS |
| --- | --- | --- | --- | --- |
| RTX 5060 Ti + 5700X (2 rodadas de ontem) | 76.464 | 82,9% | 10,85 µs | 20,46 |
| RX 9070 XT + 5800X3D (1 rodada) | 80.373 | 83,3% | 10,36 µs | 21,49 |

- Uma GPU bem mais forte rende +5%, e esses +5% batem com o tempo por draw menor da thread de trás (−4,5%, a CPU com
  mais cache). Em regime, o quadro custa `draws por quadro × tempo por draw ÷ busy`: 3.740 × 10,36 µs ÷ 0,833 =
  46,5 ms, ou 21,5 FPS, como medido.
- **Leitura (medida, uma rodada no PC novo):** no FE, o limite é a thread de trás da emulação da GPU, na CPU, e não a
  GPU. Os ~17% em que ela fica parada são espera (pela frente ou pela trava do draw; `draw lock held` ~41%), não falta de
  trabalho.
- Direção de desempenho: baixar o custo por draw da trás (por exemplo, Lichii #412, `future-optimizations-plan.md`
  9) e entender a espera dos 17%. Não é item em curso.

**Jogo pesado como bench (pergunta do usuário):**
- O Pokopia fica sempre em 60 FPS: com limite de quadros, o FPS não mede custo, mas o tempo da thread de trás por draw
  mede.
- O Ocarina of Time (Switch 2, `0400486024DEC000`) não carrega no Vibeden.
  - O Lichii o faz rodar no `c9ebb5c3` (#87: 10 partes, 34 arquivos, +1074 linhas). A primeira parte é de kernel:
    `ArbitrationType::WaitIfEqual64` (tipo 3), portado do Eglantine PR #567. O Vibeden não a tem (`svc_types.h:74`,
    sem `WaitIfEqual64`). O resto é rebaixamento de shader (ISETP.EX, CALL.REL, USHF, UBREV/UFLO/UPOPC etc.) e um
    frame dump.
  - Hipótese a conferir no log do usuário: o boot falha com `InvalidEnumValue` (0xf001) no `WaitForAddress`.
  - Um jogo que ainda está sendo feito rodar não serve de bench de custo. Portar seria um item de compatibilidade
    próprio, por partes, sem portar em bloco.

**Promoção do 4 B a padrão: `bb19cfd` (codador).**
- O planejador reproduziu o harness do list-diag: 101 casos (98 passam, 3 `[!shouldfail]`) nos três builds e nos dois
  grãos (sem a variável = 4 B; `EDEN_DIRTY_GRAIN=64`).
- Mutação do padrão de volta a B64: derruba 1 caso (o do resolvedor: `absent.grain == k4`, a descrição e o padrão
  mantido no valor inválido) nas seis execuções.
- O nome do modo agora é `grain-4`. A linha do relatório ganhou `origin: ...` dentro dos parênteses; os scripts do
  planejador continuam lendo o `guard taken`.
- **Achado durante a mutação (corrigido pelo planejador em `tools`, commit seguinte):** chamados como `sh run.sh`, os
  quatro harnesses ignoravam o `-e` do shebang. O do list-diag imprimia "all three builds passed" e saía com 0 mesmo
  com o caso falhando. Os resultados relatados antes foram lidos da contagem de casos, não dessa linha.
- **Revisor:** `d2026cf` aprovado. Em `bb19cfd` pede uma mudança pontual (P2): o relatório periódico
  (`back_thread_stats.cpp:381-382`) tem de dizer também a ressalva da mitigação (G abaixo de 4 B ou desalinhado
  continua), como a linha de início já diz. O resto foi conferido por ele: resolvedor, 101 casos, a mutação e os
  `[!shouldfail]` com o grão fixado.
- **`e35e4b6` (codador): a linha periódica traz a ressalva**, com o texto num lugar só
  (`HeldWriteGrainMitigationNote`) e um teste. O planejador reproduziu: 101 casos (98 + 3 `[!shouldfail]`) nos seis
  `run`, saída 0. O planejador atualizou o `AGENTS.md` e o exemplo de perfis (`legacy64`, `blkcmp64`; o `grain4`
  continua para a validação de `=4`). Próximo passo: o build do usuário e as três partidas de validação.
- **Validação no Windows (2026-11-07, usuário; build `0f57da6`; FE; três partidas).** Conferido pela linha periódica
  do relatório:
  - sem variável: `grain-4 ... origin: default ...; mitigation: G below 4 B or misaligned remains`;
  - `=4`: `grain-4 ... origin: EDEN_DIRTY_GRAIN ...; mitigation ...`;
  - `=64`: `legacy-64 ... origin: EDEN_DIRTY_GRAIN`, sem a ressalva.
  As trocas de transformação seguem o padrão já medido.
- **Defeito achado (verificado):** a linha de início `held_write_grain = ...` **nunca saiu em nenhum log**, desde
  `ad7cee4`. Ela é emitida no construtor de `System::Impl` (`core.cpp:115-122`), e o frontend constrói o `System`
  (`qt_common.cpp:216`) antes de iniciar o log (`qt_common.cpp:225-226`). Consequências:
  - sem `EDEN_BACK_THREAD_STATS`, nenhum log diz o grão ativo;
  - um `EDEN_DIRTY_GRAIN` inválido gera um `LOG_ERROR` que se perde, o que contraria AGENTS 5.1 e 5.6;
  - a revisão de `ad7cee4` e a de `bb19cfd` supunham que essa linha aparecia. Com o codador.
- **Retirado (hipótese da 4.2):** o `semtitulo` do FE não vem da ordem de encerramento. O próprio carregamento já falha
  em ler o título (`core.cpp:366`, `Failed to read title for ROM!` no log). O Pokopia também sai `semtitulo`.
- **Desenho `9077c33` (`handoff-coder.md` 9):** emitir a linha em `GPU::Impl::Start()`, antes do
  `ListDiag::LogStartup()`. O planejador conferiu:
  - o log descarta tudo antes de existir (`logging.cpp:427`; o `Start()` é vazio, `:408-409`);
  - o yuzu-cmd tem o mesmo defeito (`System` em `SdlState`, `yuzu.cpp:177`/`:191`, antes de `Log::Initialize`, `:208`);
  - o `getenv` é lido pelo membro `gpu_dirty_memory_managers` (`core.cpp:530`).
  Nota para o revisor: o teste proposto (`SessionHeldWriteGrain()` estável entre chamadas) passa com e sem o
  conserto. Não é teste de regressão deste defeito (AGENTS 5.3); declarar assim ou não contar como cobertura. A prova é
  o build do usuário: as três partidas sem estatísticas e uma linha por partida, inclusive o `Error` com `=8`.
- Próximo passo, depois do ajuste: o planejador atualiza o `AGENTS.md` e o exemplo de perfis (`grain4`
  sai, entra `legacy64`), e vem a validação no Windows (sem variável, `=4`, `=64`).

**A build das 8:40 (hipótese, não verificada):** se o fuso do usuário for UTC-3, 8:40 = 11:40 UTC. Os commits de
código perto disso são `d5e7158` (11:23), `1b0d10d` (11:28), `ccd9e9a` (11:31) e `5aab322` (11:43, o conserto dos
stage buffers, 9.6 do `t4-coherence-fix-plan.md`). Uma build entre 11:23 e 11:43 UTC tem o rastreador antes do
conserto, com a regressão dos stage buffers já conhecida e consertada. Para confirmar:
- a hora do link no cabeçalho PE do exe;
- as strings `EDEN_DIRTY_GRAIN` (≥ `9cd24b6`) e `legacy-64` (≥ `ad7cee4`) no binário: se nenhuma estiver lá, a build é
  anterior ao O1;
- o fuso do usuário.
Se a regressão aparecer em `fc982db` contra `da4273c`, é um achado novo e vira o item 1.

## 4.2 Estatísticas de ritmo de quadros (desenho `a2783b2`, `handoff-coder.md` 8)

- O codador fez o push no branch `claude/frame-rate-statistics-d5sb9q` (era o branch da sessão dele). O planejador levou o
  commit para o `dev` por fast-forward.
- **Retirado:** o prompt do planejador dizia que o `PerfStats` não é alimentado no FE. Errado: o `QueueNativeImage` entrega
  o buffer ao `BufferQueue` (`graphics_supervisor.cpp:966`), o `hardware_composer.cpp:167` chama `nvdisp.Composite`, e este
  chama `EndSystemFrame` (`nvdisp_disp0.cpp:104`). O que ele mede é o intervalo da composição do lado emulado,
  limitador de velocidade incluído. Há um CSV dele, ligado por `record_frame_times` no ini (`perf_stats.cpp:36`, teto
  silencioso de 216000 quadros). O desenho mede outra coisa (a apresentação do host), e é isso que interessa ao A/B.
- **Correção para o desenho:** o `Present` com thread de apresentação só grava um comando (`vk_present_manager.cpp:189-195`,
  `scheduler.Record`) e não bloqueia. A contrapressão está no `GetRenderFrame` (`:172-187`, espera um quadro livre e o
  `present_done`), no começo do `Composite` (`renderer_vulkan.cpp:232`). O carimbo marca o fim da gravação do quadro,
  não a entrega.
- **Respostas do planejador (8.8):**
  - (a) sim, com a correção acima;
  - (b) contar as saídas antecipadas, com um contador só com a chave ligada (AGENTS 5.1);
  - (c) a (f): sim;
  - (g) não agora: o planejador calcula o 1% e o 0.1% low do CSV na janela alinhada;
  - mais: a primeira rodada compara também com o CSV do `record_frame_times`.
- **Revisor (2026-11-07): pede mudanças antes do código.** O planejador conferiu e confirmou:
  - `gpu.Start()` vem antes da liberação da CPU (`emu_thread.cpp:40-42`);
  - fechar pela janela espera a thread (`main_window.cpp:2128-2133`, `emu_thread->wait()`);
  - os postos do teste 2 com n=300 são iguais com `ceil` e com `floor` (p99 no 297º, k=3), então as mutações (a), (b) e
    (g) não o derrubam;
  - `u32` em µs estoura em 71,6 min.
  Pedidos:
  - nome "cadência de conclusão do `Composite` na CPU";
  - relógio e inserção sob a mesma exclusão;
  - sessão aposentada protegida contra chamadas tardias;
  - nome de CSV único, sem truncar;
  - intervalos em `u64`;
  - "intervalos > 2x mediana" em vez de "travadas";
  - testes com postos sensíveis (n=101/301), ordem e fechamento determinísticos, E/S;
  - custos como hipóteses;
  - sem 0.1% low na linha.
  Prompt do desenho revisto: na conversa de 2026-11-07.
- **Desenho revisto `107c8bb`:** o planejador conferiu os postos em inteiro (n=101: 100 e k=2; n=301: 298 e k=4; n=300: 297
  e k=3), as contas das mutações de p99, de k e da mediana (T2, T3, T6, T8), o `IOFile` `Write` truncar
  (`fs_types.h:22-27`) e o `Present` síncrono (`vk_present_manager.cpp:196-199`). Notas para o revisor:
  - o `std::mutex::try_lock` pode falhar espuriamente, então o T16 pode deixar passar o mutante "relógio fora da
    exclusão". Tentar várias vezes e falhar o teste se uma der certo;
  - `"wbx"` no MSVC é hipótese. A alternativa certa é `_wsopen_s` com `_O_CREAT|_O_EXCL`; decidir antes do código;
  - (g): o planejador prefere pré-alocar o primeiro bloco no `BeginSession`.
- **Revisor (2.ª revisão): mudanças pontuais.**
  - C3 não impede que uma chamada atrasada de A entre em B;
  - presença de `# fim` não prova fechamento bem-sucedido: só `csv=OK` depois do `fclose`;
  - duração zero também no 1% low;
  - T16 com mutex instrumentado em vez de `try_lock` repetido;
  - `_wfopen(..., L"wbx")` aprovado (documentado pela Microsoft);
  - pré-alocar o primeiro bloco no `BeginSession` aprovado.
  **Proposta do planejador para C3:** a sessão pertence à instância de `Tegra::GPU`, que é criada por jogo
  (`core.cpp:310`) e destruída depois do encerramento (`core.cpp:458`). Uma chamada do renderer de A só alcança o
  objeto de A, então a identidade vem da construção, sem token. Uma chamada depois do `EndSession` de A é rejeitada e
  contada.
- **Desenho revisto `7e67bec`:** o planejador conferiu o `Hub` como membro do `GPU::Impl`, a ordem de destruição
  (`core.cpp:452-459`), o `Increment` executando ações (`syncpoint_manager.cpp:76-90`), o `jthread` do `CDmaPusher`
  (`cdma_pusher.cpp:26`) e o `gpu` no renderer (`renderer_vulkan.h:82`). Sem objeção; o acessor `GPU::FrameStats()`
  está aprovado pelo planejador. Vai ao revisor.
- **Revisor (3.ª revisão): desenho `7e67bec` aprovado para implementação**, com o acessor `GPU::FrameStats()`. Ressalvas
  para conferir no diff:
  - o `Recorder` tem de sobreviver aos membros do `GPU::Impl` que o alcançam no encerramento (membros são destruídos em
    ordem inversa à declaração);
  - o isolamento por instância não protege contra uso depois da destruição (o item das ações de fence segue aberto);
  - testes, build MSVC e custo real ainda por verificar.
  Próximo passo: o codador implementa.
- **Implementado em `9554617`** (codador).
  - Planejador reproduziu o `tools/frame-stats-harness/run.sh`: 29 casos e 295 asserções passando em `-O2`, TSan e
    ASan+UBSan (exit 0).
  - Mutações refeitas de forma independente:
    - p99 com `floor` derruba 3 casos;
    - `>=` no limite 2x derruba 2;
    - relógio lido antes do lock derruba 2.
    Bate com a tabela do codador. Árvore limpa depois.
  - Ordem dos membros conferida em `gpu.cpp`: `frame_stats` declarado antes de `gpu_thread` e `renderer`.
  - As três chamadas no `Composite` ficam todas atrás de `BackStats::Enabled()`.
  - Notas para o revisor: `std::localtime` não é seguro entre threads (só roda no `End`); o número da sessão sobe
    mesmo num `Begin` recusado.
  - Próximo passo: revisor do diff; depois o build do usuário (`renderer_vulkan.cpp`, `gpu.cpp`, `"wbx"` na CRT).
- **Revisor do diff: três mudanças pequenas**, conferidas pelo planejador:
  - o destrutor do `Recorder` toma o mutex mesmo com a chave desligada (`frame_stats_session.cpp:91-95`);
  - `std::localtime` no `End` (`:74-78`);
  - `errno` relido depois do `strerror` (`:50-52`).
  O número perdido num `Begin` recusado não bloqueia. Com o codador. O planejador fez `7dbc535`: o `vibeden.ps1`
  copia os CSVs da rodada junto com o log.
- **`534c146` aprovado pelo revisor para o build do usuário.** Harness reproduzido pelo planejador: 29 casos e 295
  asserções nos três builds. Falta o build no Windows confirmar: `gpu.cpp`, `renderer_vulkan.cpp`, `localtime_s` e o
  `_wfopen(..., L"wbx")`.
  Rodada pedida ao usuário com esse build:
  - `base`, `grain4`, `base`, `grain4`;
  - um `base` do pai.

## 4.3 Lote 1 (2026-11-07; fluxo novo do `AGENTS.md` 2)

| Commit | Classe | O quê | Verificado |
| --- | --- | --- | --- |
| `12e25be` | mecânica (planejador) | a linha de início `held_write_grain` (e o erro de valor inválido) passa ao `GPU::Impl::Start` | lido; não compila na nuvem (`core.cpp`, `gpu.cpp`); falta o build |
| `21bd26e` | regra (acordada com usuário e revisor) | `AGENTS.md` 2: fluxo pelo efeito, lotes, planejador implementa o mecânico | — |
| `eacd54f` | mecânica | perfis `nostats`, `nostats64`, `invalid8` | — |

- **Fora do lote, com o codador:** o CI do Windows de `RelWithDebInfo` para `Release` (classe localizada; validar o
  artefato gerado). O `WaitIfEqual64` fica para depois, como classe de contrato: desenho revisado antes.
- **Validação do usuário:** um build; partidas `nostats`, `nostats64` e `invalid8`, só até o jogo carregar, fechando
  pelo menu. Cada log tem de ter exatamente uma linha `held_write_grain` da classe `Core`: `grain-4 (origin: default`
  em Info; `legacy-64 (origin: EDEN_DIRTY_GRAIN=64` em Info; `EDEN_DIRTY_GRAIN='8' is not valid` em Error.
- **Revisão agrupada:** os três commits acima, de uma vez.
- **Validado no Windows (2026-11-07, usuário; build `1c1c572`):** exatamente uma linha `held_write_grain` por partida,
  da classe `Core`, em `gpu.cpp`:
  - `nostats` em Info, `grain-4 (origin: default ...; mitigation ...)`;
  - `nostats64` em Info, `legacy-64 (origin: EDEN_DIRTY_GRAIN=64 ...)`;
  - `invalid8` em Error, `EDEN_DIRTY_GRAIN='8' is not valid (accepted: 4 or 64); the default was kept ...`.
  O defeito da linha de início está fechado.
- **`51dbf40` (codador, localizada): o CI do Windows passa a `Release` com `Embedded`.** O planejador conferiu o efeito
  colateral que o codador apontou:
  - o `sirit` pré-compilado é ligado para todo tipo de build cujo nome não contém "Deb" (`CMakeLists.txt:235`). Com
    `RelWithDebInfo` o CI compilava o `sirit` `v1.0.5` do código-fonte; com `Release` usa o pré-compilado `v1.0.7`
    (`cpmfile.json:267-282`);
  - os builds locais em `Release` (desde a troca do tipo de build no `vibeden.ps1`) já usavam o `v1.0.7`. Todos os
    braços de A/B de hoje foram `Release`, então a comparação entre eles vale;
  - comparações com builds antigos em `RelWithDebInfo` misturam também a versão do `sirit`, o compilador de SPIR-V dos
    shaders.
  O CI só roda em push no `main` ou por `workflow_dispatch` (`build.yml:7-10`), então o `dev` nunca disparou. As duas
  últimas execuções no `main` (README, 2026-11-06) falharam, causa não olhada. Para validar o `51dbf40`, é preciso
  disparar o workflow no `dev`; fica com o usuário decidir.

## 4.4 Confiabilidade do diagnóstico (desenho `8ff08f3`, `list-diag-design.md` 12)

- **Revisor (2026-11-07): direção aprovada, mudanças pontuais antes do código.** O planejador conferiu as citações:
  - `gpu.cpp:192-195` chama `State()` três vezes na mesma operação (`MakeBatch`, `BeginApply`, `EndApply`);
  - o `LogStartup` volta logo quando `g_parts == 0` (`list_diag.h:288-290`);
  - o sink do diagnóstico emite tudo em `LOG_INFO` (`list_diag.cpp:12-13`);
  - 12.1 diz que a contaminação é "impossível por construção" (`list-diag-design.md:1871-1873`).
- Pedidos:
  1. vínculo de sessão desde a origem do trabalho, ou quiescência provada dos produtores antes da troca; teste com
     trabalho tardio de A depois de B e uma operação suspensa na transição;
  2. um só ponto de anúncio (configuração em `GPU::Start`, depois do `held_write_grain`), tratando o inválido com
     `g_parts == 0`, com a severidade transportada até o `LOG_ERROR`, e definindo o que acontece se o carregamento falhar
     antes;
  3. a configuração como instantâneo por sessão, e uma função só para o `merge_on` efetivo;
  4. diagnóstico desligado sem contadores, chamada tardia identificada pelo vínculo, e o TLS `current_batch_` protegido.
- Aprovados: resolvedor estrito; erro desliga tudo; fluxo do `blkcmp` extraído; testes do T4.0; ordem aleatória.
- Próximo passo: o codador revê a seção 12 (só esses quatro pontos) e para; o revisor confere; depois, o código.
- **Revisão 2 do desenho, `ff4d039` (codador).**
  - Escolheu o vínculo desde a origem: uma `Op` resolve a sessão na entrada, e as etapas são métodos dela. O lote e o
    pedido do `blkcmp` levam o dono. O `EndSession` espera `inflight == 0` (2 s) antes do resumo exato.
  - O anúncio sai no `GPU::Start`, com o nível transportado pelo sink.
  - A configuração vira um instantâneo por sessão, e o `merge` sai de uma função só (`held_write_merge.h`).
  - Desligado: duas leituras relaxed no gancho; uma delas é custo novo, declarado.
  O planejador conferiu as citações novas:
  - a invalidação adiada para a thread de trás (`gpu_thread.cpp:79`);
  - o `CollectNotice` na escrita do convidado (`memory.cpp:783`);
  - o `merge` lido em `gpu.cpp:167-170` e de novo em `list_diag.h:197-198`.
  **Aprovada pelo revisor para implementação (2026-11-07)**, com dois ajustes a fazer no mesmo lote do código, sem
  outra rodada de desenho:
  1. trava curta de controle entre o `Begin` e a transição inicial do `End` (capturar A, `Closing`, retirar, zerar
     as partes), solta antes da espera de `inflight`, com teste da intercalação;
  2. no anúncio seguinte, os incrementos ainda não reportados de **todas** as sessões aposentadas, cada um com o número
     da sessão. O limite "só a última sessão" estava errado.
  Conferir também:
  - resumo após timeout só pelo caminho aproximado;
  - o ponto de parada de S2 (`a.after_astore` vem antes de `current_batch_ = &batch`, `protocol.h:528-529`,
    verificado);
  - S7 distinguir ausência de `Impl` de metadado de anúncio.
  O vínculo começa no `EnterOp()` e não equivale ao vínculo por instância do FrameStats. Próximo passo: o codador
  implementa.
- **Implementado (codador, `3eee4d4`, `6bd0165`, `a771d25`, `dfa119b`, `733ee48`).** Falta a extração do fluxo do
  `blkcmp` (`blkcmp_flow.h`, 12.3 e 12.4 passo 3), registrada em 12.5. O planejador reproduziu:
  - harness do list-diag: 126 casos (123 passam, 3 `[!shouldfail]`) nos três builds e nos dois grãos, e mais o `-O2`
    em ordem aleatória (sementes 11 e 12); saída 0;
  - mutantes `coverage` (7 e 6 casos) e `open` (3 e 4);
  - a mutação do ajuste 1, refeita de forma independente (zerar as partes depois da espera): derruba S2
    (`g_parts == PartPop|PartBlk` deu 0).
  O planejador leu a cola que não compila na nuvem:
  - `gpu.cpp` com uma `Op` por operação, o `merge` da função única e sem o `LogSummary`;
  - `core.cpp` com o `BeginSessionFromEnvironment` no `SetupForApplicationProcess` e o `EndSession` no fim do
    `ShutdownMainProcess`;
  - `list_diag.cpp` com o sink por nível, todos os casos do enum tratados (MSVC `/we4062`).
  Desvios registrados em 12.5 (S4 `Closed` depois do timeout; V5 só nos ganchos alcançáveis por TLS).
  Validação do usuário: lote 2 (abaixo).
- **Revisor do diff: três mudanças antes do build**, feitas pelo planejador como mecânicas (comportamento definido pelo
  revisor):
  - `5fa361d`: a função do sink renomeada; o `&LogLine` era ambíguo com o `struct LogLine` (erro reproduzido com
    `-fsyntax-only` antes; some depois);
  - `60691bb`: `EDEN_LIST_DIAG=0` também avisa as variáveis auxiliares ignoradas, com caso novo. Com o retorno cedo
    de volta, `[announce]` derruba 1 caso;
  - `328f3f5`: o `HalfApply` usa `TestGrain()`.
  Harness: 126 casos (123 + 3) nos 10 `run`, saída 0. Desvios S4/V5 aceitos; a extração do `blkcmp` segue separada.
  Próximo passo: o build do usuário (lote 2).
- **Fluxo do `blkcmp` extraído, validado no Windows (2026-11-07, usuário; build `dbf5895`, `Release`; FE; uma partida
  `blkcmp`, fechada pelo menu).** O adaptador `BlkcmpEnv` compilou (primeira compilação dele). Conferido no log:
  - `held_write_grain = grain-4 (origin: default ...)` e `[ListDiag] ligado ... partes=pop,blk,blkcmp`;
  - `resumo exato (quiescente)`, as 8 identidades de conservação com resíduo 0 (4 delas do `blkcmp`);
  - `blkcmp`: sorteadas **0 de 0 elegíveis**, todos os descartes em 0, `Finish n=0`: o esperado a 4 B;
  - limites na mesma ordem da rodada `blkcmp4` (`90e7a60`): `blk_affirmed=15226` (antes 11514),
    `notice_overflow=1061402` (1172579), `blk_incomplete=3859` (4160; `open=404`, `floor=3455`),
    `notice_ambiguous=674` (857). Uma rodada; a diferença vem do tamanho da sessão;
  - os 213 `Unmapped Device ReadBlock` são os de sempre no FE (`list-diag-design.md` 12.5).
  Leitura: o adaptador não mudou o comportamento observável do `blkcmp` a 4 B (medido, uma rodada; a 4 B o caminho de
  comparação não roda, então a partida não exercita `Coherence`/`Invalidate` do adaptador: isso continua lido).

**A/B do custo da extração do T4.2 (2026-11-07 13:25, usuário; FE; `Release`; `EDEN_BACK_THREAD_STATS=1`; uma rodada por braço,
triagem).** Conferido pela versão no log: `Pai` = `351b775` (`HEAD-351b7755dc`), `Main` = `1a71222` (`dev-1a712223a0`, com a
extração e `19a3237`); os dois com `grain-4` padrão. A produção não mudou de `19a3237` até o `dev` atual. A tentativa 1 foi
descartada: o `Pai` tinha rodado `da4273c`.

| Braço | Início da cena | 5 relatórios seguintes (µs/draw) | Média µs/draw | Média draws/s |
| --- | --- | --- | --- | --- |
| `Pai` `351b775` | 30,9 s (49.319) | 10,217 / 11,438 / 11,149 / 11,223 / 10,896 | 10,985 | 75.328 |
| `Main` `1a71222` | 32,6 s (78.473) | 10,583 / 11,481 / 11,014 / 10,932 / 10,775 | 10,957 | 75.608 |

- Diferença: −0,26% em µs/draw e +0,37% em draws/s, com o `Main` à frente.
- Ruído desta janela: os relatórios variam de 10,2 a 11,5 µs. O erro padrão da média de 5 fica em ~0,2 µs (~2%),
  maior que os 0,3% a 0,5% citados no `AGENTS.md` 7 para médias entre rodadas.
- **Leitura (medido, uma rodada por braço):** não foi demonstrada regressão da extração na janela; a resolução desta
  rodada é de ~2%. Como o resultado não é inesperado e fica muito abaixo do orçamento de 5%, não há repetição alternada.
- FPS e p99 do CSV não foram calculados.

**A/B do custo do T4.3 (2026-11-07 15:50–16:00, usuário; FE e Bananza; `Release`; `EDEN_BACK_THREAD_STATS=1`; duas rodadas por
braço e jogo, alternadas).** Conferido pela versão no log: `Pai` = `55647e4` (`HEAD-55647e41a8`, mesma produção de `6cbaad3`, 11.7.1),
`Main` = `73509d9` (`dev-73509d97ba`; produção igual à de `482f6f6`, só docs depois). Ordem no FE: `Pai`, `Main`, `Pai`, `Main`; no Bananza:
`Pai`, `Main`, `Main`, `Pai`. Métrica 1 com 5 relatórios depois do início da cena.

| Jogo | `Pai` µs/draw (2 rodadas) | `Main` µs/draw (2 rodadas) | Diferença | draws/s `Pai` → `Main` |
| --- | --- | --- | --- | --- |
| FE | 11,263 / 11,164 (média 11,214) | 11,069 / 11,033 (11,051) | −1,5% | 74.247 → 75.045 (+1,1%) |
| Bananza | 3,840 / 3,795 (3,818) | 3,764 / 3,648 (3,706) | −2,9% | 167.951 → 177.820 (+5,9%) |

- **Alinhamento no Bananza:** as quatro partidas têm o travamento de carga da entrada da caverna (uma janela com máximo de
  1,26 a 1,31 s, inclusive no segundo `Pai`). Pela regra de 40 mil draws/s, as janelas `Main` começavam antes do travamento
  e as `Pai` depois. Isso dava p99 de ~350 ms só ao `Main`, e era **artefato de alinhamento**. A tabela usa, nos dois
  braços, os 5 relatórios logo depois do travamento. Com a mesma janela, o segundo `Pai` também mostra p99 de 357 ms.
- **FPS e p99 em regime (janelas do FrameStats depois do travamento, 4 por rodada):** Bananza `Pai` ~31,1 FPS contra `Main`
  ~31,8, p99 de 34 a 50 ms nos dois. FE: 20,5 a 20,6 contra 20,8 FPS, p99 de 69 a 84 ms nos dois braços.
- **Ruído:** a variação entre as duas rodadas do mesmo braço vai de 0,3% (FE `Main`) a 3,1% (Bananza `Main`). A diferença no
  FE (−1,5%) fica acima dessa variação; no Bananza (−2,9%), ela é da ordem da variação do braço `Main`.
- **Efeito direto (linha `Upload reordering`):** a fração dos KiB do stream que vão ao `upload_cmdbuf` cai de 10,5% para 9,8% no
  FE e de ~56% para ~50% no Bananza. As cópias em ordem saídas do stream sobem de ~15,2 mil/s para ~15,6 mil/s no FE e de ~16,4
  mil/s para ~21,1 mil/s no Bananza. As barreiras de começo ficam em ~152/s (FE) e ~232/s (Bananza).
- **Leitura (medido, duas rodadas por braço e jogo):** não foi demonstrada regressão do T4.3. O tempo da trás por draw ficou
  menor no braço novo, nos dois jogos. Isso é **hipótese, não ganho atribuído**: o tempo da trás não mede espera da GPU, e a
  diferença no Bananza está dentro do ruído. A fração reordenada caiu como o desenho previa, sem custo visível no tempo nem no FPS.
- Sem braço intermediário de M1: nada passou de 5% nem precisou de atribuição.

## 5. Próximos passos, em ordem (Anexo A 7.3)

1. Revisão de `e58b9ff` e `ad7cee4`, e o A/B de três braços do O1. Pronto quando o custo de 64 B e de 4 B estiver medido
   contra o pai e o revisor decidir o destino do O1.
2. Confiabilidade do diagnóstico: desenho → revisor → código → revisor.
3. Teste de integração do rastreador com a reordenação (`MarkUsage` → `CanReorderUpload` → submissão → reset).
4. Resumo de estado (implementado / medido / pendente / retirado) no topo de cada doc; inventário do custo com tudo
   desligado; destino de cada contador de campanha.
5. Item pequeno: a versão no log gerada a cada compilação (armadilha 9.1).
6. A L4 mínima (`docs/architecture-plan.md` 5.1), mais o roteiro do agente como doc próprio.
7. Em paralelo, só leitura e medição: a investigação da releitura de macro do Switch 2 (Anexo A 7.4).

## 5.1 Renomear o projeto para Vibeden (pedido do usuário, 2026-11-06; desenho a fazer)

Passo 1 feito em `c8d8870`: exe e ícone só no Windows (conserto pendente: reverter os registros históricos). O resto
em camadas, cada uma com desenho → revisor → código → revisor → build do usuário:
- **R2, identidade visível:** título da janela, Sobre, textos da UI com "Eden" (82 arquivos em `src/yuzu`, contar);
  traduções ficam como estão (mudar a fonte invalida as traduções). Linux e macOS juntos: exe, `dev.eden_emu.*`
  (`.desktop`, `metainfo`, `svg`, `xml`), `setDesktopFileName`, AppImage, `.icns` e os ícones do tema.
- **R3, dados (só com migração):** `EDEN_DIR` (`fs_paths.h:11`) e organização/aplicação do Qt (`main.cpp:111-112`)
  mudam onde ficam config e dados das instalações não portáteis. O modo portátil não depende deles
  (`PORTABLE_DIR "user"`, `path_util.cpp:116`). Se for feito, usar o migrador que já existe (`migration_worker.h:47`,
  hoje de Yuzu e outros) com o Eden como origem.
- **Não renomear:** as variáveis `EDEN_*` (ferramentas, logs e histórico de medição dependem delas); os
  identificadores internos (`yuzu`, `Common::FS::EdenPath`, alvos do CMake, nomes de arquivo), porque portar de
  outros forks do Eden ficaria muito mais difícil; os cabeçalhos de copyright existentes (arquivos novos usam
  Vibeden); os registros históricos dos docs; `eden_log.txt` por enquanto (o `vibeden.ps1` lê esse nome).

## 6. Decisões tomadas

| Decisão | Evidência | O que a derrubaria | Onde |
| --- | --- | --- | --- |
| O1 como mitigação experimental de 4 B, opt-in | escritas seguradas ~100% alinhadas a 4 B no FE e no Bananza; 8 B descartado pelo FE (17% alinhado) | outro jogo com muita escrita desalinhada ou menor que 4 B; custo acima do orçamento no A/B | `t4-coherence-fix-plan.md` 4.1 e 8 |
| D1, T4.0 e T4.1 sempre ligados, sem chave | correções de bug e de UB; harness e mutações; A/B sem regressão líquida demonstrada | uma regressão medida acima do orçamento | `gpu-contract-inventory.md` 7.4; `t4-coherence-fix-plan.md` 9 |
| Releitura de macro do Switch 2 continua opt-in | custo no FE; conserta o terreno do Bananza | uma solução genérica (só reler o que a GPU escreveu) ou a medição do custo | Anexo A 7.4 |
| Medir com estatísticas nos dois braços, alinhando pelo início da cena | ruído de ~1% (rodada 3); FPS em degraus não resolve 5% | uma métrica sem estatísticas com resolução igual | `AGENTS.md` 7 |
| Trabalho no Vibeden `dev`; `main` só com o validado; eden-fefw arquivado | pedido do usuário | — | `AGENTS.md` 3 |
| Políticas do Eden não se aplicam | pedido do usuário | — | `AGENTS.md` 10 |
| Rumo: extensão e investigação antes de mais endurecimento | usuário e revisão 4 | — | `architecture-plan.md` 5.1 |

## 7. Aberto

| Item | Prioridade | Onde |
| --- | --- | --- |
| Estado do diagnóstico atravessa sessões de jogo | alta (afeta medições) | Anexo A 7.3, achado 1 |
| Configuração inválida parece "desligada" (`ParseParts`, sementes sem `ERANGE`) | alta | Anexo A 7.3, achado 2 |
| 7.7: downloads lidos sem invalidar memória não coerente | cedo, correção localizada | `gpu-contract-inventory.md` 7.7 |
| Ações registradas no `SyncpointManager` capturam o `this` do `GPU::Impl` (`gpu.cpp:357-369`); a GPU morre antes do `Host1x` (`core.cpp:458-459`); um `Increment` (`syncpoint_manager.cpp:76-90`) nessa janela usaria um objeto destruído. Os `CDmaPusher` provavelmente já pararam antes, com `service_manager.reset()` em `core.cpp:452`: **hipótese**, não conferida | latente, achado no desenho `7e67bec`; conferir antes de mexer no ciclo de vida | `handoff-coder.md` 8 |
| 7.5: contador de oclusão zerado a cada submissão | item próprio, próximo | `gpu-contract-inventory.md` 7.5 |
| A (download antigo sobre escrita pendente) e M (aviso antes do `memcpy`) | na integração do contrato de memória | `t4-coherence-fix-plan.md` 2 |
| G residual: escritas menores que 4 B ou desalinhadas | declarado, não resolvido pelo O1 | `t4-coherence-fix-plan.md` 4.1 |
| W1 e P0 | precondições mantidas | `gpu-contract-inventory.md` 7.6 e 7.3 |
| Custo com tudo desligado (escrita segurada, TLS, marca de thread) | inventário pendente | Anexo A 7.3, achado 4 |
| Docs sem resumo de estado; seis divergências apontadas | pendente | Anexo A 7.3, achado 5 |
| Versão no log velha (`GenerateSCMRev.cmake`) | item pequeno | armadilha 9.1 |
| Branch `pokedinner` do eden-fefw (história do Eden desde 2013) não copiado | o usuário decide; o eden-fefw vai ser arquivado | — |

## 8. Retirado

| Conclusão | Por que caiu | Onde estava |
| --- | --- | --- |
| "O rastreador novo reordena mais" | uma repetição com o mesmo rastreador deu 10-11%, como o antigo | `list-diag-design.md` 8.7 |
| "Nenhum sinal de custo do T4.1" | trocado por "não foi demonstrada regressão líquida"; `stage buffers` tinha subido | idem |
| "~240 comparações na carga" | as somas certas são 343 até o 1º total e 306 depois; os horários é que sustentam | idem |
| "O `IsUsed` antigo é conservador" | só era por causa do UB | `t4-coherence-fix-plan.md` 9.2 |
| "O cursor parado causa o estouro do ledger" | o avanço do cursor quase não mexeu (45% → 43,8%) | `list-diag-design.md` 8.6 |
| "`stage buffers` vem dos vértices" | são os bindings de uniforms, storage e texture buffers | `t4-coherence-fix-plan.md` 9.6 |
| "O O1 não tem custo no escritor"; "100% alinhadas"; "O2 herda o estouro do ledger" | revisão 5 do T4 | `t4-coherence-fix-plan.md` 8 |

## 9. Armadilhas desta tarefa

0. **O revisor não acessa o Vibeden** (privado; deu 404 na sessão dele). Ele revisou os mesmos hashes pelo eden-fefw. Para
   commits que só existem no Vibeden, mande um pacote (patches, diff, arquivos) ou dê acesso a ele.

1. A versão na primeira linha do log é gerada na **configuração** do CMake, não na compilação: o log pode citar um
   commit velho. Identifique o build pelas linhas que ele imprime.
2. O diagnóstico guarda estado entre sessões de jogo no mesmo processo: o emulador é reiniciado entre rodadas.
3. Comparar rodadas com filtro de ocupação descarta amostras válidas: alinhe pelo início da cena.
4. Um clone `--depth 1` não busca o `dev`, e um clone raso não serve para mandar a história a outro repositório.
5. O proxy da sessão recusa apagar branches (HTTP 403).
6. Arquivos com CRLF (`texture_cache.h`): preserve as quebras de linha.

## 10. Como verificar

- `tools/list-diag-harness/run.sh` (precisa de `catch2`, `libboost-dev`, `libfmt-dev`): esperados 101 casos, 98 passam
  e 3 `[!shouldfail]` falham como esperado, em cada build e grão.
- `LIST_DIAG_FORCE_MUTANT=coverage` e `=open` no binário `-O2` (em `$LIST_DIAG_OUT/ldh`): os dois derrubam casos.
- `tools/usage-tracker-bench/run.sh`: as linhas de faixa grande com erro no `recent` perto do antigo.
- O build e o jogo só o usuário confirma.

---

# Anexo A: o handoff anterior (histórico, preservado como estava)

## Passagem de contexto: o planejador (contratos de memória e sincronização da GPU)

Escrito em 2026-11-05 sobre `fc22def`. Leia inteiro antes de responder ao usuário. É a entrada de uma
conversa nova que continua o papel de **planejador**.

### 1. O papel

Há três participantes, e o usuário leva as mensagens entre eles:

| Quem | Faz | Não faz |
| --- | --- | --- |
| **Planejador** (você) | Decide o que fazer e em que ordem; confere no código cada afirmação antes de aceitar (dele, do revisor ou do codador); roda os harnesses e analisa os logs do usuário; escreve os prompts para o codador em blocos de código prontos para colar; mantém os planos em `docs/` coerentes | Não escreve código do emulador (só docs, análises e, se preciso, um teste pequeno para confirmar algo) |
| **Revisor** (outro modelo, via usuário) | Critica planos, desenhos e diffs | — |
| **Codador** (outra sessão, modelo mais barato) | Implementa tarefa por tarefa e **para** ao fim de cada uma | Não decide escopo |

Como trabalhar:
- Responda ao usuário em português, tom casual-profissional, sem bajulação. Commits e comentários de código em
  inglês, explicando o porquê.
- Quando o revisor apontar algo, **confira no código** e diga se procede, com `arquivo:linha`. Quando discordar,
  mostre a evidência (já aconteceu: a primeira leitura da CPU no Vulkan, `vk_rasterizer.cpp:883-908`).
- Prompts para o codador: completos, com as decisões tomadas, o que fazer, o que **não** fazer e onde parar.
  Antes de código no emulador, peça o desenho e pare para aprovação; depois do código, o diff passa pelo revisor
  antes de o usuário compilar.
- Graus de certeza em tudo o que vai para os docs: **verificado** (lido no código, com `arquivo:linha`),
  **medido** (número de um log, commit ou doc, dizendo de quem), **hipótese**.

### 2. Usuário e regras do projeto

- xDarkWindx. Windows, Ryzen 7 5700X, RTX 5060 Ti 16 GB. Compila com MSVC e testa em casa; a nuvem **não roda o
  jogo**. Jogos: **Fire Emblem: Fortune's Weave** (FE, `04007EF01F8AE000`, referência de desempenho) e **Donkey
  Kong Bananza** (`040074A01BF12000`, terreno invisível/preto em Fast). **O terreno é um exemplo** de erro difícil de
  corrigir, mas corriqueiro, e não um critério nem uma base do trabalho (usuário, 2026-11-06): não se anota o chão
  nem se planeja rodada para ele. O Bananza serve aqui como segundo jogo, com perfil diferente do FE (listas
  produzidas pela GPU, muitas trocas de thread no `InvalidateGPUCache`).
- **Segurança e generalidade antes de desempenho**, com orçamento (`docs/architecture-plan.md` 12.1: até 5% de
  draws/s por item, 10% no total, medido). Antecipar problemas antes que aconteçam.
- **Base forte antes de velocidade (usuário, 2026-11-06):** não apressar. Cada item segue desenho → revisor → código →
  revisor → medição, inclusive os pequenos. O planejador não dispensa o revisor nem quando a correção é "exatamente o que
  foi pedido", como fez com o `52e726b`. Defeito conhecido é corrigido no mecanismo, com teste, e não contornado por chave.
- **Nunca:** ligar correção pelo nome/ID do jogo; mudar um padrão de comportamento sem A/B; mexer no `main`;
  criar PR sem o usuário pedir; citar identificador de modelo em docs ou mensagens de commit (as linhas de
  atribuição `Co-Authored-By`/`Claude-Session` que a sessão indicar são as únicas permitidas); portar commits dos
  forks em bloco.
- Forks de referência (só leitura): `https://github.com/zortos293/lichii` e `https://github.com/Djihads80/eglantine`.
  Eles rodam o FE a ~14 FPS contra ~21 aqui (medido pelo usuário): referência do que o jogo precisa, não de
  desenho.

### 3. Repositório e branch (atualizado em 2026-11-06)

**Repositório ativo: `xDarkWindx/Vibeden` (privado), branch de trabalho `dev`.** O `main` do Vibeden só recebe o que
estiver validado. O Vibeden começou como cópia fiel do `gpu-contracts` do eden-fefw, com a história inteira (259
commits): os SHAs citados nos docs valem nos dois. O eden-fefw fica arquivado, e o usuário continua jogando com o `main`
dele por enquanto. Toda sessão (planejador e codador) faz `git fetch origin dev` no começo, trabalha no `dev` e faz push
nele. O texto abaixo, sobre o `gpu-contracts`, é o histórico.

#### 3.0 Histórico: o branch no eden-fefw

**Um branch só para este assunto: `gpu-contracts`.** Toda sessão (planejador e codador) faz `git fetch origin
gpu-contracts` no começo, trabalha nele e faz push nele; o branch `claude/...` que a sessão recebe não é usado.
O usuário autoriza isso no prompt de cada sessão. Se o branch ainda não existir, ele é criado a partir de
`claude/peaceful-sagan-f9xjx7` (que contém tudo até este doc). Os branches antigos do assunto
(`claude/upbeat-dijkstra-d3d1o6`, `claude/peaceful-sagan-f9xjx7`, `claude/elegant-wozniak-c2taum`,
`claude/bold-dirac-tppzm7`) estão todos contidos nele e podem ser apagados pelo usuário. Quando algo for
validado, ele decide se e quando vai para o `main`.

Para não divergir: o planejador e o codador nunca trabalham ao mesmo tempo nos mesmos arquivos. O planejador
mexe em `docs/` só quando o codador está parado, e diz no prompt seguinte "traga o commit X".

**Instruções para qualquer agente:** `AGENTS.md`, na raiz (o `CLAUDE.md` o importa). Mantê-lo em dia quando uma regra
mudar aqui.

### 4. Onde está o raciocínio

| Doc | O que tem |
| --- | --- |
| `docs/architecture-plan.md` | Plano-mãe: meta, princípios, **contratos** (memória, sincronização, apresentação; seção 2.2), camadas, políticas, proteção antecipada e semântica de falha (12), critérios de robustez e protótipo (13), tabelas de revisão |
| `docs/gpu-produced-data-plan.md` | Command lists produzidas pela GPU (Bananza): três fontes de palavras, diagnóstico, casos dirigidos, protocolo (`exact-drain` é a referência; a regra por dependências é experimental), problemas A e B (12) |
| `docs/gpu-contract-inventory.md` | Inventário (T2): 21 consumidores, produtores e pontos cegos, os quatro mecanismos, efeitos do nível High, apresentação, timestamps, possíveis bugs latentes, P0 (7.3) |
| `docs/list-diag-design.md` | Desenho do diagnóstico `EDEN_LIST_DIAG` (T3): partes, livro-razão, vínculo com o lote, protocolo dos slots, custo, testes, revisões |
| `docs/handoff-contracts-prototype.md` | Passagem do **codador** (regras, tarefas, estado) |
| `docs/t4-coherence-fix-plan.md` | T4 (problema B): mecanismo, contrato, o que não resolve (A, M), opções O1 a O4, medições, reprodução dirigida, aceite |
| `docs/future-optimizations-plan.md` | Preparação para engine/rasterizador separados, descriptor sets persistentes e heap bindless |
| `docs/back-thread-split-plan.md`, `docs/history/eden-fefw-perf-handoff.md`, `docs/history/eden-fefw-handoff-aggressive.md` | Histórico do desempenho do FE (consulta) |
| `docs/back-thread-phase3-design.md`, `docs/handoff-threads.md` | Recuperados dos branches `perf/back-thread-split` e `perf/draw-overhead` (2026-11-06): desenho da fase 3 do split (segunda divisão, heap bindless) e pré-plano de dividir o trabalho por draw da thread de trás. Só existiam nesses branches |

Harnesses (rodam na nuvem, sem o jogo): `tools/gpu-contract-harness/run.sh` (modelo dos contratos, 29 casos,
dois modos de host; o completo leva vários minutos) e `tools/list-diag-harness/run.sh` (protocolo do
livro-razão e do lote contra o `GPUDirtyMemoryManager` real; ~25 s). Os dois compilam três vezes (`-O2`, TSan,
ASan/UBSan) e saem com código diferente de zero se algo falhar.

### 5. Estado em `fc22def`

- **T1** (harness dos contratos), **T2** (inventário) e o desenho do **T3** estão feitos e revisados.
- **T3a** implementado (`32e6e17`): `EDEN_LIST_DIAG` com as partes `pop` (problema A) e `blk` (problema B),
  desligado por padrão, protocolo com uma fonte só (o harness inclui o mesmo código de `src/`). `fc22def`: linha
  de "ligado" na partida e totais a cada 30 s.
- `8ee3728`: a releitura de macro do 6d3dd9a voltou a ser opt-in (`EDEN_NX2_MACRO_REFRESH=1`), porque tirava as
  macros da frente do split em todo jogo de Switch 2 (custo no FE, não medido).
- **Problemas de coerência identificados** (por leitura; A e B também observados no FE):
  - **A, janela do pop:** um download antigo publicado sobre uma escrita segurada da CPU ainda não aplicada.
  - **B, blocos de 64 bytes:** a aplicação de um aviso segurado sobe o bloco inteiro do guest e pode sobrescrever
    no host dados só da GPU, porque em Switch 2 só se baixa o que a CPU leu.
  - **Terceira intercalação:** o aviso é registrado antes do `memcpy`; uma aplicação no meio sobe bytes antigos.
  - **P0:** a exclusão entre `Gather` no mesmo gerenciador vale por convenção do `Drain`, não por trava.
  - **Acquire de semáforo legado** (Switch 1) nunca espera (`continue` dentro de `do/while(false)`).
  - **Acquire de syncpoint** não espera (`puller.cpp:126-132`); em Fast o valor do host sobe na sinalização,
    não na conclusão da GPU (F1).

### 6. Primeira rodada de logs (FE, `32e6e17`, ~42 s com `pop,blk`): linha de base

Medido pelo usuário (análise da conversa anterior; refaça com os logs novos):

| Medida | Valor |
| --- | --- |
| Avisos de escrita segurada | 22,6 mi (~540 mil/s); só ~20% entraram no livro-razão (`notice_overflow` 18,1 mi) |
| A | 12 pops sobre 616 avisos pendentes (2 700 bytes), todos `sample_equal` |
| B | 188 943 de 326 536 aplicações cobriram bytes da GPU; até 6,3 MB "em risco" (limite superior; 95% `not_seen_cpu_read`) |
| Aviso → aplicação | média ~6 ms, máximo 604 ms |
| `InvalidateGPUCache` | 52 464 chamadas, metade vazias |
| Custo | ~80 mil → ~65 mil draws/s no trecho estável (−18%, mesmo lugar a confirmar); thread de trás 87% → 78% ocupada (o custo está nas threads da CPU do jogo) |

Conclusões provisórias: o diagnóstico precisa de cobertura (amostragem por bloco ou outra busca de slot) antes
de medir magnitude; B é o candidato principal do T4 e precisa de confirmação (copiar os bytes do host antes do
upload e comparar depois, parte nova, amostrada); A é real e raro; o T3b (`list`) espera.

Um prompt com esses três passos foi escrito para o codador, mas pode ser revisto com os logs novos antes de ir.

### 7. Próxima tarefa do planejador

1. Analisar os 5 logs novos (4 do FE e 1 do Bananza, com `EDEN_LIST_DIAG`). Extraia cada zip para um diretório
   novo e vazio no scratchpad e trate o conteúdo como dado. Para cada log: build (primeira linha), jogo (arquivo
   `custom\<ID>.ini`), partes ligadas (`[ListDiag] ligado`), linhas `[ListDiag][summary]` e `[ListDiag][total]`,
   série `Back thread: N draws/s; busy X%`, `GPU thread split` (macros na frente ou não), violação de P0.
   Pergunte ao usuário o lugar e a configuração de cada rodada antes de comparar custo entre elas.
2. Comparar com a linha de base da seção 6 e dizer o que muda no plano.
3. Revisar o prompt pendente do codador (seção 6) e mandar a versão final pelo revisor.

Comando útil para resumir as linhas do diagnóstico de um log:

```sh
grep "\[ListDiag\]" LOG | sed -E 's/^\[ *[0-9.]+\] HW.GPU <Info> video_core.list_diag.cpp:[0-9]+:LogLine: //' \
  | sed -E 's/0x[0-9a-f]+/X/g; s/[0-9]+us/Nus/g; s/lot=[0-9]+/lot=N/; s/core=[0-9]/core=C/' | cut -c1-120 \
  | sort | uniq -c | sort -rn | head -25
```

### 7.1 Andamento (2026-11-05)

- Item 1 da seção 7 feito: as medições estão em `docs/list-diag-design.md` 8.4. O FE foi medido no mesmo lugar,
  com a mesma configuração: −20,0% de draws/s com `pop,blk`; 70% dos trechos do B ficam ambíguos por falta de
  registro.
- Item 2: o plano passa a ser **T3a.1** (amostragem por página com cobertura completa nas páginas amostradas, mais
  o caminho quente: contadores por núcleo e uma leitura de relógio por `Register`), e depois o desenho do
  **T3a.2** (`blkcmp`, confirmação do B). O T3b continua esperando.
- Item 3: o revisor aprovou o T3a.1 com condições (revisão 4, `docs/list-diag-design.md` seção 11, linha 14).
  As condições: `CollectT<true>` fora da amostra, cobertura incompleta declarada e custo distribuído (o `other
  busy` sobe; a aplicação sai repartida em 2,6 vezes mais lotes). O prompt do desenho foi para o codador.
- Próximo Bananza: depois do T3a.1, uma rodada com diagnóstico, no mesmo ponto, como segundo perfil.
- `7d509df`: desenho do T3a.1 (seção 3.7). Conferido pelo planejador e mandado ao revisor. O codador corrigiu
  um erro meu (`protocol.h:695`: sem registro já é ambíguo) e achou o bug dos 2 KiB.
- **D1 (antes de implementar o T3a.1):** um `Collect` que cruza 2 KiB perde bytes (`docs/gpu-contract-inventory.md`
  7.4, confirmado em GCC com UBSan). Escopo:
  - contar no `BackStats`, só com as estatísticas ligadas, os `Collect` que cruzam 2 KiB e as chamadas de
    `InvalidateGPUCache` (vazias e com dados);
  - correção recortando dentro do `CollectT`, nas duas variantes (revisão: o limite é da representação do
    gerenciador); **ligada por padrão**, com uma chave temporária `EDEN_DIRTY_SPLIT_2K=0` só para o A/B,
    apagada depois dele (não fica como opção permanente);
  - testes com o header real.
  A/B do usuário: FE no mesmo lugar e Bananza. Uma queda de desempenho seria custo de invalidações antes
  perdidas: investigar, não restaurar a perda. O T3a.1 é implementado depois do D1, porque o bug contamina o
  que ele mede.
- Revisão do desenho do T3a.1 (sobre `b34a2e4`): aceita a direção. Pede ajustes na prova da 3.7.3 (CAS repetido,
  aviso recortado pelo D1, exclusão do `ClearLive`, rejeição por geração em `marks`), testes novos e a correção
  de `sampled/seen` (fração de avisos, não de páginas). Tudo foi para o codador junto com o desenho do D1.
- `d16866d` (desenho do D1, `docs/gpu-contract-inventory.md` 7.4.1) e `a296323` (prova da 3.7.3 refeita, testes 16
  a 18) foram conferidos pelo planejador. O D1 foi liberado para implementação, e o diff passa pelo revisor antes
  de o usuário compilar. O código do T3a.1 espera o D1 medido.
- Revisão de `9311e7a`: a prova do T3a.1 está **fechada para o desenho**, sob as premissas (falta a implementação
  corresponder a ela e passar nos testes). O D1 foi aprovado com três ajustes: tamanho zero retorna sempre; a
  condição de caber é `size <= page_size - (address & page_mask)`; a saída do comportamento indefinido não vira
  teste portátil.
- D1 implementado (`dee6963`, doc em `de5bc3d`). O planejador reproduziu o harness e a sensibilidade. Diff com o
  revisor. Medição: draws/s com as estatísticas ligadas nos dois braços (decisão e motivos em
  `docs/gpu-contract-inventory.md` 7.4.1), no lugar da separação custo/contagem que o revisor tinha sugerido.
- A/B do D1 (7.4.1): custo −0,03% (ruído) e **zero** cruzamentos segurados no FE e no Bananza. A correção fica, a
  chave sai e a contagem fica nas estatísticas. Próximo: o codador fecha o D1 e implementa o T3a.1 (desenho
  fechado), e o diff vai ao revisor.
- Feito: `7addd24` (chave do D1 removida) e `c700e86` (T3a.1), com o estado em `6598a02`. O planejador reproduziu o
  harness e os mutantes. O diff está com o revisor. Depois dele vem a medição em casa (protocolo na resposta ao
  usuário: FE no mesmo lugar, desligado e `pop,blk` alternados, mais uma rodada `pop` com `N=1`; uma rodada do
  Bananza com `pop,blk`).
- A revisão do diff do D1 (`dee6963`) chegou depois do A/B: aprovado, sem defeito bloqueador. A correção de
  interpretação e a leitura dos contadores foram aplicadas ao 7.4.1. O comentário deslocado já tinha saído em
  `7addd24`. **O diff do T3a.1 (`c700e86`) ainda não foi revisado.**
- Rodada 3 (T3a.1 em casa): `docs/list-diag-design.md` 8.5. `pop,blk` com N=8 custa −1,3%; a conservação fecha com
  resíduo 0; o B aparece nas faixas afirmadas (limite superior); o estouro continua em 45% por rajadas. Proposta do
  planejador: T3a.2 (`blkcmp`) agora, para medir se os bytes da GPU que a aplicação sobrescreve diferem do guest; a
  junção de registros por `(núcleo, lote, bloco)` vira candidata a T3a.3, porque muda o protocolo dos slots.
- Revisão 5 (`list-diag-design.md` seção 11, linha 15): o T3a.1 não tem bloqueador. O `blkcmp` compara com o payload
  real do upload, com staging próprio e a ordem garantida por `MarkUsage`. Vêm o T3a.1b (avanço do cursor no estouro)
  e o desenho do T3a.2; o T3a.3 fica condicional.
- `5e94a57` (T3a.1b) e `8022a1d` (desenho do `blkcmp`, 3.8) foram conferidos pelo planejador (nota no topo da 3.8) e
  estão com o revisor.
- Revisão 6: o T3a.1b está encerrado. O `blkcmp` captura no início de `InlineMemoryImplementation`, com consulta pura
  (`page_table` + `IsInBounds`), porque depois do `SynchronizeBuffer` era tarde. As outras simplificações foram
  aceitas. Liberado para implementação.
- `e574de8` (`blkcmp`, versão síncrona) e `99328ab` foram conferidos pelo planejador (nota na 3.8) e estão com o revisor.
  Achado: toda submissão zera o contador de oclusão (`docs/gpu-contract-inventory.md` 7.5), o mesmo defeito que o
  Lichii do Frizti corrigiu. As fontes externas estão em `docs/future-optimizations-plan.md` 9.
- Revisão 7: o `blkcmp` foi aprovado para compilar e rodar. A interpretação obrigatória está na 3.8: uma diferença vale
  para a execução instrumentada e precisa de confirmação sem a interferência das queries. O item das queries de
  oclusão (inventário 7.5) tem testes definidos e vem depois do T3a.2.
- Rodada 4 (`list-diag-design.md` 8.6): o `blkcmp` achou substituições divergentes nos dois jogos, com floats próximos no
  FE e zeros no lugar de dados da GPU. O T3a.1b quase não mexeu no estouro (43,8%). Proposta: confirmar sem a
  interferência das queries e começar o desenho do T4.
- Revisão da rodada 4: o desenho do T4 começa agora, e a confirmação assíncrona (T3a.2b) vai em paralelo, sem ser
  condição. Há sete exigências do revisor para a assíncrona (staging diferido, payload próprio, fence física, fila
  limitada, barreiras nos dois sentidos, proteção contra todas as sobrescritas, captura na posição atual). Rascunho do
  T4: `docs/t4-coherence-fix-plan.md` (O1, grão menor no gerenciador, como candidata). Achado: `IsValid` sempre aceita.
  O codador recebe a reprodução dirigida do B no harness e o desenho do T3a.2b.
- Revisão 1 do T4 (`t4-coherence-fix-plan.md` 8; corpo alinhado em `b17a131`): O1 vira mitigação; o laço do `Gather` e o
  `UsageTracker` (T4.1) são pré-requisitos. Sequência: T4.0 (vazio pela máscara) → T4.1 → medição → decisão do usuário.
  O T4.1 vem **antes** da implementação do `blkcmp` assíncrono (o `MarkUsage` depende dele); só o desenho vai agora.
  Prompt do codador: reprodução, T4.0 e desenho do T3a.2b, em três commits.
- Feitos `46e1bd8` (reprodução: 3 `[!shouldfail]` falham como esperado), `c300b88` (T4.0, `HasWrites`) e `825c5b3`
  (desenho do T3a.2b, 3.8.9). O planejador reproduziu o harness, os mutantes e a sensibilidade do teste de borda. Achado
  W1 (um escritor por gerenciador): `gpu-contract-inventory.md` 7.6. Com o revisor.
- Revisão 2 do T4: o T4.0 foi aprovado. Os testes residuais precisam de dados da GPU em [40, 48); falta um teste
  determinístico do ABA. O `blkcmp` assíncrono tem três pendências: a coerência do staging, a vida do buffer fonte e a
  contagem no encerramento. Achado: os downloads não invalidam memória não coerente (inventário 7.7). Próximo do
  codador: corrigir os testes, desenhar o T4.1 e atualizar a 3.8.9.
- Feitos `4950781` (testes; o ponto de parada `c.before_cas` é a única mudança fora deles), `49b7156` (desenho do T4.1,
  `t4-coherence-fix-plan.md` 9) e `ccc0c92` (3.8.9 e 3.8.10: retenção do buffer fonte, encerramento, invalidação do
  staging também no síncrono). O planejador reproduziu o harness (73 casos, 70 passam e 3 falham como esperado) e os
  mutantes. Com o revisor. Proposta para depois: um commit com o contador de reordenação e a invalidação no `blkcmp`
  síncrono, e outro com o T4.1 atrás de uma chave temporária para o A/B, num build só.
- Revisão 3 do T4 (`t4-coherence-fix-plan.md` 8): os testes foram aprovados e o T4.1 entra com seis ajustes (laço
  limitado, oráculo como referência, contador de elegibilidade separado do de efeito, chave lida uma vez, `MarkUsage` com
  atenção especial). O A e o B estão liberados. A retenção da fonte no assíncrono fica para o desenho, antes do código
  dele (nota na 3.8.10).
- Feitos `379a581` (A: contador de permissão e de efeito da reordenação; invalidação do staging no `blkcmp` síncrono),
  `be1bbcb` (B: T4.1 com `EDEN_USAGE_TRACKER_OLD=1` temporária) e `d13579f` (C: 3.8.9). O planejador reproduziu o
  harness (81 casos, 78 passam e 3 falham como esperado) e os mutantes. Tirar a última página do laço do `Track` derruba
  7 casos. Ponto para o revisor: entrada do pool não achada conta como "invalidated". Com o revisor; depois, o build
  do usuário.
- Revisão de A/B/C: o B (T4.1) foi aprovado. O A precisa de uma correção: staging não achado **cancela** a
  comparação, como descarte contado, sem ler os bytes e sem entrar em compared/equal/different/invalidated. No C, ajustar
  a redação: a asserção do tick detecta mudança de contexto durante a captura, não toda violação de exclusão. Depois
  disso, o build único e as três rodadas (novo, `EDEN_USAGE_TRACKER_OLD=1`, `pop,blk,blkcmp`).
- `52e726b`: staging não achado cancela (`StagingState`, descarte `blkcmp_discard_staging`); o texto do Report e a nota
  do scheduler estão corrigidos. Conferido pelo planejador (82 casos, 79 passam e 3 falham como esperado; mutantes 6 e
  2). O build está liberado para o usuário.
- Rodada 5 (`list-diag-design.md` 8.7): o build compilou no MSVC. Com a repetição 5a2, o T4.1 dá −0,9% (ruído de ~6%
  entre rodadas iguais), sem sinal de custo. A fração reordenada varia de uma rodada para outra com o mesmo rastreador
  (10% a 21%); a primeira leitura, "o novo reordena mais", foi retirada. Revisão: "não foi demonstrada regressão
  líquida", e não "nenhum sinal de custo"; o `stage buffers` subiu de ~7,2% para ~9,5% (pendência 9.6 do T4); a tabela
  do `blkcmp` foi corrigida (343 comparações até o 1º total, 306 depois; os horários sustentam a conclusão). Próximo do
  codador: apagar a chave e fazer o contador de tamanhos e alinhamentos.
- Feitos `d5e7158` (chave removida), `1b0d10d` (contador de tamanhos, `held_shape.h`) e `ccd9e9a` (investigação da 9.6:
  `stage buffers` é o `BindHostStageBuffers`, ou seja, uniforms, storage e texture buffers, e não os vértices). O
  microbenchmark foi reproduzido pelo planejador: nas faixas grandes que não acertam o `recent`, o `Track` novo custa
  1 590-1 880 ns contra 140-270 ns do antigo; o `IsUsed` grande, 559 contra 307 ns. **Decisão do planejador:**
  implementar a correção proposta (primeira e última palavra com `PageMask`, o meio com `std::fill`, e o mesmo no
  `IsUsed`), sem contador por chamador antes. Depois, um build: correção mais contador de tamanhos, numa rodada do FE.
- `5aab322`: a correção (máscara só na primeira e na última palavra; `std::fill` e teste por palavra no meio) foi
  conferida pelo planejador. Harness com 84 casos, 81 passam e 3 falham como esperado; mutantes 6 e 2. No benchmark, o
  `Track` grande com erro no `recent` caiu para 261/101 ns (antigo 234/106) e o `IsUsed` grande para 170 ns (antigo 167).
  O diff de `d5e7158`, `1b0d10d` e `5aab322` está com o revisor; depois, a rodada do usuário.
- Rodada 6 (FE, `80fa234`): `stage buffers` voltou a ~6,7%, então a 9.6 está resolvida. O contador de tamanhos
  (`t4-coherence-fix-plan.md` 4.1) mostra 100% `Write<T>`, 100% alinhado a 4 B na cena e ~99,8% na carga, e só 17% a 8 B. O
  grão de 4 B é o candidato de O1; falta medir o custo do lado da aplicação (mais faixas) e ver o perfil do Bananza. A
  decisão entre O1 e O2 é do usuário.
- Rodada 7 (Bananza, caverna): 100% `Write<T>` de ~8 B, 100% alinhado a 4 B, 99% a 8 B, menores que 4 B em 0,04%. O grão
  de 4 B serve aos dois jogos (`t4-coherence-fix-plan.md` 4.1). Aguardando a decisão do usuário entre O1 (grão de 4 B) e
  O2.
- Revisão 5 do T4: **O1 de 4 B como mitigação experimental**, com o conserto do `Gather`, testes com o grão real e o custo
  medido (total, do escritor e da aplicação). Foram corrigidas três afirmações: "sem custo no escritor", "100%
  alinhadas" e "O2 herda o estouro do ledger". A revisão dos commits `d5e7158`, `1b0d10d`, `86aec48` e `5aab322` já
  estava respondida e aprovada. G residual, A e M continuam abertos. Próximo: o O1 com o codador.
- **Rumo novo (usuário e revisão 4, `architecture-plan.md` 5.1 e 4.1):** o próximo marco é capacidade de extensão e de
  investigação. A ordem é: O1 → **L4 mínima** com o roteiro do agente e o resumo das configurações efetivas → protótipo
  13.2 num consumidor real → L5 mínima (o reset do Bananza). O 7.7 entra cedo, como correção localizada; o 7.5 é o
  item próprio seguinte. O O1 vira a política `held_write_grain` (`legacy-64`, `experimental-4`).
- `9cd24b6`: O1 entregue pelo codador (`EDEN_DIRTY_GRAIN=4`, duas instanciações escolhidas por um `const bool`, o laço do
  `Gather` consertado, contador do `guard`, testes nos dois grãos). Ressalva: no microbenchmark, a escrita já coberta
  no caminho de 64 B ficou +1,2 ns (+13%). Conferido pelo planejador: 97 casos, 94 passam e 3 falham como esperado, nos
  três builds e nos dois grãos; mutantes 6 e 2; a condição antiga do laço derruba 2 casos no grão de 4 B. Com o revisor;
  depois, o A/B do usuário.
- Revisão 6 (`t4-coherence-fix-plan.md` 8): o mecanismo foi aprovado. O contador do `guard` bloqueia o A/B: o reset sem o
  `guard` e os slots `% 16` sem dono. A correção é um contador cumulativo, do gerenciador, ligado só com as estatísticas.
  Entram também a identidade `held_write_grain` e o apelido com erro para valor inválido. O A/B tem três braços: o pai,
  `legacy-64` e `experimental-4`. O staging foi
  coerente em 203 de 203 comparações, e as diferenças continuam. **Todas as diferenças do `blkcmp` acontecem na carga da
  cena** (nas quatro rodadas; zero em ~290 comparações na cena estável). Fora do assunto: o bug de save em `profile_manager.cpp:575-586` (pasta ilegível tratada como
  vazia e apagada; `remove_all` sem `error_code`) espera o usuário dizer de qual branch partir.

### 7.2 Contra erros difíceis de rastrear e decisões que induzem a erro (usuário, 2026-11-06)

**Regras para o planejador, o revisor e o codador:**
1. **Nada falha em silêncio.** Opção inválida, estado desconhecido, entrada não achada e descarte do diagnóstico viram
   contador, linha de log ou erro claro. Nunca um valor padrão que finge sucesso. Exemplo real: o staging não achado
   contava como "invalidated", corrigido em `52e726b`.
2. **Nada funciona por acaso.** Comportamento indefinido que "dá certo no x86" é defeito. Exemplos reais: o
   `UsageTracker` antigo, conservador só porque o deslocamento indefinido saía `~0`; e o laço do `Gather`, certo só
   porque a máscara tinha 32 bits e o grão 64.
3. **Todo teste novo tem de falhar sem a correção.** O planejador confere com uma mutação temporária, como vem fazendo.
   Teste que passa nos dois casos não protege nada.
4. **Afirmação tem grau e caminho de volta.** É **verificado** (lido no código), **medido** (de quem, quantas rodadas, que
   ruído) ou **hipótese**. Uma conclusão que caiu fica no doc como **retirada**, com o motivo; não é apagada. Exemplos reais
   de conclusões retiradas: "o rastreador novo reordena mais", "nenhum sinal de custo", "~240 comparações", "o
   `IsUsed` é conservador".
5. **Medir com método fixo e dizer o ruído.** Alinhar pelo início da cena (7.1). Uma rodada por braço é triagem, e a
   diferença entre duas rodadas iguais é "diferença observada", não "ruído estimado". Nunca escrever "sem custo"; no
   máximo "não foi demonstrada regressão líquida".
6. **O log tem de dizer o que rodou.** O commit compilado, a configuração efetiva (o resumo da L4) e cada chave
   temporária ativa. Sem isso, o planejador deduz a configuração pelo conteúdo do log, e essa dedução pode errar.
7. **Chave temporária tem data para sair**, registrada no doc do item, e é apagada depois do A/B (D1 e T4.1 foram
   apagadas assim). Uma chave esquecida vira um comportamento que ninguém lembra de testar.
8. **Uma decisão registra a evidência e o que a derrubaria.** Por exemplo: o O1 é mitigação porque as escritas medidas
   são alinhadas a 4 B nos dois jogos. Se outro jogo mostrar muitas escritas desalinhadas, a decisão volta ao O2.
9. **A ferramenta de diagnóstico declara a própria interferência.** Exemplos reais: o `Finish` do `blkcmp` zera as
   queries de oclusão; o diagnóstico mudou o agrupamento dos lotes; o contador de tamanhos roda nas threads do jogo.
10. **Uma política não esconde um conserto** (`architecture-plan.md` 5.1): ela escolhe entre comportamentos que
    funcionam.

**Armadilhas abertas, que viram itens:**
- **A versão no log está velha (verificado).** `GenerateSCMRev.cmake` gera o `scm_rev.cpp` com o `configure_file` no momento
  em que o CMake é configurado (`src/common/CMakeLists.txt:20`), não a cada compilação. Os logs das rodadas 1 a 7 diziam
  `bold-dirac-tppzm7-32e6e17` em builds de `fc22def` em diante. **Item pequeno:** gerar a revisão a cada compilação, ou
  imprimir na partida o commit lido em tempo de compilação. Vem antes da L4, porque a regra 6 depende dele.
- **Configuração efetiva:** vem com a L4 (o resumo).
- **Chaves temporárias ativas:** `EDEN_DIRTY_GRAIN` (O1, até o A/B). As outras variáveis atuais estão no inventário que a
  L4 vai fazer.

### 7.3 Revisão geral (faixa `3c5c04a..8bd291c`, 2026-11-06)

O revisor leu o conjunto: 97 commits, 51 arquivos, 43 fora de `docs/`. **Não achou corrupção nova demonstrável no
caminho padrão com tudo desligado.** Achou problemas na confiabilidade do diagnóstico, um custo permanente ainda não
isolado e lacunas em testes de integração. Os achados novos foram conferidos pelo planejador.

**Estado de cada pedaço:**

| Pedaço | Estado | O que falta |
| --- | --- | --- |
| D1 + T4.0 | validado | manter W1 e P0 explícitas |
| T4.1 + otimização | validado no harness | teste de integração `MarkUsage` → `CanReorderUpload` → submissão → `ResetUsageTracking`: upload sobre bytes usados não passa à frente, região independente continua elegível, inclusive no reset e na fronteira de submissão |
| Diagnóstico `pop`/`blk` | ferramenta de desenvolvimento | configuração inválida visível; estado por sessão; testes que não dependem da ordem; descrição fiel do custo desligado |
| `blkcmp` síncrono | ferramenta de desenvolvimento | teste do caminho **real** de staging não achado e não coerente (o caso `blkcmp [10]` chama `BlkcmpDiscard` direto; tirar o tratamento de `NotFound` do `BlkcmpCapture` não o derruba) |
| O1 | experimental | o contador foi consertado (`e58b9ff`) e a identidade `held_write_grain` existe (`ad7cee4`); falta a revisão desse diff e o A/B de três braços (pai, `legacy-64`, `experimental-4`) |
| `8ee3728` | decisão própria | ver 7.4 |

**Achados novos (verificados pelo planejador):**
1. **Estado do diagnóstico atravessa sessões.** `State()` cria um singleton permanente (`list_diag.h:179-193`). O revisor
   reproduziu: início → aviso → encerramento → início, e `registered` continuou em 1. O ledger, os limites de log e o
   estado de violação também passam de uma sessão para a outra. Exigência: estado por sessão, reiniciado com os
   produtores parados, e teste com dois jogos seguidos. **Até lá, as medições reiniciam o processo e dizem isso.**
2. **Configuração inválida parece desligada.** `ParseParts` ignora nomes desconhecidos (`list_diag.h:44-53`):
   `EDEN_LIST_DIAG=blck` vira zero e a linha `ligado` não sai. As sementes não conferem `ERANGE` (`:88`): o revisor
   reproduziu `18446744073709551616` virando `UINT64_MAX`, sem erro. Exigência: separar ausência, valor válido e erro,
   conferir o consumo da entrada e o estouro, e imprimir a configuração aplicada.
3. **Testes:**
   - os testes do singleton dependem da ordem de declaração;
   - equivalência não é sensibilidade: os casos do T4.0 que só comparam faixas passariam com o enfileiramento antigo de
     vazios, e falta um teste do trabalho eliminado;
   - os três `[!shouldfail]` ficam, identificados como defeitos conhecidos (G a 64 B e os dois residuais a 4 B).
4. **Custo com tudo desligado** (não é zero; é preciso um inventário e tirar o que der). O ponto mais frequente é a
   escrita segurada da CPU:
   - na escrita segurada: a checagem das estatísticas, a carga da flag do diagnóstico, o `DirtySource` e a escolha do grão;
   - no `InvalidateGPUCache`: um `thread_local diag_gathered` declarado fora do ramo ativo (`gpu.cpp:141`);
   - no `CachedWriteMemory`, no `InlineMemoryImplementation` e no pop: checagens das flags;
   - nas threads do split: a marca TLS gravada mesmo sem diagnóstico;
   - na estrutura: o gerenciador cresceu.
   Com as estatísticas ligadas, o contador de tamanhos acrescenta 12 incrementos atômicos por pedaço.
5. **Docs: falta consolidar o estado atual.** Cada doc ganha no topo um resumo **implementado / medido / pendente /
   retirado**, preservando o histórico abaixo. Divergências apontadas:
   - `list-diag-design.md` §§ 2 e 7 prometem layout preservado e custo zero fora do diagnóstico;
   - §§ 3.1 e 7 dizem "nenhuma espera", o que não vale para o `blkcmp` (`Finish`);
   - § 0 diz "sem ocorrência medida";
   - `t4-coherence-fix-plan.md` tem cabeçalho "sem código", e o corpo descreve o contador antigo do `guard`;
   - `gpu-contract-inventory.md` 7.7 inclui o `blkcmp` entre as leituras sem invalidação;
   - `architecture-plan.md`: o inventário de 19 variáveis é histórico, e a L4 e o `EDEN_POLICY` são desenho futuro.
6. **Contadores de campanha** (tamanhos, cruzamentos, reordenação, `guard`): cada um com finalidade, ativação e
   critério de remoção. As cópias congeladas (legado) não viram referência normativa onde o legado tem UB.

**Ordem combinada:**
1. Revisão do diff de `e58b9ff` e `ad7cee4`, e o A/B de três braços do O1.
2. Confiabilidade do diagnóstico: itens 1 a 3.
3. Teste de integração do rastreador com a reordenação.
4. O resumo de estado nos docs e o inventário do custo desligado (itens 4 a 6).
5. A L4.

A L4 não bloqueia D1 nem T4.1, e A, M e o G residual não bloqueiam correções independentes; só não podem ser declarados
resolvidos.

### 7.4 Investigação: a releitura de macro do Switch 2 (`8ee3728`)

**O que está hoje.** `6d3dd9a` ligou a releitura dos parâmetros de macro escritos pela GPU em todo jogo de Switch 2. Ela
tira as macros da frente do split (`gpu_split.cpp:102-103`), o que custa no FE (não medido). `8ee3728` voltou a releitura
a ser opt-in (`EDEN_NX2_MACRO_REFRESH=1`), e é ela que conserta o terreno do Bananza.

**Pedido do usuário:** confirmar que opt-in é mesmo o certo, e procurar uma solução mais genérica que não custe ao FE. A
solução genérica é a que o `docs/gpu-produced-data-plan.md` já aponta: só reler quando o parâmetro de macro foi de fato
produzido pela GPU depois da submissão, com o produtor identificado (política `macro_params`), sem tirar as macros da
frente em todo jogo.

**Primeiros passos (só leitura e medição, sem mudar o padrão):**
1. Ler o que `NativeMacroRefresh` relê e por que isso obriga as macros a ficarem na trás.
2. Ver se dá para saber, por draw ou por macro, que o parâmetro veio da GPU, por exemplo pelo `gpu_modified_ranges` da
   página do parâmetro.
3. Medir no FE o custo de hoje com a releitura ligada, num A/B de uma rodada por braço.

**Decisão:** fica opt-in até essa investigação.

### 8. Armadilhas

- Arquivos com CRLF (por exemplo `texture_cache/texture_cache.h`): preserve as quebras de linha.
- `pkill -f <padrão>` mata o próprio shell se o padrão estiver na linha de comando.
- O servidor do Duck912 (git.eden-emu.dev) é bloqueado na rede da sessão.
- Na frente do split nunca se consultam caches nem o scheduler, nem depois de uma espera parcial. **Exceção:** depois de um
  `DrainBack` completo, a frente pode usar o rasterizador até mandar mais trabalho (`puller.cpp:179-180`; revisão 5).
- **Protocolo de rodadas (usuário, 2026-11-06):** uma rodada de cada configuração; repetir só quando algo for
  inesperado ou precisar de confirmação. O usuário sempre para ~25 s depois de o save carregar, qualquer que seja a
  demora do emulador ou do menu. **Comparar alinhando pelo início da cena** (o primeiro relatório com mais de 40 mil
  draws/s): descartar esse relatório e usar a média dos 5 seguintes. Não filtrar por ocupação da trás. O ruído entre
  rodadas iguais já foi de ~1% (rodada 3) e de ~6% (rodada 5): dizer o ruído ao comparar.
- Os nomes dos arquivos de log que o usuário manda nem sempre dizem a configuração: confira a linha
  `[ListDiag] ligado` (no primeiro par, o "desligado_b" estava com o diagnóstico ligado).


# Anexo B: handoff do planejador até 2026-11-07 (T4.2, T4.3, L4), preservado como estava

Movido do `docs/handoff-planner.md` na revisão dos docs de 2026-11-07, que reduziu o handoff ao estado atual.

### B.1 Estado

- **Pronto e validado no Windows:**
  - D1, T4.0 e T4.1;
  - grão segurado de 4 B como padrão (`bb19cfd`, `e35e4b6`), `EDEN_DIRTY_GRAIN=64` para o legado;
  - linha de início `held_write_grain` (`12e25be`);
  - FrameStats (`9554617`, `534c146`);
  - confiabilidade do diagnóstico (`list-diag-design.md` 12: `3eee4d4`..`733ee48`, ajustes `5fa361d`, `60691bb`,
    `328f3f5`), validada no lote 2 (seção 3);
  - `tools/windows/vibeden.ps1`;
  - o fluxo do `blkcmp` extraído (`44c85cc`, `b3e24a1`, `816c7d4`): aprovado pelo revisor; build `dbf5895` no FE,
    0 de 0 elegíveis e conservação com resíduo 0, como antes (`history/planner-2026-11.md` 4). Harness: 135 casos
    (132 + 3 `[!shouldfail]`) nos 10 `run`.
- **Em curso:** T4.2, o teste de integração do rastreador com a reordenação. Pedido de desenho ao codador em
  `t4-coherence-fix-plan.md` 10, ajustado pela revisão 1 do revisor: hipóteses H1, H2a, H2b e H3, modelo de
  sincronização (não de serialização) e critérios de mutação e de `[!shouldfail]`.
- **Desenho do codador entregue** (`a217bc8`, `dc6b607`; `t4-coherence-fix-plan.md` 10.5). O planejador conferiu os
  fatos em 10.5.12. **Revisão concluída sobre `f2d6e11`: aprovado com ajustes obrigatórios em 10.5.13**, que decide
  os quatro pontos e as três perguntas do codador. Sem código nem execução nesta revisão.
- **T4.2 implementado** (codador; rebase do planejador sobre `351b775`, sem conflito, só docs no meio): `ca91193`,
  `1d3f439`, `752eb30` (código), `8d8fa7e` (harness), `b50131e` (docs, 10.6). O planejador leu o diff de produção:
  adaptadores fiéis (capturas, `Enabled()`, `FindBuffer(..., false)`, render pass só no ramo em ordem). Conferiu de
  passagem o harness novo (53 | 48 + 5, seis execuções); não refez mutações nem o `list-diag-harness` (`AGENTS.md` 2).
- **Primeiro build do usuário:** falhou em `vk_buffer_cache_base.cpp`: a instanciação explícita do `BufferCache` compila todo
  membro comum do `UploadEnv`, e o `Buffer` do Vulkan não tem `ImmediateUpload`. O planejador fez dele um template de membro
  (mecânica: só para compilar; caso mínimo reproduzido e corrigido com g++). Falta o build seguinte.
- **Revisão do diff (`4184d0e`, 10.7): não aprovada por R1–R3, todos no harness**. R1: escopo de memória ampliado como o de
  execução. R2: cobertura de faixa por várias barreiras. R3: sujeira da CPU por byte, a produção usa páginas de 4 KiB. Conferidos
  pelo planejador (`upload_reorder.cpp:251-258`, `:284`, `:298`, `:508`; `word_manager.h:164-166`). Adaptadores e receitas aceitos;
  o A/B do custo pode correr em paralelo, porque R1–R3 não tocam produção. O alvo `tests` exige `YUZU_TESTS=ON` e build explícito.
- **R1–R3 corrigidos no harness** (codador: `514437a`, `1a5d957`, `8630d3e`; 10.8): 65 casos, 60 + 5 `[!shouldfail]`; 7 dos 11
  casos novos falham no detector anterior; 21 mutações. Sem produção tocada (conferido no diff). Lido pelo planejador, não refeito.
- **A/B do custo, tentativa 1 (2026-11-07 13:19, usuário; FE): inválida.** O braço `Pai` rodou `da4273c` (build de 06/11 21:52),
  120 commits antes do `351b775` e com outro grão; o `Main` rodou `1a71222` (`grain-4`). Tempo da trás por draw (5 relatórios
  depois do início da cena): 11,024 µs contra 11,053 µs, mas a comparação mistura grão e 120 commits. Não conta. Refazer
  com o `Pai` recompilado em `351b775` (conferir pela versão no log).
- **A/B do custo, tentativa 2: válida** (`351b775` contra `1a71222`, FE, uma rodada por braço): 10,985 contra 10,957 µs/draw
  (−0,26%), draws/s +0,37%. Não foi demonstrada regressão na janela, com resolução de ~2% (`history/planner-2026-11.md`, antes da
  seção 5).
- **Revisor aprovou R1–R3** (10.9, `afeca6e`). Os cinco arquivos de produção já compilaram no MSVC: o `Main` do A/B (`1a71222`)
  foi compilado e rodou o FE.
- **Primeiro build do alvo `tests` no MSVC:** falhou em `native_shader.cpp:9761-9762` (C4389, promovido a erro por `/we4389`;
  teste antigo, nunca compilado no Windows). Corrigido pelo planejador com literais sem sinal (mecânica). Outros arquivos de
  teste podem ter falhas do mesmo tipo: o ninja parou no primeiro.
- **Marco do T4.2 vencido (2026-11-07):** `tests.exe "[upload-reorder]"` no MSVC (usuário, `29259db`): 65 casos, 60 + 5 esperados,
  5594 asserções, igual à nuvem na ordem declarada. Revisor aprovou (10.7, 10.9), A/B sem regressão demonstrada, produção
  compilada no MSVC. O `main` avançou até o `dev`, sem merge.
- **Em curso: T4.3, conserto de H1/H2a/H2b/H3.** Pedido de desenho ao codador em `t4-coherence-fix-plan.md` 11.
- **Desenho do T4.3 entregue** (`ce7277d`, `dc8e693`; 11.5): M1 (toda escrita de upload marca o destino, depois da permissão) e M2
  (barreira `TRANSFER` → `TRANSFER` no começo do `upload_cmdbuf`). Conferência do planejador e quatro pontos em 11.5.10.
- **Desenho do T4.3 aprovado com ajustes** (11.5.11, `2d4d7e7`): gate do worker, rearmado em `AllocateWorkerCommandBuffer`
  (conferido: `vk_scheduler.cpp:55`, `:352-354`, `:366-381`; o tick anda antes do envio, `:388-390`); marcar também as cópias
  reordenadas; H1-b no T4.3b; A/B de triagem e, para o aceite, repetição alternada no FE e no Bananza.
- **T4.3 implementado** (codador, no `claude/clever-mendel-4lufru`; rebase do planejador sobre `6cbaad3`, sem conflito): `57dc3b1`
  (M1), `9a78d27` (testes de M1), `482f6f6` (M2), `dd06272` (testes de M2), `7dcc7d0` (docs, 11.6), `d39cc27` (handoff). 87 casos,
  nenhum `[!shouldfail]`; 39 mutações. O planejador leu a produção: só o worker executa os chunks (`vk_scheduler.cpp:344`), o gate é
  rearmado em `AllocateWorkerCommandBuffer`, e o `MarkUsage` do OpenGL é vazio (`gl_buffer_cache.h:37`).
- **Revisor aprovou o diff do T4.3** (11.7). **A/B válido** (FE e Bananza, duas rodadas alternadas por braço): sem regressão demonstrada;
  tempo da trás por draw −1,5% no FE e −2,9% no Bananza, fração reordenada menor como previsto (`history/planner-2026-11.md`, antes da seção 5).
- **Marco do T4.3 vencido (2026-11-07):** `tests.exe "[upload-reorder]"` no MSVC (usuário, `61c20f6`): 87 casos, 6131 asserções,
  todos passam, igual à nuvem. Correção de compilação no MSVC: `61c20f6` (C5233 numa captura usada só por uma mutação). Revisor
  aprovou (11.7), A/B sem regressão demonstrada. O `main` avançou até o `dev`, sem merge.
- **Em curso: L4 mínima** (escolha do usuário). Pedido de desenho ao codador em `docs/l4-policy-design.md`.
- **CI Linux:** `ce2bac0` instala o Git antes do checkout (`history/reviewer-2026-11.md` 8). Falta a revisão do diff e uma execução
  do CI (`workflow_dispatch` ou o próximo marco).
- **Desenho da L4 entregue** (`82ef726`, `l4-policy-design.md` 5): onda 1 com `held_write_grain` e `held_write_merge`. Conferência do
  planejador e quatro pontos em 5.13 (o principal é a camada: o tipo e o resolvedor do grão estão no `core`).
- **Desenho da L4 aprovado com ajustes** (5.14, `fb3182f`): máquina em `common/policy.h`, registro e `Session()` em
  `core/policy_registry.h`, tipos do grão numa folha `core/held_write_policy.h`; D1 aceito; D2 (captura comum) declarado; A/B de um par
  no FE. `ce2bac0` aprovado no diff; o usuário prefere não disparar o CI Linux agora (o próximo marco o roda).
- **L4 onda 1 implementada** (codador, `claude/l4-wave1`; rebase do planejador sobre `12c3db1`, sem conflito): `16e9b16` (máquina,
  folha, registro, testes), `906fdcd` (grão), `fe42285` (junção, D1, D2), `2a3d17b` (anúncio e `.info`), `5a457cc` (docs, 5.15),
  `91c3e41` (handoff). 38 casos por execução, 35 mutações. O planejador leu os adaptadores (`gpu.cpp`, `held_write_merge.h`,
  `vibeden.ps1`) e conferiu as APIs de `Settings` usadas. Ponto ao revisor: `Session()` lança `std::logic_error` em erro de metadados.
- **Próximo passo:** revisor do diff; em paralelo, MSVC com `tests`, validação de 5.10 e A/B FE (`e4b5fd4` contra o `dev`).
  decisão 2). Esse é o marco que libera o `main`. Investigar à parte o ownership de `Composite`/scheduler; a variante de H2a na mesma submissão continua
  hipótese, não retirada nem reproduzida. O T4.2 não resolve essa possível corrida nem H1/H2/H3.

### B.4 Próximos passos, em ordem

1. T4.2: teste de integração do rastreador com a reordenação (`MarkUsage` → `CanReorderUpload` → submissão → reset),
   `t4-coherence-fix-plan.md` 10. Se uma hipótese se confirmar, o conserto é um item de contrato próprio, antes da L4.
2. L4 mínima (`architecture-plan.md` 5.1), começando por `held_write_grain`.
3. Desempenho do FE: o limite é a thread de trás (seção 6). Candidatos em `future-optimizations-plan.md` 9 (Lichii #412).
4. Itens de contrato abertos (seção 7): 7.5 (oclusão), A (download antigo sobre escrita mais nova), 7.7.
5. Opcional, a pedido do usuário: Ocarina of Time (`WaitIfEqual64`, classe de contrato).

### B.7 Aberto

| Item | Prioridade | Fonte |
| --- | --- | --- |
| Estudo Lichii/Ocarina: mecanismos de boot, MME, task/mesh, gráficos e desempenho comparados com código local; sem port | kernel/MME em itens próprios; task/mesh precisa de desenho estrutural; otimizações conforme critérios locais. Não importar agregadores nem ganhos relatados | `ocarina-lichii-adaptation-study.md` |
| Auditoria código/plano para Ocarina e desempenho: ABI de `WaitIfEqual64`, falhas apagadas/métricas de tentativas, progresso dos canais estacionados, queries, coerência, lifetime de descritores e fronteiras L4 | critérios locais antes dos respectivos itens; o travamento de publicação é hipótese sem reprodução. Não ampliar o marco atual nem bloquear otimizações locais por todos os problemas | `implementation-plan-audit.md` A1–A7 e tabela de sequência |
| `Composite` fora da thread que grava (ação de syncpoint; `native_video_decoder.cpp:129`, `cdma_pusher.cpp:111`): `Flush` sem trava e `TickFrame` intercalando com a gravação | hipótese, a verificar por leitura | `t4-coherence-fix-plan.md` 10.5.12 |
| Resíduo do T4.3: escritas de sombreador (storage) de submissões anteriores protegidas só pela marca e pelo `IsFree`, sem dependência de memória | hipótese declarada; fora de M1/M2 | `t4-coherence-fix-plan.md` 11.5.1 |
| H1-b: clientes de `ObtainCPUBuffer` escrevem pela GPU sem marca | proposta de item T4.3b | `t4-coherence-fix-plan.md` 11.5.5 |
| H1, H2a, H2b, H3: escritas sobre os mesmos bytes sem dependência entre o `upload_cmdbuf` e o cmdbuf principal, entre submissões e entre uploads reordenados; se o T4.1 aumentou a exposição | hipóteses; o T4.2 decide | `t4-coherence-fix-plan.md` 10.3 |
| 7.5: contador de oclusão zerado a cada submissão (o Frizti tem `e44ee5c7`) | contrato, próximo | `gpu-contract-inventory.md` 7.5 |
| A: download antigo sobre escrita pendente (o Lichii tem `f06e901a`) | contrato | `t4-coherence-fix-plan.md` 2 |
| 7.7: downloads lidos sem invalidar memória não coerente | localizada | `gpu-contract-inventory.md` 7.7 |
| Ações de fence no `SyncpointManager` capturam o `this` do `GPU::Impl` (`gpu.cpp:357-369`); a GPU é destruída antes do `Host1x` (`core.cpp:458-459`) | latente, hipótese de uso depois da destruição | `frame-stats-design.md` 8.4 |
| O log descarta em silêncio o que chega antes de `Log::Initialize` (`logging.cpp:427`); `CreateEdenPaths` (`qt_common.cpp:219`) pode perder erros | localizada | `history/coder-2026-11.md` 9.3 |
| Custo do escritor a 4 B: as trocas de transformação são contadas (`guard`), não medidas em tempo | medição | `history/planner-2026-11.md` 4.1 |
| G residual: escritas menores que 4 B ou desalinhadas | declarado | `t4-coherence-fix-plan.md` 4.1 |
| Pasta de save `0000000000000000` modificada em 07/11 00:41: um jogo pode ter gravado com ID zero | hipótese, olhar se repetir | — |
| Quatro commits de renome aprovados no diff. R1 deixou de bloquear: usuário dispensou compatibilidade com instalações antigas; aceite é instalação nova e modo portátil. C1: explicação da herança CMake imprecisa, não bloqueante | manter `PRODUCT_NAME`; validar instalação nova/portátil no Windows, sem migração. Main segue parado até o marco do T4.2, revisão do diff e build/A-B | `history/reviewer-2026-11.md` 1 |
| CI em `Release` (`51dbf40`) não rodou: só roda em `main` ou por `workflow_dispatch` | validar quando houver publicação | `history/planner-2026-11.md` 4.3 |
| Carregamento longo do Pokopia (~66 s até a cena) | não investigado, a pedido do usuário | `history/planner-2026-11.md` 4.1 |
| `gpu_accuracy: High` no Bananza: split desligado, travadas de até 1,3 s, triângulos pretos | observação, sem investigação | idem |

## Handoff do planejador até `dfd0c53`

Arquivado sem mudança em 2026-11-09 (enxugamento do handoff pelo planejador, `AGENTS.md` 10), sobre `dfd0c53`. Os títulos ganharam um nível.

## Handoff do planejador

Estado atual e ponteiros. O histórico (rodadas, revisões, prompts, os anexos A e B) está em
`docs/history/planner-2026-11.md`; consulte só quando uma dúvida concreta pedir.

### 0. Cabeçalho

- Papel: planejador. Seção 2 do `AGENTS.md` revista em 2026-11-08 (rodada única; sem recomendação de modelo). Escrito em 2026-11-07 sobre o `dev` de `xDarkWindx/Vibeden`, depois da revisão `637f0d8` da 5.2 e
  da decisão do usuário. Ponteiros atualizados pelo revisor sobre `dfbaec8` (plano 5.20, marco L4 vencido).
- `main` em `12c3db1` (marco do T4.3 mais as duas correções do CI Linux); o `dev` está à frente só com a L4 e docs.

### 1. Estado

- **Ocarina (2026-11-08, `docs/ocarina-plan.md`):** roda e toca; O0.6 (`91e913a`) mostra a abertura com a metade de cima do
  vídeo preta e congeladas ainda presentes. **S4 retirada** (as congeladas não vêm das rejeições). Pedidos abertos ao codador, nesta
  ordem: **S6** (`IADD3` imediato sem cópia de sombra, `native-shader-gaps.md`; única rejeição que sobrou, 6.144 dispatches pulados)
  e **O1e** (A/B de threads do libgav1; decodificação AV1 de 15–29 ms/quadro contra 16,7 de orçamento, hipótese). Falta
  separar a metade preta com o braço `Pai` (`fec2741`). **Atualização (O0.7/O0.8):** o `0x4a4` estava errado (corrigido em `26fa6b2`);
  a metade preta continua e o S6 provavelmente não é a causa (a mesma rejeição já existia no build bom): hipóteses H1–H6 em `ocarina-plan.md`
  O0.8, para o revisor conferir; nada foi alterado. Revisões pendentes juntas (revisor sem cota): O1c, S3/S4, S5, 7.5.11.
- **Marcos vencidos e validados no Windows** (registro no anexo B do histórico):
  - D1, T4.0, T4.1; grão segurado de 4 B como padrão (`bb19cfd`); linha `held_write_grain` (`12e25be`); FrameStats
    (`9554617`, `534c146`); confiabilidade do diagnóstico (`list-diag-design.md` 12); `tools/windows/vibeden.ps1`;
  - T4.2, teste de integração do rastreador com a reordenação (`t4-coherence-fix-plan.md` 10): H1, H2a, H2b e H3
    confirmados no modelo;
  - T4.3, conserto M1/M2 (`t4-coherence-fix-plan.md` 11): MSVC `tests.exe "[upload-reorder]"` 87 casos em `61c20f6`;
    A/B FE e Bananza alternado sem regressão demonstrada.
- **L4 onda 1: marco vencido.** Produção, R1/R2/C4388 e R3 aceitos (5.16–5.20); validações Windows de 5.17
  concluídas. `2bd7419` propaga falha da ação `tests` com log/ambiente preservados e mantém o menu aberto.
- **CI:** `12c3db1` passou nos dois jobs (execução 42410573825: Windows e Linux AppImage). O CI Linux está resolvido.
- **`main` avançado até o `dev`** no marco da L4 (sem merge).
- **Perfis do exemplo enxugados:** as validações já feitas (`pol-*`, `invalid8`, `nostats*`, `diagbad`) ficaram comentadas;
  `grain4` saiu (igual ao `base`); `legacy64` e `blkcmp64` usam `EDEN_POLICY`. O `vibeden.local.psd1` do usuário não muda
  sozinho.

#### 1.1 Plano consolidado do que falta (planejador, 2026-11-08, `dev` em `6090990`)

Conferido no código: **S6 não feito** (`0x810` fora de `register_pressure.h`); **S9 só tem as famílias 1–3** (`9b00ca8`,
`3195874`, `37381db`; `852f0f9`; `7c0f97d`) sem relato de entrega nem revisão; **O1g entregue** (`5849f24`, `1f9ee8c`,
`c364262`), padrão `gav1`, Windows pendente; S7 bloqueado (faltam os dumps de `9657d6d`).

| Ordem | Dono | Item | Critério de saída |
| --- | --- | --- | --- |
| 1 | usuário | Build Windows do `dev` atual: `tests.exe "[native-shader]" "[nx2-audio]" "[native-av1]" "[upload-reorder]"`, Ocarina até o título | MSVC compila o que a nuvem não compila (O1c, O1g, K1, A3/A4); contagens batem |
| 2 | usuário | A/B O1g (A gav1, B ffmpeg/Cpu, C ffmpeg/Gpu, `O1g.1`) no vídeo do Ocarina e do Bananza; guardar `logs -Pack` | decode ms/janela, p99, imagem; C deve cair em gav1 com o pacote atual |
| 3 | usuário | Rodar o vídeo do Ocarina com `EDEN_NX2_VDEC_EOS_RELEASE_NOW=1` no Bananza (mesmo laço de imagem ociosa) | decide se a chave pode virar política (mudança de padrão, AGENTS 4) |
| 4 | codador A | **S6** (`0x810`/`0x210` em `register_pressure.h`, teste no IR com a palavra do log, mutação) | log do Ocarina sem `native register shadowing mode` |
| 5 | codador A | **S9 famílias restantes**, uma por commit, cada uma com `native-lowering-diff` antes/depois: RED F32 global + shift com sinal, UMax32 global, mínimos de warp com sinal, F2IP U8, shifts de 64 bits, CALL.REL.NOINC, USEL/UPn, UBREV/UFLO/UPOPC; relato S9.1 com os números dos 135 | N de 135 aceitos sobe; FE/Bananza/Pokopia abrem |
| 6 | codador A | Famílias que o S8 lista fora do PR #87: IPA (50), comparação inteira estendida (23), `0x81a` (21), swizzled add (5) | vêm do Eglantine por família, mesmo critério do 5 |
| 7 | revisor | Fila junta: O1c, S3/S4/S5 (deltas), S6, S9 (1–3 e o que vier), 7.5.11, K1/A3/A4 no build, O1g | pareceres no `review-queue` |
| 8 | codador B | 7.5 pesado (7.5.7 + 7.5.9) só depois do revisor aceitar 7.5.11 | — |
| 9 | planejador | **S7/metade preta:** assim que o S6 e o S9 entrarem, nova rodada; se ainda preta, pedir chave temporária que grave também programa traduzido (S7, opção 2) e o dump de `9657d6d`; ou o vídeo no build do Fritchii/Eglantine como referência (O0.12) | primeira divergência (AGENTS 8) |
| 10 | planejador | Depois que o jogo passar do título: O2 (K2, macros >0x1000), O4 (G1 task/mesh só se o corpus mostrar; G2 warp 32; G3 clear/query) | decide pelo log, não por antecipação |

**Atualização (parecer do revisor sobre `9d03166`, `history/review-queue-2026-11-08.md`, `bfb7e65`):** lote 1 (S5 B2, S3 B1, O1c B1/B2)
encerrado; S9 famílias 1/2 aprovadas; O1g backend aprovado. **Dois [B] abertos, ambos conferidos no código pelo planejador:**
S9-B1 (ALD de 2 a 4 componentes atravessando quartets: `register_pressure.h:110-115` reescreve só a base, o consumidor em
`lower_to_maxwell.h:2729-2753` emite faixa consecutiva) e O1g-B1 (`native_av1.cpp:102-106,131-135` exigem dav1d e hw config
em qualquer pacote; `externals/ffmpeg/CMakeLists.txt:184-188,269-276` só promete no Takoroka). Decisão do planejador: S9-B1 se fecha
**recusando** com `valid = false` a faixa de `count > 1` que cruza fronteira de quartet com algum registrador acima da reserva
(aceitação contígua fica para depois); O1g-B1 vincula a exigência a uma definição do CMake posta só quando o pacote AV1 é
selecionado. Prompt ao codador enviado; retorno ao revisor só desses dois deltas. Windows consolidado continua como na lista acima.

**Metade preta (O0.13, 2026-11-08):** bisseção exata pelo usuário, `85d624a` inteira, `1ea4676` preta; o único efeito é aceitar o
`0x4a4`, então os três programas do S7 rodando causam a faixa. Pedido ao usuário: os `.bin` de `user\dump` gravados pelo `85d624a`
(nomes em O0.13). **Recebidos e lidos (O0.13.1, O0.13.2):** a `0x4a4` coincide com o Eglantine; a faixa é só no vídeo; o S7
vai ao codador (prompt com `f5cb965`) depois dos deltas S9-B1/O1g-B1, partindo do que os programas leem e escrevem (E1 layout, E2
coerência, E3 tradução).

**S7 (2026-11-08):** S7.1 sem divergência (`615b5cc`); decisão em `ocarina-plan.md` O0.13.5: pedido **O1h** (pular programa nativo
por hash, diagnóstico; **liberado** em paralelo às capturas, O0.13.7) para saber qual dos três escreve a faixa, antes de qualquer contrato de coerência (E2). Ordem do codador:
deltas S9-B1/O1g-B1 (se ainda abertos), O1h, S6, IPA, `0x81a`, `0xb07` (O0.13.4).

**Metade preta resolvida quanto à causa (O0.13.10):** teto de 8 MiB do binding de ponteiro nativo (`storage_buffer_size.h:17`),
confirmado com 32 MiB no braço Pai. O1h cancelado. **Contrato 7.9 fechado em 7.9.2** (`0425dac`; B1/B2 do parecer `7c008dc` aceitos), para um segundo codador. S7.1 rebaixado (O0.13.11; sonda só volta corrigida). Cena 3D: codador
faz S6 e depois **S10** (`native-shader-gaps.md`: IPA, `0x81a`, `0xb07`, handle uniforme, swizzled add), parando a cada duas famílias.

**S10.1 entregue (2026-11-09):** S6 `bffb524`, IPA `6b10273`, SGXT/`0x81a` `2984bc2`; corpus de 85 programas: aceitos 4 → 22
(referência 68). A IPA mexe no IR comum e no backend SPIR-V (centroid), então muda tradução também em FE/Bananza/Pokopia: pede
revisão localizada com esse foco e conferência visual nos três. Famílias 3–5 (`0xb07`, handle uniforme, swizzled add) esperam a
rodada Windows. 7.9.2 com o codador B.

**2026-11-09, tarde:** 7.9.3 entregue (`4eb1959`, relato `7e728a5`); S10.2 pedido (`62a8f86`): todas as famílias restantes numa entrega,
critério de saída em `native-shader-gaps.md` S10.2. Revisor: diff de S10.1 e 7.9.3 em paralelo. Windows só depois do S10.3, num lote.

**Parecer `f6130ee` (2026-11-09):** SGXT aprovado. [B] S10-B1 (`rescaling_pass.cpp:60,87` perde o centroid de PositionX/Y com escala
de resolução): vai ao codador A **dentro do S10.2**, primeiro commit, por ser o mesmo código. [B] 7.9-C1/C2: decisão em
`gpu-contract-inventory.md` 7.9.5, ao codador B. Revisor recebe só os deltas.

**2026-11-09, noite:** queda do driver ao compilar a cena do Ocarina, provável HMMA inline gigante (O0.15, O0.15.2): **S11 liberado**.
Parecer `a13ac77`: 7.9-C1/C2 encerrados; [B] S10-B1 (segue: segunda SHFL vê `0xDEADBEEF`, afeta Maxwell legado com escala),
S10-B2 (TEX: R19/R20 contra R20/R21), S10-B3 (H_AND na ordem errada) aceitos. Ordem ao codador: S10-B1, S11, S10-B2, S10-B3, uma
entrega com um commit cada.

**S11 em curso sem desenho prévio** (o codador começou antes de `docs/hmma-design.md`, `394b98a`): a revisão do diff do S11 confere contra
o desenho (exatidão pela ordem das somas, HMMA com guarda expandido, subgrupo de 32, sal do tradutor) e o que divergir vira delta.

**Pausa do usuário (2026-11-09, manhã). Estado para retomar:**
- Em curso com codadores: S11 + S10-B1/B2/B3 (tradutor; `hmma-design.md`). Pedidos prontos sem dono ainda: V1 e C1 (`game-notes.md`),
  S12 (`native-shader-gaps.md`, anexar `dump_jogos.zip`).
- Revisão de vídeo inteira decidida pelo usuário: `video-plan.md`. Próximo do planejador: desenho "fim de vídeo e reinício" (V-d, V-e, V-f)
  depois da rodada do Bananza no tutorial (com e sem `EOS_RELEASE_NOW`, `Service.AM:Debug`), e o banco de prova do serviço na nuvem.
- Rodada Windows quando o lote fechar: Ocarina (abertura, floresta, sem queda), Mario Tennis e Kirby (passam do vídeo), StarFox (passa do
  `LDSMAX`), FE/Bananza abrindo; A/B do 7.9 ainda pendente.

**Regras para não sobrepor erros:** S6 e S9 mexem em `lower_to_maxwell.h`/`register_pressure.h`: um codador só nesse
arquivo por vez; O1g (vídeo) e 7.5 (GPU) não tocam nele. Nenhuma chave de O1g/EOS vira padrão sem o A/B do item 2/3.
**Riscos:** (a) S9 sem relato/revisão acumula tradução não validada num tradutor compartilhado: exigir S9.1 antes da
família 4; (b) aceitar ≠ traduzir certo (lição do `0x4a4`): teste com valores que distingam operandos; (c) a metade
preta pode ser shader traduzido errado e não rejeição: o item 9 é o que a mostra.

### 2. Leitura para continuar

`AGENTS.md`; este arquivo; a linha da tarefa em `AGENTS.md` 9. Para a L4: `l4-policy-design.md` 5.14 (contrato), 5.15
(entrega) e 5.16 (revisão).

### 3. Próximos passos, em ordem

**Pausa combinada com o usuário (2026-11-08):** nada novo entra até (a) o codador corrigir o S5 (operando do imediato
no `0x424`, causa provável do roxo e da metade preta, O0.6) e o Windows confirmar, e (b) o revisor voltar e fechar a fila
abaixo, para não sobrepor erros. Se o S5 corrigido não restaurar a abertura, o planejador reverte `1ea4676` e `17f8e3f`
e separa os dois no braço `Pai`.

**Revisões feitas (2026-11-08, `history/review-queue-2026-11-08.md`):** O1c ajustar (B1 lifetime dos streams, B2 runner);
S3 ajustar (B1 par UR62:UR63); S4 aprovado; S5: `0x4a4` corrigido aprovado, reserva ajustar (B2 cobertura); lote mecânico
aprovado. Falta o delta do 7.5 (7.5.11 → 7.5.12).

**Ocarina, metade preta:** a reserva foi descartada (O0.11, braço `ccbfeed` no `tempo`); a causa está nos três shaders que
agora passam do `0x4a4`. O codador recebeu antes os bloqueantes (S5 B2 primeiro); a investigação com os programas
gravados em `user/dump` (O0.11) vai para ele quando o usuário enviar o zip.

**Ocarina, cena do jogo:** S8 (diferencial: nosso tradutor aceita 0 de 135, Eglantine 93, Fritchii 91); S9 pedido
(pacote do PR #87 do Fritchii `c9ebb5c3`, por família). Depois, IPA e o resto do Eglantine.

**Vídeo:** O1g (AV1 pelo FFmpeg com dav1d/hardware, como os forks) pedido a um segundo codador em paralelo com o S9
(`ocarina-plan.md` O1g.0); padrão só muda depois do A/B.

**Depois da fila:** S6 e O1e (codador), o 7.5 pesado quando o revisor aceitar 7.5.11, e a rodada Windows pendente do
K1/A3/A4 (`tests ~[.]`, Bananza `cmd`, A/B FE `cmd` desligado contra `489357f`).

1. **Entregues (2026-11-08):** K1 (`a140e7d`, O1.3) e a correção B1/B2 do A3/A4 (`b1b304d`, 13.19). Pendentes: revisão dos
   dois diffs e o build Windows (testes, Ocarina, Bananza `cmd`, A/B FE `cmd` desligado contra `489357f`).
2. **7.5:** 7.5.9 revisto em 7.5.10 (B1 ordem com publicação cedo; B2 gatilho do progresso); resposta em 7.5.11, delta ao
   revisor. K1 (O1.4) e A3/A4 (13.20) aprovados no diff. O codador
   retoma 7.5.7 + 7.5.9 quando o revisor aceitar. Enquanto isso, o codador faz o S2 (`native-shader-gaps.md` S2.2).
3. **Ocarina:** K1 validado em jogo (O0.2: passou do aborto); agora espera `auddmg:u`, registrado vazio em `dca637e`. O1c entregue
   (`3798531`, `d4798f2`: `auddmg:u` e `audsmx:u` por adaptação própria, O1c.1); **o Ocarina roda** (O0.3); congeladas
   periódicas por shader rejeitado ~500 vezes/s: S3 (`0x8a5`) e S4 (não retraduzir rejeitado) pedidos ao codador.
4. **Codador:** K1 assim que o revisor responder e o desenho fechar (O0.1: o Ocarina aborta com `ResultInvalidEnumValue`,
   o erro do tipo 3), interrompendo o A3/A4 num ponto de commit; depois volta ao A3/A4 e então o 7.5 pesado.
5. Ocarina O2/O4 conforme o O0; depois a primeira fatia da pipeline (`architecture-plan.md` 5.2.2, item 4).
6. Ensaios LTO/SMT continuam adiados para os ajustes finais (decisão do usuário).

### 4. Proposta do usuário (2026-11-07): decidida, ver `architecture-plan.md` 5.2

Reimplementar a thread de trás, o gargalo do FE, logo depois da arquitetura básica funcional, incluindo os locks dos
caches. Fatos que a decisão precisa usar (graus nos docs citados):
- O FE é limitado pela trás: 10,85 µs por draw, ~83% ocupada, ~3.740 draws por quadro, 20,5 FPS; para 30 FPS, −28%
  de trabalho por quadro (medido, seção 5 abaixo e `back-thread-split-plan.md`, resumo).
- Locks (medido no eden-fefw, 1.12, `back-thread-split-plan.md` 3.8 e 3.13): o lock do draw fica seguro 44-47% do
  tempo; esperar e soltar custam ~7% da trás; ~135-140 mil `OnCPUWrite`/s das threads do jogo pegam o
  `buffer_cache.mutex`. A revisão 5.2 corrigiu "só para consultar": há também alteração de rastreio e invalidações.
  Pegar o lock antes (F) só mudou o custo de lugar. O item L nunca foi medido. Os números são de antes do Vibeden:
  refazer com `EDEN_BACK_THREAD_STATS=1`.
- Nenhuma opção estrutural sozinha leva o pior ponto a 30 (`back-thread-phase3-design.md` 5); B exige o pacote de draw
  com registradores **e** memória por posição do consumidor (`future-optimizations-plan.md` 2), que é o contrato que o
  protótipo 13.2 começa.
- `architecture-plan.md` 6 agora preserva split/dono nas primeiras fatias e remete à 5.2 para a substituição gradual,
  condicionada aos contratos; o desenho da troca de dono continua aberto.
- **Complemento do usuário (2026-11-07):** a pipeline reescrita deve ficar desacoplada da arquitetura e do código
  legados, depois de tudo testado. Leitura do planejador, a discutir: desacoplar do código legado, não dos contratos
  (`architecture-plan.md` 2.2 e 2.3); o caminho novo convive com o antigo, escolhido por política da L4. A revisão
  5.2 aceita o legado como referência diferencial, com testes independentes para os defeitos conhecidos; ele não
  é prova de correção. Critérios para retirar cada fatia em 5.2.2.
- **Ferramenta candidata:** o servidor de depuração do Eglantine (`docs/nx2/debug-mcp.md` no `nx2`, porte do Lichii
  #111/#184; `future-optimizations-plan.md` 9). A captura de frame com manifesto e o profiler por amostragem da `GPUBack`
  serviriam de evidência diferencial e medida para a reescrita. O Vibeden não tem nenhuma das peças (conferido por
  grep). Perfil pode começar com ferramentas existentes; captura que altera sincronização é item de contrato.

### 5. Decisões vigentes

| Decisão | Evidência | O que a derrubaria | Fonte |
| --- | --- | --- | --- |
| Grão segurado de 4 B como padrão; 64 B por `EDEN_DIRTY_GRAIN=64` | FE −0,3% em draws/s; tempo da trás por draw: FE +0,2%, Bananza +1,6%, Pokopia +1,1%; FPS igual; `blkcmp` a 4 B sem faixa em risco nos dois jogos | perda acima de 5% num jogo; perda de bytes a 4 B | `history/planner-2026-11.md` 4.1 |
| O 4 B é mitigação, não coerência exata | G abaixo de 4 B ou desalinhado continua; `blkcmp` amostra 1/8 e tem `notice_overflow` alto | — | `t4-coherence-fix-plan.md` 4.1 |
| Para levar o padrão além do `dev` com afirmação de custo no Bananza, falta um método que resolva 5% em draws/s | variação de 4,7% a 15,7% entre rodadas iguais | o tempo por draw já resolve a trás; falta o custo do escritor | idem |
| D1, T4.0, T4.1 sempre ligados | correções de bug e UB; harness; A/B | regressão medida acima do orçamento | `t4-coherence-fix-plan.md` 9 |
| Releitura de macro do Switch 2 continua opt-in | custo no FE; conserta o terreno do Bananza | solução genérica | `history/planner-2026-11.md`, Anexo A 7.4 |
| Medir em `Release`, nos dois braços | `RelWithDebInfo` fica fora das opções do projeto (`/Ob1`, link incremental) e usa outro `sirit` | — | `src/CMakeLists.txt:139-148`, `CMakeLists.txt:235` |
| Rumo depois da L4: base por caminho, A3/A4 juntos num consumidor real, pacote de draw na mesma thread antes de concorrência; filtro de páginas e servidor de depuração completo opcionais; HLE de macro por identidade do programa, com equivalência de efeitos | revisão `637f0d8`, premissas conferidas no código, decisão do usuário | perfil novo com o limite fora da trás; ensaio B1/B2 que mude a meta | `architecture-plan.md` 5.2 |
| Fluxo por efeito da mudança e lotes | acordo com usuário e revisor | — | `AGENTS.md` 2 |
| Testar só com algo a ver, chance real de erro ou degradação; harness só da área tocada; revisor não repete execução sem suspeita; Windows em lote, jogo e A/B só quando o caminho pode mudar | decisão do usuário (2026-11-08) | um erro que só um teste dispensado teria pego | `AGENTS.md` 2 |
| Desenho de contrato em rodada única: revisor rotula [B]/[D]; planejador fecha no doc; volta ao revisor só o delta (contestação de [B] ou mecanismo/dono/contrato/escopo novo); prompt aponta para o commit do fechamento sem repetir o doc; sem recomendação de modelo/esforço | decisão do usuário (2026-11-08); histórico: a revisão de desenho já era de uma rodada (10.5.13, 11.5.11, 5.14, 7.7.5); as passagens a mais vieram da revisão do pedido (T4.2), da conferência separada, da classe errada (7.7.1) e das rodadas de diff (L4 R1–R3) | um erro de desenho que só apareça no diff e custe mais que a rodada economizada, de forma repetida | `AGENTS.md` 2 e 10 |

### 5.1 Fatos medidos que orientam o trabalho

- **FE é limitado pela thread de trás, não pela GPU:**
  - 5700X com RTX: 10,85 µs por draw e 20,5 FPS;
  - 5800X3D com RX 9070 XT: 10,36 µs e 21,5 FPS. A GPU muito mais forte rendeu os mesmos 5% da CPU;
  - nos dois, a trás fica ~83% ocupada, então ~17% do tempo é espera;
  - o quadro custa `draws por quadro × tempo por draw ÷ busy`.
- O CSV de quadros bate com a contagem de `queued for display` do log, com diferença de até 0,01 FPS.
- O `semtitulo` no CSV vem de carregar o jogo pelo arquivo `main`, que não tem NACP (`Failed to read title for ROM!`,
  `core.cpp:366`). O ID aparece em `Loading ... program (<id>)`.

### 6. Aberto

| Item | Prioridade | Fonte |
| --- | --- | --- |
| Dono do `Composite` (marco vencido; o `main` avança junto com o S1 validado): ações de syncpoint executam `Composite`/`TickFrame` fora da thread da GPU (vídeo/VIC); pool e scheduler sem trava | passo 1 entregue, validado no Windows (7.8.3) e aprovado (7.8.4, deixas D1–D4; D3: `RecordOwner` também roda por draw, custo entra na próxima medição conjunta); fica como hipótese com aviso sempre ligado; conserto vira contrato se houver divergência | `gpu-contract-inventory.md` 7.8 |
| S1: `RED` com tipo ≠ U32 (dispatch de compute do FE pulado) | entregue (`4eb543a`, S1.1); B1 do revisor (S1.3, S32 INC/DEC) corrigido pelo planejador em `29f34a6` (S1.4); Windows validado (S1.5); revisão do delta aprovada (`dc97953`); **marco: `main` avançado com 7.8 e S1** (`tests.exe [red-type]`, FE na cena dos ~70 s) | `native-shader-gaps.md` S1 |
| T1: **fechado** (T1.9: suíte completa 772/769 + 3 `[!shouldfail]`, 0 falhas); marco vencido, `main` avançado | — | `test-suite-health.md` T1.9 |
| G4 `[udp-local]`: servidor falso em loopback (`bbe242c`), sem confirmação no Windows | **baixa** (decisão do usuário: fora do trabalho de GPU) | `test-suite-health.md` T1.7–T1.8 |
| `tools/svc_generator.py` fora de sincronia com `svc.cpp`/`svc.h` (~2.500 linhas de diferença; imprime listas cruas no `.h`): regenerar apagaria edições manuais | baixa; registrar ao mexer em SVC | `ocarina-plan.md` O1.2 |
| Riscos sem defeito observado: `UpdatePagesCachedBatch` funde faixas sobrepostas; `registered_processes` vazio sem guarda | baixa | `test-suite-health.md` T1.1 |
| S2: `INC`/`DEC` inteiros de `RED`/`ATOM` viram leitura no recompilador Maxwell (silencioso) | baixa; o backend SPIR-V já tem `GlobalAtomicInc/Dec32` com laço CAS: candidato e conferências em S2.1, pronto para virar pedido localizado | `native-shader-gaps.md` S2.1 |
| Leituras de memória de dispositivo não mapeada (`device_memory_manager.inc:514`, faixas de 17 páginas parcialmente mapeadas) durante o jogo, FE e Bananza, nos dois braços do 7.7 | investigar depois; preexistente | zips `...232922`, `...235302` |
| Bananza: depois do vídeo, o jogo devolve a imagem ociosa ~41 mil vezes/s até sair (`native_video_decoder.cpp:728-741`, 1,36 milhão em 33 s), cada uma chama `PumpOutput`: CPU gasta numa thread de serviço, custo não medido | investigar depois (desempenho) | zip `...235302` |
| Bananza: avisos `Native channel suspended/resumed` | **feito** em `87a0289` (16 primeiros e 1 a cada 4096, com total); só compila no Windows | zip `...235302` |
| 7.5: contador de oclusão zerado a cada submissão | **adiado** (7.5.4): a investigação 7.5.3 pede um mecanismo novo grande; antes, um diagnóstico localizado conta zeramentos com query aberta e reports de amostras nos três jogos. Com 0, prioridade baixa; com > 0, 7.5.3 vai ao revisor como delta | `gpu-contract-inventory.md` 7.5.3–7.5.4 |
| A: download antigo sobre escrita pendente (Lichii `f06e901a`, Eglantine `fe2cd8be2`) | contrato | `t4-coherence-fix-plan.md` 2 |
| H1-b: clientes de `ObtainCPUBuffer` escrevem pela GPU sem marca | proposta de item T4.3b | `t4-coherence-fix-plan.md` 11.5.5 |
| Resíduo do T4.3: escritas de storage de submissões anteriores protegidas só pela marca e pelo `IsFree` | hipótese declarada | `t4-coherence-fix-plan.md` 11.5.1 |
| `Composite` fora da thread que grava (`native_video_decoder.cpp:129`, `cdma_pusher.cpp:111`): `Flush` sem trava e `TickFrame` intercalando com a gravação. O Eglantine `23457ccf7` consertou um crash da mesma família | hipótese, a verificar por leitura; precondição de qualquer mudança no dono do scheduler | `t4-coherence-fix-plan.md` 10.5.12, `future-optimizations-plan.md` 9 |
| Ações de fence no `SyncpointManager` capturam o `this` do `GPU::Impl` (o `Composite` registrado em `gpu.cpp:435` descarta o handle); a GPU é destruída antes do `Host1x` (`core.cpp:462-463`). Leitura de 2026-11-08: serviços e núcleos param antes (`core.cpp:452-456`), então a janela parece fechada; conserto natural seria o `~Impl` desregistrar as ações | latente, hipótese | `frame-stats-design.md` 8.4 |
| O log descarta em silêncio o que chega antes de `Log::Initialize` (`logging.cpp:427`) | localizada | `history/coder-2026-11.md` 9.3 |
| Custo do escritor a 4 B: trocas de transformação contadas (`guard`), não medidas em tempo | medição | `history/planner-2026-11.md` 4.1 |
| G residual: escritas menores que 4 B ou desalinhadas | declarado | `t4-coherence-fix-plan.md` 4.1 |
| Auditoria código/plano para Ocarina e desempenho (A1–A7) e estudo Lichii | critérios locais antes dos itens; sem port | `implementation-plan-audit.md`, `ocarina-lichii-adaptation-study.md` |
| Renome: validar instalação nova e modo portátil no Windows, sem migração (C1 não bloqueia) | validação do usuário | `history/reviewer-2026-11.md` 1 |
| `EDEN_CPU_WRITE_PAGES` ainda no código, rejeitado | remoção mecânica | `l4-policy-design.md` |
| Pasta de save `0000000000000000` modificada em 07/11 00:41 | hipótese, olhar se repetir | — |
| Carregamento longo do Pokopia (~66 s até a cena) | não investigado, a pedido do usuário | `history/planner-2026-11.md` 4.1 |
| `gpu_accuracy: High` no Bananza: split desligado, travadas de até 1,3 s, triângulos pretos | observação | idem |

### 7. Retirado (recente; o resto em `history/planner-2026-11.md` 8)

| Conclusão | Por que caiu |
| --- | --- |
| "O grão de 4 B custa −6,9% no FE" | não se repetiu em rodadas alternadas (−0,3%) |
| "O 4 B piora p99 e 1% low no Bananza" | rodadas curtas; nas longas, iguais |
| "O `semtitulo` vem da ordem de encerramento" | vem de carregar pelo `main`, sem NACP |
| "O `PerfStats` não é alimentado no FE" | o compositor chama `EndSystemFrame` (`nvdisp_disp0.cpp:104`) |
| "H1, H2a, H2b e H3 abertos, o T4.2 decide" (ainda listado no Aberto até 2026-11-07) | o T4.2 os confirmou no modelo e o T4.3 os consertou (M1/M2) |
| "A contaminação entre sessões do diagnóstico é impossível por construção" | `gpu.cpp:192-195` chamava `State()` três vezes; resolvido pelo vínculo de sessão |

### 8. Armadilhas

- A linha de versão do log é gerada na configuração do CMake; o `vibeden.ps1` reconfigura a cada build.
- O `vibeden.ps1` roda de uma cópia fora das árvores (`E:\GitRepos\vibeden-tools`), para sobreviver a um checkout.
- Perfis novos do exemplo não chegam sozinhos ao `vibeden.local.psd1` do usuário.
- O clone da sessão pode vir raso: `git fetch --unshallow origin dev` antes de procurar um SHA dos docs.
- `vibeden.ps1 tests` usa `TestBuildDir`/`TestFilter` do config; um `vibeden.local.psd1` antigo não os tem e cai nos
  padrões (`build-tests`, todos os testes): acrescentar `TestFilter`.
- A primeira partida de uma build nova, ou num PC novo, compila shaders: compare a segunda.

### 9. Como verificar

`AGENTS.md` 6. Esperado hoje: list-diag 135 casos (132 + 3 `[!shouldfail]`) em cada um dos 10 `run`; uploads 87 casos,
nenhum `[!shouldfail]`; L4 38 casos por execução pura, 15 processos isolados, 35 mutações.
