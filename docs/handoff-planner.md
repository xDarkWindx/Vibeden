# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Bloco Crítico 1** (`32.65`–`32.68`) segue com o codador (`inbox/coder.md`; relato reservado em `32.69`).
- **Bloco Crítico 2:** `RT-M1` aprovado (`32.73`); parecer `32.75` (`480c756`) manteve 3 micro-bordas em `BC2-B2`, `BC2-B3` e `BC2-B5`, todas fechadas no delta **`docs/draw-path-plan.md` 32.76** enviado ao revisor (`inbox/reviewer.md`):
  - `BC2-B2`: `catch (...)` chama `buffer_cache.MarkRegionAsCpuModified` nos intervalos coalescidos antes de `DetachDrawCommands` (restaura marca se o staging falhar entre `SynchronizeBuffer` e `RecordCopy`).
  - `BC2-B3`: `WfiTargetRetention` sob `retention_mutex` próprio; `RetainCommandBuffer` retém sempre que a entrada existir (`active_wfi_refs > 0 || !IsFree(max_gpu_tick)`), cobrindo `N` já gravado com GPU atrasada e `N+1` apagando `B1`.
  - `BC2-B5`: interrupção terminal explícita (`wfi_sync_miss_halt`): `PlayPosted` em `R` retorna no topo sem gravar nada (nem `cont.commands`), e a saída de `CatchUpRender` (cobrindo `DrawIndirect`/`LendDraw`) + topo de `TryPost*` lançam exceção terminal antes de qualquer consumidor.
- Próximo passo: receber parecer do revisor sobre `32.76` e a entrega do codador sobre o Bloco Crítico 1 (`32.69`).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.65–32.76, `inbox/coder.md` e `inbox/reviewer.md`.
- `critical-path-study.md` 4, 6 e 7.

## 3. Aguardando validação
`windows-pending.md`: nada novo no Ocarina até o Bloco Crítico 1 (ou 1+2) entrar; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **Bloco Crítico 1 (4 commits)** · `inbox/coder.md`.
- Para revisor: **Delta de `PD2-WFI` (`BC2-B2`, `BC2-B3`, `BC2-B5`, `draw-path-plan.md` 32.76)** · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Seguir o Protocolo Anti-Ciclo (`critical-path-study.md` 6): zero trabalho fora do caminho crítico (`CPUCore_0`, `VulkanWorker`, sites de `CatchUpRender` já zerados).
