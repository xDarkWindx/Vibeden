# Memória unificada: plano (UM)

Plano da mudança estrutural no caminho dos buffers: ligar a memória do jogo direto como buffer do Vulkan, sem cópia na
placa e sem rastreio de escrita por página. Nasce da direção do usuário (2026-11-15): os itens de desempenho podem
reescrever e desacoplar da arquitetura herdada do yuzu, com revisão em lote no fim. A ordem entre este e os outros
itens está em `plan.md`; as medidas que o motivam, em `draw-path-plan.md` 7.5. Estado: **rascunho do planejador de
desempenho**; só a sonda (UM-0) foi implementada.

| Item | O quê | Estado | Onde |
| --- | --- | --- | --- |
| UM-0 | sonda: a placa aceita importar a memória física do jogo como buffer? | `encerrado`: a RTX 5060 Ti aceita 2 MiB, 64 MiB e 1 GiB do backing (`HOST_ALLOCATION`, tipo de memória 2, visível ao host) e a leitura pela placa confere (partida `212244`, no histórico do git: `logs/README.md`, terceira limpeza); falta a RX 9070 XT | 4; 4.1 no registro |
| UM-1 | contagem: que parcela dos bindings é elegível, por jogo, **com os uniformes** | diff `aprovado` (4.4): a contagem está implementada (linha `Unified memory eligibility (UM-1)`, `storage` completo) e espera uma rodada no Windows | 4, 4.2, 4.3 |
| UM-2 | primeira fatia atrás de política: leitura de uniforme, vértice, índice e storage direto da memória do jogo | `aberto`; espera UM-1 | 4 |
| UM-3 | escrita da GPU direto na memória do jogo, leitura da CPU sem download, fence exato | `aberto`; espera UM-2 | 4 |
| UM-4 | retirar o rastreio de página e o cache do que saiu dele | `aberto`; espera UM-3 | 4 |

## 1. Por quê (medido; fontes em `draw-path-plan.md` 7.5 e 11, e `findings.md`)

O console tem memória unificada: a GPU lê e escreve a RAM do jogo. Aqui, por herança, o cache de buffers mantém uma
cópia de cada faixa na placa, descobre escritas da CPU por proteção de página e traz de volta por download o que a
GPU escreveu. O que isso custa hoje:

- **Threads do jogo:** 146 mil travas por segundo e 751 ms/s de espera em `OnCPUWrite` no FE; ~1.000 páginas por
  quadro voltam a ser protegidas e a disparar na primeira escrita.
- **Trás:** uniformes, sincronização de buffers, lotes de invalidação e uploads inline somam ~23% da thread no
  Ocarina e ~20% no FE (perfis sem estatísticas), com troca de proteção de página na própria trás.
- **Idas e voltas de GPU:** no Ocarina a frente espera fences 102 ms/s para receber 12,6 MB/s de downloads de buffer
  que o jogo lê (o brilho da tela, `speed-round.md` V1.5).
- **Complexidade que só existe por causa da cópia:** escritas seguradas e o grão de 4 B, janelas de 8 MiB dos bindings
  nativos, command lists escritas pela GPU, o item E2a.

## 2. Ideia

- A memória física emulada é um mapeamento só do processo (`Common::HostMemory`, o *backing*). Importa-se esse
  backing como `VkBuffer`, em blocos e sob demanda, por `VK_EXT_external_memory_host` (as duas placas do usuário têm a
  extensão, com alinhamento de 4 KiB: `reference/host-rtx5060ti-610.88`, `reference/host-rx9070xt-2.0.416`).
- Um binding vira (buffer do bloco, offset): conta de endereço, sem consulta a cache, sem upload, sem página
  protegida. O que a GPU escreve cai direto na RAM do jogo, na ordem em que a placa executa; a CPU lê sem download.
- **Continua como hoje:** texturas (formato e layout diferentes); uniforme escrito por comando, que precisa do
  instantâneo por draw (3, H3); tudo o que a placa ou o alinhamento não aceitarem, pelo caminho de cópia atual.
