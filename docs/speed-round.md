# Rodada de velocidade (branch `refactor-lowering`)

Doc do item desta linha: o que entra, na ordem, com o desenho, o relato e a medida de cada um. A ordem geral do
desempenho está em `plan.md` 1; aqui mora o que esta linha fez. A branch foi integrada ao `dev` em 2026-11-14.
**No registro `history/speed-round-record.md` desde 2026-11-23:** V1 inteiro (retirado), a integração (I), a primeira
rodada do Windows (W.1), as leituras substituídas pelo parecer R.1 (V2.1.2, V3.3, V7.5, V8.5, V10.8, V10.9) e as
medidas já resumidas em `findings.md` (V4.1, V4.2, V10.1, V10.6).

| # | Item | Estado | Onde |
| --- | --- | --- | --- |
| V1 | **acquire nativo sem a espera forçada de fence** (política `native_acquire_fences=force|idle`) | `retirado` como ganho: `idle` quebra a imagem do Ocarina (o brilho varia); o padrão voltou a `force` (V1.5) | registro, V1 |
| V2 | caminho de apagar imagem | V2.1 `aprovado`; validação de produto em W; V2.2 `aberto` | R.1; V2.1 |
| V3 | submit vazio, TickWork, staging e cache Vulkan | `aprovado`; gates de produto em W; EXP56 fora | R.1; V3.1 |
| V4 | medida de shaders e engasgo | `aprovado`; não é ganho de desempenho por si só | R.1; V4.4 |
| V5 | fixar a frente e a trás cada uma num núcleo físico inteiro (`bcb57076`, `e9a04cc5`; só Windows) | `aberto`; ler o diff antes | V2 |
| V6 | acquire conferido sem dreno (C-3 do mapa; pré-desenho em `ocarina-walk-design.md` 40) | `aberto` (V8.2, terceiro da ordem) | V8.2 |
| V8 | memo do tamanho contíguo, V8.3 | `aprovado`; aceite de produto em W.2 | R.1; V8.4 |
| V9 | acquire com quiet | `aprovado`; padrão force, aceite de quiet em W.2 | R.1; V9.2 |
| V10 | medidas do draw e gates das sondas | V10.3 (6 itens) e V10.7 `aprovado`; item 7 e draw persistente ainda sem código/desenho aprovado | R.1; V10.10 |
| V7 | duas revisões e compactação do cache | passo 1 `aprovado`; gates de produto em W.2; passo 2 `aberto` | R.1; V7.4 |
| — | grandes, com ganho medido lá, para depois do primeiro pacote: leitura de DMA de macro sem dreno (`526b9f24`, 46,5 → 52,3 FPS), read-back assíncrono (`f00e2692`), dispatches dimensionados pela GPU (`3606d26f`), alvo substituído que morre cedo e pool de imagens (`8921f9ba`, `4f68b8a0`), leituras do jogo sem os mutexes dos caches (`a34e72fe`) | `aberto` | V2 |

## V2. O levantamento dos portes (subagente de leitura, 2026-11-14; relato inteiro em `history/speed-survey-2026-11-14.md`)

Dezesseis candidatos de `perf-ledger.md` 6 e 6.1 lidos no diff da referência (Fritchii `v5.8.4`, com o estado no Lichii
`87d84d5`) e conferidos contra esta árvore por `grep` e leitura. **Grau: relato; o planejador conferiu só o que está dito
abaixo como conferido.** Resumo do que muda a fila:

- **Não temos, pequenos e locais** (viram V2 e V3): os da tabela do topo. O de maior efeito provável na cauda é o
  caminho de apagar imagem: aqui o carimbo `CORRUPT_ID` sobre as tabelas de todos os canais roda em release
  (`ENABLE_VALIDATION` é `true` nos dois backends) e `RemoveImageViewReferences` varre as tabelas; a referência mediu
  362 µs → 3,7 µs por imagem apagada, e o nosso coletor apaga 89 imagens por segundo no trecho jogado do Ocarina, com a
  memória de textura acima do "esperado" o tempo todo (12.342 MiB usados, 11.800 esperados, 13.438 críticos; partida
  `212152`, relatório lido pelo planejador).
- **Já temos, por mecanismo nosso:** a escrita de registrador repetida descartada na frente (`9b8b6fdd`; o relato diz
  "igual", não conferido pelo planejador), a cópia de alias que cobre o envio (P-2a), o cache de faixa contígua.
- **Não se aplicam:** dreno por entrada de command list (nunca tivemos), ritmo de leitura de arquivo (não existe aqui).
- **Conferido pelo planejador:** o parâmetro de `ReleaseFences` tem padrão `true` nas duas árvores (V1.1); os números
  da partida `212152`; `Vulkan worker: 601 submits/s` hoje (os 4.840 de `perf-ledger.md` 6 são de antes dos fences
  coalescidos), logo o ganho do submit vazio aqui é menor que o citado lá.
- **Os de teto do coletor** (`669751e2`, `78f38e07` sobem; `c43b2932`, `5b970411` baixam) empurram em sentidos opostos e
  dependem de quanto a memória cai com o resto: ficam para depois da medida de V2.

### V2.1 Desenho curto: o caminho de apagar imagem (portes próprios de `dbd9572a` e `3871de9d`, Eglantine pelo Fritchii; classe localizada)

**Problema (verificado pelo levantamento no código, `history/speed-survey-2026-11-14.md` 15; medido no log `212152`):** cada
imagem apagada (a) carimba `CORRUPT_ID` nas tabelas `image_view_ids` de todos os canais, porque `ENABLE_VALIDATION` é
`true` em release nos dois backends; (b) faz `DescriptorTable::Invalidate` zerar o bitmap inteiro na hora; (c) em
`RemoveImageViewReferences` varre as `image_views` de cada canal ativo procurando a view. O coletor apaga 89 imagens por
segundo no trecho jogado do Ocarina (até ~230 andando, `gpu-contract-inventory.md` 7.10.29). A referência mediu 362 µs e
50 a 130 µs por imagem nesses dois pontos, noutro jogo; **o nosso custo por imagem não foi medido** e é a primeira coisa
que a entrega mede.

**Mecanismo.**
1. **Medida primeiro, em commit próprio:** tempo e contagem do caminho de apagar na linha de estatísticas da resolução de
   views (só com as estatísticas ligadas), para o antes e o depois saírem do mesmo instrumento.
2. **Carimbo só em build de depuração** e **`Invalidate` preguiçoso** (marca a tabela e zera o bitmap no próximo `Read`),
   como `dbd9572a`. O que protege o uso de id velho continua sendo a invalidação da tabela, que não muda de efeito.
3. **Índice reverso** view → (canal, descritor), preenchido onde a view entra em `image_views`, usado por
   `RemoveImageViewReferences` no lugar da varredura, como `3871de9d`; canal inativo é pulado como hoje.
4. Sem política: não é escolha de comportamento (o resultado de cada `Read` e de cada remoção é o mesmo). Se o codador
   achar um caso em que o resultado observável muda, para e reporta.

**Prova.** `DescriptorTable` é cabeçalho de molde: diferencial da forma preguiçosa contra a de hoje, em sequências
aleatórias de `Read`, escrita de memória e `Invalidate` (mesmo par `(descritor, is_new)` em todo `Read`). O índice
reverso como estrutura pura, contra a varredura de hoje como oráculo, em sequências aleatórias de inserir, remover e
trocar de canal. Mutações ditas. `texture_cache.h` não compila na nuvem: `msvc-check`, CRLF preservado.

**O que não muda:** quando a imagem morre (isso é V2.2, `446c34aa`, com desenho próprio porque muda a vida da imagem), os
limiares do coletor, o que é apagado. **Windows:** a linha nova de custo por imagem apagada antes e depois, no Ocarina
andando; quedas por minuto contra o `dev`. **O que derrubaria:** o custo medido por imagem já ser pequeno aqui (aí o
ganho é nenhum e o item fecha só com a medida).


### V2.1.1 Relato: o caminho de apagar imagem, medida, `Invalidate` preguiçoso e índice reverso (codador, 2026-11-14; `1f7e5ce5..3a2cc6d9`)

```text
Item: V2.1. Commits: `1f7e5ce5..3a2cc6d9` (3 commits de código) e o commit deste relato, branch `speed`. Relato: `speed-round.md` V2.1.1.
Harnesses: cq-harness (estendido): dt 2 casos / 452.627 asserções, vdi 2 casos / 1.648.304 asserções, mais pfr 7, fmc 1 e fil 8 casos como antes; -O2 e ASan+UBSan, ordem declarada e sementes 11 e 12, saída 0. storage-cache-harness (lê `back_thread_stats.cpp`): 28 casos, 18 execuções verdes. test_perf_report.py: 28 testes OK.
Mutações: dt 4 de 4 e vdi 5 de 5 derrubadas por asserção (controle 0 de 2 em cada); as 21 antigas do cq-harness continuam derrubadas (cq4 8, cq5 3, c2 10).
msvc-check: msvc-check: 8 file(s): 8 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s); 1 non-C++ file(s) out of scope (base `4aa2d554`).
Não compilou na nuvem: `back_thread_stats.cpp`; `texture_cache.h` e `texture_cache_base.h` (só pelos `vk_`/`gl_` caches); os casos novos compilam os cabeçalhos puros, não os dois sítios do cache.
Só o Windows confirma: build MSVC; o item (13) da linha `View resolution (P8)` no Ocarina andando, antes (`1f7e5ce5`) e depois (`3a2cc6d9`); imagem sem textura velha depois do coletor; quedas por minuto contra o `dev`.
Custo esperado: menos trabalho por imagem apagada e por invalidação de escala; a mais, um teste de bool por `Read` de tabela de imagem (caminho por textura de cada draw) e um registro por entrada nova do mapa de views. Medida: a linha (13) e o tempo de quadro do Ocarina andando.
Lacunas locais decididas: abaixo.
Parei por: fim da entrega.
```

**O que mudou (verificado no diff):**

- `1f7e5ce5`, a medida: `back_thread_stats.h` ganha `image_delete_ticks[3]` e `image_delete_timed`; `DeleteImage`, só com
  as estatísticas ligadas, lê o relógio cinco vezes (depois do bloco de estatísticas que já existia) e soma (a) a volta
  pelos canais (carimbo e `Invalidate` das duas tabelas), (b) `RemoveImageViewReferences`, (c) o resto. Só conta a
  deleção que chega ao fim de `DeleteImage`; o `InvalidateScale`, que também carimba e varre, **não** é cronometrado. A
  linha `View resolution (P8)` mantém o texto e ganha no fim, exatamente:
  `. (13) image deletions timed {:.0f}/s, us per deleted image: the channel tables (validation stamp and invalidation) {:.2f}, the view references {:.2f}, the rest of the deletion {:.2f} (five clock reads per deletion, included)`.
  Custo dos relógios: cinco leituras de TSC sem serialização por imagem apagada (dezenas de ns no total, dentro das
  partes medidas); a 230 imagens/s, bem abaixo de 0,01 ms/s. Desligadas, cinco testes de um bool por deleção.
- `75f07a8d`, porte de `dbd9572a`: `DescriptorTable::Invalidate` só marca; o próximo `Read` zera o bitmap; `Refresh`
  (que zera tudo) desfaz a marca. `Read` vira molde no gerenciador de memória (como no Lichii), para o teste rodar a
  classe real com uma memória substituta; o cache continua passando `Tegra::MemoryManager`. O carimbo `CORRUPT_ID` fica
  sob `#ifndef NDEBUG` nos dois sítios (`InvalidateScale` e `DeleteImage`).
- `3a2cc6d9`, porte de `3871de9d`: `view_descriptor_index.h` (puro): por view, as entradas (canal, descritor)
  gravadas para ela; `Remove` apaga, das views removidas, as entradas dos canais ativos que ainda apontam para elas, e
  esquece a view. `TextureCache::image_view_descriptors`; `VisitImageView` grava onde a entrada entra no mapa (menos a
  view nula); `RemoveImageViewReferences` chama `Remove`.

**Caso achado em que o resultado observável mudaria, e o que foi feito (para o planejador conferir).** O porte literal de
`dbd9572a` mudaria dois leitores do bitmap fora do `Read`: as estatísticas de `VisitImageView` (`read_before`,
`texture_cache.h`, antes do `Read`) e `CaptureBank` (`texture_cache.h`, banco de views e de samplers), que liam
`read_descriptors` direto. Com a limpeza adiada, depois de um `Invalidate` eles veriam bits ainda não zerados: as
estatísticas contariam "reescrita" no lugar de "primeira leitura", e `CaptureBank` aceitaria uma captura que hoje recusa
(quando uma imagem é apagada entre os `Read` do draw e o `StoreViewBank`). Não parei: acrescentei
`DescriptorTable::IsRead(index)`, que responde como o bitmap antigo (falso com a marca posta), e troquei os dois leitores
por ele. O resultado de todo `Read`, de `IsRead` e das cópias das entradas é o de antes, e é o que o teste diferencial
confere. O Lichii (`descriptor_table.h` e o `MemoizeTextures` de `texture_cache.h`) faz o mesmo: o leitor do banco
consulta `invalidated`. Se o planejador preferir parar aqui e decidir, `75f07a8d` sai sozinho (o `3a2cc6d9` não depende
dele).

**Leitores conferidos (grep em `src/video_core`, `4aa2d554`):**

| O que mudou | Quem lê | Conclusão |
| --- | --- | --- |
| `ENABLE_VALIDATION` | `vk_texture_cache.h` e `gl_texture_cache.h` (definem `true`), `texture_cache_base.h` (repassa), os dois laços de carimbo em `texture_cache.h` | só os dois carimbos usam; em release eles não rodam mais, em depuração rodam como antes |
| `CORRUPT_ID` | os laços de carimbo; `UpdateRenderTargets` (`tmp_color_images`, `tmp_depth_image`: outro uso, ids de imagem) | o outro uso não lê `image_view_ids` dos canais e não muda |
| `image_view_ids` do canal | escrito só em `VisitImageView` (`insert_or_assign` nos dois ramos do `is_new`), lido só no ramo `!is_new` | o ramo `!is_new` exige o bit do índice posto desde a última invalidação, e o `Read` que pôs o bit escreveu a entrada: o valor carimbado (ou o id velho, sem carimbo) nunca é lido. Os `image_view_ids` de `vk_rasterizer.h`, `gl_rasterizer.h` e `ImageBase` são outros membros |
| `DescriptorTable::Invalidate` | só os dois laços (`InvalidateScale`, `DeleteImage`), nas tabelas de imagem; as de sampler nunca são invalidadas | efeito igual pelo `Read` e pelo `IsRead` |
| bitmap `read_descriptors` e `descriptors` | `Read`, `Refresh`, `read_before` de `VisitImageView`, `CaptureBank`; `BankTableMatches`, `TryReuseViewBank` e `StoreViewBank` leem só endereço e limite | os dois leitores do bitmap passam por `IsRead`; `descriptors` não muda com a invalidação nas duas formas |
| `image_views` do canal | escrito em `VisitImageView` (`try_emplace`) e apagado em `RemoveImageViewReferences`; nenhum outro escritor nem limpeza | todo valor que entra é gravado no índice (menos a view nula, que é o slot 0 feito no construtor, não está em nenhuma `ImageBase::image_view_ids` e nunca é removida); canal apagado deixa o mapa; canal recriado no slot ganha mapa novo (`ChannelSetupCaches::CreateChannel`); as views só são apagadas de `slot_image_views` em `InvalidateScale` e `DeleteImage`, ambas depois de `RemoveImageViewReferences`; as views de buffer (`CreateImageView`, tipo buffer) nunca são apagadas, e o registro delas fica como a entrada fica |

**Thread, dono, lock:** `image_view_descriptors` mora ao lado de `image_views`, é lido e escrito só nos mesmos dois
lugares, sob o lock do cache de texturas; nada novo de thread ou dono. A marca `invalidated` é da tabela, como o bitmap.

**OpenGL:** compartilha `texture_cache.h`, `texture_cache_base.h` e `descriptor_table.h`; muda o mesmo e dá o mesmo
resultado. Build de depuração (sem `NDEBUG`): o carimbo continua.

