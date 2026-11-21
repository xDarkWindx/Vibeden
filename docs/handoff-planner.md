# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- Pareceres `32.58` e `32.59` (`95a660b`) **aprovaram** todos os diffs de 2026-11-21 (`AUD-B1`, `AUD-D1`..`D7`, `L4-0`, `L4-1`, 0 `[B]`); seções concluídas `32.52`..`32.54`, `32.57` arquivadas em `history/draw-path-plan-record.md`.
- Aberto o rascunho de desenho do **Bloco Crítico 1** em **`docs/draw-path-plan.md` 32.60** (4 commits: `BC1-0`, `PD2-SYNC-DIRTY`, `PD2-RT-MEMO`, `PD2-CARRY`), já decidindo todos os `[D]` de 32.58–32.59 (`L4-D14`+`L4-D17` opção (a), `L4-D15`, `L4-D18`, `L4-D19`, `AUD-D8`, `L4-D16`):
  - **Achado verificado no código/perfil (`PD2-RT-MEMO`):** `NoteRenderTargets` já tinha `rt_key` de 1 entrada, mas sofria `2.403/s` misses (`2,55%` de `E`) ao alternar entre RTs já marcados na mesma geração + `0,62%` de `memcmp` nos 8 slots de `regs.rt` → desenho usa `RenderPages::MarkedRangeCache` por geração (commitado só após `GuardStable`) + `RenderTargetKey` só nos slots ativos.
  - **`PD2-SYNC-DIRTY`:** `Pack` vazio em O(1) + `ShouldSyncView` (`Maxwell3D::view_epoch`) + `SamplesPostBudget::MarkCaughtUp()` (refresh preguiçoso sempre com regiões, zerando `SamplesPressure` em rajadas de `AccelerateInlineToMemory` e fechando `L4-D17`).
  - **`PD2-CARRY`:** porte próprio melhorado de `FRITCHII_ONEF_CARRY_OPS` com `CarriedQueue<8>` tipada em `PostedSlot`, `HasUnplayedWork()` protegendo `SamplesPostBudget` e `GuardStreamWrite`, `DrainCarriedOnEngine()` em `CatchUpRender`/`GateOnEngine` e `flush_carried_hook` antes de `GpuSplit::StoreConsumed`.
- Próximo passo: receber parecer do revisor sobre `32.60`, fechar o desenho e enviar pedido curto ao codador.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.58–32.60 e `inbox/reviewer.md`.
- `critical-path-study.md` 4 e 6 (árvore de Gargalos 1 → 4 e Protocolo Anti-Ciclo).

## 3. Aguardando validação
`windows-pending.md`: nada novo no Ocarina até o Bloco Crítico 1 entrar; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para revisor: **Desenho em rodada única do Bloco Crítico 1 (`draw-path-plan.md` 32.60)** · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Seguir o Protocolo Anti-Ciclo (`critical-path-study.md` 6): zero trabalho fora do caminho crítico (`CPUCore_0`, `VulkanWorker`, sites de `CatchUpRender` já zerados).
