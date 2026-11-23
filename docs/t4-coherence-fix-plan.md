# T4: corrigir a aplicação de escritas seguradas sobre bytes da GPU (rascunho do planejador)

**Resumo normativo (2026-11-07).**
- O problema B (o upload de bloco segurado sobrescreve bytes que só a GPU escreveu) foi mitigado pelo O1: o grão
  segurado de 4 B é o padrão desde `bb19cfd`, e `EDEN_DIRTY_GRAIN=64` volta ao legado.
- A mitigação vale para escritas alinhadas a 4 B em endereço e tamanho; o G residual (menor que 4 B ou desalinhado)
  continua, documentado nos casos `[!shouldfail]`.
- T4.0 e T4.1 (`UsageTracker`) estão sempre ligados (seção 9).
- T4.2 (teste de integração, seção 10) e T4.3 (conserto M1/M2, seção 11): marcos vencidos em 2026-11-07, com MSVC
  `tests.exe "[upload-reorder]"` (87 casos em `61c20f6`) e A/B FE+Bananza sem regressão demonstrada. Pareceres em
  10.9 e 11.7. Abertos do T4.3: H1-b (T4.3b, 11.5.5) e o resíduo de storage (11.5.1).
- Abertos: A (download antigo sobre escrita mais nova), M (aviso antes do `memcpy`) e o custo do escritor medido em
  tempo.
- As medições do O1 estão em `history/planner-2026-11.md` 4.1.
- **No registro `history/t4-coherence-fix-plan-record.md` desde 2026-11-23:** as opções e revisões (3, 5, 7, 8), 9.2 e
  9.5, todo o T4.2 (10, com o parecer 10.9) e as partes do desenho do T4.3 já implementadas (11.1 a 11.4, 11.5.2 a
  11.5.4, 11.5.6 a 11.5.11). Ficam o problema e o contrato (1, 2, 4, 6, 9), os abertos do T4.3 (11.5.1, 11.5.5), o último
  relato (11.6) e o último parecer (11.7).

Estado original, mantido como histórico: **Estado: rascunho revisado (seção 8, revisão 1), sem código. O1 é candidata a mitigação, não correção completa de G.** Escrito em 2026-11-06 sobre `975a068`. Graus de certeza como nos
outros docs: **verificado** (lido no código, com `arquivo:linha`), **medido** (de quem), **hipótese**. Caminhos
relativos a `src/`.

## 1. O problema (problema B)

**Mecanismo (verificado).**
1. Uma escrita da CPU numa região que a GPU modificou é **segurada**: `OnCPUWrite` devolve `true` quando
   `IsRegionGpuModified` (`video_core/buffer_cache/buffer_cache.h:178-182`), e o escritor só faz o `Collect`
   (`core/memory.cpp`, `HandleRasterizerWrite`).
2. O `GPUDirtyMemoryManager` guarda cada escrita como `TransformAddress{u32 address, u32 mask}`, num atômico de 8 B: uma
   transformação de 2 KiB com um bit por bloco de 64 B (`core/gpu_dirty_memory_manager.h:213-224`). A posição exata da
   escrita dentro do bloco se perde.
3. Na aplicação, `CachedWriteMemory` lê do guest a faixa inteira dos blocos (`buffer_cache.h:159-162`).
   `InlineMemoryImplementation` subtrai a faixa de `gpu_modified_ranges` e sobe esses bytes para o buffer do host
   (`:2116-2136`).
4. Em Switch 2 (`!AsyncBufferDownloads()`) só se baixa o que a CPU leu. Os bytes que só a GPU escreveu, vizinhos da
   escrita dentro do mesmo bloco, não estão no guest, e a aplicação os sobrescreve com o valor velho do guest.

**Evidência (medido pelo usuário; `docs/list-diag-design.md` 8.6, com a interpretação da revisão 7).** O `blkcmp`
compara os bytes antigos da GPU com o payload que os substituiu, nas faixas afirmadas:
- FE: 6 de 193 e 4 de 188 faixas com diferença.
- Bananza: 4 de 65 faixas com diferença.
- Formatos: no FE, floats próximos (0,42512 contra 0,41862); nos dois jogos, zeros onde a GPU tinha dado.

Isso vale para a execução instrumentada; a confirmação sem `Finish` extra está na seção 5.

## 2. O que o T4 precisa garantir (contrato de memória, `architecture-plan.md` 2.2)

**C1.** A aplicação de uma escrita segurada só muda no host os bytes que a CPU escreveu.

**C2.** Os bytes que a CPU escreveu chegam ao host antes de qualquer consumidor posterior da GPU, como hoje. **Escopo
(revisão 1):** a garantia de G supõe payload válido, escrita concluída (M) e nenhuma sobrescrita por um download antigo
(A). Enquanto A e M estiverem abertos, o T4 não garante C2 de forma geral.

**C3.** Escrita que a CPU nunca fez não aparece no host, nem com valor velho nem com zero.

**O T4 não trata, e não pode dizer que trata, três problemas vizinhos (revisão da rodada 4):**

| | Problema | Onde está | Por que o T4 não o resolve |
| --- | --- | --- | --- |
| G | Granularidade de 64 B cobrindo bytes vizinhos | este doc | é o alvo do T4 |
| A | Download antigo publicado sobre uma escrita da CPU ainda não aplicada aos caches | `gpu-contract-inventory.md` 7.1, `list-diag-design.md` 4 | ordem entre pop e aplicação; uma máscara exata não muda essa ordem |
| M | Aviso publicado antes de o `memcpy` terminar | `list-diag-design.md` 3.5 | o `Collect` vem antes do `memcpy` do chamador; uma aplicação no meio sobe bytes velhos |

Guardar posições exatas resolve **G**. Sozinho, não resolve publicação (M), conclusão da escrita (M) nem ordem com
downloads (A).

## 4. Medições antes de escolher o grão (baratas, só com as estatísticas)

Um contador no `BackStats`, no mesmo ponto da contagem do D1 (`core/memory.cpp`, antes de `CollectNotice`). Para os
pedaços segurados, conta tamanho e alinhamento:
- quantos estão alinhados e são múltiplos de 4 B e de 8 B;
- quantos são menores que 4 B;
- quantos **pedaços** do `CollectT` cada grão produziria: com transformação `T = 32 × grão`,
  `pedaços = 1 + ((address % T) + size - 1) / T` para tamanho positivo (revisão 1);
- quantos **grãos** cada escrita toca, que é outro custo (as faixas do `Gather` e da junção).

Isso **dimensiona as escritas fora da garantia de O1** (as não alinhadas ao grão) e o custo estimado em pedaços e grãos. Não
mede quantos bytes vizinhos têm dados da GPU divergentes, nem quantos seriam perdidos de fato (revisão 4). Especificação
(revisão 4):
- denominadores: o total de pedaços segurados e de bytes, por fonte;
- o alinhamento de **endereço e tamanho** a 4 B e a 8 B, em categorias que se sobrepõem;
- a **linha de base de 64 B** (pedaços e blocos de hoje), para comparar o aumento;
- tamanho zero tratado antes das fórmulas;
- só com as estatísticas, no relatório de 4 s, para que a carga e a cena estável se separem pelo horário. Também dá para ver se os grandes vêm de
`WriteBlock`, que o contador por fonte do D1 já separa.

### 4.1 Resultado (rodada 6, 2026-11-06; FE no lugar de sempre, sem diagnóstico, build `80fa234`)

Medido pelo usuário, uma rodada. A carga e a cena se separam pelo horário: a cena começa aos 34 s, o primeiro relatório
acima de 40 mil draws/s.

| | Carga (24-30 s) | Cena estável (42-54 s) |
| --- | --- | --- |
| Pedaços segurados | ~50-60 mil/s, ~6,5 B cada | ~1 milhão/s, ~4,7 B cada |
| Fonte | 100% `Write<T>` | 100% `Write<T>` (sem `WriteBlock`, `ZeroBlock` ou operação de cache) |
| Menores que 4 B | 0,12-0,19% | 0,02% |
| Endereço **e** tamanho alinhados a 4 B | 99,8-99,9% | **~100%** (o relatório arredonda para 100,0%) |
| Endereço e tamanho alinhados a 8 B | 60-66% | **17-18%** (~41% só o endereço alinhado, ~41% nenhum dos dois) |
| Pedaços do `CollectT` por escrita (grão 4, grão 8, base de 64 B) | 1,000 / 1,000 / 1,000 | 1,000 / 1,000 / 1,000 |
| Grãos tocados por escrita (grão 4 / 8 / 64 B) | 1,60-1,66 / 1,00 / 1,00 | 1,17-1,18 / 1,00 / 1,00 |

**Leitura:**
- **Grão de 4 B:** cobre na garantia de O1 praticamente todas as escritas seguradas do FE, ~100% na cena (menos as 0,02%
  menores que 4 B) e ~99,7-99,8% na carga. Ficam de fora as menores que 4 B e as desalinhadas, 0,2-0,3% na carga, que é onde o `blkcmp` viu o B
  (`list-diag-design.md` 8.7).