**Lacunas locais decididas:** (1) `IsRead` acima; (2) `Read` como molde no gerenciador de memória, para o teste
diferencial rodar o código real (forma do Lichii); (3) o índice reverso num cabeçalho puro com `Record`/`Remove` e o mapa
do canal dado por função, no lugar dos laços no próprio `texture_cache.h` (pedido do prompt); (4) a view nula fica fora
do índice no chamador, como na referência; (5) o harness: **estendi o `cq-harness`** (procurei em `code-index.md`,
`tools/README.md` e `AGENTS.md` 6). O `clear-cover-harness` é o dos cabeçalhos puros do cache de texturas, mas compila
sem o fmt 12; o `descriptor_table.h` puxa `memory_manager.h` → `common/logging.h`, que só compila com o fmt 12 que o
`cq-harness` já traz (`fmt.sh`), e o `Read` é caminho quente por textura de draw, a área dele. Os dois testes também
entram no `tests.exe` (`src/tests/CMakeLists.txt`). O mapa do teste do índice usa um hash local de `TICEntry`
(`std::hash<TICEntry>` está em `texture.cpp`, que o harness não liga). (6) A medida cronometra só `DeleteImage`.

**Mutações (cada uma derrubada pelos dois casos, salvo dito):** dt: `Read` sem a limpeza; `Invalidate` vazio; `IsRead`
ignora a marca; `Read` limpa e não tira a marca. vdi: mexe em canal inativo; apaga entrada que aponta para outra view;
não esquece a view (só o caso dirigido derruba: sem efeito no mapa, só em memória); não grava; segue só o primeiro
registro (só o caso aleatório derruba). Mutação equivalente, fora da lista: `Refresh` sem desfazer a marca (o bitmap já
está zerado, o próximo `Read` zera de novo). **O teste diferencial passaria também com o código de antes** (o oráculo é
o código de antes): a prova de que ele pega uma forma preguiçosa errada são as mutações.

**Não rodou e por quê:** nenhum harness compila os dois sítios do cache (`VisitImageView` grava, `RemoveImageViewReferences`
remove; `IsRead` nos leitores): só o build do usuário; `clear-cover-harness` (não toca o código mudado); Windows, build
MSVC, jogo, A/B.

**O que ficou suposição da referência:** que o tempo por imagem apagada aqui seja relevante (a referência mediu noutro
jogo, com 5 canais e ~5.000 entradas; o Ocarina tem poucos canais); a linha (13) decide. Que o carimbo não proteja nada
em release: verificado aqui pelo caminho de leitura, não só aceito da referência.

**Pedido ao Windows (o que a rodada precisa mostrar):** duas partidas do Ocarina andando, `EDEN_BACK_THREAD_STATS=1`, uma
em `1f7e5ce5` (antes, só a medida) e uma em `3a2cc6d9`, no mesmo dia: o item (13) por imagem nas três partes (o esperado
é a primeira e a segunda caírem perto de zero); imagens apagadas por segundo parecidas nas duas; nenhuma textura velha ou
errada depois de o coletor agir; quedas por minuto e `1% low` contra o `dev`.

## V3. Pequenos e locais

### V3.1 Desenho curto do lote (planejador, 2026-11-14; portes próprios, cada um em commits próprios; fatos de `history/speed-survey-2026-11-14.md` 1, 5, 9 e 16.7, que é relato: o codador confere no diff da referência e no nosso código antes de escrever)

Quatro itens independentes. Um que se mostrar errado ou maior que o dito sai do lote sem prender os outros (o codador
para nele, reporta e segue nos demais).

1. **Sem submit vazio** (`c338269b`, padrão lá desde `0d9dc6e3`). Hoje um fence com draws pendentes dá dois submits:
   `InnerFence::Queue` faz `scheduler.Flush()` e em seguida `SignalFence` chama `rasterizer.FlushCommands()`, que só
   retorna cedo com `draw_counter == 0`. O scheduler passa a contar o que foi gravado desde o último submit
   (`Record` e as outras formas de gravar; `Flush` e `Finish` igualam os contadores) e `RasterizerVulkan::FlushCommands`
   retorna quando nada foi gravado. **Sem política:** um command buffer vazio submetido não tem efeito que se observe;
   se o codador achar quem dependa do tick ou do fence desse submit vazio, para e reporta. Estatística: flushes pulados
   por segundo, na linha `Vulkan worker`. Os 601 submits/s de hoje dizem que o ganho é menor que o citado lá.
2. **`GPU::TickWork` sem tomar o mutex quando não há pedido** (`bc83af56`, bit 2): um atômico posto em
   `RequestSyncOperation` e limpo sob o lock quando a fila esvazia; `TickWork`, chamado por draw, clear e dispatch,
   retorna antes do mutex. O registro do dono do `Composite` (`composite_owner.RecordOwner()`) continua antes do
   retorno. **Contrato entre threads** (quem pede e a trás): a ordem tem de ser a que o mutex já permitia (um pedido
   que chega durante o teste é visto no `TickWork` seguinte, como hoje quando chega logo depois do unlock); o codador
   escreve o argumento no comentário e no relato, e para se achar um pedido que possa ficar sem ser atendido.
3. **Buffers de staging de upload ociosos mantidos** (`7d75f913`, bit 1): `StagingBufferPool::ReleaseLevel` mantém dois
   buffers ociosos por nível, até 32 MiB cada, em vez de liberar tudo a cada varredura de 64 quadros. Custo dito: até
   128 MiB de staging parado. O `upload-staging-harness` extrai a lógica real desse pool: os casos entram lá.
4. **Sem `VkPipelineCache` próprio nos drivers que já guardam o deles** (`70b39fe1`; lá: memória privada −373 MiB,
   quadros acima de 100 ms 30 → 21, pior quadro 141 → 94 ms, pipelines construídos tão rápido quanto). Muda o que é
   lido e gravado em disco, então vai atrás de política L4: `vk_pipeline_cache=driver|app`, padrão `driver` nos drivers
   proprietários da NVIDIA e da AMD (o critério exato é o do commit da referência, lido no diff) e `app` nos outros;
   `app` reproduz o código de hoje em todo driver. O log diz o valor efetivo e o motivo. O cache de shaders em disco
   do emulador (os programas e as chaves) **não** muda: só o blob do driver.

**Para todos:** `msvc-check` sobre a entrega com 0 achados e todo arquivo conferido; testes do que for puro, com mutação
dita; estatísticas só com `BackStats::Enabled()`, acrescentadas sem mudar texto existente; `code_index`. Nada de
`getenv`. **Windows:** os contadores novos; para o item 4, tempo de carga e quadros acima de 100 ms com `driver` e com
`EDEN_POLICY=vk_pipeline_cache=app`, na segunda partida de cada (a primeira repovoa o cache do driver).

**Fora deste lote, com desenho próprio depois:** o alvo de profundidade do próprio clear maior que os alvos de cor
(`f93124a6`, EXP56; é o passo 3b de `gpu-contract-inventory.md` 7.10.19, contrato de 7.10); a vida da imagem apagada
(`75385e99`, `446c34aa`, V2.2).


### V3.2 Relato: o lote pequeno e local, quatro itens (codador, 2026-11-14; `b31763e6..edd5bf71`)

```text
Item: V3 (V3.1, itens 1 a 4). Commits: `b31763e6..edd5bf71` (6 commits de código) e o commit deste relato, branch `speed`. Relato: `speed-round.md` V3.2.
Harnesses: upload-staging-harness: 6 casos / 31 asserções, -O2 em ordem declarada e semente 11, ASan+UBSan semente 12; policy-harness: 66 casos / 902 asserções, -O2 e ASan+UBSan, ordem declarada e sementes 11 e 12, scenarios.py verde; perf-report test_perf_report.py: 28 testes verdes.
Mutações: upload-staging 9 de 9 derrubadas por asserção (5 novas), controle 0 de 6; policy-harness `mutants.py` completo, 135 de 135 derrubadas por asserção (13 novas: 5 no registro, 8 no cabeçalho), linha de base 0 de 68 casos isolados.
msvc-check: msvc-check: 12 file(s): 12 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s); 1 non-C++ file(s) out of scope (base `a504b100`).
Não compilou na nuvem: `vk_scheduler.h/.cpp`, `vk_rasterizer.cpp`, `back_thread_stats.cpp`, `gpu.cpp`, `vk_staging_buffer_pool.cpp` (só as funções extraídas pelo harness), `vk_pipeline_cache.cpp`.
Só o Windows confirma: build MSVC; o contador novo do item 1; carga e quadros acima de 100 ms do item 4 com `auto` (= `driver` na RTX) e com `EDEN_POLICY=vk_pipeline_cache=app`; jogo sem travar (itens 1 e 2).
Custo esperado: item 1, um incremento por comando gravado e uma comparação por FlushCommands; item 2, um load atômico no lugar do lock por draw, clear e dispatch (ganho); item 3, até 128 MiB de staging de upload parado; item 4, nenhum caminho por draw.
Lacunas locais decididas: abaixo, por item.
Parei por: fim da entrega.
```

**Item 1, sem submit vazio** (`b31763e6`, `ea46a651`; porte próprio do Fritchii `c338269b`, padrão desde `0d9dc6e3`; sem
política, como o desenho manda).

- O que mudou (verificado no diff): `Scheduler` conta os comandos em `RecordWithUploadBuffer` (por onde passam `Record`, o
  começo e o fim de render pass, os comandos das queries e o próprio submit); `Flush` e `Finish` igualam a marca de
  submetido; `RecordedSinceSubmit()` diz se algo foi gravado desde então. `RasterizerVulkan::FlushCommands`, depois do
  teste e do zero de `draw_counter` (como antes), retorna sem `Scheduler::Flush` quando nada foi gravado.
- Caminhos de gravação conferidos (verificado): `chunk->Record` só é chamado em `RecordWithUploadBuffer`; este só é
  chamado direto por `vk_buffer_cache.cpp` e por `SubmitExecution`; todo `Record` (137 chamadas de `scheduler.Record` na busca) encaminha para ele. O clear
  adiado (`DeferColorClear`, `DeferDepthStencilClear`) é estado, não comando: **decisão local**, `RecordedSinceSubmit`
  também é verdadeiro com um clear adiado pendente, para que um flush com ele não seja pulado (a referência não tem
  clear adiado).
- Quem depende do tick ou do fence do flush (verificado): `FlushCommands` não devolve nada; `InnerFence::Queue` pega o
  tick antes do próprio `Flush` e não passa por `FlushCommands`; `Scheduler::Wait` dá `Flush` sozinho quando espera o
  tick corrente; `on_submit` só marca a hora do submit para o `TurboMode` (sem efeito sobre o que a GPU faz). Um recurso
  marcado com o tick corrente sem comando gravado (pedido de staging antes da cópia) fica livre um submit mais tarde: é
  atraso, não erro. Nenhum efeito observável do submit vazio achado; o item não parou.
- Threads (verificado): `record_serial` e `submitted_serial` são estado da thread que grava, como o `chunk` que
  `Record`, `Flush` e `Finish` já compartilham sem lock; não são atômicos.
- Estatística (só com `BackStats::Enabled()`): a linha `Vulkan worker:` termina, sem mudar o texto de antes, com
  `; {:.0f} empty flushes skipped/s`. O `perf_report.py` lê só `Vulkan worker: busy N%`; `test_perf_report.py` verde.
- Testes: nenhum novo. Não há parte pura: a contagem mora em `vk_scheduler.h`, que a nuvem não compila, e um teste de
  uma cópia não protegeria a fiação, que é o risco. A cobertura é o build do Windows e o contador.
- Windows: com `EDEN_BACK_THREAD_STATS=1`, o contador acima de zero no Ocarina (onde o fence com draws pendentes é
  frequente) e `submits/s` menor pelo mesmo tanto; jogo sem travar depois de fences e no ocioso.

**Item 2, `GPU::TickWork` sem o mutex quando não há pedido** (`95a5b82e`; porte próprio do bit 2 do Fritchii
`bc83af56`, EXP29; bits 1 e 4 não portados; sem política).

- O que mudou (verificado no diff): `std::atomic<bool> has_sync_requests` em `GPU::Impl`; `RequestSyncOperation` grava
  `true` (release) sob `sync_request_mutex` depois de enfileirar; `TickWork`, depois de `composite_owner.RecordOwner()`
  (que continua o primeiro comando), retorna se um load acquire lê `false`; o laço de antes não muda; ao fim, sob o lock
  e com a fila vazia, grava `false` (relaxed).
- Argumento de ordem (verificado no código, `gpu.cpp`; também no comentário): (a) a bandeira é verdadeira sempre que a
  fila tem pedido visto sob o lock: só `RequestSyncOperation` enfileira, e grava `true` sob o lock depois do push; o
  único `false` é sob o lock com a fila vazia, então não apaga pedido não atendido. (b) Um pedido cuja gravação o load
  não vê foi enfileirado durante o teste e é atendido no `TickWork` seguinte, como hoje um pedido enfileirado logo
  depois do unlock do laço. (c) Quem enfileira e depois faz esta thread tocar (`TickGPU`: a fila da thread da GPU,
  `PushCommand`, e com o split o `Defer` para a trás, `gpu_thread.cpp`) tem a gravação ordenada antes desse tick por
  essas filas; o tick pedido vê `true` ou um `false` posterior, que só existe depois de esse pedido ser atendido. Nenhum
  pedido fica sem atendimento além do que o mutex já permitia; o item não parou.
- Testes: nenhum. São três linhas em `gpu.cpp`, que a nuvem não compila; um modelo do protocolo testaria uma cópia.
- Windows: jogo sem travar em `WaitForIdle`, `FlushRegion` pedido pelo jogo e `RequestComposite`; nenhum contador novo.

**Item 3, staging de upload ocioso mantido** (`50f5ffaa`; porte próprio do bit 1 do Fritchii `7d75f913`, EXP8; bits 2, 4
e 8 não portados: o 2 é o nosso `alias_copy_upload`, o 8 não se aplica; sem política).

- O que mudou (verificado no diff): `StagingBufferPool::ReleaseLevel`, no cache de upload e nos níveis até log2 25 (32
  MiB), apaga todo buffer ocioso de um nível depois do segundo (`std::erase_if` no nível inteiro), zera `delete_index` e
  corrige `iterate_index` como o caminho de antes. Buffers em uso e os segurados como adiados (tick no máximo) nunca são
  apagados; os caches de device-local e de download e os níveis de upload acima de 32 MiB seguem a varredura de antes.
  Custo declarado: no máximo dois buffers ociosos por nível, menos de 128 MiB de staging de upload visível ao host.
- Testes (no harness existente, que agora extrai também `ReleaseLevel` sem alteração): três casos novos (dois ociosos
  mantidos e reusados depois da pausa, sem buffer novo; em uso e adiado nunca apagados; tudo ocioso apagado acima de 32
  MiB e no cache de download). 6 casos / 31 asserções, -O2 ordem declarada e semente 11, ASan+UBSan semente 12.
  Mutações do código real (5 novas, 9 no total) derrubadas por asserção: ramo removido (o código de antes), manter 3,
  ignorar `IsFree`, manter em 64 MiB, manter em todo cache; controle 0 de 6.
- Windows: nenhum contador novo (o desenho não pede); a memória do processo pode subir até 128 MiB.

**Item 4, política `vk_pipeline_cache=auto|driver|app`** (`0f3131f5`, `edd5bf71`; porte próprio do Fritchii `70b39fe1`).

- Critério da referência (verificado no diff de `70b39fe1`, `vk_pipeline_cache.cpp`, `DriverCachesPipelines`):
  `VK_DRIVER_ID_NVIDIA_PROPRIETARY` e `VK_DRIVER_ID_AMD_PROPRIETARY` (4 e 1); lá `use_vulkan_pipeline_cache` vira
  `setting && !DriverCachesPipelines(device)`.
