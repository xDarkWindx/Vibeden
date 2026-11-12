# Handoff: revisor
Atualizado: 2026-11-12 · `dev` no commit dos pareceres perf-report/B5/B4, sobre `8208a0d` · `main` em `8c35f3f` (marco do T1)

## 1. Agora
- Em curso: Perf-B1 e desenho B4 S15-B3/B4 · com planejador · volta: deltas dos bloqueantes e o que tocarem.
- Próximo passo: fechar os deltas dos bloqueantes · quem: planejador · pronto quando: critérios de perf-ledger 3.7 e S15.36 atendidos, com pedido na caixa.
- Depois, em ordem: B5 aprovado no desenho em S15.35, fechamento devido; B3/D5/BRX/B2b aprovados nos pareceres anteriores; Windows em `handoff-planner.md` 3.
- Bloqueio: Perf-B1 no perf-report; S15-B3/B4 no desenho B4. B5 não depende desses bloqueantes.
## 2. Leia antes de agir
- `ocarina-walk-design.md` 36: delta D5 aprovado; próximos ids Walk-B9/D12; Walk-D9/D10 mantidos.
- `native-shader-gaps.md` S15.35/36: B5 aprovado no desenho, B4 bloqueado; próximos ids S15-B5/D16; B3/B2b em S15.30/28.
- `perf-ledger.md` 3, item 7: Perf-B1 e sonda de janela incompatível; próximos ids Perf-B2/D4; método/saldo em 0 e 2.
- `gpu-contract-inventory.md` 7.9.33: alcance escrito aprovado, B5 fechado, B6 preexistente; próximos ids 7.9-B7/D18.
- `gpu-contract-inventory.md` 7.5.50/49/47: diff aprovado, relato e fechamento; próximos ids 7.5-B13/D24.
## 3. Aguardando validação
nenhum (lote Windows em `handoff-planner.md` 3).
## 4. Passagens em aberto
- Para planejador: Perf-B1/D3 (ledger 3.7), S15-B3/B4 e D13–D15 (S15.35/36); espera: deltas/fechamento. Walk-D11 e S15-D9/D10/Walk-D9/D10 mantidos.
- Para planejador/usuário: P-1/D1/D3 aprovados · caminhada 15/19 · espera: validações de `handoff-planner.md` 3; Walk-D6/D7 incorporadas em 17/19.
- Para planejador/usuário: 7.11 (`58d4021`, 7.11.17), passo 3 de 7.5-D2 (`814d815`, 7.5.50) e S13c (`bb16eaa`, S13.38) aprovados · espera: validações de `handoff-planner.md` 3; D6 preservada/D7 adiada em 7.11.15 e D22/D23 em 7.5.50.
- Para planejador: 7.9-B6, crítico preexistente independente · `8dc7044`, 7.9.33 · espera: ordenação por AGENTS 1.
- Para usuário: 7.9 alcance escrito (`559a45b`, 7.9.33) e 7.5 (`12089f7`, 7.5.25) aprovados · espera: rodada de `handoff-planner.md` 3.
- Para planejador: M5-D1 e Perf-D1/D2 (M5.2/Perf.1), M6-D1, O5-D7 e 7.9-D5/D7 · espera: decisões e medidas nas fontes.
## 5. Decisões vigentes
| Decisão | O que a derrubaria | Fonte |
| --- | --- | --- |
| Alcance escrito aprovado; adaptador real cobre B5, resíduos aceitos por leitura | store dentro do ligado além da marca, ou divergência de alinhamento/fiação | `gpu-contract-inventory.md` 7.9.33 |
| Janelas: exceção de 4.1; B4 fechado com método real extraído | delta que altere a ligação fora do método testado | `gpu-contract-inventory.md` 7.9.22 e 7.9.29 |
| 7.5-B7 fechado pelo invariante "cauda com report implica lugar livre" | caminho novo de selo/registro fora de `Ledger::Seal`/`PrepareReport`; recusa de `Presync` num jogo | `gpu-contract-inventory.md` 7.5.43 |
## 6. Aberto
K1-kernel nunca rodou (`ocarina-plan.md` O1.7); S10-D/S11-D com planejador; áreas não auditadas (`history/audit-2026-11-10.md` 2/5); não inferir dono do Composite por submissão (`gpu-contract-inventory.md` 7.8).
## 7. Retirado
| Conclusão | Por que caiu |
| --- | --- |
| 7.9-D6, item 1, só para o braço base | `written` caiu lá; escrita a 8 MiB volta a ser candidata (7.9.14/15) |
| Ausência de ciclo e diff sugerido em 7.5.18/19 | cauda selada viajava em stub; delta tira o selo (7.5.22/25) |
## 8. Armadilhas desta tarefa
- 7.10: B3 decidido pelo usuário (apagar com alarme); não reabrir. B7 fechado pelo predicado comum; harness prova decisão, fiação é leitura.
- 7.11: a barreira gráfica de `CopyBufferToImage` tem cobertura por `Flush`/upload-end seguinte (D6); B4 é tick do staging de entrada, não do temporário RGBA.
- Não repetir `4727400..559a45b`, `70fb303..12089f7`, `85b827e..d789fb1` nem `1381605..9264b4a`; `uniform-wrapper` não prova índice uniforme. S13c-B3 é preexistente exposto pelo diff.
