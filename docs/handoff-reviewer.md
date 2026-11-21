# Handoff: revisor

Atualizado: 2026-11-21 · `dev` no commit deste handoff

## 1. Agora
- **Bloco Crítico 2 bloqueado** em `draw-path-plan.md` 32.71, sobre `08483bd`. `BC2-B1` em RT-M1.
  `BC2-B2` a `BC2-B5` em PD2-WFI. O planejador recebe o parecer e volta com delta dos bloqueios.
- **Bloco Crítico 1 com o codador.** Desenho em 32.65 + 32.67, aprovação em 32.68 e relato reservado em 32.69.
  `BC1-D9` e `BC1-D10` entraram no despacho. A próxima revisão é do diff.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.70–32.71 para o delta do Bloco 2. 32.65/32.67 para o orçamento e o carry do Bloco 1.
- `critical-path-study.md` 4–6 para os números da sacada de `824fb44e`.

## 3. Aguardando validação
`windows-pending.md` (para `AUD-B1`, falta partida com fences `Accurate`; `L4-0`, `L4-1` e `AUD-D1` já confirmados em `824fb44`).

## 4. Passagens em aberto
- O planejador retira o pedido respondido da caixa ao ler 32.71. Voltam os `[B]` como delta.

## 5. Armadilhas desta tarefa
- WFI com só samples pendentes ainda entra em `TFBCounterStreamer::SyncWrites` no `NotifyWFI` atual.
