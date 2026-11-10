# Handoff: revisor
Atualizado: 2026-11-10 · `dev` no commit do parecer 7.9.29, sobre `5ac98fa` · `main` em `8c35f3f` (marco do T1)

## 1. Agora
- Em curso: alcance escrito provado do 7.9 · com codador · volta: relato do desenho 7.9.26 para revisão do diff; janelas e M6 aprovados em 7.9.29.
- Próximo passo: revisar o diff do alcance escrito provado quando entregue e pedido · quem: revisor · pronto quando: parecer contra 7.9.26 commitado.
- Depois, em ordem: `2a836bf` e as reorganizações de 2026-11-09; segunda passada da auditoria, se pedida.
- Bloqueio: nenhum [B] aberto das janelas; 7.9-B4 fechado em 7.9.29, B5 atendido no desenho 7.9.26; `main` espera a validação e a revisão de código novo.

## 2. Leia antes de agir
- `gpu-contract-inventory.md` 7.5.25: delta de 7.5-B2 e 7.5-B3 aprovado, três desvios aceitos; próximos ids 7.5-B4 e 7.5-D7.
- `gpu-contract-inventory.md` 7.9.26 e 7.9.29: desenho do alcance escrito e parecer que fecha 7.9-B4, com o resíduo de cobertura aceito por leitura.
- `history/mechanical-lot-2026-11-10.md` Lote.1 e M6.2: lote aprovado, M1-D1 atendida, M6 aguarda só log do Windows; O5-D8/D9 cumpridas pelo M7.
- `history/audit-2026-11-10.md`: alcance da auditoria e pontos para o planejador.

## 3. Aguardando validação
nenhum (lote Windows em `handoff-planner.md` 3).
## 4. Passagens em aberto
- Para usuário: 7.5 aprovado · `12089f7` · espera: rodada de `handoff-planner.md` 3; parecer em `gpu-contract-inventory.md` 7.5.25.
- Para codador: alcance escrito provado, desenho 7.9.26 · espera: relato para revisão do diff. Próximos ids 7.9-B6 e 7.9-D18.
- Para planejador: M6-D1 (mutação de troca e relato), 7.9.29; O5-D7 (migrar limitadores quando houver helper), O0.19.5 · espera: pedidos, sem nova revisão das deixas.
- Para planejador: 7.9-D5 e 7.9-D7; 7.5-D2 e dois submits por fence real · espera: decisões e medidas; fontes em `gpu-contract-inventory.md` 7.5.22 a 7.5.25 e 7.9.13.
## 5. Decisões vigentes
| Decisão | O que a derrubaria | Fonte |
| --- | --- | --- |
| Centro no lugar do centroid em builtin é concessão aceita ([D]) | borda diferente em alvo multisample; uso da posição fora do cancelamento de perspectiva | `ocarina-plan.md` O0.19.1 |
| Sonda native-s7-probe não vale como evidência | reparo com mutações de permutar, omitir e duplicar store | `ocarina-plan.md` O0.13.11 |
| Janelas do 7.9: exceção de 4.1; B4 fechado com método real extraído e chamadores conferidos por leitura | delta que altere a ligação fora do método testado | `gpu-contract-inventory.md` 7.9.22 e 7.9.29 |
| Não inferir dono do Composite por uma submissão | desenho do dono | `gpu-contract-inventory.md` 7.8 |
| Harness com substituto precisa executar as regras de produção e derrubar mutações delas | — | `gpu-contract-inventory.md` 7.5.22 e 7.5.25 |
## 6. Aberto
K1-kernel nunca rodou (`ocarina-plan.md` O1.7); S10-D e S11-D com o planejador; áreas não auditadas (`history/audit-2026-11-10.md` 2).
## 7. Retirado
| Conclusão | Por que caiu |
| --- | --- |
| 7.9-D6, item 1, só para o braço base | `written` caiu lá; escrita a 8 MiB volta a ser candidata (7.9.14 e 7.9.15) |
| Ausência de ciclo e diff sugerido em 7.5.18/19 | cauda selada no commit viajava em stub; o delta tira o selo (7.5.22 e 7.5.25) |
## 8. Armadilhas desta tarefa
- Seções antigas podem estar em `history/*-record.md`; confira o ponteiro do doc.
- Não repetir as rodadas de `70fb303..12089f7`: contagens e limites em `gpu-contract-inventory.md` 7.5.24 e no registro.
