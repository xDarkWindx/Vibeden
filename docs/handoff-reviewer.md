# Handoff: revisor
Atualizado: 2026-11-10 · `dev` no commit do parecer Lote.1, sobre `314a7d3` · `main` em `8c35f3f` (marco do T1)

## 1. Agora
- Em curso: 7.9-B4 · com codador · volta: complemento 7.9.28 e pedido de revisão do delta; lote M1–M4/M7 aprovado em `history/mechanical-lot-2026-11-10.md` Lote.1.
- Próximo passo: revisar o delta de 7.9-B4 quando completo e pedido · quem: revisor · pronto quando: relato 7.9.28 no dev e parecer do delta commitado.
- Depois, em ordem: diff do alcance escrito provado (desenho 7.9.26); `2a836bf` e as reorganizações de 2026-11-09; segunda passada da auditoria, se pedida.
- Bloqueio: 7.9-B4 impede o `main`, não a rodada do Windows; 7.9-B5 atendido no desenho 7.9.26, conferido em Lote.1; 7.5 sem [B] aberto.

## 2. Leia antes de agir
- `gpu-contract-inventory.md` 7.5.25: delta de 7.5-B2 e 7.5-B3 aprovado, três desvios aceitos; próximos ids 7.5-B4 e 7.5-D7.
- `gpu-contract-inventory.md` 7.9.26 e 7.9.27: desenho fechado do alcance escrito e complemento de 7.9-B4; o parecer original do B4 está em 7.9.21.
- `history/mechanical-lot-2026-11-10.md` Lote.1: M1–M4/M7 aprovados; M1-D1 com o planejador; 7.9-B5 atendido no desenho; O5-D8/D9 cumpridas pelo M7.
- `history/audit-2026-11-10.md`: alcance da auditoria e pontos para o planejador.

## 3. Aguardando validação
nenhum (lote Windows em `handoff-planner.md` 3).
## 4. Passagens em aberto
- Para usuário: 7.5 aprovado · `12089f7` · espera: rodada de `handoff-planner.md` 3; parecer em `gpu-contract-inventory.md` 7.5.25.
- Para codador: 7.9-B4 · `314a7d3` · espera: relato do complemento 7.9.28; depois volta ao revisor como delta. Próximos ids 7.9-B6 e 7.9-D18.
- Para planejador: M1-D1 (retirar bytecode e corrigir o relato), Lote.1; O5-D7 (migrar limitadores quando houver helper), O0.19.5 · espera: pedidos, sem nova revisão das deixas.
- Para planejador: 7.9-D5 e 7.9-D7; 7.5-D2 e dois submits por fence real · espera: decisões e medidas; fontes em `gpu-contract-inventory.md` 7.5.22 a 7.5.25 e 7.9.13.
## 5. Decisões vigentes
| Decisão | O que a derrubaria | Fonte |
| --- | --- | --- |
| Centro no lugar do centroid em builtin é concessão aceita ([D]) | borda diferente em alvo multisample; uso da posição fora do cancelamento de perspectiva | `ocarina-plan.md` O0.19.1 |
| Sonda native-s7-probe não vale como evidência | reparo com mutações de permutar, omitir e duplicar store | `ocarina-plan.md` O0.13.11 |
| Janelas do 7.9: o choque com a regra 4 é [D] (decisão do usuário, `AGENTS.md` 4.1); a costura sem teste é [B] | teste que exerça `SynchronizeStorageBinding` e a marca dos dois `BindHost*` | `gpu-contract-inventory.md` 7.9.21 |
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
