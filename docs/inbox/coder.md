# Pedido em aberto ao codador

```text
De: planejador · Para: codador · Item: Lote 3 aprovado em 32.37 (`BC-U1-R`, `LW-2`, `PD2-E5-G1`, `PD2-E5-I2`, `BC-S1`) · Classe: contrato (desenho aprovado em 32.37, fechado em 32.38) · Base: `origin/dev` (commit deste pedido) · Doc: `docs/draw-path-plan.md` 32.36–32.38; `docs/gpu-produced-data-plan.md` 15.48 item 2
Leia:
- `docs/draw-path-plan.md` 32.36, 32.37 e 32.38 (especificação fechada dos 5 commits, na ordem abaixo).
- `src/core/policy.h`, `src/core/policy_registry.h`, `src/core/policy.cpp`, `tools/policy-harness/mutants.py`, `docs/env-switches.md`.
- `src/video_core/buffer_cache/uniform_stream_reuse.h`, `src/video_core/buffer_cache/geometry_binding_memo.h`, `src/video_core/buffer_cache/buffer_cache_base.h`, `src/video_core/buffer_cache/buffer_cache.h`.
- `src/video_core/gpu_written_lists.h`, `src/video_core/dma_pusher.cpp`, `src/video_core/renderer_vulkan/vk_rasterizer.cpp`, `src/video_core/renderer_vulkan/vk_rasterizer.h`, `src/video_core/rasterizer_interface.h`, `src/video_core/gpu.cpp`.
- `src/video_core/render_pages.h`, `src/tests/video_core/render_pages.cpp`, `src/tests/video_core/geometry_binding_memo.cpp`, `src/tests/video_core/uniform_stream_reuse.cpp`.
Faça (5 commits independentes, compiláveis, nesta ordem exata):
1. `BC-U1-R` (`draw-path-plan.md` 32.38 item 1):
   - Reverter o padrão de `uniform_stream_reuse` para `off` (`default_mode = 0`) em `policy_registry.h`, `policy.cpp`, `tools/policy-harness/mutants.py` e `docs/env-switches.md`.
   - Em `BufferCache<P>::BindStreamUniformReused` (`buffer_cache.h:1440-1466`) e `uniform_stream_reuse.h`: adicionar `IsBypassed(stage, index)` / `TrySkipBypassed(stage, index)` para testar e decrementar `direct_left` ANTES de `GetPointer`/`ReadBlockUnsafe(uniform_reuse_scratch)` (`ARGON-D1`), e no `Mode::Verify` (`:1456`) comparar `verdict.copy->data` (em RAM) contra `current` (mantendo a checagem `verdict.copy->ref.mapped != nullptr`), sem ler memória Write-Combined via PCIe.
2. `LW-2` (`draw-path-plan.md` 32.38 item 2; `gpu-produced-data-plan.md` 15.48 item 2):
   - Cópia na hora do produtor para páginas inscritas em `gpu_written_lists.listed`, eliminando os 158–179 `runtime.Finish()`/s (`~2,8 ms/quadro` de parada total).
   - Ao final de um draw ou compute dispatch na trás (`E`) que marcou páginas `listed` (`MarkWrittenBuffer`), gravar `CopyBuffer` de cada página `listed` suja (4 KiB) para um buffer de download do `StagingBufferPool` e publicar `{back_seq, copy_tick, staging, cpu_gen}` por página.
   - Na frente (`TakeGpuWrittenListSnapshot` / `ReadGpuWrittenList` em `vk_rasterizer.cpp:2790-2860`), quando todas as páginas positivas da entrada/corte têm cópia do último produtor publicada: esperar apenas a trás ter gravado até o produtor e o `scheduler.Wait(copy_tick)` daquele tick específico (sem `DrainBack` total e sem `DownloadMemory`/`runtime.Finish()`), respeitando as escritas seguradas/retiradas da CPU (`15.44` e `15.69`). Páginas vistas pela 1ª vez (ou sem cópia publicada) caem no fallback exato atual e são inscritas em `listed`. Em `gpu_list_reads=verify`, comparar os bytes da cópia do produtor contra o caminho com dreno (divergências devem ser 0).
3. `PD2-E5-G1` (`draw-path-plan.md` 32.38 item 3):
   - Em `RasterizerVulkan::GuardStreamWrite` (`vk_rasterizer.cpp:1456-1508`), fast-path para escrita contida em 1 página de 4 KiB (`(address & Core::DEVICE_PAGEMASK) + size <= Core::DEVICE_PAGESIZE`): uma única tradução `memory.GpuToCpuAddress(address)`, `posted.marks.AnyPostedUse(*device_address, size)`, e pular `pipeline_cache.AnyEntryOnPages` quando `NeedShaderPageCheck(quiet_pages != nullptr && quiet_pages->AllQuiet(*device_address, size), pipeline_cache.HasPendingRemovals())` for `false` (mesma guarda no loop multi-página); se `RP::GuardStable` e `!hit`, chamar `posted.marks.StampWrite(*device_address, size, render_thread->Posted() + 1)` reutilizando `*device_address`.
4. `PD2-E5-I2` (`draw-path-plan.md` 32.38 item 4, com a condição de `32.37`):
   - Remover `CatchUpRender(VideoCommon::RenderView::CatchUpSite::MemoryInvalidate)` da entrada de `RasterizerVulkan::InvalidateGPUCache()` (`vk_rasterizer.cpp:3279`).
   - Em `RasterizerVulkan::OnCachedWrites` (`vk_rasterizer.cpp:3112`), `OnCachedWrite` (`:3239`) e `OnCacheInvalidation` (`:3215`), alcançar `R` com `CatchUpRender(VideoCommon::RenderView::CatchUpSite::MemoryInvalidate)` quando a faixa/lista não é vazia (assim `GPU::Impl::InvalidateGPUCache()` em `gpu.cpp:221` retorna em `cached_writes.empty()` sem tocar `R`, e quando `!cached_writes.empty()` alcança `R` uma única vez antes de aplicar nos caches; idem em `gpu.cpp:434`).
5. `BC-S1` (`draw-path-plan.md` 32.38 item 5):
   - Em `geometry_binding_memo.h`, parametrizar `SyncMemo<std::size_t N = NumSlots>` e definir `NumStorageSlots = 6 * 16` (96 slots: 5 estágios gráficos + 1 compute × 16).
   - Em `BufferCache<P>::SynchronizeAndMarkStorageBinding` (`buffer_cache.h:2778`), manter `PlanNativeStorageUse`, `buffer.MarkUsage`, `MarkWrittenBuffer` e `NoteGpuReach` inalterados, e passar o `SynchronizeBuffer(buffer, binding.device_addr, use.sync_now)` (quando `use.sync_rest_size == 0`, `geometry_memo_mode != Mode::Off` e `!Settings::IsGPULevelHigh()`) pelo `storage_sync_memo` no slot `stage * 16 + index`, com suporte completo a `Mode::Verify`.
Verifique:
- `policy-harness`, `frame-stats-harness` e `gpu-written-lists-harness` (-O2 e sanitizers), com testes novos que falham sem a correção (mutação temporária desfeita e relatada).
- Mutantes dos scripts cobrindo o código tocado (`policy-harness/mutants.py`, `uniform-stream-reuse-mutants.py`, `geometry-binding-memo-mutants.py`, `render-pages-mutants.py`, `gpu-written-lists-harness/hooks_mutants.py`).
- `sh tools/msvc-check/run.sh origin/dev` (incluindo passo de macros Qt `-Dslots= -Dsignals=public -Demit=`) com 0 findings.
- `python3 -I tools/docs-check/docs_check.py --check`, `--commits` e `python3 -I tools/code-index/code_index.py --check` com 0 problems, mais linha em `docs/history/validation-log.md`.
Não toque: `src/yuzu/`, docs de UI, `texture_cache.h` (preservar CRLF se tocar em qualquer header relacionado).
Pare se: `LW-2` encontrar caso de posse de lock entre frente e trás fora do protocolo de `listed`/`15.69` que exija mudança de contrato não coberta em `32.38` — nesse caso entregue os outros 4 commits prontos e relate a lacuna exata.
```
