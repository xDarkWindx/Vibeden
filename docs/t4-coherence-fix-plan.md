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
As seções abaixo são o raciocínio e as revisões.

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

## 3. Opções para G

| # | Opção | Como | Custo e risco (hipótese, a medir) |
| --- | --- | --- | --- |
| O1 | **Grão menor no gerenciador** | mantém `{u32 address, u32 mask}` e o CAS de 8 B, mas troca `align_bits` de 6 para 2 ou 3. A transformação cobre 32 grãos: 128 B com grão de 4 B, 256 B com grão de 8 B. O recorte do D1 já existe (`CollectT`) | Uma mudança pequena no lugar que já foi corrigido e testado. Escritas grandes viram mais pedaços (`WriteBlock` de 4 KiB: 32 pedaços com grão de 4 B, contra 2 hoje); `back_buffer`, `Gather` e a junção por página recebem mais faixas. **Residual:** escritas menores que o grão (u8, u16 com grão de 4 B) ainda cobrem vizinhos. Com 128 B, o `address >> 7` usa todos os 32 bits, e o endereço mais alto coincide com o marcador `default_transform.address = ~0U`. Isso é inofensivo: o marcador tem máscara 0 e uma escrita ali se junta a ele (verificado na leitura de `CollectOne`, `:100-121`), mas precisa de um teste de borda |
| O2 | **Máscara de bytes só nos blocos parciais** | mantém o grão de 64 B; quando a escrita não cobre o bloco inteiro, registra a máscara de bytes desse bloco numa estrutura à parte, por núcleo e por lote | Exato até o byte. Mas é uma segunda estrutura no caminho do escritor (~1 milhão de avisos/s no FE, medido), e uma capacidade a dimensionar. Ela **não herda necessariamente o estouro do ledger do diagnóstico** (revisão 5): o ledger
pode descartar observações; uma estrutura de coerência exata tem de preservar a informação, ou ter um caminho alternativo
correto quando enche. Depende da implementação. Muda o protocolo do `Collect` e do `Gather` |
| O3 | **Juntar os bytes da GPU antes de subir** | na aplicação, para um bloco que cruza `gpu_modified_ranges`, ler os bytes da GPU, sobrepor só os bytes que a CPU escreveu e subir o resultado | Precisa dos mesmos bytes exatos (O1 ou O2) para saber o que sobrepor; e ainda lê da GPU na aplicação (síncrono: picos de 20-30 ms por leitura, medido no `blkcmp`). Só faz sentido se O1 e O2 não puderem dar posições exatas |
| O4 | **Manter o guest coerente** | baixar mais cedo o que a GPU escreve (como `AsyncBufferDownloads` em Switch 1), para que o guest tenha o valor atual e subir o bloco inteiro não estrague nada | Não muda o gerenciador. Mas traz de volta o custo de banda e de espera que o caminho de Switch 2 evita, e mexe em A (mais downloads publicados). Custo provavelmente acima do orçamento (**hipótese**) |

**Proposta do planejador, revisada (seção 8): O1 como mitigação**, que elimina G só para escritas com início e fim
alinhados ao grão. Uma escrita de 4 B desalinhada (`[1, 5)`, com grão de 4 B) ainda leva os vizinhos (`[0, 8)`).
Escolher entre O1 e uma solução exata (O2) é decisão de compatibilidade e desempenho do usuário, com a medição da
seção 4; não é garantia de correção. O1 depende de dois consertos: o laço do `Gather` (`:195`) e o `UsageTracker`
(T4.1). Motivos para O1 como candidata:
- muda pouco, no lugar que o D1 já corrigiu e testou;
- não acrescenta estrutura nova com capacidade a esgotar;
- o residual de O1 é mensurável antes de decidir.

**Implementado (revisão 5): O1 com grão de 4 B, como mitigação EXPERIMENTAL, desligada por padrão.** Em
`core/gpu_dirty_memory_manager.h`:
- **Opt-in e identidade (revisão 6).** A política tem o nome `held_write_grain`, com os modos `legacy-64` (o padrão) e
  `experimental-4`. Hoje a única entrada é o apelido `EDEN_DIRTY_GRAIN`, que separa três casos: **ausente** (padrão,
  `legacy-64`), **válido** (`4` → `experimental-4`; `64` → `legacy-64`, explícito) e **inválido** (qualquer outro valor, o vazio
  inclusive): o padrão é mantido e a partida registra uma linha de **erro** com o valor recebido e dizendo que o padrão foi
  mantido (regra 1 da 7.2 do handoff). Se a configuração inválida deve impedir a partida é decisão da L4; aqui o erro fica
  visível. **Não há parser de `EDEN_POLICY`**: ele nasce com o resolvedor único da L4. Lida uma vez (`SessionHeldWriteGrain`) e
  fixada na sessão: todos os gerenciadores sem grão explícito usam o mesmo. O `System::Impl` registra uma linha na partida com o
  valor efetivo e a origem (`default` ou `EDEN_DIRTY_GRAIN=...`), e o relatório das estatísticas repete o nome da política.
- **Mecanismo, e por quê.** O grão é um `const bool` do gerenciador (junto de `current`); `CollectT` e a iteração do `GatherT`
  escolhem entre **duas instanciações** dos corpos por ele, cada uma com os deslocamentos e máscaras como constantes de compilação.
  Alternativa descartada: deslocamentos em membros `const` e deslocamento variável; medi essa primeiro e o caminho de 64 B ficou
  de 13 a 34% mais lento que o commit pai (mediana de 3 execuções: CAS 9 contra 10-11 ns; guarda 18 contra 22-25 ns, por esse
  deslocamento e por um contador com `lock xadd`, que passou a `load`+`store`). Com as duas instanciações, microbenchmark de uma
  thread (`Collect`, `Gather` a cada 64; mediana de 11 execuções, ns por chamada, contra o commit pai): escrita já coberta no
  mesmo 2 KiB (o caminho mais barato) **9,3 → 10,5 (+1,2 ns, +13%)**; troca de transformação 19,3 → 18,7; aleatório em 64 KiB
  19,3 → 18,6; blocos de 64 B 19,2 → 18,6. **Ou seja, o caminho de 64 B não ficou mais lento, salvo ~1 ns na escrita já coberta**,
  a carga e o desvio do grão (fixo na sessão); o grão de 4 B custa ~20 ns nesse caso (uma troca de transformação por escrita).
  O microbenchmark é de uma thread e sintético: o custo no emulador se confere na rodada do usuário.
- **Conserto do laço do `Gather`** (revisão 1, item 1): `mask = continuous_bits < mask_width ? mask >> continuous_bits : 0`, com
  `mask_width = 32` (a largura da máscara), não o tamanho do grão em bytes. Vale para os dois grãos.
- **O recorte do `CollectT` (D1)** corta na transformação do grão (128 B ou 2 KiB). `HasWrites` (T4.0) não mudou: o endereço
  `0xffffffff` de 128 B é uma transformação legítima, identificada pela máscara.
- **Custo do escritor** (aceite): um contador das vezes que o `CollectOne` toma o `guard` (a troca de transformação). **Corrigido na
  revisão 6:** o contador pertence ao gerenciador (`GuardTakes()`), é **cumulativo** e nunca zera; é incrementado dentro do
  `guard` com `load` e `store` (um escritor por gerenciador, W1; sem operação com `lock`), nenhum no caminho do CAS, e **só com as
  estatísticas ligadas** (um `const bool` do gerenciador, lido uma vez da mesma condição de `EDEN_BACK_THREAD_STATS`, testado dentro
  do `guard`). O relatório (`Dirty grain ...`) lê o valor cumulativo de cada gerenciador e calcula a diferença desde a leitura anterior
  (o valor anterior fica com o leitor, `DirtyGuardReader`). Soma só os gerenciadores do `System`: ele registra o array
  (`DirtyGuardRegistry`, `Register` no construtor do `Impl`, `Unregister` no destrutor, antes de o array morrer) e o relatório lê sob a
  trava do registro, então nenhum gerenciador de teste ou ferramenta entra por acidente e não há alocador de slots. A chave de cada
  valor lido é (registro, índice): um registro novo nunca herda o valor de outro, mesmo no mesmo endereço. Isto mede trocas de
  transformação, não o custo total do escritor.
- **Faixas por lote:** a linha "Invalidation batches" conta faixas em bytes e páginas de 4 KiB, não depende do grão; com 4 B ela
  deve mostrar mais faixas por lote antes da junção, e é o que se confere no emulador.
- **Layout:** o gerenciador cresce 16 bytes (o grão e a flag do contador, 8 com o padding, e o contador, 8). O teste do harness que
  exigia o layout antigo passou a exigir exatamente esse acréscimo.
- **Não compilado na nuvem:** `core/core.cpp`, `core/memory.cpp` e `video_core/back_thread_stats.cpp` (só checagem de sintaxe com
  GCC/clang).

**Continuam abertos:** o **G residual** (escritas desalinhadas ao grão e menores que 4 B ainda levam os vizinhos), **A** (escrita
da CPU sobre dado novo da GPU antes de baixar) e **M** (escrita concorrente/observação perdida). O1 de 4 B não encerra a coerência
de memória, e só vira padrão depois da medição no emulador (desempenho total, custo do escritor, faixas por lote).

**Achado ao ler o gerenciador (verificado, preexistente, sem efeito nos dados):** `IsValid(PAddr)` testa
`address < 2^39` (`:227-229`), mas é chamado com o campo `u32` da transformação (`:106` e `:168`), e todo `u32` passa.
O marcador vazio (`~0U`, máscara 0) conta como válido. Então, depois de cada `Gather`, o primeiro `Collect` de cada
núcleo com outro endereço toma o `guard` e empilha uma transformação vazia em `back_buffer`, e o `Gather` empilha a sua
no `front_buffer`. As duas têm máscara 0 e não geram faixa; custam uma trava e uma inserção a mais por núcleo e por
`Gather` (~1 800 `Gather`/s no FE, medido no D1). **Correção (T4.0, revisão 1):** a transformação vazia é a de
**máscara zero**, por um predicado que recebe a transformação (`IsEmpty`/`HasWrites`). Não por `address != ~0U`: com
transformação de 128 B, o endereço `0xffffffff` é legítimo. Fica num commit à parte, antes de O1, medido contra o
commit pai.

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

## 5. Confirmação e reprodução (em paralelo; não é condição para o desenho)

- **Reprodução dirigida no harness (antes de qualquer código do T4).** O teste usa o `GPUDirtyMemoryManager` real, um
  `RangeSet` como `gpu_modified_ranges` e dois vetores de bytes, o host e o guest. Roteiro:
  1. a GPU escreve os bytes [0, 32) de um bloco;
  2. a CPU escreve [40, 44);
  3. a aplicação lê do guest e sobe o que o `Gather` devolveu.
  Hoje, os bytes [0, 32) do host voltam ao valor velho do guest: o teste reproduz o B. Com cada opção, o teste diz o que
  sobra (com O1 e grão de 4 B, só [40, 44) sobe). O teste não usa `BufferCache<P>`; o que ele não cobre é dito.
- **`blkcmp` assíncrono (T3a.2b).** Confirma ocorrências nos jogos sem `Finish` extra nem submissões a mais. Ainda é uma
  execução instrumentada (cópias, barreiras, restrição de reordenação), como diz a revisão da rodada 4. As exigências do
  revisor viram o escopo do desenho (`list-diag-design.md` 3.8.2, requisito da versão assíncrona).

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

## 7. Perguntas para o revisor

1. O1 como primeira candidata faz sentido, ou há algo no `Gather`, na junção por página ou nos consumidores das faixas
   (`OnCachedWrites`) que quebre com grão menor que 64 B?
2. O `IsValid` que sempre aceita (seção 3, achado) deve ser corrigido junto com O1, ou num item à parte antes dele, já que
   muda quantas vezes o `guard` é tomado?
3. A reprodução dirigida descrita na seção 5 basta como "reprodução" para validar opções, ou deve incluir também A e M,
   para mostrar que O1 não os resolve?

## 8. Revisões

### Revisão 1 (sobre `5b88e88`), conferida pelo planejador

| # | O que a crítica disse | Procede no código? | O que muda |
| --- | --- | --- | --- |
| 1 | **Bloqueador:** só mudar as constantes quebra o `Gather`. `mask = continuous_bits < align_size ? (mask >> continuous_bits) : 0` compara uma contagem de bits com o tamanho do grão em bytes. Com grão de 4 B, a máscara com os bits 0-3 e 8 perde o bit 8 | Sim (`gpu_dirty_memory_manager.h:195`). Hoje está certo **por coincidência**: a máscara tem 32 bits e `align_size` é 64, então a condição é sempre verdadeira e o deslocamento é feito num `u64` (`:186`). A condição certa depende da largura da máscara | O conserto do laço do `Gather` passa a ser dependência explícita de O1, com teste de duas sequências de bits na mesma transformação |
| 2 | **Bloqueador de integração:** com O1, faixas pequenas viram comuns e chegam a `CanReorderUpload` → `UsageTracker::IsUsed`, onde `num_bits = min(size, 4096) >> 6` dá 0 abaixo de 64 B (deslocamento de 64: UB) e `size >> 6` não cobre faixa desalinhada que cruza dois blocos | Sim: a junção por página (`gpu.cpp:168-181`) não exige múltiplos de 64 B; o UB foi visto com UBSan (`usage_tracker.h:92`). Na leitura anterior concluí que o `IsUsed` é conservador numa página só no `-O2` e por causa do UB; isso não vale como garantia | Corrigir o rastreador para marcar, de forma conservadora, todos os blocos de 64 B que a faixa toca, sem UB. É pré-requisito de O1. O rastreio de dependências pode ser conservador; os bytes enviados continuam exatos |
| 3 | O1 não cumpre C1 e C3 para toda escrita: uma escrita de 4 B desalinhada (`[1, 5)`) toca dois grãos e leva vizinhos (`[0, 8)`). O2 "só se o residual for relevante" é decisão de compatibilidade e desempenho, não garantia. C2 depende de A e M | Sim | O1 elimina G só para escritas com início e fim alinhados ao grão; nas outras, é mitigação. C2 passa a dizer que a garantia de G supõe payload válido, escrita concluída (M) e nenhuma sobrescrita por A. A escolha entre mitigação de 4 B e solução exata é do usuário, com a medição da seção 4 |
| 4 | `IsValid`: corrigir antes de O1, mas **pela máscara** (`mask == 0` é vazio), não por `address != ~0U`. Com transformação de 128 B, a última abaixo de 2^39 tem endereço `0xffffffff` | Sim, e corrige a minha proposta: teste pelo endereço descartaria essa transformação, com máscara não nula, no `Gather` (`:168`) | **T4.0**, commit à parte, medido sozinho, com quatro testes: coleta com o gerenciador vazio e depois de `Gather`; `Gather` vazio; última transformação representável com máscara não nula; coleta e retirada intercaladas preservando as faixas |
| 5 | A reprodução dirigida precisa de dois complementos: uma escrita pequena ou desalinhada que continua falhando com grão de 4 ou 8 B (o residual); duas sequências de bits na mesma transformação (a perda do `Gather`). Os negativos de A e M devem continuar mostrando os problemas com o grão novo | Sim | Entram na reprodução |
| 6 | Medição: o número de pedaços depende da transformação `T = 32 × grão`: `pedaços = 1 + ((address % T) + size - 1) / T`. Grãos tocados e pedaços são custos diferentes. "`blkcmp` sem diferenças" não pode ser aceite absoluto | Sim | A seção 4 conta pedaços pela fórmula e grãos tocados à parte. O aceite principal passa a ser a reprodução dirigida, preservando os vizinhos dentro do escopo garantido, mais desempenho e validação nos jogos |

**Sequência revisada:**
1. **T4.0:** `IsValid` pela máscara (item 4), medido sozinho.
2. **T4.1:** `UsageTracker` conservador e sem UB (item 2). Já é bug preexistente hoje, com uploads menores que 64 B.
3. **Medição** de tamanhos e alinhamentos das escritas seguradas (seção 4, com a fórmula do item 6).
4. **Decisão do usuário:** O1 como mitigação (grão de 4 ou 8 B, com o conserto do `Gather` e os testes) ou uma solução exata (O2).

A reprodução dirigida e o `blkcmp` assíncrono seguem em paralelo, sem ampliar o diagnóstico.

### Revisão 2 (sobre `be79604`), conferida pelo planejador

- **T4.0 aprovado.** O ABA "vazio → `Gather` repõe o vazio → CAS do escritor" é coberto: o CAS bem-sucedido é a
  publicação efetiva, sem escrita perdida, e o `s2` vê o `lot_started` do `Gather` (`protocol.h:377-386`). Não precisa
  de geração em `current`, mas precisa de um **teste determinístico** dessa intercalação, porque estresse e equivalência
  serial não garantem que ela ocorreu.
- **Os testes residuais não mostrariam o residual de O1.** `AssembleB` (`src/tests/video_core/list_diag.cpp:2780`) põe os
  bytes divergentes da GPU só em [0, 32). Com grão de 4 B, as escritas [41, 45) e [41, 42) subiriam [40, 48) e [40, 44),
  bytes em que host e guest começam iguais, e o C1 passaria escondendo a perda. **Correção:** nos cenários residuais,
  dados divergentes da GPU em [40, 48).
- **O teste das duas sequências** deve montar os endereços a partir do grão candidato, para continuar sendo "duas
  sequências na mesma transformação" quando o grão mudar.
- **W1** é condição de funcionamento do gerenciador, inclusive sem o diagnóstico (inventário 7.6).
- **Próximo passo: o desenho do T4.1.**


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

### 9.2 Onde o contrato falha hoje, ou cai em UB (verificado)

Notação: `pg = offset >> 12`, `pe = (offset + size) >> 12` (`:49-50`, `:69-70`), `fb = (offset % 4096) >> 6` (`:89-90`), `nb = min(size, 4096) >> 6`
(`:91`, `:99`), máscara `~0 >> (64 - nb)` (`:92`, `:100`).

| # | Caso | O que acontece (arquivo:linha) | Efeito |
| --- | --- | --- | --- |
| 1 | `size < 64` (por exemplo um uniform de 16 B, ou `size = 0`) | `nb = 0` → `~0 >> 64` (`:92`, `:100`): **deslocamento indefinido** (o UBSan acusa) | UB. Em x86-64, onde o hardware mascara a contagem, a máscara sai `~0`: a **palavra inteira** (4 KiB) é marcada/testada. Conservador por acaso, não por contrato |
| 2 | `size` não múltiplo de 64, ou `offset` não alinhado | `nb` é o **piso** de `size / 64` e ignora o deslocamento dentro do bloco (`:91`). `[100, 164)` toca os blocos 1 e 2, `fb = 1`, `nb = 1`: só o bloco 1 | **Falha T-1 e T-2**: o bloco 2 não é marcado por `Track`, nem testado por `IsUsed`. Uma faixa que cruza o limite entre dois blocos perde um deles |
| 3 | Última página de uma faixa que cruza páginas | `Track` e `IsUsed` chamam `TrackPage/IsPageUsed(pe, alinhado, resto)` com `resto = offset_end - AlignDown(offset_end, 4096)` (`:63-65`, `:82-84`); `nb = resto >> 6` é o piso | **Falha T-1/T-2** para o bloco parcial final (`resto = 100`: marca só o bloco 0, o bloco 1 fica de fora). `resto < 64` cai no caso 1 |
| 4 | Faixa que termina **exatamente** num limite de 4 KiB | `pe = (offset + size) >> 12` aponta a página **seguinte à última tocada**. `resto = 0` → caso 1 (`~0 >> 64`) | A página `pe` (que a faixa não toca) é marcada inteira em x86 (UB); `dirty_end = pe + 1` (`:55`) e o `IsUsed` testa a página inteira seguinte (falso positivo). Se `pe == pages.size()` a faixa é **descartada em silêncio** (`:51-52`, `:71-72`) |
| 5 | `IsUsed` de **uma página só** | depois de `IsPageUsed(pg, ...)` (`:74`), o laço do meio não roda e a **mesma função final** é chamada (`:83-84`) com `pe == pg`: testa `[0, nb(offset_in_page + size))` a partir do **começo da página** | **Falso positivo** (não falha T-2): blocos antes do início da faixa contam; com `offset_in_page + size < 64` é UB. É o "testa a última página desde o começo dela" |
| 6 | `page_end >= pages.size()` | `Track` guarda a faixa em `recent` (`:48`) e **sai sem marcar** (`:51-52`); `IsUsed` devolve `false` (`:71-72`) | **Falha T-1/T-2/T-5** para faixa que passa da extensão. `pe < pg` (estouro de `offset + size`) cai no mesmo desvio |
| 7 | O cache `recent` (`:43-48`) | devolve cedo se o mesmo par `(offset, size)` já foi rastreado desde o último `Reset` (`:30-31`) | **Correto**, dado que o par foi marcado de fato; deixa de ser quando o caso 6 o põe em `recent` sem marcar. Com a conta nova (marca sempre, ou é T-4) volta a ser |
| 8 | `dirty_begin/dirty_end` (`:54-55`, `:30-37`) | só as páginas `[dirty_begin, dirty_end)` são zeradas no `Reset` | Correto se toda palavra marcada está nesse intervalo. Hoje `dirty_end = pe + 1` cobre a marcação do caso 4; com a conta nova tem de cobrir `ultima_pagina + 1` |

