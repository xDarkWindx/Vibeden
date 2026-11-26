# Plano

O que vem agora, em que ordem e com quem. É o lugar único da **ordem**; o **estado** de cada item fica no quadro do doc
dele (`README.md` diz qual). Dono: o planejador, que o reescreve (não acrescenta) a cada mudança de ordem.

Atualizado: 2026-11-26 · `dev` no commit deste arquivo · `main` em `76f1eb3b` (base nova, 2026-11-26).

## 1. Ordem agora

**Marco: o Ocarina a ~60 FPS (16,7 ms) embaixo da sacada**, sem caminho por jogo; hoje ~31 ms (`draw-path-plan.md`
32.221). FE, Bananza e Pokopia não podem piorar (`perf-ledger.md`). **Programa estrutural primeiro** (usuário,
2026-11-26): forma das threads, travas, memória e ciclo de vida; os cortes de 1 a 2 ms ficam para depois dele. **Ordem por causa e
consequência:** primeiro o chão (E0, E1), depois a fundação de memória (E5), as pontas do pipe (E3 na entrada, E4
na saída) e por último o meio (E2). O que cada fase move, a previsão, a régua e o que a derruba:
`critical-path-study.md` 10.2 e 10.3.

| # | O quê | Estado e próximo passo | Com quem | Onde |
| --- | --- | --- | --- | --- |
| 1 | **E0: capturas do estudo 3** (Ocarina embaixo da sacada; nós, Fritchii v6.2 e Lichii; pilhas e trocas de contexto) | `aberto`; ETL e perfil de CPU com o usuário (pedem admin), `medio` e tetos com o testador; dá o peso de cada fase, a base de medida e a linha de corte de E2 | usuário e testador | `critical-path-study.md` 9.1; `handoff-tester.md` 1 |
| 2 | **E1: ciclo de vida com um dono e quatro fases, e a poda das políticas decididas** | `desenho fechado` (`critical-path-study.md` 10.7, fecha 10.6 e aposenta `antigo`); pronto para subagentes de código e pré-revisão (`inbox/coder.md`) | planejador (subagentes + pré-revisão), depois revisor | `critical-path-study.md` 10.2, 10.7 |
| 3 | **E5: coerência de páginas fora da trava do cache de buffers**, a fundação (mapa plano por página lido sem trava, `OnCPUWrite` e `GetFlushArea` sem a trava, proteção seletiva) | `aberto`; desenho do Neon depois de E1 (contrato: rodada única de revisão) | Neon | `critical-path-study.md` 10.2 |
| 4 | **E3: frente e trás sem fila no corte de lista** (espera só com escrita da GPU em voo, mesh indireto) | `aberto`; depois de E5 (os bits de página sem trava) | Neon | `critical-path-study.md` 10.2 |
| 5 | **E4: leitura de volta em lote e com idade** (a idade no mapa de E5) | `aberto`; depois de E3 | Neon | `critical-path-study.md` 10.2 |
| 6 | **E2: trás e render equilibradas**, o eixo do programa (pacote imutável por draw; descritores, parâmetros e gravação na render sem ela tocar no cache de buffers; uma tomada da trava; sem o espelho do `Maxwell3D`; catch-ups postados) | `aberto`; por último, no terreno limpo: desenho curto depois de E4, experimento desligado por padrão | Neon, depois planejador (subagentes) | `critical-path-study.md` 10.2 |
| 7 | Cortes de 1 a 2 ms pelo perfil; por último, PGO (SL-0) | `parado`; retoma ao fim do programa | — | seção 4; `windows-pending.md` |

## 2. Em foco

Até três itens. O desenho de um item em foco pode morar aqui enquanto é decidido; quando fecha, desce para o doc da
área e aqui fica só a linha da seção 1.

- **E0:** perfil de CPU e ETL com o usuário (pedem admin); `medio` e tetos com o testador; a leitura (9.2) fecha a
  linha de corte de E2.
- **Tetos:** sonda limpa `diag_ceiling=early-no-flush` (E4) em curso com subagente; teto de E5 direto pelo ETL de E0
  (sem sonda suja que desliga upload); os tetos de E3 (FE com `gpu_written_lists=off`) e de E2 (Ocarina com
  `diag_skip=draws`) saem já na sessão de E0 (`critical-path-study.md` 10.3).
- **E1:** desenho fechado em `critical-path-study.md` 10.7 (4 fases com `CpuManager::Shutdown` na Fase 1,
  `SyncpointManager::CancelWaits`/`ClearPendingActions`, `ClearFrontBack`/`ClearRender`, `PresentManager::WaitPresent`
  + `Stop` na Fase 4; poda 45 → 24 políticas mantendo `held_write_answer` até E5 e aposentando `antigo`); pronto para o
  planejador despachar subagentes (`inbox/coder.md`).

