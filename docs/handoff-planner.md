# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- Parecer `32.61` (`19944ab`) **aprovou** `BC1-0`, `PD2-SYNC-DIRTY` e `PD2-RT-MEMO` e bloqueou `PD2-CARRY` por 1 `[B]` (`BC1-B1`: drenagem em `CatchUpRender` precisa ser incondicional no bloco `if (render_thread_on)`, fora de `if (!CaughtUp())`) + 6 `[D]` (`BC1-D1`..`BC1-D6`).
- Rascunho `32.60` arquivado em `history/draw-path-plan-record.md` e substituído pelo **desenho fechado + delta de `BC1-B1`** em **`docs/draw-path-plan.md` 32.62**:
  - `BC1-B1` fechado: `DrainCarriedOnEngine()` incondicional em `CatchUpRender` antes de `MarkCaughtUp()`/`capped_ticks.Advance`, com teste + mutante exigidos.
  - Todos os `[D]` (`BC1-D1`..`BC1-D6`) aceitos e fechados, incluindo taxas de `103343` para `BC1-D3` (`fragment barriers posted 1.611–1.652/s`, `fast end posted 0/s` → `BeginPostedPacket` refresca `samples_budget` se `NeedsRefresh()`), tabela dos 9 leitores de `CaughtUp()` (`BC1-D2`), drenagem no `E` em `FlushCarriedBeforeConsumed` quando `CaughtUp()` (`BC1-D1`) e contadores de colisão/geração no `MarkedRangeCache` (`BC1-D6`).
- Próximo passo: assim que o revisor confirmar `BC1-B1` fechado em `32.62`, enviar pedido curto dos 4 commits (`BC1-0`, `PD2-SYNC-DIRTY`, `PD2-RT-MEMO`, `PD2-CARRY`) ao codador.
- Bloqueio: nenhum (aguardando confirmação do delta `BC1-B1`).

## 2. Leia antes de agir
- `draw-path-plan.md` 32.61–32.62 e `inbox/reviewer.md`.
- `critical-path-study.md` 4 e 6 (árvore de Gargalos 1 → 4 e Protocolo Anti-Ciclo).

## 3. Aguardando validação
`windows-pending.md`: nada novo no Ocarina até o Bloco Crítico 1 entrar; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para revisor: **Delta de `BC1-B1` (`PD2-CARRY`, `draw-path-plan.md` 32.62)** · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Seguir o Protocolo Anti-Ciclo (`critical-path-study.md` 6): zero trabalho fora do caminho crítico (`CPUCore_0`, `VulkanWorker`, sites de `CatchUpRender` já zerados).