- **Grão de 8 B:** não serve. Cerca de 40% das escritas da cena (4 B em endereço `4 mod 8`) arrastariam 4 bytes vizinhos.
- **Custo no escritor (corrigido, revisão 5):** nenhuma escrita vira mais de um pedaço do `CollectT`, mas isso **não** quer
  dizer custo zero. Com transformação de 128 B em vez de 2 KiB, escritas vizinhas caem mais vezes em transformações
  diferentes. Duas células adjacentes de 4 B podem ficar em transformações diferentes. Isso aumenta as trocas de
  transformação, as tomadas do `guard`, as inserções em `back_buffer` e as tentativas de CAS.
- **Custo na aplicação:** escritas não adjacentes no mesmo bloco de 64 B deixam de ser uma faixa só, e o `Gather`, a junção
  por página e o `OnCachedWrites` recebem mais faixas (**hipótese**; até 16 por bloco).
- **Os dois custos entram no aceite**, medidos no emulador: o desempenho total e as faixas por lote.
- **Residual:** a frequência pequena das escritas fora da garantia não mostra que o efeito delas seja pequeno.
- **Limites:** é um jogo e uma rodada. Isto dimensiona as escritas fora da garantia de O1; não mede quantos vizinhos
  divergentes elas teriam (revisão 4).

**Bananza (rodada 7, mesmo build, uma rodada; medido pelo usuário).** A emulação do jogo não está completa: carrega, mostra
as cutscenes e entra na caverna. O usuário ficou ~26 s dentro da caverna, andando e apertando botões. A cena começa aos
~53 s.

| | Carga (32-40 s) | Caverna (57-77 s) |
| --- | --- | --- |
| Pedaços segurados | ~2-28 mil/s, ~4 B cada | **~1,6-1,8 milhão/s, ~8 B cada** |
| Fonte | 100% `Write<T>` | 100% `Write<T>` |
| Menores que 4 B | 0,00% | 0,04% |
| Endereço e tamanho alinhados a 4 B | 100,0% | 100,0% |
| Endereço e tamanho alinhados a 8 B | 6,6% | 99,0-99,2% |
| Pedaços do `CollectT` por escrita (grão 4 / 8 / 64 B) | 1,000 / 1,000 / 1,000 | 1,000 / 1,000 / 1,000 |
| Grãos de 4 B tocados por escrita | 1,07 | 1,99 (escritas de 8 B: dois grãos contíguos) |

**Nos dois jogos:**
- 100% das escritas seguradas vêm de `Write<T>`.
- Praticamente todas são alinhadas a 4 B, e as menores que 4 B não passam de 0,2% (FE na carga) e ficam em 0,02-0,04% na
  cena.
- O alinhamento a 8 B varia por jogo e por fase: 17% na cena do FE, 99% na caverna do Bananza, 6,6% na carga do Bananza.

**Conclusão para a escolha:** o grão de 4 B põe ~99,7% a ~100% das escritas seguradas dos dois jogos na garantia de O1, sem
dividir nenhuma em mais pedaços; o custo do escritor (trocas de transformação e `guard`) continua a medir. As escritas de
8 B do Bananza tocam dois grãos contíguos, que continuam numa faixa só **se** caírem na mesma transformação de 128 B. O de 8 B
fica descartado pelo FE. Isto continua dimensionando, não medindo perda, e são dois jogos com uma rodada cada.

## 6. Critérios de aceite do T4 (a detalhar com o desenho escolhido)

- **Aceite principal: a reprodução dirigida.** Dentro do escopo garantido (escritas alinhadas ao grão, no caso de O1),
  o host mantém os bytes da GPU vizinhos à escrita, e as escritas da CPU chegam inteiras.
  **Estado (O1 de 4 B, harness):** o cenário PRINCIPAL (`[40, 44)`, GPU divergente em `[0, 32)`) e o residual de 4 B **alinhado**
  (`[40, 44)` com GPU divergente também em `[40, 48)`, caso novo) cumprem o C1 com o grão de 4 B, e os casos correspondentes
  perderam o `[!shouldfail]`. Caso a caso:
  - `t4 [a]` principal, 64 B: igual (o `Gather` dá `[0,64)`, o host perde `[0,32)`).
  - `t4 [b]` principal: **dividido em dois**. Com 64 B (o padrão) continua `[!shouldfail]`: o defeito do padrão segue
    demonstrado. Com 4 B (`t4 [a4]`, `t4 [b4]`) o `Gather` dá `[40, 44)`, o host guarda `[0, 32)` e recebe `[40, 44)`: C1 cumprido,
    sem a tag.
  - `t4 [a]` residual (`[41,45)` e 1 B em 41), 64 B: igual (a preparação do defeito de hoje).
  - `t4 [b]` residual, escrita desalinhada `[41, 45)` e de 1 B em 41, com GPU divergente em `[40, 48)`: **continuam
    `[!shouldfail]` com o grão de 4 B** (`t4 [b4]`); `t4 [a4]` descreve o que levam (`[40, 48)` e `[40, 44)`). É o residual de O1.
  - novo: `t4 [b4]` residual, 4 B alinhado em `[40, 44)`: C1 cumprido, e `[44, 48)` guarda os bytes da GPU.
  - o teste das duas sequências de bits na mesma transformação roda nos dois grãos (e uma terceira sequência, e o bit 31); com a
    condição do laço no tamanho do grão em bytes (o defeito da revisão 1) ele falha com 4 B.
- **Harness do gerenciador (D1, T3a.1):** equivalência das saídas do `Gather` com o grão novo (feita: mesma cobertura em bytes
  para escritas alinhadas a 64 B; com 4 B a cobertura contém os bytes escritos e fica dentro da de 64 B); bordas de 128 B e de
  2 KiB (faixa exata, cruzando, terminando na borda); o endereço `0xffffffff` de 128 B; o contador do escritor. A bateria do
  protocolo dos lotes, P0, ABA e cobertura roda com os **dois** grãos (`run.sh`): os testes que tratam de blocos de 64 B
  arredondam a escrita ao bloco com o grão de 4 B (a diferença é a transformação de 128 B, que o protocolo tem de aguentar), e os
  que têm um grão como assunto o fixam explicitamente.
- **Nos jogos:**
  - `blkcmp` (síncrono e assíncrono) com **menos** diferenças nas faixas afirmadas. Ausência de diferenças **não** é
    requisito: A, M, escritas concorrentes e os limites da observação continuam existindo (revisão 1);
  - custo dentro do orçamento (`architecture-plan.md` 12.1), medido como em 7.4.1, **com** o custo do escritor (trocas de
    transformação) e as faixas por lote.
- **Declarado:** G residual, A e M continuam em aberto.

## 9. T4.1: o `UsageTracker` conservador e sem UB (desenho; sem código)

**Estado: implementado (commit B do T4.1); a chave temporária `EDEN_USAGE_TRACKER_OLD=1` foi removida em `d5e7158` (revisão 4), e o rastreador novo é o único; o texto abaixo descreve o que foi implementado, com os ajustes da revisão 3 (o que fala da chave é histórico).** Escrito sobre `36b19ff`. Pré-requisito de O1 (revisão 1, item 2) e do `blkcmp` assíncrono
(`list-diag-design.md` 3.8.9, ponto 2). Números de linha de `video_core/buffer_cache/usage_tracker.h`, salvo dito.

### 9.1 O contrato

O rastreador guarda **um bit por bloco de 64 B** (`BUFFER_BYTES_PER_BITSHIFT = 6`, `:21`) em palavras de 64 bits, **uma palavra por
4 KiB** (`BUFFER_PAGE_SHIFT = 12`, `:22`). Para toda faixa `[offset, offset + size)` com `size > 0`, o **bloco tocado** é todo
bloco de 64 B que contém ao menos um byte da faixa: do bloco `offset >> 6` ao bloco `(offset + size - 1) >> 6`.

- **T-1 (marcar):** `Track(offset, size)` marca **todos** os blocos tocados.
- **T-2 (reconhecer):** `IsUsed(offset, size)` devolve `true` se **algum** bloco tocado por ela estiver marcado.
- **T-3:** vale para faixa que cruza um limite de 64 B, que cruza a página de 4 KiB do rastreador, que termina exatamente numa
  borda (de 64 B ou de 4 KiB) e para `size` qualquer, **sem deslocamento indefinido** (nenhum deslocamento por 64 ou mais, nenhuma
  largura negativa) e sem estouro de `offset + size`.
- **T-4 (tamanho zero):** nenhum byte, nenhum bloco tocado: `Track` não faz nada e `IsUsed` devolve `false`.
- **T-5 (fora do rastreador):** blocos além da extensão (`pages.size()`) não se representam. `Track` não os marca; `IsUsed`
  devolve `true` se a faixa tocar algum (desconhecido conta como em uso). Uma faixa assim não existe para um buffer consistente
  (o rastreador tem `(tamanho >> 12) + 1` palavras, `:25-28`); é a rede de segurança.
- **Conservador:** marcar ou reconhecer **mais** blocos do que os tocados é permitido (custo de desempenho). Marcar menos, não.
  Os **bytes** que o upload envia continuam exatos; o rastreador só decide a reordenação.

### 9.3 A conta nova

Implementado em `video_core/buffer_cache/usage_tracker.h` (`Track`, `IsUsed`, `BlocksOf`, `PageMask`). Com os ajustes da revisão 3:

