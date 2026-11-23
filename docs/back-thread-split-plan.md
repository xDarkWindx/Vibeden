# Plano: tirar trabalho da thread de trás da GPU (Fortune's Weave)

**Ordem do trabalho de desempenho de hoje:** `plan.md` 1. Este plano é referência das estatísticas da trás (3.25 em
diante), dos invariantes do split (7) e da fase 2 `parado` (9). **No registro `history/back-thread-split-plan-record.md`
desde 2026-11-23:** o pré-plano e as revisões (0, 1, 11 a 13), as fases 1a e 1b rejeitadas (2, 4, 5, 8, 10), o método da
fase 0 (3.1 a 3.6), as rodadas 3.7 a 3.22 (fica a 3.14) e o item L (6).

| Item atual | Estado | Quem age | Parecer |
| --- | --- | --- | --- |
| Smell-D19: reinício do relatório por partida | `aprovado`; Stats-B1 fechado; compila no MSVC (partida `093557` em `d1930fc`), falta a validação em duas partidas | usuário | 3.28; `windows-pending.md` |
| Níveis e grupos do relatório de estatísticas | `aprovado`; Stats-D1 entregue em 3.36; MSVC e básico no FE vistos; médio/verify e serviço AM seguem no lote existente | usuário | 3.34; `windows-pending.md` |
| Custo das estatísticas por nível (3.38) | `entregue` (3.39); falta o revisor e a medida `play` contra `base` | revisor; usuário | — |

**Estado (2026-11-07, planejador).** Este plano nasceu no eden-fefw; o branch `perf/back-thread-split` e os commits
das rodadas ficaram lá, e o que valeu entrou na árvore do Vibeden. Resumo do que vale hoje:
- **Feito e padrão:** a fase 0 (`EDEN_BACK_THREAD_STATS`, `back_thread_stats.*`), o envio a cada 128 draws nos títulos
  do Switch 2 (`EDEN_FLUSH_DRAWS`), a junção das escritas seguradas por página (3.21) e a invalidação do shader cache em
  lote (3.16).
- **Rejeitado com dados:** 1a e 1b (a RTX não usa descriptor buffer, 3.14), D (3.10), giro maior (3.11),
  `EDEN_CPU_WRITE_PAGES` (3.19), F (3.8, pegar o lock antes do `FlushCaching`: o custo só mudou de lugar), `Build` incremental e reaproveitar descriptor
  sets (3.19). `EDEN_INLINE_DEFER` ficou desligado (3.20).
- **Não feito:** o item L (seção 6, estreitar o lock do `PrepareDraw`) nunca foi medido contra o seu limiar.
- **Medido no Vibeden (2026-11-06/07, `history/planner-2026-11.md` 4.1; perfil completo em 3.23):** FE em 10,85 µs da trás por draw, 82,9%
  ocupada, ~3.740 draws por quadro, 20,5 FPS; numa GPU bem mais forte, os mesmos +5% da CPU. Para 30 FPS, o trabalho
  da trás por quadro precisa cair ~28%.
- **Próxima etapa:** as opções estruturais B, C0 e C (desenho, requisitos e portões) estão em `docs/future-optimizations-plan.md`; os requisitos de
  contrato delas em `docs/future-optimizations-plan.md` e os critérios em `docs/implementation-plan-audit.md`.
  As seções 3.7 a 3.22 são o registro das rodadas e não são refeitas.

Escrito em 2026-11-04 sobre o `main` em `43a7f26`, a partir do pré-plano
(`docs/history/eden-fefw-back-thread-split-preplan.md`). Foco: tempo, sincronização e locks.

**Revisão 2 (2026-11-04):** incorpora a revisão adversarial estática sobre `91ee47a` (o mesmo commit está no `dev` como `b9d8157`; o `91ee47a` só existe no branch `ccr-574b0c71-oycj7c` do eden-fefw arquivado). Todas as afirmações dela
foram conferidas no código. O que mudou está na seção 12; as seções 0, 1, 3, 4, 5, 7 e 11 foram corrigidas no
lugar.

## 3. Fase 0: medir (um build, sem mudança de comportamento)

### 3.14 Visão geral depois das rodadas 1-10

**Meta em números.** Praça a ~20 FPS porque a thread de trás trabalha ~43 ms por frame (~3.600 draws); a tela
emulada (60 Hz, intervalo 2) só aceita 33 ou 50 ms. Para 30 FPS: abaixo de 33 ms, ou seja, **−25% de trabalho
por frame**. Ganhos menores só aparecem como média (22-24 FPS alternando).

**Onde vai o tempo da thread de trás (% do tempo de parede, ~87-93% ocupada):**

| Bloco | % | Natureza |
| --- | --- | --- |
| Fora de draws ("other busy") | ~20 | **Ainda não decomposto**; inclui trabalho do rasterizador (escritas seguradas no início de cada lista, fences e flush no fim, chamadas adiadas), não só a engine |
| Handles (inclui o `Finish` da tabela, 4-12%) | 12-21 | Memória do guest, `Build`, espera da GPU |
| `FlushCaching` (escritas de constant buffer da engine) | 7-8 | Invalidação + locks |
| Push images, stage buffers, buffers | ~21 | Caches de textura e buffer |
| Lock (esperar + soltar) | ~6-7 | Disputa com as threads do jogo |
| Resolve, pipeline, setup, comparações, resto | ~10 | Diversos |
| Compute, upload inline | ~8 | Engine |

**O que não é gargalo:** o worker do Vulkan (24%), a frente do split (~17% ocupada), os despertares (µs), a GPU
real em média (~67%).

**Descartado com dados:** 1a/1b (sem descriptor buffer na RTX), F (o custo do lock só mudou de lugar), D (os
releases vêm da conclusão de compute na GPU), giro maior (não era latência de acordar).

**Ganho até agora:** `EDEN_CPU_WRITE_PAGES=16`, +2,5% de draws/s (19-20 → 20-21 FPS), ainda sem validação visual
ampla.

**Restrições estruturais que apareceram:**
1. ~800 acquires/s esperam um release de QMD de compute que **a thread de trás** grava ao processar o dispatch.
   (Correção da revisão: com Fence Behavior Default e GPU fora de High, `SignalFenceCoalesced` roda o callback
   na hora, `fence_manager.h:80-89`; o "QMD add" não espera a GPU. O `Drain` espera a thread de trás chegar ao
   release, não a conclusão física do dispatch. Os contadores por origem só associam a mudança do valor ao último
   release anotado; não medem espera de GPU.) A frente continua sem saber o valor (vem do QMD lido na thread de
   trás). Cada acquire esvazia o split; qualquer estágio novo paga um esvaziamento a mais.
2. Uma vez por frame, a tabela de handles escrita por compute é baixada com `Finish` dentro do lock: a thread de
   trás espera a GPU ali, e mais quanto mais adiantada estiver.
3. A tela emulada quantiza: só um salto grande muda o FPS de forma estável.
4. **A GPU pode virar o limite perto de 30 FPS:** ~67% ocupada a 20 FPS significa ~100% a 30 FPS, nas mesmas
   configurações (a saída nativa é 3840x2160). A resolução interna vai pesar no último passo.

