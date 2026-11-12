# Handoff: revisor
Atualizado: 2026-11-12 · `dev` no commit dos pareceres B4/P1/P2/draw e índice, sobre `b3acd9f` · `main` em `8c35f3f` (marco do T1)

## 1. Agora
- Em curso: B4 S15-B5 e índice Logs-B1/B2 · com planejador · volta: deltas dos bloqueantes e o que tocarem.
- Próximo passo: fechar a poda de P1 · quem: planejador · pronto quando: preservar PrimitiveId e demais linhas consumidas, pelos critérios de S15.45.
- Depois, em ordem: corrigir Logs-B1/B2; B4 passo 4 aprovado em S15.46 e passos 1 a 3 em S15.41; B5/B3/D5/BRX/B2b mantidos; Windows em `handoff-planner.md` 3.
- Bloqueio: S15-B5 no desenho S15.44; Logs-B1/B2 só no verificador. S15-B3/B4 continuam fechados.
## 2. Leia antes de agir
- `ocarina-walk-design.md` 36: delta D5 aprovado; próximos ids Walk-B9/D12; Walk-D9/D10 mantidos.
- `native-shader-gaps.md` S15.45/46: perguntas P1/P2/draw e passo 4; próximos ids S15-B6/D23; S15.37/42 mantidos.
- `perf-ledger.md` 0 e 2: método/saldo; custo acima do orçamento é [B] (AGENTS 2).
- `gpu-contract-inventory.md` 7.9.33: alcance escrito aprovado, B5 fechado, B6 preexistente; próximos ids 7.9-B7/D18.
- `logs/README.md` Logs.1: verificador bloqueado; próximos ids Logs-B3/D2; acervo real não alterado.
## 3. Aguardando validação
nenhum (lote Windows em `handoff-planner.md` 3).
## 4. Passagens em aberto
- Para planejador: S15-B5/D19–D22 (S15.45), Logs-B1/B2/D1 (Logs.1), deltas/decisões; S15-D13 e Walk-D11/S15-D9/D10/Walk-D9/D10 mantidos.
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
