# Plano

O que vem agora, em que ordem e com quem. É o lugar único da **ordem**; o **estado** de cada item fica no quadro do doc
dele (`README.md` diz qual). Dono: o planejador, que o reescreve (não acrescenta) a cada mudança de ordem.

Atualizado: 2026-11-19 · `dev` no commit deste arquivo · `main` em `85beb24` (marco de 2026-11-14).

## 1. Ordem agora

Segue `AGENTS.md` 1: abrir e chegar ao jogo, depois imagem e som, depois velocidade.

| # | O quê | Estado e próximo passo | Com quem | Onde |
| --- | --- | --- | --- | --- |
| 1 | **Desempenho do Ocarina rumo a 60 FPS (PD-2, afinidade, relógio JIT e políticas)** | `POL-FLIP` (`noted`/`quiet`/`back-idle`), `CLH-FIX`, `PD2-E4e`, `PD2-E5`, `GPU-AFFINITY` e `JIT-CLOCK` entregues no `dev` (`59b8855`); parecer `29.21` de `PD2-E4-B8` no revisor e nova rodada Windows (`render_thread=verify/on`, `gpu_thread_placement=pin`, `guest_counter_read=inline`, FE `acquire_answer=verify`, PGO) | codador, revisor, depois usuário | `draw-path-plan.md` 29.20–34; `performance-roadmap.md` |
| 2 | **Revisão em lote para o `main`** | Na fila do revisor após `PD2-E4-B8`: `acquire_answer` com tabela publicada (`30.6`), diffs de `PD2-E4e`/`PD2-E5`/`GPU-AFFINITY`/`JIT-CLOCK`, `hwopus` 100 (`game-notes.md` G4) e itens V (`speed-round.md` I) | revisor | `inbox/reviewer.md`; `draw-path-plan.md` 30.6–34 |
| 3 | **Custo de command lists escritas pela GPU (`gpu_written_lists=cut`)** | Padrão `cut` + `gpu_list_reads=auto` (LW-1c) entregues; falta `gpu_list_reads=verify` limpo nos jogos com listas antes do `main` | usuário (Windows) | `gpu-produced-data-plan.md` 15.58–15.65 |
| 4 | **Imagem do Ocarina (sombra piscando) e jogos secundários** | Sombra piscando adiada pelo usuário (2026-11-14) até avançar o FPS; S17/S18/S19 e `hwopus` 100 aguardam validação Windows | usuário decide | `native-shader-gaps.md` S16.43, S17–S19; `game-notes.md` G4 |

## 2. Em foco

Até três itens. O desenho de um item em foco pode morar aqui enquanto é decidido; quando fecha, desce para o doc da
área e aqui fica só a linha da seção 1.

Nenhum desenho em aberto aqui hoje.

## 3. Esperando

| De quem | O quê | Onde |
| --- | --- | --- |
| Codador | nenhum pedido; Partes 1–6 (`POL-FLIP`, `CLH-FIX`, `PD2-E4e`, `PD2-E5`, `GPU-AFFINITY`, `JIT-CLOCK`) entregues sem revisão do diff (`draw-path-plan.md` 31.1, 32.1, 34.3, 34.4; E5 com `WaitForIdle` e fences coalescidas ainda síncronos) | `inbox/coder.md` |
| Revisor | sétimo delta de E4, `PD2-E4-B8`: frente aceita em `CheckThirdThread` no intervalo de dreno completo (`draw-path-plan.md` 29.20); na fila depois: `acquire_answer` com tabela publicada (`30.6`), `PD2-E4e`/`E5`/`GPU-AFFINITY` e `hwopus` 100 (`game-notes.md` G4) | `inbox/reviewer.md` |
| Usuário (Windows) | após Parte 6: conferir `render_thread=verify/on` (E4e+E5), `gpu_thread_placement=pin`, `guest_counter_read=inline`, FE `acquire_answer=verify` e PGO MSVC | `windows-pending.md`; `draw-path-plan.md` 30.7–34 |

Sem pedido nem dono: `backlog.md`.

## 4. Decisões vigentes

Uma linha por decisão; a evidência e o que a derrubaria ficam na fonte. Mitigação nova (`AGENTS.md` 4.1) entra aqui.