- **Decisão local, dita como o prompt permite:** nenhuma política do registro tem padrão calculado (o padrão de cada
  entrada é um índice fixo em `kEntries`, e o registro não conhece o dispositivo), então a política tem três modos:
  `auto` (padrão, `experimental`, "new default: driver on the NVIDIA and AMD proprietary drivers, app on the others; A/B
  against app owed before main"), `driver` (`experimental`) e `app` (`compat`). `auto` é resolvido onde o cache de
  pipelines é criado.
- O que mudou (verificado no diff): `core/policy_registry.h`, 15ª entrada `vk_pipeline_cache`, enum
  `VkPipelineCacheOwner` e `Snapshot::vk_pipeline_cache`; sem apelido, sem `getenv`. `renderer_vulkan/pipeline_cache_owner.h`
  (novo, puro, sem Vulkan nem o registro): `Mode`, `FromPolicy` (do enum do registro, por `switch`), os dois ids,
  `DriverKeepsOwnCache`, `Decide(mode, driver_id, setting)` e `LogLine`. `vk_pipeline_cache.cpp`: o membro
  `use_vulkan_pipeline_cache` vem de `Decide(...).app_cache`; os ids conferidos por `static_assert` contra `VK_DRIVER_ID_*`;
  uma linha de log no construtor. `app` é o código de antes em todo driver (a opção `use_vulkan_driver_pipeline_cache`
  decide); com `driver` o membro é falso e nenhum dos usos (criar, carregar, salvar periódico, salvar no fim, salvar
  ao trocar de título) roda, e os pipelines são criados com `VkPipelineCache` nulo, como já acontecia com a opção
  desligada. O cache de shaders em disco do emulador (`vulkan.bin`) não muda. Um `vulkan_pipelines.bin` antigo fica no
  disco sem uso.
- **Decisão local:** o cabeçalho puro não inclui o registro. Na primeira forma ele incluía, e a mutação existente
  `session-private-per-TU` deixou de compilar (a unidade de teste nova passava a ver um `Session()` estático sem uso, que
  `-Werror` recusa): o executor de mutações acusou erro de build, não morte. Com o enum próprio e `FromPolicy`, a
  mutação volta a ser derrubada; o mapa do enum é testado com um enum substituto de mesmos nomes.
- Linha de log, exata (uma por criação do cache de pipelines, nível INFO, `Render_Vulkan`):
  `[Policy] vk_pipeline_cache: effective <driver|app> (policy <auto|driver|app>; driver <nome>, id <n>[, which keeps its
  own disk cache of built pipelines | , not one of the NVIDIA and AMD proprietary drivers]): <motivo>`, com o motivo
  `no VkPipelineCache of the emulator; the driver keeps the built pipelines`, `the emulator's VkPipelineCache
  (vulkan_pipelines.bin) is created, loaded and saved` ou `no VkPipelineCache, the setting
  use_vulkan_driver_pipeline_cache is off`. A linha `[Policy] effective` termina com `, vk_pipeline_cache=auto (origin:
  default; experimental: new default: driver on the NVIDIA and AMD proprietary drivers, app on the others; A/B against
  app owed before main; boundary: process)`.
- Testes: `policy.cpp`, caso novo (padrão, `driver` e `app` selecionáveis, as outras no padrão, linha efetiva, quatro
  valores inválidos recusados em ERROR, índice, sem apelido; os casos de `native_acquire_fences` e `compute_write_order`
  passam a esperar a cauda nova). `src/tests/video_core/pipeline_cache_owner.cpp`, novo, no `policy-harness` e no alvo
  `tests`: critério do driver, `driver` e `app` iguais em todo driver, `app` obedece a opção, mapa do enum, quatro
  linhas de log exatas. Mutações novas, 13, todas derrubadas por asserção: no registro, padrão `app`, `auto` projetado como `app`, projeção lendo a entrada 13, `auto` classificado `compat`, nota de `driver` faltando; no cabeçalho, AMD fora do critério, todo driver guarda, `auto` sempre `app`, `app` ignora a opção, `driver` com o cache do emulador, `FromPolicy` trocando `driver` e `app`, log com o modo da política no lugar do efetivo, log sem o motivo. **Correção:** a mensagem de `0f3131f5` diz "14 new: 5 registry, 9 header"; são 13 (8 no cabeçalho), como aqui e no `mutants.py`.
- Windows (o que o desenho pede): na RTX, o log com `effective driver (policy auto; driver NVIDIA ...)`; tempo de carga
  e quadros acima de 100 ms com o padrão e com `EDEN_POLICY=vk_pipeline_cache=app`, na segunda partida de cada (a
  primeira repovoa o cache do driver).

**Não rodou e por quê:** testes dos itens 1 e 2 (sem parte pura; acima). `vk_pipeline_cache.cpp` e o `FromPolicy` com
o enum real: só o `msvc-check` (sintaxe com clang) e o build do Windows. `upload-staging-harness` não cobre o
`TickFrame` real nem a GPU. `command-list-harness`: não toca código desta entrega (e continua sem compilar desde
`84c9e69c`, preexistente, V1.3). Windows, jogo, A/B.

**Suposições da referência:** item 1, que um command buffer vazio submetido não tem efeito (conferido aqui para os
nossos consumidores, acima); item 3, os números de 32 MiB e dois por nível (medidos lá numa RTX 4080); item 4, que os
drivers proprietários da NVIDIA e da AMD guardam em disco os pipelines construídos e que construir sem o
`VkPipelineCache` não é mais lento (medido lá numa partida de dez minutos de um título; não medido aqui).

## V4. Engasgo: o que para a thread de trás (medida antes de mexer)

### V4.3 Desenho curto da medida (planejador, 2026-11-14; classe localizada: só estatística, log e ferramenta; nenhum comportamento muda)

Objetivo: depois de **uma** partida fria do Ocarina com `EDEN_BACK_THREAD_STATS=1`, a ferramenta diz, para cada quadro
acima de 100 ms do trecho jogado, o que a trás e o Vulkan worker estavam fazendo, e diz quanto durou a carga.

1. **Carga** (`LoadDiskResources`; uma linha `[Shaders] load:` sempre, é uma por partida): registros lidos, pipelines
   gráficos e de compute construídos, pulados por tradução antiga (`IsStale`), pulados por recurso do dispositivo,
   com falha, segundos, threads. Em `VideoCommon::LoadPipelines`, a linha de cache apagado passa a dizer a versão
   lida e a esperada (texto novo, a linha antiga continua). Corrigir o `{}` que falta em `Loaded Vulkan driver
   pipeline cache`.
2. **Em jogo, por construção** (com `BackStats::Enabled()`): relógio por etapa em `CreateGraphicsPipeline` e
   `CreateComputePipeline` (ambiente e lowering nativo, tradução, SPIR-V, módulo) e nos lambdas do driver
   (`vkCreateGraphicsPipelines`, `vkCreateComputePipelines`); somas e máximo em atômicos de `BackStats::shared`
   (os workers escrevem só atômicos). **Espera no Vulkan worker:** ao redor do `build_condvar.wait` gráfico e da
   espera por `is_built` de compute, só quando a espera acontece: contagem, soma e máximo.
3. **Linha por construção lenta** (com as estatísticas ligadas): toda construção ou espera acima de 50 ms sai numa
   linha `[Shaders] slow:` com o tipo (gráfico síncrono, gráfico em worker, compute, espera do worker), os hashes dos
   programas, o total e as etapas, e a thread; no máximo 200 por partida, e a contagem das que passaram do limite na
   linha periódica. É a linha que a ferramenta cruza com o CSV.
4. **Linha periódica** no `Report` de `back_thread_stats.cpp` (acrescentada, sem mudar texto existente): `Shader
   builds:` com contagens e ms por etapa de gráfico síncrono, gráfico em worker e compute, tempo de driver, esperas do
   Vulkan worker (contagem, ms, máximo), construções lentas.
5. **D2 do FrameStats:** `WorkKind` ganha "pipeline de compute construído" (tempo na trás), com os casos do
   `frame-stats-harness` e as mutações de `work-mutants.sh`.
6. **Orçamento de memória de vídeo:** `Device` devolve, na mesma consulta de `GetDeviceMemoryUsage`, a soma de
   `heapBudget`; o item (7) da linha `View resolution (P8)` ganha, no fim, o orçamento do último quadro (texto
   acrescentado). Só com as estatísticas.
7. **Ferramenta** (`tools/perf-report/perf_report.py`, com casos em `test_perf_report.py`): no `--summary`, um bloco
   `shaders`: partida fria ou quente (cache apagado; registros lidos), a linha de carga, somas do trecho, e **a
   atribuição**: dos quadros acima de 100 ms do trecho, quantos contêm uma linha `[Shaders] slow:` (pelo tempo do log
   contra o CSV, com o deslocamento que a linha `[FrameStats] ligado` dá), separados por tipo, e quantos ficam sem
   explicação. Log sem as linhas novas: "not in this log", nunca zero.

**O que não muda:** quando e onde cada pipeline é construído, o que é pulado, o formato e a versão do cache. Sem
`getenv`, sem política (não há escolha de comportamento). **Custo com tudo desligado:** as leituras de
`BackStats::Enabled()` nos caminhos de construção (não são caminho por draw) e a linha de carga.

**Testes:** o que for puro vai para cabeçalho próprio com casos (formatação das linhas, o acumulador de etapas e
máximos; o `WorkKind` novo no harness do FrameStats); a ferramenta com casos que caem sem o código (linhas sintéticas:
fria, quente, quadro explicado, quadro sem explicação, log antigo). `msvc-check` com todo arquivo conferido.
**Windows:** uma partida fria (pasta do cache de shaders renomeada) e uma quente do Ocarina; o que precisa aparecer
está em W.

**Fila que esta medida decide (não entra agora):** (a) **o cache em disco sobreviver a uma mudança de tradução**
(guardar o programa antes do lowering, ou refazer o lowering na carga em vez de apagar o arquivo; a referência faz:
"programs of another build lowered again"); (b) compute fora da trás ou pré-construído na carga; (c) o teto do coletor
como sugestão por comportamento.

### V4.4 Relato: medida de carga e de construção de shaders, esperas do Vulkan worker e atribuição na ferramenta (codador, 2026-11-14; `b1456cd2..3ee5b043`)

Seis commits, um por item (o (2) e o (4) juntos, como pedido), mais este do relato. Nenhum comportamento muda: nada do
que é construído, quando, onde ou em que thread; nada do que é pulado; nem formato, nem versão do cache, nem a tradução
(`TRANSLATION_REVISION` intocado).

**Por item:**

- **(6) orçamento** (`b1456cd2`): `Device::GetDeviceMemoryUsage(u64* heap_budget = nullptr)` soma `heapBudget` dos mesmos
  heaps na mesma consulta; o `TextureCacheRuntime` do Vulkan pede só com as estatísticas e guarda em
  `BackStats::shared.image_memory_budget`. O item (7) da linha `View resolution (P8)` ganha, depois de `MiB critical`:
  `; the driver's budget for the same heaps at the last frame N MiB (0: not reported)`.
- **(1) carga** (`c0b00cd5`): uma linha por partida, estatísticas ligadas ou não:
  `[Shaders] load: N records read; G graphics and C compute pipelines built, F failed; skipped S by an older translation, D by a device feature, K duplicate keys; X.XX s on T threads[; stopped before the end]`.
  "Device feature" são os `return` de estado dinâmico e de vértice provocante de `load_graphics`; "failed" é pipeline
  enfileirado que voltou nulo. Os contadores de leitura e pulo ficam na thread da carga; os de construção, nos workers,
  sob o `state.mutex` que já existia (como `built`). Em `VideoCommon::LoadPipelines`, depois de `Deleting old pipeline
  cache`: `[Shaders] pipeline cache deleted: version R read, E expected; every pipeline is built again`. O `{}` do
  caminho em `Loaded Vulkan driver pipeline cache: {}`.
- **(2)+(4) construção por etapa e linha periódica** (`831a31a1`): cabeçalho puro novo `video_core/shader_build_stats.h`
  (`VideoCommon::ShaderBuildStats`). Eventos: `graphics-sync` (gráfico na trás, `CreateGraphicsPipeline()`),
  `graphics-worker` (`TranslateGraphicsPipeline`, tradução e driver no worker), `compute` (na trás), `new-program` (o
  primeiro encontro de um programa em `ShaderCache::RefreshStages` e `ComputeShader`: o ambiente e, no nativo, o
  lowering), `graphics-driver` e `compute-driver` (`vkCreate*Pipelines` num worker de pipeline, fora de uma construção:
  é o caso do gráfico síncrono e do compute, que enfileiram o driver), `graphics-wait` e `compute-wait` (o Vulkan worker
  no `build_condvar.wait`, medido só quando `is_built` ainda é falso). Etapas: ambiente, tradução (CFG e
  `TranslateProgram`), SPIR-V (`MakeRuntimeInfo` a `EmitSPIRV`), módulo (`SaveShader` e `BuildShader`), driver.
  O `Scope` mede na thread que constrói (ponteiro `thread_local`, só existe com as estatísticas); o driver que roda
  dentro de uma construção (worker de tradução, carga) vira a etapa driver dela; as construções da carga abrem um
  escopo `load` que não entra nos totais. Totais em atômicos relaxados de `BackStats::shared.shader_builds`, zerados em
  `BackStats::BeginSession`. Linha nova no fim de cada relatório de 4 s, depois de `Cache locks`:
  `Shader builds: graphics-sync N in X ms (max Y ms; environment A, translation B, SPIR-V C, module D, driver E ms), graphics-worker ... (idem), compute ... (idem), new-program N in X ms (max Y ms); driver compiles outside a build: graphics-driver N in X ms (max Y ms), compute-driver ...; Vulkan worker waits: graphics-wait N in X ms (max Y ms), compute-wait ...; slow (over 50 ms) N; slow lines this session P, over the limit of 200 Q`.
- **(3) construção lenta** (`ee43e674`): `BackStats::ShaderBuildDone` imprime a linha que a medida devolve acima de 50 ms
  (estritamente):
  `[Shaders] slow: <evento> X.X ms on the <back thread|translation worker|pipeline worker|Vulkan worker>; programs <16 hex>...; environment A ms, translation B ms, SPIR-V C ms, module D ms, driver E ms; slow line N of at most 200 this session`
  (a espera diz `; a wait, no stages` no lugar das etapas; sem programa, `programs none`). Limite de 200 por sessão com
  um `fetch_add` atômico (`slow_lines`); o resto conta em `slow_over_limit`, que a linha periódica mostra. **De que
  thread sai:** da que mediu, no fim do evento (trás, worker de tradução, worker de pipeline, Vulkan worker).
  **Logger (verificado em `common/logging.cpp`, `FmtLogMessageImpl` e `FileBackend::Write`; `common/fs/file.h`,
  `WriteSpan`):** não tem fila nem mutex; cada linha é formatada num buffer da pilha e escrita com um `fwrite` só no
  `FILE` do log, que a biblioteca C trava, então linhas de threads diferentes não se misturam. Já é chamado de workers
  (`LOG_CRITICAL` do build gráfico que falha, `LOG_ERROR` da tradução que falha). **Ressalva preexistente:**
  `FileBackend::bytes_written` (o teto de 100 MiB do log) é `size_t` sem atômico, uma corrida de contagem que já existe
  com qualquer log fora da thread principal; esta entrega acrescenta no máximo 200 linhas por sessão de outras threads.
- **(5) D2** (`7b5942c6`): `WorkKind::ComputeBuilt = 4` (`kWorkKinds` 5); `CurrentComputePipeline` cronometra
  `CreateComputePipeline` na trás (construído ou recusado) e entrega ao recorder. O texto do D2 ganha no fim de cada
  tally `; computes novos N (X ms)` e, no fim da frase do que os tempos cobrem, `; computes novos: CreateComputePipeline
  na thread de tras, construidos ou recusados (a compilacao do driver fica num worker)`.
- **(7) ferramenta** (`3ee5b043`): `perf_report.py --summary` imprime, depois das linhas `health`, `shaders:` (fria ou
  quente e por quê), `shaders load:`, `shaders builds over ...` (as linhas `Shader builds` do trecho jogado somadas por
  evento, cada uma posta no tempo do relatório `Back thread:` que ela fecha; a contagem de linhas lentas da sessão) e
  `shaders attribution:` (dos quadros acima de 100 ms do trecho, quantos se sobrepõem a um evento `[Shaders] slow:`,
  por tipo, e quantos ficam sem explicação). Evento: `[t − ms, t]`, `t` o tempo da linha (impressa no fim). Quadro:
  `[t − intervalo, t]` na base de tempo do log. **Origem do `t_ms` do CSV (verificado, `frame_stats.h`,
  `Session::Add`):** o primeiro present da sessão (`origin_`), não a linha `[FrameStats] ligado`; a ferramenta já
  posiciona o CSV pelas janelas (`check_csv`) e reaproveita isso (`load_frames`). O trecho jogado da cauda virou
  `played_stretch()`, usado pela cauda e pela atribuição; o texto da cauda não mudou (os 28 casos antigos passam).
  Conferido à mão: a partida `212152` (`docs/logs/2026-11-13-dev-1b3b73b/`) diz `shaders: cold: the pipeline cache was
  deleted ("Deleting old pipeline cache"; the versions are not in this log)` e `not in this log` para carga,
  construções e atribuição; a `073647` (`2026-11-13-noite-e05e3f1/`) diz `warm: 1458 records read`.

**Procurei antes de construir:** `code-index.md` (estatísticas da thread de trás, FrameStats, `fence_wait_stats.h`),
`tools/README.md`. Reaproveitei o `frame-stats-harness` (já hospeda cabeçalhos puros de estatística com TSan, que serve
aos atômicos escritos de várias threads) em vez do `policy-harness` ou do `ir_suite.sh`; o executor de mutações
`tools/common/header_mutants.py`; o `BackStats::shared` e o padrão `Fixed` com locale clássico de `fence_wait_stats.h`;
o `check_csv`/`load_frames` e o trecho da cauda da ferramenta. A `TranslationReport` de 10 s ficou como está (só cobre o
ramo assíncrono e só soma); a linha nova não a substitui.

**Verificado:**

- `frame-stats-harness/run.sh`: 86 casos / 5.898 asserções em -O2, TSan e ASan+UBSan (eram 76; novos: 10
  `[shader-build-stats]` / 508 asserções, um deles com 8 threads, e o W17).
- `work-mutants.sh`: 43 de 43 derrubadas por asserção (3 novas: compute fora do tally, contagem de imagem no lugar do
  compute, frase de cobertura sem compute), controle 0 de 18.
- Mutações temporárias de `shader_build_stats.h` (script no rascunho, executor compartilhado, cada caso sozinho): 23 de
  23 derrubadas, controle 0 de 10 — troca de pulo antigo e de recurso na linha de carga, parada não dita, segundos com
  uma casa, carga contada, limite de 50 ms inclusivo, sem limite de linhas, limite com um a mais, excedente não contado,
  máximo como último, etapas não somadas, `Reset` sem zerar as linhas, `Take` sem zerar, `Take` zerando as linhas da
  sessão, número da linha a partir de zero, hash invertido, espera com etapas, nome de thread errado, esperas trocadas
  na linha periódica, escopo sem restaurar, escopo inerte ativo, aninhado sem restaurar, driver sempre evento, driver na
  etapa errada.
- `test_perf_report.py`: 28 verdes antes; 34 depois (6 novos na classe `Shaders`: fria com versões, quente pelos
  registros, quadro explicado por evento que acaba dentro e por evento impresso depois do quadro, evento que acaba antes
  do quadro, log antigo, estatísticas desligadas). 13 mutações temporárias do código novo, todas derrubadas por asserção,
  controle verde.
- `storage-cache-harness/run.sh` (inclui `back_thread_stats.h` com `Shared shared`): 28 casos, 18 execuções verdes.
  `log_stub.cpp` do `ir_suite` e um uso de `Counters` compilados só em sintaxe com o `back_thread_stats.h` novo.
- `msvc-check 62c87fb2`: 14 arquivos, 14 conferidos, 0 parciais, 0 achados. `code_index --check`: 0 problemas.

**Não rodou:** a fiação nos arquivos que a nuvem não compila não tem caso (só `msvc-check`); `ir_suite.sh` e
`native-mesh-harness` (nenhum arquivo deles mudou; o `back_thread_stats.h` só ganhou um include puro e uma
declaração); impressão digital da tradução (nada em `shader_recompiler/` mudou); `list-diag-harness`,
`query-*-harness` (não tocam o código mudado); Windows, jogo, build MSVC.

**Só compila no Windows:** `vulkan_device.cpp`, `vk_texture_cache.cpp`, `vk_pipeline_cache.cpp`,
`vk_graphics_pipeline.cpp`, `vk_compute_pipeline.cpp`, `back_thread_stats.cpp`, `shader_environment.cpp`,
`shader_cache.cpp`.

**Custo com tudo desligado:** uma leitura de `BackStats::Enabled()` por construção, por compilação de driver, por espera
gravada do Vulkan worker (já existia a gravação; a leitura entra no lambda) e por primeiro encontro de programa; uma
leitura do ponteiro `thread_local` por etapa (nenhuma é por draw); a linha de carga, uma por partida. Com as
estatísticas ligadas: dois `steady_clock::now` por etapa e por evento, e alguns atômicos relaxados.

**Decisões locais:** (a) um evento `new-program` a mais (o primeiro encontro do programa, onde o lowering nativo
roda, que acontece fora de `CreateGraphicsPipeline`); (b) o driver do gráfico síncrono e do compute é evento próprio
(`graphics-driver`, `compute-driver`), porque roda num worker depois de a construção na trás acabar, e na linha
`slow` desses a etapa `driver` fica 0; (c) programa rejeitado no primeiro encontro e construção que sai por exceção
não são contados (a linha de rejeição já existe); compilação de driver que falha também não; (d) clock
`steady_clock` em ns, não os ticks do `BackStats::Stamp`, porque a linha lenta precisa de ms no ato e os eventos são de
milissegundos; (e) a escrita do `BackStats::ShaderBuildDone` em commit próprio (o (2)+(4) já contava as linhas lentas,
sem imprimi-las); (f) a ferramenta põe cada `Shader builds` no tempo do relatório que ele fecha, para não pegar a linha
do relatório anterior ao trecho nem perder a do último.

**Só o Windows confirma:** build MSVC; numa partida fria (pasta do cache de shaders renomeada) e numa quente do Ocarina,
com `EDEN_BACK_THREAD_STATS=1`: a linha `[Shaders] load:` (fria: `0 records read` e a linha `pipeline cache deleted`
quando a versão mudou), `Shader builds:` a cada 4 s, linhas `[Shaders] slow:` nos engasgos e, no `perf_report.py
--summary`, a atribuição dos quadros acima de 100 ms; o item (7) da linha P8 com o orçamento; o D2 com `computes novos`.

### V4.5 Leitura do planejador sobre a entrega e correção das contas de V4.1 e V4.2 (2026-11-14)

**Correção, erro meu.** As contas de V4.1 e do primeiro parágrafo de V4.2 cruzaram o CSV de quadros com o log somando
o tempo da linha `[FrameStats] ligado`. O `t_ms` do CSV conta a partir do **primeiro present** da sessão
(`frame_stats.h`, `origin_`; verificado pelo codador e pela ferramenta, que alinha o CSV pelas janelas: 12,036 s na
`212152`, 30,222 s na `073647`). O deslocamento era de 7,7 s numa e de 25,8 s na outra. Caíram, e estão marcados como
retirados nos lugares: o jogo entregando várias imagens dentro de um quadro longo (é sempre uma); as paradas "sem
nenhuma imagem criada" entre 185 e 193 s; "nenhum quadro acima de 100 ms" na partida quente (é 1 em 48 s depois da
entrada na cena, e 11 na entrada). **O que se mantém:** a cauda acima de 100 ms é mais de dez vezes maior na partida
fria; os quadros acima de 40 ms são o nível médio; o log de hoje não diz o que ocupa a maior parte dos quadros longos.
**Regra que fica para esta linha:** cruzamento de CSV com log se faz com a origem que o `perf_report.py` imprime
(`CSV t=0 (first present) at … s`), nunca à mão.

