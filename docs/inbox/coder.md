# Pedido em aberto ao codador

**Micro-delta final de `BC1-B5` (`FlushRegion` / `macro_query_reads=stale`)** sobre `acfaf46` (`docs/draw-path-plan.md` **`32.85`**) — **1 commit pequeno e compilável** (`BC1-B4`, `BC1-D11` e `BC1-D12` já fechados em `32.85`):

- **Causa (`32.85`):** com `macro_query_reads=stale` ativo, `RasterizerVulkan::FlushRegion` (`src/video_core/renderer_vulkan/vk_rasterizer.cpp:3167–3177`) retorna cedo em `StaleHit` **antes** de `CatchUpRender` (onde está a checagem de `fatal_halt`), permitindo que `Maxwell3D::ReadMacroMemory` → `MemoryManager::ReadBlockImpl` leia o valor antigo de um report cujo carry falhou em `R`.
- **Correção:**
  1. Em `VideoCommon::RenderView::MacroQueryReadInputs` e `DecideMacroQueryRead` (`src/video_core/render_view.h`): adicionar campo `bool fatal_halt{false};` e recusar `StaleHit` quando `in.fatal_halt` for `true` (retornando queda para o caminho de `CatchUp`).
  2. Em `RasterizerVulkan::MacroQueryReadIsStale` e `FlushRegion` (`src/video_core/renderer_vulkan/vk_rasterizer.cpp:3147–3177`): preencher `in.fatal_halt = VideoCommon::RenderThread::FatalHaltPublished();` (ou equivalente `acquire` do flag `fatal_halt`) e chamar `VideoCommon::RenderThread::ThrowIfFatalHalt();` antes do `return;` rápido de `StaleHit` (defesa em profundidade; se `in.fatal_halt` for `true`, já cai em `CatchUpRender` que lança antes de `ReadBlockImpl` copiar a palavra). Sem halt (`fatal_halt == false`), custo é 1 load `acquire` e **0 novas esperas**.
- **Teste + mutante obrigatórios (`src/tests/video_core/render_view.cpp` + `tools/frame-stats-harness/render-view-mutants.py`):**
  - Injetar `fatal_halt` com `macro_query_reads=stale` ativo e página de report marcada elegível: conferir que `DecideMacroQueryRead` recusa `StaleHit` e que a leitura de macro aborta antes da cópia; conferir que sem halt preserva `StaleHit` com `0` novas esperas.
  - Mutante removendo a guarda de `fatal_halt` em `DecideMacroQueryRead` tem de falhar por asserção.

**Verificação obrigatória (`AGENTS.md` 6):** `frame-stats-harness` (`O2` + `TSan` + `ASan/UBSan`), mutante novo + mutantes tocados em `render-view-mutants.py`, `sh tools/msvc-check/run.sh acfaf46` (0 achados), `docs_check --check` + `--commits` e `code_index --check`. Relato curto em `docs/draw-path-plan.md` (`32.86`) e 1 linha em `docs/history/validation-log.md`.
