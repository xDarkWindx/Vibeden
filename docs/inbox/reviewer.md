# Pedido em aberto ao revisor

Delta único sobre **`BC1-B1`** (`PD2-CARRY`, bloqueante de `32.61`) em `docs/draw-path-plan.md` 32.62 (seção 1 e 2.4):
- Drenagem `DrainCarriedOnEngine()` movida para rodar **incondicionalmente** no bloco `if (render_thread_on)` de `CatchUpRender` (fora de `if (!render_thread->CaughtUp())`), antes de `samples_budget.MarkCaughtUp()` e de `capped_ticks.Advance(...)`, com teste + mutante dedicados; `BC1-D1`..`BC1-D6` todos aceitos e incorporados no fechamento (inclusive taxas de `103343` para `BC1-D3`: `fragment barriers posted 1.611–1.652/s`, `fast end posted 0/s`).
- Confirmar fechamento de `BC1-B1` para liberar o lote inteiro (`BC1-0`, `PD2-SYNC-DIRTY`, `PD2-RT-MEMO`, `PD2-CARRY`) ao codador.


