# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Bloco Crítico 1** (`32.65`–`32.68`) segue com o codador (`inbox/coder.md`; relato reservado em `32.69`).
- Parecer `32.71` (`434431e`) bloqueou o Bloco Crítico 2 por 5 `[B]` (`BC2-B1`..`BC2-B5`) + 1 `[D]` (`BC2-D1`). Todos foram aceitos e fechados no delta **`docs/draw-path-plan.md` 32.72** (`32.70` arquivada no registro) enviado ao revisor (`inbox/reviewer.md`):
  - `BC2-B1` (`RT-M1`): classificação em 2 etapas (`index_conversion` só pós-lookup de pipeline para não-Mesh).
  - `BC2-B2` (`PD2-WFI`): `BeginPostedPacket()` antes de preparar, `DetachDrawCommands` explícito, `played.Done()` só após replay + cópias + barreira.
  - `BC2-B3` (`PD2-WFI`): `wfi_targets.clear()` no topo de `BufferOperations` + `WfiTargetRetention` via `RetainCommandBuffer` (`buffer_cache.h:3538`) retendo buffers até `scheduler.IsFree(gpu_tick)`.
  - `BC2-B4` (`PD2-WFI`): `NotifyWFISamplesOnly()` em `R` (nunca toca `TFB`/`Payload`/`Primitives`) + recusa em `E` se `transform_feedback_enabled != 0 || tfb_active_since_wfi`.
  - `BC2-B5` + `BC2-D1`: funil único `NoteSamplesSyncRange(addr, width)` (4/8 B inclusive cruzando borda de 4 KiB) + checagem antes de `IsHostSynced` (zero perda silenciosa).
- Próximo passo: receber parecer do revisor sobre `32.72` e a entrega do codador sobre o Bloco Crítico 1 (`32.69`).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.65–32.72, `inbox/coder.md` e `inbox/reviewer.md`.
- `critical-path-study.md` 4, 6 e 7.

## 3. Aguardando validação
`windows-pending.md`: nada novo no Ocarina até o Bloco Crítico 1 (ou 1+2) entrar; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **Bloco Crítico 1 (4 commits)** · `inbox/coder.md`.
- Para revisor: **Delta de `BC2-B1`..`BC2-B5` + `BC2-D1` (Bloco Crítico 2, `draw-path-plan.md` 32.72)** · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Seguir o Protocolo Anti-Ciclo (`critical-path-study.md` 6): zero trabalho fora do caminho crítico (`CPUCore_0`, `VulkanWorker`, sites de `CatchUpRender` já zerados).