- Importa-se o backing **físico**: mapear e desmapear memória do jogo não mexe nele.
- **Forma (princípios de `draw-path-plan.md` 3.4):** os blocos importados ficam numa tabela contígua de tamanho fixo e são
  referidos por índice e geração, nunca por ponteiro guardado; o núcleo decide elegibilidade com faixas e índices, sem
  tipo do Vulkan, e é testado sem backend; o import, os buffers e a aposentadoria ficam no adaptador; toda queda para
  o caminho de cópia é contada por motivo.

## 3. O que precisa ser verdade (hipóteses, cada uma com o teste que a decide)

| # | Hipótese | Como se testa |
| --- | --- | --- |
| H1 | a placa importa uma vista de seção mapeada (`CreateFileMapping2`, `MapViewOfFile3`) como memória de host | UM-0, nas duas máquinas |
| H2 | ler vértices, índices e storage da memória do host custa menos do que copiar e rastrear | UM-2: A/B por política no FE e no Ocarina; o risco é geometria grande lida pela placa a cada quadro |
| H3 | ordem dos comandos: página escrita por comando (`cb_data`, upload inline, cópia DMA) não pode ser lida sem cópia por draw já gravado | a página fica "escrita por comando" e os bindings sobre ela usam a cópia de hoje; UM-1 conta quantas são |
| H4 | o jogo só reescreve ou lê uma faixa depois do fence dela, e o fence espera a GPU do host | UM-3 mede o custo do fence exato; hoje `native_acquire_fences=force` já espera no acquire nativo |
| H5 | alinhamento de offset: storage pede base alinhada | base alinhada e offset no shader, como o binding de ponteiro nativo já faz; uniforme fica na cópia |
| H6 | textura e buffer sobre a mesma memória | a regra de flush entre caches continua; página com imagem escrita pela GPU fica fora |
| H7 | faixa contígua no endereço da GPU é contígua no físico | já medido nos bindings nativos (`several physical ranges` 0/s); o que não for usa a cópia |

**H2, indício contra (2026-11-16):** os dois recomps do Ocarina importam a memória do jogo e voltaram a espelhos na placa para os pools quentes; um relata 7 FPS sem espelho (`findings.md`, "o que os forks fazem"). Não medido aqui; UM-2 perde prioridade até uma medida nossa.

Nenhuma hipótese relaxa comando: o que não se prova elegível continua no caminho exato de hoje.

## 4. Etapas e portões

- **UM-0, sonda (só diagnóstico; política experimental `guest_memory_import = off | probe`, padrão `off`).** Com
  `probe`, na criação do dispositivo: lê `minImportedHostPointerAlignment`, pede os tipos de memória de um bloco do
  backing (`vkGetMemoryHostPointerPropertiesEXT`), importa-o, cria um buffer com os usos de vértice, índice, uniforme,
  storage e transferência, liga, e desfaz tudo. Uma linha de log com cada passo e o código de erro do que falhar.
  Nada é usado para desenhar. **Portão:** import aceito na RTX; na RX 9070 XT quando o usuário puder.
- **UM-1, contagem (estatística).** Por binding de vértice, índice e storage: contíguo no físico, dentro de um bloco,
  página escrita por comando, página com imagem. Sai a parcela elegível por jogo. **Portão:** maioria elegível em
  pelo menos dois jogos.
- **UM-2, primeira fatia (política, padrão desligado).** Bindings só de leitura elegíveis ligados do bloco importado;
  o resto como hoje. Com conferência: no bind, compara a cópia do cache com a memória do jogo e conta diferença.
  **Portão:** imagem igual nos quatro jogos e tempo de quadro melhor no FE ou no Ocarina.
- **UM-3.** Storage escrito por compute direto na memória do jogo; leituras da CPU e da frente esperam a placa em
  vez de baixar; fence exato. **Portão:** o brilho do Ocarina estável sem download, sem custo acima do orçamento.
- **UM-4.** As páginas que saíram do cache deixam de ser protegidas: E2 some para elas; o cache encolhe.

## 5. O que derrubaria