A primeira página de uma faixa que cruza (`TrackPage(pg, offset, size)`, `:56`) passa o `size` inteiro: com `nb = min(size, 4096) >> 6`
e a máscara deslocada por `fb`, os bits que passam de 63 se perdem no deslocamento (`:93`, `:101`), o que **é** o desejado (do
`fb` até o fim da palavra). Só o piso (caso 2) é erro ali.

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

### 9.5 Testes propostos (harness, `tools/list-diag-harness/`)

O `UsageTracker` é um header **sem Vulkan** (inclui só `<algorithm>`, `<array>`, `<limits>`, `<vector>`, `common/alignment.h` e
`common/common_types.h`; conferido com `g++ -fsyntax-only -I src`), então roda no harness, nos três builds, com o UBSan.
1. **Os casos do contrato** contra um oráculo (um `std::set` de blocos): faixa dentro de um bloco; que cruza um limite de 64 B
   (`[100, 164)`); que cruza a página (`[4000, 4200)`); que termina exatamente no limite de 64 B e de 4 KiB; que começa no
   limite; ocupando uma página inteira e várias; `size = 1`, `size = 63`, `size = 64`; no último bloco do rastreador; **tamanho zero**
   (`Track` não marca, `IsUsed` falso); além da extensão (`IsUsed` verdadeiro, `Track` sem efeito); `offset + size` estourando
   64 bits. Em cada uma: `Track(r1)` e `IsUsed(r2)` batem com o oráculo (marcação exata; reconhecimento exato).
2. **Aleatório** contra o oráculo: milhares de pares `(offset, size)` com `Reset` no meio; `IsUsed == oracle_overlap`; e a
   propriedade conservadora (nunca `false` quando o oráculo diz `true`).
3. **O oráculo é a referência normativa** (revisão 3, item 2); nada de `no_sanitize` no legado, que desliga a detecção e não define o
   resultado. O legado (cópia congelada de `36b19ff` em `src/tests/video_core/usage_tracker_legacy.h`) é comparado **só nas
   operações em que está definido** (`size >= 64` e, se a faixa cruza palavras, resto da última palavra `>= 64`), sob o UBSan: nas
   faixas alinhadas o novo é igual ao oráculo e o legado nunca perde um bloco tocado, mas pode dizer "em uso" onde o oráculo diz
   não (caso 5); nas não alinhadas o legado perde blocos (caso 2). Os casos que caem em UB no legado ficam em **um teste à
   parte** (`T4.1 [6]`), que só calcula a contagem do deslocamento (64) e não executa o legado.
4. **Cache `recent` e `Reset`**: o par repetido não muda o resultado; depois do `Reset` nada fica marcado (inclusive a última
   página e `dirty_end`); faixa que não passa de `dirty_end` anterior.
5. **UBSan limpo** nos três builds, e o teste de cada caso 1 a 6 da tabela 9.2 falha com o rastreador atual (os que não são UB) e
   passa com o novo.
6. **Integração por leitura, no build do usuário:** o contador de reordenação antes e depois (9.4), e a conferência de
   `IsRegionUsed` do `blkcmp` assíncrono (`blkcmp_discard_reorder_unprotected` perto de zero).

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


## 10. T4.2: teste de integração do rastreador com a reordenação (pedido de desenho; sem código)

**Estado: pedido do planejador ao codador, 2026-11-07, sobre `dbf5895`; ajustado pela revisão 1. Desenho do codador em 10.5 (sem código), aguardando revisão. Classe: contrato** (o teste cobre a ordem de
execução dos uploads; teste que mascara falha bloqueia, `AGENTS.md` 2). Origem: revisão geral 7.3
(`history/planner-2026-11.md`), linha "T4.1 + otimização". O T4.1 está validado só por unidade (9.5); falta provar a cadeia.

### 10.1 A cadeia (verificado)

- `Buffer::MarkUsage` → `tracker.Track` e `last_usage_tick = scheduler->CurrentTick()` (`vk_buffer_cache.cpp:125-128`).
- `CanReorderUpload`: `true` se nenhuma cópia toca bloco marcado (`vk_buffer_cache.cpp:456-465`); chamado por
  `MappedUploadMemory` (`buffer_cache.h:2093`) e `InlineMemoryImplementation` (`:2143`).
- `CopyBuffer`: vai para o `upload_cmdbuf` só com origem no stream buffer **e** permissão (`vk_buffer_cache.cpp:503`);
  senão, em ordem no cmdbuf principal, com barreira de escrita para `GRAPHICS_COMPUTE` (`:520`, sem `TRANSFER`,
  `vulkan_wrapper.h:150-151`).
- Submissão: o `upload_cmdbuf` termina com barreira `TRANSFER → ALL_COMMANDS` e vai na mesma submissão, antes do cmdbuf
  principal (`vk_scheduler.cpp:383-414`).
- Reset: `BufferCacheRuntime::TickFrame` zera o rastreador de cada buffer com `IsFree(LastUsageTick())`
  (`vk_buffer_cache.cpp:432-437`), chamado depois do `Flush` do `Composite` (`renderer_vulkan.cpp:263-275`,
  `vk_rasterizer.cpp:1182-1197`, sob o `buffer_cache.mutex`).
- O stream buffer só atende upload de até `region_size` (`stream_buffer_size / NUM_SYNCS`); acima disso o staging é
  outro (`vk_staging_buffer_pool.cpp:71-72`, `:103-108`), e a cópia vai em ordem mesmo com permissão.

### 10.2 O invariante que o teste tem de provar

Para os bytes de um buffer, a ordem em que a GPU executa as escritas e leituras é a ordem do programa (a ordem em que o
`BufferCache` as gravou), com reordenação só de upload que não cruza nenhum uso **nem nenhuma escrita** anterior ainda
não concluída sobre os mesmos blocos. Casos mínimos (revisão 7.3):
1. upload sobre bytes usados por um draw do mesmo cmdbuf não passa à frente;
2. região independente continua elegível (o teste não pode passar com "nunca reordenar");
3. o mesmo na fronteira de submissão (uso no cmdbuf `t`, upload no `t+1`) e no reset (antes e depois de `IsFree`).

### 10.3 Hipóteses a investigar (nenhuma verificada como defeito; nenhuma reproduzida)

Fatos verificados que entram nas hipóteses:
- A submissão **sinaliza** o tick na timeline (`ALL_COMMANDS`), mas **não espera** o tick anterior. A única espera é o
  semáforo externo opcional (`wait_semaphore`), com máscara de vértice, fragmento e color output
  (`vk_master_semaphore.cpp:124-125`, `:127-233`; o caminho por fence, `:235-325`, idem). **Ordem de submissão não é
  dependência de memória**: entre submissões, só as barreiras gravadas ordenam acessos.
- Os uploads não marcam o destino (`buffer_cache.h:2080-2152`), mas `CreateBuffer` marca o buffer inteiro (`:1927`) e
  `JoinOverlap` marca a faixa copiada (`:1905`). Um buffer recém-criado nasce marcado até o primeiro reset.
- No ramo reordenado, `CopyBuffer` grava a cópia no `upload_cmdbuf` sem barreira (`vk_buffer_cache.cpp:503-508`); a
  única barreira desse cmdbuf vem no fim, antes do `End` (`vk_scheduler.cpp:404`).
- O stream buffer atende pelo **total** pedido ao staging (`total_size_bytes` em `MappedUploadMemory`,
  `buffer_cache.h:2084`), que pode somar várias cópias; acima de `region_size` o staging é outro.

**H1: escrita em ordem sem marca, seguida de upload reordenável sobre os mesmos bytes.** Pergunta: existe caminho real,
com buffer já existente e marcas limpas legitimamente (por `TickFrame` com `IsFree`), em que uma escrita vai em ordem
sem marcar (por exemplo, um `MappedUploadMemory` cujo total passa de `region_size`) e outro upload, com permissão e
pelo stream buffer, cai nos mesmos bytes no mesmo cmdbuf, **sem uso intermediário** que marque? Se sim, o
`upload_cmdbuf` executa o mais novo antes do mais velho.

**H2a: o reset apaga a marca enquanto há uma escrita posterior pendente.** Sequência a provar ou derrubar, passo a passo,
dizendo em cada um a thread, a trava, o tick e o command buffer:

```
uso de R em t (MarkUsage, last_usage_tick = t)
→ escrita em ordem sobre R em t+1 (permissão negada pela marca)
→ conclusão de t na GPU
→ TickFrame: IsFree(t) zera a marca de R
→ upload sobreposto a R, com permissão, no upload_cmdbuf de t+1 ou de uma submissão posterior
```

**H2b: falta dependência entre a escrita em ordem e uma transferência posterior.** A barreira depois da escrita em ordem
vai para `GRAPHICS_COMPUTE` (`vk_buffer_cache.cpp:520`, `vulkan_wrapper.h:150-151`), sem `TRANSFER`. Uma cópia de
uma submissão posterior sobre os mesmos bytes fica ordenada em relação a ela por qual barreira? É independente de H2a:
uma pode cair sem derrubar a outra.

**H3 (investigação): dois uploads reordenados sobrepostos no mesmo `upload_cmdbuf`.** Sem barreira entre eles, as duas
escritas de transferência não têm dependência entre si; a barreira do fim do cmdbuf não as ordena. A permissão do
segundo não vê o primeiro (o upload não marca). Investigar, não declarar defeito.

**Regressão: quando o mecanismo surgiu e se o T4.1 aumentou a exposição.** Mesmo que o mecanismo venha do yuzu, o T4.1
tirou os falsos positivos (9.2, casos 1, 4 e 5; 9.4) e pode permitir reordenações antes bloqueadas por acaso. O desenho
responde as duas perguntas separadamente, por leitura do legado (`usage_tracker_legacy.h`) e do contrato 9.1, **sem
executar o legado em UB**.

Se alguma se confirmar, **o conserto é um item de contrato próprio**, com desenho, antes da L4. Neste item o teste a
documenta com `[!shouldfail]` (critério em 10.4).

### 10.4 O que o desenho decide

- **Três camadas, ditas por nome em cada caso:** o fluxo real exercitado (código de produção compilado no harness); a
  sincronização **modelada** (fila, barreiras, semáforos); o adaptador Vulkan **só lido**. A entrega não chama de
  integração completa o que depende de uma premissa não testada.
- **Ponto de teste:** como no `blkcmp` (`list-diag-design.md` 12.5): o fluxo num header, adaptador fino no lado Vulkan,
  ambiente roteirizado no teste. O adaptador não muda comportamento.
- **Modelo de sincronização, não de serialização.** Não executar "submissão `t` inteira, depois `t+1`". O modelo registra
  cada acesso (cmdbuf, submissão, estágio, leitura ou escrita, faixa) e as dependências que as barreiras e semáforos
  de fato criam (10.3, primeiro item), e **detecta pares de acessos conflitantes sem dependência** (escrita/escrita,
  escrita/leitura), além de comparar bytes finais e leituras com o oráculo da ordem do programa.
- **Preparação real.** Buffer existente, criado por `CreateBuffer` (com a marca dele), limpo por `TickFrame` com
  `IsFree`; os dois uploads produzidos pelas chamadas reais (`MappedUploadMemory`, `InlineMemoryImplementation`), sem
  zerar o rastreador à mão. O limite de staging testado pelo total de várias cópias, não só por uma cópia grande.
- **Casos:** os três de 10.2; H1; H2a e H2b, separados; H3; tamanho zero; faixa que cruza a página do rastreador;
  `disable_buffer_reorder`; uma sequência aleatória contra o oráculo e o detector, com `Flush` e `TickFrame` no meio.
- **Mutações (no código real, não no modelo).** Cada uma derruba caso, e a entrega diz qual:
  `CanReorderUpload` sempre `true`; **sempre `false`** (tem de derrubar o controle de região independente); `Track` sem
  efeito; `TickFrame` sem o `IsFree`; reordenar também fora do stream buffer; **remover uma dependência de sincronização
  relevante** do modelo do que o código grava (por exemplo, a barreira de `:520` ou a do fim do `upload_cmdbuf`), que
  tem de ser acusada pelo detector.
- **`[!shouldfail]`:** a montagem e **todas** as pré-condições são verificadas no caso irmão, sem a tag; no caso com a
  tag, a única asserção que falha é a da propriedade violada. Assim, um erro de montagem não fica escondido na falha
  esperada.
- Onde o teste roda (o `list-diag-harness` ou um harness próprio) e a contagem de casos **do T4.2**. Os 135 de hoje são a
  contagem atual do harness, não meta.

**Não faz:** consertar H1, H2a, H2b ou H3; mudar a política de reordenação; tocar o `UsageTracker` (o contrato é o de 9.1).

### Revisão 1 (revisor, sobre `83ce68d`): o pedido volta com ajustes antes do desenho

Conferida pelo planejador no código (fatos de 10.3). Os seis pontos entraram acima:
1. o modelo tem de representar dependências de barreiras e semáforos e detectar conflitos sem proteção; ordem de
   submissão não basta, e a submissão não espera o tick anterior (`vk_master_semaphore.cpp`, verificado);
2. H2 separada em H2a (reset com escrita pendente, sequência explícita) e H2b (dependência entre transferências);
3. H1 com as marcas reais (`CreateBuffer`, `JoinOverlap`), preparação real e limite de staging pelo total;
4. H3, dois uploads reordenados sobrepostos, como investigação;
5. "preexistente" não encerra: quando surgiu e se o T4.1 aumentou a exposição;
6. mutações "nunca reordenar" e "remover dependência"; `[!shouldfail]` só na propriedade violada.
Também: o `blkcmp` a 0 de 0 elegíveis prova compilação e conservação, não comparação nem invalidação (já registrado);
135 é a contagem atual, não meta.

### 10.5 Desenho do T4.2 (codador, sobre `2d770fe`; sem código, nada compilado nem executado)

**Revisado sobre `f2d6e11`: pode ir para código com os ajustes obrigatórios de 10.5.13.** Essa seção decide os quatro
pontos de 10.5.12 e as três perguntas de 10.5.11; prevalece sobre as propostas e conclusões incompatíveis abaixo.

Graus como em `AGENTS.md` 5: **verificado** = lido no código (`arquivo:linha`, números de hoje; caminhos relativos a `src/video_core/`); **hipótese** = não
demonstrado. Nada foi executado e nada foi medido. O que depende de o hardware executar fora de ordem é sempre hipótese: a especificação do Vulkan diz
onde falta dependência, não o que o driver faz.

#### 10.5.1 Vereditos (resumo)

| | Veredito | Alcançável pela leitura? | Efeito |
| --- | --- | --- | --- |
| **H1** | **Confirmada** como possível: nada no código a exclui. Os caminhos protegidos (bind) e os desprotegidos (inline, `ObtainCPUBuffer`) estão separados abaixo | sim, por dois caminhos de escrita sem marca e por duas razões de a escrita ir em ordem | inversão **de bytes**, determinística: o upload mais novo executa antes da escrita mais velha, na mesma submissão |
| **H2a** | **Confirmada em parte**: o reset apaga a marca com escrita pendente **só** se a escrita não passou por `MarkUsage` depois (inline, `ObtainCPUBuffer`). Por bind, **derrubada** (o `MarkUsage` posterior renova o tick) | sim, para escrita sem marca; o upload seguinte cai **sempre em submissão posterior** à da escrita (ver o passo 4) | nenhuma inversão de bytes sozinha: vira corrida só pela lacuna de H2b |
| **H2b** | **Confirmada** como lacuna de dependência: nenhuma barreira entre uma escrita em ordem e uma cópia **reordenada** de submissão posterior. A cópia **em ordem** posterior fica coberta | sim | corrida de escrita sobre escrita entre submissões; hipótese se o hardware a mostra |
| **H3** | **Confirmada** como possível, inclusive **dentro de uma única chamada** de `InlineMemoryImplementation` | sim | duas escritas de transferência sobrepostas, sem barreira, no mesmo `upload_cmdbuf`; hipótese se o hardware as reordena |

Uma correção ao pedido (10.3, H2a): o texto admite o upload "no `upload_cmdbuf` de `t+1`". Com o reset feito pelo `TickFrame`, isso **não** acontece: o
`TickFrame` roda depois do `Flush` do `Composite` (`renderer_vulkan.cpp:263-275`), que fecha a submissão em curso. O upload pós-reset cai numa submissão
**posterior** à da escrita. A variante "mesma submissão" de H2a fica **retirada** (continua possível por H1, que não depende de reset).

#### 10.5.2 H1: escrita em ordem sem marca, depois upload reordenável

**Verificado (a cadeia):**
1. O upload não marca o destino: `MappedUploadMemory` (`buffer_cache/buffer_cache.h:2080-2098`) e `InlineMemoryImplementation` (`:2120-2150`) não chamam
   `MarkUsage`; `CopyBuffer` (`renderer_vulkan/vk_buffer_cache.cpp:468-523`) também não.
2. A permissão é calculada **antes** da marca do uso que vem a seguir: nos binds, `SynchronizeBuffer` (`buffer_cache.h:894`, `:924`, `:962`, `:1053`, `:1235`, `:1267`...)
   precede o `MarkUsage` (`:902`, `:945`, `:1073`, `:1239`...). Por isso o bind **protege** o que ele mesmo subiu: depois do upload, o `MarkUsage` cobre a faixa ligada, que contém
   a faixa sincronizada. É o **caso de controle** (H1 não se aplica ao bind).
3. Caminhos que sincronizam ou escrevem **sem** `MarkUsage` depois: `InlineMemoryImplementation` (`:2120-2150`, `SynchronizeBuffer` em `:2132`, o payload em `:2135-2147`) e
   `ObtainCPUBuffer` (`:327-352`, usado por `vk_query_cache.cpp:1414`, `:1448`, `:1647`, por `vk_rasterizer.cpp:767` e, com `FullSynchronize` e a escrita da GPU na imagem, por
   `vk_rasterizer.cpp:1392-1396`). O rastreador é **cego** ao que esses clientes leem ou escrevem na GPU.
4. Uma escrita vai em ordem sem que o destino esteja marcado por **duas razões**, ambas em `CopyBuffer` (`vk_buffer_cache.cpp:503`: `src == StreamBuf() && can_reorder`):
   - o staging não é o stream buffer: `StagingBufferPool::Request` (`vk_staging_buffer_pool.cpp:102-107`) usa o stream só se o **total** pedido `<= region_size`
     (`stream_buffer_size / NUM_SYNCS`, `NUM_SYNCS = 16` em `vk_staging_buffer_pool.h:35`; 256 MiB / 16 = 16 MiB no Windows sem depurador, `:37-44`);
     o total de `MappedUploadMemory` é a soma das cópias (`buffer_cache.h:2084`);
   - o stream buffer está ocupado: `GetStreamBuffer` devolve `GetStagingBuffer` quando `AreRegionsActive` (`:151-154`, `:169-171`), com **qualquer** tamanho.
     Esta é a razão mais provável de ocorrer; o caso de 16 MiB é raro.
