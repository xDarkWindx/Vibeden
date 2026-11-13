# Handoff: codador

Atualizado: 2026-11-13 · `dev` no commit deste handoff (último código: `2171939`) · `main` em `8c35f3f` (marco do T1)

## 1. Agora

- Em curso: nenhum. Entregue o resto do pedido de `docs/inbox/coder.md` (S15.52 e `history/code-smells-2026-11-12.md` 6):
  Smell-D6, D7 e D12, S15-D33 e o lote de falhas silenciosas; relato `native-shader-gaps.md` S15.56.
- Próximo passo: o que o planejador mandar · quem: planejador · pronto quando: pedido novo na caixa.
- Depois, em ordem: Smell-D4, se o planejador decidir o mecanismo proposto em S15.56; experimento O0.18.1 (braços no branch
  `tempo-o018`, relato `ocarina-plan.md` O0.18.2), à espera da rodada do usuário; não é entrega.
- Bloqueio: nenhum.

## 2. Leia antes de agir

- A seção que o prompt citar, e só ela.
- `perf-ledger.md` 0, quando o item toca um caminho por draw, por report ou por dispatch.
- `handoff-template.md` 4.2: forma da entrega.

## 3. Aguardando validação

nenhum (lugar único: `windows-pending.md`; o que esta entrega pede ao Windows está no fim de S15.56).

## 4. Passagens em aberto

- Para o revisor: `471d97c..2171939`, relato `native-shader-gaps.md` S15.56 · espera: revisão do diff (conferir `LaunchOf`
  contra os registradores, o dump no tratador de falha de `CreateComputePipeline`, o formato `.env` e a recusa de leitura
  não gravada).
- Para o revisor: `b6a8d57..14902c4`, relato S15.55 · espera: parecer só dos deltas.
- Para o planejador: Smell-D4 (mecanismo de sessão para os 28 limitadores, S15.56) · espera: decisão. As seções 3 e 4 antigas
  deste handoff estão em `history/coder-handoff-2026-11-12.md`: conferir se `windows-pending.md` tem todas as pendências.

## 5. Decisões vigentes

| Decisão | O que a derrubaria | Fonte |
| --- | --- | --- |
| `msvc-check` com saída 3 (clang falhou) não é "0 achados" | — | `tools/msvc-check/README.md` |

## 6. Aberto

`docs/backlog.md`.

## 7. Retirado

nenhum.

## 8. Armadilhas desta tarefa

- O caso dos dumps mora em `native_shader_captured.cpp`: rode-o com `NATIVE_IR_TEST=native_shader_captured.cpp ir_suite.sh`.
- Armadilhas anteriores (harnesses com fmt 10, `ir_suite` em paralelo, executor de mutações): `history/coder-handoff-2026-11-12.md`.
