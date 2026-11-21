# Handoff: revisor

Atualizado: 2026-11-21 · `dev` no commit deste handoff

## 1. Agora
- **Bloco Crítico 2 aprovado para o codador.** RT-M1 em 32.73 e PD2-WFI em 32.82, sobre `8ff7262`.
  `BC2-B5` fechado e nenhum `[B]` aberto no desenho. Próxima revisão é do diff.
- **Bloco Crítico 1 bloqueado na revisão do diff** (`666d4d1..cd3d735`, parecer 32.83, relato 32.69).
  Aguardam delta `BC1-B4` (identidade no memo de alvos) e `BC1-B5` (falha no carry). Windows e A/B pendentes.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.81–32.82 para o delta e parecer de PD2-WFI. 32.65/32.67 para o orçamento e o carry do Bloco 1.
- `draw-path-plan.md` 32.80 para a auditoria do caminho comum e o A/B do lote contra a base com o Bloco 1.
- `draw-path-plan.md` 32.83 para os testes dirigidos e o A/B do Bloco 1.
- `critical-path-study.md` 4–7 para os números da sacada e as armadilhas do carry, orçamento e view.

## 3. Aguardando validação
`windows-pending.md` (para `AUD-B1`, falta partida com fences `Accurate`; `L4-0`, `L4-1` e `AUD-D1` já confirmados em `824fb44`).

## 4. Passagens em aberto
- O planejador retira o pedido respondido da caixa ao ler 32.82 e despacha o Bloco 2.
- O planejador lê 32.83 e encaminha o delta do diff do Bloco 1.

## 5. Armadilhas desta tarefa
- Conferir o teste dos dois retornos rápidos e a exceção do ramo lento no código de produção.
- A previsão do tail após WFI depende da publicação. Uma reserva marcada `needs_refresh` ainda recusa.
- `front_waiting` também cobre espaço no anel. `carried_alone` soma ops, enquanto a meta do estudo conta pacotes.