- A placa recusar o import do backing (H1), ou aceitar só com usos que não servem.
- Leitura de geometria da memória do host custar mais do que a cópia (H2): aí só as páginas reescritas todo quadro
  ficam na memória do host e a geometria estática continua espelhada na placa.
- Defeito visual por reuso de memória antes de a placa ler (H4) sem que o fence exato resolva dentro do orçamento.

## 6. Relação com os outros itens

E2a, MD e DT (`draw-path-plan.md` 11, 14 e 12) são independentes e continuam: E2a perde alvo à medida que páginas
saem do rastreio, MD continua valendo (a frente segue lendo memória em macros), DT trata texturas. O item "uniforme
por comando" de `draw-path-plan.md` 7.5 fica para depois de UM-2, porque boa parte do custo dele é o rastreio.

### 4.2 UM-1: a contagem, com os uniformes dentro (planejador, 2026-11-16; desenho fechado; classe localizada, só estatística)

**Por que os uniformes entram (medido, Ocarina na sacada, partida `210106` de `logs/2026-11-15-desempenho-1779840/`,
com estatísticas completas):** cada draw faz 5,34 cópias de uniforme de 3.014 B da memória do jogo para o stream
buffer (~16 KB por draw; span `stage buffers`, 8,0% do tempo de parede, 11% da trás ocupada); os bytes são iguais aos
do último uso do mesmo pipeline em 7,9% dos draws, e o endereço do binding muda 3,2 vezes por draw. **Hipótese:** o
jogo dá a cada draw um trecho novo de um anel de uniformes, preenchido pela CPU e retocado por comando (~7,5 palavras
por draw). Se for isso, o binding direto serve e a cópia some; H5 deixa de excluir o uniforme e H3 passa a ser a
pergunta a contar.

**O que se conta** (thread de trás, só com a linha completa do grupo `storage`; uma linha `Unified memory eligibility
(UM-1)`), por draw e por tipo de binding (uniforme rápido, uniforme pelo cache, vértice, índice, storage comum,
storage nativo): bindings e bytes; e, de cada um, o primeiro motivo de inelegibilidade, nesta ordem:
1. sem buffer ou tamanho zero;
2. não contíguo no físico, ou cruza a fronteira de um bloco de import (blocos de 1 GiB do backing);
3. a faixa tem página que o tracker dá como modificada pela GPU (a cópia do cache é a verdade até UM-3);
4. (uniforme e storage) offset de dispositivo não alinhado ao mínimo da placa (`minUniformBufferOffsetAlignment`,
   `minStorageBufferOffsetAlignment`, ditos na linha), com a contagem também para 16, 64 e 256 bytes;
5. **risco de H3:** a faixa cobre uma página que recebeu escrita por comando (`Maxwell3D::ProcessCBMultiData`, upload
   inline, cópia DMA) depois de um binding elegível dela ter sido usado por um draw **no mesmo quadro**.
O resto é elegível. Para o item 5, uma tabela por página de dispositivo (mapeamento direto, tamanho fixo, só inteiros;
colisão conta como risco): o quadro do último uso por binding e o quadro da última escrita por comando.

Também na linha: escritas por comando por segundo e quantas caem em página usada por um binding de uniforme no mesmo
quadro (o retoque no lugar, que mataria o binding direto); páginas distintas ligadas como uniforme por quadro.

**Forma:** o decisor é uma função pura num cabeçalho próprio (faixas, alinhamentos e a tabela de páginas entram como
inteiros), com teste por motivo e mutação por ordem; a fiação em `buffer_cache.h` e `maxwell_3d.cpp` só chama. Nada
roda sem a linha ligada (`BackStats::Probes`). **Interferência:** uma consulta ao tracker e uma à tabela por binding.

**Portão para UM-2:** uniforme elegível na maioria dos draws do Ocarina e risco de H3 perto de zero. Se o retoque no
lugar for comum, o uniforme fica na cópia e UM-2 começa por vértice, índice e storage.

### 4.3 Relato: UM-1, a contagem (codador, 2026-11-16; `c1f1ff57`, `837758d9`)