```
Track(offset, size):
    size == 0: retorna, ANTES de qualquer `size - 1`
    cache `recent` (par exato já rastreado desde o Reset): retorna
    (first_block, last_block) = (offset >> 6, saturado(offset + (size - 1)) >> 6)      // saturado: não dá a volta em 64 bits
    (first_page, last_page)   = (first_block >> 6, last_block >> 6)                      // 64 blocos por palavra
    pages vazio, ou first_page >= pages.size(): retorna SEM mexer em dirty_begin/dirty_end   // sem interseção
    last = min(last_page, pages.size() - 1)                                              // só a interseção com as páginas que existem
    dirty_begin = min(dirty_begin, first_page);  dirty_end = max(dirty_end, last + 1)
    para page em first_page .. last:  pages[page] |= PageMask(page)
IsUsed(offset, size):
    size == 0: false
    last_page >= pages.size(): TRUE na hora (faixa não vazia que passa da extensão)
    para page em first_page .. last_page:  (pages[page] & PageMask(page)) != 0  ->  true
PageMask(page): ~0 para as páginas do meio (palavra inteira: nenhum trabalho por bloco);
    nas pontas, lo = first_block & 63 (primeira página) ou 0, hi = last_block & 63 (última) ou 63;
    mask = (~0 << lo) & (~0 >> (63 - hi))      // lo e hi em 0..63: nenhum deslocamento de 64
```

`pages.size() - 1` só é calculado depois de `pages` ter ao menos uma palavra e de `first_page < pages.size()`. O laço de `Track`
percorre no máximo `pages.size()` palavras (a interseção), nunca até o último endereço saturado. O modo antigo (`TrackOld`,
`IsUsedOld`, `TrackPage`, `IsPageUsed`) **saiu do header em `d5e7158`**; a cópia congelada fica em `src/tests/video_core/usage_tracker_legacy.h`.

**A chave temporária (REMOVIDA em `d5e7158`; texto histórico).** `EDEN_USAGE_TRACKER_OLD=1` ligava o rastreador **antigo**; o novo é o padrão. É lida uma vez na partida
(`UsageTrackerOldMode`) e fixada por instância no construtor, valendo para `Track` e `IsUsed` **juntos**, sem troca durante a execução. **Existia só para o
A/B**; o modo antigo conserva o UB conhecido (9.2). A linha "Upload reordering" do relatório deixou de dizer qual rastreador está ativo. Uma rodada por braço é triagem: se os números ficarem próximos, repete-se em ordem alternada.

**Cumpre o contrato.** T-1/T-2: `mask(page)` tem exatamente os bits `lo..hi` da palavra, ou seja, os blocos de `first_block..last_block`
que caem naquela página; as páginas do meio são `~0`. Logo `Track(r1)` marca todo bloco tocado por `r1`, e `IsUsed(r2)` testa todo
bloco tocado por `r2`: se um bloco é tocado por ambas, o bit é o mesmo, e o `&` não é zero. T-3: todo deslocamento está em
`0..63` (`lo` e `63 - hi` são ≤ 63) e `offset + (size - 1)` não estoura pela guarda; nenhuma largura de máscara é calculada por `size`.
T-4: o desvio de tamanho zero. T-5: o desvio para páginas fora da extensão. O piso do caso 2 e os UB dos casos 1, 3, 4, 5 somem
porque `nb` não existe mais. O caso 4 deixa de marcar a página seguinte; o caso 5, de testar blocos fora da faixa.

**Para faixas alinhadas a 64 B** (`offset % 64 == 0`, `size % 64 == 0`, `size > 0`) a conta nova marca **exatamente** os blocos da
faixa; a atual marca os mesmos mais, no caso 4, a palavra seguinte (por UB) e testa no caso 5 mais blocos. Então para elas o
resultado novo **não perde nenhum reconhecimento que o atual dava em blocos tocados**; pode reconhecer **menos** onde o atual
dava falso positivo (casos 4 e 5). Isso é só ganho de reordenação.

### 9.4 Quem chama e o que muda

| Chamador | O que faz | Efeito da mudança |
| --- | --- | --- |
| `Buffer::MarkUsage` (`vk_buffer_cache.cpp:125-128`) → `Track`, e `last_usage_tick` | 18 chamadas em `buffer_cache.h` (cópias entre buffers, bindings de vértice/índice/uniforme/storage/textura, `JoinOverlap`, criação de buffer, downloads) | marca **mais** blocos quando a faixa não é alinhada (casos 2 e 3: bloco parcial) e **menos** quando é pequena ou termina na borda (casos 1 e 4: hoje a palavra inteira, por UB) |
| `Buffer::IsRegionUsed` (`vk_buffer_cache.h:58`) → `IsUsed` | só `BufferCacheRuntime::CanReorderUpload` (`vk_buffer_cache.cpp:448-458`) | idem, no teste |
| `CanReorderUpload` | `MappedUploadMemory` (`buffer_cache.h:2093`) e `InlineMemoryImplementation` (`:2140`) decidem entre o `upload_cmdbuf` (executa antes do cmdbuf principal, sem quebrar a passada de renderização) e a gravação em ordem | uploads antes reordenados podem passar a ser gravados em ordem, e o contrário |
| `Buffer::ResetUsageTracking` (`vk_buffer_cache.h:64`) | `BufferCacheRuntime::TickFrame` (`vk_buffer_cache.cpp:424-428`) | nenhum, exceto `dirty_end` correto |
| `blkcmp` (3.8) | `MarkUsage` na versão assíncrona | passa a poder confiar na marca |

**O que o rastreador novo muda em cada grupo de `MarkUsage` (revisão 3, item 6; números de linha de `buffer_cache.h` de hoje, as
unidades continuam deslocamento e tamanho em bytes dentro do buffer):**

| Grupo (linhas) | O que marca | O que o rastreador novo muda |
| --- | --- | --- |
| Uniforms gráficos e de compute (`:1073`, `:1384`) | `(offset, size)` do uniform; `size` pode ser pequeno ou zero | `size = 0` deixa de marcar a palavra inteira (era UB): não marca nada e `IsUsed` é falso. `size < 64` marca só o(s) bloco(s) tocado(s), não os 4 KiB. Perde só os falsos positivos antigos; nunca um bloco tocado |
| Storage segmentado (`:1239`) | cada segmento marca `(buffer.Offset(segment.device_addr), segment.size)` | as bordas parciais passam a marcar o bloco parcial do começo e do fim (o piso antigo os perdia); segmentos que terminam numa borda de 4 KiB deixam de marcar a palavra seguinte |
| Vértices (`:902`, `:945`) | `(offset, binding.size)`, faixas grandes e repetidas | o cache `recent` continua (par idêntico = retorno imediato) e as palavras do meio são `~0` inteiras, sem trabalho por bloco; só as duas pontas são calculadas. O custo por faixa é o de hoje |
| `JoinOverlap` e criação (`:1905`, `:1927`) | `(dst_offset, size)` da cópia e `(0, size_bytes)` do clear | continuam impedindo que um upload posterior passe à frente; a faixa que termina exatamente na borda marca até o último bloco tocado e não a palavra seguinte. `(0, size_bytes)` cobre a extensão inteira, e o último byte cai na última palavra (`(tamanho >> 12) + 1` palavras) |
| Downloads (`:692`, `:2244`; era `:2232` na revisão) | `(copy.src_offset, copy.size)`, leitura da GPU | "uso" não é só escrita: um download também impede a sobrescrita antecipada do que ele lê; mesma marcação exata, e o bloco parcial final deixa de ficar de fora |
| Cópias entre buffers e demais (`:275`, `:276`, `:311`, `:824`, `:1270`, `:1300`, `:1335`, `:1410`, `:1441`) | bindings e cópias, `(offset, size)` | a mesma regra; nenhuma muda de unidade |

**Eliminar falsos negativos é correção de ordem de execução, não só desempenho** (revisão 3, item 3): um bloco tocado e não
reconhecido deixa um upload passar à frente de um uso que ele não podia ultrapassar. O que muda o **desempenho** é a precisão a
mais: marcar mais blocos (casos 2 e 3) pode **tirar a reordenação** de uploads que hoje são reordenados; marcar menos (os casos 1
e 4, onde hoje a palavra inteira era marcada por UB) pode **devolvê-la**. A reordenação existe para gravar o upload no `upload_cmdbuf`, que executa antes
dos draws do frame, **sem** `RequestOutsideRenderPassOperationContext` nem barreira dentro da passada (`CopyBuffer` com
`can_reorder_upload`, `vk_buffer_cache.cpp:480-486`, contra `:487-499`). **Como medir (implementado):** com as estatísticas ligadas, a linha "Upload reordering" do relatório separa **permissão** (o que
`CanReorderUpload` disse nos dois chamadores, `MappedUploadMemory` e `InlineMemoryImplementation`: pode / não pode, com os bytes) de
**efeito** (o caminho que `BufferCacheRuntime::CopyBuffer` tomou: `upload_cmdbuf`, só quando a origem é o stream buffer **e** há
permissão; em ordem vindo do stream buffer; em ordem, outras cópias; com os bytes). Permissão não é efeito (revisão 3, item 5). A/B do usuário no FE, no mesmo lugar: a fração reordenada e os draws/s antes e depois;
o orçamento é o de `architecture-plan.md` 12.1.

### Revisão 3 (sobre `29ea216`): testes aprovados, T4.1 com ajustes antes do código