**Entrega do V4.3 (`b1456cd2..3ee5b043`), conferido por mim (diff dos arquivos que a nuvem não compila lido):**
- **As duas esperas do Vulkan worker** (`vk_graphics_pipeline.cpp`, `vk_compute_pipeline.cpp`): mesmo mutex, mesmo
  predicado, mesma `wait`; o relógio só é lido quando `is_built` ainda é falso sob o lock, e a nota sai depois de
  soltar o lock. Nada muda na ordem.
- **`CreateGraphicsPipeline` e `CreateComputePipeline`:** o retorno cedo virou um `if` em volta da serialização, com o
  mesmo efeito (serializa só com pipeline e com arquivo); os relógios de etapa são escopos em volta do código que já
  existia. O contexto da medida é uma variável `thread_local` com pilha (construtor guarda o anterior, destrutor
  restaura), então uma exceção no meio não deixa ponteiro pendurado.
- **Carga:** os contadores novos são lidos sob o `state.mutex` que os workers já usavam; a linha sai uma vez.
- **Orçamento:** a mesma consulta de `GetDeviceMemoryUsage`, com um ponteiro opcional; o valor devolvido é o mesmo.
- **Rodado por mim:** `msvc-check` sobre `62c87fb2` (14 arquivos, 14 conferidos, 0 achados); `code_index --check`
  (0 problemas); `test_perf_report.py` (34 casos); a ferramenta nas duas partidas guardadas (`212152`: `cold`, e
  "not in this log" nas três linhas novas; `073647`: `warm: 1458 records read`). Os harnesses e as mutações do codador
  não foram repetidos.
- **Decisões locais aceitas:** o evento `new-program` (o lowering nativo roda no primeiro encontro do programa, fora da
  construção do pipeline); o driver do gráfico síncrono e do compute como eventos próprios; relógio em `steady_clock`.
- **Ponto para o revisor:** a linha `[Shaders] slow:` sai de workers e do Vulkan worker; o logger não tem mutex
  próprio (cada linha é um `fwrite`), como já era para as outras linhas de worker.

## V7. O cache de shaders em disco sobrevive a uma mudança de tradução

### V7.1 Problema e fatos (planejador, 2026-11-14; levantamento de subagente de leitura da mesma data, conferido por mim nos pontos citados)

- **Problema medido:** V4.2. A partida fria tem mais de dez vezes a cauda acima de 100 ms da quente, e toda subida de
  `TRANSLATION_REVISION` apaga o `vulkan.bin` inteiro (`VideoCommon::LoadPipelines`, por `CACHE_VERSION = base +
  TRANSLATION_REVISION`).
- **O que um registro guarda (verificado, `GenericEnvironment::Serialize`):** o `code` **depois do lowering nativo**, as
  respostas às leituras que a tradução fez (`cbuf_values`, `texture_types`, `texture_pixel_formats`,
  `storage_pointer_types`, `cbuf_replacements`), o `sph`, tamanhos, e a chave do pipeline. **Não guarda IR nem
  SPIR-V:** a carga (`PipelineCache::LoadDiskResources`) traduz, emite e constrói cada pipeline de novo com o código do
  build que lê.
- **Consequência (verificado):** uma mudança que só altera o que se calcula **a partir** do registro (passes de IR,
  backend SPIR-V) já chega a todo pipeline na carga, sem apagar nada. Das sete revisões do histórico de
  `translation_revision.h`, três são do lowering (1, 2, 4) e quatro são de passes de IR (3, 5, 6, 7), além da base 39
  do Vulkan: mais da metade das partidas frias dos últimos dias não precisava ser fria.
- **O que realmente invalida um registro:** (1) o lowering mudar a saída: o `code` guardado e o hash do programa, que
  é calculado sobre ele (`GenericEnvironment::Analyze`), deixam de ser os do build; (2) o formato do registro mudar;
  (3) o **ambiente vivo** passar a responder diferente a uma pergunta gravada (a resposta velha fica no registro).
- **O que acontece quando a tradução nova faz uma pergunta que o registro não tem (verificado):** o
  `FileEnvironment` lança `Shader::LogicError("Uncached read …")`, `CreateGraphicsPipeline` loga e devolve nulo, e a
  carga conta o registro como falha (`[Shaders] load:`, V4). O pipeline é construído quando o jogo o usa e gravado de
  novo, no fim do arquivo.
- **Defeito que isso expõe (verificado, `load_graphics`):** chave gráfica repetida fica com o **primeiro** registro
  (`state.graphics_keys.insert`). O registro velho que falha continua na frente do novo que funciona: o pipeline seria
  construído em jogo e regravado **a cada partida**, e o arquivo cresceria sem fim. Em compute não há esse conjunto: os
  dois são construídos e fica o primeiro que deu certo.
- **A referência** (Lichii, `shader_cache_v2/`): guarda o programa **original** por registro, com um carimbo do
  lowering; na carga, registro de outro lowering é baixado de novo em paralelo e os registros de pipeline são movidos
  para o hash novo. É o passo seguinte (V7.3), não este: pede função de lowering pura (o nosso lê políticas de sessão e
  memória do jogo no mesmo trecho), formato novo e regravação de chaves.

### V7.2 Desenho curto do passo 1: duas revisões e compactação (planejador, 2026-11-14; classe **contrato**: muda a regra de invalidação de R1, `architecture-plan.md` 12.6.1; fica nesta branch até o revisor ver)

1. **Duas revisões em `shader_recompiler/translation_revision.h`:**
   - `RECORD_REVISION`: o que um registro **significa**. Sobe quando muda a saída do lowering nativo, o formato do
     registro, ou a forma como um ambiente vivo responde a uma leitura gravada. **É a única que entra no
     `CACHE_VERSION`** (`base + RECORD_REVISION`), nos dois backends.
   - `TRANSLATION_REVISION`: o que se calcula a partir do registro. Continua a subir a cada mudança de saída da
     tradução (a disciplina da impressão digital não muda), **mas deixa de apagar o cache**.
   - Valores de partida escolhidos para o `CACHE_VERSION` de hoje não mudar (Vulkan 46, OpenGL 24): os caches
     existentes continuam válidos. **Na dúvida sobre qual subir, sobe `RECORD_REVISION`** (o comentário diz).
2. **A impressão digital acusa a revisão certa** (`tools/native-shader-harness/fingerprint.*`): uma coluna nova por
   programa com o hash do código depois do lowering (o `unique_hash` do ambiente, se o caso capturado o tiver; senão
   o que o codador achar equivalente e disser). `check`: hash do lowering mudou sem `RECORD_REVISION` subir é falha;
   módulo ou relatório mudou sem `TRANSLATION_REVISION` subir continua falha. Formato do arquivo sobe para 2; o
   arquivo é regenerado no mesmo commit, e o digest dos módulos tem de continuar `1c938d85` (nada da tradução muda).
   Casos em `test_fingerprint.py` para as duas falhas e para as duas subidas aceitas.
3. **Compactação na carga** (`VideoCommon::LoadPipelines` e `LoadDiskResources`): a leitura passa a dizer a faixa de
   bytes de cada registro; a carga guarda o desfecho por registro. Ao fim, se a carga **não foi interrompida** e há
   registro que **falhou**, que está **velho pelo salt** ou que é **chave repetida**, o arquivo é reescrito sem eles
   (cabeçalho mais as faixas mantidas, num arquivo temporário trocado pelo original), antes de o jogo começar a
   gravar. De uma chave gráfica repetida fica o **último** registro que não falhou; o que foi pulado por recurso do
   dispositivo **fica** (vale em outra configuração). A linha `[Shaders] load:` ganha, no fim, quantos registros
   saíram e o tamanho antes e depois; falha na troca do arquivo é linha de erro e o arquivo antigo fica.
   **Thread:** tudo na thread da carga, depois de `workers.WaitForRequests`, onde nada grava no arquivo. Se o codador
   achar quem possa gravar nesse intervalo, para e reporta.
4. **Chave gráfica repetida na mesma carga:** para o registro novo não esperar a partida seguinte, quando um registro
   gráfico falha a chave sai do conjunto de vistas **se** a falha acontecer antes de a leitura passar pelo repetido;
   o caso geral fica com a compactação (o codador escolhe a forma mais simples que não crie corrida: o conjunto é da
   thread de leitura, os workers só marcam o desfecho sob o `state.mutex`).
