# Plano

O que vem agora, em que ordem e com quem. É o lugar único da **ordem**; o **estado** de cada item fica no quadro do doc
dele (`README.md` diz qual). Dono: o planejador, que o reescreve (não acrescenta) a cada mudança de ordem.

Atualizado: 2026-12-03 · `dev` no commit deste arquivo · `main` em `76f1eb3b` (base nova, 2026-11-26).

## 1. Ordem agora

**Primeiro na fila (usuário, 2026-11-30 e 2026-12-03): a desserialização (linha 3g, `critical-path-study.md` 10.123 e 10.185); os outros itens esperam por ela. O ponto de parada ordena e não segura (usuário, 2026-12-01), e boas mudanças estruturais ou que liberem gargalos irmãos/futuros não se descartam sem ganho — quando há regressão ou defeito de contrato/implementação, corrige-se e refaz-se (usuário, 2026-12-03).**

**Marco: o Ocarina a ~60 FPS (16,7 ms) embaixo da sacada**, sem caminho por jogo; hoje ~31–32 ms (`critical-path-study.md` 10.185). FE, Bananza e Pokopia não podem piorar (`perf-ledger.md`). **A `GPUBack` do Ocarina (`875 ms/s`) não tem bloco único de 300 ms** (perfil `a8e735f`, `9.5`): são ~8 fatias de 25 a 108 ms/s. O caminho até ~18–20 ms é a soma de entregas médias (usuário, 2026-11-27; `critical-path-study.md` 10.57).

| # | O quê | Estado e próximo passo | Com quem | Onde |
| --- | --- | --- | --- | --- |
| **→ 3g** | **Desserialização + alavancas medidas** (`10.123` a `10.185`) | **na frente.** Rodada `fa8f6f1` (`3a62dda`, 41 partidas, `10.185`) fechou: `SB2`/`SB3` limpos no Windows; `U4` (`render_marks=ledger`) liberado para padrão; `DC3+DC3-F1` zerou `BaseLayer` e baixou `compute` 22,7→7,0%, disparando o gatilho de **`DC3-F2`** (`marking=8,35 ms/s`); `HT3` (`10.183` §2) aceito e fechado (último na fila); `QCW` validado na RTX 5060 Ti (0/37.601 mismatches, −0,3 ms). **Ao codador já (`inbox/coder.md`):** 1. `DC3-F2`, 2. `U4` padrão `ledger`, 3. retirada de `EDEN_UNIFORM_CENSUS`, 4. `HT3` `staged`. **Ao revisor em rodada única (`inbox/reviewer.md`, `10.185` §3):** (a) **`FN2-F1`** (deadlock `posted_fence=post` em `IncrementGuest`/`Composite`), (b) **`GR1-F1`** (`verify disagree` em `memory.cpp:1123`, destrava `GR2` — teto provado ~1 ms e −285 ms/s de trava no Ocarina), (c) **`BW-F1`** (revogação de 1,08 bi de páginas `Clean` em `word_manager.h:325`, destrava `BW3` — 65,8% das escritas do FE sem trava, `disagree=0`), (d) **`UB2`** (pool de fatias de UBO + retirada de `NoteExternalQuietUniformWrite`, alvo ~90 ms/s da `GPUBack` nos dois jogos). | codador (`DC3-F2`, `U4`, `UB0`, `HT3`); revisor (`FN2-F1`, `GR1-F1`, `BW-F1`, `UB2`) | `critical-path-study.md` 10.185 |
| 0 | **Ocarina pisca ao girar a câmera** | `resolvido` com `macro_query_reads=exact` padrão (`fa74a7a9`); P1 (`exact_query_flush` + `payload_query_on_engine`) já padrão no `dev`, A/B devido antes do `main` | Windows (A/B) | `critical-path-study.md` 10.84, 10.108, 10.125 |
| 1 | **Lote 1 do porte** (pontas novas dos forks) | `promovido` (`perf-ledger.md` 6.4): Ocarina −1,20 ms, FE −2,30 ms, com `uniform_keep_reuse=on` | — | `perf-ledger.md` 6.3, 6.4 |
| 2 | **EXP35** (peças 1 e 2) | peça 1 aprovada (`10.85`); peça 2 revertida ao `fetch_or` (`10.87`, `3243d04e`) | — | `critical-path-study.md` 10.85–10.87 |
| 3 | **Lote 2 do porte** | medido (`10.89`): chaves sem ganho apagadas; ficam as partes exatas | — | `critical-path-study.md` 10.88, 10.89 |
| 3b | **Cortes na trás** (`10.91`): `CaptureHandles` numa caminhada | atrás da linha 3g (`capture handles` 4,1% em `E`, `10.100`) | planejador | `critical-path-study.md` 10.91, 10.100 |
| 3c | **Spans de draw por thread** | `aprovado` (`10.105`) e conferido no Windows (`10.99`) | — | `critical-path-study.md` 10.99, 10.105 |
| 3d | **Chaves das notas de patch** (`10.106`–`10.108`) | P1 padrão; três pequenas na rodada de grupo do testador; quatro saem | testador; codador (remoção) | `critical-path-study.md` 10.108 |
| 3e | **Fortune's Eden: o que portar** (`10.109`) | `render_thread=off` pior nos dois jogos (`10.170`); mod `60 FPS` validado; faltam chaves do binário deles na praça | testador / usuário | `critical-path-study.md` 10.109, 10.170 |
| 3f | **Páginas voláteis** (`10.110`) | `em desenho`; três [B] do planejador em `10.113` | autor do rascunho | `critical-path-study.md` 10.111–10.113 |
| 4 | **D1** (integridade das cópias da GPU) | `bloqueado` (`10.67`, D1-B1 mantido em `10.69`): sobreposição observada inclusive no padrão (`fa8f6f1` `#12`/`#14`: 1.024 drops D1) | Neon / planejador | `critical-path-study.md` 10.67, 10.69 |
| 5 | **E1** (ciclo de vida) | `aprovado` (`10.43`); `[SessionLifecycle]` limpo em 30/30 partidas de `fa8f6f1` (`10.185`) | — | `critical-path-study.md` 10.43, 10.185 |

