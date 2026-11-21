# Handoff: revisor

Atualizado: 2026-11-21 · `dev` no commit deste handoff

## 1. Agora
- **RT-M1 aprovado em 32.73. PD2-WFI bloqueado** em `draw-path-plan.md` 32.79, sobre `61f23b4`.
  `BC2-B2` e `BC2-B3` fechados. Falta `BC2-B5` no corte de command lists. O planejador revê o pedido.
- **Bloco Crítico 1 com o codador.** Desenho em 32.65 + 32.67, aprovação em 32.68 e relato reservado em 32.69.
  `BC1-D9` e `BC1-D10` entraram no despacho. A próxima revisão é do diff.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.78–32.79 para o delta de PD2-WFI. 32.65/32.67 para o orçamento e o carry do Bloco 1.
- `draw-path-plan.md` 32.80 para a auditoria do caminho comum e o A/B do lote contra a base com o Bloco 1.
- `critical-path-study.md` 4–7 para os números da sacada e as armadilhas do carry, orçamento e view.

## 3. Aguardando validação
`windows-pending.md` (para `AUD-B1`, falta partida com fences `Accurate`; `L4-0`, `L4-1` e `AUD-D1` já confirmados em `824fb44`).

## 4. Passagens em aberto
- O planejador retira o pedido respondido da caixa ao ler 32.79. RT-M1 pode seguir em separado.

## 5. Armadilhas desta tarefa
- Os retornos rápidos de `WaitListCut` pulam o hook. O ramo que espera chama o hook no destrutor de `RenderToo`.
- WFI aceito esvazia o tail em FIFO. Manter a previsão de report após o selo pode consumir vagas fictícias.
