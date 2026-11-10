# Handoff: revisor

Atualizado: 2026-11-10 · `dev` no commit do parecer 7.9.33, sobre `8dc7044` · `main` em `8c35f3f` (marco do T1)

## 1. Agora
- Em curso: alcance escrito provado do 7.9 · com usuário · volta: validação Windows de `handoff-planner.md` 3; parecer em 7.9.33.
- Próximo passo: abrir o crítico preexistente 7.9-B6 como item prioritário · quem: planejador · pronto quando: encaminhamento registrado antes do próximo item.
- Depois, em ordem: lote Windows; `2a836bf` e reorganizações de 2026-11-09; segunda passada da auditoria, se pedida.
- Bloqueio: nenhum da entrega do alcance escrito; 7.9-B6 é crítico independente fora do diff, para o planejador.
## 2. Leia antes de agir
- `perf-ledger.md` 0 e 2: como conferir uma afirmação de custo ou ganho e o saldo contra a âncora; custo acima do orçamento é [B] (`AGENTS.md` 2).
- `gpu-contract-inventory.md` 7.9.33: parecer do alcance escrito, B5 fechado, B6 preexistente; próximos ids 7.9-B7 e 7.9-D18.
- `gpu-contract-inventory.md` 7.9.26 e 7.9.31: fechamento, relato e limites de cobertura; não repetir as rodadas registradas.
- `gpu-contract-inventory.md` 7.5.25: delta B2/B3 aprovado; próximos ids 7.5-B4 e 7.5-D7.
- `history/mechanical-lot-2026-11-10.md` Lote.1 e M6.2: lote aprovado; M6-D1 com o planejador.
- `history/audit-2026-11-10.md`: alcance da auditoria e pontos para o planejador.
## 3. Aguardando validação
nenhum (lote Windows em `handoff-planner.md` 3).
## 4. Passagens em aberto
- Para planejador: 7.9-B6, crítico preexistente independente · `8dc7044` · espera: encaminhamento prioritário; fonte 7.9.33.
- Para usuário: 7.9 alcance escrito aprovado · `559a45b` · espera: rodada; parecer em `gpu-contract-inventory.md` 7.9.33.
- Para usuário: 7.5 aprovado · `12089f7` · espera: rodada de `handoff-planner.md` 3; parecer em 7.5.25.
- Para planejador: M6-D1 (7.9.29), O5-D7 (O0.19.5), 7.9-D5/D7 e 7.5-D2 · espera: decisões e medidas nas fontes.
## 5. Decisões vigentes
| Decisão | O que a derrubaria | Fonte |
| --- | --- | --- |
| Alcance escrito aprovado; adaptador real cobre B5, resíduos aceitos por leitura | store dentro do ligado além da marca, ou divergência de alinhamento/fiação | `gpu-contract-inventory.md` 7.9.33 |
| Janelas: exceção de 4.1; B4 fechado com método real extraído | delta que altere a ligação fora do método testado | `gpu-contract-inventory.md` 7.9.22 e 7.9.29 |
| Centro por centroid em builtin é concessão aceita | borda diferente em multisample; posição fora do cancelamento de perspectiva | `ocarina-plan.md` O0.19.1 |
| Sonda native-s7-probe não vale como evidência | reparo com mutações de permutar, omitir e duplicar store | `ocarina-plan.md` O0.13.11 |
| Não inferir dono do Composite por uma submissão | desenho do dono | `gpu-contract-inventory.md` 7.8 |
## 6. Aberto
K1-kernel nunca rodou (`ocarina-plan.md` O1.7); S10-D e S11-D com o planejador; áreas não auditadas (`history/audit-2026-11-10.md` 2).
## 7. Retirado
| Conclusão | Por que caiu |
| --- | --- |
| 7.9-D6, item 1, só para o braço base | `written` caiu lá; escrita a 8 MiB volta a ser candidata (7.9.14/15) |
| Ausência de ciclo e diff sugerido em 7.5.18/19 | cauda selada viajava em stub; delta tira o selo (7.5.22/25) |
## 8. Armadilhas desta tarefa
- B6 não é falha da prova nova: alcance desconhecido não promove `is_written`; conferir o roteamento e a máscara separadamente.
- Não repetir as rodadas de `4727400..559a45b` nem `70fb303..12089f7`; contagens e limites estão nos relatos e no registro.
