# Handoff do codador

Estado atual e ponteiros. O histórico (desenhos das entregas, notas de revisão) está em `docs/history/coder-2026-11.md`
e, do T1 ao T3, em `docs/history/coder-t1-t3.md`; consulte só quando o prompt pedir.

## 0. Cabeçalho

- Papel: codador. Escrito em 2026-11-07 sobre o `dev` de `xDarkWindx/Vibeden`.

## 1. Estado

- **Última entrega:** o fluxo do `blkcmp` extraído, `docs/list-diag-design.md` 12.3, 12.4 passo 3 e 12.5:
  - `44c85cc` (extração: `list_diag/blkcmp_flow.h`, `BufferCache::BlkcmpEnv`, `BlkcmpDiag`) e `b3e24a1` (nove casos `blkcmp flow`);
  - anterior: a confiabilidade do diagnóstico (`3eee4d4`, `6bd0165`, `a771d25`, `dfa119b`, `733ee48`).
  Falta o build do usuário (o `buffer_cache.h` e os `vk_*` não compilam na nuvem).
- **Pendente:** nada do desenho da seção 12.
- **T4.3: desenho entregue** (classe contrato, sem código), `docs/t4-coherence-fix-plan.md` **11.5**, sobre `56f0785`: M1 (toda escrita de upload marca o destino, depois da permissão) fecha
  H1, H3 e a lógica de H2a; M2 (barreira `TRANSFER` no começo do `upload_cmdbuf`, uma por submissão com upload reordenado) fecha H2b e H2c. Não cobre H1-b (proposta T4.3b) e não
  resolve a corrida do `Composite`. **Próximo passo:** revisão do desenho; não implementar sem o prompt.
- **T4.2:** produção aceita por leitura pelo revisor (10.7); o harness foi corrigido para R1–R3 (`docs/t4-coherence-fix-plan.md` **10.8**):
  - `src/tests/video_core/upload_reorder.cpp` e `tools/upload-reorder-harness/`: 65 casos, 5 `[!shouldfail]`, 21 mutações (log em `history/coder-t42-mutants.md`);
  - nada de produção, de `UsageTracker`, de receitas ou de barreiras mudou; H1/H2a/H2b/H3 seguem sem conserto.
  - **Pendente:** revisão do delta; build Windows com o alvo `tests` (`YUZU_TESTS=ON`) e os cinco arquivos de produção; A/B do caminho sempre ligado
    (pai da extração `351b775` contra `752eb30`, com `19a3237` no braço novo).
  - **Item aberto próprio:** possível corrida do scheduler/`Composite` (premissa de thread); a variante de H2a na mesma submissão é hipótese.
  - Se H1/H2/H3 se confirmarem no hardware, o conserto é um item de contrato com desenho próprio antes da L4.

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
- Os casos `[!shouldfail]` documentam defeitos conhecidos: não os apague. `mutants.sh` roda cada caso sozinho (vírgula no nome precisa de `\\,` no Catch2).
- Teste de um grão específico fixa o grão; os demais usam `TestGrain()`.