## 3. Esperando

| De quem | O quê | Onde |
| --- | --- | --- |
| Codador (subagente) | (1) Sonda de teto limpa `diag_ceiling=early-no-flush` (em curso); (2) **E1** (Parte A + Parte B, desenho fechado `critical-path-study.md` 10.7); pré-revisão do planejador | `inbox/coder.md` |
| Neon | Desenho de **E5** (mapa plano por página fora da trava de `BufferCache`) | `critical-path-study.md` 10.2 |
| Revisor | Sem desenho aberto; próximas revisões serão os diffs de `diag_ceiling` e E1 (DS-1 revisado em `f88febe`) | `inbox/reviewer.md` |
| Testador | `medio` de E0, tetos do FE e do Ocarina, contador do D1 (sem admin: sem perfil de CPU nem ETL) | `handoff-tester.md`; `windows-pending.md` |
| Usuário (no PC, com admin) | Perfil de CPU e ETL de E0: Ocarina, Fritchii, Lichii; ETL curto do FE na praça | `windows-pending.md` |
| Usuário (Windows) | Imagem do Ocarina (sombra que pisca, Nsight com `capture_compat=on`), Etapa 1 do `32.115` (divergência do `verify`, sem defeito visto em jogo), lote A de estabilidade em outros jogos, jogos secundários | `windows-pending.md` |

Sem pedido nem dono: `backlog.md`.

## 4. Decisões vigentes

Uma linha por decisão; a evidência e o que a derrubaria ficam na fonte. Mitigação nova (`AGENTS.md` 4.1) entra aqui.

| Decisão | Fonte |
| --- | --- |
| Velocidade e compatibilidade vencem arquitetura rígida; na dúvida, o rápido | `AGENTS.md` 1 e 4.1 |
| **Um planejador só** (exceto UI): desempenho, command lists escritas pela GPU, shaders, adaptações do Zelda e refatoração rumo ao `main` ficam com o mesmo planejador | `draw-path-plan.md` 25.2 |
| **Desempenho começa por experimento** (usuário, 2026-11-22): política desligada por padrão no `dev`, sem rodada de desenho nem revisão prévia, podendo seguir a referência; com ganho medido e imagem certa promove-se (desenho curto, testes, revisão do diff em lote, A/B); sem ganho apaga-se. [B] pede o caminho até o efeito | `AGENTS.md` 4.1; `roles/planner.md` 2; `roles/reviewer.md` 1 e 2 |
| **[B] pede gatilho alcançável na prática; [B] teórico pode ser rebaixado pelo planejador** (usuário, 2026-11-26): sem exigir trava/custo no caminho quente por corrida teórica nem travar ferramenta desligada por borda fora do uso real; o planejador rebaixa para `[D]` aceito com motivo e risco residual e passa adiante, salvo crash/UAF/deadlock alcançável, corrupção de dado do jogador, imagem errada, orçamento ou 5.1/5.6/6 | `roles/planner.md` 4; `roles/reviewer.md` 1 e 2 |
| **Programa estrutural antes dos cortes pequenos** (usuário, 2026-11-26): fases E0 a E5; nenhum corte de 1 a 2 ms escolhido por perfil de uma thread entra antes do fim delas | `critical-path-study.md` 10 |
| **Papéis por ora** (usuário, 2026-11-26): o Neon desenha; o planejador orquestra subagentes de código e pré-revisa a entrega; o revisor dá o parecer final; o testador só roda quando o usuário não está no PC, sem admin | `handoff-planner.md` 1 |
| **Ordem do programa por causa e consequência** (usuário e Neon, 2026-11-26): E0 e E1, E5, E3, E4, E2; as fases de fundação se julgam pela grandeza direta, pelo FE e pelo Ocarina não piorar, e o quadro do Ocarina decide em E2 | `AGENTS.md` 4.2; `critical-path-study.md` 10.3 |
| **Marco: Ocarina a ~60 FPS (16,7 ms) embaixo da sacada** (usuário, 2026-11-26; a praça do FE foi cogitada e trocada pelo Ocarina, que tem mais espaço) | `critical-path-study.md` 10 |
| **Base nova é o padrão no `dev` e no `main`** (usuário, 2026-11-26): promovida em `76f1eb3b`; perfil `antigo` aposentado em E1 (usuário, 2026-11-26), mantendo o exato selecionável nas mitigações relaxadas e `76f1eb3b`/ancestrais como âncora reproduzível (`AGENTS.md` 4) | `draw-path-plan.md` 32.215, 32.221; `critical-path-study.md` 10.7; `env-switches.md` |
| **Rodadas pelo testador, sempre `medio`, print só quando preciso**; o Ocarina se mede embaixo da sacada desde `191f87a1` (não se compara em absoluto com a sacada) | `handoff-tester.md`; `measurement.md` |
| **Custo do diagnóstico por camada** (usuário, 2026-11-23): o overlay praticamente sem impacto; `stats=1` com o mínimo; `medio`, custo médio; `full`, todo o diagnóstico | `back-thread-split-plan.md` 3.38, 3.39 |
| Clang medido sem ganho, **descartado**; **PGO (SL-0) por último** (usuário, 2026-11-24) | `windows-pending.md` (última linha) |
| Orçamento cumulativo contra âncora fixa (`AGENTS.md` 4); medir em `Release` e conferir o `BuildType` no `.info`; custo no Bananza pede resolução de 5% em draws/s | `perf-ledger.md` 2, 7; `draw-path-plan.md` 32.165 |
| `gpu_written_lists=indirect` padrão (o corte com as listas indiretas de SL-5); com `off` o Bananza e o Ocarina perdem imagem | `gpu-produced-data-plan.md` 15.25, 15.58; `draw-path-plan.md` 32.215 |
| Grão segurado 4 B (`grain-4`), D1/T4.0/T4.1 ligados; janela de storage nativo 8 MiB (`MARK`/`SYNC`) | `t4-coherence-fix-plan.md` 4.1, 9; `gpu-contract-inventory.md` 7.9.22 |
| `contained_images=discard` (mitigação com alarme `[ContainedImages]`), `native_gpu_time=nanoseconds`, `native_form_bits=warn`, HMMA compacto padrão, releitura de macro Switch 2 opt-in | `gpu-contract-inventory.md` 7.10.27; `ocarina-walk-design.md` 9.1; `native-shader-gaps.md` S16; `hmma-design.md` |
| `uniform_stream_reuse=keep` (`BC-U2`): mitigação relaxada, padrão `off`, **sem ganho medido**; sai na poda de E1 | `draw-path-plan.md` 32.92, 32.148 |
| Item de desempenho diz qual grandeza move, a faixa prevista e o que o derruba, e ganha "previsto X, medido Y" depois da build; contador por sítio não decide, salvo na fundação (`AGENTS.md` 4.2), onde decide a grandeza direta | `draw-path-plan.md` 32.116; `critical-path-study.md` 10.3 |