Conferida pelo planejador. **O corpo da seção 9 é atualizado pelo codador junto com a implementação, para não divergir disto.**
1. **O laço é limitado antes de começar (9.3).**
   - O caso vazio é tratado antes de calcular `size - 1`.
   - `Track` percorre só a interseção com as páginas existentes. Sem interseção, retorna sem mexer em
     `dirty_begin`/`dirty_end`.
   - `IsUsed` devolve `true` na hora se uma faixa não vazia passa da extensão.
   - Nunca usar `pages.size() - 1` sem garantir que há páginas.
   - Assim, T-5 fecha também em custo, sem laço gigante com o último endereço saturado em `UINT64_MAX`.
2. **A referência normativa dos testes é o oráculo de blocos (9.5).** Nada de `no_sanitize("shift")` no legado: isso
   desliga a detecção, mas não define o resultado. O legado é comparado só onde as operações são definidas; os casos de
   UB ficam à parte, como demonstração do defeito antigo.
3. **9.4: eliminar falsos negativos é correção de ordem de execução**, não só desempenho. A precisão a mais é que
   muda o desempenho.
4. **Chave temporária aceita** (`EDEN_USAGE_TRACKER_OLD=1`):
   - o rastreador novo é o padrão;
   - a chave é lida uma vez na partida e vale para `Track` e `IsUsed` juntos, sem troca durante a execução;
   - não vira opção permanente, porque o modo antigo conserva um UB conhecido;
   - uma rodada por braço é triagem: se os números ficarem próximos, repete-se em ordem alternada.
5. **O contador de reordenação separa permissão de efeito.** `CanReorderUpload == true` é só permissão; a reordenação
   efetiva também exige `src_buffer == staging_pool.StreamBuf()` (`vk_buffer_cache.cpp:481`, verificado). Contar a
   elegibilidade **e** o caminho escolhido em `CopyBuffer`, com nomes diferentes.
6. **`MarkUsage` com atenção especial** (as unidades continuam deslocamento e tamanho em bytes):

   | Chamadores | O que verificar |
   | --- | --- |
   | Uniforms gráficos e de compute (`buffer_cache.h:1073`, `:1384`) | faixas pequenas, possivelmente de tamanho zero: perdem os falsos positivos antigos, nunca os blocos tocados |
   | Storage segmentado (`:1239`) | cada segmento marca o seu próprio deslocamento; as bordas parciais importam |
   | Vértices (`:902`, `:945`) | faixas grandes e repetidas: manter o cache `recent` e o preenchimento de páginas inteiras, sem trabalho por bloco |
   | `JoinOverlap` e criação (`:1905`, `:1927`) | cópias e clears continuam impedindo que uploads posteriores passem à frente; testar faixa que termina na borda |
   | Downloads (`:692`, `:2232`) | são leituras da GPU que também impedem sobrescrita antecipada: "uso" não é só escrita |

### 9.6 Pendência de desempenho do T4.1 (rodada 5, `list-diag-design.md` 8.7)

O tempo da thread de trás em `stage buffers` subiu de ~7,2% (rastreador antigo, uma rodada) para ~9,3-9,7% (novo, duas
rodadas), no trecho final. Em draws/s, na janela escolhida, não se demonstrou regressão líquida (−0,9%, menos que a variação
entre as duas rodadas do novo). Hipótese de partida: no `Track` novo, as faixas grandes que não batem no cache `recent`
calculam `PageMask` por página, com dois desvios, onde o antigo fazia o meio como uma sequência de `~0`.

**Investigação (sem mudar o rastreador; sem rodada nova no jogo).**

*Que `Track` caem em `stage buffers`.* O trecho é `BindHostStageBuffers(stage)` (`vk_graphics_pipeline.cpp:989`), isto é,
uniforms, storage e texture buffers por estágio (`buffer_cache.h:410`). Os `MarkUsage` dali:

| Chamador | Faixa | Observação |
| --- | --- | --- |
| Uniform, caminho em cache (`:1073`) | tamanho do uniform (pequeno, até o limite de `uniform_buffer_skip_cache_size` ou mais se o dado é da GPU) | só quando o uniform **não** vai pelo stream buffer e precisa de bind |
| Storage, uma faixa (`:1270`) | `binding.size` do storage, de centenas de bytes a MiB | a cada draw que religa |
| Storage, multi-faixa (`:1239`) | cada segmento no seu deslocamento | idem |
| Texture buffer (`:1300`) | tamanho do texel buffer | |
| `SynchronizeBuffer` → `UploadMemory`/`MappedUploadMemory` → `CanReorderUpload` → `IsUsed` (`:2093`) | `dst_offset`, `size` de cada cópia | poucas por segundo (centenas a milhares), não por draw |

Os vértices (`:902`, `:945`) **não** estão em `stage buffers`: caem em `UpdateGraphicsBuffers`/`BindHostGeometryBuffers`, o
trecho `buffers`, e só quando a flag de sujo do vértice está ligada. `JoinOverlap`, criação e downloads também não. A hipótese,
como foi escrita ("faixas grandes e repetidas de vértices"), aponta para o trecho errado; o que vale é qualquer faixa
grande e **fora do `recent`** que um storage ou texture buffer religue.

*Microbenchmark* (`tools/usage-tracker-bench/`, `run.sh`; -O2, sem sanitizadores, só faixas em que o antigo é definido:
tamanho ≥ 64 e, se cruza uma palavra de 4 KiB, termina a ≥ 64 B dentro dela; o antigo é a cópia congelada
`usage_tracker_legacy.h`). Mediana de 9 passadas, ns por chamada, uma máquina compartilhada de 4 núcleos na nuvem (os números
pequenos oscilam de uma execução para outra em ±30%; os grandes não). `Track`, com `Reset` a cada 200 passadas:

| Cenário (tamanhos como nos chamadores acima) | novo | antigo |
| --- | --- | --- |
| uniforms pequenos, 256 distintos (erram o `recent`) | 15-25 | 16-22 |
| uniforms pequenos, 8 repetidos (acertam) | 4-12 | 4-6 |
| storage segmentado 64 B-256 KiB, 200 distintos | **43-68** | 17-23 |
| storage, 12 repetidos de até 1 MiB (acertam) | 8-11 | 8-9 |
| vértices 4-32 MiB, 3 repetidos (acertam; a 1ª de cada `Reset` erra) | 17-34 | 11-14 |
| vértices 1-16 MiB, 24 ciclando (erram sempre) | **1 560-2 490** | 255-280 |
| vértice de 8 MiB com deslocamento mudando (erra sempre) | **1 520-1 920** | 103-108 |
| termina a 64 B de uma borda de 4 KiB | 15-18 | 14-15 |

`IsUsed` (destinos de upload contra um rastreador com ranges já marcados): faixas de até 4 KiB, 4-5 ns contra 3,5; de 4-64 KiB,
11 contra 7; de 64 KiB-1 MiB, 133 contra 85; de 1-8 MiB, 555 contra 290-330. Mesmas respostas (as contagens de `true`
coincidem nos dois), como se espera onde o antigo é definido.

*Leitura.* **Hipótese confirmada no microbenchmark:** quando a faixa é grande e erra o `recent`, o `Track` novo custa ~0,75
ns por palavra de 4 KiB contra ~0,05-0,13 ns do antigo (6 a 18 vezes), porque o antigo preenche o meio com uma sequência de
`~0` (vetorizável) e o novo calcula `PageMask` por palavra. Nas faixas pequenas ou que acertam o `recent` não há diferença
que se distinga da oscilação. O `IsUsed` fica 1,5 a 2 vezes mais lento nas faixas de várias palavras, mas é chamado só por
upload.

*O que isto não mostra.* (1) Que esse custo explica os ~2 pontos percentuais de `stage buffers` no jogo. Ordem de grandeza:
com ~80 mil draws/s e a thread de trás cheia, 2 pontos são ~250-300 ns por draw, ou cerca de 400 palavras (1,6 MiB) de faixa
que erra o `recent` por draw, a ~0,7 ns de diferença por palavra. É plausível para storage buffers grandes que mudam, mas **não
está medido**: não há contador do tamanho em palavras dos `Track` que erram o `recent` por chamador. (2) As faixas do
benchmark são sintéticas. Fica pendente, se o autor quiser fechar a causa antes de corrigir, um contador de estatística (palavras
preenchidas nos `Track` que erram o `recent`, por chamador), e comparar o trecho `buffers`: se a causa estivesse nos vértices, esse
trecho também teria subido, e a 8.7 não o traz.

*Correção implementada (neste commit; não muda o contrato).* `Track` aplica `FirstMask` na primeira palavra e `LastMask` na última da
interseção e preenche as do meio com `std::fill(..., ~u64{0})`, sem desvio por palavra; uma faixa de uma palavra só usa
`FirstMask & LastMask`; a última palavra recortada pela extensão é tratada como inteira. `IsUsed` tem o mesmo formato: máscara na
primeira e na última, `pages[i] != 0` nas do meio, saindo na primeira verdadeira; fora da extensão continua `true`. Mantidos: o caso
vazio antes de `size - 1`, só a interseção com a extensão, `dirty_*` intocados sem interseção, o cache `recent`, e nenhum
deslocamento fora de 0..63. Os testes T4.1 [1]-[6] contra o oráculo passaram sem ajuste; o [8] é novo (faixas de 1, 2, 3 e mais
palavras, primeira = última, faixas recortadas pela extensão, o estado inteiro conferido bloco a bloco). Duas mutações de
sensibilidade (o `fill` curto em uma palavra e o laço do meio do `IsUsed` curto em uma) são pegas pelo [8] e pelos antigos.