**Caminhos, em ordem de custo:**
- **Micro (2-5% cada):** reduzir o `Finish` da tabela (não é troca local: a cópia entra no command buffer
  principal depois de todo o trabalho anterior, `vk_buffer_cache.cpp:490-499`; só antecipar a cópia para logo
  depois do último escritor, evitar downloads redundantes ou reorganizar submissões reduz a espera); `Build` incremental; `IsRegionGpuModified` por página;
  cópias do caminho set; mais disputa de lock. Juntos talvez 10-15%: média 22-24 FPS, não 30.
- **Decompor os ~20% de "other busy"** antes de qualquer decisão estrutural: é o maior bloco sem diagnóstico.
- **Estrutural (B-split, rasterizador numa thread própria):** o teto de ~×1,4-1,5 **não está sustentado**: parte
  do "other busy" é do rasterizador e iria para a thread dele. E registradores não bastam: a engine grava
  memória do guest entre draws (`ProcessCBMultiData` → `WriteBlockCached`, `maxwell_3d.cpp:702-715`), e o
  rasterizador lê essa memória no draw (`FlushCaching`, `Configure`); um draw A ainda não preparado leria os bytes
  do draw B. O desenho teria de levar essas escritas no fluxo ordenado, versionar os dados ou sincronizar antes
  de sobrescrever; e preservar a fronteira de `ProcessDirtyRegisters` (draw adiado antes da escrita,
  `maxwell_3d.cpp:344-353`).
- **Heap bindless (C):** tiraria push images, resolve e parte de handles (~15-20%). Semanas no recompilador.

**Riscos de visão de túnel:** tudo foi medido só na praça (palácio, batalha e seleção ainda não); o
`EDEN_CPU_WRITE_PAGES` muda quando as escritas do jogo chegam aos caches da GPU (precisa de validação visual
ampla); e a medição custa ~1-2%.

### 3.23 Perfil do Vibeden (2026-11-07, `89e974c`, FE, ponto do `AGENTS.md` 7)

Uma rodada `base` (`EDEN_BACK_THREAD_STATS=1`), último relatório em regime; o `Pai` (`e4b5fd4`) dá o mesmo quadro. Logs da
validação da L4 (`l4-policy-design.md` 5.17). É o perfil novo do item B7 de `architecture-plan.md` 5.2; faltam Bananza e Pokopia.

- **Trás:** 77,6 mil draws/s, 82,9% ocupada; `PrepareDraw` 58,3% do tempo de parede (7,52 µs por draw); "other busy" 15,3%;
  compute 3,9%; upload inline 4,4%; o lock do draw fica seguro **41,7%** do tempo.
- **Trechos do `PrepareDraw`:** handles 9,9%, push images 8,1%, flush caching 7,6%, stage buffers 6,6%, buffers 6,3%,
  resolve 4,0%, **lock wait 3,2% + unlock 3,0%**, pipeline 1,7%, desc compare 1,5%, storage bind 1,4%, setup 1,3%.
- **Ring:** escritas de macro 75,8% do tempo (3,6 milhões/s; os draws rodam dentro delas); métodos menos
  draws/clears/compute/DMA/inline 12,9%; início de lista (escritas seguradas) 2,0%.
- **Locks, lado do jogo:** `OnCPUWrite` 140 mil/s esperando **0,93 s/s** (quase um núcleo inteiro esperando); não
  registradas 0/s, seguradas 115 mil/s, escritas 12 mil/s. A disputa que as rodadas 3.8 e 3.13 viram continua.
- **Frente:** 833 drains/s de acquire de semáforo, esperando 642 ms/s; ocupada fora disso 18,4%; esperando submissões do
  jogo 174 ms/s.
- **Esperas e tabelas:** `Finish` 14 ms/s, todo dentro do lock do draw (tabela de handles: 62 downloads/s, bytes iguais ao
  anterior em 100%); `IsRegionGpuModified` 743 mil/s, verdadeiro 1,7%, 100% numa página; tabela compacta 3.433 builds/s,
  57% dos elementos mudam.
- **Descritores:** push 70,7 mil/s, set 6,8 mil/s, descriptor buffer 0. **Worker do Vulkan:** 21% ocupado.
- **Pokopia, mesmo build (limitado a 60 FPS, não pela trás):** 144 mil draws/s, trás 41,4% ocupada (2,93 µs por draw),
  lock do draw 26,6%; `OnCPUWrite` 99 mil/s esperando só 14 ms/s, com **37 mil/s não registradas** (o caso que um filtro
  de páginas pularia, ausente no FE); a frente espera o jogo 574 ms/s e espera a trás 349 ms/s (`signal sync` 1.378/s,
  313 ms/s; acquire 1.978/s, 35 ms/s). Só push descriptors.

### 3.25 Stats-B1: fechamento do planejador, o primeiro relatório da partida esvazia os contadores de intervalo (planejador, 2026-11-14; sobre `356fbfd`)

- **Problema (verificado):** `back_thread_stats.cpp`: `BeginSession` zera `window_time`, `window_stamp` e `draw_thread`;
  `shared` é global e os contadores que `Report` lê com `Take` ficam com o resíduo da partida anterior. O ramo do
  primeiro relatório (`window_stamp == 0`) só abre a janela. A sonda do revisor
  (`history/reviewer-structure-2026-11-14.md` 4.2) é relato dele.
- **Decisão:** aceito sem contestação. **Não se escreve uma lista dos contadores de intervalo** (são cerca de 200
  `Take` em `Report`, e uma segunda lista à mão é o defeito de S16.20.2): quem define "contador de intervalo" é o próprio
  `Report`, pelo `Take`.
- **Mecanismo:** (1) o corpo de `Report` passa a servir a dois usos, o relatório e o **esvaziamento**: o mesmo código
  percorre todos os `Take` e todas as bases de diferença que ele guarda, com a emissão (as linhas de log e qualquer
  outra saída) desligada no esvaziamento. (2) O ramo do primeiro relatório da sessão (`window_stamp == 0`) chama o
  esvaziamento antes de abrir a janela: numerador e denominador da primeira janela começam no mesmo instante, como já
  acontece com `draw_thread`. (3) No esvaziamento não há divisão por tempo de janela inválido (a janela ainda não
  existe): os divisores recebem um valor fixo e o resultado é descartado. (4) Contador que `Report` não lê com `Take`
  (totais do processo lidos por diferença em `puller.cpp`, `shared.frame`, os identificadores de intervalo de upload)
  **não é tocado**. O codador lista no relato todo efeito de `Report` que não é `Take` nem log (o avanço de
  `image_upload_interval`, bases guardadas, arquivos) e diz, um a um, o que o esvaziamento faz com ele e por quê.
- **Dono, thread e lifetime:** não muda: o esvaziamento roda onde o primeiro `Report` da sessão já roda.
  `BeginSession` continua sem tocar em `shared` (outras threads escrevem nele).
- **Não muda:** o texto e a ordem das linhas de um relatório; o custo com as estatísticas desligadas; os relatórios
  seguintes da mesma partida.
