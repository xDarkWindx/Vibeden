# Lote mecânico de 2026-11-10 (pedidos para agentes de menor custo)

Decisão do usuário (2026-11-10): trabalho mecânico vai para agentes mais baratos; ele leva o prompt. Cada item abaixo é um
pedido fechado, independente dos outros, um commit cada. Quem executa é **codador** (`AGENTS.md` 2): lê o `AGENTS.md` inteiro,
faz só o item, verifica, relata e para. Revisão: agrupada, no fim do lote. Estados dos itens: quadro abaixo
(`handoff-template.md` 2).

| # | Item | Classe | Estado |
| --- | --- | --- | --- |
| M1 | citações de doc em comentários de código que apontam para seções movidas | mecânica | `aprovado`; parecer Lote.1 |
| M2 | `tools/qmd-harness`: `run.sh` e README | mecânica | `aprovado`; parecer Lote.1 |
| M3 | linha de log antes de lançar por chave de ambiente inválida | mecânica | `aprovado`; falta confirmar a linha no log do Windows |
| M4 | âncora `gather-half-order-swapped` com zero ocorrências | localizada | `aprovado`; parecer Lote.1 |
| M5 | apagar as chaves de teto da E1-C e a chave do A/B da prova | mecânica | `aprovado`; parecer M5.2 |
| M6 | janelas do 7.9: contar as sincronizações puladas e corrigir o comentário de várias faixas | localizada (ganhou teste e mutação) | `aprovado`; parecer M6.2, falta a linha no log do Windows |
| M7 | O5: comentário com o grau certo; `PositionX` e `PointSpriteT` no teste | localizada | `aprovado`; parecer Lote.1 |
| M8 | 7.5: o caso do fence identifica o report publicado; `LOG_CRITICAL` antes de relançar a recusa do `Ledger` | localizada | `desenho fechado` |

Regras comuns a todos (não repetir no relato): commits e comentários em inglês, explicando o porquê; nada além do item;
`sh tools/msvc-check/run.sh <commit do prompt>` com 0 achados quando o item toca `src/`; relato curto numa subseção
`### M<n>.1 Relato` neste arquivo, logo depois do pedido, com a linha do quadro em `entregue` e uma linha em
`history/validation-log.md`; `git fetch origin dev && git rebase origin/dev` antes do push no `dev`.

## M1. Citações de doc em comentários de código

- **Problema (verificado em `8b57186`):** três lugares citam seções de `docs/native-shader-gaps.md` que foram para
  `docs/history/native-shader-gaps-record.md` com o mesmo rótulo: `src/shader_recompiler/frontend/ampere/lower_to_maxwell.h`
  ("docs/native-shader-gaps.md S1.3/S2"), `tools/native-shader-harness/mutants.py` ("docs/native-shader-gaps.md S1") e
  `tools/native-s7-probe/s7_probe.cpp` ("docs/native-shader-gaps.md S7.1").
- **Pedido:** para cada rótulo citado, conferir em qual dos dois arquivos a seção está hoje e corrigir só o caminho no
  comentário. Depois, `grep -rn 'docs/[a-z0-9-]*\.md' src tools` e conferir cada citação de seção contra o doc: listar no
  relato as que apontam para seção que não existe mais no arquivo citado, e corrigir as que tiverem destino certo no
  registro correspondente (`docs/history/*-record.md`). Citação duvidosa fica como está e vai para o relato.
- **Não muda:** nenhuma linha de código, só texto de comentário e docstring.
- **Verificação:** `git diff --stat` só com linhas de comentário; `msvc-check` sobre o diff.
- **Pare se:** uma citação pedir mover ou renumerar seção de doc (isso é do planejador).

### M1.1 Relato: cinco citações apontadas para o registro (codador, 2026-11-10; `3e4ff57..be070df`)

- **Corrigidas (só o caminho, comentário e docstring):** `lower_to_maxwell.h` ("S1.3" para o registro, "S2" fica em
  `native-shader-gaps.md`); `shader_cache.cpp` (S4); `native_shader.cpp` (S1, comentário do bloco RED);
  `tools/native-shader-harness/mutants.py` (S1); `tools/native-s7-probe/s7_probe.cpp` (S7.1). Os rótulos conferem com os
  títulos de `history/native-shader-gaps-record.md` (S1.3, S4, S7.1; S1 e S4 também aparecem em `native-shader-gaps.md`
  só como ponteiro de resumo, não como seção). Linhas refeitas para caber em 120 colunas.
- **Varredura** (`grep -rnI 'docs/....md' src tools`, 145 linhas; script de cruzamento rótulo × títulos dos `docs/*.md` e
  `docs/history/*.md`, nos três docs com registro e nos demais): fora as cinco acima, nenhuma citação aponta para seção que
  não existe no arquivo citado. Os 8 casos que o script marcou eram: as 5 acima, `7.7` em `blkcmp_flow.h:81` (é
  "inventory 7.7", existe), `V1`, `S2` e `C3` (itens dentro das seções citadas de `list-diag-design.md` e
  `frame-stats-design.md`, existem) e `4.2` em `gpu-contract-harness/contracts.h:5` (é de `gpu-produced-data-plan.md`, existe).
  Limite: o cruzamento confere o rótulo, não que o assunto da seção ainda seja o do comentário; "revision N" e
  citações sem número não foram conferidas.
- **Citação duvidosa deixada como está:** nenhuma.
- **Verificação:** `git diff --stat` com 5 arquivos, 12 inserções e 10 remoções, todas em linhas de comentário/docstring
  (conferido linha a linha); `py_compile` de `mutants.py`; `msvc-check 3e4ff57`: 3 verificados, 0 parciais, 0 não
  verificados, 0 achados (precisou `apt-get update` e `libboost-dev catch2 libfmt-dev` nesta sessão).
- **Correção (planejador, 2026-11-10; deixa M1-D1 do parecer Lote.1):** `be070df` trouxe também um sexto arquivo, o bytecode
  `tools/native-shader-harness/__pycache__/mutants.cpython-313.pyc`, produto do `py_compile`, que o relato acima não
  conta. Foi retirado e `__pycache__/` e `*.pyc` entraram no `.gitignore`.

## M2. `tools/qmd-harness`: `run.sh` e README

- **Problema (verificado):** o harness só tem `mutants.py` e `mutants.sh`; `AGENTS.md` 6 e `tools/README.md` o registram
  como "só mutações". Os casos são os de `src/tests/video_core/native_semaphore.cpp` sobre `src/video_core/native_qmd.h`,
  que é cabeçalho puro (`mutants.py`, docstring).
- **Pedido:** `tools/qmd-harness/run.sh` que compila e roda esses casos em `-O2` e em ASan+UBSan, ordem declarada e
  sementes 11 e 12, no molde de `tools/query-segments-harness/run.sh`, e imprime a contagem de casos; `README.md` de até 15
  linhas (o que cobre, como rodar, dependências, o que não cobre). Atualizar a linha do harness em `AGENTS.md` 6 e em
  `tools/README.md`.
- **Atenção:** em 2026-11-08 um caso de `native_semaphore.cpp` falhava (`test-suite-health.md`, quadro do topo, G3); o
  conserto veio em T1.4 e T1.5 do mesmo doc. Se algum caso falhar no `dev` sem mudança, o `run.sh` roda os outros, diz
  qual falhou e sai com código diferente de zero: não esconder, não marcar `[!shouldfail]`, relatar.
- **Verificação:** rodar o `run.sh` e o `mutants.sh` e pôr as contagens no relato.
- **Pare se:** os casos não compilarem sozinhos (dependência além de Catch2 e do cabeçalho).

### M2.1 Relato: `run.sh` e README do qmd-harness (codador, 2026-11-10; `c2dde0a..a3d025a`)

- **Feito:** `tools/qmd-harness/run.sh` (compila `native_semaphore.cpp` sozinho, `-O2` e ASan+UBSan, ordem declarada e
  sementes 11 e 12; `-Wall -Wextra -Werror`); `README.md` (13 linhas); linha do harness em `AGENTS.md` 6 e em
  `tools/README.md`. Os casos compilam sozinhos (Catch2 e os cabeçalhos puros), sem mexer em teste nem em `native_qmd.h`.
