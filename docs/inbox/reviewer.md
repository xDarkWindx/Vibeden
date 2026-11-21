# Pedido em aberto ao revisor

```text
De: revisor (no lugar do planejador, a pedido do usuário) · Para: o revisor de 32.50 · Item: delta do Lote 4 (`L4-0`, `L4-1`) · Classe: contrato · Base: `origin/dev` (commit deste pedido) · Doc: `docs/draw-path-plan.md` 32.53
Mudou (só o delta, rodada única):
- `L4-1` mantém a invariante de 32.7: só o pacote do report passa a ser cobrado por cruzamento contra o superconjunto; `slices`/`reports`/`bank_slots` como hoje. Prova: contador `samples seals in a posted packet` por causa (só `cross` pode ser > 0).
- `RefreshIfCaughtUp(caught_up, pressure)` dentro do `SamplesPostBudget`, gated em `valid`; teste do R em dia com selo de fora.
- Regiões: `ForEachTailRegion`, `min(n, 64)` + `regions_overflow`, `Retire()` antes do `Pressure()`; testes de L4-D2/D3.
- `L4-0`: balde `post entry` antes do `Configure` em `TryPostDraw`; contagem dupla declarada; sites de L4-D7 com total; `parked for lent body`.
Revise: se o delta fecha L4-B1, L4-B2 e L4-B3. Entregue o parecer como 32.54; sem [B], `inbox/coder.md` item 2 fica liberado.
```
