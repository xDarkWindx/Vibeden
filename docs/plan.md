# Plano

O que vem agora, em que ordem e com quem. É o lugar único da **ordem**; o **estado** de cada item fica no quadro do doc
dele (`README.md` diz qual). Dono: o planejador, que o reescreve (não acrescenta) a cada mudança de ordem.

Atualizado: 2026-11-24 · `dev` no commit deste arquivo · `main` em `85beb24` (marco de 2026-11-14).

## 1. Ordem agora

Segue `AGENTS.md` 1: abrir e chegar ao jogo, depois imagem e som, depois velocidade.

| # | O quê | Estado e próximo passo | Com quem | Onde |
| --- | --- | --- | --- | --- |
| 1 | **Divergência `gpu_list_reads=verify` (`094916`, `>= 1.024` entradas em `86,4–97,9 s`) — Etapa 1** | Acionou "Pare se" (`32.115`); reproduzir transição em `824fb44e` vs `99a68c06` (`verify`) e isolar `4850e0a7` (`LW-2b`) vs snapshot reaproveitado; controle seguro: `gpu_written_lists=cut,gpu_list_reads=entry` | usuário (Windows) / planejador | `draw-path-plan.md` 32.115; `logs/2026-11-22-blocos1-4-99a68c0/` |
| 2 | **Desempenho do Ocarina** (Base `pin` 36 a 38 ms; Combo 37 a 38 ms; Clang igual) | **Espera:** QR-1 `inline` tira o `Finish` da trás (~290/s a ~1/s) e o quadro não muda; a Frente passa a dormir ~8 ms por quadro atrás do pouso `fenced` do SL-2 (32.170). Par rodado pelo agente (32.172): sem o SL-2 o quadro cai ~1 ms e surge um engasgo de ~150 ms por minuto; no `medio` (32.173) a espera da Frente foi do canal suspenso para o dreno de acquire nativo: mudou de lugar pela quarta vez. **Trabalho:** trás 22,2 contra 13,7 ms do Fritchii v6.2, por função (32.171): compute, entrega do draw à render, 3D fora do draw; desenho depois do teste da espera. `macro_on_back=off` descartado | usuário / planejador | `draw-path-plan.md` 32.167 a 32.173 |
| 3 | **Memória de vídeo andando no Ocarina (VM-1)** | **Resolvido no `dev`, medido num par** (7.10.47): com `collector_reach=skip-free` o cache fica em 5,1 a 6,1 GB andando; em `legacy` vai a 10,5 GB. VM-1-D2 `entregue` (7.10.48). Falta antes do `main`: uma partida por modo, para o custo da passada e a imagem igual | usuário | `gpu-contract-inventory.md` 7.10.47 e 7.10.48 |
| 4 | **Revisão em lote para o `main`** | Aprovados até `648b357` (`32.47`, `32.52`, `32.58`, `32.59`), diffs de 2026-11-21 (`AUD-B1`, `AUD-D1`..`D7`, `L4-0`, `L4-1`) e **Blocos Críticos 1–4** (`32.87`, `32.102`, `32.104`, `32.113`, `32.114`) | planejador | `draw-path-plan.md` 32.58–32.115 |
| 5 | **Imagem do Ocarina (sombra/cena piscando) e jogos secundários** | Política `capture_compat=on` entregue e **aprovada** (`05a568ab`, `measurement.md` 5.1); pronta para captura multi-frame no Windows (Launch em `vibeden-cli.exe` no Nsight Graphics); S17/S18/S19 e `hwopus` 100 aguardam validação Windows | usuário (Windows) | `measurement.md` 5–5.1; `windows-pending.md`; `native-shader-gaps.md` S16.43 |
| 6 | **Lote A de estabilidade geral (A1–A6, Fritchii v6.2 / Lichii)** | Entregue (`153f33f`) e **aprovado** pelo revisor (`47e1440b`, 0 `[B]`, 4 `[D]`); já compilado em `824fb44e`, falta partida de estabilidade em outros jogos | usuário (Windows) | `architecture-plan.md` 14.6–14.7; `windows-pending.md` |

## 2. Em foco

Até três itens. O desenho de um item em foco pode morar aqui enquanto é decidido; quando fecha, desce para o doc da
área e aqui fica só a linha da seção 1.

