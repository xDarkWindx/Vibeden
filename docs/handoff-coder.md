# Handoff do codador

Estado atual e ponteiros. O histórico (desenhos das entregas, notas de revisão) está em `docs/history/coder-2026-11.md`,
do T1 ao T3 em `docs/history/coder-t1-t3.md` e as mutações por item em `docs/history/coder-*-mutants.md`; consulte só quando o prompt pedir.

## 0. Cabeçalho

- Papel: codador. Escrito em 2026-11-07 sobre o `dev` de `xDarkWindx/Vibeden`.

## 1. Estado

- **Última entrega: L4 onda 1 implementada**, sobre `e4b5fd4`, conforme `l4-policy-design.md` 5.14. Resultado,
  contagens e limites em **5.15**; casos que derrubam cada mutação em `docs/history/coder-l4-mutants.md`.
  - Commits no `dev`, depois do rebase do planejador sobre `12c3db1` (os hashes originais do branch `work` estão na
    tabela de 5.15): `16e9b16` (máquina, folha, registro, testes, harness), `906fdcd` (grão), `fe42285` (junção, D1,
    D2), `2a3d17b` (anúncio e `.info`), `5a457cc` (perfis, docs, resultado).
  - Verificado: 38 casos / 304 asserções em cada uma das seis execuções puras; 15 processos de ambiente real; captura
    D2 em processo próprio; 35 mutações; list-diag 135/132/3 em cada execução.
  - **Revisão do diff (5.16): produção aceita por leitura; entrega bloqueada por R1/R2 no harness.** É a próxima
    tarefa do codador quando o planejador mandar o prompt: guarda fatal no teste D1 antes de indexar; o executor de
    mutações recusa sinal, exceção inesperada, seleção vazia e falha de ferramenta. Não remover o caso nem as
    mutações; não mudar produção. Depois, repetir harness e as 35 mutações.
  - **Contrato vigente:** D1 rejeita qualquer alias de merge diferente de `0`/`1`, inclusive vazio; D2 congela as
    duas políticas no primeiro acesso a qualquer uma. Custo no jogo ainda não medido.
  - **Pendente no Windows (usuário):** MSVC de `core/core.cpp`, `video_core/gpu.cpp`, `back_thread_stats.cpp` com os
    headers novos; alvo `tests` (`[policy-pure]`); perfis de 5.10; A/B FE.
- **Antes dela:** T4.3 implementado e validado; plano do T4 11.6/11.7 e
  `docs/history/coder-t43-mutants.md`. Nada desse marco foi alterado nesta entrega.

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
- O clone pode vir raso: `git fetch --unshallow origin dev` antes de procurar um SHA.
- Um `[!shouldfail]` documenta um defeito conhecido: não o apague. O harness de uploads não tem nenhum desde o T4.3. `mutants.sh` roda cada caso sozinho (vírgula no nome precisa de `\\,` no Catch2); o `echo` do dash expande `\n`, use `printf`.
- Teste de um grão específico fixa o grão; os demais usam `TestGrain()`.
