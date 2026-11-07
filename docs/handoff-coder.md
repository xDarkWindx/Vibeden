# Handoff do codador

Estado atual e ponteiros. O histórico (desenhos das entregas, notas de revisão) está em `docs/history/coder-2026-11.md`
e, do T1 ao T3, em `docs/history/coder-t1-t3.md`; consulte só quando o prompt pedir.

## 0. Cabeçalho

- Papel: codador. Escrito em 2026-11-07 sobre o `dev` de `xDarkWindx/Vibeden`.

## 1. Estado

- **Última entrega: desenho da L4 mínima** (classe contrato, **sem código**), `docs/l4-policy-design.md` **5**, sobre `a032fba`: onda 1 = `held_write_grain` e `held_write_merge`; registro puro em `common/policy.h`,
  precedência padrão < apelido < `EDEN_POLICY`, todo-ou-nada por entrada, único desvio D1 (apelido estrito da junção), linhas `[Policy]` no `GPU::Start`, testes e mutações, validação no Windows e destino de cada chave.
  **Próximo passo:** revisão do desenho (perguntas em 5.12); não implementar sem o prompt.
- **Antes dela: T4.3** implementado e validado (11.6 do plano; `docs/history/coder-t43-mutants.md`); detalhes no plano, não aqui.
- **Anterior:** o fluxo do `blkcmp` extraído (`44c85cc`, `b3e24a1`) e a confiabilidade do diagnóstico (`3eee4d4`, `6bd0165`, `a771d25`, `dfa119b`, `733ee48`); falta o build do usuário.
- **T4.2:** produção aceita (10.7); o harness cobre R1–R3 (10.8). Os cinco `[!shouldfail]` do T4.2 foram retirados no M1: o defeito agora é provado pelas mutações `mark-nothing` e `remove-upload-begin-barrier`.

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
- Um `[!shouldfail]` documenta um defeito conhecido: não o apague. O harness de uploads não tem nenhum desde o T4.3. `mutants.sh` roda cada caso sozinho (vírgula no nome precisa de `\\,` no Catch2); o `echo` do dash expande `\n`, use `printf`.
- Teste de um grão específico fixa o grão; os demais usam `TestGrain()`.
