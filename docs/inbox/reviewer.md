# Pedido em aberto ao revisor

**E1, revisão do desenho (rodada única, classe: contrato / fundação `AGENTS.md` 4.2):** `docs/critical-path-study.md`
10.5 (sobre `f88febe`). DS-1 já foi revisado em `f88febe` (fechamento com o planejador).

- **Parte A:** dono único `VideoCommon::SessionLifecycle` + `SessionHooks` (`video_core/session_lifecycle.h`), shutdown
  em 4 fases (produtores com `BeginShutdown` antes de `SuspendEmulation` → frente/trás com `split.Stop(true)` + desarme
  dos 4 ganchos e `RenderPages::session` → `GPURender` + `GPUFencingThread` + workers de pipeline → `WaitWorker`/`Finish`
  antes da destruição de `renderer`/`channels`/`shader_notify`).
- **Parte B:** poda completa de 45 → 23 políticas em `core/policy_registry.h` (22 removidas, incluindo `draw_sides` /
  `DrawSideWorker` / `DRAW_SIDE_BACK_ONLY`, `uniform_stream_reuse`, `release_landing`, `buffer_commands`; 6 enxugadas;
  17 mantidas) + ajuste de `vibeden.profiles.psd1` (`antigo`/`base-nova`).
- **Pontos de atenção:** ausência de deadlock na Fase 1 (`WaitForSyncOperation`, `WaitForComposite`, `WaitForHostRead`),
  ordem de `app_loader` / `frame_stats.End()`, ausência de chamador vivo no `Hooks().Clear()` da Fase 2, e nenhuma
  política com A/B aberto em `windows-pending.md` ou exigida por `capture_compat=on` podada por engano.

