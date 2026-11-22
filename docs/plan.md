# Plano

O que vem agora, em que ordem e com quem. É o lugar único da **ordem**; o **estado** de cada item fica no quadro do doc
dele (`README.md` diz qual). Dono: o planejador, que o reescreve (não acrescenta) a cada mudança de ordem.

Atualizado: 2026-11-22 · `dev` no commit deste arquivo · `main` em `85beb24` (marco de 2026-11-14).

## 1. Ordem agora

Segue `AGENTS.md` 1: abrir e chegar ao jogo, depois imagem e som, depois velocidade.

| # | O quê | Estado e próximo passo | Com quem | Onde |
| --- | --- | --- | --- | --- |
| 1 | **Desempenho do Ocarina rumo a 60 FPS (Grafo do Caminho Crítico: Gargalos 1 → 2 → 3 → 4)** | **Bloco 1** (`32.87`), **Bloco 2** (`32.102`), **`LW-2b`** e **`FM-1`** (`32.104`) **aprovados**; delta **`QC-1`** (`abade68e`, `32.108`) em **revisão de diff** (`inbox/reviewer.md`); micro-delta final **`BC3-B7`** (2 sítios + CRLF) + **`BC4-B1`** (capacidade geométrica) (`32.109`, `BC4-B2` já fechado) **despachado ao codador** (`inbox/coder.md`) | codador / revisor / usuário (Windows) | `draw-path-plan.md` 32.88–32.109; `critical-path-study.md` 1–7; `inbox/` |
| 2 | **Revisão em lote para o `main`** | Aprovados até `648b357` (`32.47`, `32.52`, `32.58`, `32.59`), diffs de 2026-11-21 (`AUD-B1`, `AUD-D1`..`D7`, `L4-0`, `L4-1`), **Blocos 1–2** (`32.87`, `32.102`) e **`LW-2b`/`FM-1`** (`32.104`) | planejador | `draw-path-plan.md` 32.58–32.109 |
| 3 | **Custo de command lists escritas pela GPU (`gpu_written_lists=cut`, `LW-2b`)** | `LW-2` passo (a) **validado no Windows (`103534`, `verify` 0 divergências em 1.130/s)**; `LW-2b` aprovado no diff (`4850e0a7`, `32.104`), Windows pendente | usuário (Windows) | `draw-path-plan.md` 32.89, 32.104; `critical-path-study.md` 2, 4 |
| 4 | **Imagem do Ocarina (sombra/cena piscando) e jogos secundários** | Política `capture_compat=on` entregue e **aprovada** (`05a568ab`, `measurement.md` 5.1); pronta para captura multi-frame no Windows (Launch em `vibeden-cli.exe` no Nsight Graphics); S17/S18/S19 e `hwopus` 100 aguardam validação Windows | usuário (Windows) | `measurement.md` 5–5.1; `windows-pending.md`; `native-shader-gaps.md` S16.43 |
| 5 | **Lote A de estabilidade geral (A1–A6, Fritchii v6.2 / Lichii)** | Entregue (`153f33f`) e **aprovado** pelo revisor (`47e1440b`, 0 `[B]`, 4 `[D]`); já compilado em `824fb44e`, falta partida de estabilidade em outros jogos | usuário (Windows) | `architecture-plan.md` 14.6–14.7; `windows-pending.md` |

## 2. Em foco

Até três itens. O desenho de um item em foco pode morar aqui enquanto é decidido; quando fecha, desce para o doc da
área e aqui fica só a linha da seção 1.

- **Blocos 1, 2, `LW-2b` e `FM-1` aprovados** (`32.87`, `32.102`, `32.104`); delta **`QC-1`** (`abade68e`, `32.108`) em revisão de diff (`inbox/reviewer.md`); micro-delta final **`BC3-B7` (2 sítios + CRLF) + `BC4-B1`** (`32.109`) despachado ao codador (`inbox/coder.md`).

## 3. Esperando

| De quem | O quê | Onde |
| --- | --- | --- |
| Codador | Micro-delta final **`BC3-B7`** (textura + `remap_const` + CRLF) + **`BC4-B1`** (capacidade geométrica `<= 64 KiB`) — 2 commits sobre `ee9614b`, relato `32.110` | `inbox/coder.md`; `draw-path-plan.md` 32.109 |
| Revisor | Diff do delta **`QC-1`** (`abade68e`, `BC4-B3`/`BC4-B4`, relato `32.108`) | `inbox/reviewer.md`; `draw-path-plan.md` 32.107–32.108 |
| Usuário (Windows) | A/B dos **Blocos Críticos 1 e 2** + `LW-2b`/`FM-1` (aprovados); pendentes antigos quando quiser: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on` | `windows-pending.md`; `critical-path-study.md` 6 |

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
| `uniform_stream_reuse=keep` (`BC-U2`) é **mitigação relaxada declarada, padrão `off`** (só selecionável até inventário fechado de escritores e `keep-verify` zerado em jogo) | `draw-path-plan.md` 32.92 |

## 5. Retirado

Conclusões que caíram e ainda enganam quem chega. As demais: `history/handoff-planner-record.md`.

| Conclusão | Por que caiu |
| --- | --- |
| "A reversão do 7.9 tirou uma correção de que o Ocarina dependia" | a reversão não toca o tradutor; a queda era o O5 (`ocarina-plan.md` O0.18.4) |
| "Vulkan emite `OpInterpolateAtCentroid` para FragCoord.w" como certo | o Vulkan não tem `FragCoord` centroid e o driver cai com a forma (O0.19.2) |
| "No FE cada binding nativo escrito tem 210 a 254 MiB" | o rótulo é a média de todos; o escrito é ~34 MiB por dispatch (`gpu-contract-inventory.md` 7.9.9) |
| "`C3-E1` corta ~985 polls/s de `AcquireEqual` via válvula e `C3-E2` (QMD inline) corta os ~1.650/s `fresh not met` no Ocarina" | `Wait` de 1 ms em `AcquireEqual` perde contador `N→N+1` e trava o boot (`Lote1-B1`); os ~1.650/s `fresh not met` vêm de **report 3D**, não de QMD (`draw-path-plan.md` 32.27) |
| "`C3-E4` no Bloco Crítico 3 publica `Report3D` e reativa a válvula para `AcquireGequal`" | `ProcessQueryGet` já publica `Report3D` e `OnPoll` já usa a válvula em `AcquireGequal`; os `1.052 polls/s` em `103726` são `OpAcquireEqual`, proibido por `C3-E1-B1`/`Lote1-B1` (`draw-path-plan.md` 32.89) |
