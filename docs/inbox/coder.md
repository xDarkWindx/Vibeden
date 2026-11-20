# Pedido em aberto ao codador

```text
De: planejador · Para: codador · Item: Lote 3 corrigido após 32.39 (`BC-U1-R`, `PD2-E5-G1`, `PD2-E5-I2`, `BC-S1`) · Classe: contrato (aprovado em 32.37 e 32.39, fechado em 32.40 parte 1) · Base: `origin/dev` (commit deste pedido) · Doc: `docs/draw-path-plan.md` 32.37, 32.39 e 32.40 parte 1
Leia:
- `docs/draw-path-plan.md` 32.37, 32.39 e 32.40 parte 1 (especificação fechada dos 4 commits, na ordem abaixo; `LW-2` saiu deste lote e foi para revisão própria).
- `src/core/policy.h`, `src/core/policy_registry.h`, `src/core/policy.cpp`, `tools/policy-harness/mutants.py`, `docs/env-switches.md`.
- `src/video_core/render_pages.h`, `src/tests/video_core/render_pages.cpp`, `tools/frame-stats-harness/render-pages-mutants.py`.
- `src/video_core/renderer_vulkan/vk_rasterizer.cpp`, `src/video_core/gpu.cpp`.
- `src/video_core/buffer_cache/geometry_binding_memo.h`, `src/video_core/buffer_cache/buffer_cache_base.h`, `src/video_core/buffer_cache/buffer_cache.h`, `src/tests/video_core/geometry_binding_memo.cpp`, `tools/frame-stats-harness/geometry-binding-memo-mutants.py`.
Faça (4 commits independentes, compiláveis, um efeito cada, nesta ordem exata):
1. `BC-U1-R` (`draw-path-plan.md` 32.40 parte 1 item 1; fecha `BC-U1-R-B1`):
   - Reverter **apenas** o padrão de `uniform_stream_reuse` para `off` (`default_mode = 0`) em `src/core/policy_registry.h`, `src/core/policy.cpp`, `tools/policy-harness/mutants.py` e `docs/env-switches.md`.
   - **Não tocar** `buffer_cache.h` nem `uniform_stream_reuse.h` neste commit (um efeito só: a volta do padrão para `off`).
2. `PD2-E5-G1` (`draw-path-plan.md` 32.40 parte 1 item 2):
   - Em `src/video_core/render_pages.h`, adicionar o helper puro `NeedShaderPageCheck(bool all_quiet, bool has_pending_removals) noexcept` (retorna `!all_quiet || has_pending_removals`).
   - Em `RasterizerVulkan::GuardStreamWrite` (`src/video_core/renderer_vulkan/vk_rasterizer.cpp:1456-1508`), adicionar o fast-path para escrita contida em 1 página de 4 KiB (`(address & Core::DEVICE_PAGEMASK) + size <= Core::DEVICE_PAGESIZE`): uma única tradução `memory.GpuToCpuAddress(address)`, `posted.marks.AnyPostedUse(*device_address, size)`, e só consultar `pipeline_cache.AnyEntryOnPages` quando `NeedShaderPageCheck(quiet_pages != nullptr && quiet_pages->AllQuiet(*device_address, size), pipeline_cache.HasPendingRemovals())` for `true` (aplicar a mesma guarda `NeedShaderPageCheck` no loop multi-página); se `RP::GuardStable(generation_before, memory.CommandMapGeneration())` e `!hit`, chamar `posted.marks.StampWrite(*device_address, size, render_thread->Posted() + 1)` reutilizando `*device_address`.
3. `PD2-E5-I2` (`draw-path-plan.md` 32.40 parte 1 item 3; fecha `I2-B1`):
   - Remover `CatchUpRender(VideoCommon::RenderView::CatchUpSite::MemoryInvalidate)` da entrada de `RasterizerVulkan::InvalidateGPUCache()` (`src/video_core/renderer_vulkan/vk_rasterizer.cpp:3279`).
   - Em `RasterizerVulkan::OnCachedWrites(std::span<const std::pair<DAddr, u64>> writes)` (`vk_rasterizer.cpp:3111-3112`), se `writes.empty()` retornar de imediato, e caso contrário chamar `CatchUpRender(VideoCommon::RenderView::CatchUpSite::MemoryInvalidate)` no lugar de `CatchUpRenderUnlessGuarded()`.
   - **Não tocar** `OnCacheInvalidation` (`:3215`) nem `OnCachedWrite` (`:3239`).
4. `BC-S1` (`draw-path-plan.md` 32.40 parte 1 item 4; fecha `BC-S1-D1`):
   - Em `src/video_core/buffer_cache/geometry_binding_memo.h`, parametrizar `SyncMemo<std::size_t N = NumSlots>` e definir `inline constexpr std::size_t NumStorageSlots = 6 * 16;` (96 slots: 5 estágios gráficos + 1 compute × 16).
   - Em `BufferCache<P>` (`buffer_cache_base.h`, `buffer_cache.h`), adicionar `GeometryBindingMemo::SyncMemo<GeometryBindingMemo::NumStorageSlots> storage_sync_memo;`, limpo nos mesmos sítios de `geometry_sync_memo` (`BindChannel`, `Clear`).
   - Em `BufferCache<P>::SynchronizeAndMarkStorageBinding(size_t storage_slot, Buffer& buffer, const Binding& binding, bool is_written, bool needs_sync)` (`buffer_cache.h:2778`, recebendo `storage_slot = stage * 16 + index`, com `stage = 5` no compute): manter `PlanNativeStorageUse`, `buffer.MarkUsage`, `MarkWrittenBuffer` e `NoteGpuReach` sempre ativos; quando `use.sync_rest_size != 0`, rodar ambos os `SynchronizeBuffer` e chamar **`storage_sync_memo.Forget(storage_slot)`** (`BC-S1-D1`); quando `use.sync_rest_size == 0`, passar `SynchronizeBuffer(buffer, binding.device_addr, use.sync_now)` pelo `storage_sync_memo` no slot `storage_slot` sob `geometry_memo_mode != Mode::Off && !Settings::IsGPULevelHigh()`, com suporte completo a `Mode::Verify`.
Verifique:
- `policy-harness` e `frame-stats-harness` (-O2 e sanitizers), com testes novos que falham sem a correção (mutação temporária desfeita e relatada).
- Mutantes dos scripts cobrindo o código tocado (`policy-harness/mutants.py`, `render-pages-mutants.py`, `geometry-binding-memo-mutants.py`).
- `sh tools/msvc-check/run.sh origin/dev` (incluindo passo de macros Qt `-Dslots= -Dsignals=public -Demit=`) com 0 findings.
- `python3 -I tools/docs-check/docs_check.py --check`, `--commits` e `python3 -I tools/code-index/code_index.py --check` com 0 problems, mais linha em `docs/history/validation-log.md`.
Não toque: `src/yuzu/`, docs de UI, `texture_cache.h`, nem arquivos de `LW-2`.
Pare se: encontrar qualquer conflito de contrato nos 4 itens acima.
```