5. **Regras e docs no mesmo lote:** o comentário de `translation_revision.h`; `AGENTS.md` 6 (linha da impressão
   digital) e 11 (a armadilha do cache: qual revisão sobe quando); `docs/dumps/README.md` se citar a regra;
   `tools/dumps/pipeline_cache.py` só se o formato do registro mudar (não muda).

**O que não muda:** o formato do registro, o que é gravado, a chave, a tradução (digest igual), o momento em que os
pipelines são construídos na carga. **O que muda de comportamento:** uma subida de `TRANSLATION_REVISION` não apaga
mais o cache; o arquivo é reescrito quando tem lixo.

**Risco declarado, e o que o segura:** classificar errado uma mudança (subir `TRANSLATION_REVISION` quando o registro
mudou de sentido) faz uma rodada usar registros velhos, que é o defeito de S15.73. Seguram: a coluna do lowering na
impressão digital (pega toda mudança de saída do lowering no corpus); a regra "na dúvida, `RECORD_REVISION`"; a linha
`[Shaders] load:`, que diz quantos pipelines vieram do arquivo; e, para uma rodada que valida correção de tradução, o
roteiro continua podendo pedir a pasta do cache renomeada. O que **não** tem trava automática: a mudança de resposta
do ambiente vivo (item 3 de V7.1).

**Testes:** o plano de compactação num cabeçalho puro (desfechos → faixas mantidas; último que não falhou; pulado por
dispositivo fica; interrompida não compacta), com mutações; ida e volta em disco (gravar registros com
`SerializePipeline`, ler com `LoadPipelines`, compactar, reler) no harness que já compila `shader_environment.cpp`
(o caso de ida e volta de compute de `src/tests/video_core/native_shader.cpp` roda em algum: achar e ampliar);
`test_fingerprint.py`; `fingerprint.sh check` OK com o arquivo novo; `msvc-check`. **Windows:** depois do build, a
primeira partida do Ocarina **não** apaga o cache (`[Shaders] load:` com os registros construídos); o arquivo não
cresce entre duas partidas iguais.

### V7.3 Passo 2, na fila (não entra agora)

Sobreviver também à mudança do **lowering**: guardar no registro o programa original e o que o lowering usa
(instruções capturadas com a cauda do BRX, guardas de trap verificadas, endereço, cabeçalho, as políticas que ele lê),
extrair o lowering como função pura, e refazê-lo na carga com a regravação das chaves, como a referência. Decide-se
depois de a medida do V4 dizer quanto da cauda fria sobra com o passo 1.

### V7.4 Relato: duas revisões, a coluna do lowering na impressão digital e a compactação na carga (codador, 2026-11-14; `4a82fe4d..e4b04c87`)

Oito commits sobre `03f34909`, mais este do relato. O item 3 saiu em quatro commits (plano puro, arquivo, linha,
fiação), e o item 4 num próprio, para cada um ter um efeito só.

**Por item:**

- **(1) duas revisões** (`4a82fe4d`): `translation_revision.h` tem `RECORD_REVISION = 7` e `TRANSLATION_REVISION = 7`;
  `CACHE_VERSION = CACHE_VERSION_BASE + RECORD_REVISION` nos dois backends. **As versões não mudam:** Vulkan `39 + 7 =
  46`, OpenGL `17 + 7 = 24`, com os `static_assert` passados para `RECORD_REVISION != 7 || CACHE_VERSION == 46` (e
  `24`); a impressão digital regenerada diz `vulkan_cache_version 46`. O comentário diz qual sobe quando, com "na
  dúvida, `RECORD_REVISION`"; o histórico ficou como estava, com a nota de que até 7 havia uma revisão só e daí em
  diante as duas contam separadas. **Usos de `TRANSLATION_REVISION`** (`grep -rn` em `src`, `tools`, `docs`): os dois
  `CACHE_VERSION` e `fingerprint.py`; nenhum outro, então nenhuma parada.
- **(2) impressão digital** (`6dc2f0fb`): o caso capturado **não tem** o hash do código depois do lowering de um jeito
  que dependa do build: os `.ash` do zip são o código **já baixado** pelo build que os dumpou (o nome traz o
  `unique_hash` desse build), e o caso só os traduz. O equivalente escolhido (decisão local, abaixo): o zip guarda os
  programas nativos **antes** do lowering (`*_native_*.bin`: 1.448 `accepted`, 1.653 `brx`, 101 `rejected_at`), e o
  primeiro caso oculto, com `EDEN_NATIVE_LOWERED_REPORT`, baixa cada um com o lowering desta árvore como
  `shader_environment.cpp` o chama e escreve um digest de 64 bits por programa e uma linha de fechamento. Só código de
  teste; nenhuma asserção nova (os totais do Catch2 entram no digest). Formato 2 do arquivo: `record_revision`,
  `translation_revision`, `vulkan_cache_version` (base mais `RECORD_REVISION`), o mesmo `digest` do formato 1 (módulos
  e linhas do relatório, mesma fórmula), `lowered`, `lowered_digest` e uma segunda tabela, uma linha por programa
  nativo. `check`: lowering mudou sem `RECORD_REVISION` subir é falha; módulo ou linha do relatório mudou sem
  `TRANSLATION_REVISION` (ou a base do Vulkan) subir continua falha; uma subida não cobre a parte da outra.
  `check-modules` compara também o lowering. Relatório do lowering ausente, sem fechamento ou que não cobre os
  programas nativos do zip torna a rodada inválida (saída 3). **Digest dos módulos: `1c938d8584c751f0`, o mesmo**;
  lowering: 3.202 programas, 3.202 aceitos, digest `61fdf9ad296b262d`; duas escritas de duas rodadas iguais byte a byte.
- **(3) compactação na carga:**
  - `f7d159db`: cabeçalho puro novo `video_core/pipeline_cache_compaction.h` (`MakePlan`): sai registro que falhou,
    velho pelo salt e, de uma chave com vários registros (um grupo), todo registro menos o último que não falhou nem é
    velho; fica o pulado por recurso do dispositivo; nada é reescrito com a carga parada ou parcial, com registro sem
    desfecho ou com faixas que não cobrem o arquivo, e o plano diz por quê.
  - `52242ec9`: `VideoCommon::LoadPipelines` devolve `PipelineFileRead` (lido ou não, lido até o fim, tamanho do
    cabeçalho e do arquivo, `[início, fim)` de cada registro na ordem das chamadas); a leitura é o mesmo código, movido
    para um auxiliar. `VideoCommon::RewritePipelineFile`: recusa se o arquivo não tem mais o tamanho lido (alguém
    escreveu), copia as faixas para `<arquivo>.compact`, fecha e confere, confere o tamanho e só então troca com
    `std::filesystem::rename`; qualquer falha é `LOG_ERROR` (`[Shaders] pipeline cache file not rewritten: ...; the old
    file is kept as it was`), apaga o temporário e deixa o original. O OpenGL ignora as faixas (dito na chamada).
  - `2dae9db8`: a linha `[Shaders] load:` ganha no fim um destes textos:
    `; no cache file` · `; file kept, no record to remove, X bytes` ·
    `; file rewritten without N records (F failed, S by an older translation, D duplicate keys), X -> Y bytes` ·
    `; file not rewritten (<motivo>), X bytes` · `; file not rewritten: the rewrite failed (the error above), the old
    file is kept, X bytes`. Motivos: `the load was stopped`, `the load did not read the whole file`, `a record has no
    outcome`, `the record ranges do not cover the file`. O texto de antes não muda (o `perf_report.py` lê a linha
    inteira e os registros lidos pelo começo).
  - `69e55e29`: `LoadDiskResources` guarda um desfecho por registro em ordem (velho, dispositivo e repetido pela
    thread da leitura; construído ou falhou pelo worker, sob o `state.mutex` que já guardava as contagens) e o grupo da
    chave (gráfica depois da normalização do `alpha_test_ref`; compute também). Depois de `workers.WaitForRequests`,
    junta com as faixas, faz o plano e chama a troca.
  - **Thread (a parada pedida; verificado, sem parada):** nada grava o `vulkan.bin` entre o fim de
    `workers.WaitForRequests` e o fim da troca. `SerializePipeline` só roda na `serialization_thread`
    (`vk_pipeline_cache.cpp`, `SerializeGraphicsPipeline` e `CreateComputePipeline`), alimentada só pelas construções da
    thread de trás (`CreateGraphicsPipeline()`, `AdoptTranslatedGraphicsPipelines`, `CreateComputePipeline`); as
    construções da carga não serializam; a `serialization_thread` é drenada no começo da carga; e todo frontend chama a
    carga antes de o jogo rodar: `qt_common/render/emu_thread.cpp` antes de `gpu.Start` e `OnGpuReady`, e na recarga
    com `system.Pause()` e `gpu.WaitForIdle()`; `yuzu_cmd/yuzu.cpp` e `android/.../native.cpp` antes de `System::Run`
    (no `yuzu_cmd` a GPU já começou, mas o jogo não). A troca ainda recusa um arquivo cujo tamanho mudou desde a leitura.
- **(4) chave gráfica repetida** (`c01d0f28`): a thread da leitura guarda, por chave gráfica, o registro que a detém;
  num repetido, lê sob o mutex o desfecho que o worker deu a ele, e se for `Failed`
  (`PipelineCacheCompaction::ReplacesEarlier`) o novo toma a chave e segue como um primeiro (checagens de dispositivo,
  fila); senão é repetido, como antes. O mapa fica na thread da leitura; os workers só marcam desfechos.
- **(5) regras e docs** (`e4b04c87`): `AGENTS.md` 6 ganhou a linha da impressão digital (não existia nesta branch) e 11
  a armadilha reescrita com as duas revisões; `docs/dumps/README.md` descreve o formato 2; `tools/README.md` e
  `code-index.md` nos commits de cada peça. `tools/dumps/pipeline_cache.py` intocado: o formato do registro não mudou.

**Procurei antes de construir:** `code-index.md`, `tools/README.md`, os casos de `native_shader.cpp` e
`native_shader_captured.cpp`, `tools/native-lowering-diff` (o leitor `corpus.h` e a chamada do lowering de `hash.cpp`,
cujas convenções o relatório do lowering segue; não incluí o `corpus.h` porque mora em `tools/` e o laço tem seis
linhas). Reaproveitei: o caso oculto e o `fingerprint.py` (ampliados, sem harness novo); o `frame-stats-harness` para os
casos puros (já hospeda cabeçalhos puros de `video_core`) e o executor `tools/common/header_mutants.py`; o `ir_suite.sh`
para a ida e volta. **O caso de ida e volta de compute de `native_shader.cpp` não rodava em nenhum harness**: no
`ir_suite.sh` ele dava SIGSEGV (o `shader_environment.cpp` não é ligado; `native-shader-gaps.md`, a lista dos que morrem
nos dois). Ampliei o `ir_suite.sh` com `NATIVE_IR_VIDEO_ENV=1`, que liga o `shader_environment.cpp`; com isso ele passa,
e o caso novo `[pipeline-cache-file]` mora ao lado dele.

**Verificado:**

- `fingerprint.sh check` na ponta de partida: OK, `1c938d8584c751f0`. Na ponta da entrega: OK, digest
  `1c938d8584c751f0`, lowering `61fdf9ad296b262d` (revisões 7 e 7, Vulkan 46).
- Mutação temporária do lowering (`source_size + 16` nos programas aceitos): `check` falha com 3.148 programas nativos
  nomeados e **0 módulos mudados** (o formato 1 teria passado); aceita com `RECORD_REVISION = 8` (`vulkan_cache_version
  46 -> 47`); continua falhando com `TRANSLATION_REVISION = 8` no lugar. Desfeita.
- `test_fingerprint.py`: 41 testes (eram 23): as duas falhas, as duas subidas aceitas, as três subidas que não cobrem a
  parte da outra, a versão do Vulkan como base mais `RECORD_REVISION`, o formato 1 recusado, ida e volta do arquivo, as
  quatro recusas do relatório do lowering, e um caso ponta a ponta pelo script. 11 mutações temporárias do
  `fingerprint.py`, todas derrubadas; controle verde.
- `frame-stats-harness/run.sh`: 94 casos / 5.977 asserções em -O2, TSan e ASan+UBSan (eram 86; novos: 7
  `[pipeline-cache-compaction]` e 1 `[shader-build-stats]`).
- `compaction-mutants.sh`: 19 de 19 derrubadas por asserção, controle 0 de 7. Mutações temporárias da linha de carga
  (`shader_build_stats.h`, executor compartilhado): 8 de 8, controle 0 de 11.
- `NATIVE_IR_VIDEO_ENV=1 NATIVE_IR_TEST=native_shader.cpp ir_suite.sh '[pipeline-cache-file],Native storage pointer
  classifications*'`: 2 casos / 41 asserções. Quatro mutações temporárias de `shader_environment.cpp` (início do
  registro depois da contagem, sem a guarda de tamanho, parada lida como completa, sem `seekg` antes de uma faixa):
  cada uma derruba o caso.
- `msvc-check 03f34909`: 11 arquivos, 11 conferidos, 0 parciais, 0 não conferidos, 0 achados.
  `code_index --check`: 0 problemas.

**Não rodou:** a fiação em `vk_pipeline_cache.cpp` (itens 3 e 4) não tem caso: o arquivo não compila na nuvem, e só a
regra do item 4 (`ReplacesEarlier`) e o plano estão em cabeçalho puro; `policy-harness` (não pedido; nada de política
mudou); `native-mesh-harness` além do que o `fingerprint.sh` compila; `test_perf_report.py` (a ferramenta não mudou, e
o texto acrescentado vai no fim da linha que ela lê inteira); Windows, jogo, build MSVC.

**Só compila no Windows:** `vk_pipeline_cache.cpp`, `gl_shader_cache.cpp` (o `shader_environment.cpp` compila no
`ir_suite.sh` com a variável).

**Custo com tudo desligado:** na carga, um empurrão num vetor sob o mutex por registro, um mapa por chave na thread da
leitura, e, quando há lixo, a cópia do arquivo (uma vez por partida). Nada no caminho por draw ou por quadro.

**Decisões locais:**
- (a) a coluna do lowering é **uma segunda tabela** sobre os programas nativos do zip, não uma coluna das linhas dos
  `.ash` (que não veem o lowering, acima). A chamada segue `LowerNativeCode`: toda TRAP como armadilha verificada,
  spills ligados, geometria no `stage3`, os modos das políticas da sessão (os padrões); o endereço é a base do nome do
  arquivo, como em `hash.cpp` (o emulador soma o cabeçalho: os valores de LEPC diferem disso, igual em toda rodada). O
  digest cobre as palavras, os deslocamentos de origem, o tamanho de origem, o banco de textura e a aceitação com o
  deslocamento, não o texto do erro. **Observação de passagem:** os 101 `rejected_at` do zip baixam hoje, com as
  políticas padrão; não é evidência de que o emulador os aceite (o emulador recusa antes armadilha fora de compute).
- (b) `check-modules` compara também o lowering (uma mudança só de campos do relatório não muda nenhum dos dois).
- (c) compute também tem grupo pela chave; no disco fica o último que não falhou (na memória continua o primeiro que
  construiu, como antes). De uma chave gráfica com o primeiro construído e o último pulado como repetido (sem tentativa),
  fica o último, como o desenho manda ("o último que não falhou").
- (d) o OpenGL só adapta (ignora as faixas, com comentário): a carga dele não guarda desfecho por registro, não pula o
  velho e, com contexto estrito, constrói na própria thread; compactar pediria essa contabilidade primeiro.
- (e) a troca recusa um arquivo que mudou de tamanho desde a leitura (guarda barata contra um escritor que a análise
  não tenha visto). A troca é `std::filesystem::rename` sobre o arquivo existente: no libstdc++ é `rename(2)`; **no
  MSVC, hipótese** de que substitui o destino (`MoveFileExW` com `MOVEFILE_REPLACE_EXISTING`); se não substituir, sai a
  linha de erro e o arquivo antigo fica.
- (f) arquivo ausente e arquivo apagado pela versão dão os dois `; no cache file` (o apagado já tem a linha `pipeline
  cache deleted` antes).

