# Plano

O que vem agora, em que ordem e com quem. É o lugar único da **ordem**; o **estado** de cada item fica no quadro do doc
dele (`README.md` diz qual). Dono: o planejador, que o reescreve (não acrescenta) a cada mudança de ordem.

Atualizado: 2026-11-26 · `dev` no commit deste arquivo · `main` em `76f1eb3b` (base nova, 2026-11-26).

## 1. Ordem agora

**Marco: o Ocarina a ~60 FPS (16,7 ms) embaixo da sacada**, sem caminho por jogo; hoje ~30 ms (`critical-path-study.md`
10.28). FE, Bananza e Pokopia não podem piorar (`perf-ledger.md`). **Programa estrutural primeiro** (usuário,
2026-11-26): forma das threads, travas, memória e ciclo de vida; os cortes de 1 a 2 ms ficam para depois dele.
**Reordenação pelos tetos limpos e capturas de E0 (`9.4`, `9.5`, `10.24`, `10.28`):** E3 (`0,0 ms` no FE) e E4
(`0,0 ms` Ocarina / `−0,4 ms` FE) ficaram fora do caminho crítico; o que pesa igual nos dois jogos é **E2** (`30,3 →
21,6 ms` de teto; imposto `E↔R` ~192–194 ms/s e `GPURender` ~67% ociosa) seguido de **E5 enxuto** (teto ETL `36,6` /
`44,2 ms/s` direto na `GPUBack`).

