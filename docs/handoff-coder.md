# Handoff do codador

Estado atual e ponteiros. O histórico (desenhos das entregas, notas de revisão) está em `docs/history/coder-2026-11.md`
e, do T1 ao T3, em `docs/history/coder-t1-t3.md`; consulte só quando o prompt pedir.

## 0. Cabeçalho

- Papel: codador. Escrito em 2026-11-07 sobre o `dev` de `xDarkWindx/Vibeden`.

## 1. Estado

- **Última entrega: T4.3 implementado** (classe contrato, desenho 11.5 + ajustes 11.5.11), `docs/t4-coherence-fix-plan.md` **11.6**, sobre `55647e4` (o braço `pai` do A/B):
  - `0122967` **M1** (toda cópia de upload marca o destino depois da permissão e do registro) e `6c4d75a` (casos e mutações de M1);
  - `33ccbda` **M2** (barreira `TRANSFER → TRANSFER` antes da primeira cópia reordenada de cada `upload_cmdbuf`; gate privado do `Scheduler`, reclamado na lambda do worker, rearmado só em
    `AllocateWorkerCommandBuffer`) e `00aee78` (casos, H2c, décima família e mutações de M2);
  - docs (11.6, `history/coder-t43-mutants.md`, README, `AGENTS.md` 6) e este handoff.
  - Verificado aqui: `upload-reorder-harness` **87 casos**, nenhum `[!shouldfail]`, `-O2` e ASan+UBSan, ordem declarada e sementes 11 e 12; **39 mutações**, todas derrubam casos; `list-diag-harness` 135/132/3 nas 10
    execuções (ele **não** inclui o header alterado).
  - **Não compila na nuvem:** `vk_scheduler.h/.cpp`, `vk_buffer_cache.cpp`, `buffer_cache/buffer_cache.h` (`UploadEnv::MarkWritten`), `back_thread_stats.h/.cpp`.
  - **Pendente:** revisão do diff; build Windows (alvo `tests` incluído); A/B `pai` (`55647e4`) / `M1 só` (`6c4d75a`) / `novo` (`00aee78`) em FE e Bananza, duas rodadas por braço antes de aceitar o custo (11.5.8, 11.5.11).
  - **Abertos (fora do T4.3):** T4.3b/H1-b (`ObtainCPUBuffer`), o resíduo de storage (a origem de M2 é só `TRANSFER`), a corrida do `Composite`/scheduler. O ciclo do command buffer é **modelo** no harness (11.6.5, item 4).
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
