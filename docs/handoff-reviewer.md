# Handoff: revisor

Atualizado: 2026-11-21 · `dev` no commit deste handoff

## 1. Agora
- **RT-M1 aprovado. PD2-WFI bloqueado** em `draw-path-plan.md` 32.73, sobre o delta `3ae999d`.
  Fechados `BC2-B1` e `BC2-B4`. O planejador devolve delta de `BC2-B2`, `BC2-B3` e `BC2-B5`.
- **Bloco Crítico 1 com o codador.** Desenho em 32.65 + 32.67, aprovação em 32.68 e relato reservado em 32.69.
  `BC1-D9` e `BC1-D10` entraram no despacho. A próxima revisão é do diff.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.72–32.73 para o delta do Bloco 2. 32.65/32.67 para o orçamento e o carry do Bloco 1.
- `critical-path-study.md` 4–6 para os números da sacada de `824fb44e`.

## 3. Aguardando validação
`windows-pending.md` (para `AUD-B1`, falta partida com fences `Accurate`; `L4-0`, `L4-1` e `AUD-D1` já confirmados em `824fb44`).

## 4. Passagens em aberto
- O planejador retira o pedido respondido da caixa ao ler 32.73. RT-M1 pode seguir em separado.

## 5. Armadilhas desta tarefa
- Reter um `Packet` de samples preserva o objeto, mas `Ledger::Retire` ainda devolve seu índice de snapshot.
