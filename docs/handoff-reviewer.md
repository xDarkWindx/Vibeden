# Handoff: revisor

Atualizado: 2026-11-22 · `dev` no commit deste handoff

## 1. Agora
- **Diff do Bloco Crítico 2 bloqueado** (32.98): `RT-M1` aprovado; `PD2-WFI` com BC2-B6 (`MarkAsWritten` em páginas
  inteiras → voltar a `DoNothing` como o legado). Retirei BC3-D11/D16; o item sai do desenho do Bloco 3 (já com o codador).
- **Bloco Crítico 4 aprovado no desenho** (32.99), só [D]. Entra após o Bloco 3.
- **Bloco Crítico 3** aprovado (32.95) e com o codador; relato em 32.97.
- **Bloco Crítico 1** aprovado no diff (32.87). Windows e A/B pendentes.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.98–32.99 para os pareceres do diff do Bloco 2 e do desenho do Bloco 4.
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
