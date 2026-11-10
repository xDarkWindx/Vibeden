# Handoff: revisor
Atualizado: 2026-11-10 · `dev` no commit do parecer 7.9.21, sobre `a7dc763` · `main` em `8c35f3f` (marco do T1)

## 1. Agora
- Em curso: 7.9 · com planejador · volta: delta de 7.9-B4 (teste da costura janela → marcar/sincronizar), parecer 7.9.21.
- Próximo passo: pedido ao codador para 7.9-B4 · quem: planejador · pronto quando: o delta chega ao revisor com casos e mutações do que 7.9-B4 pede. 7.5 aprovado, com o usuário (7.5.25).
- Depois, em ordem: `2a836bf` e as duas reorganizações de docs de 2026-11-09; segunda passada da auditoria, se pedida.
- Bloqueio: 7.9-B4 bloqueia o `main` (não a rodada do Windows); nenhum [B] do 7.5 aberto.

## 2. Leia antes de agir
- `gpu-contract-inventory.md` 7.5.25: delta de 7.5-B2 e 7.5-B3 aprovado, três desvios aceitos; próximos ids 7.5-B4 e 7.5-D7.
- `gpu-contract-inventory.md` 7.9.21: parecer das janelas; o que fecha 7.9-B4; 7.9-D8 a D13 com o planejador; respostas às perguntas 1 a 4.
- `ocarina-plan.md` O0.19.4: O5 aprovado; O5-D7 a O5-D9 com o planejador.
- `history/audit-2026-11-10.md`: alcance da auditoria e pontos para o planejador.

## 3. Aguardando validação
nenhum (lote Windows em `handoff-planner.md` 3).
## 4. Passagens em aberto
- Para usuário: 7.5 aprovado · `12089f7` · espera: rodada de `handoff-planner.md` 3; parecer em `gpu-contract-inventory.md` 7.5.25.
- Para planejador: 7.9-B4 · `9f770a6` · espera: pedido ao codador; volta ao revisor como delta. 7.9-D8 a D13 e o achado de fora do diff (`BindComputeStorageBuffer` com cbuf desabilitado) não voltam.
- Para planejador: O5-D7 a O5-D9 · `09ad43f` · espera: decisão no fechamento, sem volta ao revisor.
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