| # | O quê | Estado e próximo passo | Com quem | Onde |
| --- | --- | --- | --- | --- |
| 1 | **E0: capturas do estudo 3** (nosso build com admin no Ocarina e no FE + tetos limpos) | `encerrado` para o nosso build (`9.4`, `9.5`, `10.24`, `10.28`); fechou o peso real de E2, E3, E4 e E5 | — | `critical-path-study.md` 9.4, 9.5, 10.28 |
| 2 | **E1: ciclo de vida em quatro fases e poda de políticas** | `em curso`; Parte B (`10.11`) e `diag_ceiling` (`10.10`) aprovadas e conferidas em jogo (`10.24`); Parte A com o último resíduo (`10.26`) no `dev` (`10.32`), à espera do parecer final | revisor | `critical-path-study.md` 10.7, 10.26, 10.32 |
| 3 | **E2: trás e render equilibradas** (eixo #1 nos dois jogos: `E2-1` trava única + `FillStages`/`CaptureHandles`, `E2-2` `LendDraw`/`CatchUpRender`, `E2-3` descritores de buffer e geometria na `GPURender` com `retired_for_render`) | `E2-1` `entregue`; falta o parecer do diff e o A/B (relato `critical-path-study.md` 10.34, política `e2_draw_path`, padrão `off`; `windows-pending.md`); `E2-2` e `E2-3` seguem no desenho de 10.29 | planejador (subagentes + pré-revisão), depois testador e revisor | `critical-path-study.md` 9.5, 10.28, 10.29 |
| 4 | **E5 enxuto: coerência de páginas fora de `buffer_cache.mutex`** (`OnCPUWrite` e `GetFlushArea` com mapa plano atômico, sem peso de E3/E4) | `aberto`; teto limpo confirmado no ETL (`36,6` / `44,2 ms/s` na `GPUBack` + `205 ms/s` `OnCPUWrite` no FE); desenho do Neon após `E2-1`/`E2-2` | Neon | `critical-path-study.md` 9.5, 10.2 |
| 5 | **E3 (corte de lista)** e **E4 (envio em lote de cópias adiantadas)** | `parado`; tetos limpos medidos `0,0 ms` no FE (`9.4`) e `0,0 ms` Ocarina / `−0,4 ms` FE (`10.24`); só retomam se a frente ou os submits voltarem a limitar após E2 | — | `critical-path-study.md` 9.4, 10.24 |
| 6 | Cortes de 1 a 2 ms pelo perfil (`KeplerCompute`, `BackLoopImpl`); por último, PGO (SL-0) | `parado`; retoma ao fim de E2 + E5 | — | seção 4; `windows-pending.md` |

## 2. Em foco

Até três itens. O desenho de um item em foco pode morar aqui enquanto é decidido; quando fecha, desce para o doc da
área e aqui fica só a linha da seção 1.

- **E1 Parte A (fechamento final):** resíduo de `10.26` entregue (`10.32`); falta o parecer final.
- **E2 (`10.29`, eixo #1 nos dois jogos):** começar como experimento (`e2_draw_path=off|e2-1|...`) pelo degrau `E2-1` (trava única em `TryPostDraw`, `cbuf_dirty_mask` em `FillStages`, cache de página/memo em `CaptureHandles`), seguido de `E2-2` (derrubar `LendDraw`/`CatchUpRender`) e `E2-3` (`BufferDrawRecord` + `guest_descriptor_queue` só em `GPURender` + `retired_for_render`).
- **D1 (`landings over held CPU writes` != 0):** deu 45–110/relatório no Ocarina e 50–70 no FE (`9.4`, `10.24`); investigar se descarta certo ou se há risco de corrupção antes de promover E5.

## 3. Esperando

| De quem | O quê | Onde |
| --- | --- | --- |
| Planejador (subagentes) | (1) Resíduo de `10.26` entregue (`10.32`), na caixa do revisor; (2) experimento **`E2-1`** com subagente Opus (`critical-path-study.md` 10.29.1) e conferir ranking de `LendReason`/`CatchUpSite` para `E2-2` | `critical-path-study.md` 10.26, 10.29 |
| Neon | Desenho de **E5 enxuto** depois que `E2-1` rodar; ajustes de desenho em E2/E1 conforme necessário | `critical-path-study.md` 9.5, 10.29 |
| Revisor | Sem desenho aberto; próxima revisão será o delta final de `E1-A-B2` (DS-1 revisado em `f88febe`) | `inbox/reviewer.md` |
| Testador | Rodar `tests.exe` após correção de `render_view.cpp` (`a28113f`); depois A/B de `E2-1` (Ocarina e FE) | `handoff-tester.md`; `windows-pending.md` |
| Usuário (Windows) | Imagem do Ocarina (sombra que pisca, Nsight com `capture_compat=on`), Etapa 1 do `32.115`, jogos secundários | `windows-pending.md` |

Sem pedido nem dono: `backlog.md`.

## 4. Decisões vigentes

Uma linha por decisão; a evidência e o que a derrubaria ficam na fonte. Mitigação nova (`AGENTS.md` 4.1) entra aqui.

| Decisão | Fonte |
| --- | --- |
| Velocidade e compatibilidade vencem arquitetura rígida; na dúvida, o rápido | `AGENTS.md` 1 e 4.1 |
| **Um planejador só** (exceto UI): desempenho, command lists escritas pela GPU, shaders, adaptações do Zelda e refatoração rumo ao `main` ficam com o mesmo planejador | `draw-path-plan.md` 25.2 |
| **Desempenho começa por experimento** (usuário, 2026-11-22): política desligada por padrão no `dev`, sem rodada de desenho nem revisão prévia, podendo seguir a referência; com ganho medido e imagem certa promove-se (desenho curto, testes, revisão do diff em lote, A/B); sem ganho apaga-se. [B] pede o caminho até o efeito | `AGENTS.md` 4.1; `roles/planner.md` 2; `roles/reviewer.md` 1 e 2 |
| **[B] pede gatilho alcançável na prática; [B] teórico pode ser rebaixado pelo planejador** (usuário, 2026-11-26): sem exigir trava/custo no caminho quente por corrida teórica nem travar ferramenta desligada por borda fora do uso real; o planejador rebaixa para `[D]` aceito com motivo e risco residual e passa adiante, salvo crash/UAF/deadlock alcançável, corrupção de dado do jogador, imagem errada, orçamento ou 5.1/5.6/6 | `roles/planner.md` 4; `roles/reviewer.md` 1 e 2 |
| **Programa estrutural antes dos cortes pequenos** (usuário, 2026-11-26): foco no que pesa nos dois jogos (Ocarina e FE); nenhum corte de 1 a 2 ms entra antes de E2 e E5 | `critical-path-study.md` 9.5, 10 |
| **Papéis por ora** (usuário, 2026-11-26): o Neon desenha; o planejador orquestra subagentes de código e pré-revisa a entrega; o revisor dá o parecer final; o testador só roda quando o usuário não está no PC, sem admin | `handoff-planner.md` 1 |
| **Reordenação pelos tetos medidos** (2026-11-26): **E2** passa à frente (`30,3 → 21,6 ms` teto, `~192–194 ms/s` de imposto `E↔R` nos dois jogos), seguido de **E5 enxuto** (`36,6`/`44,2 ms/s` no ETL); **E3** e **E4** pausados pelos tetos `0,0 ms` | `critical-path-study.md` 9.4, 9.5, 10.24, 10.28, 10.29 |
| **Marco: Ocarina a ~60 FPS (16,7 ms) embaixo da sacada** (usuário, 2026-11-26; a praça do FE foi cogitada e trocada pelo Ocarina, que tem mais espaço) | `critical-path-study.md` 10 |
| **Base nova é o padrão no `dev` e no `main`** (usuário, 2026-11-26): promovida em `76f1eb3b`; perfil `antigo` aposentado em E1 (usuário, 2026-11-26), mantendo o exato selecionável nas mitigações relaxadas e `76f1eb3b`/ancestrais como âncora reproduzível (`AGENTS.md` 4) | `draw-path-plan.md` 32.215, 32.221; `critical-path-study.md` 10.7; `env-switches.md` |
| **Rodadas pelo testador, sempre `medio`, print só quando preciso**; o Ocarina se mede embaixo da sacada desde `191f87a1` (não se compara em absoluto com a sacada) | `handoff-tester.md`; `measurement.md` |
| **Custo do diagnóstico por camada** (usuário, 2026-11-23): o overlay praticamente sem impacto; `stats=1` com o mínimo; `medio`, custo médio; `full`, todo o diagnóstico | `back-thread-split-plan.md` 3.38, 3.39 |
| Clang medido sem ganho, **descartado**; **PGO (SL-0) por último** (usuário, 2026-11-24) | `windows-pending.md` (última linha) |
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
| "Teto de E2 é pequeno (`29,2 ms`, −1,3 ms) na base nova" (`9.4`) | artefato de `diag_skip=draws` com `render_thread=on`: `facts.diagnostic` recusava todo post e mandava todos os draws por `LendDraw` síncrono. Corrigido em `10.27`, o teto real é **30,3 → 21,6 ms (−8,7 ms)** e `18,6 ms` com dispatches (`10.28`) |
| "Fazer E3 e E4 antes de E2 para desentupir as pontas do pipe" (`3de4744`) | tetos limpos medidos deram `0,0 ms` em E3 (FE, `9.4`) e `0,0 ms` Ocarina / `−0,4 ms` FE em E4 (`10.24`); no ETL (`9.5`), a frente passa `365–431 ms/s` esperando a trás. E2 vai primeiro; E5 enxuto vem em #2 |
| "As cópias adiantadas são 98% desperdício" como regra geral (leitura do Neon, 2026-11-26) | vale no FE (1.601 cópias/s para 25 leituras); no Ocarina elas servem (`nrte` 35,0 contra `nrta` 37,9 ms, 32.189). E4 agrupa envios e esquece páginas frias, não corta cópias. O `landed before` do Ocarina (1.746/s) é teto, não leituras servidas (`critical-path-study.md` 9.3, H3) |
| "O plano de Carbon leva o Ocarina de 40 a ~18 ms em quatro gargalos" (32.184) | o gargalo 1 saiu em outra forma (armadilhas com cópia adiantada, base nova, ~31 ms); os outros três viraram as fases E2 a E5 com o tamanho medido de hoje (`critical-path-study.md` 10) |
| "A divisão do draw já é igual à da referência; mover trabalho do E para o R é artefato de contabilidade" (32.160) | leitura de código sem medida por thread; no ETL o Fritchii v6.2 tem trás 15,3 e render 16,0 ms na CPU, nós 28,2 e 19,9 (32.167) |
| "Reaproveitar o draw do quadro anterior" e "cache de command lists decodificadas" como alavancas | tetos medidos: 0,0% dos draws e 33,7% das palavras de lista repetem (`draw-path-plan.md` 32.148) |
| "A camada 2 leva o quadro a 18 a 22 ms" | o teto de 10,6 ms supunha tirar do E toda a gravação de draw; a metade de buffers, a busca de pipeline e os handles ficaram no E; rendeu 1,3 a 2,5 ms (`draw-path-plan.md` 32.136, 32.145) |
