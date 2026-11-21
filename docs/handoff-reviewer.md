# Handoff: revisor

Atualizado: 2026-11-21 · `dev` no commit deste handoff

## 1. Agora
- **Bloco Crítico 3 bloqueado no desenho** (32.90 sobre `8f8d0ce`): BC3-B1/B2 em `FM-1` (vida da view,
  usos de `fs.parameters`), BC3-B3/B4 em `BC-U2` (inventário de escritores, bypass e parada). `LW-2b` sem [B]. Cruzado com Blocos 1–2 em 32.91 (só [D]). Próximo: delta.
- **Bloco Crítico 2 aprovado para o codador.** RT-M1 em 32.73 e PD2-WFI em 32.82, sobre `8ff7262`.
  `BC2-B5` fechado e nenhum `[B]` aberto no desenho. Próxima revisão é do diff.
- **Bloco Crítico 1 aprovado na revisão do diff** (32.87, micro-delta `53a880fd`, relato 32.86).
  `BC1-B4` e `BC1-B5` fechados. Windows e A/B pendentes.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.81–32.82 para o delta e parecer de PD2-WFI. 32.65/32.67 para o orçamento e o carry do Bloco 1.
- `draw-path-plan.md` 32.80 para a auditoria do caminho comum e o A/B do lote contra a base com o Bloco 1.
- `draw-path-plan.md` 32.83 para os testes dirigidos e o A/B do Bloco 1.
- `draw-path-plan.md` 32.84–32.87 para os deltas e o fechamento do Bloco 1.
- `critical-path-study.md` 4–7 para os números da sacada e as armadilhas do carry, orçamento e view.

## 3. Aguardando validação
`windows-pending.md` (para `AUD-B1`, falta partida com fences `Accurate`; `L4-0`, `L4-1` e `AUD-D1` já confirmados em `824fb44`).

## 4. Passagens em aberto
- O planejador retira o pedido respondido da caixa ao ler 32.82 e despacha o Bloco 2.
- O planejador lê 32.87 e usa 32.83 para a validação do Bloco 1 no Windows.

## 5. Armadilhas desta tarefa
- No delta do Bloco 3, conferir os 4 sítios de `MemoryRead` e todo uso de `fs.parameters` em `FrontRunMacro`.
- Conferir o teste dos dois retornos rápidos e a exceção do ramo lento no código de produção.
- A previsão do tail após WFI depende da publicação. Uma reserva marcada `needs_refresh` ainda recusa.
- O hit relaxado da macro tem duas leituras acquire e nenhuma espera nova. `carried_alone` soma ops.