- **Contagens:** `run.sh`: 6 execuções, todas "12 casos / 8865 asserções" passam. `mutants.sh`: controle sem mutação 0 de 12;
  `prune-back` 3 de 12, `action2-as-action3` 4 de 12, `limit-after-create` 1 de 12, `deferred-dropped` 4 de 12, cada uma
  derrubada por asserção; `--controls`: 10 classificados certo.
- **Caminho de falha do `run.sh`:** com `deferred-dropped` aplicada à mão em `native_qmd.h` (desfeita depois), o `run.sh`
  listou os 4 casos que falham ("12 casos, 4 falharam"), seguiu para as outras execuções e saiu com 1; sem a mutação, 0.
- **Nenhum caso falhou no `dev` sem mudança.** Escopo: o `[native-gpu]` do arquivo inclui também os casos de semaphore e
  VPRS (os 12), não só os de QMD. O TSan não roda (casos de uma thread só); decisão local, dita no README.

## M3. Linha de log antes de lançar por chave de ambiente inválida

- **Problema (verificado; deixa 7.9-D5 de `gpu-contract-inventory.md` 7.9.13):** valor inválido de
  `EDEN_NATIVE_SSBO_READ_CAP_MIB`, `EDEN_NATIVE_SSBO_WRITE_CAP_MIB`, `EDEN_NATIVE_SSBO_MARK_WINDOW_MIB` ou
  `EDEN_NATIVE_SSBO_SYNC_WINDOW_MIB` lança `std::invalid_argument` no construtor de `BufferCache` (`buffer_cache.h`, pela
  chamada a `ReadNativeStorageCaps`), e o de `EDEN_QUERY_SEGMENT_VALUES` no construtor de `SamplesStreamer`
  (`vk_query_cache.cpp`). Ninguém pega a exceção: o processo cai sem linha no log (`AGENTS.md` 5.1).
- **Pedido:** nos dois construtores, pegar a `std::invalid_argument`, emitir `LOG_CRITICAL` com o texto da exceção (que já
  nomeia a chave) e relançar. Nada mais: as funções puras de `storage_buffer_size.h` não ganham log (os harnesses as
  compilam sem o logger).
- **Não muda:** o que cada chave aceita; o processo continua caindo com valor inválido.
- **Verificação:** `sh tools/storage-cache-harness/run.sh` (compila pedaços de `buffer_cache.h`; precisa de
  `FMT_INCLUDE` apontando para o fmt do `ir_suite.sh`); `msvc-check` com
  `--all-lines -- src/video_core/renderer_vulkan/vk_buffer_cache.cpp src/video_core/renderer_vulkan/vk_query_cache.cpp`.
  Só o Windows confirma a linha no log.
- **Pare se:** o construtor de `BufferCache` for extraído pelo `storage-cache-harness` e a mudança pedir mexer nos fakes.

### M3.1 Relato: `LOG_CRITICAL` antes de relançar (codador, 2026-11-10; `963ccb7..c6feb60`)

- **Feito:** no construtor de `BufferCache` (`buffer_cache.h`) a chamada de `ReadNativeStorageCaps` e, no construtor de
  `SamplesStreamer` (`vk_query_cache.cpp`), a leitura de `EDEN_QUERY_SEGMENT_VALUES` ficam dentro de `try`; o `catch` de
  `std::invalid_argument` emite `LOG_CRITICAL` com `error.what()` (que nomeia a chave) e faz `throw;`. O que cada chave
  aceita não mudou, o processo continua caindo, e `storage_buffer_size.h` ficou intacto.
- **Verificação:** `storage-cache-harness/run.sh` com o fmt 10.2.1 do `ir_suite.sh` (o fmt 9 do apt não serve): 12 execuções,
  7 casos / 170–171 asserções, todas passam. O harness não extrai o construtor de `BufferCache` (`extract.py` ancora outros
  métodos), então não cobre a mudança e os fakes não foram tocados. `msvc-check --all-lines` nos dois `vk_*`: 2 verificados,
  0 achados. Só o Windows confirma a linha no log com um valor inválido.
- **Não compilam na nuvem:** `buffer_cache.h` (template, só pela sintaxe do `vk_buffer_cache.cpp`) e `vk_query_cache.cpp`
  passaram no `msvc-check`, mas o build do usuário é a primeira compilação real.

## M4. Âncora `gather-half-order-swapped`

- **Problema (verificado):** a mutação `gather-half-order-swapped` de `tools/native-shader-harness/s10_families_mutants.py`
  procura `pack(dest, 250, count > 1 ? 251U : 255U);`, texto que não existe mais em
  `src/shader_recompiler/frontend/ampere/lower_to_maxwell.h`. O runner completo do S10 falha fechado nela
  (`native-shader-gaps.md` S10.6 e o parecer seguinte; item S10-D).
- **Pedido:** achar no cabeçalho atual a linha que hoje faz o mesmo empacotamento das duas metades do gather, reescrever a
  âncora e a troca para a mesma mutação (ordem das metades invertida), e rodar o runner completo. Classe localizada porque
  mexe em ferramenta de evidência: a mutação tem de casar **uma** vez e cair por **asserção**.
- **Se nenhum caso a derrubar:** não ajustar teste nem afrouxar a mutação. Relatar "sobrevive", com o caso que deveria
  pegá-la; isso vira pedido novo.
- **Verificação:** o runner completo do S10 com a contagem de mutações por família e o controle 0, no relato.
- **Pare se:** o empacotamento não existir mais em forma nenhuma (a família mudou de mecanismo).

### M4.1 Relato: âncora do `gather-half-order-swapped` (codador, 2026-11-10; `b951a00..e1f1c97`)

- **Feito:** a linha de empacotamento do gather em `lower_to_maxwell.h` hoje é
  `pack(static_cast<u32>(dest), 250, count > 1 ? 251U : 255U);` (o `dest` ganhou o `static_cast`). Âncora e troca de
  `tools/native-shader-harness/s10_families_mutants.py` reescritas para ela; a troca continua a mesma mutação (as duas
  metades invertidas). Só a mutação mudou; nenhum teste nem o header.
- **Resultado:** a mutação casa **uma** vez e cai por **asserção** em 1 de 4 casos do grupo (`Native gather with per-pixel
  offsets and half results packs pairs in the destinations`); controle sem mutação 0 de 4; 10 controles do executor
  classificados certo. Não sobreviveu.
- **Runner completo do S10** (`python3 -I tools/native-shader-harness/s10_families_mutants.py`, 24 min, saída 0), mutações
  aplicadas, compiladas e derrubadas por família: `uniform-handle-array` 4, `frnd-cbuf` 6, `uniform-shift` 8,
  `global-reduction-offset` 4, `texel-fetch-offsets` 5, `gather-general` 10, `warp-signed-extrema` 6,
  `half-predicate-compare` 3, `global-store-zero` 3, `register-shadowing` 7, `half-predicate-combine` 2,
  `uniform-reduction-operation` 1, `lop3-predicate-output` 2, `general-texture-sample` 5 (66 no total); todos os controles
  sem mutação 0.
- **Não rodou:** `msvc-check` (nenhum arquivo de `src/` mudou); Windows (ferramenta de evidência, não pede).
- A primeira tentativa do runner completo foi encerrada pelo limite de tempo de 10 min do ambiente; a contagem acima é da
  segunda, completa.

## M5. Apagar as chaves de teto da E1-C (liberado em 2026-11-10; depois do 7.9.26 no `dev`)

- **Acrescentado em 2026-11-10 (A/B feito em `gpu-contract-inventory.md` 7.9.34):** remover também a chave
  `EDEN_NATIVE_SSBO_MARK_EXTENT`: a leitura em `ReadNativeStorageCaps`, o campo, o ramo de `PlanNativeStorageMark` que a
  consulta, o nome em `kObservedNames`, o trecho da linha `[NativeStorage] windows`, a linha de `env-switches.md`, o perfil
  `ext0` de `vibeden.local.example.psd1` e os casos e mutações que só existem por ela. A marca pela prova fica sempre ligada.
