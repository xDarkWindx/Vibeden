# Handoff: revisor
Atualizado: 2026-11-12 · `dev` no commit dos cinco pareceres, sobre `d89f3c5` · `main` em `8c35f3f` (marco do T1)

## 1. Agora
- Em curso: Walk-B5 (delta incompleto) e Walk-B6 (janela Debug) · com codador/planejador · volta: texto do período parcial e validação da entrada inválida.
- Próximo passo: corrigir Walk-B5/B6 · quem: codador/planejador · pronto quando: critérios de caminhada 24/25 com casos e mutações; S15-D3/D4 decididas pelo planejador.
- Depois, em ordem: validar S15 lote A/B1/B2a e S13d no Windows; novas entregas pedidas na caixa; lote em `handoff-planner.md` 3.
- Bloqueio: Walk-B5/B6; Walk-B4 fechado em 24, Walk-B3 em 19; S15-B1, S13d-B1, Walk-B1/B2 e 7.11-B1/B2/B3/B4 fechados.
## 2. Leia antes de agir
- `ocarina-walk-design.md` 24/25: D2 ainda bloqueado por B5, janela por B6; próximos ids Walk-B7/D9.
- `native-shader-gaps.md` S15.12/13/14: três diffs aprovados, próximos ids S15-B2/D5; S13.45 aprovado, S13d-B2/D8; 7.11-B5/D8.
- `perf-ledger.md` 0 e 2: conferir custo/ganho e saldo contra a âncora; custo acima do orçamento é [B] (`AGENTS.md` 2).
- `gpu-contract-inventory.md` 7.9.33: alcance escrito aprovado, B5 fechado, B6 preexistente; próximos ids 7.9-B7/D18.
- `gpu-contract-inventory.md` 7.5.50/49/47: diff aprovado, relato e fechamento; próximos ids 7.5-B13/D24.
## 3. Aguardando validação
nenhum (lote Windows em `handoff-planner.md` 3).
## 4. Passagens em aberto
- Para codador/planejador: Walk-B5/B6 · `b74334e`/`dcf8ee1`, caminhada 24/25 · espera: delta; S15 A/B1/B2a aprovados em S15.12/13/14, D3/D4 para decisão e Windows; S13d aprovado em S13.45.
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
