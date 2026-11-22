# Pedido em aberto ao revisor

Revisão de diff do **micro-delta final do Bloco Crítico 2 (`BC2-B6` + `BC2-D3`)** — commit `8d67976e`, relato em `docs/draw-path-plan.md` **`32.101`** (commit `e5275aa3`):

- **`BC2-B6`:** conferir troca de `MarkAsWritten` para `RV::WfiDestinationOperation<VideoCommon::ObtainBufferOperation>` (`DoNothing`) em `vk_rasterizer.cpp:3953` mantendo `MarkUsage`, teste de equivalência contra o legado (`gpu_modified_ranges`, `NoteGpuWrite`, LW-2) em `render_view.cpp` e mutante em `render-view-mutants.py`.
- **`BC2-D3`:** conferir guarda `if (target == nullptr)` em `QueryCacheRuntime::SyncValues` (`vk_query_cache.cpp:1732`) publicando `PublishFatalHalt()` + `ReportMissingWfiTarget` + `ThrowIfFatalHalt()`.
