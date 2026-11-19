# Pedido em aberto ao codador

Implementar e verificar **`PD2-E5-S1`** e **`PD2-E5-H1`** (classe: contrato; desenho aprovado em `docs/draw-path-plan.md` 32.16 e parecer 32.17, 0 `[B]`), em **2 commits compiláveis independentes** (um por item), seguindo:

1. **`PD2-E5-S1`** — Stream buffer do `StagingBufferPool` sem `guard.Lock()` para E sob `render_thread=on`:
   - `src/video_core/render_thread.h`: `StagingRoute`, `RouteStagingRequest`, sobrecarga `SharedGuard::Share(on_owner, context)` + `OnStreamOwner()`.
   - `src/video_core/renderer_vulkan/vk_staging_buffer_pool.{h,cpp}`: `TryGetStreamBuffer(size) -> std::optional<StagingBufferRef>` (sem chamar `GetStagingBuffer` dentro); `Request` toma `guard.Lock()` em um único ponto só quando não vai por `StreamNoLock` ou no fallback de `TryGetStreamBuffer`. `FreeDeferred`, `TickFrame` e `ReleaseIdleBuffers` mantêm `guard.Lock()`.
   - `src/video_core/renderer_vulkan/vk_rasterizer.cpp:642`: `staging_pool.Share(...)` passando `OnLender()` de `render_thread.get()`.
   - Testes em `src/tests/video_core/render_thread.cpp` (O2, ASan+UBSan, TSan com `Channel<>` real: E em `StreamNoLock` + fallback vs R + 3ª thread em `CacheLocked`) e mutantes no trecho novo.
   - Nota `S1-D1`/`S1-D2`: R passa a ir sempre a `GetStagingBuffer`; sem adicionar atômico no caminho quente de E (mediremos `R busy` e FPS no Windows contra `10e9c77`).

2. **`PD2-E5-H1`** — `HandleCapture` em arena contígua sem zero-init (E) + zero cópia dupla (R):
   - `src/video_core/render_view.h`: `BlockCapture` com `offset`/`size`; `HandleCapture` (move-only) com arena `std::unique_ptr<std::uint8_t[]>` + `std::make_unique_for_overwrite` (sem `memset` em `Clear()` nem no reuso), `AllocateBlockBytes`, `BlockBytes`, `CompareBlock(capture, captured, ...)`.
   - **Incorporar `H1-D1`:** documentar no contrato de `AllocateBlockBytes` que o span devolvido é invalidado pela próxima chamada (a arena pode crescer e realocar); garantir em `CaptureHandles` que nenhum span é guardado entre chamadas e cobrir no teste de crescimento.
   - `src/video_core/renderer_vulkan/vk_graphics_pipeline.cpp`: `CaptureHandles` escreve direto no span de `AllocateBlockBytes`; `prepare_buffer_table`, `buffer_handles` e `cbuf_handles` leem via `std::span<const u8>` (`buffer_texture_view` / `cbuf_words_view`), eliminando `assign(...)` quando `reading_capture`.
   - Testes em `src/tests/video_core/render_view.cpp` (crescimento no 2º bloco preservando o 1º, bloco 0, `Clear()` sem realocar, `CompareBlock`, `Seal`/`FindBlock`) em O2, ASan+UBSan e TSan + mutantes em `render-view-mutants.py`.

Fechar com `sh tools/msvc-check/run.sh <base>` (0 achados), relato em `draw-path-plan.md` 32.18, linha em `validation-log.md`, pedido do diff em `inbox/reviewer.md`, e `docs_check.py --check` / `code_index.py --check` limpos.