Antes e depois, `tools/usage-tracker-bench/run.sh`, ns por chamada (duas execuções de cada; o antigo é a cópia congelada, na mesma
execução, como régua):

| Cenário | novo antes | novo depois | antigo (régua) |
| --- | --- | --- | --- |
| uniforms pequenos, 256 distintos | 15-19 | 15 | 12-23 |
| uniforms pequenos, 8 repetidos (acertam) | 4-6 | 3,5 | 3-5 |
| storage segmentado 64 B-256 KiB | 43-70 | 12 | 13-24 |
| storage, 12 repetidos (acertam) | 6-10 | 6-7 | 6-10 |
| vértices 4-32 MiB, 3 repetidos (acertam) | 21-30 | 8-10 | 9-11 |
| vértices 1-16 MiB, 24 ciclando (erram) | **1 570-2 075** | **259-311** | 249-341 |
| vértice de 8 MiB com deslocamento mudando (erra) | **1 640-1 700** | **107-139** | 103-141 |
| termina a 64 B de uma borda de 4 KiB | 15-16 | 11-18 | 10-16 |
| `IsUsed` até 4 KiB | 4,1 | 2,9-3,5 | 3,1-4,5 |
| `IsUsed` 4-64 KiB | 11 | 5,6-8,7 | 5-9 |
| `IsUsed` 64 KiB-1 MiB | 134-138 | 58-80 | 58-83 |
| `IsUsed` 1-8 MiB | 555-568 | 170-175 | 181-320 |

As linhas de faixa grande com erro no `recent` voltaram ao patamar do antigo (1 570-2 075 → 259-311 ns, e 1 640-1 700 → 107-139),
e as demais não pioraram além da oscilação (máquina compartilhada de 4 núcleos; as linhas pequenas variam ±30% entre execuções).
As contagens de `true` do `IsUsed` coincidem nos dois rastreadores.

**Ressalva:** o efeito no jogo (o trecho `stage buffers` voltar de ~9,5% para ~7%) **não** está medido; confere-se na rodada do
usuário. O microbenchmark só mostra o custo do `Track` e do `IsUsed` isolados, com faixas sintéticas.

**Resultado da correção (rodada 6, medido pelo usuário):** `stage buffers` voltou a ~6,7% do tempo da trás na cena estável
(antes da correção, 9,3-9,7%; rastreador antigo, 7,2%). Os draws/s alinhados pelo início da cena dão 77 569, dentro da
faixa das rodadas 5 (77 308 a 81 918). **A pendência 9.6 está resolvida.** A trás ficou em ~83% de ocupação, contra 86-87%
antes; pode ser o custo do contador novo de tamanhos nas threads do jogo, que só roda com as estatísticas (**hipótese**).

### Revisão 4 (sobre `0e5ad1e`)

- **A chave `EDEN_USAGE_TRACKER_OLD` e o modo antigo saem do código de produção** (feito, chave removida em `d5e7158`); a cópia congelada fica nos testes (os testes que alternavam a chave saíram; os que documentam o defeito antigo seguem contra a cópia). A
  decisão se apoia no contrato e no fim do UB, e não encerra a investigação de desempenho (9.6).
- O contador da seção 4 segue com a especificação acima.
- A escolha entre O1 e O2 preserva a distinção: O1 é mitigação para escritas alinhadas ao grão. Ter poucas escritas fora
  do alinhamento não transforma O1 numa solução exata.

### Revisão 5 (sobre `5dfcbe9`): O1 de 4 B como mitigação experimental

- **Decisão:** O1 com grão de 4 B, **como mitigação experimental**. Virar padrão depende dos testes e do custo medido no
  emulador, tanto o total quanto o do escritor e o da aplicação.
- **Corrigido no corpo (4.1 e 3):**
  - o custo no escritor não é zero (transformação de 128 B: mais trocas, `guard`, `back_buffer` e CAS);
  - "100% alinhadas" vira "~100%", porque as 0,02-0,04% menores que 4 B existem, e a frequência pequena do residual não
    mostra efeito pequeno;
  - O2 não herda necessariamente o estouro do ledger.
- **Para o código:**
  - O1 entra junto com o conserto do laço do `Gather`;
  - testes com o grão real de 4 B: bordas de 128 B, sequências separadas de bits e os negativos do residual;
  - medição do desempenho total e das faixas por lote.
- **Continuam abertos:** o G residual, o A e o M. O O1 não encerra a coerência de memória.
- A revisão de `d5e7158`, `1b0d10d`, `86aec48` e `5aab322` já foi respondida:
  - a remoção da chave e a otimização do rastreador foram aprovadas;
  - o contador de tamanhos está funcionalmente correto, com a ressalva do seu custo e da interferência dele na comparação
    de desempenho, já que roda nas threads do jogo com as estatísticas ligadas.

### Revisão 6 (diff do O1, `9cd24b6`; conferida pelo planejador)

- **O mecanismo dos dois grãos está aprovado por leitura:**
  - o grão é fixado na construção;
  - coleta e entrega usam a mesma especialização, cada uma com constantes próprias;
  - as ordens de memória foram preservadas;
  - o laço do `Gather` usa a largura de 32 bits;
  - os testes cobrem as bordas, o endereço máximo e os casos que o O1 não resolve.
- **Bloqueador do A/B: o contador do `guard`.**
  1. **Reset:** o relatório zera o contador com `exchange(0)` sem o `guard` (`gpu_dirty_memory_manager.h:55`), enquanto o
     escritor faz `load` e `store` sob ele. Um incremento que atravessa o reset faz contagens antigas reaparecerem. O
     TSan não acusa, porque todos os acessos são atômicos.
  2. **Slots sem dono:** o slot sai de `fetch_add(...) % 16` (`:97`), sem reserva. Um gerenciador antigo vivo e um novo
     podem dividir o slot, com `guard`s diferentes, e perder incrementos.
  **Correção:**
  - um contador **cumulativo** que pertence ao gerenciador, ou associado explicitamente aos gerenciadores estáveis da
    sessão (sem um alocador genérico de slots);
  - o relatório lê e calcula a diferença desde a leitura anterior, sem zerar;
  - testes dirigidos para a leitura do relatório durante um incremento.
- **O contador fica ligado só para medição**, com as estatísticas. Estar dentro de uma trava que já é tomada evita outra
  trava, mas não torna grátis a escrita nem a linha de cache. O número mede trocas de transformação, não o custo total do
  escritor.
- **O +1,2 ns (+13%) na escrita já coberta do caminho de 64 B fica aceito para o experimento**, como exceção registrada
  ao requisito de "nenhuma regressão". Não está aprovado para o padrão, e não é necessariamente temporário: com dois
  modos na política, a seleção pode ficar. O A/B separa o custo da seleção do custo do grão comparando três braços: o pai,
  o novo em `legacy-64` e o novo em `experimental-4`.
- **Política:** a identidade `held_write_grain`, com os modos `legacy-64` e `experimental-4` e o log do valor efetivo,
  pode entrar já num commit pequeno. O `EDEN_POLICY` usa o resolvedor único da L4; não nasce um parser isolado aqui.
- **O apelido `EDEN_DIRTY_GRAIN`** hoje aceita valor inválido em silêncio como 64 B (`:27-29`). Ele passa a separar ausência,
  valor válido e erro de configuração (regra 1 da 7.2 do handoff).


## 11. T4.3: conserto de H1, H2a, H2b e H3 (pedido de desenho; sem código)

**Estado: pedido do planejador ao codador, 2026-11-07, sobre `cdbe9e5` (marco do T4.2 vencido, `main` = `dev`). Classe:
contrato** (ordem de execução e sincronização de uploads; muda o caminho sempre ligado e pode mudar a fração reordenada, um
padrão de comportamento: `AGENTS.md` 4 exige A/B). O T4.2 documentou as quatro hipóteses como `[!shouldfail]` sobre um modelo
revisado (10.6 a 10.9). Este item as conserta na produção e faz esses casos passarem sem a tag.

### 11.5 Desenho do T4.3 (codador, sobre `56f0785`; sem código, nada compilado nem executado)

Graus como em `AGENTS.md` 5: **verificado** = lido no código ou no modelo do T4.2 (`arquivo:linha`, caminhos relativos a `src/video_core/`, números de hoje);
**hipótese** = não demonstrado. O efeito no hardware (H2b e H3) segue hipótese; o que se prova aqui é o modelo e o detector do T4.2 (10.9), que não tratam a
observação de `IsFree` no host como dependência (11.1).

#### 11.5.1 A escolha, em uma tabela

Dois mecanismos, em dois commits independentes (cada um mensurável sozinho no A/B):

- **M1: toda escrita de upload marca o destino**, depois de a permissão ser calculada. Nas duas sequências, depois de `RecordCopy`, uma chamada
  `MarkUsage(dst_offset, size)` por cópia, com o tick da submissão aberta. Fecha H1 e H3 pela permissão e H2a porque o reset passa a esperar a escrita.
- **M2: uma barreira `TRANSFER/TRANSFER_WRITE → TRANSFER` no começo do `upload_cmdbuf`, uma vez por submissão que tem upload reordenado**
  (a primeira cópia reordenada da submissão a leva junto). Fecha H2b, e H2a depois da conclusão.

