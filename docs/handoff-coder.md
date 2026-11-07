# Handoff do codador

Estado atual e ponteiros. O histórico (desenhos das entregas, notas de revisão) está em `docs/history/coder-2026-11.md`
e, do T1 ao T3, em `docs/history/coder-t1-t3.md`; consulte só quando o prompt pedir.

## 0. Cabeçalho

- Papel: codador. Escrito em 2026-11-07 sobre o `dev` de `xDarkWindx/Vibeden`.

## 1. Estado

- **Última entrega: L4 onda 1 implementada**, sobre `e4b5fd4`, conforme `l4-policy-design.md` 5.14.
  Resultado, contagens de todas as rodadas e limites em **5.15**; todos os casos que derrubaram
  cada mutação em `docs/history/coder-l4-mutants.md`.
  - `d00ff60`: máquina pura, folha com o único `Core::DirtyGrain`, registro tipado e snapshot único,
    testes/oráculo/harness; `43bb89d`: migração do grão e gerenciador real;
    `e92b467`: migração do merge, D1 estrito e D2; `dd9c133`: anúncio e `.info`;
    `35156bd`: perfis, documentação e resultado. Este handoff é o último commit.
  - Verificado: bateria final **38 casos / 304 asserções** em cada uma das seis execuções
    (-O2 e ASan+UBSan, declarada e sementes 11/12); **15 processos** de ambiente real com um caso
    cada; captura D2 e identidade entre duas TUs em processo próprio. **35 mutações**, cada uma
    compilada e derrubada rodando os **40 casos alvo um a um**; controles sem mutação 0/40.
    List-diag rodou duas baterias completas de dez execuções: **135/132/3 em cada execução**,
    sem relatórios de sanitizer; as três falhas residuais continuam.
  - **Publicação bloqueada:** no fetch final, `origin/dev` avançou de `e4b5fd4` para `12c3db1`
    (`ci(linux): install xvfb for the AppImage DWARFS profiling`) e divergiu do branch local `work`.
    Conforme `AGENTS.md` 3, **não fiz merge, rebase nem push**; os commits estão em `work`.
    Parei a integração, sem alterar `dev`/`main`.
  - **Pendente:** revisão do diff; primeira compilação MSVC de `core/core.cpp`, `video_core/gpu.cpp`
    e `video_core/back_thread_stats.cpp` com os headers novos; CMake integrado e alvo `tests`
    (`YUZU_TESTS=ON`, filtro `[policy-pure]`, processos isolados documentados no README do harness).
    Rodar os perfis de **5.10**, conferir o log real e o `.info`, e A/B FE pai `e4b5fd4` / novo.
    **Copiar o `vibeden.ps1` novo para `E:\GitRepos\vibeden-tools`** e incorporar os perfis ao local.
  - **Contrato vigente:** D1 rejeita qualquer alias merge presente diferente de `0`/`1`, inclusive
    vazio; a classe com prefixo `0` não exato muda de off para on por fallback. D2 congela ambas
    no primeiro acesso a qualquer uma. Erros rejeitados e origem efetiva são independentes.
    Preservados os textos antigos compatíveis; Policy tem origem/texto próprios. Custo no jogo
    ainda não medido; uma instância não demonstra menos guardas por acesso.
  - **Fora do recorte:** split, Settings, High, MME JIT e outras chaves; remoção mecânica de
    `EDEN_CPU_WRITE_PAGES`; algoritmo de coerência. Requires vazio em produção; o teste sintético
    não aprova interações gerais entre aliases/presets com restrições.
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
- Um `[!shouldfail]` documenta um defeito conhecido: não o apague. O harness de uploads não tem nenhum desde o T4.3. `mutants.sh` roda cada caso sozinho (vírgula no nome precisa de `\\,` no Catch2); o `echo` do dash expande `\n`, use `printf`.
- Teste de um grão específico fixa o grão; os demais usam `TestGrain()`.
