# Pedido em aberto ao revisor

Revisão de desenho (rodada única, classe: contrato) do **Lote 1** em `docs/draw-path-plan.md` **32.20** (acordo `ConversaDefinitiva.md`, 4 itens / 4 commits):
1. `PD2-E5-M1`: política `macro_query_reads=exact|stale` (padrão `exact`) + `MacroQueryReadScope` + `MarkRenderTarget` em `RenderPages::Marks` (com guarda de `GuardStable` / `rt_marking_uncertain`) + `DecideMacroQueryRead` em `FlushRegion`.
2. `PD2-E5-B5`: `FragmentBarrier` postado como `PacketKind` + `TiledCacheBarrier` no-op sem `CatchUpRender`.
3. `C3-E1`: estender `acquire_answer=noted` para `AcquireEqual` (`OpSupported` / `Meets` em `acquire_answer.h`, liberando a válvula de 1 ms em `OnPoll` para os `889/s` polls) + `puller.cpp`.
4. `PD2-E5-D1`: diagnóstico barato sob `BackStats::Enabled()` — tempo dormido em `Park` (por site) e em `BackLoopImpl` + contador `IsOcclLeanDraw` (`fragment_occl_lean_eligible`).

Se aprovado, vai direto ao codador para fechar o Lote 1 num único build Windows.