- **Teste da espera (32.170, `windows-pending.md`):** sem ele nenhum corte de trabalho da trás vira quadro.
- **VM-1 (`gpu-contract-inventory.md` 7.10.47 e 7.10.48):** resolvido no `dev`; antes do `main` falta a partida por modo.

## 3. Esperando

| De quem | O quê | Onde |
| --- | --- | --- |
| Codador | Nada em aberto | `inbox/coder.md` |
| Revisor | Nada: experimento chega ao revisor na promoção (`AGENTS.md` 4.1) | `inbox/reviewer.md` |
| Usuário (Windows) | A **Etapa 1 do `32.115`**. Rodadas de medida no Ocarina o agente roda sozinho numa sessão no Windows (`debug-server.md`) | `windows-pending.md` |

Sem pedido nem dono: `backlog.md`.

## 4. Decisões vigentes

Uma linha por decisão; a evidência e o que a derrubaria ficam na fonte. Mitigação nova (`AGENTS.md` 4.1) entra aqui.

| Decisão | Fonte |
| --- | --- |
| Velocidade e compatibilidade vencem arquitetura rígida; na dúvida, o rápido | `AGENTS.md` 1 e 4.1 |
| **Um planejador só** (exceto UI): desempenho, command lists escritas pela GPU, shaders, adaptações do Zelda e refatoração rumo ao `main` ficam com o mesmo planejador | `draw-path-plan.md` 25.2 |
| **Desempenho começa por experimento** (usuário, 2026-11-22): política desligada por padrão no `dev`, sem rodada de desenho nem revisão prévia, podendo seguir a referência; com ganho medido e imagem certa promove-se (desenho curto, testes, revisão do diff em lote, A/B); sem ganho apaga-se. [B] pede o caminho até o efeito | `AGENTS.md` 4.1; `roles/planner.md` 2; `roles/reviewer.md` 1 e 2; `history/agents-record.md` 5 |
| **Custo do diagnóstico por camada** (usuário, 2026-11-23): o overlay praticamente sem impacto no FPS; `EDEN_BACK_THREAD_STATS=1` com o mínimo de custo e ainda útil; `medio`, custo médio; `full`, todo o diagnóstico sem se preocupar com desempenho. Hoje os níveis só escolhem o que se imprime: 276 sondas atrás de `BackStats::Enabled()` rodam em qualquer nível, contra 35 atrás de `BackStats::Probes`. `entregue` no `dev` (3.39), sem build do Windows | `back-thread-split-plan.md` 3.38, 3.39 |
| **Meta de desempenho no Ocarina (sacada): ~60 FPS (~16,7 ms)** — 20% acima do Fritchii `v6.0` (`c36d853`, 50 FPS), **sem caminho por jogo**; reescrita do draw em paralelo passa à frente de cortes pequenos (<3 ms/quadro não se inicia) | `draw-path-plan.md` 16; `performance-roadmap.md` 1 |
| Clang medido sem ganho, **descartado**; **PGO (SL-0) fica por último**, depois de todos os itens de desempenho, e não se propõe antes disso (usuário, 2026-11-24) | `windows-pending.md` (última linha); `critical-path-study.md` 8.6 |
| Orçamento cumulativo contra âncora fixa (`AGENTS.md` 4); FE mira 30 FPS no console; medir em `Release`; custo no Bananza pede resolução de 5% em draws/s; conferir commit no título da janela | `perf-ledger.md` 2, 7; `src/CMakeLists.txt` |
| Grão segurado 4 B (`grain-4`), D1/T4.0/T4.1 ligados; janela de storage nativo 8 MiB (`MARK`/`SYNC`) | `t4-coherence-fix-plan.md` 4.1, 9; `gpu-contract-inventory.md` 7.9.22 |
| `gpu_written_lists=cut` padrão (sem ele Bananza e Ocarina perdem imagem); escrita além da marca do binding não entra na lista (`EDEN_NATIVE_SSBO_MARK_WINDOW_MIB=0` para exato) | `gpu-produced-data-plan.md` 15.25, 15.58 |
| `contained_images=discard` (mitigação com alarme `[ContainedImages]`), `native_gpu_time=nanoseconds`, `native_form_bits=warn`, HMMA compacto padrão, releitura de macro Switch 2 opt-in | `gpu-contract-inventory.md` 7.10.27; `ocarina-walk-design.md` 9.1; `native-shader-gaps.md` S16; `hmma-design.md` |
| `macro_memory_reads=snapshot` padrão **só no `dev`** (mitigação MD-D2; para o `main` o padrão de promoção é `drain`) | `draw-path-plan.md` 28.2, 29.5 |
| `render_thread=on` (PD-2 E4–E5) é **mitigação declarada, padrão `off`** até imagem/FPS validados no Windows (exato selecionável: `lent`/`off`) | `draw-path-plan.md` 29.6–29.12, 31, 32 |
| `acquire_answer=noted`, `native_acquire_fences=quiet` e `front_publish=back-idle` são **padrões no `dev` desde `66f9a9b`** (`draw-path-plan.md` 30.7; exatos selecionáveis: `drain`, `force`, `batch`); A/B no FE/DK e revisão de `30.6` devidos antes do `main` | `draw-path-plan.md` 30.2–30.7; `speed-round.md` V9 |
| `uniform_stream_reuse=keep` (`BC-U2`) é mitigação relaxada declarada, padrão `off`, **sem ganho medido** na Base (37,2 contra 36,9 ms); a retirada está no `backlog.md` | `draw-path-plan.md` 32.92, 32.148 |
| Item de desempenho do Ocarina diz qual grandeza move (**fome do E** ou **maior estágio**, ms por quadro), a faixa prevista e o que o derruba, e ganha "previsto X, medido Y" depois da build; contador por sítio não decide | `draw-path-plan.md` 32.116; `PlanoCompartilhado.md` "Vetor" |
| `collector_reach=skip-free` (VM-1) é **mitigação declarada, padrão no `dev`**: a imagem que o coletor não pode tomar não gasta o teto de exame (exato selecionável: `legacy`); A/B contra `legacy` devido antes do `main` | `gpu-contract-inventory.md` 7.10.43 |