| Hipótese | Mecanismo que a fecha | Por que as alternativas de 11.3 não bastam |
| --- | --- | --- |
| **H1** (inversão na mesma submissão) | **M1** | Nenhuma barreira ordena `U2` depois de `W1`: `U2` fica no `upload_cmdbuf`, que na fila vem **antes** do principal onde está `W1`. Barreira no começo do `upload_cmdbuf` e `TRANSFER` no destino de B só olham para trás ou para depois de `W1`. A única saída é `U2` não ser reordenado: a marca (ou um registro próprio das escritas da submissão, que seria um segundo rastreador do mesmo contrato) |
| **H3** (duas escritas sobrepostas no `upload_cmdbuf`) | **M1** | A marca da primeira faz o segundo upload sobreposto ir em ordem, onde a barreira A (origem `GRAPHICS_COMPUTE_TRANSFER`, destino `TRANSFER`) o ordena depois da primeira. A alternativa "barreira entre uploads sobrepostos" mantém os dois reordenados, mas exige saber o que já está gravado no `upload_cmdbuf` aberto, isto é, o mesmo registro por bloco que o rastreador já é, mais a barreira. **Fica como plano B** se o A/B mostrar custo no pedido de contexto fora de render pass (11.5.7) |
| **H2a** (reset com escrita pendente) | **M1** (a condição some) e **M2** (a ordem passa a ter dependência) | Só M2 deixa o reset acontecer cedo, o que é inofensivo para a ordem mas deixa a marca ausente em H1 por um instante; só M1 não cria dependência de memória depois que o host vê a conclusão (11.1), então o caso "concluído, resetado, upload na submissão seguinte" (11.5.6, H2c) continua com par sem dependência. Os dois juntos cobrem as duas leituras |
| **H2b** (lacuna entre `principal s` e `upload s+1`) | **M2** | `TRANSFER` no destino de B custa uma barreira **por cópia em ordem** (centenas a milhares por segundo) e altera a receita de B, que o T4.2 só fixou. Esperar o tick anterior na submissão (semáforo) serializa quadros inteiros e mata a sobreposição. A barreira final do `upload_cmdbuf` de `s` vem antes do principal. Uma barreira de começo é uma por submissão **com upload reordenado**. Barreira na própria `kBarrierA` (origem com todos os estágios) faria o upload esperar o desenho do quadro anterior: descartada |

**Por que M2 tem a origem só em `TRANSFER`.** O upload reordenado existe para rodar sem esperar o resto do quadro. Uma origem `GRAPHICS_COMPUTE_TRANSFER` (a de A) o faria
esperar os draws da submissão anterior (dependência de execução). Com origem `TRANSFER`, só as transferências anteriores precedem as deste upload.
**Resíduo declarado, fora das quatro hipóteses:** escritas de sombreador (storage) de submissões anteriores continuam protegidas só pela marca e pelo `IsFree`,
que garante a execução concluída e, pela premissa de 11.1, não uma dependência de memória. Não é ampliado aqui.

#### 11.5.5 Cobertura fora do modelo (não prometer o que não cobre)

- **H1-b (`ObtainCPUBuffer`, `buffer_cache.h:328`; clientes `vk_query_cache.cpp:1414`, `:1448`, `:1647`, `vk_rasterizer.cpp:767`, `:1392-1396`): M1 NÃO a cobre.** A escrita da
  GPU feita por esses clientes (cópia de imagem para buffer, resolução de query) não passa por `UploadEnv`; continua sem marca, e um upload reordenado na mesma
  submissão sobre os mesmos bytes ainda a inverte. **M2 cobre só** a variante em que essa escrita é uma transferência de uma submissão anterior. Fechar H1-b exige
  marcar nesses clientes (um `MarkUsage` em `ObtainCPUBuffer` depois da sincronização) e casos próprios que modelem o cliente, o que 10.5.13 (resposta 2)
  deixou para um item com desenho próprio. **Proposta: item T4.3b**, fora deste.
- **Variante de H2a na mesma submissão (premissa de thread do `Composite`): a LÓGICA da sequência deixa de existir com M1**, porque a marca da escrita carrega o tick da
  submissão **aberta**, e `IsFree` desse tick é falso até a submissão terminar: nenhum `TickFrame` pode zerá-la, em qualquer intercalação. M1 **não** resolve a corrida de
  dados (um `Reset` do rastreador, que não é atômico, concorrente com `Track`, nem o `Flush` sem trava); essa corrida é outro item e nenhum caso novo a exercita.
  Continua sem caso e sem `[!shouldfail]`.

### 11.6 T4.3: resultado da implementação (codador, sobre `55647e4`, 2026-11-07)

Graus como em `AGENTS.md` 5. **Verificado** = lido no código ou rodado aqui (harness em `g++`, Linux); **não compilado** = depende do build do Windows; **hipótese** =
efeito na GPU, que nenhum harness desta nuvem mede. A 11.5.11 prevaleceu sobre a 11.5 onde divergem; nada do desenho mudou de mecanismo nem de escopo.

#### 11.6.1 Commits (o pai do A/B é `55647e4`, o `dev` antes do primeiro código)

**Nota do revisor após o rebase:** os hashes abaixo identificam a entrega original. O mapa para os commits
recebidos em `179cc38` e o pai atual do A/B estão em **11.7.1**; o conteúdo de produção é o mesmo.

| Hash | O quê |
| --- | --- |
| `0122967` | **M1** (código). `MarkWrittenCopies` em `upload_reorder_flow.h`, chamada nas duas sequências depois de `RecordCopy`; `BufferCache::UploadEnv::MarkWritten` (`buffer_cache.h`). Harness: as cinco tags `[!shouldfail]` saem; construtores e irmãos afirmam o efeito; `run.sh` aceita lista vazia |
| `6c4d75a` | M1, testes novos (5 casos) e 6 mutações |
| `33ccbda` | **M2** (código). `kBarrierUploadBegin`, `UploadBeginGate`, `EmitReorderedCopy` (header); gate privado do `Scheduler`, `ClaimUploadBegin()`, rearme em `AllocateWorkerCommandBuffer`; lambda do worker em `Recorder::RecordReordered` (`vk_buffer_cache.cpp`); contador `upload_begin_barriers`. Harness: o mundo ganha o worker |
| `00aee78` | M2, testes novos (17 casos, a décima família) e 12 mutações |
| (docs) | este texto, o log `history/coder-t43-mutants.md`, README e `AGENTS.md` 6; o handoff do codador é o último commit |

Para atribuir custo no A/B: `pai` = `55647e4`; `M1 só` = `6c4d75a` (ou `0122967`, o mesmo código de produção); `novo` = `00aee78` ou o último commit (a produção não muda depois de `33ccbda`).

#### 11.6.2 O que o código faz

- **M1.** Em `RunMappedUpload` e `RunInlineMemory` (ramo com memory maps), depois de `CanReorder`, `NotePermission` e `RecordCopy`, `MarkWrittenCopies` chama `env.MarkWritten(buffer, copy.dst_offset, copy.size)` para **todas** as cópias do lote, em
  ordem ou reordenadas, inclusive o fallback fora do stream. Nunca o offset de staging. `MarkWritten` é `buffer.MarkUsage(offset, size)`: o tick é o da submissão aberta, o
  `UsageTracker` e as 18 chamadas existentes não mudam. O ramo sem memory maps (`ImmediateUpload`, OpenGL) não muda. `MarkWritten` é membro comum do `UploadEnv` (`Buffer::MarkUsage` existe nos dois backends, no OpenGL vazio), então a
  instanciação explícita de `19a3237` (o `ImmediateUpload` como template de membro) fica como estava.
- **M2.** `RecordReordered` grava uma lambda que o **worker** executa; ela captura por valor o ponteiro do `Scheduler`, os handles e `vk_copies`, e não captura o `this` do `Recorder` local nem consulta `CurrentTick()`. Dentro dela,
  `UF::EmitReorderedCopy(sink)`: `if (sink.ClaimUploadBegin()) sink.UploadBeginBarrier(); sink.Copy();`. `ClaimUploadBegin()` chama o `upload_begin_gate` privado do `Scheduler`; ele só é rearmado em
  `AllocateWorkerCommandBuffer` (sem emitir nada ali: o construtor a chama antes de o worker existir e depois cada submissão a chama no worker). Sem mutex nem atômico para o gate. Não rearma em `DispatchWork`, nos chunks,
  no `SubmitExecution` do produtor nem no `TickFrame`. A barreira é `TRANSFER/TRANSFER_WRITE → TRANSFER/TRANSFER_READ|TRANSFER_WRITE`, com `static_assert` contra o `VkMemoryBarrier` (`vk_buffer_cache.cpp`). O contador
  `upload_begin_barriers` fica sob `BackStats::Enabled()` no `Sink::UploadBeginBarrier`, isto é, conta as emissões reais **no worker**, e é impresso na linha `Upload reordering`.
- B, A, `kBarrierUploadEnd`, o `UsageTracker`, o `TickFrame`, `CanReorderUpload` e `UsesUploadCmdbuf` não mudaram.

#### 11.6.3 Verificação (rodada aqui; tudo `g++`, Linux)

