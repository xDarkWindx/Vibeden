# Plano

O que vem agora, em que ordem e com quem. É o lugar único da **ordem**; o **estado** de cada item fica no quadro do doc
dele (`README.md` diz qual). Dono: o planejador, que o reescreve (não acrescenta) a cada mudança de ordem.

Atualizado: 2026-11-22 · `dev` no commit deste arquivo · `main` em `85beb24` (marco de 2026-11-14).

## 1. Ordem agora

Segue `AGENTS.md` 1: abrir e chegar ao jogo, depois imagem e som, depois velocidade.

| # | O quê | Estado e próximo passo | Com quem | Onde |
| --- | --- | --- | --- | --- |
| 1 | **Divergência `gpu_list_reads=verify` (`094916`, `>= 1.024` entradas em `86,4–97,9 s`) — Etapa 1** | Acionou "Pare se" (`32.115`); reproduzir transição em `824fb44e` vs `99a68c06` (`verify`) e isolar `4850e0a7` (`LW-2b`) vs snapshot reaproveitado; controle seguro: `gpu_written_lists=cut,gpu_list_reads=entry` | usuário (Windows) / planejador | `draw-path-plan.md` 32.115; `logs/2026-11-22-blocos1-4-99a68c0/` |
| 2 | **Desempenho do Ocarina** (Base+`pin`+`keep` 35,3 ms; Combo com camada 2 38,2 ms em `fa696baa`) | **Estudo 2 fechado** (`critical-path-study.md` 8): o trabalho do E (23,3 ms) já é o quadro das referências de uma thread de trás; a distância é tempo morto (fence forçado 5 ms, listas, passo travado). Plano SL-0 a SL-6. **SL-1 e SL-2 `em implementação`** (Frente acordada por evento; liberação atrás do fence, sem espera forçada): teto medido 3,5 ms na Base e 5 ms no Combo. SL-0 (PGO) com o usuário, sem código | codador / usuário (Windows) / planejador | `critical-path-study.md` 8; `draw-path-plan.md` 32.140 a 32.146 |
| 3 | **Memória de vídeo andando no Ocarina (VM-1)** | **Resolvido no `dev`, medido num par** (7.10.47): com `collector_reach=skip-free` o cache fica em 5,1 a 6,1 GB andando; em `legacy` vai a 10,5 GB. O quadro andando não mudou. Falta antes do `main`: custo da passada (VM-1-D2, com o codador) e imagem conferida nos dois modos | codador / usuário | `gpu-contract-inventory.md` 7.10.47 |
| 4 | **Revisão em lote para o `main`** | Aprovados até `648b357` (`32.47`, `32.52`, `32.58`, `32.59`), diffs de 2026-11-21 (`AUD-B1`, `AUD-D1`..`D7`, `L4-0`, `L4-1`) e **Blocos Críticos 1–4** (`32.87`, `32.102`, `32.104`, `32.113`, `32.114`) | planejador | `draw-path-plan.md` 32.58–32.115 |
| 5 | **Imagem do Ocarina (sombra/cena piscando) e jogos secundários** | Política `capture_compat=on` entregue e **aprovada** (`05a568ab`, `measurement.md` 5.1); pronta para captura multi-frame no Windows (Launch em `vibeden-cli.exe` no Nsight Graphics); S17/S18/S19 e `hwopus` 100 aguardam validação Windows | usuário (Windows) | `measurement.md` 5–5.1; `windows-pending.md`; `native-shader-gaps.md` S16.43 |
| 6 | **Lote A de estabilidade geral (A1–A6, Fritchii v6.2 / Lichii)** | Entregue (`153f33f`) e **aprovado** pelo revisor (`47e1440b`, 0 `[B]`, 4 `[D]`); já compilado em `824fb44e`, falta partida de estabilidade em outros jogos | usuário (Windows) | `architecture-plan.md` 14.6–14.7; `windows-pending.md` |

## 2. Em foco

Até três itens. O desenho de um item em foco pode morar aqui enquanto é decidido; quando fecha, desce para o doc da
área e aqui fica só a linha da seção 1.

- **VM-1 (`gpu-contract-inventory.md` 7.10.47):** resolvido no `dev` com `collector_reach=skip-free`; antes do `main` faltam o VM-1-D2 e a imagem conferida.
- **SL-1 e SL-2 (`critical-path-study.md` 8.6):** porte do modelo de fence do Lichii; entregues (32.149), falta a partida.
- **XP-4 lido (`draw-path-plan.md` 32.148):** draws repetidos 0,0%, palavras de lista repetidas 33,7%; as duas ideias de reaproveitamento caem e os contadores saem.

## 3. Esperando

