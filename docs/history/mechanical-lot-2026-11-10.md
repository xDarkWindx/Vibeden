# Lote mecânico de 2026-11-10 (pedidos para agentes de menor custo)

Decisão do usuário (2026-11-10): trabalho mecânico vai para agentes mais baratos; ele leva o prompt. Cada item abaixo é um
pedido fechado, independente dos outros, um commit cada. Quem executa é **codador** (`AGENTS.md` 2): lê o `AGENTS.md` inteiro,
faz só o item, verifica, relata e para. Revisão: agrupada, no fim do lote. Estados dos itens: quadro abaixo
(`handoff-template.md` 2).

| # | Item | Classe | Estado |
| --- | --- | --- | --- |
| M1 | citações de doc em comentários de código que apontam para seções movidas | mecânica | `entregue` |
| M2 | `tools/qmd-harness`: `run.sh` e README | mecânica | `entregue` |
| M3 | linha de log antes de lançar por chave de ambiente inválida | mecânica | `entregue` |
| M4 | âncora `gather-half-order-swapped` com zero ocorrências | localizada | `entregue` |
| M5 | apagar as chaves de teto da E1-C | mecânica | `parado`; só depois da rodada do Windows das janelas (`gpu-contract-inventory.md` 7.9.20) |
| M6 | janelas do 7.9: contar as sincronizações puladas e corrigir o comentário de várias faixas | localizada (ganhou teste e mutação) | `desenho fechado`; espera `gpu-contract-inventory.md` 7.9.27 |
| M7 | O5: comentário com o grau certo; `PositionX` e `PointSpriteT` no teste | localizada | `entregue` |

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

## M5. Apagar as chaves de teto da E1-C (**só depois da rodada do Windows das janelas**)

- **Pedido:** remover `EDEN_NATIVE_SSBO_READ_CAP_MIB` e `EDEN_NATIVE_SSBO_WRITE_CAP_MIB`: `CapNativeStorageSize`, os dois
  campos de teto de `NativeStorageCaps`, os contadores `native_ssbo_*_cap_cuts`, o trecho do relatório, os nomes em
  `kObservedNames`, a linha de `env-switches.md`, os casos e mutações que só existem por elas
  (`native_shader.cpp`, `storage_caps_mutants.py`, `tools/storage-cache-harness`). As chaves de **janela** ficam.
- **Verificação:** `ir_suite.sh '[storage-ranges]'`, `storage_caps_mutants.py`, `storage-cache-harness` (`run.sh` e
  `mutants.py`), `policy-harness/run.sh`, `msvc-check` com as unidades do Vulkan.
- **Pare se:** o planejador ainda não tiver marcado este item como liberado no quadro acima.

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
