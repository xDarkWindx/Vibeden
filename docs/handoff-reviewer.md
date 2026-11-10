# Handoff: revisor
Atualizado: 2026-11-09 · `dev` revisto em `3b1f8ea` · `main` em `8c35f3f` (marco do T1)

## 1. Agora

- Em curso: 7.9.9 · com planejador · volta: delta de 7.9-B3; parecer em `gpu-contract-inventory.md` 7.9.10.
- Próximo passo: resolver o critério das mutações equivalentes · quem: planejador · pronto quando: fechamento responde a B3.
- Depois, em ordem: revisão do diff E1 após fechamento; `2a836bf` e duas reorganizações de docs de 2026-11-09 (fora desta peça).
- Bloqueio: 7.9-B3, com o planejador.

## 2. Leia antes de agir

- `gpu-contract-inventory.md` 7.9.9–7.9.10: rascunho e parecer; D3/D4 vão ao fechamento.
- `history/validation-log.md`: execuções anteriores e sonda nova; não repetir os protótipos sobre `9344ef9`.
- `handoff-template.md` 4.4: forma do parecer.

## 3. Aguardando validação
Nenhuma entrega nova de código nesta revisão; lote Windows em `handoff-planner.md` 3.

## 4. Passagens em aberto
- Para planejador: 7.9.9 · `3b1f8ea` · espera: resposta a 7.9-B3 e fechamento.

## 5. Decisões vigentes

| Decisão | O que a derrubaria | Fonte |
| --- | --- | --- |
| Sonda native-s7-probe não vale como evidência | reparo com mutações de permutar, omitir e duplicar store | `ocarina-plan.md` O0.13.11 |
| SIGSEGV não conta como kill; não reabrir item fechado por associação a lote | gatilhos do AGENTS 2 | `game-notes.md` C1.4; `AGENTS.md` 2 |
| Não inferir dono do Composite por uma submissão | desenho do dono | `gpu-contract-inventory.md` 7.8 |

## 6. Aberto

K1-kernel nunca rodou (`ocarina-plan.md` O1.7); A/B 7.5 (`gpu-contract-inventory.md` 7.5.18);
S10-D e S11-D com o planejador (`handoff-planner.md` 6). Pendências anteriores preservadas, fora desta revisão.

## 7. Retirado
Nenhum.

## 8. Armadilhas desta tarefa
Seções antigas podem estar em `history/*-record.md`; confira o ponteiro do doc.
