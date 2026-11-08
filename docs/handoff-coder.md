# Handoff do codador

Estado atual e ponteiros. O histórico (desenhos das entregas, notas de revisão) está em `docs/history/coder-2026-11.md`,
do T1 ao T3 em `docs/history/coder-t1-t3.md` e as mutações por item em `docs/history/coder-*-mutants.md`; consulte só quando o prompt pedir.

## 0. Cabeçalho

- Papel: codador. Escrito em 2026-11-08 sobre o `dev` de `xDarkWindx/Vibeden`.

## 1. Estado

- **Última entrega: investigação 7.5 anterior ao fechamento**, `d5fa82f`, base investigada `f4672da`;
  antes de publicar, preservado o avanço remoto até `7f0ea51` por rebase dos dois commits locais. **Só documentação, classe contrato; não é desenho fechado.**
  `gpu-contract-inventory.md` **7.5.3** responde Q1–Q4/B1/B2 com arquivo:linha, fronteiras,
  transições/consumidores e graus de evidência; propõe segmentos/checkpoints por época com cap e
  contrapressão, alternativas/custos e extração pura usada pela produção.
  - **Verificado por leitura:** multibanco não garante ordem física; cauda e carry CPU/GPU divergem
    na troca isolada por pausa; caminho especial não faz resolução GPU normal. Sondas aritméticas
    temporárias confirmam offset reciclado fora da faixa copiada e defeito de índices de N em 2048.
    Não são execução Vulkan nem teste de produção. `git diff --check` limpo; linha append-only no
    `history/validation-log.md`. Nenhum harness, mutação, sanitizer, MSVC, shader, jogo ou A/B rodado.
  - **Próximo passo: planejador** confere 7.5.3, escolhe mecanismo/caps/esperas e alcance dos drivers
    e fences, e fecha o desenho; delta ao revisor pelos gatilhos de AGENTS 2 antes de implementar.
    B1/B2 não declarados encerrados. Viabilidade da extração é proposta, sem diff implementado.
  - **Limites:** nenhum fonte/teste/ferramenta alterado; não implementada a troca de reset;
    A3/A4 preservados e seguem no estado abaixo. Sem validação de Qualcomm/ARM/Turnip; Vulkan só
    lido. Teste puro compartilhado, validação real de valores/lifetime e A/B ficam para execução
    após fechamento. Não codar pelo rascunho 7.5.1 nem pela proposta 7.5.3.


- **Entrega anterior: rascunho A3+A4**, `44b3cf7`, base pedida `38bc4f2`; durante a redação,
  preservado por fast-forward o dev até `cf79fcb`. **Só desenho**, classe contrato, passo 1 de AGENTS 2.
  Nova seção **13 de `gpu-produced-data-plan.md`**: leitor real Step/ProcessCommands, tipos mínimos,
  pedido específico no dono atual, resultado/conclusão/lifecycle, remap e limites A/M/G/Composite;
  casos dirigidos/mutações, custo desligado, Windows e perguntas para a rodada única de revisão.
  - Escolha do rascunho: captura síncrona privada, limitada, opt-in por token diagnóstico explícito;
    preserva a fonte executada e declara o desvio da receita assíncrona antiga, submits/queries
    perturbados, dependências sem prova e NI live sem observação conclusiva. Não libera a 4.2.
  - **Verificado só por leitura** e diff check. Nenhum harness, mutação, build, jogo ou A/B rodado;
    nenhum arquivo de produção/teste/ferramenta alterado. Linha append-only no validation-log.
  - **Próximo passo:** revisão independente [B]/[D] das perguntas 13.11; depois o planejador fecha
    o desenho. Não implementar pelo rascunho; nenhum executor genérico nem mudança de padrão.
  - Estado posterior aos relatos antigos abaixo: T1 foi fechado (T1.9) e G3 teve A/B dentro do
    orçamento (T1.8); `[udp-local]` é pendência baixa. O desenho não reabre esses marcos.

- **Antes: T1-B1 e G3**, sobre `21c1f7b`; relato em `test-suite-health.md` T1.5.
  - **T1-B1** `cae1b51`: `ir_suite.sh` com Makefile e `-MMD`, falha em compilação quebrada, `ir_mutants.py` constrói antes;
    os dois cenários da sonda recusados/tratados.
  - **G3** `99cfb8e` `b194d47`: `native_qmd.h` sem poda, descritor fora do estado, limite 2^18 com `"QMD history
    limit"`; `kepler_compute.cpp` loga com limite de taxa. Todas as transições idênticas (800 000 chamadas, 0 diferenças).
    `sizeof(State)` 12 B, 59 B/entrada medidos. `native_semaphore.cpp` 12 casos/8865; mutantes 4/4.
  - **Não compila na nuvem:** `kepler_compute.cpp`. **Pendente:** revisão do delta; `tests.exe "~[.]"`; A/B FE contra
    `21c1f7b` (sem "QMD history limit" no log); `tests.exe "[udp-local]"` (G4, anterior).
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
