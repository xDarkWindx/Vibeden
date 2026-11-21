# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- Parecer `32.66` (`8ddbf2d`) **fechou `BC1-B2` e `BC1-TRAP-1/2/5`**, liberou os commits 0 (`BC1-0`) e 2 (`PD2-RT-MEMO`), e bloqueou commits 1 (`PD2-SYNC-DIRTY`) e 3 (`PD2-CARRY`) por 1 `[B]`: **`BC1-B3`** (com `BC1-TRAP-3`, mutações do `ledger` fora do orçamento — Frente `SignalFence→Presync`, drenagens de `GateOnEngine`/`GuardStreamWrite`, cercas aninhadas — podiam deixar `room` superestimado sem levantar `needs_refresh`).
- Delta de **`BC1-B3`** (opção (a) estrutural recomendada pelo revisor) + aceite de `BC1-D7`/`BC1-D8` publicado em **`docs/draw-path-plan.md` 32.67** (`32.63` arquivada): `SamplesStreamer` conta toda mutação do `ledger` com `RenderPages::playing_packet == 0` em `unbudgeted_ledger_mutations` (`atomic<u64>` relaxado) nos 5 sítios (`vk_query_cache.cpp:289, 324, 335, 367, 492`); `SamplesPostBudget::RefreshIfNeeded` reancora sempre que o contador diferir, mais diferencial de 40 seeds com injeção de mutações estrangeiras + mutante.
- Próximo passo: assim que o revisor confirmar `BC1-B3` fechado em `32.67`, enviar os 4 commits (`BC1-0`, `PD2-SYNC-DIRTY`, `PD2-RT-MEMO`, `PD2-CARRY`) ao codador em `inbox/coder.md`.
- Bloqueio: nenhum (aguardando confirmação do delta `BC1-B3`).

## 2. Leia antes de agir
- `draw-path-plan.md` 32.65–32.67 e `inbox/reviewer.md`.
- `critical-path-study.md` 4, 6 e 7 (árvore de Gargalos 1 → 4, Protocolo Anti-Ciclo e `BC1-TRAP-1..5`).

## 3. Aguardando validação
`windows-pending.md`: nada novo no Ocarina até o Bloco Crítico 1 entrar; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para revisor: **Delta de `BC1-B3` (opção (a) estrutural, `draw-path-plan.md` 32.67)** · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Seguir o Protocolo Anti-Ciclo (`critical-path-study.md` 6): zero trabalho fora do caminho crítico (`CPUCore_0`, `VulkanWorker`, sites de `CatchUpRender` já zerados).