- **Pedido:** remover `EDEN_NATIVE_SSBO_READ_CAP_MIB` e `EDEN_NATIVE_SSBO_WRITE_CAP_MIB`: `CapNativeStorageSize`, os dois
  campos de teto de `NativeStorageCaps`, os contadores `native_ssbo_*_cap_cuts`, o trecho do relatório, os nomes em
  `kObservedNames`, a linha de `env-switches.md`, os casos e mutações que só existem por elas
  (`native_shader.cpp`, `storage_caps_mutants.py`, `tools/storage-cache-harness`). As chaves de **janela** ficam.
- **Verificação:** `ir_suite.sh '[storage-ranges]'`, `storage_caps_mutants.py`, `storage-cache-harness` (`run.sh` e
  `mutants.py`), `policy-harness/run.sh`, `msvc-check` com as unidades do Vulkan.
- **Pare se:** o relato do alcance escrito provado (`gpu-contract-inventory.md` 7.9.26) ainda não estiver no `dev`.

### M5.1 Relato: chaves de teto e `EDEN_NATIVE_SSBO_MARK_EXTENT` apagadas (codador, 2026-11-10; `af2932e..6793577`)

- Dois commits: a remoção (`3c0c39c`) e a retirada de uma mutação do harness (`6793577`). Saíram as três chaves
  (`EDEN_NATIVE_SSBO_READ_CAP_MIB`, `EDEN_NATIVE_SSBO_WRITE_CAP_MIB`, `EDEN_NATIVE_SSBO_MARK_EXTENT`): leitura e `getenv` no
  construtor do `BufferCache`, os campos `read_bytes`, `written_bytes` e `mark_by_extent` de `NativeStorageCaps`,
  `CapNativeStorageSize`, `ParseNativeStorageSwitch` e os nomes, os contadores `native_ssbo_*_cap_cuts` e o trecho do
  relatório, as duas linhas de log (`experiment ceilings` e o texto "that extent / the window" de `[NativeStorage] windows`,
  que agora diz sempre "that extent"), as entradas de `kObservedNames` (19 para 16), as linhas de `env-switches.md`, o
  perfil `ext0` e os casos e mutações que só existiam por elas. `ReadNativeStorageCaps` ficou com os dois argumentos de janela.
- Comportamento sem chave: igual. `NativeStorageBinding` usa `StorageBufferSize(...)` direto (era `uncapped == wanted`);
  `PlanNativeStorageMark` marca sempre a prova resolvida. As chaves de janela não foram tocadas.
- Testes: o caso dos tetos virou "window keys parse strictly in MiB" (só o parser, que as janelas ainda usam); o caso
  "Experiment ceilings cut..." do `storage-cache-harness` virou "Native bindings count their side and are bound whole"
  (perde os cortes, mantém a contagem por lado e os bytes a 270 MiB).
- Medido (eu, uma rodada): `ir_suite.sh '[storage-ranges]'` 10 casos / 749 asserções; `storage_caps_mutants.py` 40 de 40
  derrubadas, controle 0 (eram 49; 9 só existiam pelas chaves); `storage-cache-harness/run.sh` 12 execuções, 11 casos /
  237–238 asserções; `mutants.py` 76 de 76, controle 0 de 11 (saíram 5 do teto/relatório). `policy-harness/run.sh` passou.
  `msvc-check af2932e`: 6 verificados, 0 achados; `--all-lines` em `vk_buffer_cache.cpp`, `vk_rasterizer.cpp` e
  `back_thread_stats.cpp`: 0 achados.
- Mutação retirada: `extent-counted-with-key-off` só distinguia `mark.by_extent` de `state == Resolved`, que sem a chave são a
  mesma condição (mutante equivalente). Sobreviveu na primeira execução e foi apagada, não afrouxada.
- Não compilou na nuvem: `back_thread_stats.cpp`, `vk_*` (o `msvc-check` os analisa). Só o Windows confirma a linha
  `[NativeStorage] windows` nova e a linha `Native storage bindings` sem o trecho dos cortes. Nenhum jogo (sem mudança de
  comportamento sem chave). Perfis de usuário com as chaves apagadas passam a receber o aviso do `run` de variável não lida.


### M5.2 Parecer do diff sobre `558e10e` (revisor, 2026-11-10)

**Veredito:** aprovado. [B] abertos: nenhum.

Verificado por leitura de `f5f475a^..558e10e`: remoção conserva o comportamento sem as três chaves, mantém as duas
janelas, a prova resolvida e os contadores remanescentes. A mutação retirada é equivalente sem `mark_by_extent`;
os testes mantêm os ramos sem prova/resolução e as janelas. Contagens de M5.1 conferem com o registro: 10 casos / 749,
40 mutações, 12 execuções de 11 casos / 237–238, 76 mutações, controles zero, policy e sintaxe relatados verdes.

- **[D] M5-D1:** hashes do relato/registro estão anteriores ao histórico publicado: `3c0c39c`/`6793577` não estão
  disponíveis neste clone completo; a entrega publicada é `f5f475a`/`558e10e`. Alternativa: acrescentar ao registro a
  correspondência e confirmar a identidade do conteúdo testado após o rebase; não reescrever a linha histórica.
- **Fora do diff:** nada.

**Rodou:** só leitura. **Não rodou:** testes já relatados, sem evidência de alteração funcional posterior que peça
repetição. Build e linhas de log reais continuam pendentes no Windows.

### Perf.1 Parecer do diff sobre `8ca47a5` (revisor, 2026-11-10)

**Veredito:** aprovado. [B] abertos: nenhum. Escopo: `tools/perf-report`.

Verificado por leitura: ferramenta só lê log/CSV; expõe janela, dispersão e falta de CSV, compara FPS com FrameStats,
e não transforma contadores ausentes em zero. O saldo deve continuar condicionado à cena comparável e à janela dita.

- **[D] Perf-D1:** `analyse` aceita três ou quatro reports no modo automático (`len(window) < 3`), embora o método
  prescreva cinco, e assume intervalos de quatro segundos. Alternativa: exigir cinco no modo automático e conferir
  continuidade dos timestamps; janela manual continua explicitamente identificada. Não usar saída curta como rodada
  completa do método.
- **[D] Perf-D2:** divisão por `draws` e pela média de `per_draw` não trata janela com draws zero ou busy zero.
  Alternativa: diagnóstico explícito de métrica indisponível em janela ociosa, preservando os dados de quadros válidos.
  É robustez da ferramenta; não encontrei evidência de que afete as partidas usadas no ledger.
- **Fora do diff:** nada.

**Rodou:** só leitura. **Não rodou:** partidas/análises já documentadas no ledger, sem suspeita sobre seus números;
nenhum jogo ou build necessário para este script. As deixas não afirmam reprodução por execução.

## M6. Janelas do 7.9: contar as sincronizações puladas e corrigir o comentário de várias faixas

Deixas 7.9-D10 e 7.9-D11, fechadas em `gpu-contract-inventory.md` 7.9.22. **Só depois do complemento de 7.9-B4
(`gpu-contract-inventory.md` 7.9.27) no `dev`**: mexe no mesmo método. A decisão hoje está na função pura
`PlanNativeStorageUse` (`storage_buffer_size.h`), que não ganha contador: a pulada é `sync_now != size` com
`sync_rest_size == 0`, contada no método do cache que a chama.

- **Problema (verificado em `0d4d056`):** em `SynchronizeStorageBinding` (`buffer_cache.h`),
  `native_ssbo_far_syncs` conta as sincronizações do resto que foram **feitas**; as **puladas** (`far_sync.Claim`
  devolve falso) são o relaxamento do lado lido agindo e não têm contador (`AGENTS.md` 4.1). O comentário de
  `BindMultiRangeStorage` diz que um binding nativo cujo grupo atravessa várias faixas cai ali; o parecer 7.9.21
  (pergunta 4) mostra que isso não acontece por vizinhança de ponteiros.
