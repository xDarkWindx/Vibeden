# Handoff: revisor

Atualizado: 2026-11-09 · `dev` em `46d57e9` · `main` em `8c35f3f` (marco do T1)

## 1. Agora

- Em curso: nenhum.
- Próximo passo: esperar o pedido do planejador (`handoff-template.md` 4.3) · quem: revisor · pronto quando: parecer no modelo 4.4.
- Depois, em ordem: no próximo lote, `2a836bf` e as duas reorganizações de docs de 2026-11-09.
- Bloqueio: nenhum.

## 2. Leia antes de agir

- O quadro do topo do doc do item: diz onde estão o fechamento, o relato e os pareceres anteriores.
- `history/validation-log.md`: o que já rodou, para não repetir.
- `handoff-template.md` 4.4: forma do parecer.
- Pareceres sem doc de item: lote mecânico `b7453ec`/`eb1ebc0`/`964c661` no fim de `history/reviewer-2026-11.md`; MSVC-B1 em
  `tools/msvc-check/README.md`.

## 3. Aguardando validação

nenhum (o lote Windows está em `handoff-planner.md` 3).

## 4. Passagens em aberto

nenhum.

## 5. Decisões vigentes

| Decisão | O que a derrubaria | Fonte |
| --- | --- | --- |
| A sonda `tools/native-s7-probe` não vale como evidência até conferir destino, valor por saída e cardinalidade | reparo com mutações de permutar, omitir e duplicar store | `ocarina-plan.md` O0.13.11 |
| Mutação que derruba por SIGSEGV não conta como kill | — | `game-notes.md` C1.4 |
| Dono do `Composite` continua aberto: não inferir sincronização a partir de uma submissão | desenho do dono | `gpu-contract-inventory.md` 7.8 |
| Não reabrir item encerrado por associação a um lote novo | gatilhos do `AGENTS.md` 2 | `AGENTS.md` 2 |

## 6. Aberto

| Item | Prioridade | Fonte |
| --- | --- | --- |
| `tests.exe "[k1-kernel]"` nunca rodou; o aceite do O1.5 é só do conserto da compilação | lote Windows | `ocarina-plan.md` O1.7 |
| 7.5: medir também a preparação por draw sem oclusão e o efeito global da espera forçada | A/B | `gpu-contract-inventory.md` 7.5.18 |
| S10-D (largura de offsets do gather, anchor) e S11-D (`Workgroup`): com o planejador | — | `handoff-planner.md` 6 |

## 7. Retirado

nenhum.

## 8. Armadilhas desta tarefa

- Seções antigas de um item podem estar em `docs/history/*-record.md`, com o mesmo rótulo; o topo do doc diz quais.