## 5. Retirado

Conclusões que caíram e ainda enganam quem chega no trabalho de hoje. As demais: `history/handoff-planner-record.md`
("Retirado do plano").

| Conclusão | Por que caiu |
| --- | --- |
| "A divisão do draw já é igual à da referência; mover trabalho do E para o R é artefato de contabilidade" (32.160) | leitura de código sem medida por thread; no ETL o Fritchii v6.2 tem trás 15,3 e render 16,0 ms na CPU, nós 28,2 e 19,9 (32.167) |
| "O Combo perde porque a Frente espera o R em todo dreno" (BAL, 32.160); "o BAL piorou o quadro ~3 ms" (32.164) | no mesmo build o BAL empata: 37,6 contra 37,7 ms (32.166); a piora de 32.164 era `Release` contra `RelWithDebInfo` (32.165) |
| "O plano SL leva a Base a ~28 ms e o Combo a 24 a 26 ms" (`critical-path-study.md` 8.6) | medido: Base 34,7 a 36,0 ms e Combo 37,2 ms com as cinco políticas, contra controles de 36,2 a 37,7 e 37,4 ms (`draw-path-plan.md` 32.156) |
| "Reaproveitar o draw do quadro anterior" e "cache de command lists decodificadas" como alavancas | tetos medidos: 0,0% dos draws e 33,7% das palavras de lista repetem (`draw-path-plan.md` 32.148) |
| "`uniform_stream_reuse=keep` rende na Base" | par sem stats: 37,2 ms com, 36,9 ms sem (`draw-path-plan.md` 32.148) |
| "Na Base cortar trabalho do E quase não reduz o quadro", "o Combo chega a 42 a 48 e a 55 a 60 FPS com os Blocos Críticos" e "o escalonador de QMD na Frente é o último item" | `critical-path-study.md` 8.8: na Base o quadro acompanha o E; a distância para as referências é tempo morto, medido no kernel |
| "O lote XP leva o Combo a 27 a 31 ms" e "a forma da referência para a espera de fence e o acquire cabe numa política" | `direct` custou +15 ms e quebrou a imagem; `posted` trava antes do jogo (32.146); a camada 2 rendeu 1,3 a 2,5 ms; a referência usa um mecanismo maior (`draw-path-plan.md` 32.145) |
| "A camada 2 leva o quadro a 18 a 22 ms" | o teto de 10,6 ms da Etapa 0 supunha tirar do E toda a gravação de draw; o lado de buffers, a busca de pipeline e os handles ficam no E, como no Fritchii; sobram ~5 ms (`draw-path-plan.md` 32.136) |
