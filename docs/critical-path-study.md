# Estudo do caminho crítico do Ocarina

O que vale são as seções 9 (estudo 3: as capturas que faltam) e 10 (o programa estrutural, 2026-11-26), com o marco
do Ocarina a ~60 FPS embaixo da sacada. Os estudos 1 (seções 1 a 7) e 2 (seção 8, passo travado e plano SL) e as
hipóteses de partida do estudo 3 (9.3 de 2026-11-25) estão no registro `history/critical-path-study-record.md`.

| Item | Estado | Onde |
| --- | --- | --- |
| CP-0 a CP-5 | estudo 1: `encerrado`; os Blocos Críticos 1 a 4 saíram dele e foram medidos (`draw-path-plan.md` 32.115) | registro, 1 a 7 |
| CP-7 | estudo 2: passo travado entre Frente e Trás e o plano SL; resolvido em outra forma pela base nova (`draw-path-plan.md` 32.190 a 32.201) | registro, 8 |
| CP-8 | estudo 3: as capturas (E0 do programa); `aberto`; pedido ao testador | 9 |
| CP-9 | programa estrutural, fases E1 a E5; `aberto`; a ordem está em `plan.md` 1 | 10 |

## 9. Estudo 3 (2026-11-25): o quadro da base nova de cima para baixo, antes do próximo corte (CP-8)

**Por quê.** De 32.204 a 32.212 os cortes de 0,5 a 1 ms escolhidos por perfil de uma thread empataram (`render_catch_ups`,
`grouped_storage`, `uniform_page_memo`, `keep`); os que renderam (`nrte` −7,4 ms, `inline_upload_runs` −2,2) mudaram a
forma do trabalho, não um ponto dele. Este estudo escolhe pela forma: como o quadro se reparte entre as threads, quem
espera quem, e o que as referências fazem diferente na mesma cena. Desde 2026-11-26 ele não trava o programa (10): as
capturas dão a linha de corte de E2 e dizem se E5 sobe na fila.

### 9.1 O que medir (testador, uma sessão, Ocarina embaixo da sacada)
1. **Nós, padrão do `dev`:** captura de CPU com pilhas **e trocas de contexto** (Concurrency Visualizer ou ETL do kernel com
   `CSwitch` e `ReadyThread`), ~4 s na cena, convertida no PC com `tools/diagsession-json` e o PDB do build; o `.etl` do
   kernel passa também por `tools/etl-ledger` (quem dorme, quanto e quem acorda).
2. **Fritchii v6.2 e Lichii**, a mesma captura no mesmo ponto do mesmo save, se o save abrir neles embaixo da sacada
   (o PDB do Fritchii v6.2 é público; o do Lichii, se não houver, a captura vale sem nomes para o ledger).
3. Uma `medio` do padrão na mesma sessão, para as linhas de estatística do mesmo momento.

### 9.2 O que sai dele (planejador)
- O quadro de cada um como cadeia: por thread, trabalho, giro, sono e quem acordou; o caminho crítico de um quadro típico.
- Por thread, o trabalho dividido em blocos funcionais (decodificar listas, macros, registradores, draw, compute, upload,
  leitura de volta, entrega à render, gravação Vulkan, submit), lado a lado com as referências.
- **A linha de corte de E2:** que blocos do draw a referência faz na thread de gravação e quais na de trás.
- Quem espera em `buffer_cache.mutex` (trás, núcleo do jogo da cadeia, frente) e quanto: decide se E5 vem antes de E3.

### 9.3 Hipóteses (2026-11-26, com o grau)

