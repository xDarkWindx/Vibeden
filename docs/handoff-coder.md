# Handoff do codador

Estado atual e ponteiros. O histórico (desenhos das entregas, notas de revisão) está em `docs/history/coder-2026-11.md`,
do T1 ao T3 em `docs/history/coder-t1-t3.md` e as mutações por item em `docs/history/coder-*-mutants.md`; consulte só quando o prompt pedir.

## 0. Cabeçalho

- Papel: codador. Escrito em 2026-11-07 sobre o `dev` de `xDarkWindx/Vibeden`.

## 1. Estado

- **Última entrega: T1 (saúde da suíte), por grupo**, sobre `71875a5`; relato e causas em `test-suite-health.md` T1.1.
  - **G1** `0353c3f`: dublê do rasterizador sem o lote (teste velho) + casos do cached write reescritos; o SIGSEGV é
    `registered_processes` vazio (por leitura, não reproduzido). Harness `tools/memory-tracker-harness` (31/211).
  - **G2** `14bb338`: cinco `REQUIRE_FALSE` de merges `[merge-*]` viraram provas no IR/CFG; `ir_suite.sh` roda o
    `native_shader.cpp` inteiro contra o frontend real na nuvem.
  - **G3** `a6356c6`: `native_gpu_characteristics.cpp:474` corrigido (modo strict removido em `38b464b`).
    **`native_semaphore.cpp:128` NÃO tocado: a poda de QMDs completos (`native_qmd.h:48-54`) faz um QMD reexecutar
    (`releases` 8192→8193); é contrato, precisa de desenho.**
  - **G4** `f7aa855`: caso de UDP de loopback escondido com `[.][udp-local]`; passa no Linux; confirmar no Windows.
  - **Pendente:** decisão do G3; revisão; `tests.exe "~[.]"` (deve falhar só nos 3 `[!shouldfail]` + `native_semaphore.cpp:128`
    até a decisão); `tests.exe "[udp-local]"`.
- **Antes dela: B2 do 7.7 e descritor imutável (7.7)** (`37ef65a`..`3d11fe6`, 7.7.6), aguardando B1.

- **Antes dela: lote 3** (base `8d951bd`): `a625ee8` (7.7, agora substituída pelo acima) e `6394ceb` (A2.1,
  `Work outcomes`, inalterada). Verificação e mutações em `docs/history/coder-lot3-validation.md`.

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
    saem com código 2. Controles em `tools/common/catch2_executor_controls.cpp`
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