- **Testes:** primeiro procure o que já compila o `back_thread_stats.cpp` real na nuvem (`frame-stats-harness`,
  `storage-cache-harness`, a extração da sonda do revisor). O teste usa o **`Report` real**, com o log capturado: duas
  sessões no mesmo processo; resíduo conhecido em contadores de intervalo no fim da primeira (ao menos fences e
  amostras, os da sonda, e um de cada tipo que o relatório trate diferente); na segunda, sem atividade, o primeiro
  relatório com janela diz zero nesses campos; com atividade nova conhecida, diz exatamente ela; um total de processo
  lido por diferença atravessa as sessões sem ser zerado. Mutação: tirar o esvaziamento do ramo do primeiro relatório
  derruba o caso por asserção.
- **Validação:** `msvc-check` sobre a entrega. Windows: nenhuma partida própria; a próxima rodada com duas partidas no
  mesmo processo mostra o primeiro intervalo da segunda sem taxas herdadas.
- **Pare se:** o `Report` real não puder ser compilado na nuvem nem com substitutos de log (aí o teste pede extrair a
  aritmética para cabeçalho puro, que é outro desenho); ou se o esvaziamento exigir tocar `shared` fora da thread do
  relatório.

### 3.29 Níveis e grupos do relatório de estatísticas: desenho para revisão (planejador, 2026-11-14; pedido do usuário; sobre `163f5a9`)

Substitui o rascunho que estava aqui como 3.28 (o número colidia com o parecer 3.28 do revisor). Classe **localizada**:
diagnóstico, sem thread, dono nem lifetime novos; `Enabled()` e o caminho por draw não mudam. Levantamento que sustenta
o desenho: relato de subagente (`stats-survey.md`, na pasta de rascunho da sessão), conferido pelo planejador nos pontos
citados com arquivo.

**Retirado do rascunho, com o motivo:** dizia "cerca de 45 linhas" e que o relatório era "a maior parte" do log da
partida `093557`. Medido no log: são **32 linhas por relatório** (33 pontos de log em `Report`; o 33º são as linhas do
`EDEN_LIST_DIAG`, 0 a 8), **16.987 bytes por relatório**, e os 8 relatórios somam **17,9%** dos 761 kB. A maior fatia
do log é outra linha, fora do relatório (ponto 7).

**1. Problema (medido em três partidas; os números por linha são da `093557`).** Nas duas partidas que chegam à cena
(`101435` e `101549`, mesma pasta) o relatório também tem 32 linhas e 17,2 kB, e soma 22% e 16% do log. Cada relatório
tem 17 kB; quatro linhas somam um terço (`View resolution (P8)`
2.824 B, `Native storage bindings` 1.077, `Upload path` 900, `New images from a join` 780). O `perf_report.py` lê 7 das
32 linhas para as métricas de desempenho e mais 3 para as linhas `health`; 22 nunca são lidas pela ferramenta. Hoje não
há como pedir menos, e um valor inválido da variável não diz nada: `EDEN_BACK_THREAD_STATS=off` **liga** as estatísticas
(`ReadMode` só olha o primeiro caractere; `back_thread_stats.cpp`), sem linha no log (`AGENTS.md` 5.1).

**2. A variável.** `EDEN_BACK_THREAD_STATS=<parte>[,<parte>...]`, partes em qualquer ordem:

| Parte | Efeito |
| --- | --- |
| `1` ou `basic` | nível **básico**: desempenho (6 linhas, 2,4 kB por relatório, 14% do de hoje) |
| `2` ou `medium` | nível **médio**: o básico mais resultado do trabalho e saúde (16 linhas, 7,2 kB, 42%) |
| `3` ou `full` | nível **completo**: as 32 linhas de hoje |
| nome de grupo (`perf`, `work`, `storage`, `textures`, `upload`, `queries`, `split`, `engine`, `descriptors`, `mesh`, `held`) | soma ao nível **todas** as linhas do grupo, de qualquer nível |
| `verify` | o que o valor `2` faz hoje: confere os memos de binding e serializa os carimbos (`lfence`) |

- Ligado ou desligado continua sendo `Core::StatsEnvEnabled` (vazio, ausente ou começando por `0` é desligado): uma
  definição só, a mesma do contador da guarda suja. Ligado sem nível vale o básico. Vários níveis: vale o maior (é o que
  deixa os perfis do `vibeden.ps1` comporem).
- **Parte que não se reconhece** (`off`, `true`, `uplod`): as estatísticas ficam ligadas com o que foi entendido e o
  log ganha uma linha de **erro** com a parte recusada e a lista das válidas. A linha sai no começo de cada partida
  (`BeginSession`), não na leitura da variável, que acontece antes de o log existir (`AGENTS.md` 5.6).
- **Mudança de significado, decidida com o usuário:** `2` deixa de ser a conferência e passa a ser o nível médio. Quem
  quer a conferência escreve `1,verify` (ou `2,verify`). A linha `Native storage bindings` passa a dizer
  `hits not checked, EDEN_BACK_THREAD_STATS=...,verify checks them`; é a única mudança de texto numa linha existente.

**3. As linhas: grupo, nível e alarme.** Bytes: média por linha na partida `093557`, com o prefixo do log.

| # | Linha (começo) | Grupo | Nível | Alarme (a linha sai em qualquer nível) | Bytes |
| --- | --- | --- | --- | --- | --- |
| 2 | `Back thread:` | `perf` | básico | | 318 |
| 6 | `Back thread draw spans` | `perf` | básico | | 561 |
| 20 | `Back thread waits:` | `perf` | básico | | 501 |
| 21 | `Vulkan worker:` | `perf` | básico | | 258 |
| 25 | `Split handoffs:` | `perf` | básico | | 426 |
| 33 | `Cache locks:` | `perf` | básico | | 308 |
| 3 | `Work outcomes:` | `work` | médio | algum draw ou dispatch **rejeitado** na janela (qualquer motivo) | 344 |
| 4 | `Draw ends (D4):` | `work` | médio | `execution failed` acima de zero | 374 |
| 8 | `Fences:` | `queries` | médio | | 206 |
| 19 | `Sample segments (7.5.32):` | `queries` | médio | | 540 |
| 10 | `Back thread tables and ranges:` | `textures` | médio | | 733 |
| 11 | `Single records (S13c):` | `textures` | médio | | 367 |
| 16 | `Native storage bindings (7.9.2):` | `storage` | médio | `memo mismatches` subiu na janela | 1.077 |
| 17 | `Compute write order (S16.44):` | `storage` | médio | | 212 |
| 22 | `Split drains by caller` | `split` | médio | | 572 |
| 24 | `[Mesh] pipelines:` | `mesh` | médio | pipeline ou draw de mesh **recusado** na janela | 371 |
| 12 | `View resolution (P8):` | `textures` | completo | | 2.824 |
| 18 | `Native storage windows (7.9.19):` | `storage` | completo | bindings por vários intervalos físicos acima de zero (a guarda "expected 0" da própria linha) | 744 |
| 1 | `Download staging:` | `upload` | completo | | 130 |
| 13 | `Upload path (P8, metric 13):` | `upload` | completo | `temporary allocation failures` subiu na janela | 900 |
| 14 | `New images from a join` | `upload` | completo | | 780 |
| 28 | `Upload reordering.` | `upload` | completo | | 600 |
| 5 | `Composite off-owner:` | `split` | completo | | 129 |
| 23 | `Acquire fence waits (D5):` | `split` | completo | `unknown` acima de zero, ou bytes ou lotes entregues por espera quieta (os "expected 0" de `fence_wait_stats.h`) | 513 |
| 7 | `Back thread ring` | `engine` | completo | | 394 |
| 15 | `Register writes applied` | `engine` | completo | | 438 |
| 9 | `Back thread descriptors:` | `descriptors` | completo | | 413 |
| 26 | `Invalidation batches:` | `held` | completo | | 303 |
| 27 | `Guest CPU writes to cached pages:` | `held` | completo | | 229 |
| 29 | `Dirty 2 kB crossings:` | `held` | completo | | 328 |
| 30 | `held_write_grain` | `held` | completo | | 334 |
| 31 | `Held pieces by size and alignment` | `held` | completo | | 758 |
| 32 | linhas do `[ListDiag]` | (sem grupo) | sempre que o `EDEN_LIST_DIAG` estiver ligado | | n/d |