| # | Hipótese | Grau e o que sustenta | O que pesa contra ou falta |
| --- | --- | --- | --- |
| H1 | A trás é o muro do Ocarina e a render tem folga: equilibrar as duas tira ~5 a 7 ms do quadro | trás 91,5% ocupada, render 61% ociosa, anel com marca d'água 63 de 64 (medido, `171146`); `TryPostDraw` toma `buffer_cache.mutex` três vezes (verificado, `vk_rasterizer.cpp` 1966, 2020 e 2030); `TryPostDraw` 37,7% da trás (medido, captura `b926b3c`, leitura do Neon) | o tamanho é hipótese: somamos ~36 ms de trás mais render contra ~39 do Fritchii v6.0, mas em cenas diferentes (sacada contra embaixo dela); trabalho passado à render pode alongar os 3.448 catch-ups/s |
| H2 | A trava do cache de buffers e as árvores de intervalos atrasam o quadro | 400 ms/s de espera no Ocarina, 854,6 ms/s só em `OnCPUWrite` no FE da praça (medido, `171146` e `133134`); o espelho sem trava cobre só escrita segurada (verificado, `vk_rasterizer.cpp` 4150, `held_write_answer=mirror`) | não se sabe quem espera; as leituras lentas do núcleo 0 do Ocarina são leitura de contador, um laço de espera do jogo (`draw-path-plan.md` RF) |
| H3 | Leitura de volta: as cópias adiantadas e os ~2.500 submits/s pesam na trás e no worker | Ocarina: 1.923 cópias/s, 123 MiB/s, 2.501 submits/s; FE: 1.601 cópias/s e só 25 leituras/s servidas (medido) | **no Ocarina elas servem 1.746 leituras/s** (medido, `171146`): lá o desperdício é de bytes e de submits, não de cópias; o custo na trás não está separado |
| H4 | O corte de lista põe frente e trás em fila: a frente espera a trás em toda entrada com bit de sync | Ocarina 1.257 esperas/s (149 ms/s) e 114 drenos de lista escrita pela GPU (145 ms/s); **FE 495 esperas/s (442 ms/s) com nenhuma página de lista escrita pela GPU** (medido, `133134`); a espera independe de haver escrita (verificado, `dma_pusher.cpp` 197 a 215) | no Ocarina a trás é o muro e a fila some em parte quando ela acelerar; no FE da praça ela é a cadeia hoje |
| H5 | Ciclo de vida implícito: os três defeitos de 32.209 a 32.213 têm a mesma raiz (sem fases ordenadas de parada) | os três vistos em dump; quatro ganchos globais (`draw_thread_hook`, `stream_write_hook`, `front_drain_hook`, `flush_carried_hook`) (verificado) | as correções pontuais seguram hoje; o contrato em fases é desenho próprio |
| H6 | O núcleo 0 do jogo (87%) vira o muro quando a trás cair | 87% no Ocarina (medido) | grande parte é o laço de espera do jogo, que encolhe com a GPU mais rápida (hipótese); se for trabalho, o teto é o JIT, fora deste programa |

## 10. Programa estrutural (2026-11-26, CP-9): o Ocarina a ~60 FPS embaixo da sacada

**Por quê.** O usuário fechou a base nova (~31 ms embaixo da sacada, `draw-path-plan.md` 32.221) e pediu mudanças de forma
antes dos cortes de 1 a 2 ms. O marco é **~60 FPS (16,7 ms) embaixo da sacada**, sem caminho por jogo, com FE, Bananza
e Pokopia sem piorar (`perf-ledger.md`). A opinião do Neon (cinco falhas estruturais, 2026-11-26, na conversa) é a
base; o que difere dela está dito em cada linha.

### 10.1 Onde está o quadro (Ocarina, `171146`, `74e394f`, `medio`, uma partida; FE `133134`, `d08ba6e`, uma partida)
- **Ocarina:** trás 91,5% ocupada (78,5% de trabalho e 9,6% de giro), render 36,7% de trabalho e 36,5% de giro, frente
  45,3% e 16,2% de giro, worker 45,6%, jogo 87,0%. 86.621 draws postados/s; 3.448 catch-ups/s. A frente espera a trás
  ~520 ms/s (acquire de semáforo 209, corte de lista 149, lista escrita pela GPU 145, acquire nativo 16). Travas: 400
  ms/s. Leitura de volta: 1.923 cópias adiantadas/s, 2.501 submits/s. (medido)
- **FE na praça:** quadro 40 ms; trás 27,5 ms (+3,0 de giro), render 11,8 (+14,0), frente 16,0, jogo 26,1. Esperas da
  frente no corte 442 ms/s; `OnCPUWrite` 63.402/s com 854,6 ms/s de espera. (medido)
- **Distância:** para 16,7 ms a trás tem de sair de ~24 ms de trabalho para ≤ 15; equilibrar com a render leva a
  ~18 ms cada (hipótese); o resto sai de E3 a E5 e, depois do programa, dos cortes pelo perfil e do PGO.

### 10.2 As fases

