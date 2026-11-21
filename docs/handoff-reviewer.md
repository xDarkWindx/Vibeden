# Handoff: revisor

Atualizado: 2026-11-21 · `dev` no commit deste handoff

## 1. Agora
- **Bloco Crítico 2 aprovado para o codador.** RT-M1 em 32.73 e PD2-WFI em 32.82, sobre `8ff7262`.
  `BC2-B5` fechado e nenhum `[B]` aberto no desenho. Próxima revisão é do diff.
- **Bloco Crítico 1 bloqueado no delta** (`81d1568..c61e87b0`, parecer 32.85, relato 32.84).
  `BC1-B4` fechado. Falta `BC1-B5` no retorno de `FlushRegion` para a leitura relaxada de macro. Windows e A/B pendentes.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.81–32.82 para o delta e parecer de PD2-WFI. 32.65/32.67 para o orçamento e o carry do Bloco 1.
- `draw-path-plan.md` 32.80 para a auditoria do caminho comum e o A/B do lote contra a base com o Bloco 1.
- `draw-path-plan.md` 32.83 para os testes dirigidos e o A/B do Bloco 1.
- `draw-path-plan.md` 32.84–32.85 para o estado do último delta.
- `critical-path-study.md` 4–7 para os números da sacada e as armadilhas do carry, orçamento e view.

## 3. Aguardando validação
`windows-pending.md` (para `AUD-B1`, falta partida com fences `Accurate`; `L4-0`, `L4-1` e `AUD-D1` já confirmados em `824fb44`).

## 4. Passagens em aberto
- O planejador retira o pedido respondido da caixa ao ler 32.82 e despacha o Bloco 2.
- O planejador lê 32.85 e encaminha o delta de `BC1-B5`.

## 5. Armadilhas desta tarefa
- Conferir o teste dos dois retornos rápidos e a exceção do ramo lento no código de produção.
- A previsão do tail após WFI depende da publicação. Uma reserva marcada `needs_refresh` ainda recusa.
- `FlushRegion` pode retornar no `StaleHit` antes de `CatchUpRender`. O contador `carried_alone` ainda soma ops.
