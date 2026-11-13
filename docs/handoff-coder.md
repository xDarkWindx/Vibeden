# Handoff: codador

Atualizado: 2026-11-13 · `dev` no commit deste handoff (último código: `1026d31`) · `main` em `8c35f3f` (marco do T1)

## 1. Agora

- Em curso: nenhum. Entregue o lote S15.59, itens 1 a 6, e o delta de S15-B8: relato `native-shader-gaps.md` S15.61.
- Próximo passo: S16.1 (ferramenta `native-lowering-diff` com o Fritchii e o modo por instrução), fase 1 de S16.2.1 · quem: codador · pronto quando: a tabela de S16.4 sai do zip inteiro.
- Depois, em ordem: o que o planejador decidir sobre o `SHF` no `switch` (S15.61, "Ordem"), o patch do item 3 e os `0x499`/`0x2bf`; S16 P1a.
- Bloqueio: nenhum.

## 2. Leia antes de agir

- `native-shader-gaps.md` S16.1 e S16.2.1; `perf-ledger.md` 0 se tocar caminho por draw; `handoff-template.md` 4.2.

## 3. Aguardando validação

nenhum (lugar único: `windows-pending.md`; o que esta entrega pede ao Windows está no fim de S15.61).

## 4. Passagens em aberto

- Para o revisor: `030b118..1026d31`, relato S15.61 · espera: revisão do diff (ordem do `SHF`, `ClobbersOperand`, origem do formato 0, `LogBudget`) e do delta S15-B8.
- Para o revisor e o planejador: desenho curto do item 3 (S15.61; patch `history/s15-61-imad-shl.patch`) · espera: parecer e decisão.
- Para o planejador: S15-D34 medido (54 de 89 `.env` sem as leituras da tradução, S15.61) · espera: decisão.

## 5. Decisões vigentes

- `msvc-check` com saída 3 (clang falhou) não é "0 achados" (`tools/msvc-check/README.md`).

## 6. Aberto

`docs/backlog.md`.

## 7. Retirado

nenhum.

## 8. Armadilhas desta tarefa

- Caso dos dumps: `NATIVE_IR_TEST=native_shader_captured.cpp ir_suite.sh`. Armadilhas antigas: `history/coder-handoff-2026-11-12.md`.
- O `tempo` remoto guarda um braço de A/B de outra sessão: não sobrescreva; código provisório vai como patch em `docs/history/`.