| Fase | O que muda na forma | Grandeza que move (medida) | Previsto (hipótese) | Classe e caminho | O que derruba |
| --- | --- | --- | --- | --- | --- |
| E0 | Capturas de 9.1 | — | decide a linha de corte de E2 e a posição de E5 | testador | o save não abre nas referências embaixo da sacada: vale só a nossa |
| E1 | **Ciclo de vida com um dono e quatro fases:** parar produtores (núcleos do jogo, esperas canceladas), parar frente e trás, drenar e parar a render, drenar o worker; só então destruir caches e estado. Os quatro ganchos globais viram registro desse dono. **Poda:** sai todo modo de política que não é padrão, nem o exato do padrão relaxado, nem o `verify` dele, nem tem A/B aberto | três defeitos de vida em quatro dias (32.209 a 32.213) | nenhum travamento ao fechar nas rodadas seguintes (sem contagem própria: o usuário fechou o D2); quadro igual | contrato: desenho em rodada única, revisão do diff, partidas de abrir e fechar | um travamento ou crash ao fechar que a ordem das fases não explique |
| E2 | **Trás e render equilibradas:** o pacote E→R vira um registro imutável por draw, com handles e endereços já resolvidos e o delta de estado, numa arena por quadro com o anel medido em bytes; a montagem de descritores, os parâmetros do draw e a gravação Vulkan passam à render; uma tomada só de `buffer_cache.mutex` por draw na trás; os catch-ups fora do draw (query, cópia, invalidação) viram pacotes postados | trás 91,5% contra render 61% ociosa; 3.448 catch-ups/s; três tomadas da trava por draw. O maior bloco que fica na trás é a metade de buffers (`ConfigureSplitImpl`, 21,3% dela): levá-la à render pede que a render tome o cache de buffers ou receba endereços já resolvidos, e o desenho escolhe com E0. A gravação na render (camada 2) já rendeu 1,3 a 2,5 ms (`draw-path-plan.md` 32.145); o Fritchii guarda a metade de buffers na trás (referência não é teto) | trás de ~24 para ~18 ms e render de ~11 para ~18 ms; quadro ~20 a 22 ms | desempenho: experimento atrás de política, desligado, caminho antigo intacto (`AGENTS.md` 4.1); desenho curto do planejador depois de E0; revisão e A/B na promoção | a render subir sem a trás descer o mesmo tanto, os catch-ups crescerem, ou o quadro não descer 3 ms |
| E3 | **Frente e trás sem fila no corte:** a frente só espera no corte quando há escrita da GPU em voo que alcance as páginas da entrada (registro de escritores publicado pela trás), não por todo bit de sync; draw de mesh indireto para as listas escritas pela GPU do Ocarina. Escritas de registrador em bloco no anel ficam fora: já medidas sem ganho (`draw-path-plan.md` 32.164, 32.165) | Ocarina ~295 ms/s de corte e dreno de lista; FE 442 ms/s sem lista escrita pela GPU | Ocarina −1 a −3 ms depois de E2; FE na praça a maior parte da cadeia de hoje | desempenho: experimento; o corte toca coerência de lista: `verify` contra o corte de hoje antes de promover | `verify` com diferença, ou as esperas caírem sem o quadro cair |
| E4 | **Leitura de volta em lote e com idade:** as cópias adiantadas de vários dispatches entram num só envio, na fronteira de sincronização seguinte; a página que a CPU não lê por N quadros sai do conjunto | 2.501 submits/s e 123 MiB/s no Ocarina; 1.601 cópias/s para 25 leituras no FE | submits/s ÷ 5; Ocarina −0,5 a −2 ms; FE mais | desempenho: experimento | leituras servidas no Ocarina caírem de ~1.746/s, o brilho mudar, ou `Read back wait` subir |
| E5 | **Coerência de páginas fora da trava do cache de buffers:** mapa plano por página (bits atômicos de modificado pela CPU e pela GPU, idade) no lugar de `interval_set` nos caminhos quentes; `OnCPUWrite` e `GetFlushArea` sem `buffer_cache.mutex`; proteção de leitura só nas páginas escritas pela GPU | 400 ms/s de trava no Ocarina, 854,6 ms/s no FE; `interval_set::subtract` 1,7% da trás | depende de E0: o que estiver no caminho crítico | contrato (coerência): desenho em rodada única, revisão, mutantes, A/B | E0 mostrar que ninguém da cadeia espera a trava; ou qualquer divergência de imagem |

### 10.3 Regras do programa
- **Ordem:** E0 e E1 juntos agora (testador e codador não se cruzam); E2 depois de E0; E3, E4 e E5 na ordem da tabela,
  e E5 sobe para logo depois de E2 se E0 mostrar a trava na cadeia.
- **Cada fase sai com:** a grandeza que diz mover, medida antes e depois na mesma sessão; "previsto X, medido Y" na
  linha da fase; as políticas que ela torna velhas fora no commit seguinte à promoção; o código novo no arquivo do
  seu assunto, não nos três grandes (`vk_rasterizer.cpp` 5.980 linhas, `buffer_cache.h` 4.662,
  `vk_graphics_pipeline.cpp` 3.607). A divisão dos três acontece assim, fase a fase, não como refatoração à parte.
- **O que difere do Neon:** (1) as cópias adiantadas servem 1.746 leituras/s no Ocarina, então E4 agrupa envios e
  esquece páginas frias em vez de cortar cópias; (2) a espera do núcleo 0 em leitura lenta é laço do jogo, então a
  proteção seletiva entra em E5 como parte, não como item próprio; (3) o FE da praça não é só a trás: a cadeia passa
  pelo corte (H4) e pela trava (H2), por isso E3 e E5 estão no programa mesmo com o Ocarina como marco.
- **Parado até o fim do programa:** cortes de 1 a 2 ms escolhidos por perfil de uma thread; PGO (SL-0) por último.