| Decisão | Fonte |
| --- | --- |
| Velocidade e compatibilidade vencem arquitetura rígida; na dúvida, o rápido | `AGENTS.md` 1 e 4.1 |
| **Um planejador só** (exceto UI): desempenho, command lists escritas pela GPU, shaders, adaptações do Zelda e refatoração rumo ao `main` ficam com o mesmo planejador | `draw-path-plan.md` 25.2 |
| Itens de desempenho vão ao revisor **em lote, no fim**; até lá entram no `dev` como experimento declarado ou padrão sob política (`AGENTS.md` 4) | `draw-path-plan.md` 7.5; `unified-memory-plan.md` |
| **Meta de desempenho no Ocarina (sacada): ~60 FPS (~16,7 ms)** — 20% acima do Fritchii `v6.0` (`c36d853`, 50 FPS), **sem caminho por jogo**; reescrita do draw em paralelo passa à frente de cortes pequenos (<3 ms/quadro não se inicia) | `draw-path-plan.md` 16; `performance-roadmap.md` 1, 5 |
| **Regra relaxada permitida sob política/chave** (usuário, 2026-11-18): pode ser padrão sem colateral grave (exato selecionável, modo no log, contador e conferência onde der); perfil por título fica no `backlog.md` | `performance-roadmap.md` 0 |
| Orçamento cumulativo contra âncora fixa (`AGENTS.md` 4); FE mira 30 FPS no console; medir em `Release`; custo no Bananza pede resolução de 5% em draws/s; conferir commit no título da janela | `perf-ledger.md` 2, 7; `src/CMakeLists.txt` |
| Grão segurado 4 B (`grain-4`), D1/T4.0/T4.1 ligados; janela de storage nativo 8 MiB (`MARK`/`SYNC`) | `t4-coherence-fix-plan.md` 4.1, 9; `gpu-contract-inventory.md` 7.9.22 |
| `gpu_written_lists=cut` padrão (sem ele Bananza e Ocarina perdem imagem); escrita além da marca do binding não entra na lista (`EDEN_NATIVE_SSBO_MARK_WINDOW_MIB=0` para exato) | `gpu-produced-data-plan.md` 15.25, 15.58 |
| `contained_images=discard` (mitigação com alarme `[ContainedImages]`), `native_gpu_time=nanoseconds`, `native_form_bits=warn`, HMMA compacto padrão, releitura de macro Switch 2 opt-in | `gpu-contract-inventory.md` 7.10.27; `ocarina-walk-design.md` 9.1; `native-shader-gaps.md` S16; `hmma-design.md` |
| `macro_memory_reads=snapshot` padrão **só no `dev`** (mitigação MD-D2; para o `main` o padrão de promoção é `drain`) | `draw-path-plan.md` 28.2, 29.5 |
| `render_thread=on` (PD-2 E4–E5) é **mitigação declarada, padrão `off`** até imagem/FPS validados no Windows (exato selecionável: `lent`/`off`) | `draw-path-plan.md` 29.6–29.12, 31, 32 |
| `acquire_answer=noted`, `native_acquire_fences=quiet` e `front_publish=back-idle` são **padrões no `dev` desde `66f9a9b`** (`draw-path-plan.md` 30.7; exatos selecionáveis: `drain`, `force`, `batch`); A/B no FE/DK e revisão de `30.6` devidos antes do `main` | `draw-path-plan.md` 30.2–30.7; `speed-round.md` V9 |

## 5. Retirado

Conclusões que caíram e ainda enganam quem chega. As demais: `history/handoff-planner-record.md`.

| Conclusão | Por que caiu |
| --- | --- |
| "A reversão do 7.9 tirou uma correção de que o Ocarina dependia" | a reversão não toca o tradutor; a queda era o O5 (`ocarina-plan.md` O0.18.4) |
| "Vulkan emite `OpInterpolateAtCentroid` para FragCoord.w" como certo | o Vulkan não tem `FragCoord` centroid e o driver cai com a forma (O0.19.2) |
| "No FE cada binding nativo escrito tem 210 a 254 MiB" | o rótulo é a média de todos; o escrito é ~34 MiB por dispatch (`gpu-contract-inventory.md` 7.9.9) |
