# Pedido em aberto ao revisor

Delta único de desenho: volta dos **3 `[B]`** do Lote A de estabilidade (`A4-B1`, `A3-B2`, `A6-B3`; A1, A2 e A5 já aprovados em `2b8ac665`). **Não tocar** na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).

---

## Delta único — Fechamento do desenho do Lote A (`A4-B1`, `A3-B2`, `A6-B3`)

```text
Papel: revisor. Traga a ponta do `dev`.
Item: volta do delta de desenho do Lote A (`A4-B1`, `A3-B2`, `A6-B3`; `A4-D3` e `A2-D1` adotados). Classe: localizada (só o delta de desenho).
Desenho e fechamento: `docs/architecture-plan.md` 14.3 (parecer) e 14.4 (fechamento do planejador).
Pontos a conferir:
1. A4-B1 (+ A4-D3): com `variants.empty()` só `spare_sampler` serve (nulo relança); helper puro cobre vazio com/sem `spare`; `Variant::handle` resolvido no `Emplace` (zero ramo por draw) e devolução de `custom_border_color_budget` em erro.
2. A3-B2: `ReleaseIdleBuffers()` abre com `DRAW_SIDE_BACK_ONLY(Staging, ...)` e `guard.Lock()`; `CreateBufferOverBudget`/`CreateAlignedBuffer` abrem com `DRAW_SIDE_BACK_ONLY(Allocator, ...)`.
3. A6-B3: `NewHandlerWindow` é `thread_local` (zero compartilhamento/lock/alocação); em `GiveUp` (5 s ou >4 GiB ou ausente) o `new_handler` lança `std::bad_alloc` (nunca retorna sem liberar memória); teste puro cobre `GiveUp` em 5 s.
Entrega: parecer curto (modelo `docs/handoff-template.md`) em `docs/architecture-plan.md` logo após 14.4, linha em `docs/history/validation-log.md`, e esvaziar `docs/inbox/reviewer.md`.
```
