# Handoff do codador

Estado atual e ponteiros. O histórico está em `docs/history/coder-2026-11.md` (o handoff completo até `dfd0c53`, com todas
as entregas anteriores, está na última seção dele), `docs/history/coder-t1-t3.md`, `docs/history/coder-*-mutants.md` e
`docs/history/coder-*-validation.md`. Consulte só quando o prompt pedir.

## 0. Cabeçalho

- Papel: codador. Atualizado em 2026-11-09 sobre `aa54ca0` (última entrega de código: `2a836bf`, correção de build do V1-B1).
  Branch `dev`; `tempo` intocado.

## 1. Estado

- **Nada em curso e nada à espera de parecer.** O próximo pedido vem do planejador.
- **Entregas aprovadas que esperam o Windows** (lista e roteiro em `handoff-planner.md` 3; relato de cada uma no quadro do topo
  do doc do item): 7.5 (`gpu-contract-inventory.md` 7.5.17), V1 e C1 (`game-notes.md` V1.3, C1.3), S3 a S12
  (`native-shader-gaps.md`), 7.9 (7.9.3, 7.9.6), G1.1, O1c, O1g, K1 e O1.5 (`ocarina-plan.md`), A3/A4
  (`gpu-produced-data-plan.md` 13).
- **Sem revisão ainda:** `2a836bf` (o `mime` volta a ser `std::span<const u8>`; erro C2679 que só o MSVC deu; V1.3).
- **Concessões declaradas que continuam valendo:** CSMTEST com destino vivo vale falso (hipótese, S12.4). O `msvc-check` sai
  com 3 se o clang falhar: isso não é "0 achados".
- **Fatos que valem para a próxima entrega no tradutor:** `native_shader.cpp` inteiro no `ir_suite.sh` tem seis SIGSEGV
  (casos que alcançam código não ligado) e seis casos ocultos sem fixture, preexistentes (S10.5); compare caso a caso contra a
  base. O corpus de 85 programas está em 79 aceitos (referência 68); aceitar não prova imagem.
- **Testes do Dynarmic na nuvem:** rodam com CMake próprio (xbyak e fmt 10 baixados à parte); receita em `game-notes.md` C1.3.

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
- O relato entra **junto das outras seções do mesmo item** e a linha do item no quadro do topo do doc é atualizada no mesmo
  commit (`AGENTS.md` 10).
- Os números ficam no relato do doc do item (o detalhe por caso, se for grande, em `docs/history/coder-*-validation.md`);
  a linha do `validation-log.md` e este handoff só apontam para ele.

## 4. Armadilhas

- Rode os harnesses como `sh tools/.../run.sh`; desde `d2026cf` eles param na primeira falha.
- Um harness que reaproveita o binário de uma build que falhou dá resultado falso: apague o binário antes.
- Mensagens de log emitidas antes de `Log::Initialize` se perdem (o `System` é construído antes, nos dois frontends).
- Um `[!shouldfail]` documenta um defeito conhecido: não o apague. O harness de uploads não tem nenhum desde o T4.3.
  `mutants.sh` roda cada caso sozinho (vírgula no nome precisa de `\\,` no Catch2); o `echo` do dash expande `\n`, use `printf`.
- Teste de um grão específico fixa o grão; os demais usam `TestGrain()`.
- Trabalho em paralelo com outro codador: `git pull --rebase origin dev` antes do push.
