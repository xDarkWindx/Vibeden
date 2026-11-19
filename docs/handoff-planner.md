# Handoff: planejador

Atualizado: 2026-11-19 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Em curso: fechar correções abertas antes de novas implementações; 7º delta de E4 (`PD2-E4-B8`, `2ad9858`) entregue ao revisor (`draw-path-plan.md` 29.20) e conflito de `validation-log.md` limpo (`b2e68ba`).
- Próximo passo: parecer do revisor em `draw-path-plan.md` 29.21 e partidas do usuário no Windows · quem: revisor e usuário · pronto quando: B8 fechado e logs do Zelda analisados.
- Bloqueio: nenhum no código; caixa do revisor ocupada por `PD2-E4-B8` (depois entra revisão de `acquire_answer` 30.6).

## 2. Leia antes de agir
- `draw-path-plan.md` 29.18–29.20 e 30.6: estado de `render_thread=on` e `acquire_answer`.
- `performance-roadmap.md` 6: partidas pedidas ao usuário no Windows.

## 3. Aguardando validação
`windows-pending.md`. Partidas imediatas (Zelda na sacada, `EDEN_BACK_THREAD_STATS=1`, sem `render_thread`): (1) base sem política; (2) `acquire_answer=verify`; (3) `acquire_answer=noted`; (4) `native_acquire_fences=quiet`; (5) `front_publish=back-idle`. Opcionais: FE `acquire_answer=verify` e PGO MSVC (`vibeden.ps1 -Pgo`).

## 4. Passagens em aberto
- Para revisor: 7º delta de E4 (`PD2-E4-B8`) · `inbox/reviewer.md`, `draw-path-plan.md` 29.20.
- Próximos da fila (após parecer/logs): revisão de `acquire_answer` (30.6), virada de padrão só do que ganhar no A/B, afinidade (`gpu_thread_placement`), relógio inline do JIT, E5/tabelas de handle de `render_thread=on`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `tools/qt-library-harness/`).
- `command-list-harness` não compila no `dev`; `gpu_split.cpp` e `vk_rasterizer.cpp` ficam `not checked` no `msvc-check` sem Boost na nuvem.