- **Critério do básico:** as linhas que o `perf_report.py` lê para as métricas de `AGENTS.md` 7 (alinhamento e trás por
  draw na linha 2; esperas e locks nas 20, 25 e 33; trechos na 6; thread do Vulkan na 21). Fica fora só o
  `PrepareCounter` da linha 19, que é custo de oclusão: sai no médio.
- **Critério do alarme:** só contador que o próprio código chama de recusa, falha ou guarda que deveria ser zero. As
  contagens de nulo "por desenho" (linhas 10, 11 e os `null so far` da 16) **não** são alarme: no Ocarina são diferentes
  de zero o tempo todo e a linha sairia sempre. O alarme usa a contagem da janela, não a taxa arredondada (uma rejeição
  em 4 s imprime `0/s`). As linhas 3, 4, 23 e 24 são montadas por ajudantes com testes de texto exato: o predicado do
  alarme fica ao lado do ajudante, sem mudar o texto.
- **Aberto para o revisor:** `Composite off-owner` (linha 5) parece guarda, mas ninguém conferiu que zero é o esperado;
  fica sem alarme até alguém conferir no inventário 7.8.
- **Conferido em jogo:** nas partidas `101435` e `101549` (Ocarina na cena 3D, 15 e 10 relatórios) os sete alarmes
  ficam em zero em todos os relatórios: no básico, nenhum deles faria sair linha a mais nessas partidas. Não há partida
  do FE nem do Bananza nessa conferência.
- **Linha fora do relatório que segue o grupo:** `[Mesh] <estágio> program ...` (`vk_pipeline_cache.cpp`,
  `CreateGraphicsPipeline`), uma por pipeline de task ou mesh, só sai com as estatísticas ligadas e soma 57 e 70 kB
  nessas duas partidas (5% e 6% do log, um terço do que o relatório inteiro soma). Passa a seguir o grupo `mesh`, nível
  médio. É lida na criação do pipeline, não por draw. As linhas do `[FrameStats]` ficam como estão: a ferramenta as
  lê e elas somam 1,4%.

**4. Mecanismo.**
1. Um cabeçalho puro novo, `video_core/back_stats_selection.h`: o analisador da variável (nível, máscara de grupos,
   `verify`, partes recusadas), os nomes dos grupos e a decisão "esta linha sai?" (`nível da linha <= nível pedido`, ou
   grupo pedido, ou alarme). Sem estado e sem log: testável no harness.
2. `mode` continua `0`, `1` ou `2` **com o mesmo significado para o código** (2 = conferência ligada, agora pela parte
   `verify`): `Enabled()`, `VerifyBindingMemos()` e `Stamp()` não mudam, nem os cerca de 150 pontos que os chamam, nem
   os stubs dos harnesses. A seleção é uma segunda constante do processo, lida por `Report`, por `BeginSession` e pela
   linha `[Mesh] ... program` da criação de pipeline; nunca num caminho por draw.
3. Em `Report`, cada linha declara grupo, nível e, quando tem, o predicado de alarme, **no próprio ponto do log** (uma
   fonte só). O `LOG_INFO` local de Stats-B1 (3.25) já avalia os argumentos e só escreve com `emit`: a decisão de nível
   entra nesse `emit`. **Todo `Take` continua rodando em todo nível**; uma linha que não sai não acumula resíduo.
4. Cada relatório com janela ganha uma **primeira linha nova**, em todo nível:
   `Statistics report #<n>: window <s> s; level <nome>; groups <lista ou none>`. Serve de delimitador do bloco (hoje a
   ferramenta conta 32 linhas a partir da `Back thread:`), diz o nível mesmo num pedaço solto do log e traz o tamanho
   real da janela, que hoje não está em linha nenhuma.
5. `BeginSession`, com as estatísticas ligadas, escreve uma linha com o valor lido, o nível, os grupos e `verify`, e a
   linha de erro do ponto 2 quando houver parte recusada.
6. O esvaziamento do primeiro relatório (Stats-B1) não escreve nada, nem o cabeçalho.

**5. Quem lê as linhas (muda na mesma entrega).**
- `tools/perf-report/perf_report.py`: (a) com o cabeçalho no log, o bloco de um relatório vai de um cabeçalho ao
  seguinte; **sem** cabeçalho (todos os logs guardados) vale a janela de 32 linhas de hoje, sem mudança de número;
  (b) um valor cuja linha não está no bloco deixa de sumir calado: sai como `outside the level (<nome>)` quando o
  cabeçalho diz um nível abaixo do completo, e o `[not in this log: ...]` das linhas `health` ganha a mesma nota;
  (c) o `--summary` diz o nível da partida. A ferramenta **não** ganha tabela de linha por nível: lê o nível do log.
- `tools/storage-cache-harness`: `cases.cpp` passa a usar o analisador real no lugar da leitura própria (que hoje
  discorda da real para `0` e vazio) e o `run.sh` troca `2` por `1,verify`; as âncoras do `extract.py` ficam.
- `tools/back-stats-harness`: os casos de hoje rodam no nível completo.
- `tools/windows`: perfis de exemplo `medio` (`2`), `full` e `verify`, para compor com `base` (`base medio keep`); o
  `vibeden.ps1` passa a tratar `EDEN_BACK_THREAD_STATS` como lista, como já faz com `EDEN_POLICY` e `EDEN_LIST_DIAG`
  (hoje dois valores diferentes da mesma variável param a rodada). `base` continua `1`, que agora é o básico.
- `docs/env-switches.md`: a linha da variável, reescrita. `settings.h` e a tradução da opção de janela do FrameStats
  dizem "só com `=1`": o texto passa a dizer "com as estatísticas ligadas".
- Na integração, o planejador acrescenta a cada linha de `windows-pending.md` que cita uma linha do relatório o nível
  ou grupo que ela pede (15 linhas; a de CQ2 troca `=2` por `1,verify`).

