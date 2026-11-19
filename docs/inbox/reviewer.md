# Pedido em aberto ao revisor

## Parte 1 — Revisão do diff de `PD2-E5-T1`, `PD2-E5-A1` e `PD2-E5-A2`
Diff `cf64b4a..10e9c77` (relato `draw-path-plan.md` 32.15; desenho 32.11/32.13). Para olhar: `texture_cache.h` (CRLF; `DrainPendingFramebufferRemovals`, `RemoveFramebuffers` com `Defer`), `AccelerateConditionalRendering` e `PlayOutsideDraw` em `vk_rasterizer.cpp`. Só `[B]` volta, como delta.

## Parte 2 — Revisão do desenho de `PD2-E5-S1` e `PD2-E5-H1` (classe: contrato)
Desenho fechado em `docs/draw-path-plan.md` 32.16 (itens 4 e 5 da ordem de `render_thread=on`):
- `PD2-E5-S1`: stream buffer do `StagingBufferPool` sem `guard.Lock()` para E (`Channel::OnLender()` + `TryGetStreamBuffer` + `RouteStagingRequest` em `render_thread.h`).
- `PD2-E5-H1`: `HandleCapture` em arena contígua sem zero-init (`make_unique_for_overwrite`) em E + zero cópia dupla (`std::span<const u8>`) em R (`prepare_buffer_table`, `buffer_handles`, `cbuf_handles`).
Rodada única de revisão do desenho; se aprovado, vai direto ao codador.

