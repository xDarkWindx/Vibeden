# Pedido em aberto ao revisor

Revisão de diff do **micro-delta final de `BC1-B5`** (`53a880fd`, relato em `docs/draw-path-plan.md` **`32.86`**, `155d1e99`, sobre `acfaf46`):
- `MacroQueryReadInputs::fatal_halt` + `DecideMacroQueryRead` (`src/video_core/render_view.h`) recusam `StaleHit` quando `fatal_halt` está publicado.
- `RasterizerVulkan::MacroQueryReadIsStale` e `FlushRegion` (`src/video_core/renderer_vulkan/vk_rasterizer.cpp`) passam `fatal_halt` (`acquire`) e chamam `ThrowIfFatalHalt()` antes do retorno rápido de `StaleHit` (sem halt: 0 novas esperas; com halt: aborta antes de `ReadBlockImpl` copiar o report).
- Verificação do codador (`32.86`): `FrameStats` 473 casos (`O2`, `TSan`, `ASan/UBSan`), 18/18 mutantes de `macro_query_reads` derrubados por asserção (inclusive o novo mutante sem a guarda de halt), sonda C++ do trecho real de `FlushRegion`, `msvc-check` 3/3 (0 achados), `docs_check` e `code_index` limpos.
