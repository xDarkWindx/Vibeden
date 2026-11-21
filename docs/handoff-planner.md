# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Bloco Crítico 1** (`32.65`–`32.68`) segue com o codador (`inbox/coder.md`; relato reservado em `32.69`).
- Parecer `32.73` (`416872f`) **aprovou `RT-M1`** (`BC2-B1`, `BC2-B4` e `BC2-D1` fechados) e manteve 3 `[B]` em `PD2-WFI` (`BC2-B2`, `BC2-B3`, `BC2-B5`).
- Delta final de `PD2-WFI` publicado em **`docs/draw-path-plan.md` 32.74** e enviado ao revisor (`inbox/reviewer.md`):
  - `BC2-B2`: `SCOPE_EXIT` dentro de `DrawCommandsScope` sempre dá `DetachDrawCommands`; em exceção, posta `slot.wfi_prepared = false` para `R` repetir `cont.commands` em ordem única, sem esperar `R` sob a trava, e `E` cai no WFI legado destravado.
  - `BC2-B3`: `WfiTargetRetention` com `{ active_wfi_refs, pending_delete_packet, max_gpu_tick, deleted_buffer }` retém o buffer até o tick de todos os WFIs **e** do pacote `N+1` que fez a junção concluírem na GPU.
  - `BC2-B5`: `wfi_sync_pages_uncertain` recusa antes de postar; em miss inesperado, `sync_missed_pin` bloqueia `Ledger::Retire` de reciclar o snapshot e `wfi_sync_miss_halt` interrompe consumidores enfileirados em `R` até `E` rodar `NotifyWFI` legado com o snapshot intacto.
- Próximo passo: receber parecer do revisor sobre `32.74` e a entrega do codador sobre o Bloco Crítico 1 (`32.69`).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.65–32.74, `inbox/coder.md` e `inbox/reviewer.md`.
- `critical-path-study.md` 4, 6 e 7.

## 3. Aguardando validação
`windows-pending.md`: nada novo no Ocarina até o Bloco Crítico 1 (ou 1+2) entrar; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **Bloco Crítico 1 (4 commits)** · `inbox/coder.md`.
- Para revisor: **Delta final de `PD2-WFI` (`BC2-B2`, `BC2-B3`, `BC2-B5`, `draw-path-plan.md` 32.74)** · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Seguir o Protocolo Anti-Ciclo (`critical-path-study.md` 6): zero trabalho fora do caminho crítico (`CPUCore_0`, `VulkanWorker`, sites de `CatchUpRender` já zerados).
