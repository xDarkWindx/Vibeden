# Handoff: codador

Atualizado: 2026-11-09 · `dev` em `46d57e9` (último código: `2a836bf`) · `main` em `8c35f3f` (marco do T1)

## 1. Agora

- Em curso: experimento descartável O0.18.1 (relato `ocarina-plan.md` O0.18.2): braços P `aa6cfdb` e G `a61beda` **só no clone local, NÃO no `origin/tempo`** (o remoto tem outro braço A/B, `ccbfeed`; não o sobrescrevi). Não é entrega.
- Próximo passo: esperar o prompt do planejador (`handoff-template.md` 4.1) · quem: codador · pronto quando: entrega no modelo 4.2.
- Depois, em ordem: nenhum.
- Bloqueio: decisão do usuário sobre onde publicar os braços (outro nome de branch ou liberar o `tempo`).

## 2. Leia antes de agir

- A seção que o prompt citar, e só ela.
- `handoff-template.md` 4.2: forma da entrega (relato junto das seções do item, linha do quadro, linha do `validation-log.md`).

## 3. Aguardando validação

nenhum (o lote Windows está em `handoff-planner.md` 3).

## 4. Passagens em aberto

- Para o revisor: `2a836bf` (o `mime` volta a ser `std::span<const u8>`; erro C2679 que só o MSVC deu) · espera: parecer no
  próximo lote mecânico.

## 5. Decisões vigentes

| Decisão | O que a derrubaria | Fonte |
| --- | --- | --- |
| `CSMTEST` com destino vivo vale falso (concessão declarada, hipótese) | evidência da ISA | `native-shader-gaps.md` S12.4, S12.5 |
| `msvc-check` com saída 3 (clang falhou) não é "0 achados" | — | `tools/msvc-check/README.md` |

## 6. Aberto

nenhum (a fila é do planejador).

## 7. Retirado

nenhum.

## 8. Armadilhas desta tarefa

- Harness: rode como `sh tools/.../run.sh` (param na primeira falha); apague o binário de uma build que falhou antes de rodar
  de novo, senão o resultado é falso.
- `mutants.sh` roda cada caso sozinho: vírgula no nome precisa de `\\,` no Catch2; no dash use `printf`, o `echo` expande `\n`.
- Mutação que não compilou não conta: refaça. Teste de um grão específico fixa o grão; os demais usam `TestGrain()`.
- Tradutor nativo: `native_shader.cpp` inteiro no `ir_suite.sh` tem seis SIGSEGV e seis casos ocultos sem fixture,
  preexistentes (`native-shader-gaps.md` S10.5); compare caso a caso contra a base. Aceitar um programa não prova a imagem.
- Testes do Dynarmic na nuvem pedem CMake próprio, com xbyak e fmt 10 baixados à parte (`game-notes.md` C1.3).
- Log emitido antes de `Log::Initialize` se perde (o `System` é construído antes, nos dois frontends).
- Com outro codador em paralelo: `git pull --rebase origin dev` antes do push.