**6. Não muda.** O texto e a ordem das 32 linhas no nível completo (fora o trecho da linha 16 dito acima e a linha de
cabeçalho); o CSV de quadros e o FrameStats; os contadores e onde são contados; o custo com as estatísticas desligadas;
o custo por draw com elas ligadas. Uma linha que não sai ainda monta o texto dela uma vez a cada 4 s: custo declarado,
não medido, fora de qualquer caminho por draw.

**7. Fora do relatório, a mesma dor (aproveitar a obra, `AGENTS.md` 4).** Nos três logs da pasta:
- `Native image queued for display` (`graphics_supervisor.cpp`, `QueueNativeImage`), uma linha por quadro apresentado:
  **320 kB, 42% do log** na `093557`, 465 kB (40%) na `101435` e 311 kB (29%) na `101549`, e não depende das
  estatísticas. **Entra junto, em commit próprio:** passa por um
  `Common::LogBudget` (as 8 primeiras da partida e depois as potências de dois), com o total na linha, para a contagem
  que `frame-stats-design.md` usa como comparação continuar legível.
- `[BufferTexture] handles resolved` (142 kB, 12% a 13% nas partidas que chegam à cena; uma linha por programa
  traduzido), `native BRX at instruction` (47 a 52 kB, 4%) e `[NativeStorage] no proven write extent` (100 kB na
  `093557`; uma linha por descritor de cada programa): **ficam para depois**; saem na tradução (com o cache de shaders
  no lugar e sem versão nova, não saem), são evidência por programa das investigações em curso, e resumi-las pede
  olhar quem as lê.

**8. Testes.** No `back-stats-harness`, com o `Report` real:
- o analisador: cada nível pelos dois nomes, grupos, `verify`, ordem livre, dois níveis (vale o maior), sem nível
  (básico), partes recusadas (`off`, `true`, grupo com erro de digitação) devolvidas para a linha de erro, e `0`/vazio
  desligado pela mesma função de hoje;
- por nível, o conjunto das linhas que saem é o da tabela do ponto 3 (6, 16 e 32), na ordem do completo; `1,storage`
  soma as três linhas do grupo;
- alarme: no básico, cada uma das sete linhas com alarme não sai com o contador em zero e sai com ele acima de zero;
- a linha `[Mesh] ... program` não sai no básico e sai no médio e com o grupo `mesh` (pelo ponto de decisão do
  cabeçalho puro, que o harness alcança; a fiação em `vk_pipeline_cache.cpp` fica por leitura);
- sem resíduo: um contador de linha do nível completo recebe um valor, a janela roda no básico (a linha não sai), a
  seguinte roda no completo e mostra zero;
- o cabeçalho abre cada relatório com janela e o esvaziamento não escreve nada; a linha de `BeginSession` e a de erro;
- **ponta a ponta com a ferramenta:** um relatório do harness no nível básico, gravado em formato de log, passa pelo
  `perf_report.py` e dá os valores de desempenho; o `PrepareCounter` sai como `outside the level (basic)`;
- `perf_report.py`: um log guardado em `docs/logs` dá, antes e depois da mudança, a mesma saída (o relato diz qual).
- Mutações, cada uma derrubando caso por asserção: a linha fora do nível deixa de avaliar os argumentos (o resíduo
  aparece); o alarme é ignorado; uma linha `perf` vai para o médio; o analisador aceita parte desconhecida calado; `2`
  volta a ligar a conferência; o cabeçalho some.

**9. Medidas e validação.** `msvc-check` sobre a entrega; os harnesses tocados (`back-stats`, `storage-cache`,
`frame-stats` se o texto da opção mudar algo que ele compile) e os testes do `perf-report`. Windows, sem partida
própria: na próxima rodada com `base`, o log traz a linha de `BeginSession`, o cabeçalho e as 6 linhas; o `.info` traz o
nível; uma partida `base medio` traz as 16. O PowerShell não roda na nuvem: a mudança no `vibeden.ps1` é a parte que só
o Windows confirma.

**10. Achados do levantamento que ficam fora (vão para o `backlog.md`).** (a) Com o split desligado a linha 2 imprime
`busy n/a (split off)` e a expressão do `perf_report.py` não casa: a ferramenta diz que não há relatório (deduzido, não
rodado). (b) Dois padrões das linhas `health` (`excluded by tag`, `handle past the TIC or TSC table`) casam com as
linhas 10 e 11 ao mesmo tempo (conferido no log).

**11. Pare se:** o alarme de uma linha de ajudante exigir mudar o texto que os testes de texto exato conferem; a
seleção precisar ser lida num caminho por draw; aparecer consumidor do texto do relatório que este desenho não lista.

### 3.30 Níveis e grupos do relatório de estatísticas: fechamento (planejador, 2026-11-14; sobre `377b3f2`)

**Situação da revisão, dita como é:** o parecer do revisor sobre 3.29 **não está commitado**. A sessão dele parou por
limite de uso; o usuário trouxe o texto parcial ("não encontrei bloqueante no desenho", com três ajustes para o
fechamento) e mandou seguir para não atrasar. O parecer formal e a revisão do diff continuam devidos; se o parecer
commitado trouxer [B], volta como delta.

**O desenho fechado é 3.29 inteiro, com estes três ajustes:**

1. **Roteiro de mutações na migração para `verify`** (incorporada; verificado: `tools/storage-cache-harness/mutants.py`
   roda com `EDEN_BACK_THREAD_STATS=2`, como o `run.sh` e o `README.md` de lá). Os três passam a `1,verify`, e o relato
   mostra que as mutações que dependem da conferência continuam derrubando casos depois da troca.
2. **A contagem limitada perde precisão** (incorporada). Com o `LogBudget`, a linha `Native image queued for display`
   só sai nas 8 primeiras e nas potências de dois: o total exato da partida deixa de ser contável pelo log. Cada linha
   que sai leva o total até ali, **e o total exato sai numa linha no encerramento** do estado de apresentação nativa
   (`graphics_supervisor.cpp`). Se não houver ponto de encerramento que rode com o log ainda vivo, o codador **não
   entrega esse commit**, relata, e o resto segue: é o commit separado do ponto 7 de 3.29.
3. **`Composite off-owner` vira alarme** (incorporada; a linha 5 sai em qualquer nível quando um dos dois contadores é
   diferente de zero na janela). Grau: os cabeçalhos dizem que são o `Composite` fora da thread dona e antes de qualquer
   `TickWork` (inventário 7.8); medido, os dois ficam em zero em todos os relatórios das partidas `101435` e `101549`
   (Ocarina), `203814` (FE) e `171524`. São oito linhas com alarme, não sete; os testes de 3.29 seguem o número.

**Sobre a análise do Ocarina (7.9.58):** o revisor aponta que os logs sustentam a hipótese de compilação e **não
provam** "uma vez por máquina e por versão de driver". Aceito: essa frase é hipótese sobre o cache do driver, não
medida, e fica dita assim em 7.9.58.

**Pare se:** as condições do ponto 11 de 3.29, mais a do ajuste 2.

