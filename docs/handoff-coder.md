# Handoff: codador

Atualizado: 2026-11-15 · branch `coder-cl-cpu-retire` no commit deste handoff

## 1. Agora

- Em curso: nenhum. Delta 15.40 das command lists (ramo sem buffer do `OnCPUWrite` retira) entregue no acréscimo a
  `gpu-produced-data-plan.md` 15.39, branch `coder-cl-unregistered`.
- Próximo passo: nenhum.

## 2. Leia antes de agir

- `inbox/coder.md` e as seções que ele cita.
- `code-index.md` e `findings.md`, antes de criar ou pesquisar algo.

## 3. Aguardando validação

`windows-pending.md`.

## 4. Passagens em aberto

Entregas já feitas e ainda sem revisão do diff: `plan.md` 1 (item 2) e 3; DP0 simulação (`draw-path-plan.md` 7.2); ajuste das command lists GPU (`gpu-produced-data-plan.md` 15.39, `f2250d1..3f9f82b` e o delta `ed352d6`).

## 5. Armadilhas desta tarefa

O `mutants.py` do gpu-written-lists-harness sem argumentos para no grupo pages (`memo-clear-keeps`, erro já na base): passe os nomes dos outros grupos. As entregas anteriores, com branch e faixa de commits: `history/handoff-coder-record.md`.
