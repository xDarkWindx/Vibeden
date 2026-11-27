# Pedido em aberto ao codador

Lote de três itens, despachado pelo planejador a subagentes (`critical-path-study.md` 10.40 tem as decisões que valem
sobre os desenhos). Um relato por item, no rótulo 10.x livre seguinte do `dev`, e uma linha em `validation-log.md`.

1. **E1-A-B2, fecho de `10.36`** (contrato): desenho `critical-path-study.md` 10.38, com 10.40 (pré-passagem e portão
   por entrada ficam). Testes e mutantes de 10.38 item 3.
2. **D1** (contrato/coerência): desenho 10.37.3, com 10.40 (item 2 sem política, item 1 em commit separado, resíduo
   declarado). Contador `read_early_dropped_over_held` na linha `Read back early`.
3. **E2-2** (experimento, `AGENTS.md` 4.1): desenho 10.37.2, com 10.40 (política `e2_samples_budget=off|e2-2a|e2-2`,
   decisão no slot, caso adversarial). Depois dos itens 1 e 2.

Não toque em `src/yuzu/`. Preserve CRLF onde existe.