### 3.33 Níveis das estatísticas no Windows: partida `120613` do FE em `547225b` (planejador, 2026-11-14)

- **O build compila no MSVC** (`back_thread_stats.cpp` com o `STATS_LINE`, `vk_pipeline_cache.cpp`,
  `graphics_supervisor.cpp`, `memory_manager.cpp` com `TryRead`).
- **Medido no log (uma partida, `base`):** a linha `Statistics on: EDEN_BACK_THREAD_STATS=1; level basic; groups none;
  verify off` em `BeginSession`; 10 relatórios, cada um com o cabeçalho `Statistics report #N` e as 6 linhas do básico
  (nenhuma linha por alarme); o `.info` traz `statistics level: basic`, o `PrepareCounter` como `outside the level
  (basic)` e os sinais de saúde fora do nível listados como tais. O log inteiro tem 213 kB.
- **Ainda não visto:** `base medio` (a junção `1,2` pelo `vibeden.ps1` e as 16 linhas), `verify`, uma linha saindo por
  alarme em jogo, e a linha do serviço AM limitada (o FE não passa por ela).

### 3.35 Decisão sobre Stats-D1 (planejador, 2026-11-14; sobre `fc573c7`)

**Stats-D1 incorporada, como deixa (não segura o marco).** Verificado em `tools/perf-report/perf_report.py`
(`health_lines` e `analyse`, a expressão `outside the level (...)` quando `below_full`): a causa da ausência é atribuída
ao nível sem consultar os grupos. Forma, a alternativa do revisor: quando o nível não é `full`, a ausência diz
`not in this log (level <nível>, groups <grupos>)`, sem afirmar a causa; nenhuma tabela de níveis copiada para o Python.
Os testes de `test_perf_report.py` que hoje procuram `outside the level` mudam para o texto novo e ganham um caso com
grupo pedido e campo ausente (build antigo). Vai no mesmo pedido ao codador que S16-B2 e Logs-B1/B2, em commit próprio.

### 3.36 Relato: Stats-D1 (codador, 2026-11-14; `bc1f6fe..9693fde`)

`9693fde`, em `tools/perf-report`. Com o nível abaixo de `full`, a ausência de um sinal (`health_lines`) ou de uma figura
(`analyse`) diz `not in this log (level <nível>, groups <grupos>)`, lidos dos cabeçalhos; não afirma a causa e a ferramenta
não ganhou tabela de níveis. `report_block` agora devolve também os grupos; `README.md` da ferramenta atualizado.

- **Testes:** `test_perf_report.py` 35 casos (34 + 1: grupo pedido e campo ausente); os quatro que procuravam
  `outside the level` mudaram para o texto novo. **Mutação:** grupos trocados por `?` derruba 3 casos por asserção;
  controle 0.
- **Não rodou:** `msvc-check` (só Python); nenhuma execução sobre log real além dos casos.

### 3.37 Parecer do delta de Stats-D1 sobre `118d577` (revisor, 2026-11-14)

**Veredito:** aprovado. [B] abertos nesta peça: nenhum. Stats-D1 incorporada. Caixa 32, ponto `9693fde`.

- **Texto e consumidores (verificado):** `absence_text` informa nível e grupos observados sem atribuir a ausência
  ao filtro. `report_block` devolve a tripla que `analyse` agora desempacota; o fallback antigo devolve `None, None`,
  sem inventar nível. `health_lines` usa os cabeçalhos do log; a análise usa só os blocos da janela selecionada.
- **Grupos diferentes (verificado por leitura):** a mensagem lista os conjuntos distintos, ordenados e separados
  por `/` (por exemplo `none/storage`), sem afirmar correspondência individual entre nível e grupo. Não é união
  de grupos solicitados simultaneamente nem prova da causa da ausência. Log antigo ou nível completo preservam
  o tratamento anterior; nenhuma tabela de linhas/níveis foi duplicada.
- **Testes e limites:** os 35 casos, o novo grupo solicitado com campo ausente e a mutação dos grupos relatados
  em 3.36 são coerentes com o diff. O caso novo usa um único conjunto de grupos; a agregação de conjuntos diferentes
  foi conferida por leitura, sem caso novo executado nesta revisão.
- **Fora do diff:** nenhum achado novo; os limites de médio/verify e serviço AM em jogo de 3.34 continuam.

**Rodou:** só leitura e `git diff --check` limpo. **Não rodou:** 35 casos/mutação já relatados, logs reais, PowerShell,
MSVC, GPU ou jogo; sem suspeita que justifique repetir. Esta deixa não impedia o marco e está atendida.

## 7. Sincronização, tempo e locks: invariantes e riscos

