# Handoff: revisor
Atualizado: 2026-11-11 · `dev` no commit do parecer 7.10.17, sobre `9b05efe` · `main` em `8c35f3f` (marco do T1)

## 1. Agora
- Em curso: nenhum; desenho do passo 2 de 7.10 aprovado · com planejador · volta: diff da implementação pelo fechamento.
- Próximo passo: fechar o desenho do passo 2 e passar ao codador · quem: planejador · pronto quando: fechamento e pedido commitados; B5/B6 fechados, decisão do usuário sobre B3 mantida.
- Depois, em ordem: novas entregas solicitadas ao revisor; validações conforme `handoff-planner.md` 3.
- Bloqueio: nenhum nesta peça; passo 2 aprovado no desenho (7.10.17); passo 1 aprovado no diff e medido no Ocarina, falta FE.
## 2. Leia antes de agir
- `gpu-contract-inventory.md` 7.10.17, 7.10.16 e 7.10.15: delta aprovado e contexto; próximos ids 7.10-B7/D6.
- `native-shader-gaps.md` S13.38: delta aprovado; próximos ids S13c-B6/D11, S13-B2/D2 e S13b-B2/D7.
- `perf-ledger.md` 0 e 2: como conferir uma afirmação de custo ou ganho e o saldo contra a âncora; custo acima do orçamento é [B] (`AGENTS.md` 2).
- `gpu-contract-inventory.md` 7.9.33: parecer do alcance escrito, B5 fechado, B6 preexistente; próximos ids 7.9-B7 e 7.9-D18.
- `gpu-contract-inventory.md` 7.5.50, 7.5.49 e 7.5.47: diff aprovado, relato e fechamento; próximos ids 7.5-B13/D24.
## 3. Aguardando validação
nenhum (lote Windows em `handoff-planner.md` 3).
## 4. Passagens em aberto
- Para planejador: 7.10 · `9b05efe`, parecer 7.10.17 · espera: fechamento do passo 2; B5/B6 fechados; validação do passo 1 em handoff-planner 3.
- Para planejador/usuário: passo 3 de 7.5-D2 · `814d815`, parecer 7.5.50 · espera: D22/D23 e Windows; passos 1/2 aprovados; B11 à parte.
- Para planejador/usuário: S13c · `bb16eaa`, parecer S13.38 · espera: pendências de validação em `handoff-planner.md` 3; revisão do delta concluída.
- Para planejador: 7.9-B6, crítico preexistente independente · `8dc7044` · espera: ordenação pela prioridade vigente de AGENTS 1; fonte 7.9.33.
- Para usuário: 7.9 alcance escrito (`559a45b`, parecer 7.9.33) e 7.5 (`12089f7`, parecer 7.5.25) aprovados · espera: rodada de `handoff-planner.md` 3.
- Para planejador: M5-D1 e Perf-D1/D2 (lote M5.2/Perf.1), M6-D1, O5-D7 e 7.9-D5/D7 · espera: decisões e medidas nas fontes.
## 5. Decisões vigentes
| Decisão | O que a derrubaria | Fonte |
| --- | --- | --- |
| Alcance escrito aprovado; adaptador real cobre B5, resíduos aceitos por leitura | store dentro do ligado além da marca, ou divergência de alinhamento/fiação | `gpu-contract-inventory.md` 7.9.33 |
| Janelas: exceção de 4.1; B4 fechado com método real extraído | delta que altere a ligação fora do método testado | `gpu-contract-inventory.md` 7.9.22 e 7.9.29 |
| Não inferir dono do Composite por uma submissão | desenho do dono | `gpu-contract-inventory.md` 7.8 |
| 7.5-B7 fechado pelo invariante "cauda com report implica lugar livre" (leitura e sonda aleatória) | caminho novo de selo ou de registro de report fora de `Ledger::Seal`/`PrepareReport`; a recusa de `Presync` num jogo | `gpu-contract-inventory.md` 7.5.43 |
## 6. Aberto
K1-kernel nunca rodou (`ocarina-plan.md` O1.7); S10-D e S11-D com o planejador; áreas não auditadas (`history/audit-2026-11-10.md` 2 e 5).
## 7. Retirado
| Conclusão | Por que caiu |
| --- | --- |
| 7.9-D6, item 1, só para o braço base | `written` caiu lá; escrita a 8 MiB volta a ser candidata (7.9.14/15) |
| Ausência de ciclo e diff sugerido em 7.5.18/19 | cauda selada viajava em stub; delta tira o selo (7.5.22/25) |
## 8. Armadilhas desta tarefa
- 7.10: B3 decidido pelo usuário (apagar com alarme); não reabrir. duas observações aprovadas; preservar lifetime das cópias publicadas e faixas no esgotamento.
- Não repetir `4727400..559a45b`, `70fb303..12089f7` nem `85b827e..d789fb1`. Não repetir `1381605..9264b4a`; `uniform-wrapper` não prova índice uniforme. S13c-B3 é preexistente exposto pelo diff, não independente.
