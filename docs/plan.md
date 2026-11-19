# Plano

O que vem agora, em que ordem e com quem. É o lugar único da **ordem**; o **estado** de cada item fica no quadro do doc
dele (`README.md` diz qual). Dono: o planejador, que o reescreve (não acrescenta) a cada mudança de ordem.

Atualizado: 2026-11-14 · `dev` no commit deste arquivo · `main` em `85beb24` (marco de 2026-11-14).

## 1. Ordem agora

Segue `AGENTS.md` 1: abrir e chegar ao jogo, depois imagem e som, depois velocidade.

| # | O quê | Estado e próximo passo | Com quem | Onde |
| --- | --- | --- | --- | --- |
| 1 | **Chão do Bananza em Fast:** etapa 1 do consumidor de command lists escritas pela GPU | FE resolvido; Ocarina: com `cut` o tradutor recusa programas da folhagem (gráficos e de compute) que o `off` nunca roda; Bananza: chão com ~28%, o dreno por entrada é o custo. Lote no codador: porte das recusas e medida para "página sem escrita nova não drena" (15.52). Meta: folhagem certa e sem custo (15.48). Padrão `off` | codador | `gpu-produced-data-plan.md` 15.50 a 15.52 |
| 2 | **Rodada de velocidade do Ocarina** (itens V): já no `dev` por cherry-pick, sem revisão do diff e sem build do usuário | escrever o pedido ao revisor quando a caixa dele esvaziar (V2.1, V3, V4, V7 passo 1, V8.3, V9, V10.3); rodada W.2 na sacada com `EDEN_BACK_THREAD_STATS=3` | planejador de desempenho, depois revisor e usuário | `speed-round.md` (quadro, I, W.2) |
| 3 | **Caminho do draw** (DP0 a DP6): draw guardado, escritas de macro em bloco e custos fixos; 30 dos 42 ms da trás na sacada | plano em rascunho, revisto pelo usuário (camadas e fronteiras, 3.1 a 3.3), ainda sem revisor; rodada de 2026-11-15 lida (15): E2a rende ~10% no FE (26 → 29 FPS sem estatísticas) e vira padrão no `dev`; MD com 0 diferenças e 91% de acerto no Ocarina, falta o FPS sem estatísticas (defeito de 5 FPS corrigido em `27f37e06`); a RTX aceita a memória unificada (UM-0). Próximos: geração do mapeamento no Ocarina, fences da frente no FE, UM-1, DT | planejador de desempenho | `draw-path-plan.md` |
| 4 | **Fila de desempenho** fora da rodada | na ordem de `perf-ledger.md` M.2; a rodada de velocidade executa parte dela (V8.2) | planejador | `perf-ledger.md` M.2 |
| 5 | **Imagem do Ocarina:** a sombra que pisca e a conferência dos meshes | adiadas pelo usuário (2026-11-14); entram na próxima rodada do Ocarina | usuário decide | `native-shader-gaps.md` S16.43, S16.56 |

## 2. Em foco

Até três itens. O desenho de um item em foco pode morar aqui enquanto é decidido; quando fecha, desce para o doc da
área e aqui fica só a linha da seção 1.

Nenhum desenho em aberto aqui hoje.

## 3. Esperando

| De quem | O quê | Onde |
| --- | --- | --- |
| Codador | fila restante (`GPU-AFFINITY`, `JIT-CLOCK`), uma por vez; `PD2-E4e` e `PD2-E5` entregues sem revisão do diff (`draw-path-plan.md` 31.1, 32.1; E5 com `WaitForIdle` e fences coalescidas ainda síncronos) | `inbox/coder.md` |
| Revisor | sétimo delta de E4, PD2-E4-B8: frente aceita em `CheckThirdThread` no intervalo de dreno completo (`draw-path-plan.md` 29.20); na fila depois: `acquire_answer` com tabela publicada (`30.6`) e diff do `hwopus` 100 (`game-notes.md` G4) | `inbox/reviewer.md` |
| Usuário (Windows) | após as partes do codador: conferir `render_thread=verify/on` (E4e+E5), FE `acquire_answer=verify` e PGO MSVC | `windows-pending.md`; `draw-path-plan.md` 30.7–32 |
| Planejador | conferir se os branches `coder-logs5` e `coder-tools` do remoto ainda têm algo fora do `dev` (os commits citados em `handoff-coder.md` estão no `dev`: verificado por assunto em 2026-11-14) | — |

Sem pedido nem dono: `backlog.md`.

## 4. Decisões vigentes