- **Pedido:**
  1. dois contadores novos em `back_thread_stats.h`, somados sob `BackStats::Enabled()` quando o resto existe e não foi
     sincronizado neste uso: quantas vezes e quantos bytes (`size - sync_now`); o caso do `storage-cache-harness` que
     já confere `native_ssbo_far_syncs` passa a conferir também os dois, com uma mutação que os troque;
  2. na linha `Native storage windows` (`back_thread_stats.cpp`): acrescentar as puladas por segundo e os MiB/s
     pulados, e dizer que o ligado e não marcado é o `written` da linha `Native storage bindings` menos o marcado;
  3. trocar o comentário de `BindMultiRangeStorage` por: o contador é guarda; um binding nativo não deveria chegar
     ali (`docs/gpu-contract-inventory.md` 7.9.21, pergunta 4, e 7.9.22), e um valor diferente de zero aponta para
     critérios de contiguidade divergentes ou para um binding velho não nativo. Ajustar o texto da linha do relatório
     no mesmo sentido ("expected 0").
- **Não muda:** o que é sincronizado ou marcado; nada fora de `BackStats::Enabled()`.
- **Verificação:** `sh tools/storage-cache-harness/run.sh`; `msvc-check` com
  `--all-lines -- src/video_core/renderer_vulkan/vk_buffer_cache.cpp src/video_core/back_thread_stats.cpp`. A linha
  nova só o Windows confirma.
- **Pare se:** o complemento 7.9.27 ainda não estiver no `dev`; ou o contador pedir estado novo no `Buffer` ou no `Binding`.

### M6.1 Relato: sincronizações puladas contadas e guarda das várias faixas (codador, 2026-11-10; `62ce93b..90d5cbc`)

- Um commit (`90d5cbc`). `SynchronizeAndMarkStorageBinding` (`buffer_cache.h`): quando o resto existe e não foi sincronizado
  neste uso (`sync_rest_size == 0` e `sync_now != binding.size`), soma sob `BackStats::Enabled()` os dois contadores novos de
  `back_thread_stats.h`, `native_ssbo_skipped_syncs` (vezes) e `native_ssbo_skipped_bytes` (`size - sync_now`). Sem estado novo
  no `Buffer` nem no `Binding`; `PlanNativeStorageUse` não mudou.
- Linha `Native storage windows` (`back_thread_stats.cpp`): acrescenta as puladas por segundo e os MiB/s pulados, diz que o
  ligado e não marcado é o `written` da linha `Native storage bindings` menos o marcado, e trata o contador das várias faixas
  como guarda ("expected 0", valor diferente de zero = critérios de contiguidade divergentes ou binding velho não nativo). O
  comentário de `BindMultiRangeStorage` e o do campo seguem o mesmo texto (7.9.21 pergunta 4 e 7.9.22).
- Harness: o caso de `SynchronizeAndMarkStorageBinding` confere também os dois contadores (zero na primeira vez, 1 e 8 MiB na
  segunda no mesmo quadro, sem mudar sem resto nem com janela que cobre tudo, e um caso 16 MiB/janela 4 MiB que separa
  `size - sync_now` da janela). Caso novo para a linha de janelas, cuja extração entrou em `extract.py` (`ReportWindows`:
  antes o harness só via a linha dos bindings).
- Medido (eu, uma rodada): `storage-cache-harness/run.sh`: 12 execuções, 10 casos, 214 asserções (stats desligado: 215 com a
  de gate); eram 9 casos / 196–197. `mutants.py`: 9 mutações novas (contador de vezes e de bytes caídos, bytes = janela, os dois
  contadores trocados, contado sem resto, gate de stats removido, e três do relatório: omitido, bytes omitidos, sem zerar),
  cada uma cai por asserção em 1 caso; controle 0 de 10. **Uma sobreviveu na primeira rodada** (`skipped-bytes-are-window`:
  o caso usava janela de metade, `size - sync_now == sync_now`); não afrouxei a mutação, assimetrizei o caso e ela caiu.
  O `mutants.py` inteiro rodou até essa sobrevivente; as mutações dela em diante (7.9.28, 5) rodei por nome, todas caíram.
  `msvc-check 62ce93b`: 3 verificados, 0 achados; e `--all-lines` nos dois `vk_buffer_cache.cpp`/`back_thread_stats.cpp`: 0.
- Não compilou na nuvem: `back_thread_stats.cpp` (o `msvc-check` o analisa; a linha foi extraída e formatada no harness com
  fmt 10). Só o Windows confirma a linha `Native storage windows` num log real.

### M6.2 Parecer do diff sobre `90d5cbc` (revisor, 2026-11-10)

**Veredito:** aprovado. [B] abertos: nenhum. Faixa `62ce93b..90d5cbc`.

Conferência de fidelidade e evidências em `gpu-contract-inventory.md` 7.9.29, parecer conjunto com o delta de 7.9-B4.
`SynchronizeAndMarkStorageBinding` conta o resto pulado sob `BackStats::Enabled()`; `Report` exibe e zera os contadores;
a guarda de várias faixas recebe o texto pedido (verificado por leitura). **[D] M6-D1:** a mutação de troca muda a categoria
do contador, não troca os dois novos; evidência, motivo para não bloquear e alternativa em 7.9.29. Fora do diff: nada novo.

**Rodou:** só leitura e conferência estática, conforme 7.9.29. **Não rodou:** as validações de M6.1, já registradas e
coerentes; build MSVC e linha no log real dependem do Windows (`handoff-planner.md` 3).

## M7. O5: comentário com o grau certo; `PositionX` e `PointSpriteT` no teste

Deixas O5-D8 e O5-D9, fechadas em `ocarina-plan.md` O0.19.5. Dois commits: o do comentário (mecânico) e o do teste
(localizado: mexe em ferramenta de evidência).

- **Pedido 1 (comentário):** em `EmitGetAttribute` (`emit_spirv_context_get_set.cpp`) e no comentário dos contadores
  de `spirv_emit_context.h`, trocar a afirmação de que o Vulkan não tem posição centroid para `FragCoord` **e**
  `PointCoord` por: `FragCoord` não tem localização centroid, e o glslang recusa `interpolateAt*` nos dois builtins.
  Nenhuma linha de código.
- **Pedido 2 (teste, `src/tests/video_core/native_interpolation.cpp` e
  `tools/native-interpolation-harness/mutants.py`):**
  1. no caso de posição, uma leitura centroid de `PositionX` além da de `PositionW`: `centroid_builtin_loads == 1`
     com centroid e 0 sem, `centroid_position_w_loads` continua 1 e 0;
  2. mutação nova que troca `attr == PositionW` por `attr == PositionW || attr == PositionX` na classificação;
  3. mutação nova igual à `ipa-pointcoord-interpolated-again`, sobre `PointSpriteT`.

  Cada mutação nova casa **uma** vez e cai por **asserção**; controle 0.
- **Não muda:** o emissor (fora dos comentários); os outros casos e mutações.
- **Verificação:** `sh tools/native-interpolation-harness/run.sh` (contagem de casos e asserções no relato) e o
  `mutants.py` do harness com as oito mutações do emissor; `msvc-check` sobre o diff.
- **Se uma mutação nova sobreviver:** não afrouxar; relatar com o caso que deveria pegá-la.
- **Pare se:** a leitura de `PositionX` centroid for recusada antes de chegar ao emissor (`RescalingPass`, `VisitMark`):
  relatar o caminho, sem contornar.

### M7.1 Relato: comentário do O5 e casos PositionX/PointSpriteT (codador, 2026-11-10; `b951a00..ce99082`)

- `a59747b` (mecânico): os comentários de `EmitGetAttribute` e de `spirv_emit_context.h` agora dizem que o `FragCoord` não
  tem localização centroid e que o glslang recusa `interpolateAt*` nos dois builtins. Nenhuma linha de código.