| Ferramenta | Resultado |
| --- | --- |
| `sh tools/upload-reorder-harness/run.sh` | `-O2` e ASan+UBSan, cada um em ordem declarada (semente 1), aleatória com 11 e 12: **87 casos**, 6131 / 6231 / 6188 asserções, todos passam; `[!shouldfail]`: **nenhum** (o script diz `none`); saída 0 |
| `sh tools/list-diag-harness/run.sh` | 10 execuções (`-O2`, TSan, ASan+UBSan × grão 4 B e 64 B, mais `-O2` em ordem aleatória 11 e 12 × os dois grãos): 135 casos, 132 passam, 3 `[!shouldfail]` falham como esperado, em todas. **Limite:** o `list_diag.cpp` não inclui `upload_reorder_flow.h` (conferido por busca), então esta rodada não exercita a mudança; foi feita porque o prompt pediu |
| `sh tools/upload-reorder-harness/mutants.sh` | 39 mutações, todas compilam, **todas derrubam pelo menos um caso**; controle sem mutação: 0 de 87. Log: `history/coder-t43-mutants.md` |
| `run.sh` com listagem falha / vazia | conferido num diretório de saída falso: listagem que sai com 3 → o script sai com 3; listagem vazia → sai com 0 e imprime `none`. Erro de build para pelo `set -e`, como antes |

Casos: 65 → **87** (+22): 5 de M1, 8 do ciclo do gate e da receita (descritor, unidade do gate, begin→copy, sem repetição, chunks sem rearme, novo cmdbuf rearma, submissão sem upload, worker atrasado, worker no meio de um cmdbuf), 6 autotestes do detector
para a barreira de começo, 3 de H2c (dirigido, "nenhum par", controle com a barreira A de outra cópia); mais a décima família aleatória (dentro do caso aleatório).

#### 11.6.4 Casos novos que falham sem o conserto (mutações que os derrubam, um a um)

| Mutação | Casos que derruba (resumo; a lista completa está no log) |
| --- | --- |
| `mark-nothing` (M1 inteira) | H1 ×3, H2a ×3, H2b ×3, H3 ×4, os 5 de M1, `10.2-3 boundary`, H2c ×2 (**por pré-condição**: a marca de W1), aleatório; 22 |
| `remove-upload-begin-barrier` (M2 inteira, M1 mantido) | **H2c ×2**, aleatório, traço da receita reordenada, 6 do ciclo do gate, `M1 regions` e `H3 sibling` ×2 (contam o tamanho do upload cmdbuf); 13. Não derruba os autotestes do detector, o `H2c control` nem `H2c two submissions later` |
| `mark-before-permission` | 26 (os de M1 por permissão, `10.2-2`, H1, H3, ...) |
| `mark-first-copy-only` | só `M1 every copy of a batch` (1); o resto passa porque a primeira cópia já cobre R |
| `mark-src-offset` | 9, entre eles `M1 mapped upload marks the destination` |
| `mark-only-in-order` / `mark-only-reordered` (por permissão) | 17 / 7; o segundo **não** derruba H1/H3 (a escrita de H1 tem permissão verdadeira e vai em ordem pela origem) |
| `begin-barrier-on-every-reordered-copy` | 7: unidade do gate, begin→copy, chunks, novo cmdbuf, atrasado, `M1 regions` |
| `begin-barrier-after-copy` | 13, inclusive H2c ×2 |
| máscara (4 mutações: origem de acesso fraca, destino só leitura, estágio de origem, estágio de destino) | 6 cada: descritor, traço da receita, autoteste do detector, H2c ×2, aleatório |
| modelo: `rearmed-by-the-producer` / `every-chunk` / `not-rearmed-on-allocation` / `eager-on-allocation` | 1 (worker no meio do cmdbuf) / 1 (chunks) / 4 / 31 |
| `model-B-dst-includes-transfer` | 2 (o traço de A/cópia/B e o autoteste do detector de B). **Não derruba H2c**, como a 11.5.11 previu |

`model-gate-rearmed-by-the-producer` sobreviveu à primeira versão (0 casos): a ordem "produtor adiantado, worker atrasado" não o separa, porque o rearme da alocação cobre o do produtor. O caso "o produtor fecha a
submissão com o worker no meio do command buffer" foi acrescentado e o derruba.

#### 11.6.5 O que M1+M2 garantem e o que não

Sob gravação serial válida e a montagem de 10.8 (prova por leitura e pelo modelo, **não** reprodução de GPU):

| Caso | Resultado no harness |
| --- | --- |
| H1 (mapeado/inline) | U2 vai em ordem; nenhuma inversão; bytes finais do programa |
| H3, uma ou duas chamadas | o payload/segundo upload vai em ordem; nenhum par |
| H2a, escrita pendente | o reset espera o tick da escrita; U2 em ordem |
| H2b | a marca de W1 está viva (sem reset), U2 em ordem; nenhum par |
| H2c (reset legítimo, upload adjacente) | **só a barreira de começo** ordena W1 antes de U2 (entre eles só B, cujo destino exclui `TRANSFER`); sem ela, um par sem dependência em cada um dos dois casos normativos (correção do revisor, 11.7) |

**Limites, em lista:**

1. **H1-b** (`ObtainCPUBuffer`, escrita de imagem/query que não passa pelo `UploadEnv`): continua aberto, T4.3b. M2 só cobre a variante de transferência de submissão anterior.
2. **Resíduo de storage:** escritas de shader de submissões anteriores não entram na origem de M2 (provado no autoteste do detector: um `FragmentShader` write não é ordenado). Item aberto do planejador.
3. **Corrida do `Composite`/scheduler** (outras threads chamando `Flush`) não foi tocada nem demonstrada ausente. O gate no worker evita uma dependência cruzada nova; não conserta a corrida existente. Nenhum caso a exercita.
4. **O ciclo do command buffer é modelo.** `AllocateWorkerCommandBuffer` real, o `ClaimUploadBegin` real e a lambda do worker só foram **lidos**: o harness roda a receita real (`EmitReorderedCopy`) e a classe real (`UploadBeginGate`) contra um mundo que reproduz onde o `Scheduler` rearma. As mutações do modelo provam que os casos
   distinguem esses pontos, não que o `vk_scheduler.cpp` os respeita.
5. **Não se afirma "em qualquer intercalação"** (11.5.11): a propriedade de H2a depende de propriedade do produtor e de a gravação/associação do tick ser atômica, o que não foi provado.
6. A marca segue os blocos de 64 B do `UsageTracker`; as cópias do `SynchronizeBuffer` são páginas de 4 KiB menos as faixas da GPU (10.8), então um upload vizinho dentro dessas páginas, na mesma submissão, passa a ir em ordem. É o efeito de segunda ordem a medir (11.5.7, 11.5.8).
7. A barreira de começo é global (sem faixa de buffer) e cobre todas as transferências da fila, imagens inclusive; a barreira final tem destino `ALL_COMMANDS`, então uma espera pode se propagar. Olhar FPS, p99 e 1% low além do tempo da trás por draw (11.5.11).

#### 11.6.6 O que não compila aqui (primeira compilação: o build do usuário)

`vk_scheduler.h`/`.cpp` (o gate, `ClaimUploadBegin`, o rearme), `vk_buffer_cache.cpp` (a lambda do worker, o `static_assert` de `UPLOAD_BEGIN_BARRIER`, o `Sink`), `buffer_cache/buffer_cache.h` (`UploadEnv::MarkWritten`, instanciado por `vk_buffer_cache_base.cpp`),
`back_thread_stats.h`/`.cpp` (o contador e a linha `Upload reordering`). `buffer_cache_base.h` **não foi tocado**. O `upload_reorder_flow.h` e o arquivo de teste compilam e rodam aqui; o alvo `tests` (`YUZU_TESTS=ON`) do Windows compila o mesmo arquivo de teste.

#### 11.6.7 O que só o build e o A/B confirmam

Que os arquivos acima compilam (a captura da lambda por valor do ponteiro do `Scheduler` e a referência `vk::CommandBuffer&` do `Sink` sobre o parâmetro por valor seguem o padrão de `RecordInOrder`); a frequência real da barreira de começo na linha `Upload reordering` (sem faixa numérica de aceite presumida; o contador é do worker, enquanto os caminhos são contados no produtor, podendo cair em janelas diferentes);
o custo medido em M1 e em M2 separados no tempo da trás por draw, em FPS, p99 e 1% low (roteiro de 11.5.8; critério de 11.5.11: duas rodadas por braço por jogo antes de aceitar o custo); a fração `UploadCmdbuf` contra `InOrderUpload` antes e depois.

### 11.7 T4.3: revisão independente do diff (revisor, sobre `179cc38`, 2026-11-07)

**Veredito: diff aprovado, sem correção de implementação exigida nesta revisão.** Produção segue 11.5.11;
o harness distingue M1 de M2 e as 39 mutações reproduzem os conjuntos de falhas relatados. Isso permite
prosseguir com MSVC/testes e A/B; **não conclui o marco do T4.3 nem libera o `main`**. Nesta revisão só
documentação foi alterada; as sondagens adicionais foram feitas em cópias fora da árvore. Registro de
reprodução e limites em `history/reviewer-2026-11.md` **7**.

#### 11.7.1 Commits efetivamente revisados e pai do A/B

