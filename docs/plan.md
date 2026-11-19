# Plano

O que vem agora, em que ordem e com quem. É o lugar único da **ordem**; o **estado** de cada item fica no quadro do doc
dele (`README.md` diz qual). Dono: o planejador, que o reescreve (não acrescenta) a cada mudança de ordem.

Atualizado: 2026-11-19 · `dev` no commit deste arquivo · `main` em `85beb24` (marco de 2026-11-14).

## 1. Ordem agora

Segue `AGENTS.md` 1: abrir e chegar ao jogo, depois imagem e som, depois velocidade.

| # | O quê | Estado e próximo passo | Com quem | Onde |
| --- | --- | --- | --- | --- |
| 1 | **Desempenho do Ocarina rumo a 60 FPS (PD-2, afinidade, relógio JIT e políticas)** | Todo o lote aprovado pelo revisor até `bf4244e` (0 `[B]` abertos, incluindo `PD2-E5-B3/B4'` em 32.9); bola na bateria Windows (`render_thread=verify/on` com `ResetCounter` postado, `pin`, `inline`, FE `acquire_answer=verify`, Bananza, PGO MSVC) | usuário (Windows) | `windows-pending.md`; `draw-path-plan.md` 30.7–34 |
| 2 | **Revisão em lote para o `main`** | Lote inteiro aprovado até `bf4244e` (`PD2-E4-B8`, `front_publish`, `quiet`, `MacroEnd`, `CLH-FIX`, `GPU-AFFINITY`, `JIT-CLOCK`, `C3-B3`, `PD2-E4e-B1`, `PD2-E5-B1/B2/B3/B4'`, `capture_compat`); próxima revisão em lote: itens V (`speed-round.md` I) quando enfileirados | planejador → revisor | `draw-path-plan.md` 32.9; `speed-round.md` I |
| 3 | **Custo de command lists escritas pela GPU (`gpu_written_lists=cut`)** | Padrão `cut` + `gpu_list_reads=auto` (LW-1c) entregues; falta `gpu_list_reads=verify` limpo nos jogos com listas antes do `main` | usuário (Windows) | `gpu-produced-data-plan.md` 15.58–15.65 |
| 4 | **Imagem do Ocarina (sombra/cena piscando) e jogos secundários** | Política `capture_compat=on` entregue e **aprovada** (`05a568ab`, `measurement.md` 5.1); pronta para captura multi-frame no Windows (Launch em `vibeden-cli.exe` no Nsight Graphics); S17/S18/S19 e `hwopus` 100 aguardam validação Windows | usuário (Windows) | `measurement.md` 5–5.1; `windows-pending.md`; `native-shader-gaps.md` S16.43 |
| 5 | **Lote A de estabilidade geral (A1–A6, Fritchii v6.2 / Lichii)** | Desenho fechado em `architecture-plan.md` 14 (6 correções de crash/OOM/shutdown sem `if` por jogo e sem tocar `src/yuzu/`); revisão do desenho: **bloqueado** (A4-B1, A3-B2, A6-B3, `architecture-plan.md` 14.3); o planejador fecha os 3 [B] e só então a caixa segue ao codador | codador, depois revisor | `architecture-plan.md` 14; `inbox/coder.md` |

## 2. Em foco

Até três itens. O desenho de um item em foco pode morar aqui enquanto é decidido; quando fecha, desce para o doc da
área e aqui fica só a linha da seção 1.

Nenhum desenho em aberto aqui hoje.

## 3. Esperando

| De quem | O quê | Onde |
| --- | --- | --- |
| Codador | Lote A de estabilidade geral (A1–A6), **retido até o planejador fechar os 3 [B] do parecer** | `inbox/coder.md`; `architecture-plan.md` 14.3 |
| Revisor | caixa vazia (lote anterior aprovado até `bf4244e`, 0 `[B]` abertos) | `inbox/reviewer.md` |
| Usuário (Windows) | rodada do `dev` (`bf4244e`+): `render_thread=verify/on` com `ResetCounter` postado, `pin`, `inline`, FE `acquire_answer=verify`, Bananza, PGO MSVC e captura Nsight com `capture_compat=on` | `windows-pending.md`; `draw-path-plan.md` 30.7–34 |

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
