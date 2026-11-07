# Handoff do codador

Estado atual e ponteiros. O histórico (desenhos das entregas, notas de revisão) está em `docs/history/coder-2026-11.md`,
do T1 ao T3 em `docs/history/coder-t1-t3.md` e as mutações por item em `docs/history/coder-*-mutants.md`; consulte só quando o prompt pedir.

## 0. Cabeçalho

- Papel: codador. Escrito em 2026-11-07 sobre o `dev` de `xDarkWindx/Vibeden`.

## 1. Estado

- **Lote 3 implementado**, base `8d951bd`, em duas entregas independentes:
  **`a625ee8` (7.7)** invalida staging após espera e antes da leitura em buffers, texturas e queries;
  linha Info por sessão, contagem de invalidações não coerentes e custo da busca protegidos pela estatística.
  **`6394ceb` (A2.1)** observa desfechos de draws/dispatches e imprime `Work outcomes`, sem mudar execução.
  Notas e gates: inventário **7.7.2**, auditoria **A2.2**. Verificação completa, contagens por execução,
  mutações e lista do que não compilou: `docs/history/coder-lot3-validation.md`.
  - FrameStats após 7.7: **31 casos / 301 asserções** em cada um dos 3 builds; após A2.1: **33 / 327**.
    Mutação da invalidação: **2/2** casos derrubados; troca de baldes e troca de taxas: **1/2** cada.
    Controles antes/depois passam; todas desfeitas.
  - Regressão: contratos **29 casos / 174 combinações** por build, 3 builds; diagnóstico **135 casos**
    por execução (10 execuções; 3 falhas esperadas preservadas); uploads **87 casos**, 6 execuções.
    Mutantes internos do diagnóstico: coverage derruba **6 casos**, open **4**, ambos por asserção.
  - **Pendente:** revisão independente, primeiro build Windows dos arquivos de produção listados no
    histórico, logs FE/Pokopia, custo real do pool e triagem A/B. Nenhum jogo rodou na nuvem.
  - **Integração:** reaplicado sobre `f5af291` com autorização explícita do usuário; as mudanças
    remotas de AGENTS/model-selection foram preservadas, e o handoff anterior de lote pendente foi
    atualizado para a entrega concluída. Código/testes equivalentes aos commits validados antes do rebase.

- **Entrega anterior: correção do executor de mutações R2**, sobre `94eef89` (revisão 5.18):
  `7fc2d7f` calibra o retorno normal do Catch2 com controles de uma e duas asserções e valida
  o XML antes de contar uma derrubada. Aceita o protocolo observado (42 fixo ou contagem),
  mantendo a recusa de condição fatal, exceção, seleção vazia e falha de ferramenta.
  Sem mudança de produção ou do teste D1.
  - Catch2 **3.7.1**, GCC 14.2.0: protocolo observado **42/42**; **10/10 controles reais**
    classificados, incluindo CHECK, REQUIRE e dois CHECKs falsos. Controles sintéticos também
    exercitaram os dois protocolos e recusaram status fatal Windows com XML de asserção.
  - `mutants.sh`: controle sem mutação **0/40**; **35/35 mutações** aplicadas, compiladas e
    derrubadas, cada uma com **40 casos isolados** (1400 execuções); **182 derrubadas**.
    Listas e contagens idênticas a `docs/history/coder-l4-mutants.md`.
  - Pendente: revisão deste delta; validação MSVC e as medições indicadas em 5.18.

- **Entrega anterior: R1/R2 da revisão 5.16.4**, sobre `89e974c` (`l4-policy-design.md` 5.15.3 e 5.16.4);
  só teste, executor e docs, sem produção. A onda 1 de L4 (5.14/5.15) já está no `dev`.
  - R1: o D1 usa `REQUIRE` na cardinalidade de `problems` antes de indexar. R2: `mutants.py` só conta
    falha normal de asserção (relatório XML do Catch2); sinal, exceção, seleção vazia e falha de ferramenta
    saem com código 2. Controles em `tools/policy-harness/executor_controls.cpp`
    (`mutants.sh --controls`): 9/9, inclusive SIGSEGV sem `CHECK`/`REQUIRE` recusado.
  - Verificado: `run.sh` 6 execuções puras de **38 casos / 304 asserções**, 15 processos reais (15
    asserções cada), captura D2 16; **35 mutações**, 182 derrubadas, todas por falha normal; listas
    idênticas a `history/coder-l4-mutants.md`; controle 0/40.
  - **Pendente (inalterado):** revisão do delta; compilação MSVC de `core/core.cpp`, `video_core/gpu.cpp` e
    `video_core/back_thread_stats.cpp`; alvo `tests` (`YUZU_TESTS=ON`); perfis de 5.10, log real e `.info`;
    A/B FE (pai `12c3db1` / novo); copiar o `vibeden.ps1` novo para `E:\GitRepos\vibeden-tools`.
  - **Contrato vigente de D1/D2 e fora do recorte:** como em 5.15.1 (D1 rejeita qualquer alias merge
    diferente de `0`/`1`; D2 congela grão e junção no primeiro acesso; `requires` vazio em produção).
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
