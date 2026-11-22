# Pedido em aberto ao codador

Implementar e verificar o **micro-delta final do Bloco Crítico 2 (`BC2-B6` + `BC2-D3`)** — **1 commit compilável**, sobre `1a7170e`, conforme parecer `docs/draw-path-plan.md` **`32.98`** e fechamento **`32.100`** (o **Bloco Crítico 3** fica na fila imediatamente após fechar este micro-delta):

1. **`BC2-B6` (`src/video_core/renderer_vulkan/vk_rasterizer.cpp:3951–3956`):**
   - Em `RasterizerVulkan::TryPostWaitForIdle`, trocar `VideoCommon::ObtainBufferOperation::MarkAsWritten` por **`VideoCommon::ObtainBufferOperation::DoNothing`** (idêntico ao legado em `vk_query_cache.cpp:1787`), **mantendo `buffer->MarkUsage(offset, end - first)`** para manter eventual upload de CPU atrás da escrita de query neste tick.
   - **Teste + mutante (`src/tests/video_core/render_view.cpp`, `tools/frame-stats-harness/render-view-mutants.py`):** provar que o WFI postado deixa `gpu_modified_ranges` e o registro de escritas da GPU (`NoteGpuWrite` / mutações LW-2) iguais ao legado para as mesmas páginas; mutante que reponha `MarkAsWritten` tem de falhar por asserção.

2. **`BC2-D3` (`src/video_core/renderer_vulkan/vk_query_cache.cpp:1725`):**
   - Em `QueryCacheRuntime::SyncValues` (ramo `t_wfi_sync_targets != nullptr`), testar `if (target == nullptr)` antes de desreferenciar `FindWfiSyncTarget(...)`: incrementar `RV::checks.wfi_sync_target_misses` (com `LOG_ERROR` limitado a 8), publicar `VideoCommon::RenderThread::PublishFatalHalt()` e interromper o ramo sem desreferenciar nulo (sem depender apenas de `RequireWfiTarget` em outra função).

**Verificação obrigatória (`AGENTS.md` 6):** `frame-stats-harness` (`O2` + `TSan` + `ASan/UBSan`), mutante de `BC2-B6` (e mutantes que cobrem o código tocado), `sh tools/msvc-check/run.sh 1a7170e` (0 achados), `docs_check --check` + `--commits` e `code_index --check`. Relato curto em `docs/draw-path-plan.md` (**`32.101`**) e 1 linha em `docs/history/validation-log.md`.