5. Um upload seguinte, com destino ainda sem marca e stream disponível, vai ao `upload_cmdbuf` (`vk_buffer_cache.cpp:503-508`), que na mesma submissão executa **antes**
   do cmdbuf principal (`vk_master_semaphore.cpp:134-148`, ordem `upload, principal`; o caminho sem `Synchronization2` em `:201`).

**Sequência (H1-a, inline duas vezes):** `InlineMemory` sobre `R`, stream ocupado → escrita em ordem `W1` no cmdbuf principal da submissão `s`, sem marca (permissão `true`, origem não-stream);
outro `InlineMemory` sobre `R` na mesma `s`, stream livre → `U2` no `upload_cmdbuf` de `s`. Execução: `U2`, depois `W1`. O valor final é o de `W1` (o mais velho); o esperado é o de `U2`.
**H1-b (cego a `ObtainCPUBuffer`):** a GPU escreve `R` por `ObtainBuffer` (`vk_rasterizer.cpp:1392-1396`, `MarkAsWritten`), sem marca; um `InlineMemory` sobre `R` (que faz
`gpu_modified_ranges.Subtract`, `buffer_cache.h:2127-2128`, e portanto sobe por cima do que a GPU escreveu) vai ao `upload_cmdbuf` da mesma submissão e executa antes da escrita da GPU.

**Alcançável:** sim, pela leitura. **Não reproduzido.** A frequência é desconhecida; o `InlineMemory` exige região registrada e modificada pela GPU (`:157`).

#### 10.5.3 H2a: o reset apaga a marca enquanto há escrita posterior pendente

Convenção de tick (verificado): `current_tick` começa em 1 e `NextTick()` devolve o valor **antes** de incrementar (`vk_master_semaphore.h:47-48`, `:77`; `vk_scheduler.cpp:387`).
`CurrentTick()` é, portanto, o valor com que a submissão **ainda aberta** será sinalizada; `MarkUsage` guarda esse valor (`vk_buffer_cache.cpp:125-128`).
`IsFree(n)` é `gpu_tick >= n`, e `gpu_tick` só avança em `Refresh()` (`vk_master_semaphore.cpp:61-77`), chamado por `Wait` e pelo `Commit` do pool de comandos
(`vk_resource_pool.cpp:36`), isto é, também na thread worker, em `AllocateWorkerCommandBuffer` depois de cada submissão (`vk_scheduler.cpp:351-353`, `:366-374`).
Threads: **D** = a que executa o rasterizador e segura `buffer_cache.mutex` (`vk_rasterizer.cpp:750`...); **W** = o worker do scheduler (`vk_scheduler.cpp:310-352`); **G** = a GPU.

| # | Thread | Trava | Tick (atual → marca) | Command buffer | O que acontece |
| --- | --- | --- | --- | --- | --- |
| 1 | D | `buffer_cache.mutex` | atual `t`; `last_usage_tick(R) = t` | principal de `t` | um draw liga `R`: `MarkUsage` marca os blocos (`buffer_cache.h:902`) |
| 2 | D | (solta) | atual `t` → `t+1` | fecha `t` | `Flush` no meio do quadro (`vk_rasterizer.cpp:1162`, `:1361`): `SubmitExecution(t)` em fila para W |
| 3 | D | `buffer_cache.mutex` | atual `t+1`; `last_usage_tick(R)` **continua `t`** | principal de `t+1` | `InlineMemoryImplementation` sobre `R' ⊂ R`: `CanReorderUpload` = `false` (marcado) → `CopyBuffer` em ordem: barreira de leitura, `W1`, barreira de escrita. **Sem `MarkUsage`** |
| 4 | D | (`Flush` sem trava) | atual `t+1` → `t+2` | fecha `t+1` | `Composite` termina com `scheduler.Flush` (`renderer_vulkan.cpp:263`); a submissão `t+1` (com `W1`) vai para W |
| 5 | G | — | `gpu_tick` ainda `< t+1` | `t` termina; `t+1` pendente ou em execução | a GPU conclui `t` |
| 6 | W | `execution_mutex` | `gpu_tick = t` | — | depois de uma submissão, `AllocateWorkerCommandBuffer` → `Commit` → `Refresh` |
| 7 | D | `buffer_cache.mutex` (`vk_rasterizer.cpp:1195`) | `IsFree(t)` = `true` | — | `RasterizerVulkan::TickFrame` → `BufferCache::TickFrame` (`buffer_cache.h:86-91`) → `BufferCacheRuntime::TickFrame` (`vk_buffer_cache.cpp:432-437`) zera as marcas de `R`, **com `W1` ainda pendente** |
| 8 | D | `buffer_cache.mutex` | atual `t+2` | `upload_cmdbuf` de `t+2` | outro upload sobre `R'` (inline ou `SynchronizeBuffer` sem marca): permissão `true`, stream → `U2` |
| 9 | W | `execution_mutex`, `submit_mutex` | sinaliza `t+2` | `[upload t+2, principal t+2]` | `SubmitQueue`: nenhuma espera pelo tick `t+1` (`vk_master_semaphore.cpp:127-233`) |
| 10 | G | — | — | — | `W1` (transferência, submissão `t+1`) e `U2` (transferência, primeiro comando de `t+2`): ver H2b |

**Caso de controle (derruba H2a por bind):** no passo 3 a escrita vem de um bind. O `SynchronizeBuffer` sobe `W1` em ordem e o `MarkUsage` seguinte faz `last_usage_tick(R) = t+1`.
O passo 7 só reinicia `R` quando `t+1` termina, isto é, depois de `W1`. **Verificado** pela ordem das linhas do item 2 de 10.5.2.
**Conclusão de H2a:** passos 1 a 9 alcançáveis pela leitura se `W1` não passa por `MarkUsage`; o passo 10 é H2b. **Não reproduzido.**
**Premissa de thread, não verificada:** `Composite` roda na thread de `RequestSyncOperation` (`gpu.cpp:376`) ou na que incrementa o syncpoint (`gpu.cpp:388`; a ação roda na thread
de quem incrementa, `host1x/syncpoint_manager.cpp:76-87`). Se é a mesma D depende do split (`puller.cpp:179-180`). O desenho usa só duas propriedades: o `TickFrame` vem depois do `Flush`
(`renderer_vulkan.cpp:275`) e toda chamada ao `BufferCache` segura `buffer_cache.mutex`. Se o `Composite` corresse em paralelo com o desenho, o `Flush` sem trava já seria um defeito próprio do scheduler, fora do T4.2.

#### 10.5.4 H2b: a dependência entre a escrita em ordem e uma transferência posterior

**Verificado, o que cada caminho grava (`vk_buffer_cache.cpp`):**
- Em ordem, `barrier = true` (os dois chamadores de upload passam `true`, `buffer_cache.h:2097`, `:2147`): barreira A (`:513-515`: origem `GRAPHICS_COMPUTE_TRANSFER` com acesso `MEMORY_WRITE`, destino `TRANSFER` leitura e escrita), a cópia (`:517`),
  barreira B (`:518-521`: origem `TRANSFER` escrita, destino `GRAPHICS_COMPUTE` leitura e escrita). Os estágios vêm de `vulkan_wrapper.h:147-151`.
- Reordenado: **só** a cópia no `upload_cmdbuf` (`:503-508`), sem barreira. A única barreira desse cmdbuf é a do fim, `TRANSFER → ALL_COMMANDS` (`vk_scheduler.cpp:404`), antes do `End`.
- Submissão: `[upload, principal]` na mesma submissão; sinaliza `ALL_COMMANDS`; **não espera** o tick anterior; a única espera é o semáforo externo, com máscara que **exclui `TRANSFER`** (`vk_master_semaphore.cpp:124-125`, `:155`, `:167`).

**Escopos:** uma barreira de pipeline ordena comandos anteriores e posteriores **na ordem de submissão da fila**, inclusive entre command buffers e submissões. A conta por par (X antes de Y):

| X (primeiro) → Y (depois) | O que ordena | Coberto? |
| --- | --- | --- |
| em ordem (`principal s`) → em ordem, qualquer submissão posterior | barreira A da segunda (origem inclui `TRANSFER` e `MEMORY_WRITE`, destino `TRANSFER`) | **sim** |
| reordenada (`upload s`) → qualquer coisa depois | barreira do fim do `upload_cmdbuf` (destino `ALL_COMMANDS`), que vem antes do principal de `s` | **sim** |
| em ordem (`principal s`) → reordenada (`upload s'`, `s' > s`) | só uma barreira com destino `TRANSFER` ou `ALL_COMMANDS` **depois** de `X` e **antes** de `Y`: a barreira A de **outra** cópia em ordem gravada depois de `X` em `s`, ou uma barreira de imagem qualquer com esse destino. A barreira B de `X` tem destino sem `TRANSFER`; a do fim do `upload_cmdbuf` de `s` vem **antes** do principal | **não, se `X` é a última transferência em ordem de `s`** |
| em ordem (`principal s`) → reordenada, **mesma** `s` | nenhuma, e `Y` executa **antes** de `X` | inversão (H1) |
| reordenada → reordenada, mesmo `upload_cmdbuf` | nenhuma | **não** (H3) |

**Conclusão de H2b:** a lacuna existe como **lacuna de especificação**: uma escrita sobre escrita sem dependência. **Hipótese** (não testável na nuvem) se a NVIDIA a executa fora de ordem.
É independente de H2a (precisa de uma escrita em ordem sobre bytes que ficaram sem marca, seja por reset, seja por H1) e H2a sem H2b é inofensivo. Registro: o caso "em ordem → em ordem" e o "reordenada → seguinte" são os que **protegem** hoje; o teste os põe em casos sem tag.

#### 10.5.5 H3: dois uploads reordenados sobrepostos no mesmo `upload_cmdbuf`

**Verificado:** dois `CopyBuffer` reordenados na mesma submissão vão ao mesmo `upload_cmdbuf` (`:503-508`) sem barreira entre eles (a do fim vem depois de todos); nenhum dos dois marca o destino, então a
permissão do segundo não vê o primeiro.
**Caminho dentro de uma única chamada (o mais direto):** em `InlineMemoryImplementation`, `SynchronizeBuffer(buffer, dest, copy_size)` (`:2132`) sobe os bytes **sujos da CPU** da região (a GPU-modificada foi
subtraída em `:2127-2128`), e logo depois o payload cobre a **mesma** região (`:2135-2147`). As duas cópias passam por `CanReorderUpload` sem marca no meio: se o stream estiver livre, **ambas** vão ao `upload_cmdbuf`.
O payload tem de vencer. Também vale para duas chamadas seguidas sobre os mesmos bytes (atualização no lugar).
**Alcançável:** sim, pela leitura, desde que a região esteja suja na CPU **e** modificada pela GPU. **Não reproduzido.** Hipótese se o hardware reordena duas escritas de transferência sem barreira.

#### 10.5.6 Quando o mecanismo surgiu, e se o T4.1 aumentou a exposição (respostas separadas)

**(1) Quando surgiu.** **Verificado:** todas as peças estão no **commit raiz** deste repositório (`e574de8`, 2026-11-06, que importa a árvore inteira; `git show e574de8:...` acha `CanReorderUpload`, o `upload_cmdbuf` e a barreira do fim,
`IsFree`/`last_usage_tick` e `AreRegionsActive`). O diff de `e574de8` até hoje nos arquivos de sincronização (`vk_buffer_cache.cpp`, `vk_staging_buffer_pool.cpp`) é **só estatística e diagnóstico**; `vk_scheduler.cpp`
e `vk_master_semaphore.cpp` não mudaram. O histórico anterior foi apagado (eden-fefw arquivado): **não é possível datar a origem aqui**. **Hipótese:** herdado do yuzu/Eden (os arquivos trazem o cabeçalho de copyright do yuzu, 2019 e 2023); não verifiquei no upstream.
A parte "o upload não marca o destino" e a divisão `GetStreamBuffer`/`GetStagingBuffer` vêm do mesmo commit raiz.

**(2) O T4.1 aumentou a exposição?** O T4.1 **não criou** nenhum dos quatro mecanismos (cada um depende de código que não mudou). **Mudou a taxa de permissões**, nos dois sentidos, por leitura de 9.2 e do legado (`tests/video_core/usage_tracker_legacy.h`; **não executado**, é UB):
- **Mais permissões (exposição maior)** em 9.2 casos 1, 4 e 5: o legado marcava e testava a palavra inteira de 4 KiB para `size < 64` ou faixa que termina na borda (em x86, por acaso do deslocamento), e o teste de uma página só ia desde o começo da página. Um upload vizinho de um uniform pequeno estava bloqueado "por acaso" e hoje é elegível. Isso alimenta **H1 e H3** (que precisam de permissão `true`) e a **premissa dos passos 3 e 8 de H2a**.
- **Menos permissões (exposição menor)** em 9.2 casos 2, 3 e 6: o legado perdia o bloco parcial final e devolvia "não usado" fora da extensão; o upload passava à frente de um uso real (a violação que o T4.1 corrigiu).
- **H2a:** a mudança do T4.1 nas marcas torna o passo 3 (escrita em ordem porque a faixa está marcada) **mais frequente** onde antes o falso negativo reordenava a escrita. Não toca `Reset` nem `last_usage_tick`.
- **H2b:** independente do rastreador; só a frequência dos pares acompanha as permissões.
- O grão de 4 B do O1 (`bb19cfd`) também mudou o conjunto de faixas que sobem (hipótese: mais cópias, e menores); efeito sobre as permissões **não medido**.
- **Saldo:** não medido. Não achei nos docs a fração de permissão do rastreador antigo (a chave `EDEN_USAGE_TRACKER_OLD` foi removida em `d5e7158`). Se o revisor quiser o número, é um build de `be1bbcb^` com a linha "Upload reordering"; **não faz parte do T4.2**.

#### 10.5.7 Arquitetura do teste

**Extração (como o `blkcmp`, 12.5; o adaptador não muda comportamento):** um header novo `video_core/buffer_cache/upload_reorder_flow.h` com as partes que **decidem**:
1. `MarkUsage` (rastreador real mais o tick) e `ResetFreeBuffers` (o laço de `BufferCacheRuntime::TickFrame` sobre uma lista de buffers, com `IsFree`);
2. a permissão (`CanReorderUpload`: `disable_buffer_reorder`, ou todas as cópias com `!IsUsed`) e a escolha do caminho (`stream && permissão` → `upload_cmdbuf`; senão em ordem), sem a estatística;
3. as sequências de `MappedUploadMemory` (da leitura ao `CopyBuffer`) e de `InlineMemoryImplementation` (da subtração GPU-modificada ao `CopyBuffer`), com um ambiente que traz `FindBuffer`, `SynchronizeBuffer` (roteirizado: devolve as cópias sujas), `Request` do staging (a origem sai do **roteiro**, e a regra `total <= region_size` é implementada **no ambiente** a partir do total, a ocupação do stream é entrada do teste), a leitura de memória e o registro de comandos;
4. as **tabelas de barreira** (máscaras de estágio e acesso de A, B e do fim) como dados `constexpr` do header.
O `BufferCache<P>` em si **não** é compilado no harness. No lado Vulkan o adaptador chama as funções acima e ganha `static_assert` ligando cada máscara da tabela à constante Vulkan correspondente, de modo que uma divergência entre a tabela do modelo e o que `CopyBuffer` grava é **erro de compilação no build do usuário** (opção preferida; a alternativa, fazer o adaptador ler as máscaras da tabela, muda o código que grava os comandos e não compila aqui).

**Três camadas, por nome:**
- **Fluxo real exercitado:** `UsageTracker` (o header real), a permissão, a escolha do caminho, o laço do reset, as sequências de upload e a ordem das chamadas (`Sync` antes do payload; upload sem `MarkUsage`; `CreateBuffer` com `MarkUsage(0, size)` e `JoinOverlap` com a faixa copiada, ambos reproduzidos na preparação pelas mesmas funções).
- **Sincronização modelada:** a fila (submissões `[upload, principal]`, na ordem de submissão), os acessos e as barreiras da tabela, o semáforo externo (máscara sem `TRANSFER`), o sinal de timeline sem espera, `gpu_tick` e `IsFree` avançados **pelo roteiro** do teste (`Complete(n)`), e o detector.
- **Adaptador só lido:** `Buffer::MarkUsage` e `ResetUsageTracking` do lado Vulkan, `CopyBuffer`, `RecordWithUploadBuffer`, `StagingBufferPool::Request`/`GetStreamBuffer` (a **decisão** stream × não-stream é roteirizada, não executada), `SubmitExecution`/`SubmitQueue`, `Refresh`, e a thread do `Composite`. O que os `static_assert` provam é só a igualdade das máscaras.

**O modelo e o detector (sincronização, não serialização):** cada acesso registra submissão, cmdbuf (`upload` ou `principal`), posição na ordem de submissão, estágio, leitura ou escrita, buffer e faixa. Cada barreira registra a posição, estágios e acessos de origem e de destino.
`Ordenado(X, Y)` (X antes de Y na ordem de submissão) vale se há barreira com `X` na origem (estágio e acesso) e `Y` no destino, ou uma **cadeia** de barreiras em posições crescentes em que o destino de uma intersecta a origem da seguinte (conservadora: pode deixar passar uma cadeia que o Vulkan não aceitaria; ver a pergunta 2). O detector devolve o **conjunto de pares sobrepostos, com ao menos uma escrita, sem `Ordenado`**; os testes comparam esse conjunto com o esperado (vazio nos casos protegidos).
**Bytes:** reexecução em dois ciclos, a ordem do **programa** (oráculo) e a ordem de **execução** (upload antes do principal, submissões em fila); a diferença nos bytes finais e nos valores lidos por um draw é a inversão de H1. Entre submissões o modelo executa em ordem de fila, então uma corrida de H2a/H2b/H3 **não aparece nos bytes**, só no detector; isso fica dito em cada caso.
Não modelado: visibilidade da escrita do host no stream buffer, filas diferentes, a reutilização das regiões do stream (cuidada pelo pool, `sync_ticks`).

#### 10.5.8 Casos (cada um com as três camadas)

`S` = o caso irmão, **sem tag**, verifica a montagem e **todas** as pré-condições (marcas antes, ticks, `IsFree`, caminho escolhido, permissões) e **não** afirma a propriedade violada. `T` = o caso com `[!shouldfail]`, mesma montagem, e a **única** afirmação que falha é a da propriedade violada.

