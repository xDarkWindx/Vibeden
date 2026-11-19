# Pedido em aberto ao revisor

Revisão de **desenho em rodada única** (classe: contrato) para os itens 1–3 da nova ordem de `render_thread=on` (`PD2-E5-T1`, `PD2-E5-A1`, `PD2-E5-A2`). **Não tocar** na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).

---

## Desenho — `PD2-E5-T1` (`FlushDeferredClear` 3ª thread) + `PD2-E5-A1` (contador ACR) + `PD2-E5-A2` (ACR não-condicional)

```text
Papel: revisor. Traga a ponta do `dev`.
Item: desenho de PD2-E5-T1, PD2-E5-A1 e PD2-E5-A2. Classe: contrato (revisão de desenho em rodada única antes do codador).
Desenho: `docs/draw-path-plan.md` 32.11 (contexto em 32.10).
Pontos a conferir contra o código real (`texture_cache.h`, `vk_texture_cache.h/.cpp`, `vk_scheduler.cpp`, `query_cache.h`, `vk_query_cache.cpp`, `maxwell_3d.cpp`, `vk_rasterizer.cpp`):
1. PD2-E5-T1: adiar remoção de `slot_framebuffers` em `TextureCache::UnmapMemory` (`flush_deferred_clear=false` → `pending_framebuffer_removals`, drenado em `GetFramebufferId`, `TickFrame` antes de `sentenced_*.Tick()`, e `RemoveFramebuffers(true)`) elimina a corrida/alarme de 3ª thread (`CPUCore_*`, `EmuControlThread`) sem use-after-free em `deferred_clear.framebuffer`, `Framebuffer`, `sentenced_images`/`sentenced_image_view` nem `resolve_shadows`.
2. PD2-E5-A1: contadores de ACR por modo guardados atrás de `BackStats::Enabled()` (zero custo com stats desligado).
3. PD2-E5-A2: `ClassifyAcr` + `hcr_may_be_active` (em E) + `PacketKind::EndConditionalRendering` (em `PlayOutsideDraw` sem tocar `samples_budget`) preservam a ordem exata de `EndHostConditionalRendering`, sem necessidade de `gpu_memory->FlushCaching()` nos modos não-condicionais, e mantêm `SlowCatchUp` para `Conditional`/`IfEqual`/`IfNotEqual` e modo desconhecido.
Entrega: parecer curto (modelo `docs/handoff-template.md`) em `docs/draw-path-plan.md` logo após 32.11, linha em `docs/history/validation-log.md`, e esvaziar `docs/inbox/reviewer.md`.
```
