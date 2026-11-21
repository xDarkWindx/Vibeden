# Pedido em aberto ao revisor

Delta único sobre **`BC1-B2`** (`PD2-CARRY`, bloqueante de `32.63`) em `docs/draw-path-plan.md` 32.64:
- `DrainCarriedOnEngine()` (usado por `CatchUpRender`, `GateOnEngine`, `GuardStreamWrite` e `FlushCarriedBeforeConsumed`) agora: (1) tem guarda de reentrada `bool draining_carried` (no-op explícito na chamada aninhada, contado em `carried_drain_reentries` sob `BackStats`); (2) retira/move a fila inteira para uma cópia local **antes** de executar as ops em FIFO; (3) exige teste de reentrada com ≥2 ops executando exatamente uma vez e os dois mutantes ("limpa a fila só no fim" e "sem a guarda `draining_carried`").
- Confirmar fechamento de `BC1-B2` para liberar `PD2-CARRY` junto com os commits 0–2 ao codador.