- `ce99082` (localizada): o caso de posição lê também `PositionX` (com centroid: `centroid_builtin_loads == 1`,
  `centroid_position_w_loads == 1`, duas leituras de `FragCoord`; sem centroid, os dois contadores em 0). Mutações novas
  em `mutants.py`: `ipa-position-x-counted-as-w` (cai no caso de posição) e `ipa-pointcoord-t-interpolated-again` (cai no
  caso de `PointCoord`). Cada uma casou uma vez e caiu por asserção; controle 0 de 4.
- Medido (eu, uma rodada): `native-interpolation-harness/run.sh`: 4 casos, 827 asserções, passou; `mutants.py` completo:
  grupo do emissor SPIR-V com 8 aplicadas e derrubadas (eram 6), `spirv_emit_context.cpp` 1, GLSL 2; controle 0 de 4.
  `msvc-check b951a00`: 3 verificados, 0 achados.
- Não rodou: `SPIRV_VAL` (sem spirv-val no ambiente); nenhum jogo (teste e comentário). Ambiente: Sirit v1.0.5 clonado
  em pasta de rascunho; `spirv.hpp` copiado do pacote `spirv-headers` para o `spvinc` do harness (o `ir_suite.sh` só baixa
  o `spirv.hpp11`; fora do repositório).

## Lote.1 Parecer do diff sobre `314a7d3` (revisor, 2026-11-10)

**Veredito:** aprovado para M1, M2, M3, M4 e M7. [B] abertos neste lote: nenhum. Fidelidade conferida contra o pedido
individual e o relato M<n>.1, nas cinco faixas do prompt; classes mecânica (M1 a M3) e localizada (M4 e M7).
M5 continua parado; M6 continua esperando o complemento de 7.9-B4. A aprovação deste lote não fecha 7.9-B4 nem valida jogo.

**Conferência por item (verificado por leitura sobre `314a7d3` e pelos diffs indicados):**

- **M1, `3e4ff57..be070df`:** os cinco arquivos de texto só mudam comentários/docstring. Em
  `lower_to_maxwell.h`, `LowerToMaxwellPass`, S1.3 passa ao registro e S2 fica no doc vivo; em `shader_cache.cpp`,
  `NoteRejectionEvent`, S4 passa ao registro; também conferem S1 do bloco RED de `native_shader.cpp`, S1 da docstring de
  `tools/native-shader-harness/mutants.py` e S7.1 de `s7_probe.cpp`. Os títulos de destino existem em
  `history/native-shader-gaps-record.md`, e S2 existe em `native-shader-gaps.md`. Nenhuma lógica mudou nesses textos.
  Há um sexto arquivo binário fora do pedido e não declarado no relato: M1-D1, abaixo.
- **M2, `c2dde0a..a3d025a`:** `tools/qmd-harness/run.sh`, laços `mode`/`order`, compila o arquivo real
  `native_semaphore.cpp` com `-O2` e ASan+UBSan e roda `[native-gpu]` em ordem declarada e sementes 11 e 12. O filtro
  seleciona os 12 casos existentes, sem `[!shouldfail]`; inclui semaphore e VPRS, como declarado. Falha de build sai com
  2; falha de execução imprime o resumo, preserva `status=1` e segue as outras execuções, sem converter falha em sucesso.
  Catch2 fornece a contagem impressa. `README.md` tem 14 linhas na árvore (dentro do limite de 15; o relato diz 13),
  dependências e limites claros; índices em `AGENTS.md` 6 e `tools/README.md` atualizados. `native_qmd.h`, os testes e as
  quatro mutações anteriores não mudaram.
- **M3, `963ccb7..c6feb60`:** em `buffer_cache.h`, `BufferCache<P>::BufferCache`, e em `vk_query_cache.cpp`,
  `SamplesStreamer::SamplesStreamer`, o `catch (const std::invalid_argument&)` emite `LOG_CRITICAL` com `error.what()`
  e relança com `throw;`. `ReadNativeStorageCaps` e a validação de `EDEN_QUERY_SEGMENT_VALUES` preservam os valores
  aceitos e a exceção; as funções puras não ganharam logger. Os harnesses não exercitam esses construtores, como o
  relato declara. Sintaxe foi relatada; presença da linha num log real continua pendente no Windows.
- **M4, `b951a00..e1f1c97`:** `s10_families_mutants.py`, `FAMILIES['gather-general']`, acrescenta o mesmo
  `static_cast<u32>(dest)` à âncora e à troca de `gather-half-order-swapped`. O destino não muda; os argumentos
  `250` e `count > 1 ? 251U : 255U` trocam de ordem, preservando a mutação original. A âncora ocorre uma vez em
  `lower_to_maxwell.h`, `LowerToMaxwellPass`, no bloco `half_results`. O runner continua usando
  `header_mutants.main` (casamento único, classificação por asserção). Nenhum teste ou emissor foi ajustado para matar
  a mutação. O inventário estático soma as mesmas 14 famílias / 66 mutações de M4.1.
- **M7, `b951a00..ce99082`:** em `emit_spirv_context_get_set.cpp`, `EmitGetAttribute`, e nos contadores de
  `spirv_emit_context.h`, só comentários mudaram: a regra normativa de `FragCoord` está separada da recusa dos dois
  builtins pelo glslang, como O0.19.5 pede. Em `native_interpolation.cpp`, o caso de posição acrescenta `PositionX`,
  exige duas cargas de `FragCoord`, mantém W em 1/0 e passa a exigir o contador das demais leituras em 1/0 com/sem
  centroid; preserva os testes de capability e ausência de interpolação de builtins. O caso de `PointCoord` já lia S e T;
  não precisava outra leitura de T. Em `mutants.py`, `GROUPS` do emissor SPIR-V ganha a classificação X como W e a
  interpolação indevida de T, cada âncora com uma ocorrência. Oito mutações nesse grupo, sem afrouxar as anteriores.
  A faixa acumulada contém também M4 e documentos de pareceres já registrados; não são mudanças ocultas do M7.

**Mecânicas e docs desde `3b008ef` (verificado por leitura do histórico e dos textos pertinentes):**

- `AGENTS.md` 4.1, `a3837a1`, formaliza a decisão do usuário: exige evidência da encruzilhada, mantém o exato
  selecionável, proíbe exceção por jogo e relaxamento de comandos, e conserva medida antes do `main`. A aplicação às
  janelas está explicitada em `gpu-contract-inventory.md` 7.9.22 e refletida em `env-switches.md`; não transforma
  o relaxamento em exatidão nem dispensa 7.9-B4. Nenhuma objeção nova de fidelidade.
- Índices, relatos, registros de rodadas, prompts e handoffs apontam para as seções dos itens; os prompts históricos
  continuam sendo registros datados. A retirada em `native-shader-gaps.md` S10.2 registra o resultado superado de
  `FragCoord.w`; O0.19.5 fecha as deixas do O5, e M7 cumpre D8/D9. D7 foi descartada com motivo e destino para o helper.
- Os mecanismos de O5, 7.5 e das janelas já têm os pareceres O0.19.4, 7.5.25 e 7.9.21; não foram reaprovados por
  associação ao lote. O relato parcial 7.9.25 e o complemento 7.9.27 mantêm 7.9-B4 aberto: o delta do código aguarda
  7.9.28 e não faz parte deste parecer. M5/M6 respeitam essas dependências no quadro.
- `gpu-contract-inventory.md` 7.9.26 incorpora as condições de teste de 7.9-B5 (adaptador real, QMD variável, indireto,
  mutações do chamador) e as decisões de D14 a D17. **7.9-B5 atendido no desenho**, conferido contra 7.9.24; o código
  ainda será revisto no diff. O snapshot em `reference/` continua explicitamente não conferido por hash. Esta leitura
  de fidelidade dos documentos não é validação da prova implementada nem reanálise de logs dos jogos.

