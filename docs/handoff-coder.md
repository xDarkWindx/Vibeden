# Handoff do codador

Estado atual e ponteiros. O histórico está em `docs/history/coder-2026-11.md` (o handoff completo até `dfd0c53`, com todas
as entregas anteriores, está na última seção dele), `docs/history/coder-t1-t3.md`, `docs/history/coder-*-mutants.md` e
`docs/history/coder-*-validation.md`. Consulte só quando o prompt pedir.

## 0. Cabeçalho

- Papel: codador. Escrito em 2026-11-09 sobre `dfd0c53`, no enxugamento dos handoffs feito pelo planejador (`AGENTS.md` 10);
  nenhum relato mudou. Branch `dev`; `tempo` intocado.

## 1. Estado

- **Entrega mais recente: O1.5** (`b30b187` sobre `a536b23`): `address_arbiter_kernel.cpp` compila (escrita por `CommitRegion` + `GetUnchecked`), msvc-check 0 achados; relato **O1.6** em `ocarina-plan.md`. Mutação do K1 por execução impossível na nuvem (caso `[.]` com `Core::System`): fica para o `tests.exe` do Windows. Nada em curso.

- **Entrega atual: S12 (LDC.IS, CSMTEST, TEX.B 2D com referência)**, `7b5c176`, `d8af647`, `2711c32` sobre `e6c8e05`; relato **S12.1** em
  `native-shader-gaps.md`. Mutações 6/6, `ir_suite.sh` caso a caso sem troca de estado, `msvc-check` limpo. **Concessão declarada:** CSMTEST com
  destino vivo vale falso (hipótese, uma condição). Falta o parecer e o Windows. Fora: barreira `0x942` e ISBERD.

- **Última entrega:** S10-B1 `91e8ebc`, S11 `0456721`, S10-B2 `1f9c7fe`, S10-B3 `c626385` (relatos `native-shader-gaps.md`
  S10.5 e S11.1). **Aprovada** no parecer `59de435` (S10.6, S11.2), sem [B]. Falta o Windows (fim do S11.1).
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
