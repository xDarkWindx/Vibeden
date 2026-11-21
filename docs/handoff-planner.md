# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- Parecer `32.63` (`54eafaf`) **fechou `BC1-B1`**, liberou os commits 0–2 (`BC1-0`, `PD2-SYNC-DIRTY`, `PD2-RT-MEMO`) e levantou 1 `[B]` tardio em `PD2-CARRY`: **`BC1-B2`** (`DrainCarriedOnEngine() → CounterReportAt → SyncOperation → CatchUpRender(SignalFence) → DrainCarriedOnEngine()` é reentrante).
- Delta de `BC1-B2` publicado em **`docs/draw-path-plan.md` 32.64** (`32.56` arquivada): `DrainCarriedOnEngine()` retira/move a fila antes de executar, adiciona guarda `bool draining_carried` (no-op explícito contado em `carried_drain_reentries` sob `BackStats`) e exige teste de reentrada + os 2 mutantes ("limpa só no fim" e "sem guarda").
- Próximo passo: assim que o revisor confirmar `BC1-B2` fechado em `32.64`, enviar pedido curto dos 4 commits (`BC1-0`, `PD2-SYNC-DIRTY`, `PD2-RT-MEMO`, `PD2-CARRY`) ao codador em `inbox/coder.md`.
- Bloqueio: nenhum (aguardando confirmação do delta `BC1-B2`).

## 2. Leia antes de agir
- `draw-path-plan.md` 32.62–32.64 e `inbox/reviewer.md`.
- `critical-path-study.md` 4 e 6 (árvore de Gargalos 1 → 4 e Protocolo Anti-Ciclo).

## 3. Aguardando validação
`windows-pending.md`: nada novo no Ocarina até o Bloco Crítico 1 entrar; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para revisor: **Delta de `BC1-B2` (`PD2-CARRY`, `draw-path-plan.md` 32.64)** · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Seguir o Protocolo Anti-Ciclo (`critical-path-study.md` 6): zero trabalho fora do caminho crítico (`CPUCore_0`, `VulkanWorker`, sites de `CatchUpRender` já zerados).