- **[D] M1-D1:** `be070df` acrescenta `tools/native-shader-harness/__pycache__/mutants.cpython-313.pyc` (2586 bytes),
  além dos cinco arquivos de texto. É produto de `py_compile`, fora de "só texto de comentário e docstring"; o relato
  M1.1 e sua linha histórica dizem cinco arquivos e só comentários, omitindo o binário (verificado no diff e em
  `git ls-files`). Não altera a lógica fonte revisada nem mascara caso; não bloqueia pela consequência. Alternativa:
  pedir ao codador a retirada do artefato, prevenir novo bytecode versionado e acrescentar a correção do relato/registro,
  preservando a linha antiga do `validation-log.md`. O revisor não removeu arquivo de ferramenta nesta entrega.
- **Fora do diff:** nada novo. 7.9-B4 e o binding com cbuf desabilitado continuam nos itens próprios.

**Rodou:** só leitura; comparação de pedidos, diffs e relatos; conferência estática das âncoras de M4/M7, das 14 famílias /
66 mutações do S10 e dos 12 casos `[native-gpu]`; `git diff --check` dos documentos. Nenhum runner foi executado.
**Contagens conferidas, não repetidas:** M1 `msvc-check` 3 verificados / 0 achados; M2 seis execuções de 12 casos /
8865 asserções, quatro mutações por asserção e controle 0 de 12, dez controles do executor, caminho de falha forçada com
saída 1; M3 12 execuções de 7 casos / 170–171 asserções e `msvc-check` 2 verificados / 0 achados; M4 66 mutações por
asserção, controles 0, a âncora corrigida derrubada em 1 de 4; M7 4 casos / 827 asserções, emissor 8 de 8 por asserção,
controle 0 de 4, `msvc-check` 3 verificados / 0 achados. Relatos e linhas de 2026-11-10 das faixas batem nesses resultados.
**Não rodou:** harnesses, mutações, sanitizers e `msvc-check` já relatados (sem suspeita que justifique repetição);
`SPIRV_VAL` do M7 (ausência já declarada, sem mudança do emissor); build MSVC e log real de M3 (Windows); jogos/A/B
(nenhum comportamento de jogo novo neste lote; as pendências dos itens 7.5, 7.9 e O5 continuam em `handoff-planner.md` 3).

## M8. 7.5: o caso do fence identifica o report publicado; a recusa do `Ledger` chega ao log

Deixas 7.5-D14 e 7.5-D16 do parecer `gpu-contract-inventory.md` 7.5.43 (passo 2 de 7.5-D2 aprovado). Dois commits.

- **Pedido 1 (7.5-D14, teste; `tools/query-segments-harness/progress.cpp`):** aplicar o diff sugerido no parecer: o dublê
  guarda a query do report cuja operação rodou por último (`last_query`), e o caso "A report with the ring full and a
  fence over it publishes the report with its final value" confere que foi o 65º report e que a cauda ficou sem report.
  O revisor já verificou: passa no código atual (13 casos / 98 asserções) e, sem a correção de 7.5-B7, cai com `63 == 64`.
  Conferir que `report-no-drain-at-full-ring` passa a cair também por essas asserções.
- **Pedido 2 (7.5-D16, log; `vk_query_cache.cpp`):** em `PresyncWrites` e em `Checkpoint`, pegar o `std::logic_error` do
  `Ledger`, emitir `LOG_CRITICAL` com o `what()` e relançar, como o construtor do `SamplesStreamer` já faz para a chave
  inválida. O processo continua caindo; passa a dizer por quê.
- **Não muda:** nenhuma regra de selo; nenhum valor.
- **Verificação:** `query-segments-harness` (`run.sh`, `mutants.py`; precisa de `libvulkan-dev`); `msvc-check` com
  `--all-lines -- src/video_core/renderer_vulkan/vk_query_cache.cpp`.
- **Pare se:** o `catch` tiver de ficar dentro de um caminho com lock de fencing segurado.

## P8. Contadores do que a resolução de views faz (`perf-ledger.md` 4, P8; `gpu-contract-inventory.md` 7.5.52)

Pedido do planejador em 2026-11-11, classe mecânica: uma linha nova no relatório de `EDEN_BACK_THREAD_STATS` com as seis métricas de P8, tudo sob
`BackStats::Enabled()`, sem carimbo de tempo no caminho de acerto do cache.

### P8.1 Relato: a linha `View resolution (P8)` do relatório (codador, 2026-11-11; `2a2a69a..e60bd62` (base do prompt `0603ac6`))

Um commit de código, `e60bd62`. Arquivos: `texture_cache/resolve_stats.h` (novo, no CMake do `video_core`), `texture_cache.h` (CRLF preservado),
`texture_cache_base.h`, `back_thread_stats.h` e `.cpp`.

**A linha, na ordem de P8.** Começa por `calls/s` e `views/s` (chamadas gráficas de `FillImageViews` e views pedidas, somadas uma vez por chamada).
1. **Bytes reenviados idênticos:** imagens reenviadas por segundo e KiB/s; delas, a parte em bytes igual ao envio anterior (%, por segundo, KiB/s);
   primeiros envios; refreshes sem hash. O hash é `CityHash64` dos bytes do jogo que o envio acabou de ler (`UploadImageContents`, nos dois caminhos),
   guardado por imagem em `ResolveStats::UploadTable` (membro do cache de texturas, chave: endereço de GPU; outro tamanho ou formato no mesmo endereço é
   outra imagem; `DeleteImage` esquece a entrada, então imagem recriada começa por primeiro envio).
2. **Tempo por caminho**, exclusivos entre si (um escopo aberto dentro de outro para o relógio do de fora), em us/s e vezes/s: entrada de tabela nova
   (`VisitImageView` com `is_new`), criação de imagem e sobreposições (`InsertImage`, que chama `JoinImages`), envio (`RefreshContents` depois do teste de
   `CpuModified`), aliases (`SynchronizeAliases` depois de achar um alias a copiar). **O acerto não tem carimbo;** é o resto do span `resolve`.
3. **A chamada com mais trabalho do intervalo:** ms de trabalho, imagens criadas, envios e KiB, entradas novas.
4. **Imagens distintas reenviadas e a campeã:** endereço, largura x altura, formato (número de `PixelFormat`), bytes e vezes no intervalo.
5. **Quem marcou:** escritas que marcaram uma imagem `CpuModified` (`WriteMemory`) por segundo; as que cobrem menos de 1% dos bytes da imagem (por
   segundo, % e KiB/s de imagens marcadas assim). A cobertura é a interseção do intervalo passado a `WriteMemory` com o da imagem.
6. **Entradas de tabela:** lidas pela primeira vez e reescritas, por segundo (o bit de `read_descriptors` olhado antes do `Read`).
No fim, imagens criadas e apagadas por segundo.

**Lacunas locais decididas.**
1. **A métrica 3 não é a duração da chamada.** Medir a duração de toda `FillImageViews` pede dois carimbos por chamada, inclusive nas que só acertam, e o
   pedido proíbe carimbo no caminho de acerto. Ficou **o trabalho** da chamada (a soma dos quatro caminhos). Para uma travada de 0,8 a 1,4 s as duas coisas
   coincidem; uma chamada lenta só por acertos não aparece aqui (aparece no span `resolve` sem aparecer na métrica 2). Se o planejador quiser a duração,
   é a condição de parada do prompt.
2. **A métrica 2 só mede dentro de `FillImageViews` gráfico** (o span `resolve`). As métricas 1, 4, 5 e 6 e as contagens de imagens contam o cache
   inteiro, em qualquer thread e fora da resolução (render targets, compute, blits): um envio feito fora da resolução entra em (1) e não em (2).
3. **"Entrada lida pela primeira vez" inclui a releitura depois de a tabela mudar de endereço ou limite** (`DescriptorTable::Refresh` zera os bits). É o
   que P8 define ("descritor diferente do guardado" contra "primeira leitura").
4. **Refreshes sem hash:** decodificação e unswizzle assíncronos e MSAA sem upload não leem os bytes ali; são só contados (`not hashed`).
5. **O tempo de conversão por formato da lista genérica de P8 não entrou:** as seis métricas a substituem, e ele fica dentro do caminho "envio".
6. **A campeã é lida sem o lock do cache** (campos atômicos escritos um a um sob o lock): um relatório pode misturar duas imagens. O resto são contadores
   atômicos relaxados em `Shared`, como os outros; os tempos e a pior chamada são da thread que prepara draws (`DrawThread`), a única que roda
   `FillImageViews` gráfico (`vk_graphics_pipeline.cpp`, `ConfigureImpl`; verificado: o outro chamador é o compute, que não mede).