Fechado nesta rodada: **E2** (`E2-1`/`E2-3` apagados em `10.55`; `E2-2` fica `off`). **E3** e **E4** seguem `parado` (tetos `0,0 ms`). **`OP_DISPATCH`** saiu (`10.65.3`). **PGO (`SL-0`)** fora da régua (usuário, 2026-11-28: "PGO é cheat").

## 2. Em foco

- **Quatro destravamentos de alto retorno (`10.185`):**
  1. **`DC3-F2` + `FN2-F1`:** eliminam os dois custos que causaram +1,3 ms no `DC3` (`marking=8,35 ms/s` e `signal fence` 3.965/s), destravando `DC3`, `IU1` e `DC4b`.
  2. **`GR1-F1` → `GR2` (`owner`):** teto medido em `fa8f6f1` (`#11`–`#14`) provou ~1 ms e −285 ms/s de `Cache locks: other` + 125× menos slow reads no Ocarina.
  3. **`BW-F1` → `BW3`:** `BW2` provou `disagree=0` em 1.010.965 escritas e **65,8%** das escritas do FE pulando `buffer_cache.mutex`; `BW-F1` remove o bug de 1,08 bi de páginas `Clean` revogadas.
  4. **`UB2`:** censo `UB0` mostrou uniformes em **90 ms/s** (Ocarina) e **87 ms/s** (FE), com 98%/88% dos keeps mortos por `epoch` + `new_binding` (sem escrita).

## 3. Esperando

| De quem | O quê | Onde |
| --- | --- | --- |
| Codador | Fila aprovada (`10.185` §2): 1. `DC3-F2`, 2. `U4` padrão `ledger`, 3. retirada `EDEN_UNIFORM_CENSUS`, 4. `HT3` `staged` (`10.183` §2, por último) | `inbox/coder.md` |
| Revisor | Rodada única dos quatro contratos/deltas de `10.185` §3: `FN2-F1`, `GR1-F1`, `BW-F1`, `UB2` | `inbox/reviewer.md` |
| Planejador | Após parecer do revisor: fechar `FN2-F1`, `GR1-F1`, `BW-F1` e `UB2` e despachar ao codador (à frente de `HT3`). Depois: `GR2`, `BW3`, recusas restantes de WFI/query, DMA com imagem, `T4`, `N3`, `perf_report` (`10.105`), `D1-B1` (`10.67`) | `critical-path-study.md` 10.185 |
| Testador / usuário | Próxima rodada pós `DC3-F2` + `FN2-F1` + `GR1-F1` + `BW-F1` + `UB2`; FE na AMD (`QCW`); troca de precisão no meio da partida (`F1`/`Q1`) e 3 pares `T2` no FE; Ocarina `High` sem grama; jogos secundários | `windows-pending.md` |
| Neon | D1-B1 (`10.69`); recuperar os ~5 ms do `exact` além de P1 (`10.84`) | `critical-path-study.md` 10.69, 10.84 |