| # | Risco | O que garante | Como se verifica |
| --- | --- | --- | --- |
| H1 | Dois produtores no scheduler ao mesmo tempo (corrupção silenciosa de `chunk`, `state`, `deferred_clear`) | R1: um produtor por vez; a troca acontece só em `MaybeStart`/`Stop` do split, depois de `Drain` e `join` | Verify: o scheduler guarda o produtor **da época atual** (`std::atomic<std::thread::id>`). `GpuSplit` abre uma época nova (`Scheduler::SetProducer(this_thread)` na thread que assume, depois do `join`/`Drain`). Cada chamada de produtor confere a época e loga uma vez se divergir. Não pode ser "o primeiro produtor para sempre": o split para e volta no meio do jogo (`gpu_split.cpp:59-86`). |
| H2 | O worker lê memória já reescrita (payload, descriptor buffer) | 5.2 (demonstração do caso (a), `WaitWorker` no caso (b)); buracos preenchidos antes do `Record` | O que **garante** é o protocolo (5.2) e o harness (8.1), que exercita o protocolo, não só o hash. O hash no verify só **detecta** corrupção em campo: a thread de trás guarda o CityHash64 do payload **completo** (no verify os buracos são sempre materializados) e o worker recalcula antes de escrever. |
| H3 | Handle de view ou sampler destruído antes do `vkGetDescriptorEXT` | Demonstração 5.2, item 6: N ≤ 7 frames no pool contra 8 `TickFrame` de `sentenced_*`, margem zero | O contador de atraso em frames (3.4) só diagnostica. Mais frames no pool invalidam a conta; um estágio novo (1c) exige refazer a demonstração (nenhum present ultrapassa preparo pendente; `WaitWorker` inclui todos os estágios). Validation layers num teste curto, se o usuário topar. |
| H4 | Decisão de reaproveitamento errada (1a): id igual com conteúdo diferente | `words` só muda por `Rewrite`/`PatchElement`, que trocam o id; contador `u64` sem volta | Verify: em todo acerto da chave rápida, preenche os buracos e faz o `memcmp` completo mesmo assim; loga se der diferente. Teste diferencial (8.2). |
| H5 | Locks: espera nova ou ciclo | O worker não pega lock de cache (R2); 1a e 1b não criam lock nenhum nem mudam aquisições. Não existe uma ordem fixa `buffer → texture` a preservar: `PrepareDraw` usa `std::scoped_lock` com os dois mutexes (`std::lock`, com recuo), e os dois são recursivos, com aquisições aninhadas por dentro (query cache, `AccelerateDMA`) | Revisão de código; contadores de espera dos dois lados (3.4) antes e depois. O item L (seção 6) tem de mapear as aquisições aninhadas e os callbacks concretos de cada chamada que sair do lock, sem presumir ordem. |
| H6 | Ordem de memória entre a thread de trás e o worker | O push e o pop do chunk sob `queue_mutex` (`DispatchWork`/`WorkerThread`) criam happens-before para tudo que a thread de trás escreveu antes do `Record` | TSan no harness (8.1), que usa a mesma fila. |
| H7 | Ordem com leituras da CPU, fences e queries | Inalterada: mesmo fluxo de chunks; fences por tick da GPU | Os pontos fixos de teste (seção 10) e `EDEN_DRAW_EMIT=0` como referência. |
| H8 | **Pontos seriais devolvem o trabalho movido**: `Finish` (uma vez por frame no `DownloadMemory`, mais as do texture cache e do ring), `WaitWorker` (estouro do payload, present sem thread de present) e `Wait(tick)` esperam a fila do worker, que agora tem mais trabalho. Vários deles acontecem **com os locks dos caches seguros** (`buffer_cache.h:2154` sob o lock do `PrepareDraw`), então as threads do jogo esperam junto | Nenhuma garantia de tamanho: `DispatchWork` só empilha chunks, não há controle de profundidade (`vk_scheduler.cpp:88-102`). O custo devolvido é todo o trabalho do worker ainda na fila nesse instante, que pode ser muitos chunks numa rajada de bancos novos | Medir (3.4) a fila e o tempo em cada ponto de sincronização. Dois casos: (i) worker ocioso com trabalho retido no produtor → despachar antes de um `Finish` conhecido ajuda; (ii) worker saturado → não ajuda, e o remédio é tirar trabalho do worker (cache de bytes, pergunta 5) ou o `Finish` do `DownloadMemory`. O ganho de 1b é avaliado pelo tempo da thread de trás **incluindo** essas esperas, não pela ocupação média do worker. |
| H9 | Latência de submissão maior | O worker faz mais por lote antes do `vkQueueSubmit` | Atraso da submissão (3.4). GPU a 67%: há folga; o jogo trava em 30 (intervalo 2), então alguns µs não importam. |
| H10 | SMT: o worker no mesmo núcleo físico da thread de trás rouba ciclos dela enquanto trabalha | Nada garante hoje (`SetCurrentThreadToPerformanceCores` não faz nada no Windows) | Experimento opcional `EDEN_GPU_AFFINITY=1` (só para medir): fixa a thread de trás e o worker em núcleos físicos diferentes (no Windows com Zen, os lógicos 2k e 2k+1 são irmãos). Se der diferença, discutir um padrão. Não ligar por padrão (as threads do jogo também disputam núcleo). |
| H11 | Crescimento do payload (`payload.assign`) com ponteiros vivos em lambdas | `WaitWorker` antes (já é assim) | Já coberto; o harness inclui crescimento. |
| H12 | Parar e reiniciar o split (`GpuSplit::Stop`, `MaybeStart` com as configurações mudando) | 1a e 1b não criam thread; o estado é por pipeline e independente do split | Teste manual: trocar a precisão da GPU no meio do jogo com o split ativo. |

Para 1c (se houver), além de refazer a demonstração de 5.2 (nenhum present ultrapassa preparo pendente), os riscos novos são outros: `WaitWorker` tem de esperar os dois estágios (as duas filas
vazias e os dois `execution_mutex`); o estágio de preparo não pode usar o `cmdbuf`; e quem marca o chunk de
submissão é o estágio final. O desenho fica para quando houver número que o justifique.

## 9. Fase 2 (B): o que decidir e o que já se sabe

Duas formas, para escolher com os números da fase 0 (baldes 2 e 3a contra o resto):

- **B-intra (a do pré-plano):** dividir o `PrepareDraw` em leitura (registradores, handles, `Build`) e
  resolução. Armadilhas no código: o `ConfigureImpl` chama `buffer_cache.DownloadMemory` no meio da
  decodificação (`~:501`, a tabela de handles escrita pela GPU), então a leitura de um draw não pode correr na
  frente da resolução do anterior quando os dados vêm da GPU. `texture_cache.SynchronizeDescriptors` (TIC/TSC
  da memória guest) abre o `ConfigureImpl`. As flags de sujeira de `maxwell3d->dirty` são consumidas e zeradas
  por vários leitores (pipeline cache, state tracker, estados dinâmicos), então um snapshot teria de levá-las
  junto.
- **B-split (segundo split, motor | rasterizador):** a thread de trás fica com os métodos da engine e o
  `DrawManager`, e uma thread nova fica com o `RasterizerVulkan` inteiro (caches, scheduler, query cache,
  fences). A interface entre as duas são as chamadas de `RasterizerInterface` (`Draw`, `Clear`,
  `DispatchCompute`, `Query`, `SignalFence`, `FlushRegion`...) viradas itens de ring, com os registradores
  replicados por log de escritas (como as cópias da frente para as macros). Reaproveita a máquina do `GpuSplit`
  (ring, `Drain`, `Defer`, harness TSan existente) e não divide o dono do scheduler. O custo é o balanceamento:
  com ~13% fora de draws na thread de trás e ~65% no `PrepareDraw`, o teto é ~×1,5 só se o estágio do
  rasterizador não crescer com a replicação dos registradores. Tudo que hoje lê o rasterizador de volta na
  hora (DMA que lê memória escrita pela GPU, semáforos, `AccelerateDMA` com retorno `bool`) vira `Drain` do
  estágio novo. Esse levantamento é o primeiro passo de B.

Decisão: se a fase 1 der ≥ +5% e nenhuma regressão, B-split é o candidato natural, com a fase 0 dizendo o
balanço. Se B não fechar no papel, C (heap bindless) volta a ser a alternativa.

### 3.38 Custo das estatísticas por nível: desenho fechado (planejador, 2026-11-23; decisão do usuário em `plan.md` 4; três levantamentos por subagente, 614 sítios, só leitura; classe localizada)

**Problema (verificado no código).** Os níveis só escolhem o que `Report` imprime: `BackStats::Enabled()` liga em
qualquer nível e cobre quase todas as sondas; `BackStats::Probes(grupo, nível)` cobre poucas. Dos 614 sítios
levantados, ~276 rodam hoje no básico e só alimentam linha de nível médio ou completo. Os mais caros no básico:
`Mark` (20 a 28 carimbos por draw, para os spans), `LockTimer` (2 carimbos e 2 atômicos compartilhados por aquisição),
`NoteRegisterWrite` (2 atômicos por escrita de registrador), o hash dos bytes de cada upload, os carimbos por upload e
por imagem apagada, e ~18 atômicos por escrita retida na thread do jogo. O código tem 74 linhas (19 no básico, 20 no
médio, 35 no completo); a tabela de 3.29 tem 32 e está defasada.

**Regra.** O nível decide o que se **mede**, não só o que se imprime:
- **Básico (`1`): mínimo e útil.** Contadores; carimbo só em volta de espera, por quadro, por submissão e os dois de
  `prepare` por draw; nada de hash, laço, trava, nem atômico compartilhado por draw, por escrita de registrador ou por
  escrita do jogo. Entradas de alarme rodam em qualquer nível.
