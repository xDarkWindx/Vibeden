# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Bloco Crítico 1** (`32.65`–`32.68`) segue com o codador (`inbox/coder.md`; relato reservado em `32.69`).
- **Bloco Crítico 2:** `RT-M1` aprovado (`32.73`), `BC2-B2`/`B3`/`B4` fechados (`32.79`). Delta final fechando **`BC2-B5`** e incorporando a auditoria **`32.80`** publicado em **`docs/draw-path-plan.md` 32.81** e enviado ao revisor (`inbox/reviewer.md`):
  - `BC2-B5`: `RenderThread::ThrowIfFatalHalt()` (1 load atômico, 0 espera por `R`, 0 carry sem halt) nos 2 retornos rápidos de `WaitListCut`/`WaitListCutSlow`; removido destrutor `RenderToo` e chamado `WaitForRenderAtDrain()` fora de destrutor no ramo que espera.
  - `BC2-D1` (`32.80`): `TryReserveWfi()` limpa `room.tail_has_report = false` após debitar `--room.packets` (corrige recusa falsa no 4º WFI consecutivo); preservados limites inferiores de slices/reports e diferencial com caso dirigido da sonda.
  - Custos (`32.80`): deduplicação de página por janela em `NoteSamplesSyncRange`, zero `BufferOperations`/lock `retention_mutex` sem alvos, zero lookup duplo de pipeline em `RT-M1`, protocolo A/B Windows (Bloco 1 vs 1+2, total `E + Park`).
- Próximo passo: receber aprovação final do revisor sobre `32.81` e a entrega do codador sobre o Bloco Crítico 1 (`32.69`).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.65–32.81, `inbox/coder.md` e `inbox/reviewer.md`.
- `critical-path-study.md` 4, 6 e 7.

## 3. Aguardando validação
`windows-pending.md`: nada novo no Ocarina até o Bloco Crítico 1 (ou 1+2) entrar; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **Bloco Crítico 1 (4 commits)** · `inbox/coder.md`.
- Para revisor: **Delta final de `PD2-WFI` (`BC2-B5` + auditoria `32.80`, `draw-path-plan.md` 32.81)** · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Seguir o Protocolo Anti-Ciclo (`critical-path-study.md` 6): zero trabalho fora do caminho crítico (`CPUCore_0`, `VulkanWorker`, sites de `CatchUpRender` já zerados).