Sem pedido nem dono: `backlog.md`.

## 4. Decisões vigentes

Uma linha por decisão; a evidência e o que a derrubaria ficam na fonte. Mitigação nova (`AGENTS.md` 4.1) entra aqui.

| Decisão | Fonte |
| --- | --- |
| Velocidade e compatibilidade vencem arquitetura rígida; na dúvida, o rápido | `AGENTS.md` 1 e 4.1 |
| **Arquitetura boa não se descarta** (usuário, 2026-11-30), no sentido de **organização** (uma estrutura no lugar de várias, dono único, uma decisão por operação) e de **abrir otimização conjunta futura**: fica mesmo sem ganho medido e pode custar regressão leve, dentro do orçamento de `AGENTS.md` 4; item bloqueado volta ao desenho, não sai da fila. Um modo a mais que não organiza nem abre nada não ganha essa proteção. Não relaxa: imagem certa, nada falha em silêncio, `verify` sem divergência antes do padrão. Derrubaria: regressão acima do orçamento num jogo de referência | `critical-path-study.md` 10.138 |
| **Cortar trabalho da trás e redistribuí-lo depois, sem piorar a concorrência** (usuário, 2026-12-01): todo pacote diz as travas novas, as esperas novas e o trabalho que entra na trás (terceira regra); estrutura lida por outra thread tem um escritor só e é lida sem trava. Derrubaria: pacote que só funciona com trava nova numa thread da GPU | `critical-path-study.md` 10.156 |
| **Desserializar independente do ganho** (usuário, 2026-11-30): nenhum consumidor de 10.126 se adia por tamanho medido; o filtro que fica é o da imagem (caminho antigo atrás de política, `verify` com zero divergência antes do padrão). Derrubaria: `disagree` que não se explica | `critical-path-study.md` 10.129 |
| **Desserialização na frente** (usuário, 2026-11-30): quatro fundações de forma, desenho antes do código, julgadas pela grandeza direta e cobradas juntas no ponto de parada (quadro ≥ 4 ms menor ou cauda melhor no FE com o mod); sem ciclo próprio para micro-ajustes; os desenhos se apoiam nos logs que já temos, não em medida nova; **estrutura geral com consumidores, não conserto por sítio** (10.126); nenhum código antes do "vai" do usuário. **O ponto de parada chegou sem o ganho (10.163) e o programa segue** (usuário, 2026-12-01): mudança que simplifica, abre espaço para outra ou alarga um gargalo relativo fica mesmo sem ganho medido; o ponto de parada e o par `render_thread=off` passam a **ordenar** (o que se corta primeiro), não a parar nem a desfazer. Derrubaria: regressão acima do orçamento ou imagem errada num jogo de referência | `critical-path-study.md` 10.123 |
| **Um planejador só** (exceto UI): desempenho, command lists escritas pela GPU, shaders, adaptações do Zelda e refatoração rumo ao `main` ficam com o mesmo planejador | `draw-path-plan.md` 25.2 |
| **Experimento de desempenho = barato e descartável** (usuário, 2026-11-28, atualiza 2026-11-22): no `tempo` ou atrás de chave `getenv` curta (~20 linhas, desligada por padrão, 1 linha de log), passa só por `msvc-check` + harnesses existentes → 1 build no Windows → mede. Deu < 1 ms: `git reset` / apaga em 10 s. **Só depois** de provar ganho real no jogo entra em `policy_registry`, harnesses/mutantes novos, docs/índices e revisão | `AGENTS.md` 4.1; `roles/planner.md` 2; `roles/coder.md` 1–2; `roles/reviewer.md` 2 |
| **Portar pequenas mudanças provadas em lote** (usuário, 2026-11-28): após a rodada atual passar, empacotar em lote os cortes pequenos já provados nas últimas versões de `xLichx` (`nx2`) e `xFritchx` (`main` / v6.5) — **nunca `fritchii-v5.8.4`** — sem `if` por jogo | `AGENTS.md` 4; `reference/README.md` |
| **[B] pede gatilho alcançável na prática; [B] teórico pode ser rebaixado pelo planejador** (usuário, 2026-11-26): sem exigir trava/custo no caminho quente por corrida teórica nem travar ferramenta desligada por borda fora do uso real; o planejador rebaixa para `[D]` aceito com motivo e risco residual e passa adiante, salvo crash/UAF/deadlock alcançável, corrupção de dado do jogador, imagem errada, orçamento ou 5.1/5.6/6 | `roles/planner.md` 4; `roles/reviewer.md` 1 e 2 |
| **Entregas médias somadas** (usuário, 2026-11-27): fica o item que ganhar ≥ 1,0–1,5 ms acima do ruído sem custo lateral; sai o que der ~0 ms (como E2-1 e E2-3); substitui "programa estrutural antes dos cortes pequenos" (2026-11-26) | `critical-path-study.md` 10.57 |
| **Papéis por ora** (usuário, 2026-11-26): o Neon desenha; o planejador orquestra subagentes de código e pré-revisa a entrega; o revisor dá o parecer final; o testador só roda quando o usuário não está no PC, sem admin | `handoff-planner.md` 1 |
| **Marco: Ocarina a ~60 FPS (16,7 ms) embaixo da sacada** (usuário, 2026-11-26; a praça do FE foi cogitada e trocada pelo Ocarina, que tem mais espaço) | `critical-path-study.md` 10 |
| **Base nova é o padrão no `dev` e no `main`** (usuário, 2026-11-26): promovida em `76f1eb3b`; perfil `antigo` aposentado em E1 (usuário, 2026-11-26), mantendo o exato selecionável nas mitigações relaxadas e `76f1eb3b`/ancestrais como âncora reproduzível (`AGENTS.md` 4) | `draw-path-plan.md` 32.215, 32.221; `critical-path-study.md` 10.7; `env-switches.md` |
| **Rodadas pelo testador, sempre `medio`, print só quando preciso**; o Ocarina se mede embaixo da sacada desde `191f87a1` (não se compara em absoluto com a sacada) | `handoff-tester.md`; `measurement.md` |
| **Custo do diagnóstico por camada** (usuário, 2026-11-23): o overlay praticamente sem impacto; `stats=1` com o mínimo; `medio`, custo médio; `full`, todo o diagnóstico | `back-thread-split-plan.md` 3.38, 3.39 |
| Clang medido sem ganho, **descartado**; **PGO (`SL-0`) fora da régua de comparação** (usuário, 2026-11-28: "PGO é cheat"; Lichii foi medido sem PGO, Fritchii v6.x usa PGO de +6,5 FPS): medir código limpo contra código limpo | `windows-pending.md` |
| Orçamento cumulativo contra âncora fixa (`AGENTS.md` 4); medir em `Release` e conferir o `BuildType` no `.info`; custo no Bananza pede resolução de 5% em draws/s | `perf-ledger.md` 2, 7; `draw-path-plan.md` 32.165 |
| `gpu_written_lists=indirect` padrão (o corte com as listas indiretas de SL-5); com `off` o Bananza e o Ocarina perdem imagem | `gpu-produced-data-plan.md` 15.25, 15.58; `draw-path-plan.md` 32.215 |
| Grão segurado 4 B (`grain-4`), D1/T4.0/T4.1 ligados; janela de storage nativo 8 MiB (`MARK`/`SYNC`) | `t4-coherence-fix-plan.md` 4.1, 9; `gpu-contract-inventory.md` 7.9.22 |
| `contained_images=discard` (mitigação com alarme `[ContainedImages]`), `native_gpu_time=nanoseconds`, `native_form_bits=warn`, HMMA compacto padrão, releitura de macro Switch 2 opt-in | `gpu-contract-inventory.md` 7.10.27; `ocarina-walk-design.md` 9.1; `native-shader-gaps.md` S16; `hmma-design.md` |
| Item de desempenho diz qual grandeza move, a faixa prevista e o que o derruba, e ganha "previsto X, medido Y" depois da build; contador por sítio não decide, salvo na fundação (`AGENTS.md` 4.2), onde decide a grandeza direta | `draw-path-plan.md` 32.116; `critical-path-study.md` 10.3 |