| # | Caso | Fluxo real | Sincronização modelada | Adaptador só lido | Tag |
| --- | --- | --- | --- | --- | --- |
| 1 | 10.2-1: upload sobre bytes usados por um draw do mesmo cmdbuf não passa à frente | `MarkUsage`, permissão, caminho | uso (leitura) no principal, cópia em ordem com A e B; oráculo de leitura | `CopyBuffer` | — |
| 2 | 10.2-2: região independente continua elegível (não passa com "nunca reordenar") | idem, destino em outro bloco | upload no `upload_cmdbuf`; barreira do fim | `RecordWithUploadBuffer` | — |
| 3 | 10.2-3a: uso em `t`, upload em `t+1` (fronteira), sem reset | idem + `Flush` roteirizado | duas submissões, ticks | `SubmitExecution` | — |
| 4 | 10.2-3b: reset **antes** de `IsFree(t)` (a marca fica) | `ResetFreeBuffers` com `IsFree` roteirizado | `Complete` não chamado | `Refresh`, `IsFree` | — |
| 5 | 10.2-3b: reset **depois** de `IsFree(t)` (volta a ser elegível) | idem | `Complete(t)` | idem | — |
| 6 | born-marked: `CreateBuffer` marca o buffer inteiro; `JoinOverlap` marca a faixa copiada; elegível só depois do primeiro reset | `MarkUsage(0, size)` e `MarkUsage(dst, size)` | tick de criação | `CreateBuffer` (só lido) | — |
| 7 | H1 controle: escrita por bind, a marca vem depois, `U2` bloqueado | sequência do bind (`Sync`, depois `MarkUsage`) | cópia em ordem | `StagingBufferPool::Request` | — |
| 8 | H1-a **S**: inline duas vezes, a primeira em ordem (stream ocupado), sem marca | `RunInline` ×2 | `W1` principal, `U2` em `upload`; pares | `GetStreamBuffer` (roteirizado) | — |
| 9 | H1-a **T**: bytes finais = oráculo | idem | execução: `upload` antes do principal | idem | `[!shouldfail]` |
| 10 | H2a controle: escrita por bind, o `last_usage_tick` renova, o reset espera `t+1` | `ResetFreeBuffers` | `Complete(t)`, depois `Complete(t+1)` | `Refresh` | — |
| 11 | H2a **S**: passos 1 a 9 da tabela de 10.5.3, com thread, trava e tick **registrados no roteiro** | sequência completa, sem zerar o rastreador à mão | `W1` em `t+1`, `U2` em `t+2` | `TickFrame`, `Composite` | — |
| 12 | H2a **T**: nenhum par sem dependência (o par `W1`/`U2`) | idem | detector | idem | `[!shouldfail]` |
| 13 | H2b protegido: em ordem → em ordem, submissões diferentes | permissão `false` | A da segunda cobre | `CopyBuffer` | — |
| 14 | H2b protegido: reordenada → seguinte | — | barreira do fim | `SubmitExecution` | — |
| 15 | H2b **S**: em ordem (última transferência em ordem de `s`) → reordenada em `s'` | montagem e marcas | pares do detector, **sem asserção** sobre o par | idem | — |
| 16 | H2b **T**: nenhum par `W1`/`U2` sem dependência | idem | detector | idem | `[!shouldfail]` |
| 17 | H3 controle: segundo upload depois de um uso que marca, bloqueado | idem | em ordem | `CopyBuffer` | — |
| 18 | H3 **S**: `InlineMemoryImplementation` única, sujo na CPU + modificado pela GPU, as duas cópias no `upload` | `RunInline` com `Sync` roteirizado | duas escritas no mesmo cmdbuf | `Request` | — |
| 19 | H3 **T**: nenhum par sobreposto de transferência sem dependência no `upload_cmdbuf` | idem | detector | idem | `[!shouldfail]` |
| 20 | H3 **S**: duas chamadas seguidas sobre os mesmos bytes | `RunInline` ×2 | idem | idem | — |
| 21 | H3 **T**: idem 19 para as duas chamadas | idem | idem | idem | `[!shouldfail]` |
| 22 | tamanho zero: `Track` e `IsUsed` (T-4) dentro do fluxo; a cópia de tamanho zero é elegível e não marca | rastreador real | cópia vazia | `vkCmdCopyBuffer` com região vazia (só lido) | — |
| 23 | faixa que cruza a página de 4 KiB do rastreador | rastreador real | caminho por permissão | — | — |
| 24 | `disable_buffer_reorder`: tudo em ordem, nenhum `upload_cmdbuf` | permissão | só A e B | `Settings` | — |
| 25 | limite de staging pelo **total** de várias cópias (cada uma `<= region_size`, soma `>`): em ordem apesar da permissão | `RunMapped` | caminho em ordem | `Request` (regra no ambiente) | — |
| 26 | detector, autoteste positivo: trace montado à mão com a lacuna do 10.5.4 | — | detector | — | — |
| 27 | detector, autoteste negativo: o mesmo trace com a barreira presente | — | detector | — | — |
| 28 | sequência aleatória (sementes 11 e 12) com `Flush`, `Complete` e `TickFrame` no meio, contra oráculo e detector; a asserção é o **conjunto** de pares sem dependência = o previsto pela regra, **mais** bytes iguais ao oráculo só onde não há H1 | tudo | tudo | — | — |

**Contagem do T4.2 (estimativa de desenho, a recontar na entrega):** 28 casos, **5** `[!shouldfail]` (9, 12, 16, 19, 21) e 23 sem tag. Os 135 do harness de hoje não entram na conta.
**Onde roda:** um harness próprio, `tools/upload-reorder-harness/run.sh`, com um arquivo Catch2 `src/tests/video_core/upload_reorder.cpp`, na forma do `list-diag-harness`: `-O2` e ASan+UBSan, cada um também em ordem aleatória (`--order rand`, sementes 11 e 12). TSan fica de fora (o modelo é de uma thread; as threads de 10.5.3 são **rótulos do roteiro**, e dizê-lo é preferível a fingir concorrência). Motivo do harness separado: contagem e tempo próprios, e o `list_diag.cpp` já é o arquivo mais longo do projeto.

#### 10.5.9 Mutações (no código real; nada de gancho de mutação no header de produção)

Cada mutação é um `sed` sobre uma **cópia** do header no scratchpad, compilada no lugar do original; o script confere que o `sed` mudou o arquivo (mutação que não aplicou falha o script). O resultado previsto abaixo é **previsão de leitura**, a confirmar na entrega.

| Mutação | Deve derrubar |
| --- | --- |
| `CanReorderUpload` sempre `true` | 1, 3, 4, 7, 10, 17, 24 (e a asserção "permissão" do 6) |
| `CanReorderUpload` sempre `false` | 2, 5 (região independente / depois do `IsFree`) e a contagem de `upload_cmdbuf` do 28 |
| `Track` sem efeito | 1, 3, 4, 7, 10, 17 |
| `Track` sem atualizar `last_usage_tick` | 10 (o reset passa a limpar cedo), 3 |
| `TickFrame` sem o `IsFree` (reset sempre) | 4, 10 |
| reordenar também fora do stream buffer | 25, e a pré-condição de 8 e 11 (caminho em ordem esperado) |
| remover a barreira A da tabela | 13 (o par em ordem → em ordem aparece sem dependência), 27 |
| remover a barreira do fim do `upload_cmdbuf` da tabela | 14, 27 |
| trocar o destino da barreira B para incluir `TRANSFER` | **15 e 16 deixam de falhar**: o `[!shouldfail]` do 16 passa, e o harness acusa o caso como `shouldfail` que passou (confirma que a tag não mascara) |

#### 10.5.10 Entrega: o que não compila, o que só o build do usuário confirma

- Não compilam na nuvem: `renderer_vulkan/vk_buffer_cache.cpp` (chama as funções extraídas, com os `static_assert`), `buffer_cache/buffer_cache.h` (as duas sequências passam a chamar o fluxo extraído; template, só instanciado no build). O header novo e o teste compilam no harness.
- Só o build do usuário confirma: que o adaptador chama cada função extraída com os mesmos argumentos do código de antes (lido, como no `blkcmp`); os `static_assert` das máscaras; e **nada do comportamento do hardware** (H2b e H3 seguem hipóteses de driver).

#### 10.5.11 Perguntas ao revisor

1. **A cadeia de barreiras do detector** (10.5.7) é conservadora em um sentido e pode ser generosa no outro. A regra da cadeia deve ser a do Vulkan (exige comando intermediário com estágio na interseção) ou a simplificada? Proponho a simplificada com os autotestes 26 e 27 e um caso extra se o revisor discordar.
2. **Escopo de H1-b** (`ObtainCPUBuffer` cego): fica no desenho como variante de H1, com o caso 8/9 só para o inline. Quer um caso próprio do `ObtainBuffer`, que exige modelar `MarkAsWritten` e `gpu_modified_ranges` no ambiente?
3. **Premissa de thread do `Composite`** (10.5.3): fica como premissa declarada. Se o revisor quiser a resposta, é leitura de `puller.cpp:179-180` e do split; não é parte do T4.2.

**Não faz (inalterado):** consertar H1, H2a, H2b ou H3; mudar a política de reordenação; tocar o `UsageTracker` (o contrato é o de 9.1).

#### 10.5.12 Conferência do planejador (sobre `dc6b607`, antes do revisor)

**Conferido no código (bate com o desenho):**
- o recuo do stream para outro staging quando as regiões estão ativas, com qualquer tamanho
  (`vk_staging_buffer_pool.cpp:150-154`, `:166-171`): é a via provável de H1, mais que os 16 MiB;
- `ObtainCPUBuffer` sincroniza e marca como escrito sem `MarkUsage` (`buffer_cache.h:327-352`);
- `SynchronizeBuffer` → `UploadMemory` → `MappedUploadMemory` (`:1982-2025`, `:2044-2049`): no inline, as duas cópias
  (sujas da CPU e payload) passam por `CanReorderUpload` sem marca entre elas (H3 numa chamada);
- as barreiras A e B (`vk_buffer_cache.cpp:510-521`) e o fim do `upload_cmdbuf` (`vk_scheduler.cpp:404`);
- os `Flush` no meio do quadro (`vk_rasterizer.cpp:1158-1163`, `:1358-1363`);
- a barreira do fim de passada (`vk_scheduler.cpp:511-513`) vai para `GRAPHICS_COMPUTE`, sem `TRANSFER`. A de
  transform feedback (`:521-523`) inclui `TRANSFER` como destino, mas só tem `TRANSFORM_FEEDBACK` na origem. Nenhuma
  das duas fecha a lacuna de H2b sozinha, o que confere com a tabela de 10.5.4.

**Pontos para o revisor decidir (o planejador não aceitou nem recusou):**
1. **A retirada da variante "mesma submissão" de H2a se apoia na premissa de thread, que não foi verificada.** Isso
   contraria `AGENTS.md` 5.4. O `Composite` roda na ação de syncpoint, na thread de quem incrementa
   (`gpu.cpp:372-393`, `syncpoint_manager.cpp:76-87`). Entre os chamadores de `IncrementGuest` estão
   `host1x/sync_manager.cpp:43`, `cdma_pusher.cpp:111` e `native_video_decoder.cpp:129`, `:604`, este último numa
   thread de serviço. Se um `Composite` com fences roda fora da thread que grava, o `Flush` sem trava e o `TickFrame`
   podem intercalar com a gravação. Proposta: a variante fica como **hipótese dependente da premissa**, não retirada, e
   a premissa vira item aberto à parte (possível corrida do scheduler, fora do T4.2). Pergunta 3 do codador.
2. **A extração toca o caminho comum.** O `blkcmp` era diagnóstico desligado; aqui o adaptador entra em
   `MappedUploadMemory`, `InlineMemoryImplementation`, `CanReorderUpload`, na escolha do caminho e no `TickFrame`, sempre
   ligados. "Sem mudança de comportamento" é lido. Proposta: build do usuário com uma rodada por braço do tempo da
   trás por draw (`AGENTS.md` 7), `dev` antes e depois. Repetir alternando só se passar do ruído.
3. **Os `static_assert` provam só as máscaras.** A presença e a ordem das barreiras (A, cópia, B; o fim do
   `upload_cmdbuf` antes do `End`; `[upload, principal]` na submissão) continuam **só lidas**. As mutações da tabela de
   barreiras exercitam o detector, não o código que grava. O desenho as lista entre as mutações "no código real"; o
   rótulo certo é "do modelo". Alternativa que o revisor pode preferir: o fluxo extraído emite a sequência de comandos
   e o adaptador a grava. Isso muda o código que grava, que não compila na nuvem.
4. **Caso 28: o "conjunto previsto pela regra" não pode vir do próprio detector.** Se a previsão usar a mesma conta
   de `Ordenado`, o caso é tautológico. Proposta: a previsão sai da classificação por padrão da tabela de 10.5.4,
   escrita à parte. Ou o caso afirma só propriedades: nenhum par nos padrões protegidos, e os pares nos padrões
   desprotegidos aparecem.

#### 10.5.13 Revisão 2 (revisor, sobre `f2d6e11`; decisões para implementação)

**Veredito: desenho aprovado com os ajustes obrigatórios abaixo, a incorporar no código e na documentação da entrega.**
Não precisa de outra rodada de desenho para esses ajustes; uma mudança de mecanismo ou ampliação de escopo volta ao
desenho. A aprovação é do desenho, não da correção da GPU: nenhuma reprodução, compilação, mutação ou medição foi
executada nesta revisão. H1/H2a/H2b/H3 não são consertadas pelo T4.2. Contratos responsáveis: memória e sincronização
(`architecture-plan.md` 2.2; `gpu-contract-inventory.md` 2, consumidor C16).

**Decisões dos quatro pontos do planejador (10.5.12):**

1. **Aceita a ressalva de thread.** A retirada incondicional da variante de H2a na mesma submissão fica **retirada**.
   No roteiro com um único produtor D, o `Flush` fecha a escrita antes do reset e o próximo upload é de submissão
   posterior. Isso é uma conclusão **condicional**, não uma prova para todas as threads reais. Verificado:
   `gpu.cpp:372-393` registra a ação; sem fences executa `Composite` na requisição, com fences o executa no callback;
   `host1x/syncpoint_manager.cpp:13-24` também pode executar a ação imediatamente no registro e `:76-87` executa ações
   na thread que incrementa. `gpu_thread.cpp:81-82` encaminha `TickWork` para a trás com split, mas não encaminha esses
   callbacks de volta para ela. O decodificador também incrementa (`core/hle/service/am/service/native_video_decoder.cpp:129,604`).
   Falta provar quais produtores podem satisfazer as fences de um `Composite` e a exclusão com quem grava. Registre
   como item aberto próprio: **possível corrida do scheduler/Composite, sem reprodução e sem conserto neste item**.
   A variante na mesma submissão permanece hipótese dependente dessa investigação; não ganha `[!shouldfail]` nem
   roteiro de concorrência inventado no harness de uma thread. A versão posterior de H2a continua testável no modelo.
2. **Aceito build e A/B por tocar caminho sempre ligado.** Comparar o pai imediato da extração com a extração, mesma
   configuração e cena, `Release`, estatísticas nos dois braços e janela de `AGENTS.md` 7. Uma rodada por braço é
   triagem do tempo da trás por draw, não prova de ausência de custo. Repetir alternando se houver resultado acima do
   ruído, inesperado ou decisão sobre regressão; aplicar os orçamentos do projeto. Sem build do usuário e medição,
   a entrega é "harness validado; adaptador/custo pendentes", não "sem mudança comprovada". Enumerar os arquivos
   efetivamente tocados que não compilam na nuvem, inclusive `vk_scheduler.cpp`/`vk_master_semaphore.cpp` se afetados.
3. **Escolhida a emissão compartilhada, não apenas tabelas duplicadas.** Extrair também a receita mínima que emite
   A → cópia → B, condicionada a `barrier`, e o ramo reordenado sem essas barreiras, para código usado pela produção
   e pelo sink de teste. A presença e a posição da barreira final antes do `End`, e a ordem `[upload, principal]`
   entregue à submissão, devem igualmente sair de pequenas receitas compartilhadas com os respectivos chamadores.
   Não é necessário extrair o scheduler nem implementar Vulkan no harness. As receitas podem ser templates com
   callbacks finos; o teste registra as operações e as traduz para o modelo. `static_assert` continua útil para a
   tradução de máscaras, mas não prova presença, chamada nem posição. Esperados dos traces são literais escritos
   à parte; não são gerados pela própria receita. Remover A ou a barreira final **da receita chamada em produção**
   deve derrubar um caso normal identificado. Alteração só de uma tabela do detector é mutação **do modelo** e
   não satisfaz esse requisito. O encaminhamento das receitas às APIs Vulkan e o agendamento real seguem só lidos
   e compilados pelo usuário. Preservar retornos por handles nulos, `barrier=false`, contexto fora de render pass
   apenas no ramo original, capturas/lifetimes, offsets de staging, diagnóstico e estatísticas nos mesmos pontos;
   não acrescentar barreiras ou corrigir os defeitos durante a extração.
4. **Aceita a exigência de previsão independente para o caso 28, com escopo limitado.** Gerar famílias conhecidas
   dos casos dirigidos, com faixas, payloads e pontos de `Flush`/conclusão/reset variados. Cada família tem seus
   pares esperados enumerados por identidade de acesso, à parte do detector, sem chamar `Ordenado`, seu grafo ou
   sua busca de caminhos. Não classificar só pelo nome da família: a montagem precisa garantir as pré-condições,
   incluindo ausência de barreiras intervenientes. Comparar conjuntos exatos, com cardinalidade e identidades.
   Não aprovar uma sequência arbitrária cujo esperado seja uma cópia do algoritmo sob teste. Bytes/leituras usam
   um oráculo independente de ordem do programa; nos cenários com corrida, a execução serial do modelo não é
   prova de comportamento da GPU. Manter a falha de H1 nos casos dirigidos, sem excluir divergências desconhecidas
   do aleatório por uma consulta ao próprio detector.

**Respostas às três perguntas do codador (10.5.11):**

