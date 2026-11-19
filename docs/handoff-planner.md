# Handoff: planejador

Atualizado: 2026-11-19 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Em curso: desenho completo de `PD2-E5-T1` (`FlushDeferredClear` 3ª thread), `PD2-E5-A1` (contador ACR por modo) e `PD2-E5-A2` (ACR não-condicional) **aprovado** pelo revisor (`f87dbb58`, `213043d2`; 0 `[B]`) e enfileirado em `docs/inbox/coder.md`.
- Próximo passo: codador implementa T1+A1+A2 (3 commits compiláveis) e manda o diff para o revisor; em seguida, próximos na fila de `render_thread=on` são lock do `StagingBufferPool` (~5,6% trabalho real) e `CaptureHandles` por geração de página.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.11–32.14: desenho fechado e aprovado de T1+A1+A2.
- `inbox/coder.md`: pedido de T1+A1+A2 ao codador.
- `windows-pending.md`: Lote A no MSVC, C-00 sem stats no Zelda, A/Bs de `pin`/`inline`, FE/Bananza e Nsight `capture_compat=on`.

## 3. Aguardando validação
`windows-pending.md`: Lote A no MSVC; Zelda C-00 sem stats (base e combo) + A/Bs isolados de `pin` e `inline`; FE `acquire_answer=verify`; Bananza; PGO MSVC; Nsight (`vibeden-cli.exe` + `EDEN_POLICY=capture_compat=on`).

## 4. Passagens em aberto
- Para codador: `PD2-E5-T1`, `PD2-E5-A1` e `PD2-E5-A2` · `inbox/coder.md`.
- Para revisor: caixa vazia (`inbox/reviewer.md`; aguarda diff de T1+A1+A2).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Decisões de FPS no Zelda devem ser medidas **sem** `EDEN_BACK_THREAD_STATS` (a sonda custa ~1 FPS).