```text
Item: UM-1. Commits: `c1f1ff57`, `837758d9` (3 commits). Relato: `unified-memory-plan.md` 4.3.
Harnesses: frame-stats 188 casos/140.273 asserções (+23 `[um-eligibility]`), O2/TSan/ASan; back-stats 24 casos, 1 falha de base (PrepareCounter, igual em `ea20c416`).
Mutações: 65 de 65 derrubadas; controle 0 de 23.
msvc-check: 8 file(s): 8 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: `buffer_cache.h`, `back_thread_stats.cpp`, `maxwell_3d.cpp`, `vk_rasterizer.cpp` (só o msvc-check).
Só o Windows confirma: a linha nos quatro jogos; que o endereço de `GetPhysicalRawAddressFromDAddr` seja o deslocamento no backing (hipótese).
Custo esperado: desligada, um `Probes` por binding; ligada, tracker + gerenciador + tabela por binding (dito na linha).
Lacunas locais decididas: tabela de 8192 células; teto de 256 páginas por binding ou escrita (contado na linha).
Parei por: fim da entrega.
```

- **Linha** (`Storage`/`Full`): `Unified memory eligibility (UM-1), ... : <tipo> <n> bindings of <B> B: eligible <p>% (<p>% of bytes), no buffer <p>%, not contiguous or across a 1 GiB block <p>%, GPU-modified <p>%[, misaligned <p>% (... 16 B <p>%, 64 B <p>%, 256 B <p>%)], H3 risk <p>%` por tipo; `Writes by command ... <w>/s, of which on a page bound as uniform in the same frame <w>/s, on a page an eligible binding used in the same frame (H3) <w>/s (... by cell collision <w>/s); distinct pages bound as uniform per frame <n> over <q> frames; device minimum offset alignment: uniform <ua> B, storage <sa> B`.
- **Pontos** (`buffer_cache.h`): uniformes rápido e pelo cache, `BindHostGraphicsUniformBuffer`; vertex, `BindHostVertexBuffers`; index, `BindHostIndexBuffer` (em linha só contado); storage e nativo (`sync_size != 0`), `BindHostGraphicsStorageBuffers`. Escritas: `Maxwell3D::ProcessCBMultiData`, `RasterizerVulkan::AccelerateInlineToMemory`, `BufferCache::DMACopy` e `DMAClear`.
- **Fora:** compute, raiz nativa, feedback, indiretos, ramo vertex do Android, `cb_data` do compute, DMA e inline que não chegam ao cache de buffers (outro dono). Escrita multipágina tomada como contígua.
- **Thread de `ProcessCBMultiData` (verificado):** a trás com o split (`GpuSplit::BackLoop` chama `CallMultiMethod`; a frente só soma `const_buffer.offset`); sem split, a única, a de `PrepareDraw`.
- **Quadro:** `BackStats::shared.frame` (`RasterizerVulkan::TickFrame`), relaxado.
- **Reaproveitado:** `Probes`/`STATS_LINE`, `DrawPathStats::Detail`, `Take`/`Reset` de `draw_coherence`, `memory_tracker.IsRegionGpuModified`, `DeviceMemoryManager::GetSpan` (não `DeviceContiguousSize`, que anda a tabela da GPU), `segment_count`/`sync_size`, `header_mutants.py`. `code-index.md`: encurtei a prosa de `context.h` (lowering), `native_shader_captured.cpp` e `scratch_collision.h`.

### 4.4 Parecer dos diffs UM-0 e UM-1 sobre `3c226016` (revisor, 2026-11-17)

**Veredito:** aprovado no escopo de sonda e contadores. [B] abertos: nenhum.

- **[D] UM-D1:** UM-0 importa e compara uma janela com a CPU; a RTX aceitar isso não prova a publicação e
  visibilidade de escritas com os núcleos do guest ativos. UM-1 conta elegibilidade. O contador não mede
  economia de tempo e não aprova o uso dessa memória como recurso de draw.
- **Fora do diff:** nada.

**Rodou:** leitura do probe, dos contadores e dos relatos 4.1/4.3. **Não rodou:** novo teste de driver/jogo.