1. **Regra do Vulkan, não a simplificação proposta.** A interseção exigida é entre conjuntos de operações nos
   escopos de sincronização, não apenas o `AND` dos bits de estágio. O detector deve distinguir dependência de
   execução e de memória: WAR precisa de execução; RAW e WAW precisam também de disponibilidade/visibilidade,
   com acessos cobertos na origem e no destino. Em cadeias, verificar os escopos das operações e os acessos das
   extremidades; não exigir coincidência de acessos em cada elo como se fossem bits de estágio. Respeitar posição
   na fila, expansão de `ALL_COMMANDS`/`ALL_GRAPHICS`, significado de `MEMORY_READ`/`MEMORY_WRITE` e escopo de
   recurso/faixa das barreiras. Uma barreira de imagem não torna automaticamente disponíveis os writes de um
   buffer. O predicado da tabela 10.5.4 é aplicável só quando esses requisitos estão satisfeitos.
   O harness pode suportar apenas o subconjunto usado pelos casos, com entrada não suportada rejeitada
   explicitamente; não a aceitar como "ordenada". Adicionar autotestes normativos: cadeia com interseção de
   operações válida e inválida; mesmo estágio com acessos insuficientes (RAW/WAW continuam acusados); WAR com
   dependência apenas de execução; recurso/faixa independente; ausência de ordenação entre dois uploads apenas
   pela barreira posterior a ambos. Os casos 26/27 sozinhos não bastam. Fonte consultada nesta revisão:
   [Vulkan, execution dependency chains](https://github.com/KhronosGroup/Vulkan-Docs/blob/main/chapters/synchronization.adoc#synchronization-dependencies-chains)
   e a seção `synchronization-dependencies-memory` no mesmo arquivo. TSan não substituiria essa verificação.
2. **Não exigir um caso próprio de `ObtainBuffer` neste T4.2.** H1-a pelo inline já cobre o mecanismo comum de
   inversão; H1-b fica como variante **lida, sem cobertura executada do cliente**, incluindo a chamada real de
   DMA em `vk_rasterizer.cpp:1392-1410`. Não modelar `MarkAsWritten` nem a coerência inteira para inflar a cobertura.
   Uma garantia futura para os clientes de `ObtainCPUBuffer` exige item e casos próprios; o T4.2 não a fornece.
3. **A premissa de thread não autoriza retirar a variante.** Vale a decisão 1 acima: conclusão posterior apenas
   sob produtor único, variante na mesma submissão ainda hipótese e investigação de ownership em item aberto.
   Não precisa solucionar a corrida hipotética para implementar o harness com seu limite declarado.

**Outros ajustes obrigatórios encontrados na revisão:**

- **Preparação e alcance do inline.** Os casos 6/8/18/20 reproduzem partes da montagem; não executam o
  `CreateBuffer`, `JoinOverlap`, `SynchronizeBuffer` nem o filtro público de `InlineMemory` completos. Nomear essas
  partes como preparação/modelo, não fluxo real coberto. Verificado: o primeiro inline subtrai a faixa GPU-modificada
  (`buffer_cache.h:2128`), mas o segundo `InlineMemory` público só entra se sua página ainda tiver bytes
  GPU-modificados (`:2108-2111`). Para H1-a/duas chamadas, fixar R como subfaixa da página e manter uma faixa vizinha
  GPU-modificada fora de R; registrar essas pré-condições no irmão. Em H3 de chamada única, o roteiro de `Sync`
  precisa entregar cópias CPU-sujas que de fato sobrepõem o payload **depois** da subtração, sem uma criação/junção
  de buffer que marque o destino. Não basta programar duas respostas `stream=true`. Usar payloads distintos quando
  o teste compara bytes. Manter controle H1 sem depender da ocupação: total de várias cópias `> region_size`,
  depois payload pequeno `<= region_size`, no mesmo buffer existente e sem marca entre eles. Ocupado → livre é
  alternativa roteirizada, de frequência desconhecida; retirar "mais provável" sem medição. O limiar Windows sem
  depurador é 16 MiB (`256 MiB / 16`), não o valor aproximado de 8 MiB do relato inicial.
- **Conclusão e ticks.** O passo 6 de 10.5.3 é possibilidade, não ação automática: `ResourcePool::Commit` só chama
  `Refresh` quando não encontra recurso livre (`vk_resource_pool.cpp:34-37`). O roteiro deve declarar observação
  possível da conclusão de t, mantendo t+1 pendente, sem afirmar uma frequência. `Complete(n)` só é permitido para
  submissão já enviada, é monotônico, e prova conclusão de seus acessos e dos anteriores; não conclui submissão
  aberta nem cria espera pelo tick anterior. Testar antes/no limite/depois do tick e impedir reset manual oculto.
- **Tamanho zero (caso 22).** T-4 de `UsageTracker` permanece. Remover a afirmação de que uma região de cópia vazia
  é uma operação Vulkan válida: [VUID-VkBufferCopy-size-01988](https://github.com/KhronosGroup/Vulkan-Docs/blob/main/chapters/commonvalidity/buffer_copy_common.adoc)
  exige `size > 0`. Testar marca/consulta de tamanho zero e a decisão de permissão separadamente; uma tentativa de
  cópia vazia no modelo deve ser identificada como entrada inválida, sem consertar produção neste item. Preservar
  a semântica atual do wrapper: `MarkUsage(…, 0)` ainda atualiza `last_usage_tick` (`vk_buffer_cache.cpp:125-128`).
- **Sensibilidade e tags.** Irmãos S afirmam também a presença e a identidade do defeito esperado (par específico
  ou inversão), com asserts normais; T tem somente a asserção normativa que deve falhar. Nas mutações, executar e
  relatar os casos alvo individualmente: falha global por outro `[!shouldfail]` que passou não conta. A mutação B
  com destino incluindo `TRANSFER` deve eliminar o par de H2b e provocar o `XPASS` de 16; 15 é irmão **sem tag**,
  não um segundo caso de falha esperada. Não prometer que ela conserta H3 ou todo o mecanismo. Recontar os casos
  após os autotestes adicionais; 28/5 são estimativa anterior, não critério fixo de aceite.

**Critério para a próxima entrega:** receitas usadas em produção e no harness, traces esperados independentes,
detector com os autotestes acima, casos e mutações identificados, tags verificadas individualmente, nenhum conserto
de H1/H2/H3, nenhuma alteração do contrato do `UsageTracker`. Rodar o harness próprio em `-O2` e ASan+UBSan com as
ordens/sementes de 10.5.8; rodar o `list-diag-harness` pelos chamadores/diagnóstico afetados. Relatar contagens reais,
mutações que compilaram, limites só lidos e o build/A-B pendentes. Depois: revisão do diff e validação do usuário;
se os defeitos se confirmarem, desenho de conserto próprio antes da L4.

### 10.6 Implementação do T4.2 (codador, sobre `1fb1dc3`; 10.5.13 prevalece sobre 10.5)

**Commits (um por assunto):** `64c6fd8` (o header `buffer_cache/upload_reorder_flow.h` e o lado `BufferCache`: `UploadEnv`),
`f7d96de` (`BufferCacheRuntime`: `MarkUsage`, reset, permissão, caminho, receita de cópia), `56ec9e2` (a barreira antes do `End` e a
ordem `[upload, principal]`), `d1436ab` (o harness), e os commits de documentação e de handoff que fecham a sessão. Nada de
H1, H2a, H2b ou H3 foi consertado; o `UsageTracker` e a política de reordenação não foram tocados.

**O que saiu do código de produção para o header (usado pelos dois lados):**
- `MarkUsage` (rastreador real mais o tick), `ResetFreeBuffers` (o laço do `TickFrame` com `IsFree`);
- `CanReorderUpload` e `UsesUploadCmdbuf` (permissão e escolha do caminho);
- `RecordCopyPath` (os dois ramos de `CopyBuffer`) e `EmitInOrderCopy` (A → cópia → B, com A e B só se `barrier`);
- `EmitSubmissionEnd` (a barreira do fim do `upload_cmdbuf`, depois `End` do upload e `End` do principal) e `SubmitOrder` (a ordem
  entregue à fila, nos quatro caminhos de `MasterSemaphore`);
- `RunMappedUpload` e `RunInlineMemory` (as sequências), com `BufferCache::UploadEnv` como adaptador fino;
- as descrições das três barreiras (`kBarrierA`, `kBarrierB`, `kBarrierUploadEnd`), com os valores numéricos do Vulkan; o lado Vulkan
  tem `static_assert` entre elas e as constantes `VK_*` (`vk_buffer_cache.cpp` e `vk_scheduler.cpp`), erro de compilação se divergirem.

**Preservado (10.5.13, decisão 3), por leitura do diff, não por teste:** o retorno para handles nulos (antes da receita), `barrier = false`
(A e B omitidos, o contexto fora de render pass continua pedido), o pedido de contexto fora de render pass **só no ramo em ordem**, as
capturas por cópia (`vk_copies`, `src_buffer`, `dst_buffer`, `barrier`), o offset do staging (`copy.src_offset += offset`), as
estatísticas (`NoteCopyPath` no `CopyBuffer`, `NoteReorderPermission` em `UploadEnv::NotePermission`, ambos sob `Enabled()`) e o gancho
do `blkcmp` primeiro. A ordem em que a submissão grava (`Barreira`, `End` do upload, `End` do principal, `on_submit`, trava, `SubmitQueue`)
é a de antes; `on_submit` e a trava ficam no scheduler.

**Correções ao desenho que o harness impôs (verificadas nos casos; 10.5 fica como histórico):**
1. **A lacuna de H2b só existe com submissões adjacentes.** A barreira do fim do `upload_cmdbuf` de uma submissão intermediária (mesmo vazia)
   fica entre a escrita em ordem e o upload de duas submissões depois, e ordena os dois (origem `TRANSFER`, destino `ALL_COMMANDS`). A
   tabela de 10.5.4 dizia "qualquer submissão posterior": retirado. Casos: `H2b, one more submission in between`, `H2a, an intervening
   submission`, e o aleatório com `gap` 1 a 3. A lacuna de H2a (upload no quadro seguinte ao reset) continua alcançável.
2. **H1 não é um par sem dependência, é uma ordem invertida.** A barreira A da escrita em ordem fica depois do upload (o `upload_cmdbuf`
   executa antes) e ordena o par **na ordem da fila**; o defeito é que a ordem da fila é o inverso da do programa. O detector devolve
   nenhum par; a identidade de H1 é `Inversions` (posição na fila contra o número da operação do programa) mais os bytes finais contra o
   oráculo. O irmão afirma a inversão e o `[!shouldfail]` afirma só os bytes.
3. **"Mais provável" retirado** para a ocupação do stream: H1 por tamanho (total acima do limite) é o controle que não depende de ocupação;
   ocupação livre → ocupada fica como alternativa roteirizada, de frequência desconhecida (caso próprio, sem tag).
4. **A variante de H2a na mesma submissão continua hipótese**, dependente da premissa de thread do `Composite` (10.5.13, decisão 1). Sem
   caso, sem `[!shouldfail]`, sem concorrência inventada. **Item aberto próprio:** possível corrida do scheduler/`Composite` (quem satisfaz
   as fences de um `Composite` e a exclusão com quem grava). Sem reprodução e sem conserto neste item.
5. O passo 6 de 10.5.3 (a observação da conclusão pelo worker) é **possibilidade**: o roteiro de H2a o registra como tal.

**O harness (`tools/upload-reorder-harness/`, `src/tests/video_core/upload_reorder.cpp`, README no diretório):**
- Camadas por caso (REAL, MODELO, SÓ LIDO) no cabeçalho do arquivo e no README. Esperados dos traços das receitas são literais escritos no
  teste, não gerados pela receita. O ambiente roteirizado entrega `Synchronize` (cópias sujas pela CPU menos as modificadas pela GPU), a
  origem do staging (stream só se o total cabe e não está ocupado, regra do `Request` modelada) e o filtro público do `InlineMemory`
  (modelado: a página ainda precisa de bytes modificados pela GPU). O `CreateBuffer`/`JoinOverlap`/`SynchronizeBuffer` completos
  **não** são executados; o caso do buffer que nasce marcado é preparação modelada.
- **Montagem alcançável do inline:** R é subfaixa da página 0 e uma faixa vizinha N, na mesma página, fica modificada pela GPU; o primeiro
  inline subtrai só R, o segundo ainda passa pelo filtro. H3 de chamada única: os bytes sujos pela CPU de R sobrepõem o payload depois da
  subtração, sem criação de buffer que marque o destino; payloads distintos em todos os casos que comparam bytes.
- **Detector pela regra do Vulkan:** dependência de execução e de memória separadas (WAR só exige execução; RAW e WAW exigem as duas),
  escopos pela posição na fila, entre command buffers e submissões; cadeias exigem uma operação no escopo de destino da barreira anterior
  e de origem da seguinte; acessos das extremidades; faixa e recurso da barreira de buffer; barreira de imagem não disponibiliza escrita de
  buffer; `ALL_COMMANDS`/`ALL_GRAPHICS` expandidos, estágios gráficos em ordem lógica; `MEMORY_READ` não cobre escrita. Entrada fora do
  subconjunto (estágio ou acesso desconhecido, acesso com estágio não concreto, faixa vazia, comando em submissão não enviada) lança
  `Unsupported`. Autotestes normativos: 14 casos `detector:`.
- **Tempo e conclusão:** `Complete(n)` só para submissão enviada, monotônico, lança em caso contrário; o reset vem só de `ResetFreeBuffers`
  (o `run.sh` confere que o teste só menciona `ResetUsageTracking` onde o define); antes, no limite e depois do tick (caso `10.2-3`).
- **Tamanho zero:** `Track`/`IsUsed` com tamanho zero (T-4) e a atualização do tick ficam como estão; a permissão de uma cópia vazia é decidida
  à parte; uma cópia vazia no modelo é **entrada inválida** (`VUID-VkBufferCopy-size-01988`), rejeitada pelo detector e pela execução,
  sem consertar a produção.
- **Aleatório por famílias:** nove famílias (as montagens dirigidas, com faixas, payloads, `gap` e `Flush`/conclusão/reset variados, e ruído em
  outro buffer em faixas disjuntas). Cada família tem os **pares sem dependência** e as **inversões** esperados enumerados pelo número das
  operações que a montagem emitiu e pela regra da família (adjacência, sem marca, mesma chamada), sem chamar `Analyze`; comparação do conjunto
  exato (cardinalidade e identidades); bytes pelo oráculo da ordem do programa, com inversão esperada só nas famílias de H1. A execução
  serial do modelo **não** é prova do comportamento da GPU nos cenários com corrida: ali só o detector fala.

**Contagens (execuções reais, `sh tools/upload-reorder-harness/run.sh`):** 53 casos (14 `detector:`, 5 `[!shouldfail]`, 34 de fluxo, receita e
hipóteses), por execução `53 | 48 passed | 5 failed as expected`; `-O2` e ASan+UBSan, cada um na ordem declarada (semente 1) e em ordem
aleatória com `--rng-seed` 11 e 12 (e `UPLOAD_REORDER_SEED` igual); o caso aleatório faz 300 iterações por execução. Cada `[!shouldfail]` rodado
sozinho termina com exatamente uma asserção falha esperada (o `run.sh` confere). `list-diag-harness`: 135 casos, 132 passed e 3 failed as
expected em cada execução (ver a entrega).

**Mutações (`mutants.sh`, saída completa em `history/coder-t42-mutants.md`; 17 mutações compilaram, nenhuma ficou de fora).** Controle do laço: 0 de 53
casos falham sem mutação. Os alvos derrubados um a um (os `[!shouldfail]` que passam aparecem como falha):

| Mutação | Casos derrubados, entre outros |
| --- | --- |
| remover A (`sink.BarrierA()` da receita de produção) | `recipe: in-order copy`, `10.2-1`, `10.2-3 boundary`, `H1 control`, `H2a sibling/control/intervening`, `H2b barrier A`, o aleatório |
| remover a barreira final (`UploadEndBarrier()` da receita de produção) | `recipe: end of a submission`, `recipe: a reordered upload is ordered ... by the barrier at the end`, `H2a/H2b intervening`, `H3 sibling`, o aleatório |
| trocar a ordem `[upload, principal]` | `recipe: end of a submission`, `recipe: reordered upload feeds a draw`, `H1` (irmão, tag e ocupação), `H2a/H2b` (irmão e tag), `H3 control`, o aleatório |
| remover B da receita | 5 casos (a receita em ordem, o irmão de H2a/H2b e as tags) |
| permissão sempre verdadeira / sempre falsa | 14 / 19 casos; `10.2-2` (região independente) e `10.2-3` falham na segunda |
| `Track` sem efeito, tick sem atualizar, reset sem `IsFree` | 14, 8 e 3 casos (`H2a control`, `10.2-3`) |
| reordenar fora do stream, ignorar `disable_buffer_reorder` | 8 e 2 casos |
| `barrier` ignorado no ramo em ordem, render pass no ramo reordenado, diagnóstico por último, offset do staging não aplicado | 1 caso cada (o caso literal de cada receita) |
| **modelo:** B com destino incluindo `TRANSFER` | os irmãos de H2a/H2b falham e as tags `H2a no pair` e `H2b no pair` passam (XPASS) |
| **modelo:** barreira entre as cópias reordenadas | os irmãos de H3 falham e as duas tags `H3 no pair` passam (XPASS); não conserta H1 nem H2 |

**Não compilam na nuvem (primeira compilação no build do usuário):** `buffer_cache/buffer_cache.h` (os dois métodos e `UploadEnv`, template),
`buffer_cache/buffer_cache_base.h` (a declaração de `UploadEnv`), `renderer_vulkan/vk_buffer_cache.cpp`, `renderer_vulkan/vk_scheduler.cpp` e
`renderer_vulkan/vk_master_semaphore.cpp`. O header novo e o teste compilam e rodam aqui. `src/tests/CMakeLists.txt` ganhou o arquivo de teste.

**Só o build do usuário e o A/B confirmam:** a compilação desses cinco arquivos e os `static_assert` das máscaras; que os adaptadores
chamam as funções com os argumentos de antes (lido); o custo, por tocar o caminho sempre ligado: A/B do pai imediato da extração (`1fb1dc3`)
contra `56ec9e2` (ou o `dev` que o contenha), `Release`, mesma configuração e cena, `EDEN_BACK_THREAD_STATS=1` nos dois braços, janela de
`AGENTS.md` 7, uma rodada por braço como triagem do tempo da trás por draw e repetição alternada se passar do ruído. Sem isso, a entrega é
"harness validado; adaptador e custo pendentes". **Nada do comportamento do hardware** (H2b e H3) é confirmado aqui.

### 10.7 Revisão do diff do T4.2 (revisor, sobre `9249c16`, 2026-11-07)

**Veredito: entrega ainda não aprovada; corrigir R1–R3 no harness antes de encerrar a revisão.** A extração de
produção está **aceita quanto à sequência em execução por leitura**, condicionada também à correção de
compilação `19a3237` descrita no adendo abaixo. As receitas compartilhadas
atendem à decisão 3 de 10.5.13. A recusa é da confiabilidade e da fidelidade do teste, não um pedido de consertar
H1/H2/H3 neste item. Nenhum código foi alterado pelo revisor. Validações e receitas dos contraexemplos estão em
`history/reviewer-2026-11.md` **3**; essa seção e esta revisão limitam as afirmações de 10.6.

**Hashes após o rebase:** `64c6fd8` → `ca91193`; `f7d96de` → `1d3f439`; `56ec9e2` → `752eb30`;
`d1436ab` → `8d8fa7e`; documentação da entrega → `b50131e`. As referências antigas em 10.6 e no handoff do
codador são históricas. Na árvore revista, o pai imediato da extração é **`351b775`** (`ca91193^`); usar esse pai
contra `752eb30` ou o descendente identificado no A/B, e registrar o hash efetivamente compilado.

#### Respostas ao pedido de revisão

1. **Adaptadores preservam a sequência em execução, por leitura; a extração original tinha um bloqueio de
   compilação (adendo `19a3237`).** Conferidos retorno por handle nulo, `barrier=false`,
   pedido de contexto fora de render pass só no ramo em ordem, capturas por valor das cópias/handles nas lambdas
   adiadas, offsets do staging, flags de compilação dos caminhos mapeados, estatísticas e diagnóstico primeiro.
   `UploadEnv` encaminha os mesmos argumentos e mantém os casts para `u32`; a declaração aninhada não altera o
   layout de `BufferCache`. `CanReorderUpload` mantém curto-circuito e a configuração efetiva (`GetValue` e a
   conversão anterior consultam o mesmo valor). `TickFrame` conserva o laço e a condição. Os quatro caminhos de
   `MasterSemaphore` conservam `[upload, principal]`, máscaras, waits/signals e lifetimes locais. Referências:
   `src/video_core/buffer_cache/buffer_cache.h:2084`, `:2158`, `:2174`;
   `src/video_core/renderer_vulkan/vk_buffer_cache.cpp:125`, `:432`, `:453`, `:462`, `:519`;
   `src/video_core/renderer_vulkan/vk_scheduler.cpp:384`;
   `src/video_core/renderer_vulkan/vk_master_semaphore.cpp:125`, `:149`, `:205`, `:245`, `:301`.
   Isso não substitui compilação MSVC, execução Vulkan ou A/B, nem resolve a premissa de thread de `Composite`.
2. **Presença e ordem cobertas, não só máscaras.** `RecordCopyPath`, `EmitInOrderCopy`, `EmitSubmissionEnd` e
   `SubmitOrder` saem do header chamado pela produção e pelo teste
   (`src/video_core/buffer_cache/upload_reorder_flow.h:118`, `:134`, `:146`, `:154`). Os casos de receita em
   `src/tests/video_core/upload_reorder.cpp:884`, `:901`, `:911`, `:922`, `:934`, `:944` comparam traces escritos
   à parte. Reproduzidas as mutações das chamadas reais de A e da barreira final e da ordem de submissão:
   derrubam, respectivamente, **11, 8 e 11 casos**, rodados individualmente, incluindo casos normais de receita.
   O forwarding Vulkan do sink continua só lido; o harness não o executa.
3. **Detector ainda não segue integralmente a regra declarada: R1 e R2 abaixo.** A separação WAR versus RAW/WAW,
   os acessos das extremidades das cadeias e a rejeição de máscaras desconhecidas estão presentes. Porém há
   falsos negativos de memória e um caso válido de faixas aceito e classificado errado. Os 14 autotestes atuais
   e as seis execuções verdes não bastam para aprovar o detector.
4. **Esperados aleatórios independentes do detector, aceitos nesse aspecto.** `BuildH*` emite as identidades e
   aplica regras da família sem chamar `Analyze`, `reach` ou seus escopos; o teste compara conjuntos exatos de
   pares e inversões (`src/tests/video_core/upload_reorder.cpp:1467`, `:1567`, `:1587`, `:1665`, `:1982`).
   O oráculo escreve em ordem de chamada antes da receita escolher a fila (`:677`), sem consultar o detector.
   Isso prova independência da **ordem**, não valida a montagem de staging/Synchronize (R3) nem todos os efeitos
   de uma GPU. O caso aleatório compara bytes finais, mas não compara `RunResult::reads` com os snapshots
   feitos por `Use` (`:555`, `:1987`); as leituras têm controles dirigidos em `:944` e `:961`. Não anunciar
   cobertura aleatória completa das leituras. Ver também C1 no histórico.

#### Bloqueios e ajustes necessários

**R1 — escopo de memória ampliado indevidamente (P1, bloqueia).**
`src/tests/video_core/upload_reorder.cpp:284`, `:288`, `:298`, `:301` reutilizam `ExpandSrc`/`ExpandDst` tanto
para execução quanto para memória. O Vulkan amplia o escopo de **execução** para estágios logicamente
anteriores/posteriores; o escopo de **acesso à memória** só inclui estágios explicitamente especificados, com
expansão dos aliases `ALL_GRAPHICS`/`ALL_COMMANDS`. Uma escrita de vertex shader seguida de barreira cuja origem
é apenas fragment shader e de uma escrita transfer tem dependência de execução, mas aquela barreira não
disponibiliza a escrita de vertex. O detector retorna nenhum conflito. O erro simétrico ocorre no destino.
Dois contraexemplos normativos independentes compilaram e falharam contra o detector atual.

**Ajuste:** separar expansão de aliases para acesso da ampliação lógica para execução; checar estágio explícito,
acesso e recurso/faixa nas duas extremidades da dependência de memória. Acrescentar controles positivos e
negativos na origem e no destino (RAW/WAW continuam acusados; WAR com execução apenas continua aceito).
Os novos testes devem falhar antes da correção. Não alterar barreiras de produção para fazer o teste passar.

**R2 — composição de cobertura parcial de faixa classificada errada (P2, bloqueia ou restringir explicitamente).**
`src/tests/video_core/upload_reorder.cpp:251` exige que **uma** barreira cubra toda a interseção dos dois acessos.
Uma escrita transfer de `[0,64)`, duas barreiras de buffer entre ela e a leitura transfer, cobrindo `[0,32)` e
`[32,64)`, ambas no mesmo buffer com estágios/acessos adequados, sincronizam todos os bytes. O detector aceita
a entrada, mas acusa um par sem memória. O contraexemplo compilou e falhou.

**Ajuste permitido por 10.5.13:** calcular a cobertura das subfaixas ou declarar essa composição fora do
subconjunto, rejeitando-a com `Unsupported` antes da classificação. Não é necessário construir um validador
Vulkan completo. Manter a distinção entre dependência de execução e cobertura de memória e testar a fronteira
escolhida; nunca classificar silenciosamente uma entrada válida não suportada como defeito da aplicação.

**R3 — modelo de sujeira da CPU muda faixas e total do staging (P2, bloqueia a alegação de montagem alcançável).**
`MarkCpuDirty` marca bytes (`src/tests/video_core/upload_reorder.cpp:508`) e `Env::Synchronize` limita as cópias
aos bytes sujos dentro do pedido (`:750`). Na produção, `MemoryTrackerBase::ForEachUploadRange`
(`src/video_core/buffer_cache/memory_tracker_base.h:141`) chama `WordManager::ForEachModifiedRange`, que retorna
**páginas de 4 KiB**, inclusive além do pedido (`word_manager.h:70`, `:164`). Só depois `SynchronizeBuffer`
subtrai os intervalos GPU-modificados (`buffer_cache.h:2006`). O clear da sujeira também é por página.

**Verificado por execução do `WordManager` real:** após limpar seu estado inicial e sujar apenas
`[base+0x100,base+0x180)`, consultar `[base+0x100,base+0x200)` entrega `[base,base+0x1000)`.
Em H3, com N modificado pela GPU, a produção pode gerar `[0,0x800)` e `[0x900,0x1000)`, não só os bytes de R.
O caso do total no limite (`upload_reorder.cpp:1103`) também muda: a primeira montagem corresponde a duas
páginas sujas menos N, **0x1f00**, acima do limite modelado 0x1000, em vez do total 0x1000 que o teste afirma.

**Ajuste:** representar páginas CPU-sujas e subtrair as faixas da GPU depois, ou fornecer receitas de preparação
com faixas/total comprovadamente produzidos pelo caminho real. Pode continuar roteirizado, sem extrair os caches
inteiros. Recontar partes, pares, offsets e decisões de stream; preservar a vizinha N, buffer existente sem marca,
o controle por total acima de `region_size` e os payloads distintos. Um teste direto da receita com cópias
arbitrárias pode continuar como unidade, identificado como tal; não comprova o cliente `SynchronizeBuffer`.
Isso **não derruba o mecanismo** de H1/H2/H3, mas os irmãos atuais não provam todos os detalhes de montagem
declarados em 10.6. Não consertar produção nem mudar `UsageTracker` nesta revisão.

#### Decisão sobre as duas correções do codador ao desenho

- **10.6 item 1, aceita com a condição explícita:** para a dupla `principal s` → `upload s'`, neste scheduler,
  uma submissão efetivamente enviada entre ambas emite sua barreira final depois da escrita velha e antes do
  upload novo, inclusive se não contém cópias. `TRANSFER/MEMORY_WRITE → ALL_COMMANDS/MEMORY_READ|MEMORY_WRITE`
  cobre a dupla. `Scheduler::Flush` não suprime essa submissão (`vk_scheduler.cpp:61`, `:384`, `:425`). Logo a
  lacuna descrita exige **submissões adjacentes**; adjacência não basta se outra barreira adequada ou uma espera
  já a fechou. A conclusão não depende da ampliação lógica incorreta de R1: os estágios das duas transferências
  são explicitamente cobertos. A tabela antiga de 10.5.4 não deve voltar a dizer "qualquer posterior".
- **10.6 item 2, aceita:** em H1 o upload novo vem primeiro na fila e a barreira A do principal cobre
  explicitamente as transferências. Há dependência, mas na ordem oposta à do programa. `Inversions` e bytes
  contra o oráculo são a classificação correta; não exigir que `Analyze` invente um par sem dependência.
  R3 exige ajustar a preparação e as identidades se necessário, não reverter essa conclusão.

#### Compilação MSVC e próximo passo

`src/tests/CMakeLists.txt:41` inclui o arquivo uma vez no alvo `tests`, já ligado a `Catch2::Catch2WithMain`
(`:48`); o fonte não introduz outro `main` nem dependência Vulkan no harness. A leitura não encontrou uma
incompatibilidade MSVC concreta. C++20 está configurado; `NOMINMAX` e a supressão das depreciações CRT são
herdados de `src/CMakeLists.txt:64`/`:67`. Isso não é uma compilação Windows.

**Atenção ao comando real do build:** `tools/windows/vibeden.ps1:144` seleciona por padrão só `yuzu` e
`yuzu-cmd`; não compila o alvo `tests` só porque ele consta no CMake. Na validação, configurar **`YUZU_TESTS=ON`**,
incluir **`tests`** nos `Targets` do perfil ou compilá-lo explicitamente, e executar o filtro `[upload-reorder]`
do `tests.exe`. Com a entrega atual são 53 casos/5 falhas esperadas; usar a contagem da entrega corrigida.

**Adendo recebido durante a revisão:** o `dev` avançou para `19a3237` (depois de `1fd6d30`, documentação das
pastas do usuário). A leitura inicial não detectou que o `UploadEnv::ImmediateUpload` ordinário de `ca91193`
é instanciado pela instanciação explícita de `BufferCache<Vulkan::BufferCacheParams>` em
`src/video_core/renderer_vulkan/vk_buffer_cache_base.cpp:8`, embora seu uso no fluxo esteja num `if constexpr`
descartado. `Vulkan::Buffer` não tem esse método. Portanto **`9249c16` isolado não é uma extração compilável**.
O commit concorrente relata a falha MSVC do usuário e torna somente esse membro um template, instanciado
quando chamado. **Correção aceita por leitura e reprodução mínima independente:** o caso anterior falha no
GCC pela mesma ausência; o corrigido compila, mantém Vulkan sem a chamada e executa uma chamada no caminho
OpenGL. Não foi compilado o emulador nem repetido MSVC; o relato da falha Windows é do autor do commit.
Incluir `19a3237` no braço novo do build/A-B. Essa correção não altera as receitas nem resolve R1–R3.

Próxima entrega: corrigir R1–R3 no teste/modelo, atualizar limites/contagens e o relato das mutações, rodar o
harness em `-O2` e ASan+UBSan nas ordens/sementes previstas e confirmar os casos novos sem a correção. Não
precisa redesenhar os adaptadores aceitos nem consertar H1/H2/H3. Depois da revisão das correções, faltam build
Windows (incluindo o alvo de testes e os cinco arquivos de produção que não compilaram na nuvem), validação
de instalação nova/portátil no escopo do renome e A/B do caminho sempre ligado. **`main` continua parado.**

### 10.8 Correção do harness após a revisão do diff (R1–R3; codador, sobre `1a71222`)

Só o harness mudou (`src/tests/video_core/upload_reorder.cpp`, `tools/upload-reorder-harness/mutants.sh`, o log das mutações e docs). Nenhum arquivo de
produção, nem o `UsageTracker`, as receitas ou as barreiras, foi tocado; H1, H2a, H2b e H3 seguem sem conserto. As contagens e os limites
desta seção **substituem** os de 10.6 (que ficam como histórico dos hashes antigos; os hashes após o rebase são os de 10.7).

**R1, escopo de memória.** `AccessScopeStages` expande só `ALL_GRAPHICS` e `ALL_COMMANDS` e os estágios nomeados; a ampliação lógica
(`ExpandSrc`/`ExpandDst`) ficou só para a dependência de **execução** e para a existência de cadeia. A memória confere, nas duas pontas, estágio
**explícito**, acesso e recurso/faixa. Os dois contraexemplos do revisor são os dois primeiros casos `detector R1:` (origem fragment com escrita
no vertex; destino vertex com leitura no fragment): execução sim, memória não. Controles positivos (estágio nomeado, `ALL_GRAPHICS`,
`ALL_COMMANDS`, na origem e no destino), negativo (compute não alcança fragment), WAR aceito só com a ampliação lógica nas duas pontas, e acesso/faixa
das duas pontas de uma cadeia.

**R2, composição de faixas: calculada, não rejeitada.** A cobertura de memória é a **união** das faixas das cadeias válidas (a interseção da faixa do
primeiro e do último elo, com a do buffer nomeado), contra os bytes **compartilhados** pelos dois acessos. Fronteira testada: `[0,32)+[32,64)`
cobre `[0,64)`; um byte de vão (`[0,32)+[33,64)`) deixa uma lacuna; faixas sobrepostas cobrem; só os bytes comuns exigem cobertura; barreira de memória
global mais barreira de buffer; barreira de outro buffer não cobre; faixa vazia numa barreira de buffer é `Unsupported`. Os intermediários da cadeia
não têm a faixa conferida (só as extremidades, como 10.5.13 aceitou).

**R3, sujeira da CPU por página.** `MarkCpuDirty` suja as páginas de 4 KiB tocadas; `Synchronize` devolve as páginas sujas que o pedido toca (páginas
contíguas viram uma faixa, inteiras, mesmo além do pedido, limitadas ao buffer) e as limpa por página; **depois** subtrai as faixas modificadas pela GPU
(`buffer_cache.h:2006`) e passa as cópias à sequência real. Contado de novo: o `BigSync` de H1/H2b dá as partes `(0,0x800)`, `(0x900,0x700)`,
`(0x2000,0x1000)`, total **0x1F00** acima de `region_size` (0x1000), cada parte abaixo dele; H3 de chamada única dá `(0,0x800)` e `(0x900,0x700)` (a
parte 0 sobrepõe o payload, a parte 1 não) e o `upload_cmdbuf` guarda quatro comandos (duas cópias, o payload e a barreira final); o limite do staging
tem agora um caso de uma página (total igual ao limite, stream), de duas páginas separadas (cada cópia cabe, o total não, em ordem) e o de duas
páginas contíguas com N (0x1F00). Preservados: a vizinha N na mesma página, o buffer existente sem marca, o controle por total acima do limite e os
payloads distintos. Os offsets do staging têm caso próprio. O teste da receita com cópias arbitrárias continua sendo teste da receita, não do cliente
`SynchronizeBuffer`.

**Também (C1, P3):** o ruído do aleatório agora emite uploads de verdade (o buffer extra ganhou uma vizinha modificada pela GPU na página 0; o retorno de
`InlineMemory` é exigido e o total de uploads de ruído tem de ser maior que zero), e o caso aleatório compara `RunResult::reads` com o snapshot de
cada `Use`, por identidade. Continua fora: um consumidor que leia payload não zero no aleatório (só os dirigidos leem payloads). Dois nomes de caso com
`[` quebravam a seleção por nome do `mutants.sh`; renomeados.
**C2 (texto de 10.6):** a variante de ocupação de H1 é **ocupado → livre**; na mutação "remover B da receita" caem cinco casos, sem XPASS de tag; o XPASS
de H2a/H2b é da mutação **do modelo** de B com destino incluindo `TRANSFER`.

**Contagens (execuções reais):** `sh tools/upload-reorder-harness/run.sh` dá, nas seis execuções (`-O2` e ASan+UBSan, ordem declarada com semente 1 e
aleatória com `--rng-seed` 11 e 12, 300 iterações do caso aleatório), `65 casos | 60 passed | 5 failed as expected`; as asserções foram 5594, 5740 e
5607 em cada build. 65 = 25 `detector:` (14 anteriores e 11 de R1/R2), 5 `[!shouldfail]` e 35 de fluxo, receita e hipóteses. Cada `[!shouldfail]` sozinho
termina com uma asserção falha esperada. O `list-diag-harness` não foi repetido: não há mudança de produção nem de header nesta entrega.

**Os casos novos falham sem a correção (AGENTS 5.3):**
- R1 e R2 contra o detector **anterior** (o arquivo de `1a71222` com os 11 casos novos inseridos): falham 7 — os dois contraexemplos de R1, `the access and
  the range are checked at BOTH ends`, e os quatro `detector R2`; os quatro controles de R1 (nomeado/alias na origem e no destino, compute, WAR) passam nos
  dois detectores, como devem (não podem regredir).
- Pelas mutações do `mutants.sh`, que desfazem a correção em cópia do teste: `detector-memory-scope-widened` (a memória volta a usar a ampliação lógica)
  derruba os dois contraexemplos de R1 e o caso das duas pontas; `detector-single-barrier-range` (uma barreira tem de cobrir tudo) derruba três casos de R2;
  `model-sync-clipped-to-request` (a sujeira volta a ser só do pedido) derruba o limite do staging, o caso da página, o irmão de H3 e o aleatório;
  `model-gpu-not-subtracted` derruba o caso da página, os irmãos de H1/H2b/H3, os controles de H2b e o aleatório.

**Mutações:** as 21 compilaram; controle sem mutação 0 de 65. A saída completa está em `history/coder-t42-mutants.md`. Remover A da receita de produção derruba 11
casos; a barreira final, 8; trocar a ordem `[upload, principal]`, 11 (as listas, na mesma ordem de 10.6, estão no log). `reorder-outside-stream` passou de 8 a
9 casos por causa do caso novo do limite do staging.

**Pendente (inalterado):** revisão do delta; build Windows, incluindo o alvo `tests` (`YUZU_TESTS=ON`, filtro `[upload-reorder]`, 65 casos / 5 esperados) e os cinco
arquivos de produção; A/B do caminho sempre ligado com `19a3237` no braço novo.

### 10.9 Revisão das correções R1–R3 (revisor, sobre `e6379f9`, 2026-11-07)

**Veredito: R1, R2 e R3 resolvidos no escopo do T4.2; delta aprovado, sem novo bloqueio de harness.**
Revisados `514437a` (teste/modelo), `1a5d957` (mutações), `8630d3e` (relato, 10.8 e log). A recusa da entrega
em 10.7 fica superada por essas correções, mantendo suas decisões sobre produção, receitas, H1/H2b e os
limites de execução real. Conferido que produção, `UsageTracker`, receitas, barreiras e CMake não mudaram
desde a revisão anterior. A aprovação do diff não encerra o marco: build/testes MSVC e A/B continuam pendentes.
Só documentação foi alterada pelo revisor. Evidências detalhadas em `history/reviewer-2026-11.md` **4**.

| Achado de 10.7 | Conferência independente | Decisão |
| --- | --- | --- |
| R1, escopo de memória | `AccessScopeStages` expande aliases sem ampliação lógica (`src/tests/video_core/upload_reorder.cpp:115`); disponibilidade/visibilidade verificam estágio e acesso explícitos nas duas pontas (`:337`, `:349`). Execução mantém a ampliação lógica. Os dois contraexemplos antigos agora encontram um par com execução e sem memória | Resolvido |
| R2, união de faixas | `barrier_span` recorta por buffer/faixa; a interseção das pontas de cada cadeia alimenta `UnionCovers` (`:127`, `:288`, `:352`, `:359`). O terceiro contraexemplo antigo, duas metades de uma faixa, agora retorna nenhum conflito. Controles de vão de um byte, sobreposição, bytes comuns e outro buffer conferidos | Resolvido |
| R3, montagem das cópias | `MarkCpuDirty` marca páginas (`:565`); `Synchronize` reúne/limpa as páginas tocadas e depois subtrai as faixas da GPU (`:810`). Os testes conferem partes e total, inclusive 0x1F00, e `BigSync`/H3 foram ajustados (`:1190`, `:1215`, `:1769`, `:1986`) | Resolvido para a preparação modelada |

O modelo de R3 continua sendo preparação roteirizada, não execução de `CreateBuffer`, `JoinOverlap`,
`MemoryTrackerBase` ou `SynchronizeBuffer` completos. Seus buffers são alinhados à página; não estender essa
conclusão a buffers arbitrários, concorrência ou política de staging real. A escolha stream/fallback permanece
roteirizada. O ajuste corrige a fidelidade das faixas e dos totais exercitados, sem transformar o teste em
validação de toda a coerência do cache.

**Os três contraexemplos da revisão anterior foram rodados novamente, com os mesmos esperados:** passaram
**3 casos / 7 asserções** contra o detector novo, numa cópia do arquivo com as mesmas sondagens de 10.7.
A bateria oficial passou em `-O2` e ASan+UBSan, ordens/sementes 1/11/12: seis execuções, cada uma
**65 casos, 60 passam, 5 falham como esperado**. Asserções 5594/5740/5607 em cada build. As cinco tags isoladas
têm uma falha esperada cada. Reproduzidas as quatro mutações novas: controle 0/65; compilaram e derrubaram
**3/3/4/8 casos**, respectivamente, restaurando escopo ampliado, cobertura por uma só faixa, recorte ao pedido
e ausência de subtração GPU. Os resultados conferem com 10.8 e o log do codador.

#### Limites declarados pelo codador

1. **Aleatório sem consumidor de payload não zero: aceito como lacuna explícita, não bloqueia este item.**
   Agora ele compara leituras por identidade com o snapshot de ordem do programa (`upload_reorder.cpp:2333`),
   mas os consumidores gerados leem zeros. Isso não cobre aleatoriamente uma leitura de valor recém-enviado
   nem distinguiria, sozinho, uma leitura sempre zerada. O caso dirigido `recipe, a reordered upload is
   ordered before the draw...` (`:1029`, asserção `:1040`) exige leitura de **kP1 = 0xA1**, pela barreira final
   da receita real. O controle de uso anterior ao upload (`:1046`) exige o valor antigo. Essa cobertura dirigida,
   somada aos pares/inversões independentes das famílias aleatórias, atende ao escopo revisado em 10.5.13 e
   10.7. Não é necessário ampliar as famílias para encerrar R1–R3; não anunciar cobertura aleatória de leituras
   de payloads. O ruído agora emite uploads e exige seu retorno/contagem (`:2249`, `:2287`, `:2354`).
2. **Faixa só nas pontas da cadeia: aceito; para essa regra não é uma aproximação.** Pela definição Vulkan
   de dependência de memória formada por cadeia, o primeiro escopo de acesso é o da primeira sincronização,
   e o segundo é o da última. Uma barreira intermediária contribui para a **cadeia de execução**; não precisa
   disponibilizar/visibilizar novamente os bytes do recurso das pontas nem repetir seus acessos. O detector
   ainda exige as ligações de execução entre os elos (`:256`) e a cobertura de estágio, acesso, recurso e faixa
   nas extremidades. Exigir a mesma faixa em todo intermediário rejeitaria cadeias válidas.
   A regra não dispensa uma cadeia de execução válida nem permite trocar disponibilidade por mera execução.

Para conferir o segundo ponto além dos três contraexemplos, o revisor executou uma cadeia de **três** barreiras:
primeira/última cobrem o buffer testado, a intermediária tem acessos zero e cobre outro buffer/faixa; operações
vertex e compute independentes fazem as duas ligações. O detector aceita a cadeia. Retirar qualquer operação
de ligação acusa falta de execução/memória; trocar o recurso da primeira ou a faixa da última mantém execução
e acusa falta de memória. **2 casos / 13 asserções** passaram. Referência normativa e receita no histórico 4.

**Próximo passo autorizado pelo parecer:** build Windows incluindo `YUZU_TESTS=ON`, alvo `tests` e execução
`[upload-reorder]` (65/5), com `19a3237` no braço novo, depois A/B do pai `351b775` contra descendente identificado
da extração, segundo 10.7/AGENTS 7. Preservadas as pendências do renome no escopo instalação nova/portátil.
H1/H2a/H2b/H3 não foram consertados nem reproduzidos em hardware; possível corrida de `Composite` segue aberta.
**Não mover `main` só por esta aprovação do harness.**

## 11. T4.3: conserto de H1, H2a, H2b e H3 (pedido de desenho; sem código)

**Estado: pedido do planejador ao codador, 2026-11-07, sobre `cdbe9e5` (marco do T4.2 vencido, `main` = `dev`). Classe:
contrato** (ordem de execução e sincronização de uploads; muda o caminho sempre ligado e pode mudar a fração reordenada, um
padrão de comportamento: `AGENTS.md` 4 exige A/B). O T4.2 documentou as quatro hipóteses como `[!shouldfail]` sobre um modelo
revisado (10.6 a 10.9). Este item as conserta na produção e faz esses casos passarem sem a tag.

### 11.1 O que está estabelecido (não refazer)

- **H1 (10.5.2, 10.6 item 2):** uma escrita vai em ordem **sem marca** (o upload não marca o destino; staging fora do stream
  por total acima de `region_size` ou por stream ocupado). Um upload posterior aos mesmos bytes, com permissão, vai para o
  `upload_cmdbuf` da **mesma** submissão e executa antes. A barreira A ordena o par **na ordem da fila**, que é o inverso da do
  programa: os bytes finais são os da escrita mais velha. Casos: `H1 ... program order` (tag) e irmãos.
- **H2a (10.5.3, 10.6 item 4):** o reset do `TickFrame` segue `last_usage_tick`, que só anda no `MarkUsage`. Com uma escrita em
  ordem sem marca pendente em `t+1`, `IsFree(t)` zera a marca, e um upload sobreposto vai ao `upload_cmdbuf` da submissão
  seguinte. A variante na **mesma** submissão continua hipótese presa à premissa de thread do `Composite` (fora deste item).
- **H2b (10.5.4, 10.6 item 1):** entre `principal s` e `upload s+1` **adjacentes** não há barreira com destino `TRANSFER`
  depois da escrita em ordem: B vai para `GRAPHICS_COMPUTE`, e a barreira final do `upload_cmdbuf` de `s` vem antes do
  principal. Uma submissão intermediária fecha a lacuna. A submissão não espera o tick anterior
  (`vk_master_semaphore.cpp`), e observar `IsFree` no host **não** cria dependência de memória para comandos posteriores.
- **H3 (10.5.5):** dois uploads reordenados sobrepostos no mesmo `upload_cmdbuf`, sem barreira entre eles. Isso inclui uma
  única chamada de `InlineMemoryImplementation` (bytes sujos da CPU e depois o payload).
- **Receitas e harness (10.6, 10.8):** `upload_reorder_flow.h` é usado pela produção e pelo teste. O detector segue a regra do
  Vulkan (10.9). As mutações da receita real derrubam casos identificados.

### 11.2 O que o conserto tem de garantir

Para os bytes de um buffer, a GPU executa escritas e leituras na ordem do programa, com dependência de execução e de memória
entre acessos conflitantes (10.2). Concretamente, sobre o modelo do T4.2:
1. os cinco `[!shouldfail]` (H1, H2a, H2b, H3 ×2) passam **sem a tag**. A tag sai só quando o caso passa, e o irmão continua
   conferindo a montagem;
2. os controles de 10.2 continuam: região independente **continua elegível** (uma solução "nunca reordenar" não é aceita);
3. nenhum par novo sem dependência e nenhuma inversão nas famílias do aleatório; os esperados das famílias são atualizados
   à parte do detector, como em 10.5.13.

### 11.3 Direções a avaliar (o desenho escolhe, com evidência; nenhuma é decisão do planejador)

- **Marcar o destino de toda escrita de upload** (as duas sequências e as escritas em ordem que hoje não marcam), com o tick da
  submissão aberta. Fecha H1 e H3 pela permissão, e H2a porque o reset passa a esperar a escrita. Custo: menos reordenação
  quando um mesmo bloco recebe vários uploads no quadro.
- **Barreira entre uploads reordenados sobrepostos** no `upload_cmdbuf`, ou junção deles. É alternativa para H3 sem perder a
  reordenação. Exige saber o que já foi gravado no `upload_cmdbuf` aberto.
- **Uma barreira no início de cada `upload_cmdbuf`**, origem `TRANSFER`/`TRANSFER_WRITE` e destino `TRANSFER`. Pelo escopo da
  fila, cobre as escritas em ordem de submissões anteriores (H2b), mesmo depois de `IsFree`. Custo: uma barreira por submissão.
  Comparar com incluir `TRANSFER` no destino de B, que custa uma por cópia em ordem.
- Combinações. Diga para cada hipótese qual mecanismo a fecha e por que os outros não bastam.

### 11.4 O que o desenho decide e entrega

- **Mecanismo por hipótese**, com `arquivo:linha` de onde muda. Diga quais caminhos a mudança afeta (`AGENTS.md` 4): as 18
  chamadas de `MarkUsage` (9.4), as duas sequências, `CopyBuffer`, `SubmitExecution` e o `TickFrame`.
- **Cobertura fora do modelo:** diga se o mecanismo também cobre a variante H1-b (`ObtainCPUBuffer`, 10.5.13 resposta 2) e a
  variante de H2a na mesma submissão. Não precisa cobri-las, mas a entrega não pode prometer o que não cobre.
- **Testes:** quais casos mudam; casos novos, cada um falhando sem o conserto (`AGENTS.md` 5.3); mutações que desfazem cada
  parte do conserto **na receita usada pela produção**; contagem esperada.
- **Custo e medição:** o que passa a rodar no caminho comum (`AGENTS.md` 5.10). A/B no FE **e** no Bananza, `dev` antes contra
  depois, `Release`, `EDEN_BACK_THREAD_STATS=1`, janela do `AGENTS.md` 7, com:
  - o tempo da trás por draw;
  - a fração reordenada da linha `Upload reordering` (permissão e efeito), que é o efeito direto esperado.

  Orçamento de 5% por item.
- **Se exigir chave temporária** (por exemplo, para o A/B), declare o nome e o destino (`AGENTS.md` 5.7).

**Não faz:** mudar o contrato do `UsageTracker` (9.1); resolver a corrida de `Composite`/scheduler; consertar 7.5, A ou M;
desligar a reordenação como solução.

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

#### 11.5.2 M1 em detalhe

- **Onde.** Em `buffer_cache/upload_reorder_flow.h`: `RunMappedUpload` (`:167`) e `RunInlineMemory` (`:189`) ganham, **depois** de `env.RecordCopy(...)`, um laço
  `for (copy : copies) env.MarkWritten(buffer, copy.dst_offset, copy.size)`. Em `buffer/buffer_cache.h`, `UploadEnv` (`:2084`) ganha `MarkWritten`, que chama
  `buffer.MarkUsage(offset, size)` (`vk_buffer_cache.cpp:126`, que já usa `UF::MarkUsage` com `scheduler->CurrentTick()`). O `UsageTracker` e o contrato de 9.1
  não mudam: é mais um chamador de `Track`.
- **Ordem.** A permissão é calculada **antes** da marca (`CanReorder`, `:173`/`:204`); marcar antes bloquearia todo upload com a própria marca e acabaria com a
  reordenação. Isso é um invariante testado (a região independente continua elegível) e uma mutação (marcar antes).
- **Tick.** `CurrentTick()` é o da submissão aberta, a mesma em que a cópia foi gravada (em ordem ou no `upload_cmdbuf`). `last_usage_tick` passa a ser o tick
  da escrita, de modo que o `TickFrame` (`vk_buffer_cache.cpp:432`) só zera a marca quando a submissão da escrita termina. `ResetFreeBuffers` não muda.
- **As 18 chamadas de `MarkUsage` (9.4) não mudam.** O bind continua sincronizando e **depois** marcando (`buffer_cache.h:894` e `:902`, `:924`/`:945`, `:1053`/`:1073`, ...);
  a marca extra do upload é anterior e menor ou igual, e o `Track` repetido é barato (`recent`). Os caminhos que **não** marcavam e passam a marcar são os de
  `InlineMemoryImplementation` (`:2178`) e `SynchronizeBuffer` sem bind (`ObtainCPUBuffer`, `:328`, e `DMA`).
- **Pegada maior que o byte escrito.** As cópias do `SynchronizeBuffer` são **páginas de 4 KiB sujas menos as faixas da GPU** (10.8, R3), e a marca cobre as cópias.
  Um upload vizinho dentro dessas páginas, na mesma submissão, passa a ir em ordem. É correto (os bytes foram escritos) e é o efeito a medir (11.5.8).

#### 11.5.3 M2 em detalhe

- **Descrição e receita.** `kBarrierUploadBegin{Transfer, TransferWrite, Transfer, TransferRead | TransferWrite}` em `upload_reorder_flow.h`, ao lado de `kBarrierUploadEnd`
  (`:70`), com `static_assert` contra o `VkMemoryBarrier` correspondente em `vk_buffer_cache.cpp` (junto dos de `:499`/`:503`). Nova receita
  `EmitReorderedCopy(sink, first)`: se `first`, `sink.UploadBeginBarrier()`; depois `sink.Copy()`. `RecordCopyPath` (`:134`) continua igual; a receita é chamada
  de dentro de `Recorder::RecordReordered` (`vk_buffer_cache.cpp:519`).
- **Quem decide `first`.** Um pequeno `UploadBeginGate` no header (`Claim()` devolve verdadeiro uma vez; `NextSubmission()` rearma), membro do `Scheduler` e do mundo
  do teste. O `Recorder` chama `scheduler.ClaimUploadBegin()` na thread que grava (a mesma que chama `RecordWithUploadBuffer`) e captura o resultado na lambda; o
  `Scheduler::SubmitExecution` (`vk_scheduler.cpp:384`) chama `NextSubmission()` depois de gravar a lambda de envio. Nada novo na thread worker, nenhuma trava, nenhum estado
  compartilhado (a premissa de thread do `Composite` é a mesma de todo o scheduler e não é resolvida aqui).
- **Por que preguiçosa e não em `AllocateWorkerCommandBuffer` (`vk_scheduler.cpp:367`).** A barreira no começo de **toda** submissão imporia ordem a todas as
  transferências (cópias de imagem incluídas) entre quadros, mesmo sem upload reordenado. A preguiçosa só custa onde há upload reordenado.
- **Escopo (verificado em 10.5.4/10.7).** Uma barreira cobre os comandos da **fila** em ordem de submissão, entre command buffers e submissões; a primeira cópia
  do `upload_cmdbuf` de `s+1` fica no segundo escopo, e `W1` (transferência em `principal s`, `TRANSFER_WRITE`) no primeiro, com estágio e acesso explícitos.
  Cobre qualquer submissão anterior, adjacente ou não, e a lacuna que 10.6 item 1 limitou à adjacência deixa de existir para escritas de transferência.

#### 11.5.4 Caminhos afetados (`AGENTS.md` 4)

| Caminho | Muda? |
| --- | --- |
| `MappedUploadMemory` / `InlineMemoryImplementation` (`buffer_cache.h:2150`, `:2178`) | sim, via o fluxo: uma marca por cópia, depois da permissão |
| `SynchronizeBuffer` e seus chamadores (binds, `ObtainCPUBuffer`, DMA) | indiretamente: o upload deles passa a marcar |
| As 18 chamadas de `MarkUsage` (9.4) | não |
| `CanReorderUpload` / `UsesUploadCmdbuf` | não |
| `BufferCacheRuntime::CopyBuffer` (`vk_buffer_cache.cpp:462`) | só o ramo reordenado: a barreira de começo na primeira cópia da submissão |
| `Scheduler::SubmitExecution` (`vk_scheduler.cpp:384`) | uma linha: rearmar o `UploadBeginGate` |
| `BufferCacheRuntime::TickFrame` | o código não muda; o reset passa a esperar a escrita |
| `UsageTracker` (9.1) | não |
| `kBarrierA`, `kBarrierB`, `kBarrierUploadEnd` | não |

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

#### 11.5.6 Testes, mutações e contagem (estimativas a recontar na entrega)

**Casos que mudam.** Os cinco `[!shouldfail]` (`H1 the final bytes follow the program order`, `H2a no pair...`, `H2b no pair...`, `H3 no pair... one call`, `...two calls`)
**perdem a tag e passam**. Os irmãos (`H1 sibling`, `H1 by occupancy`, `H2a sibling`, `H2b sibling`, `H3 sibling` ×2) continuam conferindo a montagem **até o ponto em que o
conserto age** (permissão do `W1` verdadeira, origem fora do stream, bytes e páginas da preparação de 10.8) e passam a afirmar o efeito do conserto: a marca depois da
escrita, a permissão falsa e o caminho em ordem do segundo upload, nenhuma inversão e nenhum par. A afirmação "o defeito existe" sai dos irmãos e fica **provada pelas mutações**,
que restauram o comportamento antigo no header e derrubam exatamente esses casos (AGENTS 5.3). Os esperados das famílias aleatórias (`Ops.expect` e `Ops.inv`) passam a vazios por regra
(marca + barreira de começo), escritos à parte do detector como em 10.5.13.
**Casos novos (cada um falha sem o conserto):**
1. M1, `MappedUploadMemory`: cada cópia marca exatamente `[dst_offset, dst_offset+size)` e `last_usage_tick` vira o tick aberto; a permissão da própria chamada continua
   a calculada antes (a primeira cópia ainda é reordenada);
2. M1, `InlineMemoryImplementation`: idem, para o ramo em ordem e para o reordenado; o payload é marcado;
3. M1 e o reset (H2a): com a escrita pendente, o `TickFrame` depois de `Complete` do tick **anterior** não zera a marca, e o segundo upload vai em ordem;
4. regiões independentes na mesma submissão continuam as duas reordenadas (a marca de uma não bloqueia a outra);
5. M2, receita, traços literais: primeira cópia reordenada da submissão leva a barreira de começo antes da cópia; a segunda não; a submissão seguinte leva de novo; uma submissão só com
   cópia em ordem não leva (dois casos);
6. `UploadBeginGate` (unidade): `Claim` uma vez, `NextSubmission` rearma;
7. **H2c** (a sequência que sobra depois de M1): escrita em ordem na submissão `s`, `Complete(s)`, `TickFrame` zera a marca (legítimo: a escrita terminou), upload reordenado em
   `s+1` adjacente; o detector não acha par. Sem M2 acha (o modelo não conta a observação no host). É o caso que prende M2;
8. detector: a descrição `kBarrierUploadBegin` ordena `TRANSFER_WRITE` de `principal s` antes de `TRANSFER` de `upload s+1`, e uma de origem fraca (`TRANSFER_READ`) não;
9. aleatório: décima família (H2c), com a expectativa vazia por regra.
**Mutações (na receita ou no fluxo usados pela produção; cada uma com os casos alvo derrubados um a um):**
`mark-nothing` (M1 inteira: H1, H2a, H3 ×2 e os casos 1 a 3), `mark-before-permission` (caso 4 e a região independente de 10.2), `mark-first-copy-only` e `mark-src-offset` (caso 1),
`mark-only-in-order` (H3), `mark-only-reordered` (H1), `remove-upload-begin-barrier` (casos 5, 7 e 8, o aleatório), `begin-barrier-on-every-reordered-copy` (caso 5),
`begin-barrier-in-every-submission` (caso 5: submissão sem upload), `gate-not-rearmed` (casos 5 e 6), `begin-barrier-weak-source` (caso 8 e H2c), `begin-barrier-after-copy` (caso 5).
As 21 mutações atuais continuam (as de B, A e final, de ordem, de permissão, de reset); as que dependiam da lacuna de H2b (`model-B-dst-includes-transfer`) passam a ser o controle do **modelo**
e derrubam o caso H2c e o dos irmãos que ainda verificam a barreira B.
**Contagem esperada:** 65 casos hoje, **cerca de 75** (10 novos entre os itens 1 a 8 e a unidade do 6) e **zero `[!shouldfail]`**; o `run.sh` e a linha de `AGENTS.md` 6 deixam de citar os cinco
casos esperados (a verificação "cada tag sozinha" fica vazia e não deve falhar por isso). `list-diag-harness` inalterado em 135/132/3, rodado de novo.

#### 11.5.7 O que passa a rodar no caminho comum (`AGENTS.md` 5.10)

- **Por cópia de upload** (centenas a milhares por segundo, 9.6 e o relatório de `Upload reordering`, não por draw): um `Track` do rastreador por cópia e a escrita de `last_usage_tick`. Medir.
- **Por cópia reordenada:** um teste do `UploadBeginGate` na thread que grava (um `bool`).
- **Por submissão com upload reordenado** (dezenas por segundo): um comando `vkCmdPipelineBarrier` no `upload_cmdbuf`, executado na thread worker, e uma dependência de execução de
  transferência a transferência entre submissões (não alcança sombreadores).
- **Efeito de segunda ordem, o principal risco medido:** uma cópia que antes ia ao `upload_cmdbuf` e agora vai em ordem custa `RequestOutsideRenderPassOperationContext`, isto é, **quebra a
  passada de renderização** (`vk_scheduler.cpp:243`, `EndRenderPass`). Só acontece quando uma escrita anterior da mesma submissão toca o mesmo bloco de 64 B sem uso no meio, o padrão exato de H1/H3.
  **Hipótese:** raro, porque o bind (em `MarkUsage`) já bloqueava esse caso. A pegada de página (11.5.2) pode aumentá-lo.
- Contador novo, só sob `BackStats::Enabled()`: `upload_begin_barriers`, na linha `Upload reordering` (`back_thread_stats.cpp:343`), para atribuir custo à barreira. Com a estatística desligada,
  nada além do que está acima.

#### 11.5.8 Roteiro do A/B (FE e Bananza)

**Braços.** `pai` = o `dev` imediatamente antes do primeiro commit do T4.3; `novo` = o commit final (M1 + M2). Se o resultado passar do ruído, atribuir com o braço intermediário: o commit de M1
sozinho (por isso os dois mecanismos são commits independentes). Registrar os hashes **efetivamente compilados**.
**Passos (na máquina do usuário, `AGENTS.md` 7):**
1. `git -C E:\GitRepos\Vibeden-pai checkout <pai>`; `vibeden.ps1 build -Tree Pai` e `deploy -Tree Pai`. `vibeden.ps1 all` na árvore principal (`novo`). Conferir no `.info` de cada log o commit e a árvore.
2. `EDEN_BACK_THREAD_STATS=1` nos dois braços. Perfil `Release`.
3. **FE:** carregar o save, esperar ~25 s parado, fechar pelo menu. **Bananza:** ~40 s parado na caverna, fechar pelo menu. Ordem alternada (`pai`, `novo`, `novo`, `pai`) em cada jogo.
4. `vibeden.ps1 logs -Pack`. O primeiro relatório acima de 40 mil draws/s é o início da cena: descartar e usar os 5 seguintes.
**Métricas, nesta ordem (`AGENTS.md` 7):** (1) tempo da trás por draw (`busy` ÷ draws/s; ruído 0,3 a 0,5%); (2) draws/s (ruído ~1% no FE, até 16% no Bananza); (3) FPS, p99 e 1% low do CSV. **Efeito direto:**
da linha `Upload reordering`, a fração de **permissão** (pode/não pode, em bytes e em chamadas) e de **efeito** (`UploadCmdbuf` contra `InOrderUpload` e `InOrderOther`), mais `upload_begin_barriers` por segundo.
**Critério.** Orçamento de **5% por item** no tempo da trás por draw, em cada jogo. A queda da fração reordenada é o efeito esperado e só é problema se vier com custo de tempo. Se passar de 5% ou se os bytes
`InOrderUpload` subirem muito, atribuir pelo braço de M1: custo em M1 aponta o pedido de contexto fora de render pass (plano B de H3: barreira entre uploads sobrepostos, em vez da marca nos reordenados);
custo só em M2 aponta a barreira de começo (alternativa: `TRANSFER` no destino de B). Uma rodada por braço é triagem; repetir alternando se for inesperado ou decidir algo. **Não** dizer "sem custo".

#### 11.5.9 Chave temporária, premissas e perguntas ao revisor

- **Nenhuma chave temporária.** O A/B compara árvores (`pai` contra `novo`), como o do T4.2.
- **Premissas que derrubam a escolha:** (a) se a observação de `IsFree` já fosse uma dependência de memória para submissões posteriores, M2 só cobriria o que a marca não cobre (H2c deixaria de ser
  defeito); o desenho segue 11.1; (b) se o A/B mostrar que M1 empurra muitos uploads para fora de ordem, o plano B de H3 e uma marca só nas escritas em ordem para H1 ficam em aberto.
- **Perguntas:** 1. A barreira de começo preguiçosa (uma por submissão com upload reordenado) é aceita, ou o revisor prefere a eager em `AllocateWorkerCommandBuffer`? Escolhi preguiçosa pelo custo de ordem entre transferências sem
  upload. 2. `ObtainCPUBuffer` (H1-b) entra neste item como um `MarkUsage` a mais, ou fica como T4.3b? Proposta: T4.3b. 3. Marcar também as cópias **reordenadas** (necessário para H3) é aceito, sabendo que amplia o conjunto de blocos
  marcados no quadro?

**Não faz (inalterado):** mudar o contrato do `UsageTracker` (9.1); desligar a reordenação; consertar a corrida de `Composite`/scheduler, 7.5, A ou M.

#### 11.5.10 Conferência do planejador (sobre `dc8e693`, antes do revisor)

**Conferido no código (bate com o desenho):**
- só dois chamadores gravam no `upload_cmdbuf`: o ramo reordenado de `CopyBuffer` (`vk_buffer_cache.cpp:520`) e o próprio
  `SubmitExecution` (`vk_scheduler.cpp:390`). A barreira levada pela primeira cópia reordenada fica, portanto, no começo dele;
- o `SubmitExecution` vem dos dois `Flush` (`vk_scheduler.cpp:63`, `:73`), que também são chamados pelo `Composite`;
- M1 entra depois do `RecordCopy` nas duas sequências do header. A permissão (`CanReorder`) continua calculada antes.

**Pontos para o revisor decidir:**
1. **O `UploadBeginGate` depende de uma só thread gravando.** `Claim` roda na thread que grava, e `NextSubmission` no
   `SubmitExecution`, que pode vir do `Flush` do `Composite`, cuja thread é a premissa aberta (10.5.13, decisão 1). Se as
   duas intercalarem, a barreira de começo pode faltar **em silêncio** numa submissão, contra `AGENTS.md` 5.1.
   Alternativa mais robusta, sem rearme cruzado: o gate guarda o tick da última submissão que recebeu a barreira, e
   `Claim(CurrentTick())` devolve verdadeiro quando o tick mudou. O `CurrentTick()` já é lido pela thread que grava (o
   `MarkUsage` o usa). Com isso, `NextSubmission` sai e a mutação `gate-not-rearmed` deixa de fazer sentido.
2. **O resíduo de 11.5.1** (escritas de sombreador de submissões anteriores protegidas só pela marca e pelo `IsFree`) vira item
   aberto no handoff do planejador. Ele não é coberto por M2, porque a origem da barreira é só `TRANSFER`.
3. **O risco principal de M1 não tem contador próprio:** a cópia que deixa o `upload_cmdbuf` e quebra a passada de renderização.
   A linha `Upload reordering` já separa o efeito (`UploadCmdbuf` contra `InOrderUpload`, chamadas e bytes), e isso basta
   para ver o deslocamento no A/B. Se o revisor quiser atribuir quebras de passada, é um contador a mais, sob `Enabled()`.
4. **A/B:** o desenho propõe quatro rodadas alternadas por jogo. O `AGENTS.md` 7 trata uma por braço como triagem. Proposta:
   uma por braço, e alternar só se o resultado for inesperado ou passar do ruído, como no T4.2.

#### 11.5.11 Revisão do desenho T4.3 (revisor, sobre `512a9a2`, 2026-11-07)

**Veredito: desenho aprovado com os ajustes obrigatórios abaixo. Pode seguir para implementação num próximo
prompt do usuário; esta sessão altera só documentação.** Revisados `ce7277d`, `dc8e693` e 11.5.10 contra os
caminhos reais. Nenhum conserto, harness novo, compilação, mutação ou medição foi executado nesta revisão.
As decisões desta seção prevalecem sobre as alternativas e as afirmações amplas de 11.5. O contrato é o de
memória/ordem dos uploads (`architecture-plan.md` 2.2, consumidor C16 do inventário), com a sincronização da
fila Vulkan; não é uma correção geral de todos os produtores de buffers.

**Sugestão de codador (acréscimo autorizado pelo usuário, 2026-11-07):** manter o fluxo Claude Code e subir
temporariamente de **Sonnet 5.5 medium para high** nesta implementação. O desenho já decide M1/M2, mas ainda
há integração do gate com o cmdbuf real do worker, capturas/lifetime, associação de tick e testes/mutações que
precisam distinguir mecanismos independentes. São riscos concretos de erro silencioso; a sugestão não decorre
apenas da classe "contrato". **Alternativa de cota:** GPT-6.1 Sol high em velocidade Standard, conforme a pesquisa
guardada em `history/model-selection.md`. **Escalar:** se uma contradição exigir alterar o desenho ou persistir falha
sem causa, voltar ao planejador/revisor; Opus 5.5 high pode apoiar essa investigação. Isso não atribui os erros
anteriores a medium, não impõe troca e não altera o aceite; o usuário continua escolhendo. Sonnet medium
permanece como seu padrão para outras implementações mais diretas.

**Decisões dos quatro pontos do planejador (11.5.10):**

1. **Retirar o rearme do produtor e manter o gate junto ao command buffer, no worker.** Aceita a preocupação;
   não escolher nem o `Claim()` no produtor com `NextSubmission()` em `SubmitExecution`, nem a variante
   `Claim(CurrentTick())` como garantia contra a concorrência aberta. O tick é atômico, mas não é uma reserva
   da posição do comando: `SubmitExecution` incrementa-o **antes** de enfileirar o envio
   (`src/video_core/renderer_vulkan/vk_scheduler.cpp:388`, `:390`). Se outro produtor intercalar nesse intervalo,
   um comando pode reivindicar o tick novo e ainda preceder o envio velho. O tick não resolve a corrida de
   `chunk`, e trocar só o identificador do gate não prova associação ao cmdbuf correto.

   **Escolha concreta:** gate privado do `Scheduler`, reclamado **dentro da lambda executada pelo worker**
   para a cópia reordenada, imediatamente antes da receita que emite a barreira/cópia. Rearmar somente ao
   iniciar um novo `current_upload_cmdbuf`, em `AllocateWorkerCommandBuffer`, sem emitir barreira nesse ponto.
   A alocação inicial acontece antes de criar o worker (`vk_scheduler.cpp:55`); as seguintes são do próprio
   worker, depois do chunk com envio (`:344`, `:352-354`, `:367-381`). Assim claim e rearme pertencem ao mesmo
   dono e ao cmdbuf efetivamente usado, sem ler o tick adiantado do produtor. Não rearmar em `DispatchWork`,
   em todo chunk, em `SubmitExecution` no produtor ou em `TickFrame`.

   Continua **preguiçosa**, uma barreira antes da primeira cópia reordenada de cada cmdbuf com cópias; nenhum
   comando extra na submissão sem uploads reordenados. O teste do gate muda da thread produtora para o worker.
   Não criar mutex/atômico novo para o gate. Capturar uma referência/ponteiro estável ao `Scheduler` ou usar
   adaptador equivalente; **não capturar o `this` do `Recorder` local** nem consultar `CurrentTick()` na lambda
   adiada. Preservar a captura por valor de handles e `vk_copies`. Receita e gate continuam compartilhados
   com o harness; a ligação aos métodos Vulkan e à criação real do cmdbuf segue conferida por leitura/MSVC.
   Essa mudança evita uma nova dependência cruzada do gate, mas **não conserta nem demonstra ausência** da
   possível corrida de produtores/`Composite` no scheduler existente.
2. **Aceito registrar o resíduo de storage, sem ampliar M2 neste item.** Escritas de shader de submissões
   anteriores não entram no acesso de origem `TRANSFER/TRANSFER_WRITE`. Uma marca não é uma barreira de
   memória. O item já consta no handoff do planejador; mantê-lo até desenho/validação próprios. A mesma cautela
   vale para outros estágios de escrita não cobertos explicitamente ou por dependência válida já existente.
   Não ampliar a origem para `ALL_COMMANDS` de passagem nem afirmar que M1+M2 fecham toda a coerência.
3. **Aceito usar as estatísticas existentes, sem contador novo obrigatório de fim de render pass.** Permissão
   e efeito em `back_thread_stats.cpp:340-356` mostram o deslocamento para `InOrderUpload`, em chamadas e bytes.
   Elas não medem quantas passadas estavam ativas: `RequestOutsideRenderPassOperationContext` chama
   `EndRenderPass`, que realiza clear pendente e pode sair sem encerrar passada (`vk_scheduler.cpp:243`,
   `:471-475`). Portanto retirar a equivalência "cada cópia em ordem quebra uma passada". A/B dos commits
   intermediários pode localizar o custo em M1/M2; não atribui sozinho a causa a uma quebra de passada.
   O contador proposto `upload_begin_barriers` é aceito sob `Enabled()`, contando **emissões reais no worker**,
   não claims do produtor; manter reset/consumo no mesmo ciclo das estatísticas. Se for preciso atribuir
   quebras efetivas, acrescentar instrumentação como diagnóstico específico, sem presumir a necessidade agora.
4. **Uma rodada por braço é aceita como triagem nos dois jogos; não substituir por ela a decisão final.**
   A mudança altera um padrão de comportamento, o conjunto de marcas e dependências da GPU. Começar com
   `pai/novo` no FE e Bananza; uma regressão clara já permite parar e investigar. Para concluir o aceite de
   custo deste item, completar a repetição alternada prevista no desenho (por exemplo, `pai/novo/novo/pai`,
   duas rodadas por braço por jogo). Repetir mais se a variação não resolver o orçamento de 5%, surgir resultado
   inesperado ou for necessário atribuir um ganho/regressão. Isso aplica a cláusula "ou decidir algo" de
   `AGENTS.md` 7; não é exigência de quatro rodadas para toda triagem futura. Não confundir custo do T4.3 com
   a extração T4.2 já validada: o **pai é o anterior ao primeiro código de T4.3**, não `351b775`.

**Respostas às três perguntas do codador (11.5.9):**

1. **Barreira preguiçosa aceita**, com gate do worker conforme a decisão 1. Inicializar/rearmar o gate ao
   alocar o command buffer não significa emitir uma barreira em toda submissão. A alternativa eager é válida
   para ordem, mas cria dependência entre transferências mesmo sem upload reordenado e não é a escolhida.
2. **H1-b fica no T4.3b**, com limite explícito no título/resultado deste item. M1 marca uploads feitos pelas
   duas sequências; não marca automaticamente os usos dos clientes de `ObtainCPUBuffer` quando não houve
   upload. A escrita imagem→buffer (`vk_rasterizer.cpp:1392-1410`) e a publicação por cópia de query
   (`vk_query_cache.cpp:1647`, `:1686-1693`) seguem sem marca de uso nesse caminho. Nem todos os clientes
   listados em 11.5.5 escrevem: HCR/indirect também leem e pedem cobertura de uso própria. O T4.3b deve mapear
   leitores/escritores, instantes, falhas e lifetime; não autoriza agora marcar indiscriminadamente todos os
   retornos de `ObtainCPUBuffer`. M1 pode protegê-los indiretamente quando houve upload, mas não dá garantia
   para o caso limpo, sem upload. M2 cobre o conflito posterior apenas quando o acesso anterior é transferência
   coberta e está **antes da barreira na fila**; não conserta uma inversão na mesma submissão.
3. **Marcar também as cópias reordenadas: aceito e necessário para a solução M1 escolhida.** Marcar só as em
   ordem não fecha H3. Nas sequências, calcular permissão, gravar cópias e **depois** marcar todos os destinos
   com o tick aberto, incluindo fallback fora do stream. Nunca marcar offsets da origem/staging. A marca
   segue os blocos de 64 B do contrato existente, não é promessa de precisão por byte nem grão segurado de
   4 B. Não mudar `UsageTracker` ou suprimir reordenação independente. O caminho imediato do OpenGL continua
   com seu comportamento próprio; a garantia nova aqui é a dos uploads mapeados Vulkan. Preservar a solução
   de instanciação de `19a3237` ao acrescentar membros ao adaptador.

**M1/M2 fecham o quê (prova por leitura, sob gravação serial válida e com a montagem de 10.8):**

| Caso | Por que fica protegido | Limite da conclusão |
| --- | --- | --- |
| H1 dos uploads mapeados/inline | W1 ganha marca após a própria decisão; U2 sobreposto não é antecipado, vai ao principal, depois de W1 | M2 sozinho não corrige inversão; H1-b externo continua fora |
| H3, uma chamada ou duas | O primeiro upload reordenado marca R; o payload/segundo upload vai ao principal, com A e a barreira final garantindo a dependência | Marcar só o ramo em ordem não basta; cópias internas de um mesmo lote de sincronização são disjuntas pela preparação |
| H2a, escrita ainda pendente | M1 renova `last_usage_tick` com o tick da escrita; concluir só o uso velho não permite reset; U2 permanece em ordem e A cobre o conflito | Não afirmar "em qualquer intercalação": ownership do produtor, atomização da gravação/associação do tick e a corrida de `Composite` não foram provados |
| H2b, principal anterior→upload posterior | Se a marca permanece, M1 impede reordenação; quando U2 é elegível, M2 cobre explicitamente a transferência anterior e o upload novo, na ordem da fila | A origem de M2 é só transferência; não cobre shader nem operação no principal da mesma submissão, que vem depois |
| H2c, escrita concluída→reset legítimo→upload adjacente | Depois do reset M1 não deve bloquear U2; a barreira de começo em s+1 fica entre W1 de s e U2 e cobre `TRANSFER_WRITE → TRANSFER_READ|TRANSFER_WRITE` | O teste deve exigir reordenação após o reset e ausência de outras barreiras intervenientes; é a dependência que isola M2 |

A premissa de H2c é aceita como exigência de dependência explícita do contrato modelado, não reprodução de
GPU com bytes errados. `IsFree` é consulta de `gpu_tick` (`vk_master_semaphore.h:37-43`), atualizado por
observação da conclusão; a submissão seguinte não espera a timeline anterior (`vk_master_semaphore.cpp:201-237`).
Sinalizar uma timeline disponibiliza acessos para o sinal, com segundo escopo de acesso vazio; não é, sozinho,
uma operação de visibilidade para qualquer comando futuro. A garantia de submissão host→device cobre escritas
do host, não substitui essa dependência de memória entre escritas do device. Referência:
[Vulkan, semaphore signaling](https://github.com/KhronosGroup/Vulkan-Docs/blob/fa30d4e312e843193601be7cb926c7e25d9ec885/chapters/synchronization.adoc#synchronization-semaphores-signaling)
e `synchronization-submission-host-writes` no mesmo arquivo. M2 evita depender de uma inferência de visibilidade
a partir da conclusão. Não inserir wait/`Finish` para fazer H2c passar.

**Ajustes obrigatórios de justificativa e de verificação para a implementação:**

- Corrigir a comparação com ampliar B: **B já é emitida em cada cópia em ordem** (`vk_buffer_cache.cpp:543`).
  Acrescentar `TRANSFER` ao destino amplia dependências dessa barreira, não acrescenta uma nova chamada por
  cópia. M2 permanece aceito por concentrar a dependência onde começa um lote reordenado; sua superioridade
  de custo não foi demonstrada. Ampliar B é alternativa de menor estado/código, a considerar se M2 for caro.
  Não alterar B junto com M2 neste item e depois atribuir o resultado a só um mecanismo.
- Retirar "não alcança sombreadores" como garantia de ausência de custo indireto. M2 não inclui shaders
  **diretamente** na origem, mas transferências anteriores podem depender deles; a barreira final de upload
  tem destino `ALL_COMMANDS`. A cadeia pode transmitir espera para trabalho posterior. A barreira de memória
  é global, sem filtro de buffer/faixa, e abrange outras transferências da fila, inclusive imagens. A/B deve
  olhar também FPS/p99/1% low e trabalho executado; tempo da trás por draw sozinho não mede toda espera da GPU.
- Substituir o teste do rearme no produtor por ciclo do **cmdbuf do worker**: primeira cópia leva begin→copy,
  demais independentes não repetem begin; vários chunks/dispatches sem envio não rearmam; novo cmdbuf rearma;
  submissão sem upload não emite begin; gravação produtora adiantada com execução worker atrasada mantém
  uma barreira em cada cmdbuf correto. Sem concorrência artificial para fingir teste da corrida de `Composite`.
  A sequência que reclama o gate e emite begin→copy deve vir da receita compartilhada; testes com traces
  literais e mutações de omissão, repetição, posição e rearme no ponto errado. Não basta testar só o booleano.
- M1: verificar todas as cópias de um lote, offsets de destino diferentes dos de staging, marca posterior à
  permissão/registro, tick da escrita e independência entre blocos. Preservar preparação por páginas menos
  faixas GPU e o gancho `blkcmp` primeiro. O contrato de marcas pode ser conservador; os testes não exigem
  que `Track` deixe de arredondar para blocos de 64 B.
- **Isolar M2 com H2c**, incluindo caso dirigido e décima família independente. H2a/H2b antigos podem passar
  só com M1 porque U2 fica em ordem; logo não provariam a presença de M2. Remover M2 deve derrubar H2c com
  M1 mantido e reset feito só via `ResetFreeBuffers`; remover M1 com M2 mantido deve derrubar H1/H3 ou suas
  asserções normais de mecanismo. Manter controles negativos de máscaras e os contraexemplos de R1/R2.
- Corrigir a previsão das mutações: B com destino incluindo `TRANSFER` **não deve derrubar H2c já protegido
  por M2**. Pode continuar derrubando traces literais de B e os autotestes do detector que a excluem; registrar
  também os casos que não derruba. Remover a chamada begin da receita não muda, por si só, um autoteste que
  apenas instancie a descrição da barreira. Separar mutação de emissão, de máscara e do modelo; executar os
  alvos isoladamente, sem contabilizar falha de compilação ou caso não selecionado como sensibilidade.
- Retirar as cinco tags apenas quando as asserções normativas passarem e atualizar irmãos/esperados sem
  consultar o detector. `run.sh` deve tratar **zero tags** como resultado esperado e ainda detectar erro real
  de build/listagem/execução (a pipeline atual de `grep` sob `set -e` falharia com lista vazia). Recontar casos:
  cerca de 75 era estimativa anterior ao ajuste do gate, não critério de aceite. Não remover as três tags
  residuais do `list-diag-harness` nem alterar os contratos de suas 135 provas.

M1 e M2 em commits separados continuam aceitos para atribuição de custo; um estado intermediário não é
marco para `main` nem conserto completo. Enumerar na entrega arquivos que só compilam no Windows, inclusive
`vk_scheduler.h/.cpp`, `vk_buffer_cache.cpp`, templates de `buffer_cache.h`/`buffer_cache_base.h` e os pontos de estatísticas
efetivamente tocados. Rodar o harness próprio nas ordens/sementes previstas, mutações identificadas e o
list-diag pelos chamadores compartilhados; depois revisão do diff, MSVC/`tests` e A/B FE+Bananza. Não foi
exigida outra rodada de desenho para estes ajustes delimitados; mudança de mecanismo/escopo volta ao desenho.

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