| De quem | O quê | Onde |
| --- | --- | --- |
| Codador | Retirar os contadores do XP-4 (32.148); SL-1 e SL-2 (`critical-path-study.md` 8.6). Depois, VM-1-D2 (7.10.46) | `inbox/coder.md` |
| Revisor | Nada: experimento chega ao revisor na promoção (`AGENTS.md` 4.1) | `inbox/reviewer.md` |
| Usuário (Windows) | SL-1 e SL-2 entregues (32.149; opcional: SL-0, o build PGO): Base e Combo, com e sem as duas políticas, sem `keep`. Dizer se a imagem ficou igual nas partidas A e B do coletor. Segue aberta a **Etapa 1 do `32.115`** | `windows-pending.md`; `critical-path-study.md` 8.6 |

Sem pedido nem dono: `backlog.md`.

## 4. Decisões vigentes

Uma linha por decisão; a evidência e o que a derrubaria ficam na fonte. Mitigação nova (`AGENTS.md` 4.1) entra aqui.

| Decisão | Fonte |
| --- | --- |
| Velocidade e compatibilidade vencem arquitetura rígida; na dúvida, o rápido | `AGENTS.md` 1 e 4.1 |
| **Um planejador só** (exceto UI): desempenho, command lists escritas pela GPU, shaders, adaptações do Zelda e refatoração rumo ao `main` ficam com o mesmo planejador | `draw-path-plan.md` 25.2 |
| **Desempenho começa por experimento** (usuário, 2026-11-22): política desligada por padrão no `dev`, sem rodada de desenho nem revisão prévia, podendo seguir a referência; com ganho medido e imagem certa promove-se (desenho curto, testes, revisão do diff em lote, A/B); sem ganho apaga-se. [B] pede o caminho até o efeito | `AGENTS.md` 4.1; `roles/planner.md` 2; `roles/reviewer.md` 1 e 2; `history/agents-record.md` 5 |
| **Meta de desempenho no Ocarina (sacada): ~60 FPS (~16,7 ms)** — 20% acima do Fritchii `v6.0` (`c36d853`, 50 FPS), **sem caminho por jogo**; reescrita do draw em paralelo passa à frente de cortes pequenos (<3 ms/quadro não se inicia) | `draw-path-plan.md` 16; `performance-roadmap.md` 1, 5 |
| **Regra relaxada permitida sob política/chave** (usuário, 2026-11-18): pode ser padrão sem colateral grave (exato selecionável, modo no log, contador e conferência onde der); perfil por título fica no `backlog.md` | `performance-roadmap.md` 0 |
| Orçamento cumulativo contra âncora fixa (`AGENTS.md` 4); FE mira 30 FPS no console; medir em `Release`; custo no Bananza pede resolução de 5% em draws/s; conferir commit no título da janela | `perf-ledger.md` 2, 7; `src/CMakeLists.txt` |
| Grão segurado 4 B (`grain-4`), D1/T4.0/T4.1 ligados; janela de storage nativo 8 MiB (`MARK`/`SYNC`) | `t4-coherence-fix-plan.md` 4.1, 9; `gpu-contract-inventory.md` 7.9.22 |
| `gpu_written_lists=cut` padrão (sem ele Bananza e Ocarina perdem imagem); escrita além da marca do binding não entra na lista (`EDEN_NATIVE_SSBO_MARK_WINDOW_MIB=0` para exato) | `gpu-produced-data-plan.md` 15.25, 15.58 |
| `contained_images=discard` (mitigação com alarme `[ContainedImages]`), `native_gpu_time=nanoseconds`, `native_form_bits=warn`, HMMA compacto padrão, releitura de macro Switch 2 opt-in | `gpu-contract-inventory.md` 7.10.27; `ocarina-walk-design.md` 9.1; `native-shader-gaps.md` S16; `hmma-design.md` |
| `macro_memory_reads=snapshot` padrão **só no `dev`** (mitigação MD-D2; para o `main` o padrão de promoção é `drain`) | `draw-path-plan.md` 28.2, 29.5 |
| `render_thread=on` (PD-2 E4–E5) é **mitigação declarada, padrão `off`** até imagem/FPS validados no Windows (exato selecionável: `lent`/`off`) | `draw-path-plan.md` 29.6–29.12, 31, 32 |
| `acquire_answer=noted`, `native_acquire_fences=quiet` e `front_publish=back-idle` são **padrões no `dev` desde `66f9a9b`** (`draw-path-plan.md` 30.7; exatos selecionáveis: `drain`, `force`, `batch`); A/B no FE/DK e revisão de `30.6` devidos antes do `main` | `draw-path-plan.md` 30.2–30.7; `speed-round.md` V9 |
| `uniform_stream_reuse=keep` (`BC-U2`) é **mitigação relaxada declarada, padrão `off`** (só selecionável até inventário fechado de escritores e `keep-verify` zerado em jogo) | `draw-path-plan.md` 32.92 |
| Item de desempenho do Ocarina diz qual grandeza move (**fome do E** ou **maior estágio**, ms por quadro), a faixa prevista e o que o derruba, e ganha "previsto X, medido Y" depois da build; contador por sítio não decide | `draw-path-plan.md` 32.116; `PlanoCompartilhado.md` "Vetor" |
| `collector_reach=skip-free` (VM-1) é **mitigação declarada, padrão no `dev`**: a imagem que o coletor não pode tomar não gasta o teto de exame (exato selecionável: `legacy`); A/B contra `legacy` devido antes do `main` | `gpu-contract-inventory.md` 7.10.43 |
| No Ocarina, rodadas de desenho e revisão não são motivo para parar um item com ganho possível e sem colateral (usuário, 2026-11-22); o que para um item é a medida | `draw-path-plan.md` 32.124 |