Uma linha por decisão; a evidência e o que a derrubaria ficam na fonte. Mitigação nova (`AGENTS.md` 4.1) entra aqui.

| Decisão | Fonte |
| --- | --- |
| Velocidade e compatibilidade vencem arquitetura rígida; na dúvida, o rápido | `AGENTS.md` 1 e 4.1 |
| **Um planejador só** (usuário, 2026-11-16: "não tem outro planejador no momento; avoque as competências de qualquer outro planejador"): desempenho, command lists escritas pela GPU, tradução de shaders, adaptações do Zelda e a refatoração rumo ao `main` são do mesmo planejador, que ordena tudo por `AGENTS.md` 1. Substitui a divisão de 2026-11-14 | `draw-path-plan.md` 25.2 |
| Os itens de desempenho vão ao revisor **em lote, no fim**; até lá entram no `dev` como experimento declarado com padrão inerte ou como estatística. O plano pode reescrever e desacoplar da arquitetura herdada do yuzu (usuário, 2026-11-15) | `draw-path-plan.md` 7.5; `unified-memory-plan.md` |
| **Meta de desempenho: Ocarina a 60 FPS.** As regras de processo cedem a ela: itens entram ligados por padrão no `dev` quando a conferência der zero diferença, sem esperar revisão nem A/B formal; o que quebrar volta por política (usuário, 2026-11-16) | `draw-path-plan.md` 16 |
| Desempenho: **a reescrita do draw em paralelo passa à frente dos cortes pequenos**; o caminho em ordem, com portões, está em `performance-roadmap.md` 5 (PD-1b, perfil de CPU, esperas da placa, PD-2). Corte com teto abaixo de 3 ms por quadro não se inicia. | usuário, 2026-11-16 |
| **Alvo de desempenho do Ocarina: 20% acima do fork mais rápido na mesma cena e máquina** (sacada). Referência desde 2026-11-18: **Fritchii `v6.0` (`c36d853`), 50 FPS (20,8 ms)** na captura do usuário, com o Max Resolution desligado lá ("up to 1080p") e shaders ainda em preparo: alvo **~60 FPS, ~16,7 ms** (`performance-roadmap.md` 1), **sem caminho por jogo**. Antes: Lichii `build-341` a 43 (alvo ~52). O Lichii segue a fonte primária de pesquisa (`reference/README.md`). | usuário, 2026-11-16; referência trocada em 2026-11-17 e 2026-11-18 |
| Orçamento cumulativo contra âncora fixa; decide o tempo de quadro, não o tempo da trás por draw | `AGENTS.md` 4; `perf-ledger.md` 2 |
| O FE mira 30 FPS no console: a meta da praça é contra um teto de 30 | `perf-ledger.md` 7 |
| Custo no Bananza só se afirma com método que resolva 5% em draws/s | `history/planner-2026-11.md` 4.1 |
| Medir em `Release`, nos dois braços | `src/CMakeLists.txt` |
| O `dev` compila no MSVC antes de qualquer roteiro, e o roteiro manda conferir o commit no título da janela | `history/handoff-planner-record.md` |
| Nenhuma rodada pedida ao usuário até um build em que se esperem as sombras na cabana e ≥40 FPS parado nela (usuário, 2026-11-12) | `history/handoff-planner-record.md` |
| Grão segurado de 4 B como padrão (mitigação; `EDEN_DIRTY_GRAIN=64` volta ao legado) | `t4-coherence-fix-plan.md`, resumo e 4.1 |
| D1, T4.0 e T4.1 sempre ligados | `t4-coherence-fix-plan.md` 9 |
| Binding de ponteiro nativo até o limite do host; marca e sincronização por janela de 8 MiB (mitigação, confirmada pelo usuário) | `gpu-contract-inventory.md` 7.9.22 |
| Command lists escritas pela GPU: escrita da GPU além da marca do binding nunca chega à command list (limite aceito pelo usuário em 2026-11-14, com contador e log; exato: `EDEN_NATIVE_SSBO_MARK_WINDOW_MIB=0`; retirada: contador com imagem errada em qualquer jogo ⇒ alcance provado cobre o produtor) | `gpu-produced-data-plan.md` 15.25 |
| Command lists escritas pela GPU: **`cut` é o padrão** (sem ele o Bananza e o Ocarina perdem imagem); o custo do mecanismo é o item de desempenho mais alto (usuário, 2026-11-16; substitui 15.48) | `gpu-produced-data-plan.md` 15.58 |
| `contained_images=discard` (mitigação): imagem contida num alvo criado por clear que a cobre é apagada sem download, com alarme | `gpu-contract-inventory.md` 7.10.27 |
| `macro_memory_reads=snapshot` é padrão **só no `dev`**, como mitigação declarada (**MD-D2**, antes MD-B1; revisor, `draw-path-plan.md` 29.5): a foto não garante a palavra certa na primeira escrita de um draw numa página nem em escrita em imagem, sem caso observado em jogo. **Ponto cego:** `written_during_drain` só cobre página de buffer que ganha bit em leitura já drenada; não conta acertos nem imagens. **Volta a `drain`** com divergência de palavras ou efeito em jogo atribuível ao modo. **Para o `main`, o padrão da promoção é `drain`**; virar esse padrão pede decisão e validação próprias | `draw-path-plan.md` 28.2 |
| `render_thread=on` (PD-2 E4) é **mitigação declarada, padrão `off`**: a render lê memória do jogo que a trás, à frente, pode ter escrito. Evidência: o Fritchii v6 roda assim a 50 FPS na sacada (nós 20). Guardado: páginas de imagem, shader e pools TIC/TSC por página de dispositivo. **Deixas contadas** na linha `Render thread`: leitura adiantada de imagem, pool não mapeado na marca, pools além de 8, remap entre a conferência da guarda e a cópia; alarmes "E waited for R holding a cache lock", "waits that could not move the cap" e "third thread" (29.16) têm de dar 0. Exato selecionável: `lent`, `off`. **Sai** com imagem errada num jogo de referência e um desses contadores acima de zero na cena | `draw-path-plan.md` 29.6, 29.10, 29.12 |
| `acquire_answer=noted` (C-3 relaxado) é **mitigação declarada, padrão `drain` até validar em `verify`** (C3-B2 fechado em 30.5): responde o acquire GEQUAL pela última liberação anotada, sem drenar a trás. Evidência: o Lichii roda assim; aqui a regra exata só respondia 24 de 2.460 acquires/s. Responde por liberação anotada na fila ou pelo valor que a trás publicou ao escrever a palavra (30.6); não lê memória do jogo; a tabela não vê escrita da CPU do jogo (`verify` conta `wrong`/`decreased`). Exato selecionável: `drain`. **Vira padrão** com C3-B2 fechado e `unlanded` em 0 no Zelda e no FE; **sai** com `unlanded` acima de zero ou trava atribuível | `draw-path-plan.md` 30.2–30.3 |
| **Regra relaxada é permitida, inclusive para comandos, desde que controlada por política ou chave** (usuário, 2026-11-18). **O relaxado pode ser o padrão quando não tem colateral grave e segue o princípio de rápido e compatível**; quando tem colateral num jogo, sai do padrão e fica selecionável, nunca por `if` no código. Cada peça: exato selecionável, modo efetivo no log, contador do relaxamento e, onde der, conferência; nada falha em silêncio. **Rigor continua, mas não trava:** duas rodadas na mesma peça sem ganho nem decisão, ou resíduo só teórico, entra a forma relaxada declarada e a fila segue (`AGENTS.md` 1 e 4, reescritos com autorização do usuário). O perfil por título é ajuste fino para quem quiser e fica no `backlog.md` | `performance-roadmap.md` 0 |
| Relógio de GPU em nanossegundos para canal nativo (`native_gpu_time=nanoseconds`) | `ocarina-walk-design.md` 9.1 |
| `native_form_bits=warn` (mitigação): bit que a forma não modela é baixado como antes, com aviso | `native-shader-gaps.md` S16 |
| `native_acquire_fences=force` continua o padrão (`idle` quebra o brilho do Ocarina; `quiet` espera a sacada) | `speed-round.md` V1.5, V9 |
| HMMA compacto como padrão; inline só sob guarda de predicado | `hmma-design.md` |
| Releitura de macro do Switch 2 continua opt-in | `gpu-produced-data-plan.md`, topo |

## 5. Retirado

Conclusões que caíram e ainda enganam quem chega. As demais: `history/handoff-planner-record.md`.

| Conclusão | Por que caiu |
| --- | --- |
| "A reversão do 7.9 tirou uma correção de que o Ocarina dependia" | a reversão não toca o tradutor; a queda era o O5 (`ocarina-plan.md` O0.18.4) |
| "Vulkan emite `OpInterpolateAtCentroid` para FragCoord.w" como certo | o Vulkan não tem `FragCoord` centroid e o driver cai com a forma (O0.19.2) |
| "No FE cada binding nativo escrito tem 210 a 254 MiB" | o rótulo é a média de todos; o escrito é ~34 MiB por dispatch (`gpu-contract-inventory.md` 7.9.9) |
