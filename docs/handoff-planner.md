# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Bloco Crítico 1** (`32.65`–`32.68`) segue com o codador (`inbox/coder.md`; relato reservado em `32.69`).
- **Bloco Crítico 2:** `RT-M1` aprovado (`32.73`), **`BC2-B3` fechado** (`32.77`, `b488739`); os 2 `[B]` finais de `PD2-WFI` (`BC2-B2` e `BC2-B5`) fechados em **`docs/draw-path-plan.md` 32.78** e enviados ao revisor (`inbox/reviewer.md`):
  - `BC2-B2`: em exceção após abrir `DrawCommandsScope`, **não** usa `MarkRegionAsCpuModified` nem cai no legado; `SCOPE_EXIT` dá `DetachDrawCommands` sem replay em `E` sob a trava, levanta `wfi_fatal_halt`, solta trava/`PrepareScope` e **relança (`throw;`)**, encerrando explicitamente o stream.
  - `BC2-B5`: `front_drain_hook` (`WaitForRenderAtDrain()` em `GpuSplit::Drain`/`WaitUntil`/`WaitListCutSlow`) verifica `wfi_fatal_halt` logo após `WaitForAllPosted()` e lança `std::runtime_error` antes de autorizar a Frente a ler semáforo (mesmo com `E` ociosa), sem deadlock.
- Próximo passo: receber parecer do revisor sobre `32.78` e a entrega do codador sobre o Bloco Crítico 1 (`32.69`).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.65–32.78, `inbox/coder.md` e `inbox/reviewer.md`.
- `critical-path-study.md` 4, 6 e 7.

## 3. Aguardando validação
`windows-pending.md`: nada novo no Ocarina até o Bloco Crítico 1 (ou 1+2) entrar; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **Bloco Crítico 1 (4 commits)** · `inbox/coder.md`.
- Para revisor: **Delta final de `PD2-WFI` (`BC2-B2`, `BC2-B5`, `draw-path-plan.md` 32.78)** · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Seguir o Protocolo Anti-Ciclo (`critical-path-study.md` 6): zero trabalho fora do caminho crítico (`CPUCore_0`, `VulkanWorker`, sites de `CatchUpRender` já zerados).