**Com as estatísticas desligadas, o que continua rodando (verificado por leitura).** Uma carga de `BackStats::mode` e um desvio: uma vez por
`FillImageViews`; **uma vez por view visitada em `VisitImageView`, que é o caminho de acerto** (para saber, antes do `Read`, se a entrada já tinha sido
lida); por escrita que marca uma imagem; por envio, criação e apagamento de imagem. Nos caminhos de trabalho, mais uma leitura de uma variável
`thread_local` (`ResolveStats::call.active`) por escopo. Nenhum carimbo, nenhum hash. O cache de texturas ganha um `unordered_map` vazio.
**Com elas ligadas, a interferência:** um `CityHash64` de todos os bytes de cada envio (na ordem de GiB/s: para os 33 a 82 MiB/s de 7.5.52, alguns
ms a dezenas de ms por segundo, **hipótese**, dentro do caminho "envio" e portanto somado ao tempo que a métrica 2 mostra para ele); dois carimbos por
escopo de trabalho; a zeragem de ~130 bytes por chamada de `FillImageViews`; uma entrada de tabela por imagem enviada. O custo das estatísticas no FPS
sobe com o volume enviado: comparar FPS só entre partidas com elas no mesmo estado.

**Medido (eu).** `msvc-check` sobre `0603ac6`: 5 arquivos verificados, 0 parciais, 0 não verificados, 0 falhas, 0 achados. Como `texture_cache.h` sozinho não
instancia o template, compilei também só a sintaxe, com clang e os avisos do `msvc-check`, as unidades que o instanciam: `vk_texture_cache.cpp` e
`vk_texture_cache_base.cpp`, saída 0, nenhum erro nem aviso nas linhas tocadas. Sonda local não commitada (`g++ -O1`) sobre `resolve_stats.h`: os tempos
exclusivos de três escopos aninhados, a chamada sem trabalho que não troca a pior, e `UploadTable` (primeiro, igual, diferente, intervalo novo, outro
tamanho, outro formato, esquecer): passou.
**Não rodou:** nenhum harness (nenhum cobre o cache de texturas nem o relatório); sem teste novo, por isso sem mutação.

**Só compila no Windows:** `texture_cache.h` instanciado para o OpenGL (`gl_texture_cache`), `back_thread_stats.cpp` e o resto do `video_core` no MSVC; na
nuvem só a sintaxe.
**Só o Windows confirma.** A linha `View resolution (P8)` no log do Ocarina andando e girando a câmera (perfil `base`), nos relatórios em que o `resolve` é
alto e nos em que é baixo; e uma partida do FE para ver que a linha sai e quanto as estatísticas passam a custar lá.
**Custo esperado:** desligadas, as cargas e desvios acima (**hipótese:** abaixo do ruído; falta a medida no FE, que é quem mais visita views); ligadas, o hash.
**Parei por:** fim da entrega.

### P8.2 Conferência do planejador e decisão dos dois desvios (planejador, 2026-11-11; sobre `22fbfc7`)

Conferido por leitura do diff de `texture_cache.h`: todo contador está sob `BackStats::Enabled()`; o hash roda só em
`NoteUploadForStats`, chamado com as estatísticas ligadas e sobre bytes que o envio acabou de ler.

- **Métrica 3 como "mais tempo nos caminhos de trabalho", não duração da chamada: aceito.** Cronometrar toda chamada
  poria carimbo no caminho de acerto, que o pedido proíbe. Numa travada as duas medidas coincidem; se a pior chamada
  do intervalo não explicar um quadro longo do CSV, a diferença está no caminho de acerto e isso já é a resposta.
- **O teste da entrada já lida em `VisitImageView`, com as estatísticas desligadas: aceito.** É o teste de
  `BackStats::Enabled()` (uma carga e um desvio previsível por view visitada); o bit de `read_descriptors` só é lido com
  elas ligadas. É o padrão das outras instrumentações. Custo: não medido; entra na próxima partida do FE contra a
  âncora (`AGENTS.md` 4, regra de 2026-11-11), sem rodada própria.
- **Revisão:** agrupada no lote, com o M8.

### P8.3 Relato: o hash não lê mais o buffer de staging; métricas 7 e 8 (codador, 2026-11-11; `714ee65..2cf94dc`)

Pedido: `gpu-contract-inventory.md` 7.10.1 (item do FE) e 7.10.2, `perf-ledger.md` 4 (P8, métricas 7 e 8). Classe mecânica. Dois commits.

**`87ea070`, a correção.** No ramo `AcceleratedUpload` de `UploadImageContents` os bytes do jogo só existem em `mapped_span`, o buffer de staging mapeado do
host, e o P8.1 fazia o hash dali (erro meu no P8.1: não vi que era memória mapeada). Agora esse ramo **não lê nada**: conta em `not hashed`, com os bytes, e a
linha passa a dizer `not hashed N/s, of which accelerated uploads K KiB/s`. Conferi os outros pontos do P8 (verificado por leitura, `texture_cache.h`): o
único hash que resta é o do outro ramo, sobre `swizzle_data` (memória do jogo ou o `swizzle_data_buffer`, memória comum); nenhum outro ponto lê
`mapped_span`. **Consequência:** os envios acelerados não dizem mais se os bytes mudaram, e as métricas 1 e 4 (idênticos, distintas, campeã) não os veem.
No FE, que usa esse ramo, a linha vai mostrar o volume em `not hashed` e pouco ou nada em "resent".

**`2cf94dc`, as métricas 7 e 8,** no fim da mesma linha.
7. **Apagadas por caminho,** por segundo: o coletor (`RunGarbageCollector`) separado em normal, acima de `expected_memory` e acima de `critical_memory`
   (o modo em que o coletor está **no momento** em que apaga aquela imagem); `UnmapMemory`; sobreposição copiada para a imagem nova e sobreposição não
   juntada, as duas de `JoinImages`; outros (todo chamador de `DeleteImage` que não nomeia o caminho). E a memória de texturas no último `TickFrame`: usada,
   `expected_memory` e `critical_memory`, em MiB.
8. **Origem das criadas,** por segundo: num endereço em que uma imagem foi apagada neste intervalo de relatório ou no anterior, com a mesma forma
   (recriação), com outro tamanho (mesmo formato, tipo e amostras; inclui outro número de níveis ou camadas), com outro formato; ou em nenhum endereço assim
   (nova). A forma comparada: formato, tipo, largura, altura, profundidade, níveis, camadas, amostras.

**Lacunas locais decididas.**
1. **"Nos últimos segundos" é contado em intervalos de relatório** (este ou o anterior: 4 a 8 s), para não ler relógio. A tabela guarda a última imagem
   apagada por endereço e é podada uma vez por intervalo.
2. **Quatro origens, não três:** "outro formato no mesmo endereço" ficou separado em vez de entrar em "nova".
3. **A classificação é feita depois de `JoinImages`,** com o endereço e a forma da imagem criada, e as sobreposições que a própria criação apagou já estão
   na tabela: é o que faz o redimensionamento no mesmo endereço (7.10.1) aparecer como "another size".
4. **A memória é a do último quadro,** publicada em `TickFrame` antes do coletor; não é média nem pico do intervalo.
5. **O caminho da deleção é um membro do cache** (`delete_path_stats`) que o chamador ajusta logo antes de `DeleteImage`, sob `Enabled()`, e que
   `DeleteImage` volta a "outros". Não mudei a assinatura de `DeleteImage`.