**Só o Windows confirma:** o build MSVC; uma partida do Ocarina depois do build **não** apaga o cache (`[Shaders]
load:` com os registros construídos, sem `pipeline cache deleted`) e termina em `; file kept, no record to remove` ou
`; file rewritten without ...`; duas partidas iguais seguidas: o tamanho do `vulkan.bin` não cresce entre elas, e a
segunda diz `file kept`; nenhuma linha `pipeline cache file not rewritten`.

## V8. Onde o tempo está na sacada: perfil de CPU do `dev` e o que ele ordena

### V8.2 O que a leitura dos planos antigos muda (planejador, 2026-11-14, a pedido do usuário; `perf-ledger.md` Mapa M.1 a M.2.1, 8.3 a 8.5 e 9.1, `ocarina-walk-design.md` 37 e 40, `gpu-contract-inventory.md` 7.9.37, lidos no `dev` `9fb5ec86`)

**A fila que eu tinha escrito aqui repetia, pior, o que o mapa do `perf-ledger.md` já tem. Retirada; o que vale:**

| O que eu tinha posto | O que os docs já diziam | Fica |
| --- | --- | --- |
| "macro lendo memória sem dreno: o maior ganho provável" | `perf-ledger.md` seção 2, item 2 (medido): dos ~21 ms de frente esperando a trás, só ~2,5 ms são paralelismo perdido; o resto é a trás trabalhando. "Tirar todos os drenos renderia no máximo esses 2,5 ms." A referência reverteu o próprio estreitamento (`274ce2d1`, sem ganho) | **retirado** |
| "filtrar escrita de registrador repetida" | 9.1: o `FrontWrite` já descarta a escrita que repete o valor; o volume que sobra é o do laço de instância (C-2, entregue no `dev`, `front_instance_loop`) e as escritas de macro em bloco (P-4) | **retirado**; é C-2 e P-4 do mapa |
| "o laço do anel custa 13,6%" | 8.3: é giro de espera | **retirado** |
| "relógio do jogo mais barato" | 9.1: olhado, não é candidato | **retirado** |
| "acquire já satisfeito não drena" (V6) | é o C-3 do mapa, com pré-desenho em `ocarina-walk-design.md` 40; teto dentro dos ~2,5 ms | fica, pelo pré-desenho de lá |
| "memo do tamanho contíguo" (V8.3) | é o E1 de 8.4 e o P5 de 7.9.37 ("fica para depois da rodada"; a referência usa cache por thread de 1.024 entradas, também invalidado por qualquer mapeamento) | fica; a medida de hoje é a rodada que P5 esperava: 0,04 caminhada por draw e ~8% da trás |

**O V1 já estava respondido antes de eu desenhá-lo.** `ocarina-walk-design.md` 37 (D5 no Windows, 2026-11-12): as
esperas forçadas pendentes entregam ~41 MB/s de download de buffer; "só as quietas (~28%) são o caso seguro de C-1".
O V1 pulou todas. **Retirado também** o que escrevi em V1.5, que a variante só das quietas "não vale" (dito sem
medida). Ela é o C-1 do mapa: na sacada as quietas são 43 a 45 de ~155 esperas por segundo, e a espera de fence soma
~7 ms por quadro; se uma quieta custa o que custa uma pendente, o teto é ~2 ms por quadro (**hipótese**; o D5 não
separa o tempo por tipo).

**O que eu faço nesta branch, em ordem (cada um pequeno, cada um ligável por variável ou só estatística):**
1. **`native_acquire_fences=quiet`:** a espera forçada é pulada só quando não há nada pendente para entregar (a
   classificação do D5, `fence_wait_stats.h`), mais o tempo por tipo de espera na linha D5. Padrão continua `force`.
2. **V8.3** (o memo do tamanho contíguo), com a estatística que separa as causas; antes do codador, somar ao desenho
   a ideia barata de 8.4 (saltar pela continuidade de página grande) como primeiro commit.
3. **C-3**, pelo pré-desenho de `ocarina-walk-design.md` 40.

**O que não é desta branch:** a ordem geral (mora no mapa, que é de quem cuida do `dev`); a medida de C-2, CQ2, CQ4 e
CQ5, que entraram no `dev` e têm nas partidas de hoje (`105948`, `112545`) os primeiros números de Windows; P-4; o
alvo recriado no clear (D1/P-2 do mapa). As partidas e o perfil estão em `docs/logs/2026-11-14-speed-cf460d1/` desta
branch, para quem cuida do `dev` ler.

**Regra que fica para esta linha:** antes de desenhar um item de desempenho, ler a linha dele no mapa do
`perf-ledger.md` e a seção que ela aponta. Dois erros de hoje (V1 e a fila acima) eram evitáveis assim.

### V8.3 Item 1: o memo do tamanho contíguo sobrevive a um mapeamento que não o toca (planejador, 2026-11-14; desenho curto, classe **contrato**: threads de serviço escrevem a tabela, a trás lê)

**Problema (verificado no código, `memory_manager.cpp` e `.h`; medido na partida `112545`).**
- O memo existe: `MemoryManager::DeviceContiguousSize` guarda 32 trechos (`contiguous_runs`) e só anda a tabela
  (`WalkContiguousRun`) quando nenhum serve. Um trecho só vale enquanto `mapping_generation` não muda, e ela muda em
  **todo** `Map`, `MapSparse` e `Unmap` do espaço de endereços (`map_generation.h`), toque ou não o trecho.
- O log dá 0,04 caminhada por draw (~1.700 por segundo, ~92 por quadro); cada uma anda até o dobro do pedido (até
  16 MiB, 4.096 passos em páginas de 4 KiB, cada passo com duas ou três consultas à tabela). O perfil dá ~8% da thread
  de trás nisso. **Hipótese da causa:** o jogo mapeia ou desmapeia algumas vezes por quadro e cada mudança invalida os
  32 trechos; a alternativa é despejo (32 entradas em rodízio). O log de hoje não separa as duas.

**Mecanismo.** A validade do trecho deixa de ser a geração global e passa a ser por faixa, com protocolo próprio sob o
`contiguous_mutex` que já existe. Num cabeçalho puro novo (`video_core/contiguous_run_cache.h`), usado por
`MemoryManager`:
1. **Quem muda a tabela** (`Map`, `MapSparse`, `Unmap`, dentro do `ChangeScope` que já abrem): antes da primeira
   escrita, sob o mutex, invalida os trechos que **tocam** a faixa mudada e marca "mudança em curso" (contador e uma
   época que só cresce); depois da última escrita, sob o mutex, invalida de novo os que tocam e desmarca. **Tocar** é
   sobrepor ou encostar: a faixa mudada é alargada para fora até os limites de página grande (uma mudança dentro de uma
   página grande muda a entrada dela) e comparada como intervalo fechado com o trecho (um mapeamento que começa onde um
   trecho `complete` terminou pode alongá-lo).
2. **Quem lê** (`DeviceContiguousSize`): sob o mutex, um trecho guardado e não invalidado serve, sem olhar a geração.
   Na falta, lê a época, solta o mutex, anda a tabela, retoma o mutex e **só guarda** se não há mudança em curso e a
   época é a mesma; o valor da caminhada é devolvido de qualquer forma, como hoje.
3. **Por que não há acerto velho:** um trecho que a mudança toca é invalidado sob o mutex antes de qualquer escrita
   dela; um acerto anterior a isso vê a tabela de antes. Um trecho calculado durante uma mudança não é guardado. A
   geração global continua existindo para os outros memos (binding, uniformes), sem mudança.
4. **Tabela:** 32 → 128 trechos, com despejo em rodízio como hoje (a busca é linear sob o mutex: ~16 mil chamadas por
   segundo).
5. **Estatística** (com as estatísticas ligadas, acrescentada no fim do trecho `binding memos (7.9.37)` da linha
   `Native storage bindings`): caminhadas por draw (já existe), trechos invalidados por mudança de mapeamento por
   segundo, mudanças por segundo, despejos de trecho válido por segundo, caminhadas não guardadas por mudança em curso.

**O que não muda:** o valor devolvido para uma tabela parada; `WalkContiguousRun`; a geração e os memos que a usam;
`Map`/`Unmap` fora das duas chamadas novas. **Thread e dono:** o cache é do `MemoryManager`; escritores são as threads
de serviço que já seguram o `command_map_mutex` (quando existe) e o `ChangeScope`; a ordem dos locks é
`command_map_mutex` → `contiguous_mutex`, e o leitor nunca pega o primeiro com o segundo na mão (o codador confere e
para se achar o contrário). A corrida herdada de 7.9-D22 (entradas da tabela escritas sem atômico) fica como está.

**Aproveitar a obra (`AGENTS.md` 4):** passo maior da caminhada quando a página grande é contínua
(`SetBigPageContinuous`): **fica para depois**, decide-se com a estatística nova (se as caminhadas caírem para perto de
zero, não vale). Caminhar só o pedido em vez do dobro: **não entra**, sem medida do que o dobro economiza.

**Testes:** o cabeçalho puro num harness com TSan (o `frame-stats-harness` já roda TSan; o codador diz qual
reaproveitou): acerto, falta, invalidação por sobreposição, por encosto nas duas pontas, alargamento à página grande,
trecho distante sobrevive, caminhada durante mudança não é guardada, duas mudanças sobrepostas no tempo, despejo; um
caso com threads (um escritor de faixas, leitores) contra um oráculo simples; mutações (não invalidar o encosto, não
alargar, guardar durante a mudança, invalidar tudo). A fiação em `memory_manager.cpp` não compila na nuvem: leitura e
`msvc-check`. **Windows:** a mesma sacada; caminhadas por draw e a estatística nova no log; µs por draw da trás contra
os 16,9 de hoje. **O que derrubaria:** caminhadas iguais depois da mudança (a causa seria outra: a estatística diz
qual).

### V8.4 Relato: o memo do tamanho contíguo sobrevive a um mapeamento que não o toca (codador, 2026-11-14; `4b07f817..87193816`)

```text
Item: V8.3. Commits: `4b07f817` (cabeçalho puro), `87193816` (fiação e estatística) e o commit deste relato, branch `speed`. Relato: `speed-round.md` V8.4.
Harnesses: frame-stats-harness run.sh: 99 casos / 6.091 asserções, -O2, TSan e ASan+UBSan (5 casos novos `[contiguous-run]`); storage-cache-harness run.sh: 30 casos (1.444, 1.490 e 1.497 asserções conforme o modo das estatísticas), -O2 e ASan+UBSan, estatísticas off, on e verify, sementes 1, 11 e 12.
Mutações: contiguous-run-mutants.sh 14 de 14 derrubadas por asserção, controle 0 de 5; storage-cache-harness mutants.py 21 novas ou reescritas de 21, controle 0 de 29 e 0 de 30.
msvc-check: msvc-check: 6 file(s): 6 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s) (base `118ceab1`).
Não compilou na nuvem: `memory_manager.cpp` e `back_thread_stats.cpp` inteiros (as funções novas compilam extraídas no storage-cache-harness).
Só o Windows confirma: build MSVC; a sacada do Ocarina: caminhadas por draw e os quatro contadores novos na linha `Native storage bindings`; µs por draw da trás contra os 16,9 de hoje.
Custo esperado: por mudança de mapeamento, duas tomadas do mutex do memo com uma varredura de 128 trechos; por chamada de `DeviceContiguousSize`, a busca em 128 trechos (eram 32) e, na falta, duas tomadas do mutex em vez de uma.
Lacunas locais decididas: abaixo.
Parei por: fim da entrega.
```

**Commit da ideia barata de `perf-ledger.md` 8.4 E1 (saltar pela continuidade de página grande): não feito.** Pelo
código (`memory_manager.cpp`, lido em `118ceab1`): (1) `WalkContiguousRun` já anda uma página
grande inteira num passo quando a entrada grande está `Mapped`, e dentro dela o endereço de dispositivo é linear por
construção (`GpuToCpuAddress`: base de `big_page_table_dev` mais o deslocamento na página grande); (2) o bit
`big_page_continuous` (`BigPageTableOp`, `SetBigPageContinuous`) diz se os **ponteiros do host**
(`memory.GetPointer`) das páginas de dispositivo daquela página grande são contíguos, não se as páginas pequenas estão
mapeadas nem contíguas no dispositivo; (3) ele só é escrito quando a página grande é mapeada e não é limpo em `Free`
nem em `Reserved`. O bit não garante o que o salto precisaria, e o salto que ele permitiria já existe.

**O que mudou (verificado no diff):**

- `4b07f817`, `video_core/contiguous_run_cache.h` (novo, puro): `ContiguousRunCache<128>` com o protocolo de V8.3:
  `Find` (sob o mutex, a mesma resposta de antes para um trecho válido que contém o endereço), `Store(ticket, run)` (guarda só
  sem mudança em curso e com a época do `Find`), `BeginChange` (derruba os trechos que a mudança toca e marca a mudança;
  contador, porque mudanças podem se sobrepor no tempo) e `EndChange` (derruba de novo, desmarca e sobe a época).
  `Touches`: a faixa mudada alargada para fora até a página grande, comparada como intervalo fechado com o trecho.
- `87193816`, `memory_manager.h/.cpp`: `contiguous_runs` vira o cache (128 trechos; o `contiguous_mutex` passa a ser
  o mutex dele); `MemoryManager::ContiguousChange` (RAII) é declarado em `Map`, `MapSparse` e `Unmap` logo depois do
  `mapping_generation.Change()`, e por isso fecha antes da subida de saída da geração e depois da última escrita da
  operação (também num retorno antecipado ou exceção); o `return BigPageTableOp(...)`/`PageTableOp(...)` direto ficou
  como estava, sem mudar valor nem ordem das escritas; `Unmap` com tamanho zero continua saindo antes de tudo.
  `DeviceContiguousSize`: `Find`; na falta, `WalkContiguousRun` (sem mudança) **fora** do mutex e `Store` com o
  ticket. Linha `Native storage bindings`: o texto existente fica, e depois de `uniform binds hits {:.2f}, misses {:.2f}`
  entra exatamente `; DeviceContiguousSize runs (V8.3): dropped by mapping changes {:.0f}/s, mapping changes {:.0f}/s,
  valid runs evicted {:.0f}/s, walks not kept (change in progress) {:.0f}/s`, antes de `; uniform bindings unmapped`.

**Locks e threads (verificado no código, `87193816`):** escritores são as threads de serviço em `Map`, `MapSparse` e
`Unmap`, com o `command_map_mutex` exclusivo quando ele existe (`EDEN_LIST_DIAG=cmd`) e depois o mutex do memo, por
instantes, sem nenhum outro lock na mão (o `guard` do `kind_map` e as chamadas ao rasterizador ficam entre `Begin` e
`End`, sem o mutex do memo). O leitor (a trás, pelo binding de storage nativo) segura o mutex do memo só dentro de
`Find` e de `Store`; a caminhada não toma lock (`GetEntry` e `GpuToCpuAddress` leem os vetores direto). Os leitores que
seguram o `command_map_mutex` compartilhado (`vk_rasterizer.cpp`, `nvhost_gpu.cpp`) o pegam antes, na mesma ordem dos
escritores. **Não achei caminho em que o leitor segure o mutex do memo e peça o `command_map_mutex`.** Caminhar fora do
mutex não muda a corrida herdada (7.9-D22): antes os escritores também não tomavam o `contiguous_mutex`.

**Lacunas locais decididas:** (1) a época sobe só em `EndChange`: subir também em `BeginChange` é redundante com a
marca de mudança em curso (uma caminhada que cruza uma mudança vê a marca no `Store` ou a subida do fim), e nenhum caso
distingue as duas formas (a mutação sobreviveria); o ticket também não guarda a marca do `Find`, pelo mesmo motivo; (2) a
segunda derrubada, em `EndChange`, não acha nada por esse protocolo; ficou porque o desenho a fecha, como guarda, e o
contador dela entra no mesmo `dropped by mapping changes`; (3) trecho vazio (início não mapeado) não é guardado (antes
ocupava uma vaga sem poder ser achado); (4) `ChangeInProgress()` no cabeçalho, para os casos da fiação; (5) o harness
com TSan reaproveitado é o `frame-stats-harness` (cabeçalhos puros de `video_core`, três builds); a fiação foi para o
`storage-cache-harness`, que já extraía `Map`, `MapSparse` e `Unmap` reais (P1 de 7.9.37) e o bloco real do relatório:
agora extrai também `ContiguousChange` e `DeviceContiguousSize`, com uma caminhada programável; (6) a estatística entra
antes de `; uniform bindings unmapped` e não no fim da linha, porque o `perf_report.py` lê `uniform (\d+)\s*$` no fim
dela.

