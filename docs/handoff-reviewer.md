# Handoff: revisor

Atualizado: 2026-11-21 · `dev` no commit deste handoff

## 1. Agora
- **RT-M1 aprovado em 32.73. PD2-WFI bloqueado** em `draw-path-plan.md` 32.77, sobre `6d25a7c`.
  `BC2-B3` fechado. `BC2-B2` e `BC2-B5` seguem abertos. O planejador revê o pedido antes de devolver o delta.
- **Bloco Crítico 1 com o codador.** Desenho em 32.65 + 32.67, aprovação em 32.68 e relato reservado em 32.69.
  `BC1-D9` e `BC1-D10` entraram no despacho. A próxima revisão é do diff.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.76–32.77 para o delta de PD2-WFI. 32.65/32.67 para o orçamento e o carry do Bloco 1.
- `critical-path-study.md` 4–6 para os números da sacada de `824fb44e`.

## 3. Aguardando validação
`windows-pending.md` (para `AUD-B1`, falta partida com fences `Accurate`; `L4-0`, `L4-1` e `AUD-D1` já confirmados em `824fb44`).

## 4. Passagens em aberto
- O planejador retira o pedido respondido da caixa ao ler 32.77. RT-M1 pode seguir em separado.

## 5. Armadilhas desta tarefa
- O upload de recuperação pode cobrir bytes mais novos de outro report na mesma página Vulkan.
- A Frente lê semáforos direto após `GpuSplit::Drain`, mesmo com E ociosa.
