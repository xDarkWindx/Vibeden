# Handoff: planejador

Atualizado: 2026-11-19 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Em curso: parecer `32.12` do revisor (`f87dbb58`) aprovou `PD2-E5-A1` e `PD2-E5-A2`, abrindo apenas `PD2-E5-T1-B1` (conflito do `bool immediate_delete` de `DeleteImage`). Fechado em `docs/draw-path-plan.md` 32.13 com `enum class FramebufferRemoval { Flush, Defer }` como 3º parâmetro de `DeleteImage` (coletor em `texture_cache.h:204` intocado) e `PendingRemovalPlan` em `src/video_core/texture_cache/pending_framebuffer_removals.h` (`T1-D3`), e enfileirado como delta único em `docs/inbox/reviewer.md`.
- Próximo passo: revisor aprova `32.13`; em seguida enfileirar T1+A1+A2 em `inbox/coder.md`; próximos na fila de `render_thread=on` são lock do `StagingBufferPool` (~5,6% trabalho real) e `CaptureHandles` por geração de página.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.11–32.13: desenho, parecer e fechamento de `PD2-E5-T1-B1`.
- `inbox/reviewer.md`: delta único `PD2-E5-T1-B1`.
- `windows-pending.md`: Lote A no MSVC, C-00 sem stats no Zelda, A/Bs de `pin`/`inline`, FE/Bananza e Nsight `capture_compat=on`.

## 3. Aguardando validação
`windows-pending.md`: Lote A no MSVC; Zelda C-00 sem stats (base e combo) + A/Bs isolados de `pin` e `inline`; FE `acquire_answer=verify`; Bananza; PGO MSVC; Nsight (`vibeden-cli.exe` + `EDEN_POLICY=capture_compat=on`).

## 4. Passagens em aberto
- Para revisor: volta do delta único de desenho `PD2-E5-T1-B1` (`32.13`) · `inbox/reviewer.md`.
- Para codador: caixa vazia (`inbox/coder.md`; entra com T1+A1+A2 após ok de `32.13`).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Decisões de FPS no Zelda devem ser medidas **sem** `EDEN_BACK_THREAD_STATS` (a sonda custa ~1 FPS); stats apenas na partida de diagnóstico.
