# Pedido em aberto ao codador

Fila com **1 delta curto** (último `[B]` em aberto do lote; `C3-B3`, `PD2-E4e-B1`, `PD2-E5-B1` e `capture_compat` foram todos aprovados pelo revisor até `2f86d883`). **Não tocar** na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).

---

## Delta único — `PD2-E5-B3` e `PD2-E5-B4'` (`SamplesPostBudget`: folga estrita de `packets` em clear, draw e reset)

```text
Papel: codador. Traga a ponta do `dev`.
Item: delta PD2-E5-B3 + PD2-E5-B4' (parecer `draw-path-plan.md` 32.6). Classe: contrato (só o delta).
Desenho fechado: `draw-path-plan.md` 32.7 (ler também 32.6).
Escopo:
- `src/video_core/render_view.h` (`SamplesPostBudget`: `TryReserveClear` e `TryReserveDraw` exigindo `valid && room.packets > Margin && room.slices > Margin && room.bank_slots > Margin`; `TryReserveReset` exigindo `valid && room.packets > Margin && room.slices > Margin`; remover `OnDrawPosted()` sem guarda);
- `src/video_core/renderer_vulkan/vk_rasterizer.cpp` (`TryPostDraw`: checar `samples_budget.TryReserveDraw()` sem descontar se `BeginPostedPacket` ou outro guarda antes de postar falhar — ou reservar somente quando o pacote vai ser postado; se recusar, incrementar `samples_budget_refused` e retornar `false`, caindo no empréstimo);
- `src/tests/video_core/render_view.cpp` e `tools/frame-stats-harness/render-view-mutants.py` (casos de anel cheio `packets == 0`/`Margin` para Clear, Draw e Reset; sequência relatório + N draws até `slices == Margin` recusando antes de zerar `slices` sem tocar `packets`; mutantes cobrindo cada checagem nova, 0 sobreviventes).
Não tocar: `render_pages.h` (B1 já aprovado), `vk_query_cache.cpp`, nem outros caminhos de `vk_rasterizer.cpp`.
Verificação: `frame-stats-harness` em O2, ASan+UBSan e TSan; mutantes novos e afetados de `render_view.h` (0 sobreviventes); `sh tools/msvc-check/run.sh <base>` com 0 achados; `docs_check.py --check` e `code_index.py --check`.
Entrega: relato curto (modelo `docs/handoff-template.md`) em `draw-path-plan.md` logo após 32.7, linha em `docs/history/validation-log.md`, e esvaziar `docs/inbox/coder.md`.
```
