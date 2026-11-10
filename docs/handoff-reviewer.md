# Handoff: revisor

Atualizado: 2026-11-10 · `dev` no commit do parecer 7.5.41, sobre `510d975` · `main` em `8c35f3f` (marco do T1)

## 1. Agora
- Em curso: correções do passo 2 de 7.5-D2 · com planejador/codador · desenho B8/B9/B10 aprovado em 7.5.41.
- Próximo passo: fechamento com decisão sobre D13 e implementação; volta ao revisor como delta dos bloqueios.
- Bloqueio: diff do passo 2 ainda espera correções B7/B8/B9/B10; B11 é preexistente independente. Passo 1 aprovado.
## 2. Leia antes de agir
- `native-shader-gaps.md` S13.14/S13.18: próximos ids S13-B2/D2 e S13b-B2/D5; não repetir a faixa `86f066f..cc91280`.
- `perf-ledger.md` 0 e 2: como conferir uma afirmação de custo ou ganho e o saldo contra a âncora; custo acima do orçamento é [B] (`AGENTS.md` 2).
- `gpu-contract-inventory.md` 7.9.33: parecer do alcance escrito, B5 fechado, B6 preexistente; próximos ids 7.9-B7 e 7.9-D18.
- `gpu-contract-inventory.md` 7.5.25: delta B2/B3 aprovado; validação Windows conforme lote.
- `history/mechanical-lot-2026-11-10.md` Lote.1 e M6.2: lote aprovado; M6-D1 com o planejador.
- `gpu-contract-inventory.md` 7.5.41: B8/B9/B10 fechados no desenho; B11 independente; próximos ids 7.5-B12 e 7.5-D14.
## 3. Aguardando validação
nenhum (lote Windows em `handoff-planner.md` 3).
## 4. Passagens em aberto
- Para planejador: D13 (7.5.41); B7 em 7.5.37, B8/B9/B10 em 7.5.40; B11 ordenado em 7.5.40.
- Para usuário/planejador: medidas dos passos 1 e 2 de 7.5-D2 conforme 7.5.33/34, depois de fechar os bloqueios do passo 2.
- Para planejador: 7.9-B6, crítico preexistente independente · `8dc7044` · espera: ordenação pela prioridade vigente de AGENTS 1; fonte 7.9.33.
- Para usuário: 7.9 alcance escrito aprovado · `559a45b` · espera: rodada; parecer em `gpu-contract-inventory.md` 7.9.33.
- Para usuário: 7.5 aprovado · `12089f7` · espera: rodada de `handoff-planner.md` 3; parecer em 7.5.25.
- Para planejador: M5-D1 e Perf-D1/D2 (lote M5.2/Perf.1), M6-D1, O5-D7 e 7.9-D5/D7 · espera: decisões e medidas nas fontes.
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
