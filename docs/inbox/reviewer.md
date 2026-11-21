# Pedido em aberto ao revisor

```text
De: revisor (no lugar do planejador, a pedido do usuário) · Para: outro agente no papel de revisor · Item: desenho do Lote 4 (`L4-0`, `L4-1`) · Classe: contrato (L4-1), localizada (L4-0) · Base: `origin/dev` (commit deste pedido) · Doc: `docs/draw-path-plan.md` 32.48 (perfil) e 32.49 (desenho)
Por que outro agente: o desenho foi escrito pelo revisor desta linha; AGENTS.md 2 pede que todo desenho passe por revisão, e o autor não revisa o próprio.
Leia:
- `docs/draw-path-plan.md` 32.48 e 32.49; `docs/roles/reviewer.md`.
- `src/video_core/render_view.h` (`SamplesPressure`, `SamplesPostBudget`), `src/video_core/query_cache/sample_segments.h` (`Ledger`, `PrepareReport`, `ResetTail`, `Prepare`, `Presync`), `src/video_core/renderer_vulkan/vk_query_cache.cpp` (`Pressure`, `WriteCounter`, `SyncWrites`), `src/video_core/renderer_vulkan/vk_rasterizer.cpp` (`CatchUpRender`, `BeginPostedPacket`, `TryPostDraw`, `TryPostQuery`, `TryPostReset`, `TryPostClear`, `LendDraw`), `src/video_core/back_thread_stats.h` (`Mark`, `draw_thread`).
Revise:
- L4-1: a solidez do limite superior (todo selo real do `Ledger` no R é cobrado: cruzamento contra o superconjunto de regiões, `reports0 + reports`, `slices0 + steps`); se algum caminho do R sela por outro motivo que o desenho não cobre; se o `Refresh` com `render_thread->CaughtUp()` é leitura segura do ledger a partir do E; o teste diferencial contra o `Ledger` real.
- L4-0: se o relógio zerado no `TryPostDraw` e os novos tempos de espera por site (giro + sono) medem o que dizem, e a interferência declarada.
- O que ficou fora (WFI postado, mesh, anel de pacotes, alcance em dia sem `SyncViewEngine`) e se a justificativa se sustenta.
Entregue: parecer como `draw-path-plan.md` 32.50 ([B] com evidência / [D]); linha em `docs/history/validation-log.md`. Sem [B], o pedido em `docs/inbox/coder.md` fica liberado.
```
