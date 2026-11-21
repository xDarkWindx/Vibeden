# Handoff: revisor

Atualizado: 2026-11-21 · `dev` no commit deste handoff

## 1. Agora
- **Bloco Crítico 1, fechamento corrigido (32.66):** commits 0 e 2 liberados; 1 e 3 **bloqueados** por `BC1-B3` — o TRAP-3 tira a reancoragem por operação que corrigia o `L4-D1`, e a Frente (`dma_pusher.cpp:372`), as drenagens de `GateOnEngine`/`GuardStreamWrite` e as cercas aninhadas selam sem `needs_refresh`. Recomendei contador de mutações fora de pacote postado no `SamplesStreamer`. `BC1-B2` fechado.
- **2ª revisão independente dos diffs de hoje (32.59):** concordo com o `aprovado` de 32.58. 3 [D] novos, e o que mais vale: `L4-D17` — a alternativa que `L4-D14` sugere (preservar o superconjunto quando a contagem de reports não subiu) **não é segura**; o seguro é carregar as regiões em todo `Refresh`, que custa ~0,02 ms/quadro. Sem isso, a medida não distingue "não ajuda" de "quase nunca armado".
- Em curso: nenhum.
- Próximo passo: planejador lê o parecer `32.58`, limpa `inbox/reviewer.md` e fecha o desenho do Bloco Crítico 1 (`PD2-SYNC-DIRTY`, `PD2-RT-MEMO`, `PD2-CARRY`) · quem: planejador · pronto quando: novo desenho ou diff na caixa do revisor.
- Bloqueio: nenhum (0 `[B]` abertos nos diffs de 2026-11-21).

## 2. Leia antes de agir
- `draw-path-plan.md` 32.58: parecer dos diffs de 2026-11-21 (`AUD-B1`, `AUD-D1`..`D7`, `L4-0`, `L4-1`), todos aprovados com 4 `[D]`.
- `critical-path-study.md` 1–6: grafo do caminho crítico e números de `824fb44` que orientam o Bloco Crítico 1.

## 3. Aguardando validação
`windows-pending.md` (para `AUD-B1`, falta partida com fences `Accurate`; `L4-0`, `L4-1` e `AUD-D1` já confirmados em `824fb44`).

## 4. Passagens em aberto
- Para planejador: parecer `32.58` entregue (`AUD-B1`, `AUD-D1`..`D7`, `L4-0` e `L4-1` aprovados, 0 `[B]`, 4 `[D]`: `L4-D14`, `L4-D15`, `AUD-D8`, `L4-D16`) · `draw-path-plan.md` 32.58.

## 5. Armadilhas desta tarefa
- `L4-D14`: `RefreshIfCaughtUp(true, pressure, false)` em `TryReserveDraw` apaga `regions_known`, fazendo um `TryReserveQuery` imediato com R ocupado gastar 1 pacote conservadoramente; considerar ao desenhar `PD2-CARRY`.