**Mutações (5.3):** as quatro do desenho derrubadas (`touch-open-interval`, `no-big-page-widening`,
`keep-during-change`, `drop-every-run`); na fiação, `Map`, `MapSparse` e `Unmap` sem a mudança do memo, faixa sem o
alargamento, mudança nunca fechada, `DeviceContiguousSize` sem guardar, com ticket tardio e ignorando o acerto, e cada
contador e campo do relatório. As três mutações antigas de escopo da geração (`map-without-scope` e irmãs) foram
reescritas para a linha nova e continuam derrubadas.

**Não rodou e por quê:** `WalkContiguousRun` sobre a tabela de páginas real (não compila fora do emulador; os casos
puros andam numa tabela própria e a fiação usa uma caminhada programável); o binding de storage nativo chamando
`DeviceContiguousSize` (a cadeia do `BufferCache` no harness usa um `gpu` falso, `contiguous_calls`); o `mutants.py`
inteiro do storage-cache-harness (só as 21 desta entrega, com o controle); Windows, jogo, medida.

## V9. A espera forçada do acquire só quando há o que entregar (C-1 do mapa, a parte segura)

### V9.1 Desenho curto (planejador, 2026-11-14; classe **contrato**: semântica do acquire e leitura do estado dos fences pela frente; modo novo de política, padrão inalterado)

**Problema (medido).** No acquire nativo ainda não satisfeito depois do dreno, a frente chama `ReleaseFences(true)`
(`FenceManager::WaitPendingFences`): cria um fence, submete e espera a GPU do host terminar tudo o que recebeu. Na
sacada isso soma ~7 ms por quadro (`releasing fences` 128 ms/s a 18,4 FPS, partida `112545`). O D5 separa as esperas:
**pendentes** (há fence em voo, operação ou flush por entregar) entregam 0,4 a 21 MB/s de download de buffer ao jogo e
não podem ser puladas (V1.5: pular quebra a imagem); **quietas** (nada em voo, nada por entregar) são 43 a 45 de ~155
por segundo e entregam zero em todos os relatórios de todas as partidas guardadas (`by quiet waits 0 buffer bytes/s, 0
image bytes/s and 0 batches/s`; `ocarina-walk-design.md` 37 já dizia que são o caso seguro). A espera quieta ainda
custa: submete e espera a GPU. Quanto, o log não diz (o tempo não é separado por tipo).

**Referência:** Fritchii `fritchii-v5.8.4`, `FenceManager::FencesQuiet` (a condição estrita que `fence_wait_stats.h`,
`IsQuiet`, já reproduz), usada pelo EXP3 de lá para pular o dreno. Aqui a condição é a mesma; o uso é outro (pular a
espera forçada, não o dreno) e é desenho nosso.

**Mecanismo.**
1. Política `native_acquire_fences` ganha o modo **`quiet`** (o padrão continua `force`; `idle` continua como está):
   no acquire não satisfeito depois do dreno, a frente lê o estado dos fences; **quieto** (`IsQuiet`): não força
   (`ReleaseFences(false)`, que só trata a marca de coalescência como hoje) e suspende o canal; **pendente ou estado
   não disponível**: força, como `force`. Enquanto suspenso, igual a `force` (nada). A decisão mora no cabeçalho puro
   `engines/native_acquire_fences.h` (`AtAcquire(mode, quiet)`), com casos.
2. **O estado tem de valer sem as estatísticas.** Hoje `fences_in_flight` só é contado com `EDEN_BACK_THREAD_STATS`
   (`FenceManager::DiagnosticFenceWork`). O contador de fences em voo passa a ser mantido sempre (um atômico por fence
   criado e por fence concluído), e a leitura usada na decisão deixa de se chamar diagnóstico. Backend sem a leitura
   (`RasterizerInterface` devolve vazio): trata como pendente.
3. **Quem lê e quando:** a frente, depois do `DrainBack` completo do acquire e antes de mandar qualquer coisa à trás,
   que é a exceção que `AGENTS.md` 4 permite e o ponto onde o D5 já lê hoje.
4. **Estatística** (acrescentada no fim da linha `Acquire fence waits (D5)`): tempo em esperas pendentes e em esperas
   quietas, em µs por segundo, e esperas quietas puladas por segundo.

**O que fica relaxado e para quem (`AGENTS.md` 4.1), só com `quiet` ligado:** o jogo deixa de esperar a GPU do host
num acquire em que não há nada nosso por entregar; nada que ele lê muda de valor. **Como voltar:** o padrão é o
comportamento exato; `quiet` é escolha por variável. **Log:** a linha `[Policy] effective` e os contadores do item 4.
**O que derrubaria:** brilho variando ou imagem diferente com `quiet`; `quiet waits` entregando algo diferente de zero
em qualquer jogo (a linha D5 diz); nenhum ganho de tempo de quadro (aí as quietas não custam e o modo sai).

**Testes:** casos do cabeçalho puro (os três modos, quieto e pendente, estado ausente); a política no
`policy-harness` com mutações (quieto força; pendente não força; estado ausente tratado como quieto; `quiet`
classificado como padrão); a linha D5 nos casos que já a conferem por texto exato (o texto existente não muda, só
ganha o fim); o contador de fences em voo no harness que já compila `fence_manager.h`
(`query-publication-harness`, `fence.sh`). `msvc-check`. `puller.cpp` e `vk_rasterizer.cpp` não compilam na nuvem.
**Windows:** a sacada com `EDEN_POLICY=native_acquire_fences=quiet` contra o padrão, no mesmo dia: brilho estável,
tempo de quadro, e a linha D5 com os tempos por tipo.

### V9.2 Relato: modo `quiet` de `native_acquire_fences`, contador de fences em voo sem as estatísticas, tempo por tipo na linha D5 (codador, 2026-11-14; `5b15eb23..81b31c49`)

```text
Item: V9. Commits: `5b15eb23`, `ff17df74`, `81b31c49` (3 commits de código) e o commit deste relato, branch `speed`. Relato: `speed-round.md` V9.2.
Harnesses: policy-harness run.sh: 68 casos / 945 asserções, -O2 e ASan+UBSan, ordem declarada e sementes 11 e 12, processos isolados verdes; query-publication-harness fence.sh: 9 casos / 42 asserções, -O2, ASan+UBSan e TSan, ordem declarada e sementes 11 e 12; frame-stats-harness run.sh: 94 casos / 5.977 asserções, três builds.
Mutações: policy-harness 27 de 27 derrubadas por asserção (as do registro e do cabeçalho puro desta política, antigas reescritas e novas), controle 0 de 70; query-publication-harness (fence_manager.h) 6 de 6 novas derrubadas, controle 0 de 8; ordem relaxed na leitura e no decremento da thread de fences: data race acusado pelo TSan no caso novo (mutação à mão, desfeita).
msvc-check: msvc-check: 13 file(s): 13 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s) (base `af650276`; abaixo, o 14º arquivo).
Não compilou na nuvem: `puller.cpp`, `vk_rasterizer.cpp`, `back_thread_stats.cpp` (só msvc-check).
Só o Windows confirma: build MSVC; Ocarina na sacada com `EDEN_POLICY=native_acquire_fences=quiet` contra o padrão no mesmo dia: brilho estável, tempo de quadro, linha D5 com os tempos por tipo e as quietas puladas; `native_acquire_fences = quiet` no `[Policy] effective`.
Custo esperado: com o padrão, um add relaxed e um sub release atômicos por fence; com `quiet`, por acquire nativo não satisfeito, a leitura do estado dos fences (dois locks dos caches, já pagos hoje pela D5 com as estatísticas) no lugar de uma espera forçada quando o estado é quieto.
Lacunas locais decididas: abaixo.
Parei por: fim da entrega.
```

**O que mudou (verificado no diff):**

- `5b15eb23`, `fence_manager.h`: `fences_in_flight_stats` vira `fences_in_flight`, mantido sempre. Entra em
  `SignalFence`, logo depois do `fences.push` (com a thread de fences, sob o `guard`, antes de ela poder tirar o
  fence). Sai nos dois únicos pontos que tiram um fence da fila, depois dos downloads e das operações dele:
  `TryReleasePendingFences` (sem thread de fences; é por onde passam o `SignalOrdering`, o `SignalFence` e o
  `WaitPendingFences` do OpenGL) e `ReleaseThreadFunc` (com a thread de fences, `can_async_check`; o fence stubbed
  passa pelo mesmo decremento, só pula o `WaitFence`). Nenhum outro código mexe em `fences` (membro privado; conferido
  por grep). O decremento é `release` e a leitura `acquire`: contagem zero quer dizer que o que as operações escreveram
  na memória do jogo é visível para quem leu. Quem sai sem decrementar: só a parada da thread de fences
  (`stop_requested`), no fim da sessão. `DiagnosticFenceWork` vira `PendingFenceWork`;
  `RasterizerInterface::FenceWorkForStats` vira `PendingFenceWork` (o Vulkan sobrescreve; os outros backends dão vazio).