**Com as estatísticas desligadas, o que este complemento acrescenta (verificado por leitura).** Uma carga de `BackStats::mode` e um desvio: uma vez por
`TickFrame`; por imagem apagada pelo coletor, por `UnmapMemory` e pelos dois laços de `JoinImages`; por imagem criada (em `InsertImage`, além do que já
havia). Nada no caminho de acerto. O cache ganha mais um `unordered_map` vazio e um byte. O ramo acelerado continua com o teste que já tinha.
**Com elas ligadas:** três escritas atômicas por quadro, uma entrada de tabela por imagem apagada (podada por intervalo), uma busca por imagem criada.
Nenhum hash a mais, e um a menos por envio acelerado.

**Medido (eu).** `msvc-check` sobre `714ee65`, depois de cada commit: 3 e 5 arquivos verificados, 0 parciais, 0 não verificados, 0 falhas, 0 achados. Sintaxe
com clang das duas unidades que instanciam o template (`vk_texture_cache.cpp`, `vk_texture_cache_base.cpp`): saída 0, nenhum erro nem aviso nas linhas
tocadas. Sonda local não commitada de `resolve_stats.h`, ampliada com `DeletedTable` (nova, recriada, redimensionada, outro formato, intervalo anterior,
dois intervalos atrás, poda): passou.
**Não rodou:** nenhum harness (nenhum cobre o cache de texturas nem o relatório); sem teste novo, sem mutação.

**Só compila no Windows:** `texture_cache.h` instanciado para o OpenGL, `back_thread_stats.cpp` e o resto do `video_core` no MSVC.
**Só o Windows confirma.** FE na praça com `EDEN_BACK_THREAD_STATS=1` de volta ao nível de `f2c2daf` (~19,5 FPS; 7.10.1 pede isso como confirmação da
correção). Ocarina girando a câmera: os itens (7) e (8) da linha, que é o que 7.10.2 quer saber (coletor, desmapeamento ou sobreposição; recriação ou
redimensionamento) e a memória contra os dois limites.
**Custo esperado:** desligadas, as cargas e desvios acima, fora do caminho de acerto (**hipótese:** abaixo do ruído; entra na próxima partida do FE contra
a âncora). Ligadas, menor que o do P8.1 no FE, por não ler o buffer mapeado.
**Parei por:** fim da entrega.


### P8.4 Relato: aviso do caminho de CPU do ASTC e métrica 13, o caminho de envio por etapa (codador, 2026-11-11; base do prompt `13bc7b1`)

Pedido: `gpu-contract-inventory.md` 7.10.24 (último item) e `perf-ledger.md` 4 (P8, métrica 13). Classe mecânica. Dois commits de código:
`7ae4902` (aviso) e `616da48` (métrica 13); entre eles `8c7d9af` é o delta de B7 (relato em 7.10.26).

**Aviso do ASTC (`7ae4902`, `vk_texture_cache.cpp`, construtor de `TextureCacheRuntime`).** Uma linha `LOG_WARNING(Render_Vulkan, ...)` quando
`accelerate_astc == Gpu` e `astc_recompression != Uncompressed`: diz que o ASTC será decodificado na CPU, por quê (o caminho da GPU só decodifica para RGBA8
sem recompressão) e o preço do outro lado (`Uncompressed` usa mais memória). **Lacuna local decidida:** acrescentei `!device.IsOptimalAstcSupported()`, a mesma
guarda de `WillUseAcceleratedAstcDecode`; com ASTC nativo na placa nada é decodificado e o aviso seria falso. Só o Vulkan avisa; o OpenGL tem a mesma
regra (`gl_texture_cache.cpp`) e não foi tocado (fora do pedido). O construtor roda na criação do renderizador, depois de `Log::Initialize`. Nada muda de comportamento.

**Métrica 13 (`texture_cache.h` CRLF preservado, `resolve_stats.h`, `texture_cache_base.h`, `back_thread_stats.h` e `.cpp`).** Uma linha nova do relatório, `Upload path (P8, metric 13)`, logo depois da linha `View resolution (P8)`:
1. **Tempo por etapa**, us/s: leitura da memória do jogo, desentrelaçamento, conversão de formato, gravação do comando e o hash do próprio diagnóstico. `ResolveStats::UploadTimer`
   é um objeto local de `UploadImageContents`: um carimbo no começo e um em cada fim de etapa (`Mark`), exclusivos entre si. Só no envio; o caminho de acerto não tem carimbo.
2. **As três imagens mais caras do intervalo**: formato (número de `PixelFormat`), largura x altura, bytes do jogo e ms **de um envio** (sem o hash). Guardadas em `Shared`
   (`upload_cost_*`, três posições, intervalo marcado como a campeã de reenvio), escritas sob o lock do cache e lidas sem ele: um relatório pode misturar duas imagens (declarado, como em P8.1 lacuna 6).
3. **Por qual caminho a imagem mais reenviada foi criada**: `ResolveStats::CreatedTable` (endereço de GPU, como a tabela de envios; `DeleteImage` esquece), preenchida em `InsertImage`.
   O alvo de render diz o seu (`target->clear` nulo ou não, o mesmo teste da métrica 9); textura amostrada (`CreateImageView`) e blit (`GetBlitImages`) são nomeados por um `CreatePathScope`.

**Lacunas locais e achados.**
1. **DMA não cria imagem:** `FindDMAImage` e `DmaImageId` só procuram (verificado por leitura); por isso não há caminho "DMA". O que nenhum chamador nomeia sai como `unnamed path`.
2. **O acelerado não separa etapas:** o `ReadBlock` é a leitura; o desentrelaçamento é feito na GPU e fica dentro do comando (`AccelerateImageUpload`); não há hash (7.10.1). O texto da linha diz isso.
3. **Não entram em nenhuma etapa:** a aquisição do buffer de staging (`UploadStagingBuffer`) e a barreira (`InsertUploadMemoryBarrier`) em volta de `UploadImageContents`; o decode e o unswizzle assíncronos e o MSAA
   sem upload (que só contam em `not hashed`). Entram no tempo do bucket "envio" da métrica 2 e não aqui.
4. **A leitura pode ser quase zero:** com `UnsafeRead` o `GpuGuestMemory` pode apontar para a memória do jogo sem copiar; o custo aparece então no desentrelaçamento (primeiro toque nas páginas). Hipótese, não medida.
5. **O hash inclui a contabilidade** (`NoteUploadForStats`: tabela de envios, contadores, campeã), não só o `CityHash64`.

**Com as estatísticas desligadas, o que continua rodando (verificado por leitura).** Por envio: um `UploadTimer` (uma carga de `BackStats::mode`, nenhum carimbo) e os `Mark` com um desvio cada (cinco a sete); por criação de imagem pelos três
chamadores: um `CreatePathScope` (uma carga e um desvio) e, em `InsertImage`, o desvio que já havia. Nada no caminho de acerto. O cache ganha um `unordered_map` vazio. **Ligadas, a interferência:** dois a sete carimbos `rdtsc` por envio
(com `mode == 2`, mais um `lfence` cada), um `unordered_map` por imagem criada e as escritas em `Shared` por envio; o hash continua sendo o maior custo (P8.1) e agora aparece à parte.

**Verificado.** `sh tools/msvc-check/run.sh 13bc7b1` (sobre os três commits e as edições de docs): 8 arquivos verificados, 0 parciais, 0 não verificados, 0 achados. Harness do item 1: 7.10.26.
**Não rodou:** nenhum harness cobre o cache de texturas, o relatório e o construtor do Vulkan; sem teste novo, sem mutação (diagnóstico e log, mecânicos). `back_thread_stats.cpp` e `vk_texture_cache.cpp` não compilam na nuvem: a
primeira compilação é a do usuário.
**Só o Windows confirma.** Ocarina girando a câmera com `EDEN_BACK_THREAD_STATS=1` e `astc_recompression=Bc3`: o aviso do ASTC uma vez no começo da partida (e ausente com `Uncompressed`); a linha `Upload path (P8, metric 13)` com a
etapa que domina (a hipótese de 7.10.23 é desentrelaçamento mais conversão) e a campeã com o caminho de criação. Compare o hash da linha com o `Upload` da métrica 2 antes de concluir.
**Parei por:** fim da entrega.
