# Handoff do codador

Estado atual e ponteiros. O histórico (desenhos das entregas, notas de revisão) está em `docs/history/coder-2026-11.md`
e, do T1 ao T3, em `docs/history/coder-t1-t3.md`; consulte só quando o prompt pedir.

## 0. Cabeçalho

- Papel: codador. Escrito em 2026-11-07 sobre o `dev` de `xDarkWindx/Vibeden`.

## 1. Estado

- **Última entrega:** confiabilidade do diagnóstico, `docs/list-diag-design.md` 12:
  - commits `3eee4d4`, `6bd0165`, `a771d25`, `dfa119b`, `733ee48`;
  - os três ajustes do revisor foram feitos pelo planejador: `5fa361d`, `60691bb`, `328f3f5`.
  Falta o build do usuário.
- **Pendente:** a extração do fluxo do `blkcmp` (`list_diag/blkcmp_flow.h`, 12.3, 12.4 passo 3, registrada em 12.5),
  como commit próprio.
- **Em curso:** nada. Espere o prompt.

## 2. Como trabalhar

- `AGENTS.md` 2 define a classe da mudança e o fluxo. Comece com `git fetch origin dev`, traga o commit do prompt e faça
  push no `dev`.
- Faça só o que o prompt pede e pare no fim, com os hashes.
- Quando o prompt pedir só o desenho, não escreva código.
- Commits pequenos e independentes, um por assunto.

## 3. O que a entrega traz

- Os hashes.
- Os harnesses que cobrem a mudança (`AGENTS.md` 6), com a contagem de casos de cada execução.
- Cada mutação feita: o caso que a derrubou, ou que nenhum derrubou. Mutação que não compilou não conta; refaça.
- O que não compilou na nuvem, por arquivo.
- O que só o build do usuário confirma.

## 4. Armadilhas

- Rode os harnesses como `sh tools/.../run.sh`; desde `d2026cf` eles param na primeira falha.
- Um harness que reaproveita o binário de uma build que falhou dá resultado falso: apague o binário antes.
- Mensagens de log emitidas antes de `Log::Initialize` se perdem (o `System` é construído antes, nos dois frontends).
- Os casos `[!shouldfail]` documentam defeitos conhecidos: não os apague.
- Teste de um grão específico fixa o grão; os demais usam `TestGrain()`.