| Antes do rebase, em 11.6 | Recebido nesta revisão | Conteúdo |
| --- | --- | --- |
| `0122967` | `57dc3b1` | M1: marcas posteriores, todos os destinos |
| `6c4d75a` | `9a78d27` | Testes e mutações de M1 |
| `33ccbda` | `482f6f6` | M2: receita/barreira, gate do worker, adaptadores e estatística |
| `00aee78` | `dd06272` | Testes e mutações de M2, H2c e décima família |
| Entrega documental | `7dcc7d0` | 11.6 e `history/coder-t43-mutants.md` |

O pai imediato de `57dc3b1` é **`6cbaad3`**. Usar esse hash como braço `pai` no novo roteiro; `M1 só` =
**`9a78d27`** (produção igual à de `57dc3b1`); `novo` = **`179cc38`**, ou descendente identificado cujo
código de produção seja igual ao de `482f6f6`. `55647e4`, citado originalmente em 11.6 e pelo planejador,
tem a mesma produção do pai atual: só há documentação/`AGENTS.md` entre ele e `6cbaad3`. Não invalida uma
rodada já feita nesse pai equivalente, desde que se registre o hash que realmente rodou. Não usar `351b775`.

#### 11.7.2 Fidelidade ao contrato e adaptadores (verificada por leitura)

- **M1:** `upload_reorder_flow.h:229-232` e `:261-264` calculam a permissão, registram a estatística, gravam
  a cópia e só então chamam `MarkWrittenCopies`. O laço (`:202-205`) percorre **todas** as cópias e passa
  apenas `dst_offset`/`size`. O adaptador (`buffer_cache.h:2117-2118`) encaminha a `buffer.MarkUsage`; no
  Vulkan esse método usa o tick aberto (`vk_buffer_cache.cpp:126-127`). Inclui origem fora do stream e
  cópias reordenadas, sem marcar a origem nem bloquear a própria decisão. `blkcmp` continua primeiro;
  preparação por páginas menos faixas GPU, permissão, `UsageTracker` e reset não mudaram.
- **Instanciação:** o novo membro ordinário é válido nos dois backends: o OpenGL tem `MarkUsage` vazio
  (`gl_buffer_cache.h:37`). A solução de `ImmediateUpload` como template de membro continua preservada;
  não há repetição do problema de `19a3237` identificável por leitura. Isso não substitui compilação MSVC.
- **Gate:** privado do `Scheduler` (`vk_scheduler.h:342`); único encaminhamento de claim em `:128-129`,
  chamado dentro da lambda executada pelo worker (`vk_buffer_cache.cpp:534-556`). O único rearme de produção
  é `AllocateWorkerCommandBuffer` (`vk_scheduler.cpp:384`), depois de iniciar o novo upload cmdbuf. A primeira
  alocação precede a criação da thread (`:55-56`); as outras seguem o chunk de envio no worker (`:344`,
  `:352-354`). Nenhum rearme em produtor, chunk sem envio, dispatch ou `TickFrame`; nenhum mutex/atômico novo.
- **Emissão e lifetime:** a lambda copia ponteiro estável do scheduler, handles e `vk_copies`; não captura
  o `this` do `Recorder` nem lê `CurrentTick`. As referências do `Sink` valem durante sua execução. A receita
  compartilhada (`upload_reorder_flow.h:160-164`) faz claim → begin se necessário → cópia. A barreira real
  usa as quatro máscaras corretas, com `static_assert` (`vk_buffer_cache.cpp:514-517`, `:549-550`). Continuam
  o retorno por handles nulos e a saída de render pass apenas no ramo em ordem; A/B/end não mudaram.
- **Estatística:** `upload_begin_barriers` incrementa só ao emitir no worker e sob `Enabled()`
  (`vk_buffer_cache.cpp:545-550`); é consumido com `Take` na linha existente (`back_thread_stats.cpp:354`).
  O contador não mede quebras de passada nem comprova ausência de custo indireto.

#### 11.7.3 Os cinco casos antigos e H2c separam M1 e M2?

**Sim no conjunto de testes, não como seis provas individualmente independentes.** As cinco tags saíram
mantendo bytes/ausência de conflitos como asserções normais. Os construtores também exigem marcas, ticks e
caminhos novos; `mark-nothing` pode falhar nessas asserções antes de chegar ao oráculo final. Isso é cobertura
de mecanismo permitida em 11.5.11, não reprodução automática de cinco erros de bytes na GPU.

M1 é isolada pelos cinco casos próprios (`upload_reorder.cpp:1379-1487`), H1/H3 e suas mutações, mantendo M2.
H2a/H2b com marca viva passam sem M2: U2 fica em ordem e A cobre o conflito. Portanto **não usar os cinco
antigos como prova de presença de M2**. H2c exige W1 marcada, conclusão/reset por `TickFrame`, elegibilidade
de U2 e caminho reordenado adjacente (`:2469-2496`); a única outra barreira entre W1/U2 é B, sem destino
`TRANSFER`. Retirar begin com M1 mantida derruba os dois H2c **na verificação normativa** (`:2709-2730`) e a
décima família. Os controles com A intermediária ou uma submissão de intervalo continuam passando.

Para conferir o efeito além das guardas de mecanismo, três sondagens independentes em cópia do teste
montaram H1 por tamanho, H3 com duas chamadas e H2c, sem exigir a nova marca antes do oráculo:

| Configuração | H1: inversões/bytes finais | H3: ausência de conflito | H2c: ausência de conflito |
| --- | --- | --- | --- |
| M1 + M2 | passa | passa | passa |
| Sem M1, M2 mantida | falha: uma inversão, bytes antigos vencem | falha: um par sem dependência | passa após reset |
| M1 mantida, sem emissão de begin | passa | passa | falha: um par sem dependência |

Controle: **3 casos / 30 asserções passam**. Sem M1: 2 casos/4 asserções falham; sem M2: 1 caso/1 asserção
falha. O executor serial ainda entrega bytes finais corretos em H3/H2c sem a dependência; o detector é
necessário para distinguir o contrato de sincronização. Corrigido o texto de 11.6.5: era "dois pares";
observado **um par por cenário, em dois casos normativos**. Não houve mudança de código para corrigir isso.

#### 11.7.4 Reprodução do harness e das mutações

GCC 14.2.0/Catch2 3.8.1, Linux, árvore `179cc38`. `run.sh`: `-O2` e ASan+UBSan, cada um em ordem declarada
com semente 1 e aleatória com sementes 11/12, 300 montagens no caso aleatório: **87 casos, todos passam**;
6131 / 6231 / 6188 asserções em cada build; nenhuma tag `[!shouldfail]`, saída 0. Não são 300 iterações
**de cada** família: são 300 montagens com a família sorteada, exigindo que as dez apareçam.

`mutants.sh`: **39/39 compilaram e derrubaram casos**, cada caso isolado (60 montagens no aleatório);
controle **0/87 falhas**. Comparação automatizada das listas completas com `history/coder-t43-mutants.md`,
retirando só o prefixo de nome documentado: **todos os nomes e conjuntos coincidem**, não apenas as contagens.
Exemplos decisivos: `mark-nothing` 22; remoção de begin 13; begin depois da cópia 13; cada máscara fraca 6;
rearme no produtor 1, por chunk 1, omissão na alocação 4; B com destino `TRANSFER` 2, sem derrubar H2c.

Limites aceitos: `mark-only-*` condiciona pela **permissão**, não pelo caminho final (um fallback pode ter
permissão verdadeira); o relatório já declara isso. Mutações `model-gate-*` alteram o mundo do teste: provam
que os casos distinguem esses pontos, **não executam o scheduler Vulkan real**. Remover a emissão não deve
derrubar autotestes que só instanciam o descritor. O script de mutações imprime sobrevivência/falha de
compilação sem convertê-las sozinho em saída não zero; o aceite aqui vem da inspeção das 39 listas completas,
não só do exit code. Nenhuma dessas limitações escondeu uma falha nesta rodada.

#### 11.7.5 Limites e próximo marco

Não compilados aqui: **`vk_scheduler.h/.cpp`, `vk_buffer_cache.cpp`, `buffer_cache.h` e
`back_thread_stats.cpp/.h`**, incluindo instanciação do adaptador e a lambda real. `buffer_cache_base.h`
não foi tocado. O header compartilhado e `upload_reorder.cpp` compilaram no harness; o alvo integrado MSVC
`tests`, com `YUZU_TESTS=ON` e filtro `[upload-reorder]`, continua pendente nesta revisão.

O list-diag não foi repetido: a inclusão e o diff confirmam que seu harness não exercita o header novo;
a rodada do codador é evidência recebida, não nova cobertura de M1/M2. Suas três tags residuais permanecem.
O detector e os oráculos mantêm os limites aceitos em 10.9: o aleatório não prova leitura de payload não zero;
o dirigido de upload→draw cobre essa leitura. As faixas da cadeia seguem verificadas nas pontas.

Sem GPU/jogo/A/B nesta revisão. Permanecem fora do conserto H1-b/T4.3b, storage de shader, ownership de
`Composite` e generalizações a qualquer intercalação. Nada aqui demonstra custo aceitável: há mais marcas
no caminho comum e uma barreira global por upload cmdbuf usado, mesmo com diagnóstico desligado. Seguem
MSVC/testes e A/B FE+Bananza com repetição alternada, hashes/configuração efetivos e workload equivalente,
conforme 11.5.11. Só esse marco validado pode liberar o avanço do `main`.
