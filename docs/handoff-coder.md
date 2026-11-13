# Handoff: codador

Atualizado: 2026-11-13 · `dev` no commit deste handoff (último código: `6f846c6`) · `main` em `8c35f3f` (marco do T1)

## 1. Agora

- Em curso: cunhas do mesh. `SHR` corrigido (`f3023d0`, S15.68), cunhas continuam; bissecção em S15.71 (`a95602c` destrava os meshes `bcee6794` e `7acc35b0`, código igual ao da referência); janela de storage retirada como causa (chaves em `0`, cunhas continuam); revisão em S15.71 (diferença de `OpUndef` contra zero no task); próximo: Fritchii com `EDEN_NX2_UNDEF_ZERO=0`.
- Próximo passo: S16.1 (ferramenta `native-lowering-diff` com o Fritchii e o modo por instrução), fase 1 de S16.2.1 · quem: codador · pronto quando: a tabela de S16.4 sai do zip inteiro.
- Depois, em ordem: `0x292`, `0x202` e `0x887`, se o planejador mandar (S15.65); S16 P1a.
- Bloqueio: nenhum.

## 2. Leia antes de agir

- `native-shader-gaps.md` S16.1 e S16.2.1; `perf-ledger.md` 0 se tocar caminho por draw; `handoff-template.md` 4.2.

## 3. Aguardando validação

nenhum (lugar único: `windows-pending.md`; o que esta entrega pede ao Windows está no fim de S15.65).

## 4. Passagens em aberto

- Para o revisor: `fc713ed`, `1b8f10a`, `98438f9`, `e0e5184`, `746db98`, relato S15.65 · espera: revisão do diff.
- Para o planejador: os cinco programas que ainda param em `0x292`, `0x202` e `0x887` (S15.65) · espera: decisão.

## 5. Decisões vigentes

- `msvc-check` com saída 3 (clang falhou) não é "0 achados" (`tools/msvc-check/README.md`).

## 6. Aberto

`docs/backlog.md`.

## 7. Retirado

nenhum.

## 8. Armadilhas desta tarefa

- Caso dos dumps: `NATIVE_IR_TEST=native_shader_captured.cpp ir_suite.sh`. Armadilhas antigas: `history/coder-handoff-2026-11-12.md`.
- O `tempo` remoto guarda um braço de A/B de outra sessão: não sobrescreva; código provisório vai como patch em `docs/history/`.
