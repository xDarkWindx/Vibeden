# Pedido em aberto ao codador

Fila com **3 itens independentes** (classe: contrato; desenho 100% aprovado pelo revisor em `f87dbb58` e `213043d2`, 0 `[B]`). Fazer **1 commit compilável por item** (prontos para `git bisect`). **Não tocar** na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).

---

## Itens 1–3 — `PD2-E5-T1` (`FlushDeferredClear` 3ª thread), `PD2-E5-A1` (contador ACR por modo) e `PD2-E5-A2` (ACR não-condicional)

```text
Papel: codador. Traga a ponta do `dev`.
Itens: PD2-E5-T1, PD2-E5-A1 e PD2-E5-A2. Classe: contrato (3 commits pequenos compiláveis, um por item).
Desenho fechado e aprovado: `docs/draw-path-plan.md` 32.11, 32.13 e 32.14 (ler também as deixas de 32.12).
Escopo (um commit por item):
1. `PD2-E5-T1`:
   - Novo cabeçalho puro `src/video_core/texture_cache/pending_framebuffer_removals.h` (`enum class FramebufferRemoval : std::uint8_t { Flush, Defer }` + `PendingRemovalPlan`; registrar em `docs/code-index.md` no mesmo commit);
   - `src/video_core/texture_cache/texture_cache_base.h` e `src/video_core/texture_cache/texture_cache.h` (**preservar CRLF**!): `pending_framebuffer_removals`, `DrainPendingFramebufferRemovals()` (chamado no início de `GetFramebufferId`, no início de `TickFrame()` antes de `sentenced_*.Tick()`, e em `RemoveFramebuffers(..., FramebufferRemoval::Flush)`), `DeleteImage(ImageId, bool immediate_delete = false, FramebufferRemoval fb_removal = FramebufferRemoval::Flush)` (**não alterar** a chamada do coletor em `texture_cache.h:204`), `RemoveFramebuffers(std::span<const ImageViewId>, FramebufferRemoval fb_removal = FramebufferRemoval::Flush)`; somente `TextureCache::UnmapMemory` chama `DeleteImage(id, false, FramebufferRemoval::Defer)`.
   - Testes em `frame-stats-harness` + mutantes cobrindo remoção por 3ª thread sem flush, dreno antes do `Tick` de sentenciados e ausência de duplicata se `GetFramebufferId` drenar antes de `TickFrame`.
2. `PD2-E5-A1`:
   - `src/video_core/render_view.h`, `src/video_core/renderer_vulkan/vk_rasterizer.cpp`, `src/video_core/back_thread_stats.cpp`: 7 contadores em `RenderView::CheckCounters` (`acr_override`, `acr_true`, `acr_false`, `acr_conditional`, `acr_compare_values`, `acr_fast_posted`, `acr_fast_skipped`), atualizados apenas quando `BackStats::Enabled()` e impressos na linha `Render thread` (nível `basic`).
3. `PD2-E5-A2`:
   - `src/video_core/render_view.h` (`PacketKind::EndConditionalRendering` + função pura `ClassifyAcr(override_mode, render_mode, hcr_may_be_active)` retornando `{SlowCatchUp, FastSkipNoOp, FastPostEnd}`), `src/video_core/renderer_vulkan/vk_rasterizer.{h,cpp}` (`hcr_may_be_active`, caminho rápido em `AccelerateConditionalRendering()` sob `render_thread_on`, `case PacketKind::EndConditionalRendering: query_cache_runtime.EndHostConditionalRendering()` em `PlayOutsideDraw` sem tocar `samples_budget`).
   - Testes em `src/tests/video_core/render_view.cpp` e mutantes em `tools/frame-stats-harness/render-view-mutants.py` cobrindo todas as combinações de `ClassifyAcr` (inclusive modo desconhecido → `SlowCatchUp`, e "ativo sem HCR" → `FastPostEnd`).
Não tocar: `texture_cache.h:204` (coletor), `SamplesPostBudget` (já fechado), frente de UI.
Verificação: `frame-stats-harness` em O2, ASan+UBSan e TSan; mutantes novos e afetados de `pending_framebuffer_removals.h` e `render_view.h` (0 sobreviventes); `sh tools/msvc-check/run.sh <base>` com 0 achados; `docs_check.py --check` e `code_index.py --check`.
Entrega: relato curto (modelo `docs/handoff-template.md`) em `docs/draw-path-plan.md` logo após 32.14, linha em `docs/history/validation-log.md`, enfileirar revisão do diff em `docs/inbox/reviewer.md` e esvaziar `docs/inbox/coder.md`.
```