- `ff17df74`: `policy_registry.h`, terceiro modo `quiet` (`experimental`, nota "mitigation: no forced fence wait at an
  unmet acquire when no fence work is pending (nothing to deliver); A/B against force owed"), índices `idle` 0,
  `force` 1 (padrão), `quiet` 2; a projeção vira o enum `Core::Policy::NativeAcquireFences` (`Idle`, `Force`,
  `Quiet`) no lugar do `bool native_acquire_fences_idle`. `engines/native_acquire_fences.h`: `Mode::Quiet`,
  `ReadsFenceWork(mode)` (só `quiet`) e `AtAcquire(mode, work)`: `idle` solta, `force` força, `quiet` solta só com
  estado presente e quieto (`FenceWaitStats::IsQuiet`) e força com estado pendente ou ausente; `Suspension::OnCheck`
  só age em `idle` (em `quiet`, como `force`, nada). `puller.cpp`: `AcquireFencesMode` mapeia o enum; no acquire não
  satisfeito, com `quiet`, `PendingFenceWork()` é lido depois do `DrainBack(DrainSemaphoreAcquire)` completo e antes de
  qualquer `OnBack` (entre os dois só há leituras da palavra, cujo `FlushRegion` roda na própria frente);
  `ForceFencesForAcquire` recebe o estado já lido para a D5 não ler duas vezes. Linha efetiva com `quiet`:
  `, native_acquire_fences=quiet (origin: EDEN_POLICY; experimental: mitigation: no forced fence wait at an unmet
  acquire when no fence work is pending (nothing to deliver); A/B against force owed; boundary: process)`.
  `env-switches.md` com o modo.
- `81b31c49`, só com as estatísticas: cada espera forçada é cronometrada (espera e releitura da palavra) e somada ao
  total pendente ou quieto pela classificação D5 (a de tipo desconhecido não é separada); com `quiet`, as esperas
  puladas são contadas. A linha `Acquire fence waits (D5)` mantém o texto e ganha no fim, exatamente:
  `; forced wait time: pending {:.0f} us/s, quiet {:.0f} us/s; quiet waits skipped (native_acquire_fences=quiet) {:.0f}/s`.

**Leitura pela frente (verificado em `puller.cpp`, `ProcessSemaphoreTriggerMethod`, `ff17df74`):** o caminho nativo do
acquire é `DrainBack` → leitura da palavra → (sem satisfazer) leitura do estado → espera ou soltura → releitura →
suspensão ou retomada, tudo no mesmo `do`, que sempre termina em `break` no caminho nativo; nenhum `OnBack` antes da
decisão. Não achei caminho em que a leitura venha antes do dreno ou depois de mandar trabalho à trás.

**Lacunas locais decididas:** (1) a projeção é um enum de três valores na ordem dos modos, como `VkPipelineCacheOwner`,
e o `Puller` o mapeia uma vez para o `Mode` do cabeçalho puro; (2) `AtAcquire` recebe o `std::optional<FenceWork>` (o
cabeçalho puro inclui `fence_wait_stats.h`, também puro) para o caso "estado ausente conta como pendente" ser testado
e mutado ali, e `ReadsFenceWork` diz quando ler, para `force` e `idle` não pagarem a leitura; (3) as esperas puladas
ficam fora de `quiet` da D5 (que conta esperas feitas) e têm contador próprio; (4) os tempos por tipo vão em
`FenceWaitStats::Totals` como microssegundos (`double`), convertidos em `back_thread_stats.cpp` pelo `ticks_per_us`
da janela; (5) ordem `acquire`/`release` no contador (o desenho dizia "um atômico"; com `relaxed` o zero não garantia a
visibilidade do que a operação escreveu, e o TSan acusa isso no caso novo); (6) o 14º arquivo do `msvc-check`,
`src/tests/video_core/fence_manager_deferred.cpp`, só existe no harness (fora de `src/tests/CMakeLists.txt`, compila com
os stubs de `tools/query-publication-harness/stub`): contra os cabeçalhos reais ele dá 28 erros de montagem que não
são do MSVC; com os stubs e as flags do `msvc-check` (`clang++ -fsyntax-only`), só o aviso `-Wshadow-field` da linha 53,
preexistente.

**Não rodou e por quê:** `command-list-harness` (não compila desde `84c9e69c`, preexistente, V1.3; o `integration.cpp`
acompanha a projeção nova); o sítio do acquire continua sem harness (stub no `command-list-harness`): a decisão é o
`AtAcquire` puro e a leitura do estado é a mesma chamada que a D5 já fazia; o `mutants.py` inteiro do policy-harness e
os quatro mutantes antigos do `fence_manager.h` (não tocam o que mudou, salvo as 27 reescritas e novas que rodaram);
OpenGL e nulo (sem `PendingFenceWork`: `quiet` força sempre ali, comportamento de `force`); Windows, jogo, A/B.

### V9.3 Leitura do planejador sobre a entrega do modo `quiet` (2026-11-14; `5b15eb23..81b31c49`, relato V9.2)

Lido por mim o diff de `puller.cpp`, `fence_manager.h` e do cabeçalho da decisão:
- **Decisão:** `AtAcquire(mode, work)` só devolve "não forçar" em `quiet` com estado presente **e** quieto; estado
  ausente força. `force` e `idle` não leem o estado (não pagam a leitura). Enquanto suspenso, `quiet` faz o que
  `force` faz (nada).
- **Onde a frente lê o estado:** em `ProcessSemaphoreTriggerMethod`, depois do `DrainBack(DrainSemaphoreAcquire)` e
  antes de qualquer envio à trás; é o mesmo ponto em que o D5 já lia.
- **Fences em voo:** somado em `SignalFence` e tirado nos dois lugares que retiram um fence da fila, **depois** dos
  downloads e das operações dele, com `release` no decremento e `acquire` na leitura (o TSan acusou a versão
  `relaxed` no caso novo; decisão do codador, aceita). O caminho em que a contagem não fecha é a parada da thread de
  fences no fim da sessão: sem leitor depois.
- **Projeção da política:** virou enum (`Core::Policy::NativeAcquireFences`); os índices de `idle` e `force` não
  mudaram, o padrão continua `force`.
- **Rodado por mim:** o mesmo `msvc-check` de V8.5. Harnesses e mutações não repetidos (contagens em V9.2).
- **Ganho:** hipótese. A linha D5 passa a dizer o tempo das esperas pendentes e das quietas; com o padrão, o tempo das
  quietas **é** o teto do modo.

## V10. O caminho do draw e as escritas de registrador: os dois blocos grandes (usuário, 2026-11-14: "pode ser agressivo"; "não precisa usar a referência, podemos ser melhores que ela")

### V10.2 O que já existe no caminho do draw e nas escritas (planejador, 2026-11-14; consolidação de um levantamento de leitura de subagente sobre `53d0a78a`; quatro fatos conferidos por mim no código, o resto é relato)

**O draw já tem memos em quase todo trecho; o que eles não evitam é ler e comparar.**
- `Handles` (1,50 µs): as palavras de handle são relidas da memória do jogo e comparadas por bytes em todo draw
  (`cbuf_words`, `BufferTextureHandles::bytes`); o acerto só pula a decodificação. As tabelas em buffer são baixadas
  0,66 vez por draw e **100% vêm com os mesmos bytes do último download** (medido, `105948`). Os registros únicos
  reavaliam o programa de índice; 61% repetem o resultado.
- `Resolve` (1,13 µs): o banco de views é reaproveitado por `TryReuseViewBank` (geração do cache de texturas mais
  `memcmp` do trecho da tabela), mas todo draw ainda refaz o `memcmp`, o `PrepareImage` dos aliases e a resolução dos
  registros únicos e dos elementos soltos (~5,6 views por draw).
- `StageBuffers` (1,12 µs): todo uniform pequeno é **copiado da memória do jogo para o stream a cada draw**
  (`use_fast_buffer`, `BindHostGraphicsUniformBuffer`; conferido). Não há contador dos bytes copiados.
- `Buffers` (0,89 µs): vértice e índice pulam por flag suja; storage e texture buffers são localizados em todo draw; o
  memo de uniform acerta só 13% (0,52 contra 3,48 por draw), sem contador do motivo.
- `StorageBind` (0,80 µs): a palavra do ponteiro é relida a cada binding de propósito ("a entrada que muda sem
  aviso"); o memo acerta 84 a 92%.
- `PushImages` (0,56 µs): nesta máquina o caminho é push (45 mil/s; `buffer 0/s`): **a identidade do payload da fase
  1a não age aqui** (`back-thread-split-plan.md` 4 já dizia: "na RTX é push ou set"). Corrige V10.1, que dizia que
  gravar descritores "já foi refeito": o custo de comparar é ~zero, mas a cópia do payload por draw está neste trecho.
- `FlushCaching` (0,55 µs): 58 mil lotes por segundo, mais de um por draw, cada um com dois locks; a origem provável é
  o upload de cbuf (`ProcessCBMultiData` → `WriteBlockCached`; hipótese, o log não separa).

**O sinal que falta.** Existem a geração de mapeamento (global), a época do cache de buffers (`binding_epoch`), a
geração do cache de texturas (`bank_generation`), as flags sujas do `Maxwell3D` e o rastreador de páginas. **Nenhum
diz "esta memória não foi escrita desde a última leitura"**: os bits de página são consumidos ao sincronizar e não há
carimbo que só cresce. É por isso que todo memo relê e compara. Escrita de handle feita pela GPU passa pelo fluxo de
métodos, que a trás vê; escrita feita pelo jogo na CPU só é vista se a página está registrada no cache de buffers
(14,2 mil escritas por segundo, todas em página registrada, nesta partida).

**As escritas de registrador.** A macro roda na frente e publica **uma entrada por escrita** (2,20 milhões por
segundo, ~45 por draw); a trás aplica cada uma com chamada virtual, sombra, flags sujas e o `switch` de efeitos. O que
já existe: a frente descarta a escrita não executável que repete o valor; as escritas comuns sem efeito vão em lote
(`method_sink`, conferido); C-2 tira 164 mil por segundo. O lote para escritas de macro (P-4 de
`ocarina-walk-design.md` 5) está desenhado em esboço, com cinco provas pedidas, e **a medida que o decide nunca foi
feita** (quantas escritas de macro fora da máscara de execução por quadro, e em corridas de que tamanho).

**Planos antigos (`future-optimizations-plan.md` 3, 4 e 10):** C0 (descriptor set por banco) e C (heap bindless)
estão parados atrás de portões de medida que não foram medidos (G1: que fração do custo vem de draws com banco).

**Restrições que o desenho herda:** a trás é dona dos registradores e das flags; os dois locks dos caches ficam
tomados o `PrepareDraw` inteiro e a thread do jogo espera por eles (não alongar); comandos exatos (`AGENTS.md` 4): um
bloco aplica cada escrita na ordem, com o draw diferido emitido onde seria; a escrita `Direct` não limpa as falhas
nativas; `CheckFeedbackLoop` precisa de todos os ids do draw.

### V10.3 Medida antes do desenho (planejador, 2026-11-14; classe localizada: só estatística, nenhum comportamento muda)

Uma partida na sacada com estes contadores decide o tamanho de cada ideia. Tudo atrás de `BackStats::Enabled()`,
acrescentado no fim de linhas existentes ou em linha nova, sem mudar texto.

1. **Coerência do draw:** por draw, comparado com o uso anterior do **mesmo pipeline**: pipeline igual ao do draw
   anterior; palavras de handle iguais (hash); bancos de view e sampler iguais; bindings de uniform, storage, vértice
   e índice iguais (endereço e tamanho); bytes dos uniforms pequenos iguais (hash); e "tudo igual". Mais as épocas que
   mudaram entre os dois usos (mapeamento, buffers, texturas). É a taxa de acerto possível de um draw persistente.
2. **Uniform rápido:** chamadas e bytes copiados por draw; e, no memo de uniform, o motivo de cada falta (endereço,
   tamanho, geração ou época).
3. **Fração de banco (o portão G1):** tempo de `Handles`, `Resolve` e `PushImages` separado entre draws com tabela
   compacta e sem.
4. **`FlushCaching`:** lotes por origem (upload de cbuf por método, DMA, inline) e quantos mudam algo nos caches.
5. **Escritas de macro:** invocações de macro por segundo, escritas por invocação, escritas fora da máscara de
   execução e o tamanho das corridas seguidas delas; escritas que a frente descarta por repetição; o anel separado por
   motor (fecha a diferença entre 2,20 milhões no anel e 1,74 milhão no D3).
6. **Custo da escrita sem o draw:** tempo dos métodos de maior volume dentro do `Execute`, sem o que eles disparam.
7. **Páginas com handle escritas pelo jogo:** das escritas do jogo em página registrada, quantas caem num uniform
   ligado. Diz se um carimbo de escrita por página serviria de sinal de validade.

Na mesma partida, `EDEN_TEXTURE_TABLE_STATS=1` (contadores de banco que já existem). **Custo da medida:** hashes por
draw com as estatísticas ligadas; declarado, e por isso os números de tempo dessa partida não valem como medida de
velocidade. **Testes:** o que for puro (acumuladores, formatação) em cabeçalho com casos e mutações; `msvc-check`.

### V10.7 As sondas da medida rodam no nível 1 e custam ~4 FPS no FE (planejador, 2026-11-15; classe localizada: só estatística)

**Medido pelo usuário (relato e captura, 2026-11-15, uma partida por braço):** FE na praça em `73a8ed95`, sem
estatísticas, 22 FPS; com `EDEN_BACK_THREAD_STATS=1`, ~18 (a mesma queda em `ef6f5b9` e `49fb2da`). Antes da V10.3 o
nível 1 custava ~1 FPS (o `547225b` deu 20,1 em `base`).
**Causa (verificado no código):** as sondas da V10.3 e do DP0 rodam com `BackStats::Enabled()`, que só sabe ligado ou
desligado; o nível e os grupos decidem só quais linhas imprimem (`back_thread_stats.h`, comentário de `mode`). Assim o
nível 1 paga, em todo draw, os hashes de handles e de bancos de textura e dos bytes de uniforme e a simulação de guardar
1 a 8 draws por pipeline (`vk_graphics_pipeline.cpp`, `measure = Enabled()`; `buffer_cache.h`, 1be0831 e 3d37ebe com
003ab3e), e, por método do 3D ou por lote, os tempos e contagens de 4830ed5, e32891d e e1cd918. Antes, o nível 1 eram
carimbos de tempo e contadores; agora há hash de KiB por draw.
**Correção:** uma sonda só roda quando a linha que ela alimenta imprime. `BackStats` ganha uma consulta lida uma vez por
processo (como `mode`), por grupo e nível, a partir da mesma seleção de `LinePrints`, e as sondas da V10.3, do DP0 e da
correção do hash usam a da sua linha (`STATS_LINE` de cada uma diz grupo e nível) no lugar de `Enabled()`. O nível 1
volta a ter só o que as 6 linhas de desempenho usam. Teste no `back-stats-harness`: com a seleção `1`, as consultas
dessas linhas são falsas; com `3` ou com o grupo, verdadeiras (mutação: usar `Enabled()` derruba). **Medida:** FE na
praça, mesmo build, `play` contra `base`: a diferença volta a ~1 FPS.
### V10.10 Parecer do diff V10.7 sobre `be7643c` (revisor, 2026-11-15; caixa 43)

**Veredito:** aprovado. [B] abertos: nenhum. Faixa `600b798..be7643c`, conferida na ponta `668ad30`.

- **[D] V10-D1:** o caso puro protege `Probes`, não todas as posições de sondas nos consumidores (verificado).
  Alternativa: manter o gate correspondente à linha ao acrescentar uma sonda e conferir a partida de nível completo;
  não usar os números absolutos do intervalo anterior à correção como medida do emulador sem instrumentação.
- **Fora do diff:** nenhum defeito crítico novo. Seleção congelada, gates e contagens por grupo conferem; nada altera
  o estado emulado (verificado na leitura dos consumidores).

**Rodou:** só leitura do diff, seleção e consumidores; contagens de V10.8 conferidas (back-stats 14/15, falha da base;
32 casos storage-cache em 18 execuções; mutação Probes=Enabled derrubada; MSVC-check 0). **Não rodou:** testes
repetidos nem nova partida; medida e dispensa de play do usuário preservadas em V10.9.

## R. Parecer da rodada integrada

### R.1 Parecer dos diffs sobre `41b21e2` (revisor, 2026-11-15; ponta `668ad30`)

**Veredito:** aprovado no recorte V2.1, V3, V4, V7 passo 1, V8.3, V9 e V10.3 que a caixa pede.
[B] abertos neste lote: nenhum. V1 `idle` permanece retirado como ganho, padrão `force`; não aprova V2.2,
V5/V6, V7 passo 2 nem o desenho de draw persistente. SHAs integrados: tabela I.1; V10.7 em V10.10.

- **[D] Speed-D1:** ganho de V2/V3 não foi demonstrado no quadro da sacada, e `quiet`/V8.3 ainda devem o aceite de
  produto de W.2 (medidas e limites em W.1/W.2). Alternativa: conservar padrão e gates; aprovação de código não é
  promoção ao `main` nem justificativa para empilhar outro custo por draw.
- **[D] Speed-D2:** V7 só preserva registros que continuam contendo as leituras necessárias. Tradução nova que pede
  outra palavra de cbuf falha no FileEnvironment e precisa do rebuild vivo (verificado: `ReadCbufValue`, S18-D1).
  Alternativa: manter a distinção RECORD/TRANSLATION e os contadores de falha/compactação; não prometer carga sempre
  quente após toda correção. Não há mudança de formato ou lowering escondida autorizada por esta aprovação.
- **Fora do diff:** nenhum defeito crítico novo. A suspeita de lifetime em cancelamento de carga foi conferida:
  `ThreadWorker::WaitForRequests(stop_token)` espera os workers pararem/terminarem, não abandona imediatamente
  as referências a `state` (verificado); não foi aberto bloqueante.

**Rodou:** leitura dos contratos e pontos de integração: invalidação preguiçosa/índice reverso, serial de gravação e
submissão, fila de sync, staging, decisão do cache Vulkan, revisão/compactação e troca de arquivo, memo contíguo e
fronteiras de mapeamento, fences/quiet, scopes de shaders e gates das sondas. Conferidos I.3 e relatos por item:
frame-stats 114/6.306 nos 3 builds, mutações 19/14/35/43, policy 68/945, storage 31, upload 6/31, fence 9/42;
perf-report 42, fingerprint 41 e check OK. Os controles parcialmente não rodados e a falha E2E continuam como I.3,
sem serem promovidos a verdes. **Não rodou:** repetições desses testes, MSVC e A/B na máquina do usuário.

## W. Roteiro da rodada no Windows (V1, V2.1 e V3 juntos; planejador, 2026-11-14)

O braço novo é a ponta da `speed` na segunda árvore (`vibeden.ps1 pai -Commit <ponta>`); o braço antigo é o `dev` que
já estiver compilado na árvore principal. **É a primeira compilação MSVC de tudo desta linha: se o build falhar, o erro
é o resultado.** Todas as partidas com `EDEN_BACK_THREAD_STATS=1`, no mesmo dia, e `logs -Push` no fim.

| # | Partida | Braço | O que precisa mostrar |
| --- | --- | --- | --- |
| 1 | Ocarina, ~60 s andando na cena de sempre | `dev` | a base do dia |
| 2 | a mesma | `speed` | FPS, cauda (quadros acima de 40 ms por minuto, `1% low`); `front waiting` e `releasing fences` por quadro (V1); item (13) da linha `View resolution (P8)` (V2.1); `empty flushes skipped/s` na linha `Vulkan worker:` e submits/s (V3 item 1); a linha `[Policy] vk_pipeline_cache: effective driver` |
| 3 | a mesma, **de novo** | `speed` | a segunda partida com o cache do driver já povoado: carga e quadros acima de 100 ms (V3 item 4) |
| 4 | a mesma | `speed`, `EDEN_POLICY=native_acquire_fences=force` | quanto do ganho é do V1 |
| 5 | a mesma, duas vezes | `speed`, `EDEN_POLICY=vk_pipeline_cache=app` | a segunda contra a 3: carga e quadros acima de 100 ms |
| 6 | Bananza, ~40 s na caverna | `dev` e `speed` | não piora; `releasing fences` (lá o acquire forçado nunca serviu, V1.1) |
| 8 | Ocarina **fria** (pasta do cache de shaders renomeada), a mesma cena, e em seguida a quente | `speed` | a linha `[Shaders] load:`; as linhas `[Shaders] slow:` e `Shader builds:`; `perf_report.py --summary` com o bloco `shaders` e a atribuição dos quadros acima de 100 ms |
| 7 | FE na praça | `speed` | aviso cedo: imagem certa, FPS contra a última medida do `dev` |

Imagem errada, travamento ou perda de dispositivo em qualquer partida da `speed`: dizer em qual, que a bissecção é
curta (V1 `dd05584e..0a0019a8`, V2.1 `1f7e5ce5..3c2dd254`, V3 `b31763e6` em diante, um commit por efeito).

### W.2 Segunda rodada: a ponta com `quiet`, o memo, o cache e o padrão do V1 de volta (planejador, 2026-11-14)

Ponta: a `speed` deste commit, na árvore `Pai` (`vibeden.ps1 pai -Commit <ponta>`). **Primeira compilação MSVC de V7,
V8.3 e V9:** se o build falhar, o erro é o resultado. O `dev` grava o cache de shaders na versão 47 e esta ponta na
46: a primeira partida depois de trocar de executável é fria; rode uma antes da que vale. Tudo na sacada, 30 s parado,
`EDEN_BACK_THREAD_STATS=1`, mesmo dia.

| # | Partida | O que precisa mostrar |
| --- | --- | --- |
| 1 | `speed`, `base` (o padrão já é `force`) | brilho estável; `[Policy] effective` com `native_acquire_fences=force`; na linha `Native storage bindings`, `DeviceContiguousSize walks` por draw (era 0,04) e o trecho novo `DeviceContiguousSize runs (V8.3): dropped by mapping changes N/s, mapping changes N/s, valid runs evicted N/s, walks not kept N/s`; na linha D5, `forced wait time: pending N us/s, quiet N us/s`; µs por draw da trás contra 16,9; `[Shaders] load:` terminando em `file kept` ou `file rewritten` |
| 2 | `speed`, `EDEN_POLICY=native_acquire_fences=quiet` | **brilho estável** (é o que decide se o modo vive); tempo de quadro contra a 1; `quiet waits skipped` na linha D5 |
| 3 | `dev`, `base` | a base do dia |
| 4 a 6 | `dev` com `front_instance_loop=off`, com `compute_write_order=legacy`, com `native_table_pointers=direct` (esta com a pasta do cache de shaders renomeada) | quanto rende ou custa o que já está no `dev` (C-2, as barreiras de compute, a fase 2 de M17) |