## 5. Retirado

Conclusões que caíram e ainda enganam quem chega. As demais: `history/handoff-planner-record.md`.

| Conclusão | Por que caiu |
| --- | --- |
| "Reaproveitar o draw do quadro anterior" e "cache de command lists decodificadas" como alavancas | tetos medidos: 0,0% dos draws e 33,7% das palavras de lista repetem (`draw-path-plan.md` 32.148) |
| "`uniform_stream_reuse=keep` rende na Base" | par sem stats: 37,2 ms com, 36,9 ms sem (`draw-path-plan.md` 32.148) |
| "Na Base cortar trabalho do E quase não reduz o quadro", "o Combo chega a 42 a 48 e a 55 a 60 FPS com os Blocos Críticos" e "o escalonador de QMD na Frente é o último item" | `critical-path-study.md` 8.8: na Base o quadro acompanha o E; a distância para as referências é tempo morto, medido no kernel |
| "O lote XP leva o Combo a 27 a 31 ms" e "a forma da referência para a espera de fence e o acquire cabe numa política" | `direct` custou +15 ms e quebrou a imagem; `posted` trava antes do jogo (32.146); a camada 2 rendeu 1,3 a 2,5 ms; a referência usa um mecanismo maior (`draw-path-plan.md` 32.145) |
| "A reversão do 7.9 tirou uma correção de que o Ocarina dependia" | a reversão não toca o tradutor; a queda era o O5 (`ocarina-plan.md` O0.18.4) |
| "Vulkan emite `OpInterpolateAtCentroid` para FragCoord.w" como certo | o Vulkan não tem `FragCoord` centroid e o driver cai com a forma (O0.19.2) |
| "No FE cada binding nativo escrito tem 210 a 254 MiB" | o rótulo é a média de todos; o escrito é ~34 MiB por dispatch (`gpu-contract-inventory.md` 7.9.9) |
| "`C3-E1` corta ~985 polls/s de `AcquireEqual` via válvula e `C3-E2` (QMD inline) corta os ~1.650/s `fresh not met` no Ocarina" | `Wait` de 1 ms em `AcquireEqual` perde contador `N→N+1` e trava o boot (`Lote1-B1`); os ~1.650/s `fresh not met` vêm de **report 3D**, não de QMD (`draw-path-plan.md` 32.27) |
| "`C3-E4` no Bloco Crítico 3 publica `Report3D` e reativa a válvula para `AcquireGequal`" | `ProcessQueryGet` já publica `Report3D` e `OnPoll` já usa a válvula em `AcquireGequal`; os `1.052 polls/s` em `103726` são `OpAcquireEqual`, proibido por `C3-E1-B1`/`Lote1-B1` (`draw-path-plan.md` 32.89) |
| "`WaitSubmittedListCopyTick` congela F, E, R e o worker 9,26 ms por quadro" | era uma seleção de CvTrace no Combo, não uma medida por quadro; na Base essa espera é ~0,9 ms por quadro, e a fome do E é quase toda a espera forçada de fence (`PlanoCompartilhado.md`, Astra, "Opinião do planejador" 1 e "Vetor" 1) |
| "A espera forçada do acquire como tíquete (SP-T) recupera até 3,5 ms" | com as guardas de leitura e de publicação que a segurança exige, o E não recebe trabalho antes da entrega; fatia medida de 0,05 ms por quadro (`draw-path-plan.md` 32.130 e 32.131) |
| "O que enche a memória de vídeo andando é textura ASTC recomprimida" | o censo mostra `BadOverlap`; `CostlyLoad` fica estável (`gpu-contract-inventory.md` 7.10.43) |
| "A camada 2 leva o quadro a 18 a 22 ms" | o teto de 10,6 ms da Etapa 0 supunha tirar do E toda a gravação de draw; o lado de buffers, a busca de pipeline e os handles ficam no E, como no Fritchii; sobram ~5 ms (`draw-path-plan.md` 32.136) |
| "A espera forçada do acquire existe por fechar um lote novo no fim da fila" | o marcador é stub em 100% das esperas e a cauda é 1 µs de 0,99 ms; a espera é de fences reais já enfileirados (`draw-path-plan.md` 32.139) |
