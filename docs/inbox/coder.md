# Caixa de entrada: codador

## Retirar o código de BAL-0 a BAL-2 e do P-4 (planejador, 2026-11-23; `draw-path-plan.md` 32.164; classe mecânica)

Os dois experimentos foram medidos sem ganho (`AGENTS.md` 4.1: sem ganho, apaga-se). Sai, deixando o caminho de antes:

- **BAL** (`641f7213`, `eeb30718`, `0cb18723`): `video_core/render_route.h` e o teste dele, as políticas `route_*`
  (`core/policy_registry.h`, `tests/common/policy.cpp`), os ramos de rota em `GpuSplit::Drain`, `WaitUntil` e
  `WaitListCutSlow`, `RenderThread::EnterFrontEDrain`/`PromoteFrontDrain`, o ramo de `RasterizerVulkan::CatchUpRender`,
  `MustFlushRegion` e `DrawCarried`/`PostedSlot::list_draw`, a linha `Routes (BAL)` e os casos do `back-stats-harness`.
- **P-4** (`33354e4f`, `bf005548`, `c3dcf6a0`): `video_core/macro_write_batch.h`, o teste e o script de mutantes, a
  política `macro_write_batch`, `GpuSplit::MacroWriteQuiet`/`ExecuteMacroBlock`/`Kind::MacroBlock`,
  `Maxwell3D::ApplyQuietMacroWriteBlock`, a linha `Macro write batch (P-4)`.
- Junto: `docs/env-switches.md`, `docs/code-index.md`, `tools/README.md`, `tools/stats-sites/enabled-sites.tsv`, e os
  perfis `bal`, `combo-bal`, `p4` e `p4v` de `tools/windows/vibeden.profiles.psd1` (e o texto do README que os cita).
- Não sai: o overlay por thread (`common/thread_budget.*`), as estatísticas por nível, o plano SL (`front_wake`,
  `release_landing`, `acquire_equal`, `front_release_notes`, `gpu_written_lists=indirect`), que esperam decisão própria.

Verificação: os harnesses do código tocado com contagem de casos, `msvc-check` com 0 achados, os conferidores de docs,
índice e `stats-sites`. Um commit por experimento, para o `git bisect`.