## 5. Retirado

Conclusões que caíram e ainda enganam quem chega no trabalho de hoje. As demais: `history/handoff-planner-record.md`
("Retirado do plano").

| Conclusão | Por que caiu |
| --- | --- |
| "Portar `EXP9`/`BANK_FLAGGED` corta os `70 ms/s` de `BindHostGraphicsUniformBuffer`" (`10.56` item 4c) | não temos o laço de comparação de páginas de `native_bank` que ele otimiza; o custo aqui é `ReadBlockUnsafe` + `StagingBufferPool::Request` no caminho `use_fast_buffer` e `TouchBuffer` (`10.57`) |
| "E2-1/E2-2/E2-3 equilibram trás e render e tiram ~8 ms" (`10.29`) | medidos em `10.39` e `10.52`: emprestados caem, quadro e `back` não; E2-1 e E2-3 apagados em `10.55` |
| "Consolidar `buffer_cache.mutex` em 1 trava em `TryPostDraw` (`e2_draw_path=e2-1`) corta disputa" (`10.29.1`) | medido em `10.39`: segurar o mutex contínuo ao redor de `CaptureHandles` + `EHalf` subiu a espera de `OnCPUWrite` nos dois jogos (Ocarina `110 → 148 ms/s`; FE `800 → 934 ms/s`) sem ganho de `GPUBack` sobre `e2-1-state` (`66,8%` vs `66,9%` no FE). A trava única sai; só `e2-1-state` segue para o A/B com `E2-2` |
| "Teto de E2 é pequeno (`29,2 ms`, −1,3 ms) na base nova" (`9.4`) | artefato de `diag_skip=draws` com `render_thread=on`: `facts.diagnostic` recusava todo post e mandava todos os draws por `LendDraw` síncrono. Corrigido em `10.27`, o teto real é **30,3 → 21,6 ms (−8,7 ms)** e `18,6 ms` com dispatches (`10.28`) |
| "Fazer E3 e E4 antes de E2 para desentupir as pontas do pipe" (`3de4744`) | tetos limpos medidos deram `0,0 ms` em E3 (FE, `9.4`) e `0,0 ms` Ocarina / `−0,4 ms` FE em E4 (`10.24`); no ETL (`9.5`), a frente passa `365–431 ms/s` esperando a trás. E2 vai primeiro; E5 enxuto vem em #2 |
| "As cópias adiantadas são 98% desperdício" como regra geral (leitura do Neon, 2026-11-26) | vale no FE (1.601 cópias/s para 25 leituras); no Ocarina elas servem (`nrte` 35,0 contra `nrta` 37,9 ms, 32.189). E4 agrupa envios e esquece páginas frias, não corta cópias. O `landed before` do Ocarina (1.746/s) é teto, não leituras servidas (`critical-path-study.md` 9.3, H3) |
| "O plano de Carbon leva o Ocarina de 40 a ~18 ms em quatro gargalos" (32.184) | o gargalo 1 saiu em outra forma (armadilhas com cópia adiantada, base nova, ~31 ms); os outros três viraram as fases E2 a E5 com o tamanho medido de hoje (`critical-path-study.md` 10) |
| "A divisão do draw já é igual à da referência; mover trabalho do E para o R é artefato de contabilidade" (32.160) | leitura de código sem medida por thread; no ETL o Fritchii v6.2 tem trás 15,3 e render 16,0 ms na CPU, nós 28,2 e 19,9 (32.167) |
| "Copiar os UBOs na render, `lazy_cut`, filtrar `PendingApplies` por faixa e mover o catch-up do `FlushCommandsBatched` são 100% seguros" (RFC externa) | conferidos no código: o guarda de escrita não cobre página de UBO; os bits de página só existem depois do corte; a escrita tomada por `Gather` não tem endereço; o `if` lê `draw_counter` da render (`critical-path-study.md` 10.122) |
| "Reaproveitar o draw do quadro anterior" e "cache de command lists decodificadas" como alavancas | tetos medidos: 0,0% dos draws e 33,7% das palavras de lista repetem (`draw-path-plan.md` 32.148) |
| "A camada 2 leva o quadro a 18 a 22 ms" | o teto de 10,6 ms supunha tirar do E toda a gravação de draw; a metade de buffers, a busca de pipeline e os handles ficaram no E; rendeu 1,3 a 2,5 ms (`draw-path-plan.md` 32.136, 32.145) |
