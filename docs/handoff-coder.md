# Handoff do codador

Estado atual e ponteiros. O histórico está em `docs/history/coder-2026-11.md` (o handoff completo até `dfd0c53`, com todas
as entregas anteriores, está na última seção dele), `docs/history/coder-t1-t3.md`, `docs/history/coder-*-mutants.md` e
`docs/history/coder-*-validation.md`. Consulte só quando o prompt pedir.

## 0. Cabeçalho

- Papel: codador. Atualizado em 2026-11-09 sobre `3599d2e`, na entrega de segmentos do 7.5.
  Branch `dev`; `tempo` intocado. Relatos anteriores preservados.

## 1. Estado

- **Entregue para parecer: C1 (LSE SMAX/SMIN/UMAX/UMIN no Dynarmic)** (`0ab4ef4` sobre `1d04588`, relato `game-notes.md` C1.3). Testes do Dynarmic rodaram na nuvem com CMake próprio (xbyak e fmt 10 em `/tmp`). Falta o Windows (StarFox).

- **Entregue para parecer: V1 (nome do codec no `Configure`)** + delta V1-B1 (`bfcb7f4`, relato `game-notes.md` V1.3) (`462d058` sobre `aa62109`, relato `game-notes.md` V1.1). Falta o Windows (o log da recusa diz o nome real).

- **Entregue para parecer: 7.5, mecanismo restante integrado** (`8728875`, `03e78fa`, `f4f46c9`, `3599d2e`; base inicial `e4195b1`, rebase sobre `a99d42c`). Relato e toda a validação em `gpu-contract-inventory.md` **7.5.17**. Inclui os dois consertos de fencing encontrados na verificação. A pergunta de corte em etapas de 7.5.16 não bloqueia mais: produção integrada, objetos Vulkan reais e shader executado na nuvem. **Faltam revisão e Windows/jogo/A-B**, roteiro no fim de 7.5.17. Nenhuma entrega no `main`.

- **Entregas à espera de parecer:** S12-B1 (`de9a4b4`, relato `native-shader-gaps.md` S12.4) e MSVC-B1 (`f2a081b`, `tools/msvc-check/README.md`
  "MSVC-B1 closure"), ambos sobre `5a1511c`; O1.5 (`b30b187`, relato `ocarina-plan.md` O1.6: teste do K1 compila, mutação por execução só no Windows).
  **Concessão declarada:** CSMTEST com destino vivo vale falso (hipótese). `msvc-check` agora sai com 3 se o clang falhar (não é "0 achados").

- **Última entrega aprovada:** S10-B1 `91e8ebc`, S11 `0456721`, S10-B2 `1f9c7fe`, S10-B3 `c626385` (relatos `native-shader-gaps.md`
  S10.5 e S11.1; parecer `59de435`). Falta o Windows (fim do S11.1).
- **Nada em curso.** O próximo pedido vem do planejador.
- **Outras entregas aprovadas que esperam o Windows:** S10.1 a S10.3, 7.9.3 e 7.9.6, G1.1 (`bc26ca3`), O1g (O1g.1), K1, A3/A4,
  O1c, S3/S4/S5, S9 famílias 1–3. Sem parecer: S6 (`bffb524`, S6.1). O O1h (`94c92ed`, `96185b7`) vai ser removido
  (`handoff-planner.md` 6).
- **Fatos que valem para a próxima entrega no tradutor:** `native_shader.cpp` inteiro no `ir_suite.sh` tem seis SIGSEGV
  (casos que alcançam código não ligado) e seis casos ocultos sem fixture, preexistentes (S10.5); compare caso a caso contra a
  base. O corpus de 85 programas está em 79 aceitos (referência 68); aceitar não prova imagem.

## 2. Como trabalhar

- `AGENTS.md` 2 define a classe da mudança e o fluxo. Comece com `git fetch origin dev`, traga o commit do prompt e faça
  push no `dev`.
- Faça só o que o prompt pede e pare no fim, com os hashes.
- Quando o prompt pedir só o desenho, não escreva código. Item que pede desenho só começa depois do desenho revisado.
- Commits pequenos e independentes, um por assunto.

## 3. O que a entrega traz

- Os hashes.
- Os harnesses que cobrem a mudança (`AGENTS.md` 6), com a contagem de casos de cada execução.
- Cada mutação feita: o caso que a derrubou, ou que nenhum derrubou. Mutação que não compilou não conta; refaça.
- O que não compilou na nuvem, por arquivo.
- O que só o build do usuário confirma.
- Os números ficam no relato do doc do item (o detalhe por caso, se for grande, em `docs/history/coder-*-validation.md`);
  a linha do `validation-log.md` e este handoff só apontam para ele.

## 4. Armadilhas

- Rode os harnesses como `sh tools/.../run.sh`; desde `d2026cf` eles param na primeira falha.
- Um harness que reaproveita o binário de uma build que falhou dá resultado falso: apague o binário antes.
- Mensagens de log emitidas antes de `Log::Initialize` se perdem (o `System` é construído antes, nos dois frontends).
- O clone pode vir raso: `git fetch --unshallow origin dev` antes de procurar um SHA.
- Um `[!shouldfail]` documenta um defeito conhecido: não o apague. O harness de uploads não tem nenhum desde o T4.3.
  `mutants.sh` roda cada caso sozinho (vírgula no nome precisa de `\\,` no Catch2); o `echo` do dash expande `\n`, use `printf`.
- Teste de um grão específico fixa o grão; os demais usam `TestGrain()`.
- Trabalho em paralelo com outro codador: `git pull --rebase origin dev` antes do push.
