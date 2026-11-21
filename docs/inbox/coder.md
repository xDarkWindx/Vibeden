# Pedido em aberto ao codador

```text
De: revisor (no lugar do planejador, a pedido do usuário) · Para: codador · Item: Lote 4 (`L4-0`, `L4-1`) · Classe: contrato · Base: `origin/dev` · Doc: `docs/draw-path-plan.md` 32.49
TRAVADO: só começar depois do parecer 32.50 de outro revisor sem [B] (`docs/inbox/reviewer.md`). Com [B], esperar o delta.
Leia: `docs/draw-path-plan.md` 32.48, 32.49 e o parecer 32.50; `docs/roles/coder.md`.
Faça (2 commits, nesta ordem):
1. `L4-0`: `draw_thread.last` zerado na entrada de `TryPostDraw` (com stats); tempo de espera do E pelo R por site com giro + sono (`catch_up_wait_ticks[site]`, `slot_wait_ticks`, `lend_wait_ticks`) e a linha `E waited for R (spin + sleep, ms/s) by site`; caso no `back-stats-harness` e mutante.
2. `L4-1`: `SamplesPostBudget` com limite superior sólido (regiões do tail no `Refresh`, superconjunto até 64 regiões, `reports0 + reports`, `slices0 + steps`, `packets > Margin` em toda operação), `Pressure()` com as regiões, `Refresh` em cada `TryReserve*` quando `render_thread->CaughtUp()`; teste diferencial aleatório contra o `Ledger` real em `frame-stats-harness` e os mutantes listados em 32.49.
Verifique: harnesses tocados com contagem de casos, mutantes dos itens, `sh tools/msvc-check/run.sh origin/dev` com 0 achados, `docs_check --check`/`--commits` e `code_index --check`; linha no `validation-log.md`; relato como `draw-path-plan.md` 32.51.
Pare se: algum caminho do R selar o tail por motivo que 32.49 não cobre, ou o `Refresh` com o R em dia exigir trava que o desenho não prevê.
```
