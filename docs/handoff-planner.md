# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Bloco Crítico 1** (`32.65`–`32.68`) está com o codador (`inbox/coder.md`; relato reservado em `32.69`).
- Aberto o rascunho de desenho do **Bloco Crítico 2 (`RT-M1` + `PD2-WFI`)** em **`docs/draw-path-plan.md` 32.70** (`32.66` arquivada no registro) e enviado ao revisor (`inbox/reviewer.md`):
  - `RT-M1` (localizada, `-1,42 ms/f` de `Park`): `vk_graphics_pipeline.cpp` já suporta Mesh em `split_body`, `CaptureHandles` e `ConfigureSplitImpl`; basta liberar em `TryPostDraw` (`index_conversion = false`, `LaunchOf`/`CheckDraw`) e chamar `DrawMeshTasksEXT` em `PlayDraw`.
  - `PD2-WFI` (contrato, `-1,48 ms/f` de `Park`): `E` resolve os destinos de `SyncWrites` (`ObtainCPUBuffer` sob `buffer_cache.mutex` + `DrawCommandsScope` + `SubmitGate`) e roda `AccumulateFlushes()`; `R` repete `slot.cont.commands`, roda `NotifyWFI()` usando `t_wfi_sync_targets` (zero lock em `buffer_cache.mutex`, `SealCause::Sync`) e grava a barreira WFI.
- Próximo passo: receber parecer do revisor sobre `32.70` e a entrega do codador sobre o Bloco Crítico 1 (`32.69`).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.65–32.70, `inbox/coder.md` e `inbox/reviewer.md`.
- `critical-path-study.md` 4, 6 e 7.

## 3. Aguardando validação
`windows-pending.md`: nada novo no Ocarina até o Bloco Crítico 1 (ou 1+2) entrar; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **Bloco Crítico 1 (4 commits)** · `inbox/coder.md`.
- Para revisor: **Desenho em rodada única do Bloco Crítico 2 (`RT-M1`, `PD2-WFI`, `draw-path-plan.md` 32.70)** · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Seguir o Protocolo Anti-Ciclo (`critical-path-study.md` 6): zero trabalho fora do caminho crítico (`CPUCore_0`, `VulkanWorker`, sites de `CatchUpRender` já zerados).