## 5. Retirado

Conclusões que caíram e ainda enganam quem chega no trabalho de hoje. As demais: `history/handoff-planner-record.md`
("Retirado do plano").

| Conclusão | Por que caiu |
| --- | --- |
| "As cópias adiantadas são 98% desperdício" como regra geral (leitura do Neon, 2026-11-26) | vale no FE (1.601 cópias/s para 25 leituras); no Ocarina elas servem (`nrte` 35,0 contra `nrta` 37,9 ms, 32.189). E4 agrupa envios e esquece páginas frias, não corta cópias. O `landed before` do Ocarina (1.746/s) é teto, não leituras servidas (`critical-path-study.md` 9.3, H3) |
| "O plano de Carbon leva o Ocarina de 40 a ~18 ms em quatro gargalos" (32.184) | o gargalo 1 saiu em outra forma (armadilhas com cópia adiantada, base nova, ~31 ms); os outros três viraram as fases E2 a E5 com o tamanho medido de hoje (`critical-path-study.md` 10) |
| "A divisão do draw já é igual à da referência; mover trabalho do E para o R é artefato de contabilidade" (32.160) | leitura de código sem medida por thread; no ETL o Fritchii v6.2 tem trás 15,3 e render 16,0 ms na CPU, nós 28,2 e 19,9 (32.167) |
| "Reaproveitar o draw do quadro anterior" e "cache de command lists decodificadas" como alavancas | tetos medidos: 0,0% dos draws e 33,7% das palavras de lista repetem (`draw-path-plan.md` 32.148) |
| "E2 logo depois de E0" (ordem por ganho esperado, `37fd9b32`) | medir e desenhar o meio do pipe com a entrada (cortes) e a saída (descarga por dispatch) entupidas repete o SL-2, que escondeu o BAL (32.156 a 32.166); a ordem passou a ser por causa e consequência (`critical-path-study.md` 10.3) |
| "A camada 2 leva o quadro a 18 a 22 ms" | o teto de 10,6 ms supunha tirar do E toda a gravação de draw; a metade de buffers, a busca de pipeline e os handles ficaram no E; rendeu 1,3 a 2,5 ms (`draw-path-plan.md` 32.136, 32.145) |
