# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- Revisão crítica sênior (a pedido do usuário) de todo o desenho do **Bloco Crítico 1** (`32.60`, `32.62`, `32.64`) contra o código real e `docs/critical-path-study.md`, publicada em **`docs/draw-path-plan.md` 32.65** (`32.62` e `32.64` arquivadas no registro).
- Além de fechar **`BC1-B2`** (`32.63`), `32.65` identificou e blindou **5 armadilhas (`BC1-TRAP-1..5`)** que fariam o Bloco Crítico 1 devolver o ganho: (1) `BC1-TRAP-1`: removido o gancho incondicional em `GpuSplit::StoreConsumed` (que emitiria ~30.000 `CarriedOnly`/s nos `38.907` lotes/s da Frente; agora `FlushCarriedOnBack` só roda quando o anel de `E` esvazia ou quando a Frente espera); (2) `BC1-TRAP-2`: `CatchUpRender` retorna no topo quando `draining_carried == true`, evitando que `CounterReportAt → SyncOperation → CatchUpRender(SignalFence)` dispare `SyncViewEngine()` a cada report drenado; (3) `BC1-TRAP-3`: `SamplesPostBudget` só chama `SamplesPressure(true)` quando `needs_refresh == true` ou quando a reserva falharia/gastaria pacote; (4) `BC1-TRAP-4`: `SamplesPressure` e `TryReserveReset` modelam `tail_has_report` e `last_is_zeroing`, eliminando o esgotamento falso de `room.slices` em `ResetCounter` (~600 catch-ups/s em `query` em `103343`); (5) `BC1-TRAP-5`: `view_epoch` sem incremento duplicado no funil.
- Próximo passo: após confirmação do revisor sobre `32.65`, enviar os 4 commits (`BC1-0`, `PD2-SYNC-DIRTY`, `PD2-RT-MEMO`, `PD2-CARRY`) ao codador em `inbox/coder.md`.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.65 e `inbox/reviewer.md`.
- `critical-path-study.md` 4 e 6 (árvore de Gargalos 1 → 4 e Protocolo Anti-Ciclo).

## 3. Aguardando validação
`windows-pending.md`: nada novo no Ocarina até o Bloco Crítico 1 entrar; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para revisor: **Fechamento corrigido do Bloco Crítico 1 (`BC1-B2` + `BC1-TRAP-1..5`, `draw-path-plan.md` 32.65)** · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Seguir o Protocolo Anti-Ciclo (`critical-path-study.md` 6): zero trabalho fora do caminho crítico (`CPUCore_0`, `VulkanWorker`, sites de `CatchUpRender` já zerados).