- **Médio (`2`):** mais os carimbos por etapa do draw (`Mark`, os spans), `LockTimer`, resultado do trabalho, saúde,
  fences, contadores por binding.
- **Completo (`3`):** tudo, sem cuidar do custo; pode mudar o comportamento, e o cabeçalho do relatório diz como.
- Cada sítio passa de `Enabled()` para `Probes(grupo, nível)` da linha **mais barata** que ele alimenta (o grupo pedido
  na variável continua ligando as sondas do grupo). Contador lido por linha do básico fica em `Enabled()`.
- Numerador e denominador de uma mesma conta têm o mesmo portão. Linha só imprime campo coletado: campo fora do nível
  sai como `n/a`, nunca como zero.

**O básico depois da mudança.**

| Linha | No básico |
| --- | --- |
| `Back thread:` | fica: draws/s, ocupado e ocioso, `prepare` e µs por draw, composite, clear, compute, dma, inline upload (carimbo por comando, não por draw); `spans` vira `n/a` |
| `Threads:` (nova) | trabalho e giro de frente, trás, render, worker, fence e jogo, de `Common::ThreadBudget` (uma leitura por relatório; `measurement.md` 2.1) |
| `Back thread waits:`, `Vulkan worker:`, `Split handoffs:` | ficam (carimbo só em volta de espera e por submissão) |
| `Video memory:` | fica |
| linhas de política (`Acquire answer`, listas da GPU, `Render thread`, memos, `Buffer commands`, `Draw sides parallel`; `Routes` e `Macro write batch` saíram com os experimentos, `draw-path-plan.md` 32.164) | só os contadores, e **só com a política ativa** (hoje duas saem sempre, com zeros); os carimbos por pacote do `Render thread` vão ao médio |
| alarmes (13) | saem em qualquer nível, só com o campo do alarme quando o resto não foi coletado |
| `Back thread draw spans`, `Cache locks:`, `Guest callbacks by core` | **vão ao médio** |

**Consertos que entram junto.** `Report` pede o censo de imagens em todo relatório, fora do `if` da linha
(`back_thread_stats.cpp`): passa para dentro. `Report` formata as linhas que não imprime: deixa de formatar. No
completo, `facts.diagnostic` tira o draw do caminho postado, `sides_on` desliga `draw_sides=parallel`, e
`uniform_stream_reuse` é desviado: o cabeçalho do relatório completo passa a dizer isso numa linha.

**O que muda fora do emulador.** `tools/perf-report/perf_report.py` lê o básico novo (`spans` e `Cache locks` ausentes
dizem "peça o médio") e a linha `Threads:`. `tools/back-stats-harness` afirma a tabela nova por nível.
`tools/windows/README.md` e `windows-pending.md` (parágrafo dos níveis) acompanham. 3.29 fica como história da variável.

**Guarda contra a volta.** Uma tabela versionada dos sítios que ficam em `Enabled()`, com o motivo de cada um, e um
conferidor que falha quando aparece um sítio novo fora dela (`tools/`, com linha em `tools/README.md`).

**Verificação.** Harness do relatório nos três níveis; `msvc-check` com as unidades do Vulkan em `--all-lines`
(`buffer_cache.h` e `texture_cache.h` são gabaritos); mutações só dos casos novos. Não se prova na nuvem que o básico
ficou mais barato: é uma partida `play` contra `base` no Windows, e o que derrubaria é a diferença continuar em ~1 FPS.

**Fora deste item.** Os 41 contadores do `Render thread` e de `Routes` que não passam por `Enabled()`; a linha de GPU
ocupada; transformar `report_dropped` em alarme.

### 3.39 Relato: custo das estatísticas por nível (codador por subagente, 2026-11-23; `912e6436`..`0cf47e26`, merge `6bc6ef74`; conferido pelo planejador na árvore juntada; sem build do Windows)

- **Sítios:** 150 `Enabled()` saíram dos chamadores (96 portões de médio, 66 de completo); pelo cabeçalho mudaram
  `Mark` (~40 sítios, `SpanProbes`), `LockTimer` (24, `LockProbes`), os callbacks do jogo, `MacroWriteScope` e
  `CountInvalidations`. Ficaram em `Enabled()` 131, todos em `tools/stats-sites/enabled-sites.tsv` com o motivo
  (linha de política 40, espera do básico 24, alarme 14, shader builds 11, FrameStats 10, linha do básico 6, o resto misto).
- **Relatório (harness, políticas padrão):** básico 8 linhas (`Back thread`, `Threads`, `Video memory`,
  `Back thread waits`, `Vulkan worker`, listas da GPU, `Split handoffs`, `Geometry bind memo`); médio 31; completo 64,
  com a linha `Statistics change the run at this level: ...` depois do cabeçalho. Alarme abaixo do nível da linha sai
  curto, só com o campo do alarme.
- **No básico, por draw:** 2 carimbos de `prepare` (o fim é `BackStats::PrepareEndStamp`), 2 do `DrawLockHold`,
  incrementos não atômicos e ~30 leituras de `probe_lines` com desvio. Por entrada do anel: classificação e um teste.
  Por escrita do jogo: nenhum atômico nem carimbo.
- **`ThreadBudget`** ganhou um leitor por consumidor (`Reader`) e `SetReportWanted`, independente do overlay.
- **Desvios decididos pelo codador:** `Report` não toma contador de linha que não imprime (contraria 3.29, ponto 4.3;
  o caso de resíduo do harness segue o contrato novo). A linha `Cache locks` tinha ido ao médio levando
  `Split front: drains/s waiting`, de contadores básicos: **no seguimento (`b39a18b1`, `b4c71277`) o trecho passou a
  fechar a linha básica `Split handoffs:`**, e o `perf_report` volta a dar "front waiting on the back" no básico
  (`back-stats` 47 casos, mutação nova morta).
- **Conferido pelo planejador na árvore juntada:** `msvc-check` 0 achados em 40 arquivos (1 não verificado,
  `vk_texture_cache.cpp`), `back-stats` 46 casos em 6 execuções, `stats_sites.py --check` 131 sítios e 0 problemas,
  `policy` 123, `overlay-figures` 29 em 9, `test_perf_report.py`, `frame-stats` `o2` 520 em 3 execuções seguidas. Uma
  execução do `frame-stats` ao lado de outro harness falhou num caso antigo de concorrência (`render thread PD2-E4-B3`,
  `submits > 0`): carga da máquina, sozinho passa; está no `backlog.md`.
- **Relato, não conferido por mim:** as mutações (33 de 34 do back-stats, 10 do thread budget, 8 do stats-sites, todas
  mortas), os outros harnesses e o `msvc-check --all-lines` das unidades do Vulkan (1 achado antigo, de `6551f30fb`).
- **Não rodou:** `storage-cache-harness` e `command-list-harness` já não compilavam na base; nenhum jogo.
- **O que derrubaria:** `play` contra `base` no Windows com a diferença ainda em ~1 FPS.

